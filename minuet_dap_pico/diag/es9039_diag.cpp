// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Bunaudio (bunashimezy)
/*
 * Start-up diagnosis for an ES9039SPRO DAC board on a Pico Pi DAP Zero,
 * standard model (RP2040). Separate image: MINUET_DAP_PICO_PPDZ_ES9039SPRO_DIAG.
 *
 * - standard model only: no Model B probe (GPIO 24 / 25 untouched), the
 *   Si5351A of the board on the DAC bus (GPIO 2 / 3, I2C1), internal mapping
 * - no overclock (default 125 MHz), no SD card, no saved settings, no audio
 * - the LCD starts first; every step is shown before it starts, so a step
 *   that never ends stays on the screen as START
 * - every I2C transfer has a time limit and its result is checked
 * - the DAC stays muted (volume registers at minimum, DAC MUTE set)
 *
 * The frequencies shown are the ones set, not measured.
 * R push: run the diagnosis again. L push: load test (200 MHz, full
 * backlight, lowest VSYS) and the Model B probe of the player.
 */
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "pico/stdlib.h"
#include "hardware/i2c.h"
#include "hardware/gpio.h"
#include "hardware/pwm.h"
#include "hardware/clocks.h"
#include "hardware/structs/vreg_and_chip_reset.h"
#include "hardware/watchdog.h"
#include "hardware/adc.h"
#include "hardware/vreg.h"
#include "hardware/spi.h"
#include "TFT_eSPI.h"
#include "pico_i2c.h"
#include "si5351.h"
#include "es9039.h"

// ---------------------------------------------------------------------------
// pins (standard model)
// ---------------------------------------------------------------------------
static const uint SDA = MINUET_PIN_I2C_SDA; // GPIO 2
static const uint SCL = MINUET_PIN_I2C_SCL; // GPIO 3
static const uint KEY_R_PUSH = MINUET_PIN_KEY_R_PUSH;
static const uint KEY_L_PUSH = MINUET_PIN_KEY_L_PUSH;
static const uint8_t key_pins[10] = MINUET_BUTTON_PINS;
static i2c_inst_t *const BUS = i2c1;        // GPIO 2 / 3 = I2C1

static const uint32_t I2C_HZ = 100000;
static const uint32_t I2C_TIMEOUT_US = 10000; // one register access (2..3 bytes at 100 kHz: about 0.3 ms)

// ---------------------------------------------------------------------------
// screen: 240 x 240, 6 x 8 font = 40 columns x 30 rows
// ---------------------------------------------------------------------------
static TFT_eSPI tft = TFT_eSPI();

enum StepState
{
    st_none,
    st_start,
    st_ok,
    st_fail,
    st_timeout,
    st_warn,
    st_skip
};

static const char *const step_names[15] = {
    "CPU INIT",
    "LCD INIT",
    "I2C GPIO CHECK",
    "I2C INIT",
    "I2C SCAN BEFORE CLOCK",
    "SI5351A DETECT",
    "SI5351A REGISTER CONFIG",
    "CLOCK INIT",
    "CLOCK STATUS READ",
    "I2C SCAN AFTER CLOCK",
    "ES9039 CHIP ID READ",
    "ES9039 RESET",
    "ES9039 REGISTER CONFIG",
    "DAC REGISTER READBACK",
    "DIAGNOSTIC COMPLETE"};

static StepState step_state[15];
static const int STEP_Y0 = 2;   // first step row
static const int LOG_Y0 = 18;   // detail lines
static const int LOG_ROWS = 11; // rows 18..28
static char log_lines[LOG_ROWS][41];
static int log_count = 0;

static void text_at(int col, int row, uint16_t color, const char *s)
{
    tft.setTextColor(color, TFT_BLACK);
    tft.drawString(s, col * 6, row * 8, 1);
}

