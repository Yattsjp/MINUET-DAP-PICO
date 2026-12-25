// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Bunaudio (bunashimezy)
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
// bands of the user + tone tilt + loudness compensation
#define EQ_STAGES (MINUET_EQ_BANDS + 2)
#define LIMIT ((1 << 28) - 1) // +6 dB over full scale (after the preamp): beyond it clipped

// ---- coefficients --------------------------------------------------------------
#if defined(__ARM_ARCH_6M__)
struct Biquad
{
    int32_t c[10]; // b2, b1, b0, -a2, -a1 in Q28, each split: c >> 15, c & 0x7FFF (eq_m0.S)
    int32_t sh;    // b scaled by 2^-sh (the band computes y / 2^sh)
};
static_assert(sizeof(Biquad) == 44, "eq_m0.S: c[10] then sh");
// crossfeed for eq_xf_m0.S: lo b0, -a1; hi b1, b0, -a1 (Q28, split)
struct XfeedM0
{
    int32_t c[10];
};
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
    int n = 0;              // bands with a non-zero gain, packed
    uint8_t key[EQ_STAGES]; // their index in the settings
    Biquad bq[EQ_STAGES];
    bool xf = false;        // crossfeed
    Biquad xlo, xhi;        // its low pass (to the other side) and direct filter
#if defined(__ARM_ARCH_6M__)
    XfeedM0 xm;             // the same for eq_xf_m0.S
#endif
    int32_t pre_q = 1 << EQ_QA; // preamp (<= 1)
    int pre_tenth = 0;
};

// ---- settings (core1 -> core0) ----------------------------------------------
// The coefficients take milliseconds (double precision in software): core1
// works them out in eq_set for the rate in use and leaves them in `staged`;
// core0 only takes them over. Only after a change of rate does core0 work
// them out itself (the bus restarts then anyway).
struct Settings
{
    EqBand b[EQ_STAGES];
    int n = 0;
    int n_nopre = 0; // the last n_nopre bands are left out of the preamp
    int xfeed = 0;   // crossfeed 0 (off) .. 3
};
static Settings set_s;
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
static int32_t st[EQ_STAGES][2][6]; // per band, channel: x1, x2, y1, y2, e1, e2 (remainders)
static int32_t xst[2][2][6];         // crossfeed: low pass, direct; per channel
#if defined(__ARM_ARCH_6M__)
static int32_t xst_m0[2][8]; // the same for eq_xf_m0.S, per channel
extern "C" void eq_xfeed_m0(const XfeedM0 *q, int32_t *st, int32_t *lr, uint32_t n);
#endif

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
    double q = (b.q < 30 ? 30 : (b.q > 1000 ? 1000 : b.q)) / 100.0;
    double alpha = sw / (2.0 * q);
    double b0, b1, b2, a0, a1, a2;
    if (b.type == eq_loudness_pair)
    {
        // gentle (6 dB / octave) shelves suit the equal-loudness contours:
        // H(s) = (s + w sqrt(G)) / (s + w / sqrt(G)) (bass, G at DC) times
        // T (s + w / sqrt(T)) / (s + w sqrt(T)) (treble, T at high frequencies),
        // bilinear with the centres prewarped
        double gb = pow(10.0, g / 200.0);
        int tq = (int16_t)b.q;
        double gt = pow(10.0, (tq > 120 ? 120 : (tq < -120 ? -120 : tq)) / 200.0);
        double kb = tan(M_PI * f / fs), ft = 6000.0 < 0.4 * fs ? 6000.0 : 0.4 * fs, kt = tan(M_PI * ft / fs);
        // first order (s + p) / (s + q) with s = (1 - z^-1) / (1 + z^-1), scaled by k
        double nb0 = 1 + kb * sqrt(gb), nb1 = kb * sqrt(gb) - 1, db0 = 1 + kb / sqrt(gb), db1 = kb / sqrt(gb) - 1;
        double nt0 = gt * (1 + kt / sqrt(gt)), nt1 = gt * (kt / sqrt(gt) - 1), dt0 = 1 + kt * sqrt(gt),
               dt1 = kt * sqrt(gt) - 1;
        b0 = nb0 * nt0, b1 = nb0 * nt1 + nb1 * nt0, b2 = nb1 * nt1;
        a0 = db0 * dt0, a1 = db0 * dt1 + db1 * dt0, a2 = db1 * dt1;
    }
    else if (b.type == eq_tilt)
    {
        // H(s) = (G s + w) / (s + G w): 1 / G at DC, 1 at w, G at high frequencies
        double gt = pow(10.0, g / 200.0), k = tan(M_PI * f / fs);
        b0 = gt + k, b1 = k - gt, b2 = 0;
        a0 = 1 + gt * k, a1 = gt * k - 1, a2 = 0;
    }
    else if (b.type == eq_low_shelf || b.type == eq_high_shelf)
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

