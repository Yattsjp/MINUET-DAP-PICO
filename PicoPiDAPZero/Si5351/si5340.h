// SPDX-License-Identifier: MIT
// Copyright (c) 2026 bunashimezy (@bushes0)
/*
 * Si5340 (Rev D, 48 MHz crystal) master clock for Pico Pi DAP Zero.
 *
 * Outputs (as on blue-7's XIAO DAC board):
 *   OUT0 = LRCK (fs), OUT1 = BCK (64 fs), OUT3 = MCLK (22.5792 / 24.576 MHz)
 *
 * 44.1 kHz family: VCO 13412.0448 MHz, N0 = 33 (base configuration)
 * 48 kHz family:   VCO 13713.408 MHz,  N0 = 31 (M changed with the
 *                  Reference Manual 7.1 dynamic PLL change sequence)
 * Within a family only R0 / R1 change, so the PLL stays locked.
 */
#pragma once

#include <stdint.h>
#include "hardware/i2c.h"

// 7-bit I2C addresses the Si5340 can use
#define SI5340_ADDR_MIN 0x74
#define SI5340_ADDR_MAX 0x77

bool si5340_detect(i2c_inst_t port, uint8_t address);

// true when the board's MCLK matches the Si5340 plan (22.5792 / 24.576 MHz)
bool si5340_has_plans(void);
void si5340_set_mclk_44k(uint32_t mclk);

// 44.1 / 48 / 88.2 / 96 / 176.4 / 192 kHz, 0 = outputs off.
// Returns false when the rate cannot be produced or the PLL does not lock.
bool si5340_set_rate(i2c_inst_t port, uint8_t address, uint32_t sample_rate);