static void draw_step(int i)
{
    char line[41];
    snprintf(line, sizeof(line), "%02d %-24s", i + 1, step_names[i]);
    text_at(0, STEP_Y0 + i, TFT_WHITE, line);
    const char *s = "       ";
    uint16_t c = TFT_DARKGREY;
    switch (step_state[i])
    {
    case st_start:
        s = "START  ";
        c = TFT_YELLOW;
        break;
    case st_ok:
        s = "OK     ";
        c = TFT_GREEN;
        break;
    case st_fail:
        s = "FAIL   ";
        c = TFT_RED;
        break;
    case st_timeout:
        s = "TIMEOUT";
        c = TFT_RED;
        break;
    case st_warn:
        s = "WARN   ";
        c = TFT_ORANGE;
        break;
    case st_skip:
        s = "SKIP   ";
        c = TFT_DARKGREY;
        break;
    default:
        break;
    }
    text_at(33, STEP_Y0 + i, c, s);
}

static void set_step(int n, StepState s) // n = 1..15
{
    step_state[n - 1] = s;
    draw_step(n - 1);
}

static void draw_log()
{
    for (int r = 0; r < LOG_ROWS; r++)
    {
        char line[41];
        snprintf(line, sizeof(line), "%-40s", (r < log_count) ? log_lines[r] : "");
        text_at(0, LOG_Y0 + r, TFT_CYAN, line);
    }
}

// one detail line (scrolls up when full)
static void dlog(const char *fmt, ...)
{
    if (log_count == LOG_ROWS)
    {
        memmove(log_lines[0], log_lines[1], sizeof(log_lines[0]) * (LOG_ROWS - 1));
        log_count--;
    }
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(log_lines[log_count], sizeof(log_lines[0]), fmt, ap);
    va_end(ap);
    log_count++;
    draw_log();
}

// ---------------------------------------------------------------------------
// I2C with time limits; the functions of pico_i2c.h are replaced here, so
// the Si5351A and ES9039 code of the player runs unchanged on top of them
// ---------------------------------------------------------------------------
struct I2cStats
{
    int writes;
    int fails;
    int timeouts;
    uint8_t first_addr;
    int first_reg;
    int first_ret;
};
static I2cStats stats;

static void stats_reset()
{
    memset(&stats, 0, sizeof(stats));
    stats.first_reg = -1;
}

static void bus_reinit()
{
    i2c_deinit(BUS);
    i2c_init(BUS, I2C_HZ);
    gpio_set_function(SDA, GPIO_FUNC_I2C);
    gpio_set_function(SCL, GPIO_FUNC_I2C);
    gpio_pull_up(SDA);
    gpio_pull_up(SCL);
}

static void note_result(uint8_t addr, int reg, int ret, int want)
{
    if (ret == want)
    {
        return;
    }
    if (ret == PICO_ERROR_TIMEOUT)
    {
        stats.timeouts++;
        bus_reinit(); // the controller is left mid-transfer after a time-out
    }
    else
    {
        stats.fails++;
    }
    if (stats.first_reg == -1 && stats.first_ret == 0)
    {
        stats.first_addr = addr;
        stats.first_reg = reg;
        stats.first_ret = (ret == 0) ? -100 : ret; // -100: short transfer
    }
}

static const char *ret_name(int ret)
{
    if (ret == PICO_ERROR_TIMEOUT)
    {
        return "TIMEOUT";
    }
    if (ret == PICO_ERROR_GENERIC)
    {
        return "NACK";
    }
    if (ret == -100)
    {
        return "SHORT";
    }
    return "?";
}

void setup_i2c(uint8_t sda, uint8_t scl, i2c_inst_t i2c_port)
{
    (void)sda;
    (void)scl;
    (void)i2c_port;
    bus_reinit();
}

i2c_inst_t get_i2c_port(uint8_t sda, uint8_t scl)
{
    (void)sda;
    (void)scl;
    return *BUS;
}

// register read: write the register number, repeated start, read 1 byte
static int reg_read(uint8_t addr, uint8_t reg, uint8_t *data)
{
    int bw = i2c_write_timeout_us(BUS, addr, &reg, 1, true, I2C_TIMEOUT_US);
    if (bw != 1)
    {
        note_result(addr, reg, bw, 1);
        return (bw < 0) ? bw : -100;
    }
    int br = i2c_read_timeout_us(BUS, addr, data, 1, false, I2C_TIMEOUT_US);
    note_result(addr, reg, br, 1);
    return (br == 1) ? 1 : ((br < 0) ? br : -100);
}

