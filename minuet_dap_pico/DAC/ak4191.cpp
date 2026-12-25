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

#include "ak4191.h"
#include "pico_i2c.h"
#include "pico/stdlib.h"

// Table 23: {SSLOW, SD, SLOW}
static const uint8_t filter_bits[6] = {0b000, 0b001, 0b010, 0b011, 0b100, 0b110};
static const char *const filter_names[6] = {
    "         Sharp roll-off",
    "         Slow roll-off",
    "  Short delay sharp roll-off",
    "  Short delay slow roll-off",
    "      Super slow roll-off",
    " Low dispersion short delay"};

// Table 28 (PCM): selectable output levels and their GC[3:0] codes
static const uint8_t gain_codes[5] = {0b1000, 0b0000, 0b0010, 0b0100, 0b0110};
static const uint8_t gain_percent[5] = {50, 56, 62, 75, 80};

uint8_t ak4191::ex_address[2] = {0, 0};
int ak4191::ex_num = 0;

ak4191::ak4191(uint32_t mclk_44k)
{
    // Table 7: MCKS 00 = 11.2896 / 12.288 MHz, 01 = 22.5792 / 24.576 MHz
    mcks = (mclk_44k >= 20000000) ? 0b01 : 0b00;
    for (int i = 0; i < (int)sizeof(reg); i++)
    {
        reg[i] = 0;
    }
}

// 01H of an AK4499EX is 0 or SC (bit 7) only; the AK4191 and the AK449x
// always have the de-emphasis bits 01 (OFF) there.
bool ak4191::is_ak4499ex(i2c_inst_t port, uint8_t address)
{
    uint8_t c2 = 0xFF;
    return (read_i2c(port, address, 0x01, &c2) == 1) && ((c2 & 0x7F) == 0);
}

// mode registers of the AK4499EX, muted
void ak4191::ex_setup()
{
    ex_mute(true);
    for (int i = 0; i < ex_num; i++)
    {
        write_i2c(dac_i2c_port, ex_address[i], 0x02, 0x40); // DSEL = 0100
        write_i2c(dac_i2c_port, ex_address[i], 0x01, ex_sound ? 0x80 : 0x00);
    }
}

void ak4191::ex_mute(bool on)
{
    if (ex_num == 0)
    {
        return;
    }
    for (int i = 0; i < ex_num; i++)
    {
        uint8_t v = 0;
        if (!mono) // two AK4191 send one channel each: mono format
        {
            v = 0x10; // STME
            if (ex_num == 2)
            {
                // two AK4499EX on one AK4191: the first one left, the second
                // one right (LSELN, RSELN: 01 = L, L  10 = R, R)
                v |= (i == 0) ? 0x04 : 0x08;
            }
        }
        write_i2c(dac_i2c_port, ex_address[i], 0x00, on ? v : (uint8_t)(v | 0x01));
    }
    sleep_ms(1); // 77 us until it takes effect
}

bool ak4191::detect(i2c_inst_t port, uint8_t address)
{
    // AK4191 and AK449x share the address range.
    //   Control 2 (01H) after power on: AK449x 0x22, AK4191 0x12. In the
    //   AK449x the driver sets bit 7, which is always 0 on the AK4191.
    //   0x2x is also the "super slow" filter of an AK4191 that was set up
    //   before (the Pico restarted, the DAC did not): then 10H holds 0x21.
    // Only a chip that is still not known is tried with a write: the AK4191
    // keeps 0x21 in 10H. (The AK4497 keeps it too, so this alone took an
    // AK4497 for an AK4191; its 0AH = 0x02 clears the PW bit there: power off.)
    uint8_t before = 0, after = 0, c2 = 0;
    if (read_i2c(port, address, 0x10, &before) < 0)
    {
        return false;
    }
    read_i2c(port, address, 0x01, &c2);
    if ((c2 & 0xC0) != 0) // Control 2 bits 7:6 are always 0 on the AK4191
    {
        return false;
    }
    if ((c2 & 0x06) != 0x02) // de-emphasis OFF: always so on an AK4191 here
    {
        return false;
    }
    if ((before != 0x21) && ((c2 & 0x38) == 0x20))
    {
        return false; // the power on value of the AK449x
    }
    write_i2c(port, address, 0x10, 0x21);
    read_i2c(port, address, 0x10, &after);
    if (after == 0x21)
    {
        return true;
    }
    write_i2c(port, address, 0x10, before);
    return false;
}

