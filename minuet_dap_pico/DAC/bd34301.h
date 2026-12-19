// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Bunaudio (bunashimezy)
/*
 * ROHM BD34301EKV driver, from the datasheet (BD34301EKV Datasheet,
 * Rev.001 2020.07.02, Japanese edition). Not tried on hardware.
 *
 * I2C address 0x1C..0x1F (ADDR2 / ADDR1; 8-bit 38h..3Eh), the same as the
 * BD34352: told apart by the Chip Version register (01h), 01h = BD34301.
 *
 *   00h Software Reset   01h Chip Version (R, 01h)
 *   02h Digital Power    03h Analog Power
 *   04h Clock 1 (MCLK divider)   06h Clock 2 (phase adjust)
 *   10h Audio I/F 1 (0Bh: PCM, I2S, 32 bit)
 *   20h Volume Transition Time   21h / 22h Volume L / R (0.5 dB, DCh = -110 dB, FFh = -inf)
 *   29h Mute Transition Time (08h = 1024/fs)   2Ah Mute (03h = off)
 *   2Fh RAM Clear   30h FIR Filter 1   31h FIR Filter 2   40h Delta Sigma
 *   41h / 42h / 43h / 48h Setting 1..4 = 00h / 34h / B8h / 0Dh
 *   60h / 61h Setting 5 / 6 = 16h (PCM)   D0h / D3h Boot (pop noise prevention)
 *
 * Recommended settings per fs (Table 20):
 *   fs            32k    44.1/48k   88.2/96k  176.4/192k  352.8/384k  705.6/768k
 *   04h Clock 1   03h    02h        00h       00h         00h         00h
 *   30h FIR 1     01h    01h        02h       04h         08h         08h
 *   31h sharp     80h    80h        01h       02h         80h         80h
 *   31h slow      83h    83h        04h       05h         80h         80h
 *   40h DS        02h    02h        11h       11h         11h         01h
 */
#ifndef BD34301_H
#define BD34301_H

#include "stdint.h"
#include <string>
#include "hardware/i2c.h"
#include "dac.h"

using namespace std;

#define BD34301_CHIP_VERSION 0x01

class bd34301 : public dac
{
private:
    static const uint8_t vol_max = 0x00; // 0 dB
    static const uint8_t vol_min = 0xDC; // -110 dB
    uint8_t dac_address = 0x1C;
    uint32_t sampling_rate = 44100;
    uint8_t digital_filter = 0;
    i2c_inst_t dac_i2c_port = *i2c0;
    void write(uint8_t reg, uint8_t value);
    void write_rate_registers(uint32_t freq);

public:
    static bool detect(i2c_inst_t port, uint8_t address);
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
};

#endif // BD34301_H
