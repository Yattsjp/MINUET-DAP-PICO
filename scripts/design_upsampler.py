#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 bunashimezy (@bushes0)
"""
Coefficients of the upsampler (minuet_dap_pico/audio/upsampler_coefs.h).

    python3 scripts/design_upsampler.py > minuet_dap_pico/audio/upsampler_coefs.h

Needs numpy and scipy. Every stage doubles the rate; x4 = two stages.

  sharp : linear phase FIR halfband, pass to 20 kHz, stop from 24.1 kHz
          (44.1 kHz input; 21.8 / 26.2 kHz for 48 kHz)
  slow  : linear phase FIR halfband, gentle roll-off (-1.7 dB at 20 kHz)
  minimum phase : elliptic IIR halfband made of two allpass branches
          (no ringing before a transient)
  stage 2 (second doubling) : short FIR halfband (sharp / slow), IIR (min. phase)

FIR halfband (length 4K-1, gain 2): one output is the input delayed, the
other  sum_j g[j] * (x[n-j] + x[n-2K+1+j]),  j = 0..K-1.
The firmware multiplies in two parts so that 32-bit products do not
overflow: coefficient Q21 for the high part of the samples (>> 15) and Q15
for the low 15 bits.

IIR: y_even = A0(x), y_odd = A1(x); A = product of (a + z^-1) / (1 + a z^-1)
at the input rate; a in Q30 (0 < a < 1).
"""
import sys

import numpy as np
from scipy import signal

FS_IN = 44100.0


def fir_halfband(K, fp_hz, fs_out):
    """Unique coefficients g[0..K-1] (gain 2) of a halfband of length 4K-1."""
    g = signal.remez(2 * K, [0, 2 * fp_hz / fs_out, 0.5 - 1e-9, 0.5], [1, 0], fs=1.0, maxiter=200)
    return g[:K]  # remez gives the 2K taps of g[2j] (gain 1 lowpass at half rate) = 2 * h[2j]


def fir_full(gu, K):
    L = 4 * K - 1
    h = np.zeros(L)
    g = np.concatenate([gu, gu[::-1]])
    h[0::2] = g
    h[2 * K - 1] = 1.0
    return h


def iir_halfband(N, fp_hz, fs_out):
    """Allpass coefficients of an odd order N elliptic halfband."""
    wp = fp_hz / (fs_out / 2)

    def design(rs):
        ds = 10 ** (-rs / 20)
        rp = -20 * np.log10(np.sqrt(1 - ds ** 2))
        b, a = signal.ellip(N, rp, rs, wp)
        w, h = signal.freqz(b, a, worN=1 << 16)
        m = 20 * np.log10(abs(h) + 1e-30)
        idx = np.where(m <= -rs + 1e-6)[0]
        return (w[idx[0]] / np.pi if len(idx) else 1.0), a

    lo, hi = 10.0, 200.0
    for _ in range(80):
        mid = (lo + hi) / 2
        e, _ = design(mid)
        if e < 1 - wp:
            lo = mid
        else:
            hi = mid
    _, a = design(lo)
    coef = sorted(abs(p) ** 2 for p in np.roots(a) if p.imag > 1e-9)
    return np.array(coef)


def iir_response(a0, a1, w):
    z = np.exp(-2j * w)
    A0 = np.ones_like(w, dtype=complex)
    A1 = np.ones_like(w, dtype=complex)
    for a in a0:
        A0 *= (a + z) / (1 + a * z)
    for a in a1:
        A1 *= (a + z) / (1 + a * z)
    return A0 + np.exp(-1j * w) * A1  # gain 2


def iir_split(coef, fp_hz, fs_out):
    best = None
    w = np.linspace(2 * np.pi * (fs_out / 2 - fp_hz) / fs_out, np.pi, 20000)
    for first in (0, 1):
        a0, a1 = coef[first::2], coef[1 - first::2]
        q0 = np.round(a0 * 2 ** 30) / 2 ** 30
        q1 = np.round(a1 * 2 ** 30) / 2 ** 30
        att = 20 * np.log10(np.max(abs(iir_response(q0, q1, w))) / 2)
        if best is None or att < best[0]:
            best = (att, a0, a1)
    return best


