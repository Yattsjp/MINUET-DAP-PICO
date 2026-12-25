// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Bunaudio (bunashimezy)
#include "eq_settings.h"

#include <stdlib.h>
#include <string.h>

#include "audio_out.h"
#include "fx.h"
#include "ff.h"
#include "minuet_dap_pico.h"

bool eq_on = false;
int eq_preset = eq_preset_flat;
EqBand eq_custom[MINUET_EQ_BANDS];
int crossfeed_level = 0;
int loudness_level = 0;
int tone_tilt = 0, vocal_level = 0, width_level = 0;
int tube_level = 0, bass_level = 0, night_level = 0;

static const char *const preset_names[eq_presets] = {"フラット", "低音強調", "高音強調", "メリハリ", "ボーカル", "カスタム"};

const char *eq_preset_name(int p)
{
    return preset_names[(p >= 0 && p < eq_presets) ? p : 0];
}

const char *eq_level_name(int l)
{
    static const char *const n[4] = {"オフ", "弱", "中", "強"};
    return n[(l >= 0 && l < 4) ? l : 0];
}

int eq_preset_bands(int p, EqBand *out)
{
    // type, Hz, 0.1 dB, Q x 100
    static const EqBand bass[] = {{eq_low_shelf, 100, 60, 70}};
    static const EqBand treble[] = {{eq_high_shelf, 8000, 50, 70}};
    static const EqBand vshape[] = {{eq_low_shelf, 80, 60, 70}, {eq_high_shelf, 10000, 40, 70}};
    static const EqBand vocal[] = {{eq_peak, 250, -20, 100}, {eq_peak, 3000, 30, 100}, {eq_high_shelf, 12000, -10, 70}};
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
    case eq_preset_vshape:
        src = vshape, n = 2;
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
        eq_custom[i].q = (i == 0 || i == 9) ? 70 : 140;
    }
#else
    static const EqBand d[5] = {{eq_low_shelf, 100, 0, 70}, {eq_peak, 300, 0, 100}, {eq_peak, 1000, 0, 100},
                                {eq_peak, 3150, 0, 100},    {eq_high_shelf, 8000, 0, 70}};
    for (int i = 0; i < MINUET_EQ_BANDS; i++)
    {
        eq_custom[i] = d[i < 5 ? i : 4];
    }
#endif
}

// ---- loudness compensation ----------------------------------------------------
// Below 15 dB of attenuation (volume 85) bass and treble are raised more and
// more as the volume goes down (weak / medium / strong: 0.2 / 0.3 / 0.4 dB of
// bass per dB), up to +10 dB bass, the treble 40 % of it; first-order shelves
// centred at 150 Hz and 6 kHz.
static int loud_bass = 0, loud_treble = 0; // 0.1 dB, as applied
static uint8_t loud_volume = 255;

static void loudness_for(int vol, int *bass, int *treble)
{
    static const int k[4] = {0, 2, 3, 4}; // 0.1 dB per dB
    int over = (100 - vol) - 15;
    int b = (loudness_level > 0 && over > 0) ? over * k[loudness_level % 4] : 0;
    b = b > 100 ? 100 : b;
    b = (b + 2) / 5 * 5; // 0.5 dB steps: fewer recalculations
    *bass = b;
    *treble = (b * 2 / 5 + 2) / 5 * 5;
}

void eq_loudness_now(int *bass, int *treble)
{
    *bass = loud_bass;
    *treble = loud_treble;
}

// % of a core of the RP2040 at 200 MHz and 48 kHz, counted in an emulator
// (fx.cpp; cache misses added); the vocal includes the width
#define CPU_VOCAL 5
#define CPU_WIDTH 1
#define CPU_TUBE 4
#define CPU_BASS 5
#define CPU_NIGHT 2
#define CPU_FX 2 // volume and rounding after the effects
int eq_cpu_estimate(void)
{
    EqBand b[MINUET_EQ_BANDS];
    int n = eq_on ? eq_preset_bands(eq_preset, b) : 0, bands = 0;
    for (int i = 0; i < n; i++)
    {
        bands += (b[i].gain != 0);
    }
    bands += (loudness_level > 0) ? 1 : 0; // when the volume is down
    bands += (tone_tilt != 0) ? 1 : 0;
    int fx = (vocal_level ? CPU_VOCAL : (width_level ? CPU_WIDTH : 0)) + (tube_level ? CPU_TUBE : 0) +
             (bass_level ? CPU_BASS : 0) + (night_level ? CPU_NIGHT : 0);
    return (bands * 17 + 1) / 2 + ((crossfeed_level > 0) ? 11 : 0) + (fx ? fx + CPU_FX : 0);
}

bool eq_blocks_upsampling(void)
{
#if PICO_RP2040
    return (eq_on && (eq_preset != eq_preset_flat)) || (crossfeed_level > 0) || (loudness_level > 0) || tone_tilt ||
           vocal_level || width_level || tube_level || bass_level || night_level;
#else
    return false;
#endif
}

