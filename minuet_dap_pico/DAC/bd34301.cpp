// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Bunaudio (bunashimezy)
// ROHM BD34301EKV driver (see bd34301.h). Not tried on hardware.
#include "bd34301.h"
#include "pico_i2c.h"
#include "pico/stdlib.h"

static const char *const filter_names[2] = {
    "         Sharp roll-off",
    "         Slow roll-off"};

bool bd34301::detect(i2c_inst_t port, uint8_t address)
{
    uint8_t ver = 0;
    return (read_i2c(port, address, 0x01, &ver) == 1) && (ver == BD34301_CHIP_VERSION);
}

void bd34301::write(uint8_t reg, uint8_t value)
{
    write_i2c(dac_i2c_port, dac_address, reg, value);
}

void bd34301::set_dac_address(uint8_t address)
{
    dac_address = address;
}

void bd34301::set_i2c_port(i2c_inst_t i2c_port)
{
    dac_i2c_port = i2c_port;
}

// the registers of Table 20 (recommended settings) for the PCM rate
void bd34301::write_rate_registers(uint32_t freq)
{
    uint8_t clk1, fir1, fir2, ds;
    bool slow = (digital_filter == 1);
    if (freq <= 32000)
    {
        clk1 = 0x03;
        fir1 = 0x01;
        fir2 = slow ? 0x83 : 0x80;
        ds = 0x02;
    }
    else if (freq <= 48000)
    {
        clk1 = 0x02;
        fir1 = 0x01;
        fir2 = slow ? 0x83 : 0x80;
        ds = 0x02;
    }
    else if (freq <= 96000)
    {
        clk1 = 0x00;
        fir1 = 0x02;
        fir2 = slow ? 0x04 : 0x01;
        ds = 0x11;
    }
    else if (freq <= 192000)
    {
        clk1 = 0x00;
        fir1 = 0x04;
        fir2 = slow ? 0x05 : 0x02;
        ds = 0x11;
    }
    else if (freq <= 384000)
    {
        clk1 = 0x00;
        fir1 = 0x08; // FIR bypass
        fir2 = 0x80;
        ds = 0x11;
    }
    else
    {
        clk1 = 0x00;
        fir1 = 0x08;
        fir2 = 0x80;
        ds = 0x01;
    }
    write(0x04, clk1); // Clock 1: MCLK divider
    write(0x06, 0x00); // Clock 2
    write(0x10, 0x0B); // Audio I/F 1: PCM, I2S, 32 bit
    write(0x30, fir1);
    write(0x31, fir2);
    write(0x40, ds);
    write(0x60, 0x16); // Setting 5 (PCM)
    write(0x61, 0x16); // Setting 6 (PCM)
}

// power-up sequence (Table 17); the master clock runs already
void bd34301::setup()
{
    // 1. initial settings, the outputs muted
    write_rate_registers(sampling_rate);
    write(0x12, 0x00); // Audio I/F 2: stereo
    write(0x13, 0x00); // Audio I/F 3: no L/R swap
    write(0x14, 0x00); // output polarity
    write(0x16, 0x02); // DSD filter (default)
    write(0x17, 0x00); // input polarity
    write(0x20, 0x48); // volume transition 1024/fs
    write(0x21, 0xFF); // volume -inf until the player sets it
    write(0x22, 0xFF);
    write(0x29, 0x08); // mute transition 1024/fs (23 ms at 44.1 kHz)
    write(0x33, 0x00); // de-emphasis off
    write(0x34, 0x00);
    write(0x41, 0x00); // Setting 1..4
    write(0x42, 0x34);
    write(0x43, 0xB8);
    write(0x48, 0x0D);
    // 2. software reset off, 3. digital power on
    write(0x00, 0x01);
    write(0x02, 0x01);
    // 4. pop noise prevention
    write(0xD0, 0x6A);
    write(0xD3, 0x10);
    write(0xD3, 0x00);
    write(0xD0, 0x00);
    // 5. analog power on (at least 10 us after step 4)
    sleep_us(20);
    write(0x03, 0x01);
    // 6., 7. RAM clear
    write(0x2F, 0x80);
    write(0x2F, 0x00);
    // 8. mute off
    write(0x2A, 0x03);
}

void bd34301::mute()
{
    write(0x2A, 0x00);
}

void bd34301::unmute()
{
    write(0x2A, 0x03);
}

// mode switching sequence (Table 19, PCM to PCM); also used for a new
// digital filter (the FIR setting takes effect at the RAM clear)
void bd34301::set_bit_freq(uint8_t bit, uint32_t freq)
{
    (void)bit;
    // 1. mute on, and wait for the mute transition (1024/fs at the old rate)
    write(0x2A, 0x00);
    uint32_t old = (sampling_rate >= 8000) ? sampling_rate : 44100;
    sleep_ms(1024u * 1000u / old + 10);
    // 2. digital power off, 3. software reset on
    write(0x02, 0x00);
    write(0x00, 0x00);
    // 4. mode switching
    sampling_rate = freq;
    write_rate_registers(freq);
    // 5. software reset off, 6. digital power on
    write(0x00, 0x01);
    write(0x02, 0x01);
    // 7., 8. RAM clear
    write(0x2F, 0x80);
    write(0x2F, 0x00);
    sleep_ms(5);
    // 9. mute off
    write(0x2A, 0x03);
}

bool bd34301::set_volume(uint8_t vol)
{
    uint8_t v;
    if (vol == 0)
    {
        v = 0xFF; // -inf
    }
    else
    {
        if (vol > 100)
        {
            vol = 100;
        }
        v = (uint8_t)(vol_min - ((vol_min - vol_max) * vol / 100));
    }
    write(0x21, v);
    write(0x22, v);
    return true;
}

uint8_t bd34301::get_digital_filter_num()
{
    return 2;
}

string bd34301::get_digital_filter_strs(uint8_t filter_num)
{
    return (filter_num < 2) ? filter_names[filter_num] : "";
}

void bd34301::set_digital_filter(int filter_num)
{
    if ((filter_num >= 0) && (filter_num < 2))
    {
        digital_filter = (uint8_t)filter_num;
        set_bit_freq(32, sampling_rate);
    }
}

string bd34301::get_digital_filter_text_name()
{
    return "digital_filter_BD34301.txt";
}

dac_type bd34301::get_dac()
{
    return dac_bd34301;
}