// fixed point biquad from double coefficients (b0, b1, b2, a1, a2)
static void to_biquad(const double *c, Biquad &q)
{
    double bmax = fabs(c[0]);
    bmax = fabs(c[1]) > bmax ? fabs(c[1]) : bmax;
    bmax = fabs(c[2]) > bmax ? fabs(c[2]) : bmax;
#if defined(__ARM_ARCH_6M__)
    q.sh = bmax < 1.99 ? 0 : (bmax < 3.99 ? 1 : 2);
    static const uint8_t order[5] = {2, 1, 0, 4, 3};
    for (int j = 0; j < 5; j++)
    {
        int o = order[j];
        double v = (o < 3) ? ldexp(c[o], -q.sh) : -c[o];
        int32_t v28 = to_q(v, EQ_QA);
        q.c[j * 2] = v28 >> 15;
        q.c[j * 2 + 1] = v28 & 0x7FFF;
    }
#else
    q.bsh = bmax < 1.99 ? 0 : (bmax < 3.99 ? 1 : 2);
    int qb = 30 - q.bsh;
    q.b0 = to_q(c[0], qb);
    q.b1 = to_q(c[1], qb);
    q.b2 = to_q(c[2], qb);
    q.a1 = to_q(c[3], EQ_QA);
    q.a2 = to_q(c[4], EQ_QA);
#endif
}

// Crossfeed after the bs2b design (Boris Mikhaylov): the other channel
// through a first-order low pass, the direct one through a first-order shelf
// that keeps the sum about level. Levels: cut-off Hz, feed dB.
static void crossfeed_design(int level, double fs, double *lo, double *hi)
{
    static const double fc[4] = {0, 650, 700, 700}, feed[4] = {0, 9.5, 6.0, 4.5}; // weak .. strong
    int l = level < 1 ? 1 : (level > 3 ? 3 : level);
    double gb_lo = feed[l] * -5.0 / 6.0 - 3.0, gb_hi = feed[l] / 6.0 - 3.0;
    double g_lo = pow(10.0, gb_lo / 20.0), g_hi = 1.0 - pow(10.0, gb_hi / 20.0);
    double fc_hi = fc[l] * pow(2.0, (gb_lo - 20.0 * log10(g_hi)) / 12.0);
    double x = exp(-2.0 * M_PI * fc[l] / fs);
    lo[0] = g_lo * (1.0 - x), lo[1] = 0, lo[2] = 0, lo[3] = -x, lo[4] = 0;
    x = exp(-2.0 * M_PI * fc_hi / fs);
    hi[0] = 1.0 - g_hi * (1.0 - x), hi[1] = -x, hi[2] = 0, hi[3] = -x, hi[4] = 0;
}

// |H| in dB of a mono signal through the crossfeed (direct + the other side)
static double crossfeed_db(const double *lo, const double *hi, double f, double fs)
{
    double w = 2.0 * M_PI * f / fs, cr = cos(w), ci = -sin(w);
    // first order: (b0 + b1 z^-1) / (1 + a1 z^-1)
    auto h = [&](const double *c, double &re, double &im) {
        double nr = c[0] + c[1] * cr, ni = c[1] * ci, dr = 1 + c[3] * cr, di = c[3] * ci;
        double d = dr * dr + di * di;
        re = (nr * dr + ni * di) / d;
        im = (ni * dr - nr * di) / d;
    };
    double r1, i1, r2, i2;
    h(lo, r1, i1);
    h(hi, r2, i2);
    return 10.0 * log10((r1 + r2) * (r1 + r2) + (i1 + i2) * (i1 + i2));
}

