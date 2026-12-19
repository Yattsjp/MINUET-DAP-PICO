// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Bunaudio (bunashimezy)
/*
 * audio_out : I2S output engine for Pico Pi DAP Zero
 *
 * - One statically allocated ring buffer of 32-bit stereo frames
 *   (no heap allocation -> no fragmentation when switching formats)
 * - Two chained DMA channels, so the IRQ has a whole period of slack
 * - On underrun the DMA plays a silent period instead of stale data
 * - Samples are always sent as 32-bit, MSB aligned (left justified)
 * - Volume is applied in integer arithmetic on the 32-bit samples
 *
 * Everything (write functions and the DMA IRQ) runs on core0.
 */
#pragma once

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

// frames per DMA period (one frame = L + R = 8 bytes)
#ifndef AUDIO_OUT_PERIOD_FRAMES
#define AUDIO_OUT_PERIOD_FRAMES 256
#endif

// number of periods in the ring
#ifndef AUDIO_OUT_PERIODS
#ifdef MINUET_AUDIO_OUT_PERIODS
#define AUDIO_OUT_PERIODS MINUET_AUDIO_OUT_PERIODS // boards/: more on the RP2350
#else
#define AUDIO_OUT_PERIODS 32
#endif
#endif

#define AUDIO_OUT_RING_FRAMES (AUDIO_OUT_PERIOD_FRAMES * AUDIO_OUT_PERIODS)

// Claim the PIO state machine and DMA channels (call once).
void audio_out_init(void);

// Stop the bus (DMA + PIO) and drop everything that is buffered.
// Call before changing the I2S clocks.
void audio_out_stop(void);

// Re-synchronise to the (new) I2S clocks and start streaming.
// Output starts with silence until `prefill_frames` frames are buffered
// (or audio_out_flush() is called).
void audio_out_start(uint32_t prefill_frames);

// True while the DMA is running.
bool audio_out_running(void);
bool audio_out_started(void); // prefill reached: the ring is being played

// Drop buffered audio, keep the bus running (plays silence).
void audio_out_clear(void);

// Pad the last partial period with silence so that it gets played.
void audio_out_flush(void);

// Frames that can be written right now (at the rate of the written audio:
// with upsampling, the ring holds `factor` times as many frames).
uint32_t audio_out_free_frames(void);

// Upsampling of everything written from now on: factor 1 (off), 2 or 4,
// filter: ups_filter_* (upsampler.h). The filter state is cleared when one
// of them changes. The bus must run at the written rate x factor.
void audio_out_set_upsampling(int factor, int filter);
int audio_out_upsampling_factor(void);
// Rate of the audio written from now on (Hz): the equalizer (eq.h) works
// when eq_active(rate). Otherwise, without upsampling, the samples go to the
// bus untouched.
void audio_out_set_source_rate(uint32_t rate);
uint32_t audio_out_source_rate(void);
// time spent in the equalizer and upsampling, microseconds (running total, for the load display)
uint32_t audio_out_upsampler_busy_us(void);

// Frames that are buffered and not yet played.
uint32_t audio_out_buffered_frames(void);

// Number of silent periods inserted because the ring was empty while
// audio was expected (for diagnostics).
uint32_t audio_out_underruns(void);

// Gain: linear, 0.0 .. 1.0
void audio_out_set_gain(float gain);
// Gain from a 0..100 volume step (1 step = 1 dB, 100 = 0 dB, 0 = mute)
void audio_out_set_volume_step(uint8_t vol);
float audio_out_get_gain(void); // current software gain

// Mono copy (L+R)/2 of the next n * step frames to be played, `step` frames
// averaged per sample; 0 if not enough audio is queued. Safe from core1.
// ms_l / ms_r (optional): mean square of each channel, pk_l / pk_r: peak
// (16-bit scale).
// side (optional): (L-R)/2 of the same samples (goniometer).
// comp_q16: factor applied to the samples (65536 = 1), e.g. 1 / software gain
// so that the displays do not depend on the volume.
uint32_t audio_out_peek_mono(int16_t *dst, uint32_t n, uint32_t step, uint32_t *ms_l = nullptr, uint32_t *ms_r = nullptr,
                             uint32_t *pk_l = nullptr, uint32_t *pk_r = nullptr, int16_t *side = nullptr,
                             uint32_t comp_q16 = 65536);

// ---- writers. All return the number of frames actually written ----

// interleaved 32-bit stereo, MSB aligned
uint32_t audio_out_write_s32(const int32_t *lr, uint32_t frames);

// interleaved 16-bit; channels = 1 or 2
uint32_t audio_out_write_s16(const int16_t *src, uint32_t frames, uint32_t channels);

// packed little-endian 24-bit (WAV); channels = 1 or 2
uint32_t audio_out_write_s24le(const uint8_t *src, uint32_t frames, uint32_t channels);

// planar, right justified integers with `bits` valid bits (FLAC decoder output)
uint32_t audio_out_write_planar(const int32_t *left, const int32_t *right, uint32_t frames, uint32_t bits);

#ifdef __cplusplus
}
#endif