static int reg_write(uint8_t addr, uint8_t reg, uint8_t value)
{
    uint8_t b[2] = {reg, value};
    stats.writes++;
    int bw = i2c_write_timeout_us(BUS, addr, b, 2, false, I2C_TIMEOUT_US);
    note_result(addr, reg, bw, 2);
    return (bw == 2) ? 2 : ((bw < 0) ? bw : -100);
}

int read_i2c(i2c_inst_t i2c_port, uint8_t i2c_address, uint8_t reg, uint8_t *data)
{
    (void)i2c_port;
    return reg_read(i2c_address, reg, data);
}

int write_i2c(i2c_inst_t i2c_port, uint8_t i2c_address, uint8_t reg, uint8_t value)
{
    (void)i2c_port;
    return reg_write(i2c_address, reg, value);
}

int write_i2c_multi(i2c_inst_t i2c_port, uint8_t i2c_address, uint8_t *value, int num)
{
    (void)i2c_port;
    stats.writes++;
    int bw = i2c_write_timeout_us(BUS, i2c_address, value, num, false, I2C_TIMEOUT_US + 200u * num);
    note_result(i2c_address, (num > 0) ? value[0] : -1, bw, num);
    return bw;
}

vector<uint8_t> i2c_bus_scan(i2c_inst_t i2c_port)
{
    (void)i2c_port;
    vector<uint8_t> found;
    for (int addr = 0x08; addr < 0x78; addr++)
    {
        uint8_t d;
        if (i2c_read_timeout_us(BUS, addr, &d, 1, false, 2000) == 1)
        {
            found.push_back(addr);
        }
    }
    return found;
}

// ---------------------------------------------------------------------------
// the steps
// ---------------------------------------------------------------------------
// globals the ES9039 code of the player refers to
uint32_t mclk_44_1k = 22579200, mclk_48k = 24576000;
volatile bool dac_clock_reconfig_request = false;

static bool scl_high, sda_high;
static uint8_t dac_addr = 0;

static void show_reset_reason()
{
    uint32_t r = vreg_and_chip_reset_hw->chip_reset;
    dlog("RESET:%s%s%s WD:%s",
         (r & VREG_AND_CHIP_RESET_CHIP_RESET_HAD_POR_BITS) ? " POR" : "",
         (r & VREG_AND_CHIP_RESET_CHIP_RESET_HAD_RUN_BITS) ? " RUN" : "",
         (r & VREG_AND_CHIP_RESET_CHIP_RESET_HAD_PSM_RESTART_BITS) ? " DBG" : "",
         watchdog_caused_reboot() ? "yes" : "no");
}

// 03: levels of the free bus (pins as inputs with pull-ups)
static void step_gpio_check()
{
    set_step(3, st_start);
    gpio_init(SDA);
    gpio_init(SCL);
    gpio_set_dir(SDA, GPIO_IN);
    gpio_set_dir(SCL, GPIO_IN);
    gpio_pull_up(SDA);
    gpio_pull_up(SCL);
    sleep_ms(2);
    sda_high = gpio_get(SDA);
    scl_high = gpio_get(SCL);
    dlog("BUS IDLE: SDA=%s SCL=%s", sda_high ? "H" : "L", scl_high ? "H" : "L");

    if (scl_high && !sda_high)
    {
        // a device holds SDA: up to 9 clocks, open drain (low = output 0,
        // high = released input), then a STOP
        for (int i = 0; i < 9 && !gpio_get(SDA); i++)
        {
            gpio_put(SCL, 0);
            gpio_set_dir(SCL, GPIO_OUT);
            sleep_us(10);
            gpio_set_dir(SCL, GPIO_IN);
            sleep_us(10);
        }
        gpio_put(SDA, 0);
        gpio_set_dir(SDA, GPIO_OUT);
        sleep_us(10);
        gpio_set_dir(SDA, GPIO_IN); // SDA rises while SCL is high: STOP
        sleep_us(10);
        sda_high = gpio_get(SDA);
        dlog("BUS RECOVERY: SDA=%s", sda_high ? "H (freed)" : "L (still low)");
    }
    if (!scl_high)
    {
        dlog("SCL HELD LOW: a device / short on GPIO3");
    }
    set_step(3, (sda_high && scl_high) ? st_ok : st_fail);
}

