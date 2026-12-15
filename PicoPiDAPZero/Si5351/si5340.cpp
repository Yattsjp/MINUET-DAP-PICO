// SPDX-License-Identifier: MIT
// Copyright (c) 2026 bunashimezy (@bushes0)
/*
 * Si5340 master clock driver. See si5340.h.
 * Register addresses / sequences: Si5341/40 Rev D Family Reference Manual.
 */
#include "si5340.h"
#include "si5340_plans.h"
#include "pico/stdlib.h"
#include "pico_i2c.h"
#include <cstdio>

#define N_DEN 0x80000000ull

static uint8_t current_page = 0xFF;
static bool initialised = false;
static int current_family = 0; // 44 or 48
static uint32_t current_rate = 0;
static uint32_t mclk_44k = 22579200;

static int write16(i2c_inst_t port, uint8_t address, uint16_t reg, uint8_t value)
{
    uint8_t page = reg >> 8;
    if (page != current_page)
    {
        if (write_i2c(port, address, 0x01, page) < 0)
        {
            current_page = 0xFF;
            return -1;
        }
        current_page = page;
    }
    return write_i2c(port, address, (uint8_t)(reg & 0xFF), value);
}

static int read16(i2c_inst_t port, uint8_t address, uint16_t reg, uint8_t *value)
{
    uint8_t page = reg >> 8;
    if (page != current_page)
    {
        if (write_i2c(port, address, 0x01, page) < 0)
        {
            current_page = 0xFF;
            return -1;
        }
        current_page = page;
    }
    return read_i2c(port, address, (uint8_t)(reg & 0xFF), value);
}

static void write_bytes(i2c_inst_t port, uint8_t address, uint16_t reg, uint64_t value, int n)
{
    for (int i = 0; i < n; i++)
    {
        write16(port, address, reg + i, (uint8_t)(value >> (8 * i)));
    }
}

bool si5340_detect(i2c_inst_t port, uint8_t address)
{
    current_page = 0xFF;
    uint8_t lo = 0, hi = 0;
    if (read16(port, address, 0x0002, &lo) < 0 || read16(port, address, 0x0003, &hi) < 0)
    {
        return false;
    }
    return (lo == 0x40) && (hi == 0x53); // PN_BASE = 5340
}

void si5340_set_mclk_44k(uint32_t mclk)
{
    mclk_44k = mclk;
}

bool si5340_has_plans(void)
{
    // the plan gives MCLK = 512 fs (22.5792 / 24.576 MHz)
    return mclk_44k == 22579200;
}

// Reference Manual 7.1 / 7.2: needed when the VCO frequency changes
static void preamble(i2c_inst_t port, uint8_t address)
{
    write16(port, address, 0x0B24, 0xC0);
    write16(port, address, 0x0B25, 0x00);
    write16(port, address, 0x0502, 0x01);
    write16(port, address, 0x0505, 0x03);
    write16(port, address, 0x0957, 0x17);
    write16(port, address, 0x0B4E, 0x1A);
    sleep_ms(300);
}

static void soft_reset_and_postamble(i2c_inst_t port, uint8_t address)
{
    write16(port, address, 0x001C, 0x01); // SOFT_RST
    write16(port, address, 0x0B24, 0xC3);
    write16(port, address, 0x0B25, 0x02);
}

// wait for the PLL to lock (LOL = 0x000C bit 3, SYSINCAL = bit 0)
static bool wait_lock(i2c_inst_t port, uint8_t address)
{
    absolute_time_t until = make_timeout_time_ms(500);
    while (!time_reached(until))
    {
        sleep_ms(5);
        uint8_t status = 0xFF;
        current_page = 0xFF;
        if (read16(port, address, 0x000C, &status) >= 0 && (status & 0x09) == 0)
        {
            return true;
        }
    }
    return false;
}

static const si5340_family_t &family_plan(int family)
{
    return (family == 48) ? si5340_family_48k : si5340_family_44k;
}

// M, N0 and the MCLK divider of a family (ClockBuilder Pro designs)
static void set_family(i2c_inst_t port, uint8_t address, int family)
{
    const si5340_family_t &f = family_plan(family);
    write_bytes(port, address, 0x0235, f.m_num, 6);   // M_NUM
    write_bytes(port, address, 0x023B, f.m_den, 4);   // M_DEN
    write16(port, address, 0x023F, 0x01);             // M_UPDATE
    write_bytes(port, address, 0x0302, f.n0_num, 6);  // N0_NUM
    write_bytes(port, address, 0x0308, N_DEN, 4);     // N0_DEN
    write16(port, address, 0x030C, 0x01);             // N0_UPDATE
    write_bytes(port, address, 0x025F, f.r3 / 2 - 1, 3); // R3: MCLK
}

static void set_lrck_bck(i2c_inst_t port, uint8_t address, uint32_t sample_rate)
{
    bool fam48 = (sample_rate % 48000 == 0);
    const si5340_family_t &f = family_plan(fam48 ? 48 : 44);
    uint32_t mult = sample_rate / (fam48 ? 48000 : 44100); // 1, 2, 4
    uint32_t r0 = f.r0 / mult; // LRCK
    uint32_t r1 = f.r1 / mult; // BCK = 64 fs
    write_bytes(port, address, 0x0250, r0 / 2 - 1, 3);
    write_bytes(port, address, 0x0253, r1 / 2 - 1, 3);
}

bool si5340_set_rate(i2c_inst_t port, uint8_t address, uint32_t sample_rate)
{
    if (!si5340_has_plans())
    {
        return false;
    }

    if (sample_rate == 0)
    {
        if (initialised)
        {
            write16(port, address, 0x0102, 0x00); // OUTALL_DISABLE_LOW: outputs off
        }
        current_rate = 0;
        return true;
    }

    uint32_t base = (sample_rate % 48000 == 0) ? 48000 : 44100;
    uint32_t mult = sample_rate / base;
    if ((sample_rate % base) != 0 || (mult != 1 && mult != 2 && mult != 4))
    {
        return false;
    }
    int family = (base == 48000) ? 48 : 44;

    if (!initialised)
    {
        // full configuration: pre-amble, base registers, soft reset, post-amble
        current_page = 0xFF;
        preamble(port, address);
        for (const si5340_reg_t &r : si5340_base_config)
        {
            write16(port, address, r.address, r.value);
        }
        if (family == 48)
        {
            set_family(port, address, 48);
        }
        set_lrck_bck(port, address, sample_rate);
        soft_reset_and_postamble(port, address);
        initialised = true;
        current_family = family;
    }
    else if (family != current_family)
    {
        write16(port, address, 0x0102, 0x00); // outputs off (low) first: a clean stop
        sleep_ms(40);
        // VCO change: Reference Manual 7.1 sequence
        preamble(port, address);
        set_family(port, address, family);
        set_lrck_bck(port, address, sample_rate);
        soft_reset_and_postamble(port, address);
        current_family = family;
    }
    else if (sample_rate != current_rate)
    {
        write16(port, address, 0x0102, 0x00); // outputs off while the dividers change
        sleep_ms(40);
        // same family: only the output R dividers change
        set_lrck_bck(port, address, sample_rate);
        write16(port, address, 0x001E, 0x04); // SYNC: realign the R dividers
    }

    current_rate = sample_rate;

    bool locked = wait_lock(port, address);
    if (!locked)
    {
        printf("si5340: PLL not locked\n");
    }
    write16(port, address, 0x0102, 0x01); // outputs on once the PLL is locked
    return locked;
}
