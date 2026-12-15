// SPDX-License-Identifier: MIT
// Copyright (c) 2026 bunashimezy (@bushes0)
#pragma GCC optimize("O2")

#include "wav_decoder.h"
#include "audio_out.h"

// 6144 bytes = 1024 frames of 24-bit stereo, 1536 frames of 16-bit stereo
static const uint32_t chunk_bytes = 6144;
static uint8_t chunk[chunk_bytes] __attribute__((aligned(4)));

void WavDecoder::set_format(uint32_t bits_, uint32_t channels_, uint32_t start_, uint32_t end_)
{
    bits = bits_;
    channels = (channels_ == 1) ? 1 : 2;
    start = start_;
    end = end_;
}

bool WavDecoder::begin(SdSource *source)
{
    src = source;
    running = (bits == 16 || bits == 24 || bits == 32) && src && src->isOpen() && src->seek(start);
    if (running && (end == 0 || end > src->size()))
    {
        end = src->size();
    }
    return running;
}

bool WavDecoder::seek_bytes(uint32_t pos)
{
    if (!src)
    {
        return false;
    }
    if (pos < start)
    {
        pos = start;
    }
    uint32_t fb = frame_bytes();
    pos -= (pos - start) % fb;
    return src->seek(pos);
}

bool WavDecoder::loop()
{
    if (!running)
    {
        return false;
    }
    uint32_t fb = frame_bytes();
    uint32_t max_frames = chunk_bytes / fb;
    uint32_t free_frames = audio_out_free_frames();
    if (free_frames < max_frames / 2)
    {
        return true; // the ring is (almost) full: nothing to do yet
    }
    uint32_t frames = (free_frames < max_frames) ? free_frames : max_frames;
    uint32_t pos = src->tell();
    if (pos >= end)
    {
        running = false;
        return false;
    }
    uint32_t want = frames * fb;
    if (pos + want > end)
    {
        want = ((end - pos) / fb) * fb;
        if (want == 0)
        {
            running = false;
            return false;
        }
    }
    uint32_t got = src->read(chunk, want);
    frames = got / fb;

    if (bits == 16)
    {
        audio_out_write_s16((const int16_t *)chunk, frames, channels);
    }
    else if (bits == 24)
    {
        audio_out_write_s24le(chunk, frames, channels);
    }
    else if (channels == 2)
    {
        audio_out_write_s32((const int32_t *)chunk, frames);
    }
    else
    {
        // mono 32-bit: duplicated into a small stereo buffer
        const int32_t *s = (const int32_t *)chunk;
        int32_t stereo[128 * 2];
        for (uint32_t i = 0; i < frames;)
        {
            uint32_t n = (frames - i > 128) ? 128 : (frames - i);
            for (uint32_t k = 0; k < n; k++)
            {
                stereo[k * 2] = s[i + k];
                stereo[k * 2 + 1] = s[i + k];
            }
            audio_out_write_s32(stereo, n);
            i += n;
        }
    }
    if (got < want)
    {
        running = false; // end of the file or a read error
        return false;
    }
    return true;
}