void ak4191::write(uint8_t r, uint8_t v)
{
    reg[r] = v;
    write_i2c(dac_i2c_port, dac_address, r, v);
}

// Control 6 (08H): MCLK range, clock output for the DAC behind it, PLL.
// MCLKO gives 11.2896 / 12.288 MHz, the same frequency as BCKO (OSR = 0),
// which the AK4498EX data sheet asks for ("BCK and MCLK must be the same
// frequency"). Boards that do not use the pin are not affected.
uint8_t ak4191::control6(bool pll) const
{
    uint8_t mckdv = (mcks == 0b01) ? 1 : 0; // 22.5792 / 24.576 MHz: half
    return (uint8_t)((1 << 5) | (mckdv << 4) | (mcks << 2) | (pll ? 1 : 0));
}

void ak4191::set_dac_address(uint8_t address)
{
    dac_address = address;
}

void ak4191::set_i2c_port(i2c_inst_t i2c_port)
{
    dac_i2c_port = i2c_port;
}

void ak4191::reset_enter()
{
    write(0x00, reg[0x00] & ~0x01);
}

void ak4191::reset_leave()
{
    write(0x00, reg[0x00] | 0x01);
}

void ak4191::setup()
{
    ex_setup();
    write(0x10, 0x21);                         // required value
    write(0x08, control6(false));              // MCLK range, MCLKO, PLL off
    write(0x00, 0b111 << 1);                   // 32-bit I2S, RSTN = 0
    write(0x01, 0x12 | 0x01);                  // SD filter, de-emphasis off, soft mute
    write(0x03, 0x00);                         // ATT: mute until the volume is set
    write(0x04, 0x00);
    write(0x05, 0x00);                         // stereo, slave
    write(0x0A, 0x02);                         // OSTME: stereo modulator output
    apply_modulator();                         // OBIT / DSMSEL / GC
    write(0x08, control6(true));               // PMPLL = 1
    sleep_ms(6);                               // PLL settles (>= 5 ms)
    reset_leave();
    unmute();
    running = true;
    sleep_ms(1);
    ex_mute(false);
}

// output bits, modulator type and gain, keeping the combinations allowed
// by Table 46 (only while RSTN = 0)
void ak4191::apply_modulator()
{
    int bits = out_bits;
    int type = dsm_type;
    if ((type == 3) && (bits == 5))
    {
        type = 1; // type 3 cannot output 5 bits
    }
    int max_percent = (bits == 7) ? 80 : (bits == 6) ? 75 : 62;
    if (type == 3)
    {
        max_percent = 56;
    }
    int g = gain_index;
    while ((g > 0) && (gain_percent[g] > max_percent))
    {
        g--;
    }
    uint8_t obit = (bits == 7) ? 0b00 : (bits == 6) ? 0b01 : 0b10;
    write(0x0C, (uint8_t)(((type - 1) << 4) | (obit << 1)));
    write(0x07, (uint8_t)((reg[0x07] & 0xE1) | (gain_codes[g] << 1) | 0x01));
}

void ak4191::mute()
{
    write(0x01, reg[0x01] | 0x01);
}

void ak4191::unmute()
{
    write(0x01, reg[0x01] & ~0x01);
}

