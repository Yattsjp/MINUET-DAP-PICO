// SPDX-License-Identifier: MIT
// Copyright (c) 2026 bunashimezy (@bushes0)
/*
 * Charge control through a PCA9536 (see charger.h).
 */
#include "charger.h"

#include "minuet_dap_pico.h"
#include "pico_i2c.h"
#include "hardware/i2c.h"

bool charger_present = false;
volatile uint8_t charger_state = charge_none;
bool charge_while_playing_off = false;
volatile bool charger_release_request = false;

static const uint8_t pca9536_address = 0x41;
static const uint8_t reg_input = 0, reg_output = 1, reg_config = 3;
static const uint8_t bit_chg_dis = 1u << 0;  // IO0, output
static const uint8_t bit_pgood_n = 1u << 2;  // IO2
static const uint8_t bit_chg_n = 1u << 3;    // IO3

static i2c_inst_t bus;
static bool output_high = false; // charging stopped

static uint32_t now_ms()
{
    return to_ms_since_boot(get_absolute_time());
}

// every transfer is tried up to 3 times (the bus is shared with the Si5351A
// and runs next to the clock lines)
static bool write_reg(uint8_t reg, uint8_t value)
{
    uint8_t b[2] = {reg, value};
    for (int t = 0; t < 3; t++)
    {
        if (i2c_write_timeout_us(&bus, pca9536_address, b, 2, false, 2000) == 2)
        {
            return true;
        }
    }
    return false;
}

static bool read_reg(uint8_t reg, uint8_t *value)
{
    for (int t = 0; t < 3; t++)
    {
        if ((i2c_write_timeout_us(&bus, pca9536_address, &reg, 1, true, 2000) == 1) &&
            (i2c_read_timeout_us(&bus, pca9536_address, value, 1, false, 2000) == 1))
        {
            return true;
        }
    }
    return false;
}

// the output register first, then the direction: IO0 never goes high by
// accident when it becomes an output
static bool configure(bool stop_charging)
{
    if (write_reg(reg_output, stop_charging ? bit_chg_dis : 0) && write_reg(reg_config, 0x0E)) // IO0 out, IO1..3 in
    {
        output_high = stop_charging;
        return true;
    }
    return false;
}

bool charger_probe()
{
#ifdef MINUET_PPDZ
    return false; // the Pico Pi DAP Zero series has no charge control
#endif
    bus = get_i2c_port(sda_pin2, scl_pin2);
    for (int t = 0; t < 3; t++)
    {
        uint8_t v;
        uint8_t reg = reg_input;
        if ((i2c_write_timeout_us(&bus, pca9536_address, &reg, 1, true, 2000) == 1) &&
            (i2c_read_timeout_us(&bus, pca9536_address, &v, 1, false, 2000) == 1))
        {
            return true;
        }
        sleep_ms(10);
    }
    return false;
}

void charger_init()
{
    // the on-board bus is already set up (GPIO 24 / 25)
    if (!charger_probe())
    {
        return; // no expander: the original Model B
    }
    charger_present = true;
    charger_state = configure(false) ? charge_battery : charge_unknown;
}

// charging stopped now? (playing; a pause keeps it stopped for 60 s)
static bool want_stop(uint32_t now)
{
    if (!charge_while_playing_off)
    {
        return false;
    }
    if (usb_dac_mode)
    {
        return true; // like playing (also against ground loops over the cable)
    }
    if (!music_playing)
    {
        return false;
    }
    if (!pause)
    {
        return true;
    }
    return (now - pause_time) < 60000;
}

void charger_service()
{
    if (!charger_present)
    {
        charger_release_request = false;
        return;
    }
    static uint32_t last = 0, checked = 0;
    static bool ok = true;
    uint32_t now = now_ms();
    if (charger_release_request)
    {
        configure(false);
        charger_release_request = false;
        return;
    }
    if ((now - last) < 125)
    {
        return;
    }
    last = now;

    bool stop = want_stop(now);
    if (stop != output_high)
    {
        ok = configure(stop);
    }
    // about once a second: the expander may have been reset on its own (a dip
    // of the supply makes all pins inputs again, and the charger would charge
    // while the screen says it is stopped): read the registers back and write
    // them again if they differ
    if ((now - checked) >= 1000)
    {
        checked = now;
        uint8_t out, cfg;
        if (read_reg(reg_output, &out) && read_reg(reg_config, &cfg))
        {
            ok = true;
            if ((cfg != 0x0E) || ((out & bit_chg_dis) != (stop ? bit_chg_dis : 0)))
            {
                ok = configure(stop);
            }
        }
        else
        {
            ok = false;
        }
    }

    uint8_t in;
    if (!read_reg(reg_input, &in))
    {
        ok = false;
    }
    if (!ok)
    {
        charger_state = charge_unknown;
        return;
    }
    bool usb = !(in & bit_pgood_n);
    bool chg = !(in & bit_chg_n);

    // a charge timer fault makes CHG_N toggle at about 2 Hz: count the changes
    // of the last 3 s (read 8 times a second)
    static bool chg_prev = false;
    static uint32_t toggles[8];
    static int toggle_n = 0;
    if (chg != chg_prev)
    {
        toggles[toggle_n % 8] = now;
        toggle_n++;
        chg_prev = chg;
    }
    int recent = 0;
    for (int i = 0; i < 8 && i < toggle_n; i++)
    {
        if ((now - toggles[i]) < 3000)
        {
            recent++;
        }
    }

    uint8_t st;
    if (!usb)
    {
        st = charge_battery;
    }
    else if (recent >= 4)
    {
        st = charge_fault;
    }
    else if (output_high)
    {
        st = charge_held;
    }
    else
    {
        st = chg ? charge_charging : charge_idle;
    }
    charger_state = st;
}
