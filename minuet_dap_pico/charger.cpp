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
static uint32_t output_written_ms = 0;

static uint32_t now_ms()
{
    return to_ms_since_boot(get_absolute_time());
}

static bool write_reg(uint8_t reg, uint8_t value)
{
    uint8_t b[2] = {reg, value};
    return i2c_write_timeout_us(&bus, pca9536_address, b, 2, false, 2000) == 2;
}

static bool read_input(uint8_t *value)
{
    uint8_t reg = reg_input;
    if (i2c_write_timeout_us(&bus, pca9536_address, &reg, 1, true, 2000) != 1)
    {
        return false;
    }
    return i2c_read_timeout_us(&bus, pca9536_address, value, 1, false, 2000) == 1;
}

static void set_output(bool stop_charging)
{
    // the output register first, then the direction: IO0 never goes high
    // by accident when it becomes an output
    if (write_reg(reg_output, stop_charging ? bit_chg_dis : 0))
    {
        output_high = stop_charging;
        output_written_ms = now_ms();
    }
}

void charger_init()
{
    // the on-board bus is already set up (GPIO 24 / 25)
    bus = get_i2c_port(sda_pin2, scl_pin2);
    uint8_t v = 0;
    if (!read_input(&v))
    {
        return; // no expander: the original Model B
    }
    if (!write_reg(reg_output, 0x00) || !write_reg(reg_config, 0x0E)) // IO0 out, IO1..3 in
    {
        return;
    }
    charger_present = true;
    output_high = false;
    output_written_ms = now_ms();
    charger_state = charge_battery;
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
    static uint32_t last = 0;
    uint32_t now = now_ms();
    if (charger_release_request)
    {
        set_output(false);
        charger_release_request = false;
        return;
    }
    if ((now - last) < 125)
    {
        return;
    }
    last = now;

    bool stop = want_stop(now);
    // written when it changes, and again now and then (in case the expander
    // was reset by a dip of the supply)
    if ((stop != output_high) || ((now - output_written_ms) > 10000))
    {
        set_output(stop);
    }

    uint8_t in;
    if (!read_input(&in))
    {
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
        st = chg ? charge_charging : charge_full;
    }
    charger_state = st;
}
