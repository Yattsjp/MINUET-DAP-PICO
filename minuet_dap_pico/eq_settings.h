// SPDX-License-Identifier: MIT
// Copyright (c) 2026 bunashimezy (@bushes0)
/*
 * Equalizer settings (System › イコライザー, quick menu): on/off, a preset
 * or the custom bands. The equalizer itself is audio/eq.h.
 */
#pragma once

#include "eq.h"

enum EqPreset
{
    eq_preset_flat,
    eq_preset_bass,
    eq_preset_treble,
    eq_preset_loudness,
    eq_preset_vocal,
    eq_preset_custom,
    eq_presets
};

extern bool eq_on;
extern int eq_preset;
extern EqBand eq_custom[MINUET_EQ_BANDS];

const char *eq_preset_name(int p);
// bands of a preset (the custom ones for eq_preset_custom); returns their number
int eq_preset_bands(int p, EqBand *out);
// the custom bands back to flat
void eq_custom_reset(void);
// core1: hand the settings to the equalizer (works out the coefficients)
void eq_settings_apply(void);
// RP2040: no upsampling while the equalizer is on (the CPU cannot do both)
bool eq_blocks_upsampling(void);
