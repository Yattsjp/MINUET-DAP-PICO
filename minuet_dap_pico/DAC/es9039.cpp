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

#include "es9039.h"
#include "pico_i2c.h"
#include "pico/stdlib.h"

#define REG_SYSTEM_CONFIG 0
#define REG_SYS_MODE_CONFIG 1
#define REG_DPLL_BW 29
#define REG_CLOCK_CONFIG 4
#define REG_INPUT_SELECTION 57
#define INPUT_SELECTION_DEFAULT 0x40
#define PCM_MASTER_MODE 0x10

extern uint32_t mclk_44_1k, mclk_48k;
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

    // ENABLE_SYS_CLK, TDM (= PCM I2S) decoder on: default 0xB1 (ASYNC);
    // 0xF1 with SYNC_MODE (the master clock comes from the same generator
    // as BCK / LRCK: synchronous, AUTO_FS_DETECT sets the clock ratio)
    write(REG_SYS_MODE_CONFIG, sys_mode_value());
    // DPLL bandwidth (ASYNC mode)
    write(REG_DPLL_BW, (uint8_t)(dpll_bw << 4));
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

// master mode: BCK = MCLK / (MASTER_BCK_DIV + 1) = 64 fs (32-bit slots)
void es9039::write_master_divider()
{
    uint32_t mclk = rate_is_48k_family(rate) ? mclk_48k : mclk_44_1k;
    uint32_t div = (rate > 0) ? mclk / (rate * 64) : 8;
    if (div < 1)
    {
        div = 1;
    }
    if (div > 256)
    {
        div = 256;
    }
    write(REG_CLOCK_CONFIG, (uint8_t)(div - 1));
}

void es9039::set_bit_freq(uint8_t bit, uint32_t freq)
{
    // 32 bit I2S slots; ASYNC: the DPLL follows the sample rate, SYNC: the
    // clock ratio is found by AUTO_FS_DETECT
    (void)bit;
    rate = freq;
    if (!master_mode)
    {
        // slave: stop driving BCK / LRCK before the clock generator does
        write(REG_INPUT_SELECTION, INPUT_SELECTION_DEFAULT);
    }
    write_master_divider();
}

// the clock generator gives only the master clock now (its BCK / LRCK
// outputs are off): BCK / LRCK come from the DAC from here
void es9039::after_clock_change()
{
    if (master_mode)
    {
        write_master_divider();
        write(REG_INPUT_SELECTION, INPUT_SELECTION_DEFAULT | PCM_MASTER_MODE);
    }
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
    mono_ch = slot;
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

string es9039::get_param_name(int i)
{
    switch (i)
    {
    case param_master:
        return "I2S clock";
    case param_thd_c2_l:
        return "THD C2 L";
    case param_thd_c2_r:
        return "THD C2 R";
    case param_thd_c3_l:
        return "THD C3 L";
    case param_thd_c3_r:
        return "THD C3 R";
    case param_sync:
        return "Clock mode";
    default:
        return "DPLL bandwidth";
    }
}

int es9039::get_param_min(int i)
{
    return (i == param_sync || i == param_master) ? 0 : (i == param_dpll_bw) ? 1 : -32768;
}

int es9039::get_param_max(int i)
{
    return (i == param_sync || i == param_master) ? 1 : (i == param_dpll_bw) ? 15 : 32767;
}

int es9039::get_param_default(int i)
{
    return (i == param_dpll_bw) ? 4 : 0;
}

string es9039::get_param_value_str(int i, int value)
{
    char buf[16];
    if (i == param_sync)
    {
        return value ? "SYNC" : "ASYNC (DPLL)";
    }
    if (i == param_master)
    {
        return value ? "Master (DAC)" : "Slave";
    }
    if (i == param_dpll_bw)
    {
        snprintf(buf, sizeof(buf), (value == 4) ? "%d (default)" : "%d", value);
        return buf;
    }
    snprintf(buf, sizeof(buf), "%+6d", value);
    return buf;
}

string es9039::get_param_note(int i)
{
    switch (i)
    {
    case param_master:
        return "Master：DACがBCK・LRCKを作る。鳴らないときはSlaveに戻す";
    case param_sync:
        return "ASYNC：DPLLで揺れを吸収／SYNC：MCLKで直接変換";
    case param_dpll_bw:
        return "小さいほど揺れを除く（ASYNC時）。途切れたら数字を上げる";
    default:
        return "";
    }
}

// menu order: I2S clock, clock mode, DPLL, then the THD compensation
int es9039::get_param_order(int pos)
{
    static const int order[param_count] = {param_master, param_sync, param_dpll_bw,
                                           param_thd_c2_l, param_thd_c2_r, param_thd_c3_l, param_thd_c3_r};
    return (pos >= 0 && pos < param_count) ? order[pos] : pos;
}

// a clock setting changed while playing: the outputs are muted around it
// (the mute state before is put back)
void es9039::change_quietly(uint8_t reg, uint8_t value)
{
    uint8_t mute_before = 0;
    bool known = (read_i2c(dac_i2c_port, dac_address, REG_DAC_MUTE, &mute_before) == 1);
    write(REG_DAC_MUTE, (channels == 8) ? 0xFF : 0x03);
    sleep_ms(20);
    write(reg, value);
    sleep_ms(50); // the DPLL / SRC locks again
    write(REG_DAC_MUTE, known ? mute_before : 0x00);
}

void es9039::set_param(int i, int value)
{
    if (i == param_master)
    {
        bool m = (value != 0);
        if (m != master_mode)
        {
            master_mode = m;
            dac_clock_reconfig_request = true; // core0 sets the clocks up again
        }
        return;
    }
    if (i == param_sync)
    {
        bool s = (value != 0);
        if (s != sync_mode)
        {
            sync_mode = s;
            change_quietly(REG_SYS_MODE_CONFIG, sys_mode_value());
        }
        return;
    }
    if (i == param_dpll_bw)
    {
        uint8_t bw = (uint8_t)((value < 1) ? 1 : (value > 15) ? 15 : value);
        if (bw != dpll_bw)
        {
            dpll_bw = bw;
            change_quietly(REG_DPLL_BW, (uint8_t)(dpll_bw << 4));
        }
        return;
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
    bool right = (get_param_left_of(i) >= 0);
    bool c2 = (i == param_thd_c2_l) || (i == param_thd_c2_r);
    uint8_t base = c2 ? REG_THD_C2 : REG_THD_C3;
    for (uint8_t ch = 0; ch < channels; ch++)
    {
        // CH1, 3, 5, 7 are the left channel and CH2, 4, 6, 8 the right one;
        // in dual mono all channels of a chip are its side
        bool ch_right = (mono_ch >= 0) ? (mono_ch == 1) : ((ch & 1) != 0);
        if (ch_right != right)
        {
            continue;
        }
        // multi-byte registers: LSB first, latched when the MSB is written
        write(base + ch * 2, (uint8_t)(v & 0xFF));
        write(base + ch * 2 + 1, (uint8_t)(v >> 8));
    }
}
