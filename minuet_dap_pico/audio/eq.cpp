// SPDX-License-Identifier: MIT
// Copyright (c) 2026 bunashimezy (@bushes0)
/*
 * Parametric equalizer (see eq.h).
 */
#pragma GCC optimize("O2")

#include "eq.h"

#include <math.h>
#include <string.h>

#if defined(__arm__) && !defined(EQ_HOST_TEST)
#include "pico.h"
#include "hardware/sync.h"
#else
#define __time_critical_func(f) f
#endif

#ifndef MINUET_EQ_MAX_RATE
#if defined(__ARM_ARCH_6M__)
#define MINUET_EQ_MAX_RATE 48000
#else
#define MINUET_EQ_MAX_RATE 192000
#endif
#endif

#define FS27 (1 << 26)   // full scale of the samples
// Coefficient formats. The response error from rounding them is below
// 0.07 dB for 20 Hz .. 20 kHz, +-12 dB, Q <= 4 at the highest rate.
#if defined(__ARM_ARCH_6M__)
// RP2040 (up to 48 kHz): all in Q28, |c| < 2. A band with a larger b (a high
// shelf boost reaches 7.97) computes y / 2^sh with b / 2^sh (sh = 1, 2) and
// scales its output back.
#define EQ_QA 28
#else
// int64 (up to 192 kHz): a in Q30; b in Q30, Q29 or Q28 by its largest value
#define EQ_QA 30
#endif
#define LIMIT ((1 << 28) - 1) // +6 dB over full scale (after the preamp): beyond it clipped

// ---- coefficients --------------------------------------------------------------
#if defined(__ARM_ARCH_6M__)
struct Biquad
{
    int32_t c[10]; // b2, b1, b0, -a2, -a1 in Q28, each split: c >> 15, c & 0x7FFF (eq_m0.S)
    int32_t sh;    // b scaled by 2^-sh (the band computes y / 2^sh)
};
static_assert(sizeof(Biquad) == 44, "eq_m0.S: c[10] then sh");
#else
struct Biquad
{
    int32_t b0, b1, b2, a1, a2; // a0 = 1
    int32_t bsh;                // b in Q(30 - bsh)
};
#endif

// a worked-out set of settings for one rate
struct Prepared
{
    uint32_t gen = 0xFFFFFFFF; // of the settings
    uint32_t rate = 0;
    bool enabled = false;
    int n = 0;                    // bands with a non-zero gain, packed
    uint8_t key[MINUET_EQ_BANDS]; // their index in the settings
    Biquad bq[MINUET_EQ_BANDS];
    int32_t pre_q = 1 << EQ_QA; // preamp (<= 1)
    int pre_tenth = 0;
};

// ---- settings (core1 -> core0) ----------------------------------------------
// The coefficients take milliseconds (double precision in software): core1
// works them out in eq_set for the rate in use and leaves them in `staged`;
// core0 only takes them over. Only after a change of rate does core0 work
// them out itself (the bus restarts then anyway).
static EqBand set_bands[MINUET_EQ_BANDS];
static int set_n = 0;
static bool set_enabled = false;
static volatile uint32_t set_gen = 0; // changed by eq_set
static Prepared staged;               // by core1, for staged.rate
#if defined(__arm__) && !defined(EQ_HOST_TEST)
static spin_lock_t *set_lock;
static inline uint32_t lock(void)
{
    return set_lock ? spin_lock_blocking(set_lock) : 0;
}
static inline void unlock(uint32_t s)
{
    if (set_lock)
    {
        spin_unlock(set_lock, s);
    }
}
#else
static inline uint32_t lock(void)
{
    return 0;
}
static inline void unlock(uint32_t)
{
}
#endif

// ---- working copy (core0) --------------------------------------------------------
static Prepared work;
static int32_t st[MINUET_EQ_BANDS][2][6]; // per band, channel: x1, x2, y1, y2, e1, e2 (remainders)