static void step_i2c_init()
{
    set_step(4, st_start);
    bus_reinit();
    si5351_i2c_port = *BUS;
    dlog("I2C1 GPIO%u/%u %lu Hz", SDA, SCL, (unsigned long)I2C_HZ);
    set_step(4, st_ok);
}

static vector<uint8_t> step_scan(int n)
{
    set_step(n, st_start);
    uint32_t t0 = time_us_32();
    vector<uint8_t> found = i2c_bus_scan(*BUS);
    uint32_t ms = (time_us_32() - t0) / 1000;
    char line[48] = "";
    int len = 0;
    for (size_t i = 0; i < found.size() && len < 30; i++)
    {
        len += snprintf(line + len, sizeof(line) - len, " %02X", found[i]);
    }
    dlog("SCAN%s:%s (%lums)", (n == 5) ? "1" : "2", found.empty() ? " none" : line, (unsigned long)ms);
    set_step(n, found.empty() ? st_warn : st_ok);
    return found;
}

static bool step_si5351_detect()
{
    set_step(6, st_start);
    stats_reset();
    uint8_t st = 0;
    int r = reg_read(0x60, 0, &st);
    if (r != 1)
    {
        dlog("SI5351 0x60 reg0: %s (%d)", ret_name(r), r);
        set_step(6, (r == PICO_ERROR_TIMEOUT) ? st_timeout : st_fail);
        return false;
    }
    dlog("SI5351 reg0=%02X SYSINIT%d LOLA%d LOS%d REV%d", st, (st >> 7) & 1, (st >> 5) & 1, (st >> 4) & 1, st & 3);
    set_step(6, st_ok);
    return true;
}

static void step_si5351_config()
{
    set_step(7, st_start);
    stats_reset();
    uint32_t t0 = time_us_32();
    // standard board, internal mapping: CLK0 MCLK (inv.), CLK1 BCK (inv.), CLK2 LRCK
    si5351_set_clock(*BUS, 0x60, -22579200, -2822400, 44100);
    uint32_t ms = (time_us_32() - t0) / 1000;
    dlog("SI5351 writes %d fail %d tout %d (%lums)", stats.writes, stats.fails, stats.timeouts, (unsigned long)ms);
    if (stats.fails || stats.timeouts)
    {
        dlog(" first: addr %02X reg %d %s", stats.first_addr, stats.first_reg, ret_name(stats.first_ret));
    }
    set_step(7, stats.timeouts ? st_timeout : (stats.fails ? st_fail : st_ok));
}

static void step_clock_init()
{
    set_step(8, st_start);
    sleep_ms(300); // as the player: DACs answer once the clock runs
    dlog("SET (not measured): MCLK 22.5792MHz");
    dlog("  BCK 2.8224MHz LRCK 44.1kHz");
    set_step(8, st_ok);
}

static void step_clock_status()
{
    set_step(9, st_start);
    uint8_t st = 0, oe = 0;
    int r1 = reg_read(0x60, 0, &st);
    int r2 = reg_read(0x60, 3, &oe);
    if (r1 != 1 || r2 != 1)
    {
        dlog("SI5351 status read: %s", ret_name((r1 != 1) ? r1 : r2));
        set_step(9, ((r1 == PICO_ERROR_TIMEOUT) || (r2 == PICO_ERROR_TIMEOUT)) ? st_timeout : st_fail);
        return;
    }
    bool locked = !(st & 0x20);
    dlog("reg0=%02X PLLA %s, reg3(OE)=%02X", st, locked ? "LOCK" : "NO LOCK", oe);
    set_step(9, (locked && (oe & 0x07) == 0) ? st_ok : st_warn);
}