bool sound_active(uint32_t rate)
{
    return eq_active(rate) || fx_active(rate);
}

void eq_settings_apply(void)
{
    static bool was_blocking = false;
    EqBand b[MINUET_EQ_BANDS + 2];
    int n = eq_on ? eq_preset_bands(eq_preset, b) : 0;
    if (tone_tilt != 0)
    {
        b[n++] = EqBand{eq_tilt, 800, (int16_t)(tone_tilt * 10), 100};
    }
    fx_set(vocal_level, width_level, tube_level, bass_level, night_level);
    loud_volume = volume;
    loudness_for(volume, &loud_bass, &loud_treble);
    int nl = 0;
    if (loud_bass > 0)
    {
        // both in one biquad (eq_loudness_pair): bass shelf centred at 150 Hz
        b[n + nl++] = EqBand{eq_loudness_pair, 150, (int16_t)loud_bass, (uint16_t)loud_treble};
    }
    // with the digital volume, the attenuation leaves room for the raise:
    // no preamp for it (with the DAC's volume the whole level goes down)
    bool digital = audio_out_get_gain() < 0.999f;
    eq_set(b, n + nl, digital ? nl : 0, crossfeed_level, audio_out_source_rate());
    bool blocking = eq_blocks_upsampling();
    if ((blocking != was_blocking) && (upsampling_mode > 0))
    {
        upsampling_changed = true; // core0 changes the bus rate
    }
    was_blocking = blocking;
}

void eq_settings_service(void)
{
    static uint32_t last = 0;
    if (loudness_level == 0 || volume == loud_volume)
    {
        return;
    }
    uint32_t now = to_ms_since_boot(get_absolute_time());
    if (now - last < 150) // while the volume key is held: not every step
    {
        return;
    }
    last = now;
    int bass, treble;
    loudness_for(volume, &bass, &treble);
    loud_volume = volume;
    if (bass != loud_bass || treble != loud_treble)
    {
        eq_settings_apply();
    }
}

// ---- AutoEQ files -------------------------------------------------------------
// value after `key` in the line (nullptr: not there)
static const char *after(const char *line, const char *key)
{
    const char *p = strstr(line, key);
    return p ? p + strlen(key) : nullptr;
}

int eq_import_autoeq(const char *path, int *total, bool *clipped)
{
    *total = 0;
    *clipped = false;
    FIL f;
    if (f_open(&f, path, FA_READ) != FR_OK)
    {
        return 0;
    }
    static const int max_filters = 31;
    EqBand got[max_filters];
    int n = 0;
    char line[160];
    while (f_gets(line, sizeof(line), &f))
    {
        // "Filter 3: ON PK Fc 210 Hz Gain -3.1 dB Q 0.50"
        if (strncmp(line, "Filter", 6) != 0 || !strstr(line, " ON "))
        {
            continue;
        }
        uint8_t type;
        if (strstr(line, " PK ") || strstr(line, " PEQ "))
        {
            type = eq_peak;
        }
        else if (strstr(line, " LSC ") || strstr(line, " LS "))
        {
            type = eq_low_shelf;
        }
        else if (strstr(line, " HSC ") || strstr(line, " HS "))
        {
            type = eq_high_shelf;
        }
        else
        {
            continue; // low / high pass etc.: not supported
        }
        const char *fc = after(line, "Fc "), *g = after(line, "Gain "), *q = after(line, " Q ");
        if (!fc || !g)
        {
            continue;
        }
        double fv = strtod(fc, nullptr), gv = strtod(g, nullptr), qv = q ? strtod(q, nullptr) : 0.71;
        (*total)++;
        if (n >= max_filters || fv < 10 || fv > 24000)
        {
            continue;
        }
        if (gv > 12.0 || gv < -12.0)
        {
            *clipped = true;
            gv = gv > 0 ? 12.0 : -12.0;
        }
        qv = qv < 0.3 ? 0.3 : (qv > 10.0 ? 10.0 : qv);
        got[n].type = type;
        got[n].freq = (uint16_t)(fv + 0.5);
        got[n].gain = (int16_t)(gv * 10.0 + (gv < 0 ? -0.5 : 0.5));
        got[n].q = (uint16_t)(qv * 100.0 + 0.5);
        n++;
    }
    f_close(&f);
    if (n == 0)
    {
        return 0;
    }
    // more filters than bands: the ones with the largest gain
    while (n > MINUET_EQ_BANDS)
    {
        int small = 0;
        for (int i = 1; i < n; i++)
        {
            if (abs(got[i].gain) < abs(got[small].gain))
            {
                small = i;
            }
        }
        for (int i = small; i < n - 1; i++)
        {
            got[i] = got[i + 1];
        }
        n--;
    }
    for (int i = 0; i < MINUET_EQ_BANDS; i++)
    {
        eq_custom[i] = (i < n) ? got[i] : EqBand{eq_peak, 1000, 0, 100};
    }
    return n;
}