static int32_t to_q(double v, int bits)
{
    double r = v * (double)(1u << bits);
    if (r > 2147483647.0)
    {
        r = 2147483647.0;
    }
    if (r < -2147483648.0)
    {
        r = -2147483648.0;
    }
    return (int32_t)lround(r);
}

// coefficients of one band (double), normalised to a0 = 1
static void design(const EqBand &b, double fs, double *c)
{
    double f = b.freq;
    if (f > 0.45 * fs)
    {
        f = 0.45 * fs;
    }
    if (f < 10.0)
    {
        f = 10.0;
    }
    int g = b.gain > 120 ? 120 : (b.gain < -120 ? -120 : b.gain); // +-12 dB: |coefficients| < 4
    double A = pow(10.0, g / 400.0); // gain in 0.1 dB, A = 10^(dB/40)
    double w0 = 2.0 * M_PI * f / fs;
    double cw = cos(w0), sw = sin(w0);
    double q = (b.q < 3 ? 3 : (b.q > 100 ? 100 : b.q)) / 10.0;
    double alpha = sw / (2.0 * q);
    double b0, b1, b2, a0, a1, a2;
    if (b.type == eq_low_shelf || b.type == eq_high_shelf)
    {
        double sa = 2.0 * sqrt(A) * alpha;
        if (b.type == eq_low_shelf)
        {
            b0 = A * ((A + 1) - (A - 1) * cw + sa);
            b1 = 2 * A * ((A - 1) - (A + 1) * cw);
            b2 = A * ((A + 1) - (A - 1) * cw - sa);
            a0 = (A + 1) + (A - 1) * cw + sa;
            a1 = -2 * ((A - 1) + (A + 1) * cw);
            a2 = (A + 1) + (A - 1) * cw - sa;
        }
        else
        {
            b0 = A * ((A + 1) + (A - 1) * cw + sa);
            b1 = -2 * A * ((A - 1) + (A + 1) * cw);
            b2 = A * ((A + 1) + (A - 1) * cw - sa);
            a0 = (A + 1) - (A - 1) * cw + sa;
            a1 = 2 * ((A - 1) - (A + 1) * cw);
            a2 = (A + 1) - (A - 1) * cw - sa;
        }
    }
    else
    {
        b0 = 1 + alpha * A;
        b1 = -2 * cw;
        b2 = 1 - alpha * A;
        a0 = 1 + alpha / A;
        a1 = -2 * cw;
        a2 = 1 - alpha / A;
    }
    c[0] = b0 / a0;
    c[1] = b1 / a0;
    c[2] = b2 / a0;
    c[3] = a1 / a0;
    c[4] = a2 / a0;
}

// |H| in dB at frequency f of the whole chain
static double response_db(const double (*c)[5], int n, double f, double fs)
{
    double w = 2.0 * M_PI * f / fs;
    double cr1 = cos(w), ci1 = -sin(w), cr2 = cos(2 * w), ci2 = -sin(2 * w);
    double p = 1.0;
    for (int i = 0; i < n; i++)
    {
        double nr = c[i][0] + c[i][1] * cr1 + c[i][2] * cr2;
        double ni = c[i][1] * ci1 + c[i][2] * ci2;
        double dr = 1 + c[i][3] * cr1 + c[i][4] * cr2;
        double di = c[i][3] * ci1 + c[i][4] * ci2;
        p *= (nr * nr + ni * ni) / (dr * dr + di * di);
    }
    return 10.0 * log10(p);
}

