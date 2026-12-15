// SPDX-License-Identifier: MIT
// Copyright (c) 2026 bunashimezy (@bushes0)
/*
 * Si5340 (Rev D, 48 MHz crystal) master clock for Pico Pi DAP Zero.
 *
 * Outputs: OUT0 = LRCK (fs), OUT1 = BCK (64 fs), OUT3 = MCLK (512 fs)
 * Frequency plans made with ClockBuilder Pro (hardware/si5340/):
 *   44.1 kHz family: VCO 13.4120448 GHz, N0 = 33, MCLK R3 = 18
 *   48 kHz family:   VCO 13.418496 GHz,  N0 = 39, MCLK R3 = 14
 * A family change writes M / N0 / R3 with the Reference Manual 7.1 PLL
 * change sequence; within a family only R0 / R1 change (PLL stays locked).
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