// coefficients and preamp of settings for a rate
static void compute(const Settings &set, uint32_t rate, uint32_t gen, Prepared &out)
{
    out.gen = gen;
    out.rate = rate;
    double c[EQ_STAGES][5];
    int m = 0, m_pre = 0;
    for (int i = 0; i < set.n; i++)
    {
        if (set.b[i].gain == 0)
        {
            continue; // flat: left out
        }
        design(set.b[i], (double)rate, c[m]);
        to_biquad(c[m], out.bq[m]);
        out.key[m] = (uint8_t)i;
        m++;
        if (i < set.n - set.n_nopre)
        {
            m_pre = m; // (the bands left out of the preamp are the last ones)
        }
    }
    out.n = m;
    double xlo[5], xhi[5];
    out.xf = set.xfeed > 0;
    if (out.xf)
    {
        crossfeed_design(set.xfeed, (double)rate, xlo, xhi);
        to_biquad(xlo, out.xlo);
        to_biquad(xhi, out.xhi);
#if defined(__ARM_ARCH_6M__)
        const double v[5] = {xlo[0], -xlo[3], xhi[1], xhi[0], -xhi[3]};
        for (int j = 0; j < 5; j++)
        {
            int32_t v28 = to_q(v[j], EQ_QA);
            out.xm.c[j * 2] = v28 >> 15;
            out.xm.c[j * 2 + 1] = v28 & 0x7FFF;
        }
#endif
    }
    out.enabled = (m > 0) || out.xf;

    // preamp: the highest point of the response (20 Hz .. 20 kHz) brought to 0 dB
    double peak = 0;
    double fmax = 20000.0 < 0.45 * rate ? 20000.0 : 0.45 * rate;
    for (int k = 0; k <= 96 && (m_pre > 0 || out.xf); k++)
    {
        double f = 20.0 * pow(fmax / 20.0, k / 96.0);
        double db = (m_pre > 0) ? response_db(c, m_pre, f, (double)rate) : 0.0;
        if (out.xf)
        {
            db += crossfeed_db(xlo, xhi, f, (double)rate);
        }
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
    static int32_t old_state[EQ_STAGES][2][6];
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
    if (p.xf != work.xf)
    {
        memset(xst, 0, sizeof(xst));
#if defined(__ARM_ARCH_6M__)
        memset(xst_m0, 0, sizeof(xst_m0));
#endif
    }
    work = p;
}

void eq_set(const EqBand *bands, int n, int n_nopre, int crossfeed, uint32_t rate)
{
    static Settings ns; // core1 only
    n = n < 0 ? 0 : (n > EQ_STAGES ? EQ_STAGES : n);
    for (int i = 0; i < n; i++)
    {
        ns.b[i] = bands[i];
    }
    ns.n = n;
    ns.n_nopre = n_nopre < 0 ? 0 : (n_nopre > n ? n : n_nopre);
    ns.xfeed = crossfeed;
#if defined(__arm__) && !defined(EQ_HOST_TEST)
    if (!set_lock)
    {
        set_lock = spin_lock_instance((uint)spin_lock_claim_unused(true));
    }
#endif
    uint32_t s = lock();
    set_s = ns;
    uint32_t gen = set_gen + 1;
    set_gen = gen;
    unlock(s);
    if (rate == 0 || rate > MINUET_EQ_MAX_RATE)
    {
        return; // core0 works them out for the rate it gets
    }
    static Prepared tmp; // core1 only
    compute(ns, rate, gen, tmp);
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
        static Settings cur;
        cur = set_s;
        unlock(s);
        compute(cur, rate, gen, tmp);
    }
    adopt(tmp);
}

bool eq_active(uint32_t rate)
{
    return ((set_s.n > 0) || (set_s.xfeed > 0)) && (rate > 0) && (rate <= MINUET_EQ_MAX_RATE);
}

int eq_preamp_tenth_db(void)
{
    return work.pre_tenth;
}