// coefficients and preamp of settings for a rate
static void compute(const EqBand *b, int n, bool en, uint32_t rate, uint32_t gen, Prepared &out)
{
    out.gen = gen;
    out.rate = rate;
    out.enabled = en;
    double c[MINUET_EQ_BANDS][5];
    int m = 0;
    for (int i = 0; i < n; i++)
    {
        if (b[i].gain == 0)
        {
            continue; // flat: left out
        }
        design(b[i], (double)rate, c[m]);
        double bmax = fabs(c[m][0]);
        bmax = fabs(c[m][1]) > bmax ? fabs(c[m][1]) : bmax;
        bmax = fabs(c[m][2]) > bmax ? fabs(c[m][2]) : bmax;
        Biquad &q = out.bq[m];
#if defined(__ARM_ARCH_6M__)
        q.sh = bmax < 1.99 ? 0 : (bmax < 3.99 ? 1 : 2);
        static const uint8_t order[5] = {2, 1, 0, 4, 3};
        for (int j = 0; j < 5; j++)
        {
            int o = order[j];
            double v = (o < 3) ? ldexp(c[m][o], -q.sh) : -c[m][o];
            int32_t v28 = to_q(v, EQ_QA);
            q.c[j * 2] = v28 >> 15;
            q.c[j * 2 + 1] = v28 & 0x7FFF;
        }
#else
        q.bsh = bmax < 1.99 ? 0 : (bmax < 3.99 ? 1 : 2);
        int qb = 30 - q.bsh;
        q.b0 = to_q(c[m][0], qb);
        q.b1 = to_q(c[m][1], qb);
        q.b2 = to_q(c[m][2], qb);
        q.a1 = to_q(c[m][3], EQ_QA);
        q.a2 = to_q(c[m][4], EQ_QA);
#endif
        out.key[m] = (uint8_t)i;
        m++;
    }
    out.n = m;

    // preamp: the highest point of the response (20 Hz .. 20 kHz) brought to 0 dB
    double peak = 0;
    double fmax = 20000.0 < 0.45 * rate ? 20000.0 : 0.45 * rate;
    for (int k = 0; k <= 96 && m > 0; k++)
    {
        double f = 20.0 * pow(fmax / 20.0, k / 96.0);
        double db = response_db(c, m, f, (double)rate);
        if (db > peak)
        {
            peak = db;
        }
    }
    if (peak > 24.0)
    {
        peak = 24.0;
    }
    out.pre_tenth = -(int)lround(peak * 10.0);
    out.pre_q = to_q(pow(10.0, -peak / 20.0), EQ_QA);
}

// core0: use a worked-out set; the state of each band follows it (no jump
// when another band is changed)
static void adopt(const Prepared &p)
{
    static int32_t old_state[MINUET_EQ_BANDS][2][6];
    memcpy(old_state, st, sizeof(st));
    for (int m = 0; m < p.n; m++)
    {
        bool found = false;
        for (int k = 0; k < work.n; k++)
        {
            if (work.key[k] == p.key[m])
            {
                memcpy(st[m], old_state[k], sizeof(st[m]));
                found = true;
                break;
            }
        }
        if (!found)
        {
            memset(st[m], 0, sizeof(st[m]));
        }
    }
    work = p;
}

void eq_set(const EqBand *bands, int n, bool enabled, uint32_t rate)
{
    if (n > MINUET_EQ_BANDS)
    {
        n = MINUET_EQ_BANDS;
    }
#if defined(__arm__) && !defined(EQ_HOST_TEST)
    if (!set_lock)
    {
        set_lock = spin_lock_instance((uint)spin_lock_claim_unused(true));
    }
#endif
    uint32_t s = lock();
    for (int i = 0; i < n; i++)
    {
        set_bands[i] = bands[i];
    }
    set_n = n;
    set_enabled = enabled;
    uint32_t gen = set_gen + 1;
    set_gen = gen;
    unlock(s);
    if (rate == 0 || rate > MINUET_EQ_MAX_RATE)
    {
        return; // core0 works them out for the rate it gets
    }
    static Prepared tmp; // core1 only
    compute(bands, n, enabled, rate, gen, tmp);
    s = lock();
    if (set_gen == gen) // not changed meanwhile
    {
        staged = tmp;
    }
    unlock(s);
}

// core0, between blocks: new settings or another rate
static void update(uint32_t rate)
{
    static Prepared tmp;
    uint32_t s = lock();
    uint32_t gen = set_gen;
    if (staged.gen == gen && staged.rate == rate)
    {
        tmp = staged;
        unlock(s);
    }
    else
    {
        EqBand b[MINUET_EQ_BANDS];
        int n = set_n;
        bool en = set_enabled;
        for (int i = 0; i < n; i++)
        {
            b[i] = set_bands[i];
        }
        unlock(s);
        compute(b, n, en, rate, gen, tmp);
    }
    adopt(tmp);
}

