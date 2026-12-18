// SPDX-License-Identifier: MIT
// Copyright (c) 2026 bunashimezy (@bushes0)
/*
 * Parametric equalizer: up to MINUET_EQ_BANDS biquads per channel (peaking,
 * low shelf, high shelf; coefficients after R. Bristow-Johnson's cookbook).
 *
 * Samples: 24-bit audio with 3 more bits (full scale = 2^26), in place.
 * A preamp (negative gain) is taken from the highest point of the response,
 * so boosts do not clip.
 *
 * Arithmetic: direct form I biquads, the sums exact and their remainders fed
 * back (second-order error feedback), so the rounding noise stays near the
 * 27-bit floor even for low frequency bands, with no dead band. RP2040: up to
 * 48 kHz, Q28 coefficients, each product from four 15-bit products
 * (eq_m0.S, about 170 cycles per band and channel). RP2350: up to 192 kHz,
 * 64-bit products.
 *
 * Settings come from core1 (eq_set, which also works out the coefficients
 * for the rate in use); the audio runs on core0 (eq_process), which takes
 * them over between two blocks.
 */
#pragma once

#include <stdint.h>

#ifndef MINUET_EQ_BANDS
#define MINUET_EQ_BANDS 5
#endif

enum EqType
{
    eq_peak = 0,
    eq_low_shelf = 1,
    eq_high_shelf = 2,
    eq_types
};

struct EqBand
{
    uint8_t type = eq_peak;
    uint16_t freq = 1000;  // Hz
    int16_t gain = 0;      // 0.1 dB (-120 .. +120)
    uint8_t q = 10;        // 0.1 (3 .. 100); for shelves the slope
};

// new settings (core1); n bands, enabled = the equalizer is used. rate: the
// rate in use (0: unknown), the coefficients are worked out for it here.
void eq_set(const EqBand *bands, int n, bool enabled, uint32_t rate);

// is the equalizer working for audio of `rate` Hz (enabled, bands set, rate
// not above the limit of the chip)
bool eq_active(uint32_t rate);

// stereo interleaved samples (27-bit scale), n frames, at `rate` Hz (core0)
void eq_process(int32_t *lr, uint32_t n, uint32_t rate);

// preamp of the current settings in 0.1 dB (0 or negative), for the display
int eq_preamp_tenth_db(void);

// clear the filter state (the bus restarted)
void eq_reset(void);