void ak4191::set_bit_freq(uint8_t bit, uint32_t freq)
{
    // called before the master clock changes: stop the digital core and
    // the PLL (MCLK may only change while PMPLL = 0)
    (void)bit;
    (void)freq;
    running = false;
    ex_mute(true);
    reset_enter();
    write(0x08, control6(false));
}

void ak4191::after_clock_change()
{
    write(0x08, control6(true));
    sleep_ms(6);
    reset_leave();
    running = true;
    sleep_ms(1);
    ex_mute(false);
}

bool ak4191::set_volume(uint8_t vol)
{
    // 1 dB per volume step, 0xFF = 0 dB, 0x00 = mute
    uint8_t att;
    if (vol == 0)
    {
        att = 0x00;
    }
    else
    {
        if (vol > 100)
        {
            vol = 100;
        }
        att = (uint8_t)(255 - (100 - vol) * 2);
    }
    write(0x03, att);
    write(0x04, att);
    return true;
}

string ak4191::get_digital_filter_strs(uint8_t filter_num)
{
    return (filter_num < 6) ? filter_names[filter_num] : "";
}

void ak4191::set_digital_filter(int filter_num)
{
    if ((filter_num < 0) || (filter_num >= 6))
    {
        return;
    }
    uint8_t b = filter_bits[filter_num];
    uint8_t v = reg[0x01] & ~0x38;
    v |= ((b >> 2) & 1) << 5; // SSLOW
    v |= ((b >> 1) & 1) << 4; // SD
    v |= (b & 1) << 3;        // SLOW
    write(0x01, v);
}

bool ak4191::set_mono(int ch)
{
    // Table 34: MONO = 1, SELLR selects the channel; single channel
    // modulator output (OSTME = 0) for a DAC running in mono mode
    mono = true;
    mono_ch = ch;
    ex_mute(true);
    reset_enter();
    write(0x05, (uint8_t)((reg[0x05] & ~0x30) | 0x10 | ((ch ? 1 : 0) << 5)));
    write(0x0A, reg[0x0A] & ~0x02);
    reset_leave();
    ex_mute(!running);
    return true;
}

string ak4191::get_param_name(int i)
{
    switch (i)
    {
    case 0:
        return "Output bits";
    case 1:
        return "Modulator type";
    case 3:
        return "AK4499EX sound";
    default:
        return "Gain";
    }
}

int ak4191::get_param_min(int i)
{
    return (i == 0) ? 5 : (i == 1) ? 1 : 0; // gain, sound: 0
}

int ak4191::get_param_max(int i)
{
    return (i == 0) ? 7 : (i == 3) ? 1 : 4;
}

int ak4191::get_param_default(int i)
{
    return (i == 0) ? 7 : (i == 3) ? 0 : 1;
}

string ak4191::get_param_value_str(int i, int value)
{
    char buf[16];
    if (i == 0)
    {
        snprintf(buf, sizeof(buf), "%d bit", value);
    }
    else if (i == 1)
    {
        snprintf(buf, sizeof(buf), "Type %d", value);
    }
    else if (i == 3)
    {
        snprintf(buf, sizeof(buf), "%s", value ? "Sound quality" : "Measurement");
    }
    else
    {
        int g = (value < 0) ? 0 : (value > 4) ? 4 : value;
        snprintf(buf, sizeof(buf), "%d %%", gain_percent[g]);
    }
    return buf;
}

void ak4191::set_param(int i, int value)
{
    if (i == 3)
    {
        ex_sound = (value != 0);
        ex_setup();
        ex_mute(!running);
        return;
    }
    if (i == 0)
    {
        out_bits = (value < 5) ? 5 : (value > 7) ? 7 : value;
    }
    else if (i == 1)
    {
        dsm_type = (value < 1) ? 1 : (value > 4) ? 4 : value;
    }
    else
    {
        gain_index = (value < 0) ? 0 : (value > 4) ? 4 : value;
    }
    ex_mute(true);
    reset_enter();
    apply_modulator();
    reset_leave();
    ex_mute(!running);
}
