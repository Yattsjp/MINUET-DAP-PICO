// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Bunaudio (bunashimezy)
/*
 * Upsampler: x2 or x4 for the audio of a 44.1 / 48 kHz track, for DACs
 * that are only fed I2S (their own filter cannot be chosen). Each stage
 * doubles the rate with a halfband filter:
 *
 *   sharp         linear phase FIR, pass to 20 kHz, about -106 dB images
 *   slow          linear phase FIR, gentle roll-off (-1.7 dB at 20 kHz)
 *   min. phase    elliptic IIR (allpass branches), nothing before a transient
 *
 * Integer arithmetic only (no FPU on the RP2040). Samples are 24-bit
 * values in int32 (the top 24 bits of the 32-bit bus samples).
 * Coefficients: upsampler_coefs.h (scripts/design_upsampler.py).
 */
#pragma once

#include <stdint.h>

enum
{
    ups_filter_sharp = 0,
    ups_filter_slow = 1,
    ups_filter_minimum_phase = 2,
    ups_filters
};

// factor 1 (off), 2 or 4; the filter state is cleared
void ups_configure(int factor, int filter);
int ups_factor(void);
int ups_filter(void);
// clear the filter state (the bus restarted)
void ups_reset(void);

// n interleaved stereo frames of 24-bit samples in, n * factor frames out
// (32-bit, MSB aligned, interleaved)
void ups_process(const int32_t *in, uint32_t n, int32_t *out);
