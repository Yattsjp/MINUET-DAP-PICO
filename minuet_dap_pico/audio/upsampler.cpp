// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Bunaudio (bunashimezy)
/*
 * Upsampler (see upsampler.h).
 *
 * FIR halfband, length 4K-1, gain 2 (zero stuffing halves the level): of the
 * two outputs per input sample one is the input delayed by K-1, the other
 *     sum_j g[j] * (x[n-j] + x[n-2K+1+j]),  j = 0..K-1.
 * The RP2040 has a 32 x 32 -> 32 bit multiplier only, so every pair p is
 * split into p >> 15 (with a Q21 coefficient) and its low 15 bits (with a
 * Q15 coefficient); both sums stay inside 32 bits for these filters
 * (checked by the design script).
 *
 * IIR halfband: y_even = A0(x), y_odd = A1(x), A = chain of first order
 * allpass sections y[n] = x[n-1] + a * (x[n] - y[n-1]) at the input rate,
 * a in Q30, with 2 extra bits of precision inside.
 *
 * Both channels are filtered together (the coefficients are loaded once).
 * The multiply-accumulate loop of the FIR is in ups_fir.S (Cortex-M0+).
 */
#pragma GCC optimize("O2")

#include "upsampler.h"

#include <string.h>

#include "upsampler_coefs.h"

#if defined(__arm__) && !defined(UPS_CYCLE_TEST)
#include "pico.h" // __time_critical_func: the inner loops run from RAM
#else
#define __time_critical_func(f) f
#endif

#define FIR_KMAX HB_SHARP_K

extern "C" void ups_fir_dot2(const int32_t *a, const int32_t *b, const int32_t *c, int k, int32_t *out);

#if !defined(__arm__)
// the same as ups_fir.S (host tests)
extern "C" void ups_fir_dot2(const int32_t *a, const int32_t *b, const int32_t *c, int k, int32_t *out)
{
    for (int ch = 0; ch < 2; ch++)
    {
        int32_t acc_h = 0, acc_l = 0;
        for (int j = 0; j < k; j++)
        {
            int32_t p = a[2 * j + ch] + b[2 * j + ch];
            acc_h += (p >> 15) * c[2 * j];
            acc_l += (p & 0x7FFF) * c[2 * j + 1];
        }
        out[ch] = (acc_h >> 6) + ((((acc_h & 63) << 9) + acc_l + (1 << 14)) >> 15);
    }
}
#endif

// The window of the last 2k stereo frames is kept twice: oldest first (fwd)
// and newest first (rev), each stored twice so that it never wraps while
// read; the symmetric pairs are then fwd[j] + rev[j], both read forwards.
struct FirHalfband
{
    const int32_t *c; // k pairs (Q21, Q15)
    int k;            // pairs
    int n;            // window = 2k frames
    int pos;
    int32_t *fwd;     // 2 x n stereo frames each
    int32_t *rev;
};

// allpass coefficient split for 32-bit multiplies: a = h * 2^15 + l
struct ApCoef
{
    int32_t h, l;
};

struct AllpassHalfband
{
    ApCoef c0[AP_STAGE1_N0], c1[AP_STAGE1_N0];
    int n0, n1;
    int32_t s0[AP_STAGE1_N0][4]; // per section: x[n-1] L, R, y[n-1] L, R
    int32_t s1[AP_STAGE1_N0][4];
};

static int32_t fir1_buf[2][2 * 4 * FIR_KMAX];
static int32_t fir2_buf[2][2 * 4 * HB_STAGE2_K];
static FirHalfband fir1 = {nullptr, 0, 0, 0, fir1_buf[0], fir1_buf[1]};
static FirHalfband fir2 = {nullptr, 0, 0, 0, fir2_buf[0], fir2_buf[1]};
static AllpassHalfband ap1, ap2;
static int factor = 1;
static int filter = ups_filter_sharp;

static void fir_init(FirHalfband &f, const int32_t *c, int k)
{
    f.c = c;
    f.k = k;
    f.n = 2 * k;
    f.pos = 0;
    memset(f.fwd, 0, sizeof(int32_t) * 4 * f.n);
    memset(f.rev, 0, sizeof(int32_t) * 4 * f.n);
}

static void ap_init(AllpassHalfband &a, const int32_t *a0, int n0, const int32_t *a1, int n1)
{
    memset(&a, 0, sizeof(a));
    a.n0 = n0;
    a.n1 = n1;
    for (int i = 0; i < n0; i++)
    {
        a.c0[i].h = a0[i] >> 15;
        a.c0[i].l = a0[i] & 0x7FFF;
    }
    for (int i = 0; i < n1; i++)
    {
        a.c1[i].h = a1[i] >> 15;
        a.c1[i].l = a1[i] & 0x7FFF;
    }
}