static void step_chip_id(const vector<uint8_t> &found)
{
    set_step(11, st_start);
    dac_addr = 0;
    bool any = false;
    for (uint8_t a = 0x48; a <= 0x4B; a++)
    {
        uint8_t sys = 0, id = 0;
        int r1 = reg_read(a, 224, &sys);
        int r2 = reg_read(a, 225, &id);
        bool listed = false;
        for (uint8_t f : found)
        {
            listed |= (f == a);
        }
        if (r1 != 1 && r2 != 1 && !listed)
        {
            continue; // nothing at this address
        }
        any = true;
        char s1[12], s2[12];
        if (r1 == 1)
            snprintf(s1, sizeof(s1), "%02X", sys);
        else
            snprintf(s1, sizeof(s1), "%s", ret_name(r1));
        if (r2 == 1)
            snprintf(s2, sizeof(s2), "%02X", id);
        else
            snprintf(s2, sizeof(s2), "%s", ret_name(r2));
        const char *name = (r2 != 1) ? "" : (id == 0x50) ? " SPRO" : (id == 0x52) ? " MSPRO" : (id == 0x63) ? " Q2M" : " ?";
        dlog("%02X: r224=%s r225=%s%s", a, s1, s2, name);
        if ((r2 == 1) && (id == 0x50 || id == 0x52) && dac_addr == 0)
        {
            dac_addr = a;
            if (r1 == 1)
            {
                dlog("  MODE=%s ADDR1=%d ADDR0=%d", ((sys >> 2) & 3) == 0 ? "I2C" : "?", (sys >> 1) & 1, sys & 1);
            }
        }
    }
    if (!any)
    {
        dlog("no answer at 0x48..0x4B");
    }
    set_step(11, dac_addr ? st_ok : st_fail);
}

static StepState writes_state()
{
    return stats.timeouts ? st_timeout : (stats.fails ? st_fail : st_ok);
}

static void log_writes(const char *what)
{
    dlog("%s writes %d fail %d tout %d", what, stats.writes, stats.fails, stats.timeouts);
    if (stats.fails || stats.timeouts)
    {
        dlog(" first: reg %d %s", stats.first_reg, ret_name(stats.first_ret));
    }
}

// the steps of es9039::setup(), one by one, without the final unmute
static void step_dac_reset()
{
    set_step(12, st_start);
    stats_reset();
    reg_write(dac_addr, 0, 0x80); // SOFT_RESET
    log_writes("RESET");
    StepState st = writes_state();
    // how long the chip stays away after the reset: read the chip id every
    // millisecond (2 ms limit each) for up to 300 ms
    uint32_t t0 = time_us_32();
    int touts = 0, nacks = 0;
    int first_ok = -1;
    while (time_us_32() - t0 < 300000)
    {
        uint8_t id = 0, reg = 225;
        int r = i2c_write_timeout_us(BUS, dac_addr, &reg, 1, true, 2000);
        if (r == 1)
        {
            r = i2c_read_timeout_us(BUS, dac_addr, &id, 1, false, 2000);
        }
        if (r == 1)
        {
            first_ok = (int)((time_us_32() - t0) / 1000);
            break;
        }
        if (r == PICO_ERROR_TIMEOUT)
        {
            touts++;
            bus_reinit();
        }
        else
        {
            nacks++;
        }
        sleep_ms(1);
    }
    if (first_ok < 0)
    {
        dlog("AFTER RESET: no answer 300ms T%d N%d", touts, nacks);
        st = st_fail;
    }
    else
    {
        dlog("AFTER RESET: back %dms T%d N%d", first_ok, touts, nacks);
        if (touts)
        {
            st = st_warn;
        }
    }
    uint8_t sda = gpio_get(SDA), scl = gpio_get(SCL);
    dlog("  bus now SDA=%s SCL=%s", sda ? "H" : "L", scl ? "H" : "L");
    set_step(12, st);
}

static void step_dac_config()
{
    set_step(13, st_start);
    stats_reset();
    reg_write(dac_addr, 86, 0xFF); // DAC MUTE ch1..8
    for (uint8_t ch = 0; ch < 8; ch++)
    {
        reg_write(dac_addr, 74 + ch, 0xFF); // volume minimum
    }
    reg_write(dac_addr, 1, 0xB1);  // SYS MODE CONFIG (= default)
    reg_write(dac_addr, 0, 0x2E);  // DAC_MODE + CH34/CH56/CH78 from ch1/2
    log_writes("CONFIG");
    set_step(13, writes_state());
}