def c_array(name, values, ctype="int32_t"):
    body = ", ".join(str(int(v)) for v in values)
    return f"static const {ctype} {name}[{len(values)}] = {{{body}}};\n"


def fir_block(prefix, gu, fp, fs_out, stop):
    K = len(gu)
    hi = np.round(gu * (1 << 21)).astype(np.int64)
    lo = np.round(gu * (1 << 15)).astype(np.int64)
    h = fir_full(hi / (1 << 21), K)
    w, H = signal.freqz(h, worN=1 << 16, fs=fs_out)
    db = 20 * np.log10(abs(H) / 2 + 1e-20)
    sb = db[w >= stop].max()
    at20 = db[np.argmin(abs(w - 20000))]
    l1 = float(np.sum(abs(gu)))
    # pair of samples (up to 1.25 x full scale after stage 1) >> 15 < 1.25 * 2^9
    assert l1 * 1.25 * (1 << 9) * (1 << 21) < 2 ** 31, "Q21 part could overflow"
    assert l1 * (1 << 15) * (1 << 15) < 2 ** 31, "Q15 part could overflow"
    out = f"// {prefix}: K = {K} ({4 * K - 1} taps), stop band {sb:.1f} dB from {stop / 1000:.1f} kHz, {at20:+.2f} dB at 20 kHz\n"
    out += f"#define {prefix.upper()}_K {K}\n"
    pairs = np.empty(2 * K, dtype=np.int64)
    pairs[0::2] = hi
    pairs[1::2] = lo
    out += "// pairs (Q21, Q15) for j = 0..K-1\n"
    out += c_array(prefix, pairs)
    return out


def iir_block(prefix, a0, a1, att):
    q0 = np.round(np.array(a0) * (1 << 30)).astype(np.int64)
    q1 = np.round(np.array(a1) * (1 << 30)).astype(np.int64)
    out = f"// {prefix}: {len(a0) + len(a1)} allpass sections, stop band {att:.1f} dB\n"
    out += f"#define {prefix.upper()}_N0 {len(a0)}\n#define {prefix.upper()}_N1 {len(a1)}\n"
    out += c_array(prefix + "_a0", q0)
    out += c_array(prefix + "_a1", q1)
    return out


def main():
    fs2, fs4 = 2 * FS_IN, 4 * FS_IN
    parts = []
    parts.append(fir_block("hb_sharp", fir_halfband(36, 20000, fs2), 20000, fs2, fs2 / 2 - 20000))
    parts.append(fir_block("hb_slow", fir_halfband(10, 15000, fs2), 15000, fs2, fs2 / 2 - 15000))
    parts.append(fir_block("hb_stage2", fir_halfband(6, 20000, fs4), 20000, fs4, fs4 / 2 - 20000))
    att, a0, a1 = iir_split(iir_halfband(19, 20000, fs2), 20000, fs2)
    parts.append(iir_block("ap_stage1", a0, a1, att))
    att, a0, a1 = iir_split(iir_halfband(9, 20000, fs4), 20000, fs4)
    parts.append(iir_block("ap_stage2", a0, a1, att))

    sys.stdout.write("// SPDX-License-Identifier: MIT\n// Copyright (c) 2026 bunashimezy (@bushes0)\n")
    sys.stdout.write("// Generated by scripts/design_upsampler.py -- do not edit.\n")
    sys.stdout.write("// Rates for a 44.1 kHz input (scale by 48 / 44.1 for 48 kHz).\n#pragma once\n#include <stdint.h>\n\n")
    sys.stdout.write("\n".join(parts))


if __name__ == "__main__":
    main()
