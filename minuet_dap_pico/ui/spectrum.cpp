// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Bunaudio (bunashimezy)
#include "spectrum.h"

#include <cmath>

namespace spectrum
{
    static int16_t window_q15[fft_n];
    static int16_t cos_q15[fft_n / 2];
    static int16_t sin_q15[fft_n / 2];
    static int32_t re[fft_n]; // Q22
    static int32_t im[fft_n];
    static uint16_t band_lo[bands], band_hi[bands]; // FFT bins, [lo, hi)
    static int16_t band_tilt[bands];                // dB * 16
    static uint8_t level[bands];
    static uint8_t peak[bands];
    static uint8_t peak_hold[bands];
    static bool tables = false;
    static bool vu_now_zero();
    static bool lr_all_zero();
    static int configured_rate = 0;

    // display range
    static const int db_top = -6;  // dBFS (after tilt) shown as a full bar
    static const int db_range = 54; // dB from the top to an empty bar

    static void make_tables()
    {
        if (tables)
        {
            return;
        }
        tables = true;
        const double pi = 3.14159265358979323846;
        for (int i = 0; i < fft_n; i++)
        {
            window_q15[i] = (int16_t)(32767.0 * (0.5 - 0.5 * cos(2.0 * pi * i / (fft_n - 1))));
        }
        for (int i = 0; i < fft_n / 2; i++)
        {
            cos_q15[i] = (int16_t)lround(32767.0 * cos(2.0 * pi * i / fft_n));
            sin_q15[i] = (int16_t)lround(-32767.0 * sin(2.0 * pi * i / fft_n));
        }
    }

    void configure(int sample_rate)
    {
        make_tables();
        if (sample_rate <= 0 || sample_rate == configured_rate)
        {
            return;
        }
        configured_rate = sample_rate;
        const double f_lo = 50.0, f_hi = 16000.0;
        double res = (double)sample_rate / fft_n; // Hz per bin
        int prev_hi = 1;
        for (int b = 0; b < bands; b++)
        {
            double f0 = f_lo * pow(f_hi / f_lo, (double)b / bands);
            double f1 = f_lo * pow(f_hi / f_lo, (double)(b + 1) / bands);
            int lo = (int)(f0 / res + 0.5);
            int hi = (int)(f1 / res + 0.5);
            if (lo < prev_hi)
            {
                lo = prev_hi;
            }
            if (hi <= lo)
            {
                hi = lo + 1;
            }
            if (hi > fft_n / 2)
            {
                hi = fft_n / 2;
            }
            if (lo >= hi)
            {
                lo = hi - 1;
            }
            band_lo[b] = (uint16_t)lo;
            band_hi[b] = (uint16_t)hi;
            prev_hi = hi;
            // slight +1.5 dB / octave tilt around 1 kHz (music falls off at the top)
            double fc = sqrt(f0 * f1);
            band_tilt[b] = (int16_t)lround(16.0 * 1.5 * log2(fc / 1000.0));
        }
    }

    static void fft()
    {
        // bit reversal
        for (int i = 1, j = 0; i < fft_n; i++)
        {
            int bit = fft_n >> 1;
            for (; j & bit; bit >>= 1)
            {
                j ^= bit;
            }
            j ^= bit;
            if (i < j)
            {
                int32_t t = re[i];
                re[i] = re[j];
                re[j] = t;
                t = im[i];
                im[i] = im[j];
                im[j] = t;
            }
        }
        // radix 2, scaled by 1/2 per stage
        for (int len = 2; len <= fft_n; len <<= 1)
        {
            int half = len >> 1;
            int step = fft_n / len;
            for (int i = 0; i < fft_n; i += len)
            {
                for (int k = 0; k < half; k++)
                {
                    int32_t wr = cos_q15[k * step], wi = sin_q15[k * step];
                    int a = i + k, b = a + half;
                    int32_t tr = (int32_t)(((int64_t)wr * re[b] - (int64_t)wi * im[b]) >> 15);
                    int32_t ti = (int32_t)(((int64_t)wr * im[b] + (int64_t)wi * re[b]) >> 15);
                    int32_t ar = re[a], ai = im[a];
                    re[a] = (ar + tr) >> 1;
                    im[a] = (ai + ti) >> 1;
                    re[b] = (ar - tr) >> 1;
                    im[b] = (ai - ti) >> 1;
                }
            }
        }
    }