static void step_readback()
{
    set_step(14, st_start);
    static const struct
    {
        uint8_t reg;
        uint8_t want;
    } regs[] = {{0, 0x2E}, {1, 0xB1}, {86, 0xFF}, {74, 0xFF}, {81, 0xFF}};
    bool ok = true, tout = false;
    char line[48] = "";
    int len = 0;
    for (auto &r : regs)
    {
        uint8_t v = 0;
        int ret = reg_read(dac_addr, r.reg, &v);
        if (ret != 1)
        {
            ok = false;
            tout |= (ret == PICO_ERROR_TIMEOUT);
            len += snprintf(line + len, sizeof(line) - len, " %d:%s", r.reg, ret_name(ret));
        }
        else
        {
            ok &= (v == r.want);
            len += snprintf(line + len, sizeof(line) - len, " %d:%02X%s", r.reg, v, (v == r.want) ? "" : "!");
        }
    }
    dlog("RB%s", line);
    set_step(14, tout ? st_timeout : (ok ? st_ok : st_fail));
}

// battery / VSYS: GPIO 29 through 1/3
static float vsys()
{
    uint32_t sum = 0;
    for (int i = 0; i < 16; i++)
    {
        sum += adc_read();
    }
    return (sum / 16.0f) * 3.3f / 4096.0f * 3.0f;
}

// keys read low (pressed) at the moment: a pin pulled by the DAC board?
static void log_keys()
{
    char line[48];
    int len = snprintf(line, sizeof(line), "KEYS LOW:");
    int n = 0;
    for (int i = 0; i < 10; i++)
    {
        if (!gpio_get(key_pins[i]))
        {
            len += snprintf(line + len, sizeof(line) - len, " GP%u", key_pins[i]);
            n++;
        }
    }
    if (n == 0)
    {
        snprintf(line + len, sizeof(line) - len, " none");
    }
    dlog("%s  VSYS %.2fV", line, vsys());
}

// L push: the load of the player at start-up (200 MHz at 1.15 V, full
// backlight) and the Model B probe on GPIO 24 / 25, with the lowest VSYS
static void load_test()
{
    log_count = 0;
    draw_log();
    dlog("LOAD TEST  VSYS %.2fV", vsys());
    pwm_set_gpio_level(TFT_BL, 100);
    vreg_set_voltage(VREG_VOLTAGE_1_15);
    sleep_ms(2);
    bool clk = set_sys_clock_khz(200000, false);
    spi_set_baudrate(spi0, SPI_FREQUENCY); // the LCD clock follows clk_peri = clk_sys
    dlog("200MHz %s, BL 100%%", clk ? "OK" : "FAIL");
    float vmin = 9.0f;
    uint32_t t0 = time_us_32();
    while (time_us_32() - t0 < 3000000)
    {
        float v = vsys();
        vmin = (v < vmin) ? v : vmin;
    }
    dlog("VSYS min %.2fV (3 s busy)", vmin);
    // Model B probe as the player does it: I2C0 on GPIO 24 / 25, address 0x60
    i2c_init(i2c0, I2C_HZ);
    gpio_set_function(24, GPIO_FUNC_I2C);
    gpio_set_function(25, GPIO_FUNC_I2C);
    gpio_pull_up(24);
    gpio_pull_up(25);
    uint8_t d = 0;
    int r = i2c_read_timeout_us(i2c0, 0x60, &d, 1, false, 2000);
    dlog("GP24/25 probe: %s", (r == 1) ? "ANSWER (Model B!)" : "none (std)");
    i2c_deinit(i2c0);
    gpio_set_function(24, GPIO_FUNC_SIO);
    gpio_set_function(25, GPIO_FUNC_SIO);
    log_keys();
    dlog("still running: OK");
}

