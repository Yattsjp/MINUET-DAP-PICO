// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Bunaudio (bunashimezy)
/*
 * Spectrum analyser: 512 point fixed point FFT (Hann window) of the audio
 * being played, grouped into logarithmically spaced bands with a peak hold.
 * Integer arithmetic only (the RP2040 has no FPU); about 1 ms per frame.
 * Portable: the caller supplies the samples.
 */
#pragma once

#include <cstdint>

namespace spectrum
{
    constexpr int fft_n = 512;
    constexpr int bands = 24;

    // effective sample rate of the samples passed to analyze()
    void configure(int sample_rate);
    // fft_n mono samples; gain_db is added to every band (compensates a
    // software volume so the display does not shrink with the volume)
    void analyze(const int16_t *samples, int gain_db);
    // no audio: let the bars fall
    void decay();

    const uint8_t *levels(); // 0..255 per band
    const uint8_t *peaks();  // 0..255 per band
    bool idle();             // everything has fallen to zero

    // analogue VU meters (L / R): mean square of each channel (16-bit
    // scale), 0 VU = -14 dBFS (sine RMS), VU ballistics
    void vu_update(uint32_t ms_l, uint32_t ms_r, int gain_db);
    void vu_decay();
    int vu_pos(int ch);   // needle position, 0 (-20 VU) .. 1024 (+2 VU), may exceed slightly
    bool vu_peak(int ch); // peak lamp

    // digital level meter: RMS and peak (with hold), 0 (-48 dBFS) .. 1024 (0 dBFS)
    void lr_update(uint32_t ms_l, uint32_t ms_r, uint32_t pk_l, uint32_t pk_r, int gain_db);
    void lr_decay();
    int lr_rms(int ch);
    int lr_peak(int ch);
}