    // 16 * 10 * log10(x), x > 0
    static int db16(uint64_t x)
    {
        if (x == 0)
        {
            return -16 * 200;
        }
        int e = 63 - __builtin_clzll(x);
        // 4 fraction bits of log2 (linear between powers of two)
        uint32_t m = (e >= 8) ? (uint32_t)(x >> (e - 8)) : (uint32_t)(x << (8 - e)); // 256..511
        int f = (int)((m - 256) >> 4);
        int log2_16 = e * 16 + f;
        // 10 * log10(2) = 3.0103
        return (log2_16 * 3083) >> 10;
    }

    void analyze(const int16_t *samples, int gain_db)
    {
        make_tables();
        for (int i = 0; i < fft_n; i++)
        {
            re[i] = ((int32_t)samples[i] * window_q15[i]) >> 8; // Q22
            im[i] = 0;
        }
        fft();
        // a full scale sine gives |X| = 32767 / 4 (window 0.5, 1/N scaling,
        // half the energy in the negative bin): reference power below
        const int ref_db16 = db16((uint64_t)(8192 << 7) * (8192 << 7));
        for (int b = 0; b < bands; b++)
        {
            uint64_t pw = 0;
            for (int k = band_lo[b]; k < band_hi[b]; k++)
            {
                int64_t r = re[k], m = im[k];
                pw += (uint64_t)(r * r + m * m);
            }
            int d = db16(pw) - ref_db16 + band_tilt[b] + gain_db * 16; // dBFS * 16
            int v = ((d - (db_top - db_range) * 16) * 255) / (db_range * 16);
            v = v < 0 ? 0 : (v > 255 ? 255 : v);
            // fast attack, slow release
            int l = level[b];
            if (v >= l)
            {
                l = (l + 3 * v) >> 2;
            }
            else
            {
                l = l - 10 > v ? l - 10 : v;
            }
            level[b] = (uint8_t)l;
            if (l >= peak[b])
            {
                peak[b] = (uint8_t)l;
                peak_hold[b] = 18;
            }
            else if (peak_hold[b])
            {
                peak_hold[b]--;
            }
            else
            {
                peak[b] = peak[b] > 4 ? peak[b] - 4 : 0;
            }
        }
    }

    void decay()
    {
        for (int b = 0; b < bands; b++)
        {
            level[b] = level[b] > 12 ? level[b] - 12 : 0;
            if (peak_hold[b])
            {
                peak_hold[b]--;
            }
            else
            {
                peak[b] = peak[b] > 5 ? peak[b] - 5 : 0;
            }
            if (peak[b] < level[b])
            {
                peak[b] = level[b];
            }
        }
    }

    const uint8_t *levels()
    {
        return level;
    }

    const uint8_t *peaks()
    {
        return peak;
    }

    bool idle()
    {
        for (int b = 0; b < bands; b++)
        {
            if (level[b] || peak[b])
            {
                return false;
            }
        }
        return vu_now_zero();
    }

    // ---- VU meters ---------------------------------------------------------
    static float vu_now[2] = {0, 0};
    static float vu_ms[2] = {0, 0};          // smoothed mean square
    static const float vu_ref_db = 5.2f;     // 0 VU = -5.2 dBFS (sine), i.e. RMS -8.2 dBFS
    static const float vu_power_k = 0.45f;   // power averaging per update (25 / s)
    static const float vu_needle_k = 0.34f;  // needle movement per update
    static uint8_t vu_lamp[2] = {0, 0};

    static float vu_target(uint32_t ms, int gain_db)
    {
        if (ms == 0)
        {
            return 0.0f;
        }
        // dBFS of a sine with this RMS (+3 dB), then VU with 0 VU = -4 dBFS:
        // loud pop recordings swing around -6..0 VU, quieter ones lower
        float db = 10.0f * log10f((float)ms / (32767.0f * 32767.0f)) + 3.01f + (float)gain_db;
        float vu = db + vu_ref_db;
        // a VU meter scale is linear in voltage: -20 VU at 0, +3 VU at 1
        float a = powf(10.0f, vu / 20.0f);
        float p = (a - 0.1f) / (1.2589f - 0.1f); // scale -20 .. +2 VU
        if (p < 0.0f)
        {
            p = 0.0f;
        }
        if (p > 1.06f)
        {
            p = 1.06f; // the needle hits the end stop
        }
        return p;
    }

