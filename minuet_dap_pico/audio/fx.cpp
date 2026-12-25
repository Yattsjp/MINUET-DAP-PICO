// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Bunaudio (bunashimezy)
/*
 * Sound effects (see fx.h). 32-bit integers only: the RP2040 has neither a
 * 64-bit multiply nor an FPU. The dry signal passes through multiplications
 * with rounding errors at the 27-bit level only.
 */
#pragma GCC optimize("O2")

#include "fx.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "eq.h"

#define FS27 (1 << 26)

// v * c / 2^15, |v| <= 2^27, 0 <= c < 5.6 * 2^15 for |v| <= 2^26
static inline int32_t mul15(int32_t v, uint32_t c)
{
#if defined(__ARM_ARCH_6M__)
    int32_t h = (v >> 14) * (int32_t)c;
    uint32_t l = (uint32_t)(v & 0x3FFF) * c;
    return (h + (int32_t)(l >> 14)) >> 1; // the same as the 64-bit product
#else
    return (int32_t)(((int64_t)v * c) >> 15);
#endif
}

// ---- settings (core1 -> core0): one word, so always consistent ----
static volatile uint32_t settings = 0; // vocal + 3, width + 3, tube, bass, night: 4 bits each; 0: all off

static uint32_t pack(int vocal, int width, int tube, int bass, int night)
{
    if (!vocal && !width && !tube && !bass && !night)
    {
        return 0;
    }
    return (uint32_t)((vocal + 3) | ((width + 3) << 4) | (tube << 8) | (bass << 12) | (night << 16)) | (1u << 31);
}