static void run_diagnosis()
{
    for (int i = 2; i < 15; i++)
    {
        step_state[i] = st_none;
        draw_step(i);
    }
    log_count = 0;
    draw_log();
    show_reset_reason();

    step_gpio_check();
    if (!scl_high)
    {
        // nothing on the bus can work; keep the result on the screen
        for (int n = 4; n <= 14; n++)
        {
            set_step(n, st_skip);
        }
        set_step(15, st_fail);
        return;
    }
    step_i2c_init();
    step_scan(5);
    bool si = step_si5351_detect();
    if (si)
    {
        step_si5351_config();
        step_clock_init();
        step_clock_status();
    }
    else
    {
        set_step(7, st_skip);
        set_step(8, st_skip);
        set_step(9, st_skip);
    }
    vector<uint8_t> after = step_scan(10);
    // no ES9039 yet: look again every 200 ms for up to 5 s (time since power-on)
    auto has_dac = [](const vector<uint8_t> &v) {
        for (uint8_t a : v)
        {
            if (a >= 0x48 && a <= 0x4B)
            {
                return true;
            }
        }
        return false;
    };
    if (!has_dac(after))
    {
        uint32_t t0 = time_us_32();
        while (!has_dac(after) && (time_us_32() - t0 < 5000000))
        {
            sleep_ms(200);
            after = i2c_bus_scan(*BUS);
        }
        dlog(has_dac(after) ? "DAC appeared at %lums after power-on" : "DAC not found until %lums",
             (unsigned long)(time_us_32() / 1000));
    }
    else
    {
        dlog("DAC there at %lums after power-on", (unsigned long)(time_us_32() / 1000));
    }
    step_chip_id(after);
    if (dac_addr)
    {
        step_dac_reset();
        step_dac_config();
        step_readback();
    }
    else
    {
        set_step(12, st_skip);
        set_step(13, st_skip);
        set_step(14, st_skip);
    }
    bool all_ok = true;
    for (int i = 2; i < 14; i++)
    {
        all_ok &= (step_state[i] == st_ok);
    }
    set_step(15, all_ok ? st_ok : st_warn);
    log_keys();
}

int main()
{
    // 01 CPU INIT: default clock (125 MHz), no overclock
    step_state[0] = st_ok;

    // keys as inputs with pull-ups (R push: run again, L push: load test)
    for (int i = 0; i < 10; i++)
    {
        gpio_init(key_pins[i]);
        gpio_set_dir(key_pins[i], GPIO_IN);
        gpio_pull_up(key_pins[i]);
    }
    adc_init();
    adc_gpio_init(MINUET_PIN_VBAT_SENSE);
    adc_select_input(MINUET_VBAT_ADC_CHANNEL);

    // 02 LCD INIT: before anything on the DAC bus
    tft.init();
    tft.setRotation(1);
    tft.fillScreen(TFT_BLACK);
    gpio_set_function(TFT_BL, GPIO_FUNC_PWM);
    pwm_config cfg = pwm_get_default_config();
    pwm_config_set_wrap(&cfg, 100);
    pwm_init(pwm_gpio_to_slice_num(TFT_BL), &cfg, true);
    pwm_set_gpio_level(TFT_BL, 60);
    step_state[1] = st_ok;

    text_at(0, 0, TFT_WHITE, "PPDZ ES9039SPRO DIAG  (std model)");
    char cpu[41];
    snprintf(cpu, sizeof(cpu), "CPU %lu MHz   R:again  L:load test", (unsigned long)(clock_get_hz(clk_sys) / 1000000));
    text_at(0, 1, TFT_LIGHTGREY, cpu);
    draw_step(0);
    draw_step(1);

    while (true)
    {
        run_diagnosis();
        // alive indicator: the program has not stopped
        uint32_t n = 0;
        while (gpio_get(KEY_R_PUSH))
        {
            if (!gpio_get(KEY_L_PUSH))
            {
                load_test();
                while (!gpio_get(KEY_L_PUSH))
                {
                    sleep_ms(10);
                }
            }
            char t[41];
            snprintf(t, sizeof(t), "running %lus %c", (unsigned long)(time_us_32() / 1000000), "|/-\\"[n++ & 3]);
            text_at(0, 29, TFT_LIGHTGREY, t);
            sleep_ms(250);
        }
        while (!gpio_get(KEY_R_PUSH))
        {
            sleep_ms(10);
        }
    }
}