static void init_all(void)
{
    if (filter == ups_filter_slow)
    {
        fir_init(fir1, hb_slow, HB_SLOW_K);
    }
    else
    {
        fir_init(fir1, hb_sharp, HB_SHARP_K);
    }
    fir_init(fir2, hb_stage2, HB_STAGE2_K);
    ap_init(ap1, ap_stage1_a0, AP_STAGE1_N0, ap_stage1_a1, AP_STAGE1_N1);
    ap_init(ap2, ap_stage2_a0, AP_STAGE2_N0, ap_stage2_a1, AP_STAGE2_N1);
}

void ups_configure(int f, int flt)
{
    factor = (f == 2 || f == 4) ? f : 1;
    filter = (flt >= 0 && flt < ups_filters) ? flt : ups_filter_sharp;
    init_all();
}

int ups_factor(void)
{
    return factor;
}

int ups_filter(void)
{
    return filter;
}

void ups_reset(void)
{
    init_all();
}

// one stereo frame x -> two stereo frames o[0..1], o[2..3] (in time order)
static void __time_critical_func(fir_step)(FirHalfband &f, const int32_t *x, int32_t *o)
{
    const int n = f.n;
    int pos = f.pos + 1;
    if (pos >= n)
    {
        pos = 0;
    }
    f.pos = pos;
    // fwd: frames pos + 1 .. pos + n = oldest .. x
    int32_t *w = &f.fwd[2 * pos];
    w[0] = x[0];
    w[1] = x[1];
    w[2 * n] = x[0];
    w[2 * n + 1] = x[1];
    // rev: frames r .. r + n - 1 = x .. oldest
    const int r = n - 1 - pos;
    int32_t *v = &f.rev[2 * r];
    v[0] = x[0];
    v[1] = x[1];
    v[2 * n] = x[0];
    v[2 * n + 1] = x[1];
    ups_fir_dot2(w + 2, v, f.c, f.k, o);
    o[2] = v[2 * (f.k - 1)]; // x[n-k+1]
    o[3] = v[2 * (f.k - 1) + 1];
}

// (a * d) >> 30 for a = h * 2^15 + l (0 <= a < 2^30), |d| < 2^28, with
// 32-bit multiplies only
static inline int32_t mul_q30(const ApCoef &a, int32_t d)
{
    int32_t dh = d >> 15, dl = d & 0x7FFF;
    int32_t mid = a.h * dl + a.l * dh + ((a.l * dl) >> 15);
    return a.h * dh + ((mid + (1 << 14)) >> 15);
}

// chain of allpass sections, both channels (x: L, R in and out)
static inline void ap_chain(const ApCoef *c, int n, int32_t (*s)[4], int32_t *x)
{
    int32_t l = x[0], r = x[1];
    for (int i = 0; i < n; i++)
    {
        int32_t *st = s[i];
        int32_t yl = st[0] + mul_q30(c[i], l - st[2]);
        int32_t yr = st[1] + mul_q30(c[i], r - st[3]);
        st[0] = l;
        st[1] = r;
        st[2] = yl;
        st[3] = yr;
        l = yl;
        r = yr;
    }
    x[0] = l;
    x[1] = r;
}

static void __time_critical_func(ap_step)(AllpassHalfband &a, const int32_t *x, int32_t *o)
{
    // 2 bits below the 24-bit sample (|d| stays below 2^28)
    int32_t e[2] = {x[0] * 4, x[1] * 4};
    int32_t d[2] = {e[0], e[1]};
    ap_chain(a.c0, a.n0, a.s0, e);
    ap_chain(a.c1, a.n1, a.s1, d);
    o[0] = (e[0] + 2) >> 2;
    o[1] = (e[1] + 2) >> 2;
    o[2] = (d[0] + 2) >> 2;
    o[3] = (d[1] + 2) >> 2;
}

static inline int32_t to_bus(int32_t v)
{
    if (v > 0x7FFFFF)
    {
        v = 0x7FFFFF;
    }
    else if (v < -0x800000)
    {
        v = -0x800000;
    }
    return (int32_t)((uint32_t)v << 8);
}

void __time_critical_func(ups_process)(const int32_t *in, uint32_t n, int32_t *out)
{
    const int f = factor;
    const bool iir = (filter == ups_filter_minimum_phase);
    for (uint32_t i = 0; i < n; i++)
    {
        int32_t y2[4];
        if (iir)
        {
            ap_step(ap1, in + i * 2, y2);
        }
        else
        {
            fir_step(fir1, in + i * 2, y2);
        }
        if (f == 2)
        {
            for (int k = 0; k < 4; k++)
            {
                out[k] = to_bus(y2[k]);
            }
            out += 4;
            continue;
        }
        for (int h = 0; h < 2; h++)
        {
            int32_t y4[4];
            if (iir)
            {
                ap_step(ap2, y2 + h * 2, y4);
            }
            else
            {
                fir_step(fir2, y2 + h * 2, y4);
            }
            for (int k = 0; k < 4; k++)
            {
                out[k] = to_bus(y4[k]);
            }
            out += 4;
        }
    }
}
