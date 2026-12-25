// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Bunaudio (bunashimezy)
/*
 * Sound effects besides the equalizer (eq.h), before the volume and the
 * equalizer, so that they do not depend on the volume setting:
 *
 *   night: quiet passages louder, full scale stays (upward compression)
 *   tube:  some 2nd and a little 3rd harmonic
 *   bass:  harmonics of the low bass, for small earphones
 *   vocal / width: the middle (L + R, a wide peak at 1.8 kHz) and the
 *          sides (L - R) on their own
 *
 * Samples as in eq.h (24-bit audio with 3 more bits, full scale = 2^26).
 * Same limits of the rate as the equalizer (RP2040: 48 kHz).
 */
#pragma once

#include <stdint.h>

// core1. vocal, width: -3 .. 3 (0: off); tube, bass, night: 0 (off) .. 3
void fx_set(int vocal, int width, int tube, int bass, int night);

// is an effect in use for audio of `rate` Hz
bool fx_active(uint32_t rate);

// core0: stereo interleaved samples, n <= 32 frames, at `rate` Hz
void fx_process(int32_t *lr, uint32_t n, uint32_t rate);

// attenuation against clipping (0 or negative), 0.1 dB, for the display
int fx_headroom_tenth_db(void);

// clear the state (the bus restarted)
void fx_reset(void);
