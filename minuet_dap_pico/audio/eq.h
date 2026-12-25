// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Bunaudio (bunashimezy)
/*
 * Parametric equalizer: up to MINUET_EQ_BANDS biquads per channel (peaking,
 * low shelf, high shelf; coefficients after R. Bristow-Johnson's cookbook),
 * 2 more for the loudness compensation, and a headphone crossfeed.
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
    eq_types,
    // internal (tone tilt): a first-order shelf around `freq`: -gain at low,
    // +gain at high frequencies
    eq_tilt = 11,
    // internal (loudness compensation): a first-order low shelf (gain, centre
    // freq) and a first-order high shelf (q = its gain in 0.1 dB, centre
    // 6 kHz) in one biquad
    eq_loudness_pair = 10,
};

struct EqBand
{
    uint8_t type = eq_peak;
    uint16_t freq = 1000;  // Hz
    int16_t gain = 0;      // 0.1 dB (-120 .. +120)
    uint16_t q = 100;      // 0.01 (30 .. 1000); for shelves the slope
};

// new settings (core1): n bands (up to MINUET_EQ_BANDS + 2), of which the
// last n_nopre are left out of the preamp (loudness compensation: the volume
// leaves room for it); crossfeed 0 (off) .. 3 (strong). rate: the rate in use
// (0: unknown), the coefficients are worked out for it here. With no bands and
// no crossfeed the audio is not touched.
void eq_set(const EqBand *bands, int n, int n_nopre, int crossfeed, uint32_t rate);

// is the equalizer working for audio of `rate` Hz (bands or crossfeed set,
// rate not above the limit of the chip)
bool eq_active(uint32_t rate);

// stereo interleaved samples (27-bit scale), n frames, at `rate` Hz (core0)
void eq_process(int32_t *lr, uint32_t n, uint32_t rate);

// preamp of the current settings in 0.1 dB (0 or negative), for the display
int eq_preamp_tenth_db(void);

// highest rate the sound processing can do on this chip
uint32_t eq_max_rate(void);

// core0 (fx.cpp): one band on its own for the middle signal; p: every second
// value is used
void eq_mid_set(const EqBand &b, uint32_t rate);
void eq_mid_process(int32_t *p, uint32_t n);
void eq_mid_reset(void);

// clear the filter state (the bus restarted)
void eq_reset(void);
