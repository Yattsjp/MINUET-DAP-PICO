// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Bunaudio (bunashimezy)
/*
 * AKM AK4191 (digital delta-sigma modulator) driver for Pico Pi DAP Zero
 * Drives an AK4499EX / AK4498EX (multi-bit DAC) through the MBD7-1 lines.
 *
 * From the AK4191EQ datasheet (Rev. 2022/01):
 *   I2C address 0b00100 CAD1 CAD0 (0x10..0x13), fast mode 400 kHz
 *   00H Control 1  DUAL EXDF MUTES[1:0] DIF[2:0] RSTN   DIF 111 = 32-bit I2S
 *   01H Control 2  - - SSLOW SD SLOW DEM[1:0] SMUTE     default 0x12
 *   03H/04H ATT    0xFF = 0 dB, 0.5 dB / step, 0x00 = mute
 *   05H Control 4  INVL INVR SELLR MONO DFS[2:0] MSN
 *   07H Control 5  ATS[1:0] 0 GC[3:0] SYNCE             default 0x01
 *   08H Control 6  BCKS[1:0] MCKOE MCKDV MCKS[1:0] FS32K PMPLL
 *   0AH Control 7  TDM[1:0] SDS[2:0] 0 OSTME ISTME
 *   0CH DSMI/O     DSMIFS MBDZ DSMSEL[1:0] 0 OBIT[1:0] OSR
 *   10H            must be set to 0x21
 * Power up: registers, PMPLL = 1, wait >= 5 ms, RSTN = 1.
 * MCLK may only change while PMPLL = 0. DSMSEL / OBIT only while PMPLL = 0
 * or RSTN = 0.
 *
 * AK4499EX (data sheet 2022/07): in register control mode (PSN pin = L) it is
 * an I2C device of its own at 0x10..0x13 as well, and muted after power on:
 *   00H MSTBN VTSEL OSR STME LSELN RSELN STBY MUTEN   default 0x00
 *       STME 1: multi-bit stereo, MUTEN 1: normal operation
 *   01H SC 0 0 0 0 0 INVL INVR                        default 0x00
 *   02H DSEL[3:0] 0 0 0 TST      DSEL must be written as 0100
 *   nothing may be written from 03H on
 * MCLK is 1 or 2 times BCK. MCLK changes and mode settings while muted,
 * > 77 us after MUTEN = 0; MUTEN = 0 for at least 100 us.
 * In pin control mode it is not on the bus and needs nothing.
 */
#ifndef AK4191_H
#define AK4191_H

#include "stdint.h"
#include <string>
#include "hardware/i2c.h"
#include "dac.h"

using namespace std;

class ak4191 : public dac
{
public:
    // mclk_44k: MCLK frequency for the 44.1 kHz family (22579200 or 11289600)
    explicit ak4191(uint32_t mclk_44k = 22579200);

    // true when the chip at `address` (0x10..0x13) is an AK4191, not an AK449x
    static bool detect(i2c_inst_t port, uint8_t address);

    // AK4499EX found on the bus (register control mode), set by the scan
    static bool is_ak4499ex(i2c_inst_t port, uint8_t address);
    static uint8_t ex_address[2];
    static int ex_num;

    void set_dac_address(uint8_t address) override;
    void set_i2c_port(i2c_inst_t i2c_port) override;
    void setup() override;
    void mute() override;
    void unmute() override;
    void set_bit_freq(uint8_t bit, uint32_t freq) override;
    void after_clock_change() override;
    bool set_volume(uint8_t vol) override;
    uint8_t get_digital_filter_num() override { return 6; }
    string get_digital_filter_strs(uint8_t filter_num) override;
    void set_digital_filter(int filter_num) override;
    string get_digital_filter_text_name() override { return "digital_filter_AK4191.txt"; }
    dac_type get_dac() override { return dac_ak4191; }

    bool set_mono(int ch) override;
    bool can_mono() override { return true; }

    // 0: output bits (7 = AK4499EX, 6 = AK4498EX), 1: modulator type, 2: gain,
    // 3: sound control of the AK4499EX (when it is on the bus)
    int get_param_num() override { return (ex_num > 0) ? 4 : 3; }
    string get_param_name(int i) override;
    int get_param_min(int i) override;
    int get_param_max(int i) override;
    int get_param_default(int i) override;
    void set_param(int i, int value) override;
    string get_param_value_str(int i, int value) override;

private:
    uint8_t dac_address = 0x10;
    i2c_inst_t dac_i2c_port = *i2c0;
    uint8_t mcks;
    uint8_t reg[0x17];
    int out_bits = 7;
    int dsm_type = 1;
    int gain_index = 1; // 56 % (chip default)
    bool mono = false;
    int mono_ch = 0;
    bool ex_sound = false; // AK4499EX SC bit
    bool running = false;  // the clocks are set up: the AK4499EX may play

    void write(uint8_t r, uint8_t v);
    uint8_t control6(bool pll) const;
    void reset_enter();  // RSTN = 0
    void reset_leave();  // RSTN = 1
    void apply_modulator();
    void ex_setup();
    void ex_mute(bool on);
};

#endif // AK4191_H