static int lim(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

void fx_set(int vocal, int width, int tube, int bass, int night)
{
    settings = pack(lim(vocal, -3, 3), lim(width, -3, 3), lim(tube, 0, 3), lim(bass, 0, 3), lim(night, 0, 3));
}

bool fx_active(uint32_t rate)
{
    return (settings != 0) && (rate > 0) && (rate <= eq_max_rate());
}

// ---- working set (core0) ----
static struct
{
    uint32_t set = 0, rate = 0;
    int vocal, width, tube, bass, night;
    int rsh;               // rate / 48 kHz as a shift
    uint32_t k2, k3;       // tube: x^2, x^3 (Q13)
    uint32_t mix;          // bass harmonics (Q15)
    uint32_t a_lp, a_hp, a_top; // one-pole coefficients of the bass path (Q15)
    uint32_t side;         // gain of the sides (Q15)
    uint32_t att;          // attenuation against clipping (Q15)
    int32_t nslope;        // night: 1 - 1/ratio (Q15)
    int32_t nmax;          // most gain, log2 (Q16)
    int32_t t_att, t_rel;  // its times in samples
    volatile int head_tenth = 0;
} w;

static struct
{
    int32_t dc[2];                      // tube
    int32_t lp1, lp2, lp3, env, hp, top; // bass
    int32_t ng;                         // night: gain, log2 (Q16)
    uint32_t ngain;                     // the same, Q15
    uint32_t att, side;                 // as reached (no jump after a change)
} s;

void fx_reset(void)
{
    memset(&s, 0, sizeof(s));
    s.ngain = 1 << 15;
    s.att = w.att ? w.att : (1 << 15);
    s.side = w.side ? w.side : (1 << 15);
    eq_mid_reset();
}

int fx_headroom_tenth_db(void)
{
    return settings ? w.head_tenth : 0;
}

static void prepare(uint32_t set, uint32_t rate)
{
    const bool first = (w.set == 0) || (w.rate != rate);
    w.vocal = (int)(set & 15) - 3;
    w.width = (int)((set >> 4) & 15) - 3;
    w.tube = (set >> 8) & 15;
    w.bass = (set >> 12) & 15;
    w.night = (set >> 16) & 15;
    w.set = set;
    w.rate = rate;
    w.rsh = rate > 96000 ? 2 : (rate > 48000 ? 1 : 0);
    const float fs = (float)rate;

    // tube: at full scale a sine gets k2 / 2 of 2nd and k3 / 4 of 3rd
    // harmonic: 0.4 / 1.2 / 3 % and a quarter of it (less at lower levels)
    static const uint16_t k2[4] = {0, 66, 197, 492};
    w.k2 = k2[w.tube];
    w.k3 = w.k2 / 2;

    // bass: below about 120 Hz; harmonics added from 40 to 700 Hz
    auto pole = [fs](float f) { return (uint32_t)(32768.0f * (1.0f - expf(-6.2831853f * f / fs)) + 0.5f); };
    static const uint16_t mix[4] = {0, 16384, 29491, 49152};
    w.mix = mix[w.bass];
    w.a_lp = pole(150.0f);
    w.a_hp = pole(40.0f);
    w.a_top = pole(700.0f);

    // night: ratio 1.5 / 2 / 3, up to 6 / 10 / 14 dB
    static const int32_t slope[4] = {0, 10923, 16384, 21845}, most[4] = {0, 65321, 108868, 152416};
    w.nslope = slope[w.night];
    w.nmax = most[w.night];
    w.t_att = (int32_t)(rate / 100);
    w.t_rel = (int32_t)(rate * 6 / 10);

    // middle and sides
    if (w.vocal)
    {
        eq_mid_set(EqBand{eq_peak, 1800, (int16_t)(w.vocal * 20), 50}, rate);
    }
    w.side = (uint32_t)(32768.0f * powf(10.0f, w.width * (w.width > 0 ? 1.5f : 3.0f) / 20.0f) + 0.5f);

    // room for what the effects add
    static const float bass_db[4] = {0, 1.5f, 2.5f, 4.0f}, tube_db[4] = {0, 0.05f, 0.15f, 0.3f};
    float ms = w.vocal > 0 ? w.vocal * 2.0f : 0.0f, sd = w.width > 0 ? w.width * 1.5f : 0.0f;
    float db = bass_db[w.bass] + tube_db[w.tube] + (ms > sd ? ms : sd);
    w.att = (uint32_t)(32768.0f * powf(10.0f, -db / 20.0f) + 0.5f);
    w.head_tenth = -(int)(db * 10.0f + 0.5f);
    if (first)
    {
        fx_reset();
    }
}

// ---- night: one gain per block, from its peak ----
// log2 of v (1 .. 2^31), Q16; error below 0.01
static int32_t log2_q16(uint32_t v)
{
    int n = 31 - __builtin_clz(v);
    uint32_t m = (n > 15) ? (v >> (n - 15)) : (v << (15 - n)); // 1.0 .. 2.0 in Q15
    uint32_t f = m - 32768;
    return (n << 16) + (int32_t)((f * (44024 - ((f * 11256) >> 15))) >> 14);
}

// 2^x of x >= 0 (Q16) in Q15
static uint32_t exp2_q15(int32_t x)
{
    uint32_t f = (x >> 1) & 0x7FFF; // Q15
    uint32_t m = 32768 + ((f * (21512 + ((f * 11256) >> 15))) >> 15);
    return m << (x >> 16);
}

static void night(int32_t *lr, uint32_t n)
{
    int32_t pk = 0;
    for (uint32_t i = 0; i < n * 2; i++)
    {
        int32_t v = abs(lr[i]);
        pk = v > pk ? v : pk;
    }
    int32_t want = w.nmax;
    if (pk > 0)
    {
        int32_t under = (26 << 16) - log2_q16((uint32_t)pk); // octaves below full scale
        under = under < 0 ? 0 : under;
        if (under < (8 << 16))
        {
            int32_t g = ((under >> 4) * w.nslope) >> 11;
            want = g < want ? g : want;
        }
    }
    int32_t d = want - s.ng;
    s.ng += d * (int32_t)n / (d < 0 ? w.t_att : w.t_rel);
    uint32_t g0 = s.ngain, g1 = exp2_q15(s.ng);
    // a sudden loud sound must not go over full scale
    if (pk > (1 << 20))
    {
        uint32_t most = ((1u << 31) / (((uint32_t)pk >> 9) + 1)) << 1; // 2^26 / pk in Q15, rounded down
        if (most < 32768)
        {
            most = 32768;
        }
        if (g0 > most || g1 > most)
        {
            g0 = g0 > most ? most : g0;
            g1 = g1 > most ? most : g1;
            s.ng = log2_q16(g1) - (15 << 16);
            s.ng = s.ng < 0 ? 0 : s.ng;
        }
    }
    s.ngain = g1;
    int32_t acc = (int32_t)(g0 << 8), step = ((int32_t)(g1 - g0) * 256) / (int32_t)n;
    for (uint32_t i = 0; i < n; i++)
    {
        acc += step;
        uint32_t g = (uint32_t)acc >> 8;
        lr[i * 2] = mul15(lr[i * 2], g);
        lr[i * 2 + 1] = mul15(lr[i * 2 + 1], g);
    }
}

// ---- tube: x + k2 x^2 - k3 x^3, without the shift of the zero line ----
static void tube(int32_t *p, uint32_t n, int32_t &dc)
{
    const int32_t k2 = (int32_t)w.k2, k3 = (int32_t)w.k3;
    const int a = w.rsh, k = 9 + a;
    int32_t acc = dc;
    for (; n; n--, p += 2)
    {
        int32_t x = *p;
        int32_t u = x >> 11; // 16 bits: the harmonics are far below the signal
        u = u > 32767 ? 32767 : (u < -32767 ? -32767 : u);
        int32_t sq = u * u;
        int32_t t2 = ((sq >> 13) * k2) >> 4;
        int32_t t3 = ((((sq >> 15) * u) >> 13) * k3) >> 4;
        int32_t avg = acc >> k;
        acc += (t2 >> a) - avg;
        *p = x + t2 - (avg << a) - t3;
    }
    dc = acc;
}

// ---- bass: 2nd harmonic from |b|, 3rd from b clipped at half its level ----
static void bass(int32_t *lr, uint32_t n)
{
    int32_t l1 = s.lp1, l2 = s.lp2, l3 = s.lp3, env = s.env, hp = s.hp, top = s.top;
    const uint32_t a = w.a_lp, ah = w.a_hp, at = w.a_top, mix = w.mix;
    const int dec = 12 + w.rsh;
    for (uint32_t i = 0; i < n; i++)
    {
        int32_t m = (lr[i * 2] + lr[i * 2 + 1]) >> 1;
        l1 += mul15(m - l1, a);
        l2 += mul15(l1 - l2, a);
        l3 += mul15(l2 - l3, a);
        int32_t b = l3, r = abs(b);
        env -= env >> dec;
        env = r > env ? r : env;
        int32_t h = env >> 1;
        int32_t c = b > h ? h : (b < -h ? -h : b);
        // 0.609 b takes the fundamental out of the clipped part
        int32_t v = r + 2 * (c - mul15(b, 19956));
        hp += mul15(v - hp, ah);
        top += mul15(v - hp - top, at);
        int32_t add = mul15(top, mix);
        lr[i * 2] += add;
        lr[i * 2 + 1] += add;
    }
    s.lp1 = l1, s.lp2 = l2, s.lp3 = l3, s.env = env, s.hp = hp, s.top = top;
}

void fx_process(int32_t *lr, uint32_t n, uint32_t rate)
{
    uint32_t set = settings;
    if (set == 0 || n == 0)
    {
        w.set = 0; // the next start is a fresh one
        return;
    }
    if (set != w.set || rate != w.rate)
    {
        prepare(set, rate);
    }
    if (w.night)
    {
        night(lr, n);
    }
    else
    {
        s.ng = 0;
        s.ngain = 1 << 15;
    }
    if (w.tube)
    {
        tube(lr, n, s.dc[0]);
        tube(lr + 1, n, s.dc[1]);
    }
    if (w.bass)
    {
        bass(lr, n);
    }

    // attenuation and the gain of the sides move to their value in small steps
    auto towards = [](uint32_t &v, uint32_t to) {
        int32_t d = (int32_t)(to - v);
        v = (abs(d) < 16) ? to : (uint32_t)((int32_t)v + d / 16);
    };
    const uint32_t att0 = s.att;
    towards(s.att, w.att);
    int32_t acc = (int32_t)(att0 << 8), step = ((int32_t)(s.att - att0) * 256) / (int32_t)n;
    if (w.vocal || (w.width || s.side != (1u << 15)))
    {
        towards(s.side, w.side);
        const uint32_t side = s.side;
        for (uint32_t i = 0; i < n; i++)
        {
            int32_t l = lr[i * 2], r = lr[i * 2 + 1];
            lr[i * 2] = (l + r) >> 1;
            lr[i * 2 + 1] = mul15((l - r) >> 1, side);
        }
        if (w.vocal)
        {
            eq_mid_process(lr, n);
        }
        for (uint32_t i = 0; i < n; i++)
        {
            acc += step;
            uint32_t g = (uint32_t)acc >> 8;
            int32_t m = lr[i * 2], d = lr[i * 2 + 1];
            lr[i * 2] = mul15(m + d, g);
            lr[i * 2 + 1] = mul15(m - d, g);
        }
    }
    else if (att0 != (1u << 15) || step)
    {
        for (uint32_t i = 0; i < n; i++)
        {
            acc += step;
            uint32_t g = (uint32_t)acc >> 8;
            lr[i * 2] = mul15(lr[i * 2], g);
            lr[i * 2 + 1] = mul15(lr[i * 2 + 1], g);
        }
    }
}