bool eq_active(uint32_t rate)
{
    return set_enabled && (set_n > 0) && (rate > 0) && (rate <= MINUET_EQ_MAX_RATE);
}

int eq_preamp_tenth_db(void)
{
    return work.pre_tenth;
}

void eq_reset(void)
{
    memset(st, 0, sizeof(st));
}

#if defined(__ARM_ARCH_6M__)
// RP2040 has no 32 x 32 -> 64 multiply: c * s is taken as four 15-bit partial
// products (c = ch * 2^15 + cl, s = sh * 2^15 + sl; ch, sh signed, cl, sl in
// 0 .. 2^15 - 1) summed exactly in h (x 2^30), m (x 2^15) and l (x 1).
// |c| < 2^29 and |s| <= 2^28: ch * sl < 2^29, cl * sh < 2^28, cl * sl < 2^30,
// so m holds two terms and l (unsigned) four before they are carried up.
#define EQ_MAC(ch, cl, s)                                                                                              \
    do                                                                                                                 \
    {                                                                                                                  \
        int32_t sh_ = (s) >> 15, sl_ = (s) & 0x7FFF;                                                                   \
        h += (ch) * sh_;                                                                                               \
        m += (ch) * sl_ + (cl) * sh_;                                                                                  \
        l += (uint32_t)((cl) * sl_);                                                                                   \
    } while (0)
#define EQ_CARRY_M()                                                                                                   \
    do                                                                                                                 \
    {                                                                                                                  \
        h += m >> 15;                                                                                                  \
        m &= 0x7FFF;                                                                                                   \
    } while (0)

static inline int32_t clip(int32_t v) // to -2^28 .. 2^28 - 1 (as eq_m0.S)
{
    return v > LIMIT ? LIMIT : (v < -LIMIT - 1 ? -LIMIT - 1 : v);
}
#endif

#if defined(__ARM_ARCH_6M__)
extern "C" void eq_band_m0(const Biquad *q, int32_t *st6, int32_t *p, uint32_t n); // eq_m0.S

// one band, one channel (p: stride 2), n frames. The reference for eq_m0.S
// (used by the host tests).
#if defined(EQ_HOST_TEST)
static void band_m0(const Biquad *q, int32_t *st6, int32_t *p, uint32_t n)
{
    const int32_t *c = q->c;
    const int sh = q->sh;
    int32_t x1 = st6[0], x2 = st6[1], y1 = st6[2], y2 = st6[3], e1 = st6[4], e2 = st6[5];
    for (; n; n--, p += 2)
    {
        int32_t x = *p;
        // exact sum in Q28: h * 2^30 + m * 2^15 + l, then the error feedback
        int32_t h = 0, m = 0;
        uint32_t l = 0;
        EQ_MAC(c[0], c[1], x2);
        EQ_MAC(c[2], c[3], x1);
        EQ_CARRY_M();
        EQ_MAC(c[4], c[5], x);
        EQ_MAC(c[6], c[7], y2);
        EQ_CARRY_M();
        int32_t lf = (int32_t)(l & 0x7FFF) + 2 * e1 - e2;
        m += (int32_t)(l >> 15);
        l = 0;
        EQ_MAC(c[8], c[9], y1);
        lf += (int32_t)l;
        m += lf >> 15;
        EQ_CARRY_M();
#if defined(EQ_HOST_TEST) && !defined(__arm__)
        {
            int64_t ex = 2 * (int64_t)e1 - e2;
            const int32_t sv[5] = {x2, x1, x, y2, y1};
            for (int j = 0; j < 5; j++)
            {
                ex += (int64_t)(c[j * 2] * 32768 + c[j * 2 + 1]) * sv[j];
            }
            if (ex != (int64_t)h * (1 << 30) + (int64_t)m * 32768 + (lf & 0x7FFF))
            {
                extern void eq_test_fail(void);
                eq_test_fail();
            }
        }
#endif
        // y = h * 4 + m >> 13; the rest is the remainder (Q28)
        int32_t y;
        e2 = e1;
        if (h > (LIMIT >> 2) || h < -(LIMIT >> 2) - 1)
        {
            y = (h > 0) ? LIMIT : -LIMIT;
            e1 = e2 = 0;
        }
        else
        {
            y = h * 4 + (m >> 13);
            e1 = ((m & 0x1FFF) << 15) | (lf & 0x7FFF);
        }
        x2 = x1;
        x1 = x;
        y2 = y1;
        y1 = y;
        *p = clip(y * (1 << sh));
    }
    st6[0] = x1;
    st6[1] = x2;
    st6[2] = y1;
    st6[3] = y2;
    st6[4] = e1;
    st6[5] = e2;
}
#endif
#endif

