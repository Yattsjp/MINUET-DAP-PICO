// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Bunaudio (bunashimezy)
/*
 * Master clock of the I2S bus.
 *
 * An Si5340 with a frequency plan for the rate is used when present,
 * otherwise the Si5351A. The Si5351A outputs are wired differently on the
 * board (internal) and on an external clock board:
 *
 *              CLK0          CLK1          CLK2
 *   internal   MCLK (inv.)   BCK (inv.)    LRCK
 *   external   LRCK          BCK (inv.)    MCLK (inv.)
 *
 * (si5351_set_clock() takes a negative frequency for an inverted output.)
 * A PCM512x is the clock master itself: the Si5351A outputs are switched off.
 * On the Model B the on-board Si5351A is on its own pins of the I2C block;
 * the DAC pins are the normal state of the bus.
 */
#include "player_internal.h"
#include "i2c_devices.h"
#include "pico_i2c.h"
#include "si5351.h"
#include "si5340.h"

static const uint8_t si5351_address = 0x60;

static void bus_pins(uint8_t sda, uint8_t scl)
{
    i2c_inst_t port = get_i2c_port(sda, scl);
    setup_i2c(sda, scl, port);
}

static void si5351_outputs(uint32_t rate, bool external_board, bool mclk_only)
{
    if (rate == 0)
    {
        si5351_set_clock(si5351_i2c_port, si5351_address, 0, 0, 0);
        return;
    }
    int lrck = (int)rate;
    int bck = (int)(rate * 64);
    int mclk = (int)(rate_is_48k_family(rate) ? mclk_48k : mclk_44_1k);
    if (mclk_only)
    {
        // the DAC is the I2S master: BCK / LRCK outputs off (high impedance)
        if (external_board)
        {
            si5351_set_clock(si5351_i2c_port, si5351_address, 0, 0, -mclk);
        }
        else
        {
            si5351_set_clock(si5351_i2c_port, si5351_address, -mclk, 0, 0);
        }
        return;
    }
    if (external_board)
    {
        si5351_set_clock(si5351_i2c_port, si5351_address, lrck, -bck, -mclk);
    }
    else
    {
        si5351_set_clock(si5351_i2c_port, si5351_address, -mclk, -bck, lrck);
    }
}

// Master clock for `sample_rate` (0 = off)
void set_si5351(uint32_t sample_rate)
{
    I2cLock lock; // no other I2C access while the clocks (and pins) change
    bool dac_is_master = (dac1 != NULL) && (dac1->get_dac() == dac_pcm512x);

    si5340_set_mclk_44k(mclk_44_1k);
    if ((si5340_address != 0) && si5340_has_plans() &&
        si5340_set_rate(si5340_port, si5340_address, dac_is_master ? 0 : sample_rate))
    {
        return;
    }

    uint32_t rate = dac_is_master ? 0 : sample_rate;
    bool external_board = external_si5351 && !dac_is_master;
    if (board_model_b)
    {
        // on-board Si5351A on its own pins, a clock board on the DAC pins
        bus_pins(external_board ? sda_pin : sda_pin2, external_board ? scl_pin : scl_pin2);
    }
    bool mclk_only = (dac1 != NULL) && dac1->bck_lrck_from_dac();
    si5351_outputs(rate, external_board, mclk_only);
    if (board_model_b)
    {
        bus_pins(sda_pin, scl_pin);
    }
}
