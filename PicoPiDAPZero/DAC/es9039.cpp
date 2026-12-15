/* 
 * The MIT License (MIT)
 *
 * Copyright (c) 2022 nzc21489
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

// See es9039.h: this driver is a skeleton until the register map is checked
// against the ES9039Q2M / ES9039SPRO datasheets.

#include "es9039.h"
#include "pico_i2c.h"
#include "pico/stdlib.h"

// 0xFF = unknown (writes to unknown registers are skipped)
static const es9039::regmap es9039q2m_map = {
    /* chip_id_reg    */ 0xFF, // TODO
    /* chip_id_value  */ 0x00, // TODO
    /* system_reg     */ 0xFF, // TODO
    /* input_reg      */ 0xFF, // TODO
    /* input_value    */ 0x00, // TODO
    /* filter_reg     */ 0xFF, // TODO
    /* filter_shift   */ 0,    // TODO
    /* filter_mask    */ 0x00, // TODO
    /* mute_reg       */ 0xFF, // TODO
    /* mute_bit       */ 0,    // TODO
    /* volume_ch1_reg */ 74,
    /* volume_ch2_reg */ 75,
};

static const es9039::regmap es9039spro_map = {
    /* chip_id_reg    */ 0xFF, // TODO
    /* chip_id_value  */ 0x00, // TODO
    /* system_reg     */ 0xFF, // TODO
    /* input_reg      */ 0xFF, // TODO
    /* input_value    */ 0x00, // TODO
    /* filter_reg     */ 0xFF, // TODO
    /* filter_shift   */ 0,    // TODO
    /* filter_mask    */ 0x00, // TODO
    /* mute_reg       */ 0xFF, // TODO
    /* mute_bit       */ 0,    // TODO
    /* volume_ch1_reg */ 0xFF, // TODO
    /* volume_ch2_reg */ 0xFF, // TODO
};

es9039::es9039(variant v) : chip(v)
{
    map = (v == es9039spro_variant) ? &es9039spro_map : &es9039q2m_map;
}

bool es9039::detect(i2c_inst_t port, uint8_t address, variant *found)
{
    const es9039::regmap *maps[2] = {&es9039q2m_map, &es9039spro_map};
    for (int i = 0; i < 2; i++)
    {
        if (maps[i]->chip_id_reg == 0xFF)
        {
            continue; // unknown until the datasheet is checked
        }
        uint8_t id = 0;
        if (read_i2c(port, address, maps[i]->chip_id_reg, &id) >= 0 && id == maps[i]->chip_id_value)
        {
            *found = (i == 0) ? es9039q2m_variant : es9039spro_variant;
            return true;
        }
    }
    return false;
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
    if (map->input_reg != 0xFF)
    {
        write_i2c(dac_i2c_port, dac_address, map->input_reg, map->input_value);
    }
    set_volume(0);
    unmute();
}

void es9039::mute()
{
    if (map->mute_reg == 0xFF)
    {
        return;
    }
    uint8_t v = 0;
    read_i2c(dac_i2c_port, dac_address, map->mute_reg, &v);
    write_i2c(dac_i2c_port, dac_address, map->mute_reg, v | (1u << map->mute_bit));
}

void es9039::unmute()
{
    if (map->mute_reg == 0xFF)
    {
        return;
    }
    uint8_t v = 0;
    read_i2c(dac_i2c_port, dac_address, map->mute_reg, &v);
    write_i2c(dac_i2c_port, dac_address, map->mute_reg, v & ~(1u << map->mute_bit));
}

void es9039::set_bit_freq(uint8_t bit, uint32_t freq)
{
    (void)bit;
    (void)freq;
}

bool es9039::set_volume(uint8_t vol)
{
    if (map->volume_ch1_reg == 0xFF)
    {
        return false; // fall back to the software volume
    }
    // TODO: confirm 0.5 dB / step and 0 = 0 dB for the ES9039 family
    uint8_t att = (vol == 0) ? 0xFF : (uint8_t)((100 - (vol > 100 ? 100 : vol)) * 2);
    write_i2c(dac_i2c_port, dac_address, map->volume_ch1_reg, att);
    write_i2c(dac_i2c_port, dac_address, map->volume_ch2_reg, att);
    return true;
}

uint8_t es9039::get_digital_filter_num()
{
    return digital_filter_num;
}

string es9039::get_digital_filter_strs(uint8_t filter_num)
{
    (void)filter_num;
    return "";
}

void es9039::set_digital_filter(int filter_num)
{
    (void)filter_num;
}

string es9039::get_digital_filter_text_name()
{
    return (chip == es9039spro_variant) ? "digital_filter_ES9039SPRO.txt" : "digital_filter_ES9039Q2M.txt";
}

dac_type es9039::get_dac()
{
    return (chip == es9039spro_variant) ? dac_es9039spro : dac_es9039q2m;
}
