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

#pragma once
#include <string>
#include <cstdio>
#include <string.h>
#include <cstring>
using namespace std;

enum dac_type
{
    dac_general_i2s = 0,
    dac_cs4398,
    dac_DacPlusPro,
    dac_pcm512x,
    dac_pcm1795,
    dac_ak449x,
    dac_bd34352,
    dac_es9038q2m,
    dac_es9039q2m,
    dac_es9039spro,
    dac_ak4191,
    dac_bd34301,
};

// master clock family of a sample rate: 24.576 MHz for 48 kHz and everything
// that divides it (8, 12, 16, 24, 32 kHz, 96, 192), 22.5792 MHz for 44.1 kHz
static inline bool rate_is_48k_family(uint32_t rate)
{
    return (rate % 4000) == 0;
}

// set by a DAC parameter that changes who makes BCK / LRCK; core0 sets the
// clocks up again (player_engine.cpp)
extern volatile bool dac_clock_reconfig_request;

class dac
{
public:
    virtual void set_dac_address(uint8_t address);
    virtual void set_i2c_port(i2c_inst_t i2c_port);
    virtual void setup();
    virtual void mute();
    virtual void unmute();
    virtual void set_bit_freq(uint8_t bit, uint32_t freq);
    virtual bool set_volume(uint8_t vol);
    virtual uint8_t get_digital_filter_num();
    virtual string get_digital_filter_strs(uint8_t filter_num);
    virtual void set_digital_filter(int digital_filter);
    virtual string get_digital_filter_text_name();
    virtual dac_type get_dac();

    // ---- v0.4 extensions (default: not supported) ----
    // Output one channel on all of this chip's outputs (dual mono).
    // ch: 0 = left, 1 = right. Returns false when the chip cannot do it.
    virtual bool set_mono(int ch) { (void)ch; return false; }
    virtual bool can_mono() { return false; }
    // Extra adjustable parameters shown in the DAC menu (e.g. THD compensation)
    virtual int get_param_num() { return 0; }
    virtual string get_param_name(int i) { (void)i; return ""; }
    virtual int get_param_min(int i) { (void)i; return 0; }
    virtual int get_param_max(int i) { (void)i; return 0; }
    virtual int get_param_default(int i) { (void)i; return 0; }
    virtual void set_param(int i, int value) { (void)i; (void)value; }
    // text shown in the DAC menu for a parameter value
    virtual string get_param_value_str(int i, int value)
    {
        (void)i;
        char buf[12];
        snprintf(buf, sizeof(buf), "%+6d", value);
        return buf;
    }
    // called after the master clock (Si5351 etc.) has been changed
    virtual void after_clock_change() {}
    // a short note for the DAC menu (one line; scrolls when long)
    virtual string get_param_note(int i) { (void)i; return ""; }
    // menu position -> parameter index (the saved order stays the same)
    virtual int get_param_order(int pos) { return pos; }
    // the DAC makes BCK / LRCK itself (master): the clock generator gives
    // the master clock only
    virtual bool bck_lrck_from_dac() { return false; }
    // dual mono: a parameter that only one of the two chips may take
    virtual bool param_first_chip_only(int i) { (void)i; return false; }
    // a right channel parameter: the index of the left one it belongs to
    // (settings saved before the channels were separate have only that one)
    virtual int get_param_left_of(int i) { (void)i; return -1; }

    virtual ~dac() = default;
};