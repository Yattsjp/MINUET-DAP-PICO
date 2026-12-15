// SPDX-License-Identifier: MIT
// Copyright (c) 2026 bunashimezy (@bushes0)
/*
 * Decoders for formats that are a plain sequence of frames:
 *   Mp3Decoder  MPEG-1/2 layer III (Helix MP3, fixed point)
 *   AacDecoder  AAC-LC in ADTS (.aac) (Helix AAC)
 * and OpusDecoder (Ogg Opus, opusfile + libopus, fixed point).
 * All of them produce 16-bit PCM and write it straight to the output ring.
 */
#pragma once

#include "audio_decoder.h"
#include "audio_out.h"

// frame finder + decoder loop shared by MP3 and AAC
class FrameStreamDecoder : public AudioDecoder
{
public:
    bool loop() override;
    void discard() override;
    bool seek_bytes(uint32_t pos) override;

protected:
    enum Result
    {
        frame_ok,      // pcm / pcm_frames / pcm_ch are set (pcm_frames may be 0)
        need_more,     // the frame continues past the buffered data
        frame_bad,     // not a frame here: search the next sync word
    };
    // offset of the next sync word in buf, -1 if none
    virtual int find_sync(const uint8_t *buf, int len) = 0;
    // decode one frame at *p (*left bytes available); advances *p / *left
    virtual Result decode(uint8_t **p, int *left) = 0;
    virtual void reset_decoder() {}

    void start_stream(); // called by begin()

    static const uint32_t in_size = 4096;
    uint8_t in[in_size];
    uint32_t in_len = 0, in_off = 0;
    bool eof = false;
    bool finished = false;

    int16_t pcm[1152 * 2];
    uint32_t pcm_frames = 0, pcm_pos = 0, pcm_ch = 2;

private:
    void refill();
};

class Mp3Decoder : public FrameStreamDecoder
{
public:
    ~Mp3Decoder() override;
    bool begin(SdSource *source) override;
    void stop() override;

protected:
    int find_sync(const uint8_t *buf, int len) override;
    Result decode(uint8_t **p, int *left) override;

private:
    void *dec = nullptr; // HMP3Decoder
};

class AacDecoder : public FrameStreamDecoder
{
public:
    ~AacDecoder() override;
    bool begin(SdSource *source) override;
    void stop() override;

protected:
    int find_sync(const uint8_t *buf, int len) override;
    Result decode(uint8_t **p, int *left) override;
    void reset_decoder() override;

private:
    void *dec = nullptr; // HAACDecoder
};

class OpusDecoder : public AudioDecoder
{
public:
    ~OpusDecoder() override;
    bool begin(SdSource *source) override;
    bool loop() override;
    void stop() override;
    void discard() override { pcm_frames = pcm_pos = 0; }
    bool supports_time_seek() const override { return true; }
    bool seek_ms(uint32_t ms) override;

private:
    void *of = nullptr; // OggOpusFile
    int16_t pcm[960 * 2]; // 20 ms at 48 kHz, stereo
    uint32_t pcm_frames = 0, pcm_pos = 0;
    bool finished = false;
};
