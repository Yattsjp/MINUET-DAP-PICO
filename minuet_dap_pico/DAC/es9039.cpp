/* 
 * The MIT License (MIT)
 *
 * Copyright (c) 2022 nzc21489
 * Copyright (c) 2026 bunashimezy (@bushes0)
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 *
 */

#include "es9039.h"
#include "pico_i2c.h"
#include "pico/stdlib.h"

#define REG_SYSTEM_CONFIG 0
#define REG_SYS_MODE_CONFIG 1
#define REG_CH1_SLOT 64
#define REG_CH2_SLOT 65
#define REG_VOLUME_CH1 74
#define REG_DAC_MUTE 86
#define REG_FILTER_SHAPE 88
#define REG_THD_C2 91
#define REG_THD_C3 107
#define REG_CHIP_ID 225

#define FILTER_SHAPE_RESERVED (0b10111 << 3)

// ES9039Q2M: 8 shapes (0..7)
static const uint8_t q2m_filter_codes[8] = {0, 1, 2, 3, 4, 5, 6, 7};
static const char *const q2m_filter_names[8] = {
    "        Minimum phase",
    " Linear fast apodizing",
    "      Linear phase fast",
    "  Linear fast low ripple",
    "      Linear phase slow",
    "     Minimum phase fast",
    "     Minimum phase slow",
    " Min. slow low dispersion"};

// ES9039SPRO: 7 shapes (code 3 does not exist)
static const uint8_t spro_filter_codes[7] = {0, 1, 2, 4, 5, 6, 7};
static const char *const spro_filter_names[7] = {
    "        Minimum phase",
    " Linear fast apodizing",
    "      Linear phase fast",
    "      Linear phase slow",
    "     Minimum phase fast",
    "     Minimum phase slow",
    " Min. slow low dispersion"};

es9039::es9039(variant v) : chip(v)
{
    channels = (v == es9039spro_variant) ? 8 : 2;
}

bool es9039::detect(i2c_inst_t port, uint8_t address, variant *found)
{
    uint8_t id = 0;
    if (read_i2c(port, address, REG_CHIP_ID, &id) != 1)
    {
        return false;
    }
    if (id == ES9039Q2M_CHIP_ID)
    {
        *found = es9039q2m_variant;
        return true;
    }
    if (id == ES9039SPRO_CHIP_ID || id == ES9039MSPRO_CHIP_ID)
    {
        *found = es9039spro_variant;
        return true;
    }
    return false;
}

void es9039::write(uint8_t reg, uint8_t value)
{
    write_i2c(dac_i2c_port, dac_address, reg, value);
}

void es9039::set_dac_address(uint8_t address)
{
    dac_address = address;
}

void es9039::set_i2c_port(i2c_inst_t i2c_port)
{
    dac_i2c_port = i2c_port;
}

void es9039::setup()
{
    // soft reset: every register back to its default
    write(REG_SYSTEM_CONFIG, 0x80);
    sleep_ms(5);
    // the chip can hold the bus for a while after the reset (seen on an
    // ES9039SPRO board: the next write timed out): wait until it answers
    // again, at most 200 ms
    absolute_time_t until = make_timeout_time_ms(200);
    uint8_t id = 0;
    while (!time_reached(until) && read_i2c(dac_i2c_port, dac_address, REG_CHIP_ID, &id) != 1)
    {
        sleep_ms(2);
    }

    // mute while configuring, volume at minimum
    mute();
    set_volume(0);

    // ENABLE_DAC_CLK / SYS_CLK, ASYNC, TDM (= PCM I2S) decoder on: default 0xB1
    write(REG_SYS_MODE_CONFIG, 0xB1);
    // input: PCM slave, I2S, 32 bit slots, 2 slots per frame = defaults

    if (chip == es9039spro_variant)
    {
        // DAC_MODE_REG | CH34_SEL | CH56_SEL | CH78_SEL = ch1/2 path
        write(REG_SYSTEM_CONFIG, 0x02 | 0x04 | 0x08 | 0x20);
    }
    else
    {
        write(REG_SYSTEM_CONFIG, 0x02); // DAC_MODE: analog section on
    }

    unmute();
}

void es9039::mute()
{
    write(REG_DAC_MUTE, (channels == 8) ? 0xFF : 0x03);
}

void es9039::unmute()
{
    write(REG_DAC_MUTE, 0x00);
}

void es9039::set_bit_freq(uint8_t bit, uint32_t freq)
{
    // 32 bit I2S slots, ASYNC mode: the DPLL follows the sample rate
    (void)bit;
    (void)freq;
}

bool es9039::set_volume(uint8_t vol)
{
    // 1 dB per volume step (same scale as the software volume), 0 = mute
    uint8_t att;
    if (vol == 0)
    {
        att = 0xFF;
    }
    else
    {
        if (vol > 100)
        {
            vol = 100;
        }
        att = (uint8_t)((100 - vol) * 2);
    }
    for (uint8_t ch = 0; ch < channels; ch++)
    {
        write(REG_VOLUME_CH1 + ch, att);
    }
    return true;
}

uint8_t es9039::get_digital_filter_num()
{
    return (chip == es9039spro_variant) ? 7 : 8;
}

string es9039::get_digital_filter_strs(uint8_t filter_num)
{
    if (filter_num >= get_digital_filter_num())
    {
        return "";
    }
    return (chip == es9039spro_variant) ? spro_filter_names[filter_num] : q2m_filter_names[filter_num];
}

void es9039::set_digital_filter(int filter_num)
{
    if ((filter_num < 0) || (filter_num >= get_digital_filter_num()))
    {
        return;
    }
    uint8_t code = (chip == es9039spro_variant) ? spro_filter_codes[filter_num] : q2m_filter_codes[filter_num];
    write(REG_FILTER_SHAPE, FILTER_SHAPE_RESERVED | code);
}

string es9039::get_digital_filter_text_name()
{
    return (chip == es9039spro_variant) ? "digital_filter_ES9039SPRO.txt" : "digital_filter_ES9039Q2M.txt";
}

dac_type es9039::get_dac()
{
    return (chip == es9039spro_variant) ? dac_es9039spro : dac_es9039q2m;
}

bool es9039::set_mono(int ch)
{
    uint8_t slot = (ch == 0) ? 0 : 1;
    if (chip == es9039spro_variant)
    {
        // [6:5] line = DATA2 (default), [4:0] slot
        write(REG_CH1_SLOT, slot);
        write(REG_CH2_SLOT, slot);
    }
    else
    {
        // [7:5] DSD source (defaults DATA1 / DATA2), [4:0] slot
        write(REG_CH1_SLOT, (0 << 5) | slot);
        write(REG_CH2_SLOT, (1 << 5) | slot);
    }
    return true;
}

void es9039::set_param(int i, int value)
{
    if (value < -32768)
    {
        value = -32768;
    }
    if (value > 32767)
    {
        value = 32767;
    }
    uint16_t v = (uint16_t)(int16_t)value;
    uint8_t base = (i == 0) ? REG_THD_C2 : REG_THD_C3;
    for (uint8_t ch = 0; ch < channels; ch++)
    {
        // multi-byte registers: LSB first, latched when the MSB is written
        write(base + ch * 2, (uint8_t)(v & 0xFF));
        write(base + ch * 2 + 1, (uint8_t)(v >> 8));
    }
}