    void vu_update(uint32_t ms_l, uint32_t ms_r, int gain_db)
    {
        uint32_t ms[2] = {ms_l, ms_r};
        for (int ch = 0; ch < 2; ch++)
        {
            // integrate the power first (the analysis window is only ~10 ms),
            // then move the needle with some inertia
            vu_ms[ch] += ((float)ms[ch] - vu_ms[ch]) * vu_power_k;
            float t = vu_target((uint32_t)vu_ms[ch], gain_db);
            vu_now[ch] += (t - vu_now[ch]) * vu_needle_k;
            // lamp above +1.5 VU
            if (t > 0.94f)
            {
                vu_lamp[ch] = 15;
            }
            else if (vu_lamp[ch])
            {
                vu_lamp[ch]--;
            }
        }
    }

    void vu_decay()
    {
        for (int ch = 0; ch < 2; ch++)
        {
            vu_ms[ch] *= 0.7f;
            vu_now[ch] -= vu_now[ch] * vu_needle_k;
            if (vu_now[ch] < 0.002f)
            {
                vu_now[ch] = 0.0f;
            }
            if (vu_lamp[ch])
            {
                vu_lamp[ch]--;
            }
        }
    }

    int vu_pos(int ch)
    {
        return (int)(vu_now[ch & 1] * 1024.0f);
    }

    bool vu_peak(int ch)
    {
        return vu_lamp[ch & 1] != 0;
    }

    static bool vu_now_zero()
    {
        return vu_now[0] == 0.0f && vu_now[1] == 0.0f && !vu_lamp[0] && !vu_lamp[1] && lr_all_zero();
    }

    // ---- digital level meter -------------------------------------------------
    static float lr_rms_v[2] = {0, 0};
    static float lr_pk_v[2] = {0, 0};
    static uint8_t lr_hold[2] = {0, 0};
    static const float lr_floor = -48.0f;
    static const float lr_offset_db = vu_ref_db - 2.0f; // +2 VU -> 0 dB

    static float to_pos(float db)
    {
        float p = (db - lr_floor) / (-lr_floor);
        return p < 0.0f ? 0.0f : (p > 1.0f ? 1.0f : p);
    }

    void lr_update(uint32_t ms_l, uint32_t ms_r, uint32_t pk_l, uint32_t pk_r, int gain_db)
    {
        uint32_t ms[2] = {ms_l, ms_r};
        uint32_t pk[2] = {pk_l, pk_r};
        for (int ch = 0; ch < 2; ch++)
        {
            // same calibration as the VU meter: the level that pins the VU
            // needle (+2 VU) reaches 0 dB here
            float rdb = ms[ch] ? 10.0f * log10f((float)ms[ch] / (32767.0f * 32767.0f)) + 3.01f + gain_db + lr_offset_db : -100.0f;
            float pdb = pk[ch] ? 20.0f * log10f((float)pk[ch] / 32767.0f) + gain_db + lr_offset_db : -100.0f;
            float rp = to_pos(rdb), pp = to_pos(pdb);
            // RMS: fast up, slow down; peak: instant up, hold, then fall
            lr_rms_v[ch] += (rp - lr_rms_v[ch]) * (rp > lr_rms_v[ch] ? 0.9f : 0.35f);
            if (pp >= lr_pk_v[ch])
            {
                lr_pk_v[ch] = pp;
                lr_hold[ch] = 16; // ~0.4 s at 40 updates / s
            }
            else if (lr_hold[ch])
            {
                lr_hold[ch]--;
            }
            else
            {
                lr_pk_v[ch] -= 0.035f;
                if (lr_pk_v[ch] < lr_rms_v[ch])
                {
                    lr_pk_v[ch] = lr_rms_v[ch];
                }
            }
        }
    }

    void lr_decay()
    {
        lr_update(0, 0, 0, 0, 0);
    }

    int lr_rms(int ch)
    {
        return (int)(lr_rms_v[ch & 1] * 1024.0f);
    }

    int lr_peak(int ch)
    {
        return (int)(lr_pk_v[ch & 1] * 1024.0f);
    }

    static bool lr_all_zero()
    {
        return lr_rms_v[0] < 0.002f && lr_rms_v[1] < 0.002f && lr_pk_v[0] < 0.002f && lr_pk_v[1] < 0.002f;
    }
}