void eq_reset(void)
{
    memset(st, 0, sizeof(st));
    memset(xst, 0, sizeof(xst));
#if defined(__ARM_ARCH_6M__)
    memset(xst_m0, 0, sizeof(xst_m0));
#endif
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

#endif

static inline int32_t clip(int32_t v) // to -2^28 .. 2^28 - 1 (as eq_m0.S)
{
    return v > LIMIT ? LIMIT : (v < -LIMIT - 1 ? -LIMIT - 1 : v);
}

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

#if defined(EQ_HOST_TEST) && defined(__arm__)
extern int eq_use_ref;
#define EQ_USE_REF eq_use_ref // emulator test: the C reference instead
#else
#define EQ_USE_REF 0
#endif

// one band over n frames of one channel (p: every second value; t: its state)
static void __time_critical_func(run_channel)(const Biquad &q, int32_t *t, int32_t *p, uint32_t n)
{
#if defined(__ARM_ARCH_6M__)
#if defined(EQ_HOST_TEST)
#if defined(__arm__)
    if (!eq_use_ref)
    {
        eq_band_m0(&q, t, p, n);
        return;
    }
#endif
    band_m0(&q, t, p, n);
#else
    eq_band_m0(&q, t, p, n);
#endif
#else
    // Direct form I with second-order error feedback: the sum is exact and
    // its remainders come back as 2 e1 - e2. The rounding noise is then
    // shaped by (1 - 1/z)^2 / A(z), about flat, where plain rounding gives
    // 1 / A(z): +60 dB or more near a low frequency pole, and a dead band.
    int32_t x1 = t[0], x2 = t[1], y1 = t[2], y2 = t[3], e1 = t[4], e2 = t[5];
    for (; n; n--, p += 2)
    {
        int32_t x = *p;
        int64_t acc = (((int64_t)q.b0 * x + (int64_t)q.b1 * x1 + (int64_t)q.b2 * x2) * (1 << q.bsh)) -
                      (int64_t)q.a1 * y1 - (int64_t)q.a2 * y2 + 2 * (int64_t)e1 - e2;
        int64_t y64 = acc >> EQ_QA;
        e2 = e1;
        e1 = (int32_t)(acc - y64 * ((int64_t)1 << EQ_QA));
        int32_t y = (int32_t)y64;
        if (y64 > LIMIT || y64 < -LIMIT)
        {
            y = (y64 > 0) ? LIMIT : -LIMIT;
            e1 = e2 = 0;
        }
        x2 = x1;
        x1 = x;
        y2 = y1;
        y1 = y;
        *p = y;
    }
    t[0] = x1, t[1] = x2, t[2] = y1, t[3] = y2, t[4] = e1, t[5] = e2;
#endif
}

// both channels (s: the state per channel)
static void __time_critical_func(run_band)(const Biquad &q, int32_t (*s)[6], int32_t *lr, uint32_t n)
{
    run_channel(q, s[0], lr, n);
    run_channel(q, s[1], lr + 1, n);
}

// ---- one band for the middle signal (fx.cpp) ----
static Biquad mid_bq;
static int32_t mid_st[6];

void eq_mid_set(const EqBand &b, uint32_t rate)
{
    double c[5];
    design(b, (double)rate, c);
    to_biquad(c, mid_bq);
}

void eq_mid_process(int32_t *p, uint32_t n)
{
    run_channel(mid_bq, mid_st, p, n);
}

void eq_mid_reset(void)
{
    memset(mid_st, 0, sizeof(mid_st));
}

uint32_t eq_max_rate(void)
{
    return MINUET_EQ_MAX_RATE;
}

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
    // preamp
    const int32_t pre = work.pre_q;
    for (uint32_t i = 0; i < n * 2; i++)
    {
#if defined(__ARM_ARCH_6M__)
        int32_t h = 0, m = 0;
        uint32_t l = 0;
        EQ_MAC(pre >> 15, pre & 0x7FFF, lr[i]);
        m += (int32_t)(l >> 15) + (1 << 12); // rounded
        lr[i] = h * 4 + (m >> 13);
#else
        lr[i] = (int32_t)(((int64_t)pre * lr[i] + (1 << (EQ_QA - 1))) >> EQ_QA);
#endif
    }
    // crossfeed: L = direct(L) + low pass(R), R = direct(R) + low pass(L)
#if defined(__ARM_ARCH_6M__) && (!defined(EQ_HOST_TEST) || defined(__arm__))
    if (work.xf && !EQ_USE_REF)
    {
        eq_xfeed_m0(&work.xm, &xst_m0[0][0], lr, n); // the same as below, faster
    }
    else
#endif
    if (work.xf)
    {
        static int32_t cross[32 * 2];
        for (uint32_t o = 0; o < n; o += 32)
        {
            uint32_t k = (n - o < 32) ? n - o : 32;
            int32_t *p = lr + o * 2;
            memcpy(cross, p, k * 8);
            run_band(work.xlo, xst[0], cross, k);
            run_band(work.xhi, xst[1], p, k);
            for (uint32_t j = 0; j < k; j++)
            {
                int32_t l = clip(p[j * 2] + cross[j * 2 + 1]);
                p[j * 2 + 1] = clip(p[j * 2 + 1] + cross[j * 2]);
                p[j * 2] = l;
            }
        }
    }
    for (int k = 0; k < work.n; k++)
    {
        run_band(work.bq[k], st[k], lr, n);
    }
}
