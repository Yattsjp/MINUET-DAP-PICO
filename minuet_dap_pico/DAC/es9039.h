// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Bunaudio (bunashimezy)
/*
 * ESS ES9039Q2M (2 ch) / ES9039SPRO (8 ch) driver for Pico Pi DAP Zero
 *
 * From the datasheets:
 *   ES9039Q2M  Product Datasheet v0.2.2
 *   ES9039MSPRO & ES9039SPRO Product Datasheet v0.4.0
 *
 * I2C address 0x48..0x4B (ADDR1/ADDR0), MODE pin = 0 (I2C).
 * Registers can only be accessed while the master clock is running.
 *
 *   reg 0    SYSTEM CONFIG   [7] SOFT_RESET, [1] DAC_MODE (enable analog)
 *                            SPRO: [5:4] CH78_SEL, [3] CH56_SEL, [2] CH34_SEL
 *   reg 64.. CH1/CH2 (TDM) slot select  [4:0] slot - 1  (dual mono)
 *   reg 74.. VOLUME CHn      0.5 dB / step, 0 = 0 dB, 255 = -127.5 dB
 *   reg 86   DAC MUTE        one bit per channel
 *   reg 88   FILTER SHAPE    [2:0], [7:3] reserved = 0b10111
 *   reg 91.. THD C2          16-bit signed per channel, LSB first
 *   reg 107..THD C3          16-bit signed per channel, LSB first
 *   reg 225  CHIP ID         Q2M 0x63, SPRO 0x50, MSPRO 0x52
 *   reg 1    SYS MODE CONFIG [6] SYNC_MODE (0 ASYNC: DPLL + SRC, 1 SYNC)
 *   reg 4    MASTER_BCK_DIV  BCK = MCLK / (value + 1) in master mode
 *   reg 57   INPUT SELECTION [4] PCM_MASTER_MODE: BCK out on DATA_CLK, WS on DATA1
 *            (default 0x40: [6] DSD fault detection)
 *   reg 29   DPLL BW         [7:4] (SPRO: bits 31:28 of reg 29-26), 1 lowest,
 *                            4 default, 15 highest
 *
 * ES9039SPRO is used as a stereo DAC with all 8 outputs driven: CH3..CH8
 * take the CH1/CH2 interpolation paths (reg 0 CHxx_SEL), so odd outputs
 * carry the left channel and even outputs the right channel. In dual mono
 * every output of a chip carries the same channel.
 */
#ifndef ES9039_H
#define ES9039_H

#include "stdint.h"
#include <string>
#include "hardware/i2c.h"
#include "dac.h"

using namespace std;

#define ES9039Q2M_CHIP_ID 0x63
#define ES9039SPRO_CHIP_ID 0x50
#define ES9039MSPRO_CHIP_ID 0x52

class es9039 : public dac
{
public:
    enum variant
    {
        es9039q2m_variant,
        es9039spro_variant,
    };

    explicit es9039(variant v = es9039q2m_variant);

    // reads reg 225; true for ES9039Q2M / ES9039SPRO / ES9039MSPRO
    static bool detect(i2c_inst_t port, uint8_t address, variant *found);

    void set_dac_address(uint8_t address) override;
    void set_i2c_port(i2c_inst_t i2c_port) override;
    void setup() override;
    void mute() override;
    void unmute() override;
    void set_bit_freq(uint8_t bit, uint32_t freq) override;
    bool set_volume(uint8_t vol) override;
    uint8_t get_digital_filter_num() override;
    string get_digital_filter_strs(uint8_t filter_num) override;
    void set_digital_filter(int filter_num) override;
    string get_digital_filter_text_name() override;
    dac_type get_dac() override;

    bool set_mono(int ch) override;
    bool can_mono() override { return true; }
    // THD compensation C2 / C3 (left, right), clock mode (0 ASYNC, 1 SYNC),
    // DPLL bandwidth (1..15, used in ASYNC mode), I2S master. This is the
    // order in the settings file: new ones go to the end.
    enum
    {
        param_thd_c2_l,
        param_thd_c3_l,
        param_sync,
        param_dpll_bw,
        param_master,
        param_thd_c2_r,
        param_thd_c3_r,
        param_count
    };
    int get_param_num() override { return param_count; }
    string get_param_name(int i) override;
    int get_param_min(int i) override;
    int get_param_max(int i) override;
    int get_param_default(int i) override;
    string get_param_value_str(int i, int value) override;
    string get_param_note(int i) override;
    int get_param_order(int pos) override;
    int get_param_left_of(int i) override
    {
        return (i == param_thd_c2_r) ? param_thd_c2_l : (i == param_thd_c3_r) ? param_thd_c3_l : -1;
    }
    bool bck_lrck_from_dac() override { return master_mode; }
    bool param_first_chip_only(int i) override { return i == param_master; }
    void after_clock_change() override;
    void set_param(int i, int value) override;

private:
    variant chip;
    uint8_t channels;
    bool sync_mode = false;
    uint8_t dpll_bw = 4;
    bool master_mode = false;
    int mono_ch = -1; // dual mono: 0 = this chip is left, 1 = right
    uint32_t rate = 44100;
    void write_master_divider();
    uint8_t sys_mode_value() const { return sync_mode ? 0xF1 : 0xB1; }
    void change_quietly(uint8_t reg, uint8_t value);
    uint8_t dac_address = 0x48;
    i2c_inst_t dac_i2c_port = *i2c0;
    void write(uint8_t reg, uint8_t value);
};

#endif // ES9039_H
