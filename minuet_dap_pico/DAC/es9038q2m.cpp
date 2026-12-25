/* 
 * The MIT License (MIT)
 *
 * Copyright (c) 2022 nzc21489
 * Copyright (c) 2026 Bunaudio (bunashimezy)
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

#include "es9038q2m.h"
#include "pico_i2c.h"
#include "pico/stdlib.h"

es9038q2m::es9038q2m()
{
}

void es9038q2m::set_dac_address(uint8_t address)
{
    dac_address = address;
}

void es9038q2m::set_i2c_port(i2c_inst_t i2c_port)
{
    dac_i2c_port = i2c_port;
}

void es9038q2m::setup()
{
    // soft reset to power-on defaults
    write_i2c(dac_i2c_port, dac_address, 0, 0x01);
    sleep_ms(10);
    write_i2c(dac_i2c_port, dac_address, 0, 0x00);

    // mute while configuring
    reg7 = 0x01;
    write_i2c(dac_i2c_port, dac_address, 7, reg7);

    // serial (PCM) input, auto select off, I2S, 32 bit slots (BCK = 64 fs)
    write_i2c(dac_i2c_port, dac_address, 1, 0b10000000);

    set_volume(0);

    unmute();
}

void es9038q2m::mute()
{
    reg7 |= 0x01;
    write_i2c(dac_i2c_port, dac_address, 7, reg7);
}

void es9038q2m::unmute()
{
    reg7 &= ~0x01;
    write_i2c(dac_i2c_port, dac_address, 7, reg7);
}

void es9038q2m::set_bit_freq(uint8_t bit, uint32_t freq)
{
    // always 32 bit slots; the DPLL follows the sample rate
    (void)bit;
    (void)freq;
}

bool es9038q2m::set_volume(uint8_t vol)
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
        att = (uint8_t)((100 - vol) * 2); // 0.5 dB units
    }
    write_i2c(dac_i2c_port, dac_address, 15, att);
    write_i2c(dac_i2c_port, dac_address, 16, att);
    return true;
}

uint8_t es9038q2m::get_digital_filter_num()
{
    return digital_filter_num;
}

string es9038q2m::get_digital_filter_strs(uint8_t filter_num)
{
    if (filter_num >= digital_filter_num)
    {
        return "";
    }
    return digital_filter_strs[filter_num];
}

void es9038q2m::set_digital_filter(int filter_num)
{
    if ((filter_num < 0) || (filter_num >= digital_filter_num))
    {
        return;
    }
    reg7 = (uint8_t)((reg7 & 0x1F) | (digital_filter_codes[filter_num] << 5));
    write_i2c(dac_i2c_port, dac_address, 7, reg7);
}

string es9038q2m::get_digital_filter_text_name()
{
    return digital_filter_text;
}

dac_type es9038q2m::get_dac()
{
    return dac_es9038q2m;
}

bool es9038q2m::set_mono(int ch)
{
    // both DACs take the same input channel
    uint8_t reg2 = 0;
    read_i2c(dac_i2c_port, dac_address, 2, &reg2);
    uint8_t sel = (ch == 0) ? 0b00 : 0b01;
    mono_ch = sel;
    reg2 = (uint8_t)((reg2 & 0xF0) | (sel << 2) | sel);
    write_i2c(dac_i2c_port, dac_address, 2, reg2);
    return true;
}

void es9038q2m::set_param(int i, int value)
{
    if ((mono_ch >= 0) && ((i >= 2) != (mono_ch == 1)))
    {
        return; // the value of the other chip
    }
    if (value < -32768)
    {
        value = -32768;
    }
    if (value > 32767)
    {
        value = 32767;
    }
    uint16_t v = (uint16_t)(int16_t)value;
    uint8_t reg = (i & 1) ? 24 : 22;
    write_i2c(dac_i2c_port, dac_address, reg, (uint8_t)(v & 0xFF));
    write_i2c(dac_i2c_port, dac_address, reg + 1, (uint8_t)(v >> 8));
}
