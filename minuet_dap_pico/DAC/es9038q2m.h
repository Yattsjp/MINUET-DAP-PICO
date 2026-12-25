// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Bunaudio (bunashimezy)
/*
 * ESS ES9038Q2M (SABRE32 2ch) driver for Pico Pi DAP Zero
 *
 * Register map: ES9038Q2M datasheet / SABRE_I2C_Controller (InfinityMod)
 *   reg 0   system           [0] soft_reset
 *   reg 1   input config     [1:0] input_select, [3:2] auto_select,
 *                            [5:4] serial_mode (00 = I2S), [7:6] serial_length (10 = 32 bit)
 *   reg 7   filter / mute    [7:5] filter_shape, [0] mute
 *   reg 2   mixing           [1:0] ch1_mix_sel, [3:2] ch2_mix_sel (00 = ch1, 01 = ch2)
 *   reg 22/23 THD comp C2    16-bit signed, LSB first
 *   reg 24/25 THD comp C3    16-bit signed, LSB first
 *   reg 15  volume ch1       0.5 dB / step, 0 = 0 dB, 255 = -127.5 dB
 *   reg 16  volume ch2
 *   reg 64  chip id / status [7:2] chip_id, [0] DPLL lock (read only)
 * I2C address 0x48 (ADDR low) or 0x49 (ADDR high)
 */
#ifndef ES9038Q2M_H
#define ES9038Q2M_H

#include "stdint.h"
#include <string>
#include "hardware/i2c.h"
#include "dac.h"

using namespace std;

#define ES9038Q2M_CHIP_ID 0x1C // reg 64 bits [7:2] (= 0x70 >> 2)

class es9038q2m : public dac
{
private:
    uint8_t dac_address = 0x48;
    i2c_inst_t dac_i2c_port = *i2c0;
    uint8_t reg7 = 0x00; // filter shape + mute
    int mono_ch = -1;    // dual mono: 0 = this chip is left, 1 = right
    const string digital_filter_text = "digital_filter_ES9038Q2M.txt";
    static const uint8_t digital_filter_num = 7;
    // filter_shape codes (101 is reserved)
    const uint8_t digital_filter_codes[7] = {0b000, 0b001, 0b010, 0b011, 0b100, 0b110, 0b111};
    const string digital_filter_strs[7] = {
        "      Linear phase fast",
        "      Linear phase slow",
        "     Minimum phase fast",
        "     Minimum phase slow",
        "       Apodizing fast",
        " Hybrid (corr. min) fast",
        "         Brick wall"};

public:
    void set_dac_address(uint8_t address);
    void set_i2c_port(i2c_inst_t i2c_port);
    void setup();
    void mute();
    void unmute();
    void set_bit_freq(uint8_t bit, uint32_t freq);
    bool set_volume(uint8_t vol);
    uint8_t get_digital_filter_num();
    string get_digital_filter_strs(uint8_t filter_num);
    void set_digital_filter(int filter_num);
    string get_digital_filter_text_name();
    dac_type get_dac();
    es9038q2m();

    bool set_mono(int ch);
    bool can_mono() { return true; }
    // one C2 / C3 for the whole chip: left and right can be set separately
    // only with two chips (dual mono). 0 / 1: C2 / C3 (left), 2 / 3: right
    int get_param_num() { return (mono_ch >= 0) ? 4 : 2; }
    string get_param_name(int i)
    {
        string name = (i & 1) ? "THD C3" : "THD C2";
        return (mono_ch < 0) ? name : name + ((i >= 2) ? " R" : " L");
    }
    int get_param_order(int pos) override { return (mono_ch < 0) ? pos : ((pos & 1) << 1) | (pos >> 1); }
    int get_param_left_of(int i) override { return (i >= 2) ? i - 2 : -1; }
    int get_param_min(int i) { (void)i; return -32768; }
    int get_param_max(int i) { (void)i; return 32767; }
    void set_param(int i, int value);
};

#endif // ES9038Q2M_H
