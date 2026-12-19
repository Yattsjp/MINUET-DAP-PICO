// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Bunaudio (bunashimezy)
/*
 * M4aDecoder: .m4a / .m4b (MP4) playback
 *   - AAC-LC (Helix decoder, raw blocks from the MP4 sample table)
 *   - Apple Lossless (Apple's ALAC decoder, 16 / 20 / 24 / 32 bit, up to
 *     192 kHz), written to the output in 32-bit (bit perfect)
 * The decoded frame stays in the decoders' own buffers and is copied to the
 * output ring in small pieces, so no extra full-frame buffer is needed.
 */
#pragma once

#include "audio_decoder.h"
#include "audio_out.h"
#include "mp4_demux.h"

class ALACDecoder;

class M4aDecoder : public AudioDecoder
{
public:
    static volatile bool out_of_memory; // the last track did not fit in the memory

    M4aDecoder();
    virtual ~M4aDecoder() override;
    bool begin(SdSource *source) override;
    bool loop() override;
    void stop() override;
    bool supports_time_seek() const override { return true; }

    // jump to a time (ms from the start of the track)
    bool seek_ms(uint32_t ms) override;
    void discard() override;

    const Mp4Track &track() const { return trk; }

private:
    class SourceReader : public Mp4Reader
    {
    public:
        SdSource *f = nullptr;
        bool read_at(uint64_t off, void *buf, uint32_t len) override;
        uint64_t size() override;
    };

    SourceReader rd;
    Mp4Track trk;
    Mp4Samples smp;

    uint8_t *in = nullptr; // one compressed sample
    uint32_t in_cap = 0;

    // ALAC
    ALACDecoder *alac = nullptr;
    uint32_t frame_n = 0;   // frames of the decoded sample
    uint32_t frame_pos = 0; // frames already taken from it
    int32_t lr[256 * 2];    // piece being written
    uint32_t lr_n = 0, lr_pos = 0;

    // AAC
    void *aac = nullptr; // HAACDecoder
    int16_t *pcm = nullptr;
    uint32_t pcm_ch = 2;

    uint32_t skip = 0; // frames to drop (encoder delay)

    bool decode_next();
    void release();
};
