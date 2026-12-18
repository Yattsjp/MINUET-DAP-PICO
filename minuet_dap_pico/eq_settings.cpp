// SPDX-License-Identifier: MIT
// Copyright (c) 2026 bunashimezy (@bushes0)
#include "eq_settings.h"

#include "audio_out.h"
#include "minuet_dap_pico.h"

bool eq_on = false;
int eq_preset = eq_preset_flat;
EqBand eq_custom[MINUET_EQ_BANDS];

static const char *const preset_names[eq_presets] = {"フラット", "低音強調", "高音強調", "ラウドネス", "ボーカル", "カスタム"};

const char *eq_preset_name(int p)
{
    return preset_names[(p >= 0 && p < eq_presets) ? p : 0];
}

int eq_preset_bands(int p, EqBand *out)
{
    // type, Hz, 0.1 dB, Q x 10
    static const EqBand bass[] = {{eq_low_shelf, 100, 60, 7}};
    static const EqBand treble[] = {{eq_high_shelf, 8000, 50, 7}};
    static const EqBand loud[] = {{eq_low_shelf, 80, 60, 7}, {eq_high_shelf, 10000, 40, 7}};
    static const EqBand vocal[] = {{eq_peak, 250, -20, 10}, {eq_peak, 3000, 30, 10}, {eq_high_shelf, 12000, -10, 7}};
    const EqBand *src = nullptr;
    int n = 0;
    switch (p)
    {
    case eq_preset_bass:
        src = bass, n = 1;
        break;
    case eq_preset_treble:
        src = treble, n = 1;
        break;
    case eq_preset_loudness:
        src = loud, n = 2;
        break;
    case eq_preset_vocal:
        src = vocal, n = 3;
        break;
    case eq_preset_custom:
        src = eq_custom, n = MINUET_EQ_BANDS;
        break;
    default:
        break;
    }
    for (int i = 0; i < n; i++)
    {
        out[i] = src[i];
    }
    return n;
}

void eq_custom_reset(void)
{
#if MINUET_EQ_BANDS >= 10
    // octave bands, shelves at the ends
    static const uint16_t f[10] = {31, 63, 125, 250, 500, 1000, 2000, 4000, 8000, 16000};
    for (int i = 0; i < MINUET_EQ_BANDS; i++)
    {
        eq_custom[i].type = (i == 0) ? eq_low_shelf : ((i == 9) ? eq_high_shelf : eq_peak);
        eq_custom[i].freq = f[i < 10 ? i : 9];
        eq_custom[i].gain = 0;
        eq_custom[i].q = (i == 0 || i == 9) ? 7 : 14;
    }
#else
    static const EqBand d[5] = {{eq_low_shelf, 100, 0, 7}, {eq_peak, 300, 0, 10}, {eq_peak, 1000, 0, 10},
                                {eq_peak, 3150, 0, 10},    {eq_high_shelf, 8000, 0, 7}};
    for (int i = 0; i < MINUET_EQ_BANDS; i++)
    {
        eq_custom[i] = d[i < 5 ? i : 4];
    }
#endif
}

bool eq_blocks_upsampling(void)
{
#if PICO_RP2040
    return eq_on && (eq_preset != eq_preset_flat);
#else
    return false;
#endif
}

void eq_settings_apply(void)
{
    static bool was_blocking = false;
    EqBand b[MINUET_EQ_BANDS];
    int n = eq_preset_bands(eq_preset, b);
    eq_set(b, n, eq_on, audio_out_source_rate());
    bool blocking = eq_blocks_upsampling();
    if ((blocking != was_blocking) && (upsampling_mode > 0))
    {
        upsampling_changed = true; // core0 changes the bus rate
    }
    was_blocking = blocking;
}
