// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Bunaudio (bunashimezy)
/*
 * Sound settings (System › 音質調整, quick menu): the equalizer (a preset or
 * the custom bands, which can be read from an AutoEQ file), the headphone
 * crossfeed and the loudness compensation. The processing is audio/eq.h.
 */
#pragma once

#include "eq.h"

enum EqPreset
{
    eq_preset_flat,
    eq_preset_bass,
    eq_preset_treble,
    eq_preset_vshape,
    eq_preset_vocal,
    eq_preset_custom,
    eq_presets
};

extern bool eq_on;
extern int eq_preset;
extern EqBand eq_custom[MINUET_EQ_BANDS];
extern int crossfeed_level; // 0 off, 1 weak .. 3 strong
extern int loudness_level;  // 0 off, 1 weak .. 3 strong
// sound effects (audio/fx.h); the tone tilt is a band of the equalizer
extern int tone_tilt;   // -6 (warm) .. 6 (bright), dB at both ends
extern int vocal_level; // -3 .. 3
extern int width_level; // -3 .. 3
extern int tube_level;  // 0 off, 1 weak .. 3 strong
extern int bass_level;
extern int night_level;

const char *eq_preset_name(int p);
const char *eq_level_name(int l); // オフ / 弱 / 中 / 強
// bands of a preset (the custom ones for eq_preset_custom); returns their number
int eq_preset_bands(int p, EqBand *out);
// the custom bands back to flat
void eq_custom_reset(void);
// core1: hand the settings to the equalizer (works out the coefficients)
void eq_settings_apply(void);
// core1, now and then: the loudness compensation follows the volume
void eq_settings_service(void);
// loudness compensation now (0.1 dB), for the display
void eq_loudness_now(int *bass, int *treble);
// RP2040: rough CPU use of the settings at 48 kHz / 200 MHz, % (measured:
// 8.5 % per band, 11 % for the crossfeed)
int eq_cpu_estimate(void);
// RP2040: no upsampling while any of them works (the CPU cannot do both)
bool eq_blocks_upsampling(void);
// anything set on the sound page that works on audio of this rate
bool sound_active(uint32_t rate);

// AutoEQ "ParametricEQ.txt" (Filter N: ON PK Fc 105 Hz Gain 5.5 dB Q 0.70)
// into the custom bands. With more filters than bands the largest are taken.
// Returns the bands read (0: none), *total: the filters in the file,
// *clipped: gains limited to +-12 dB.
int eq_import_autoeq(const char *path, int *total, bool *clipped);
#define EQ_AUTOEQ_DIR "/EQ" // where the files are looked for