void __time_critical_func(eq_process)(int32_t *lr, uint32_t n, uint32_t rate)
{
    if ((set_gen != work.gen) || (rate != work.rate))
    {
        update(rate);
    }
    if (!work.enabled)
    {
        return;
    }
    const int nb = work.n;
    const int32_t pre = work.pre_q;
    const Biquad *bq = work.bq;
#if defined(__ARM_ARCH_6M__)
    // preamp
    for (uint32_t i = 0; i < n * 2; i++)
    {
        int32_t h = 0, m = 0;
        uint32_t l = 0;
        EQ_MAC(pre >> 15, pre & 0x7FFF, lr[i]);
        m += (int32_t)(l >> 15) + (1 << 12); // rounded
        lr[i] = h * 4 + (m >> 13);
    }
    for (int k = 0; k < nb; k++)
    {
#if defined(EQ_HOST_TEST) && !defined(__arm__)
        band_m0(&bq[k], st[k][0], lr, n);
        band_m0(&bq[k], st[k][1], lr + 1, n);
#else
#if defined(EQ_HOST_TEST)
        extern int eq_use_ref; // emulator test: the C reference instead
        if (eq_use_ref)
        {
            band_m0(&bq[k], st[k][0], lr, n);
            band_m0(&bq[k], st[k][1], lr + 1, n);
            continue;
        }
#endif
        eq_band_m0(&bq[k], st[k][0], lr, n);
        eq_band_m0(&bq[k], st[k][1], lr + 1, n);
#endif
    }
#else
    for (uint32_t i = 0; i < n; i++)
    {
        for (int ch = 0; ch < 2; ch++)
        {
            int32_t x = (int32_t)(((int64_t)pre * lr[i * 2 + ch] + (1 << (EQ_QA - 1))) >> EQ_QA);
            for (int k = 0; k < nb; k++)
            {
                // Direct form I with second-order error feedback: the sum is
                // exact and its remainders come back as 2 e1 - e2. The rounding
                // noise is then shaped by (1 - 1/z)^2 / A(z), about flat, where
                // plain rounding gives 1 / A(z): +60 dB or more near a low
                // frequency pole, and a dead band (a stuck offset).
                const Biquad &q = bq[k];
                int32_t *s = st[k][ch];
                int32_t y;
                int64_t acc = (((int64_t)q.b0 * x + (int64_t)q.b1 * s[0] + (int64_t)q.b2 * s[1]) * (1 << q.bsh)) -
                              (int64_t)q.a1 * s[2] - (int64_t)q.a2 * s[3] + 2 * (int64_t)s[4] - s[5];
                int64_t y64 = acc >> EQ_QA;
                s[5] = s[4];
                s[4] = (int32_t)(acc - y64 * ((int64_t)1 << EQ_QA));
                y = (int32_t)y64;
                if (y64 > LIMIT || y64 < -LIMIT)
                {
                    y = (y64 > 0) ? LIMIT : -LIMIT;
                    s[4] = s[5] = 0;
                }
                s[1] = s[0];
                s[0] = x;
                s[3] = s[2];
                s[2] = y;
                x = y;
            }
            lr[i * 2 + ch] = x;
        }
    }
#endif
}
