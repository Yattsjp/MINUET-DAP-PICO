// SPDX-License-Identifier: MIT
// Copyright (c) 2026 bunashimezy (@bushes0)
#pragma GCC optimize("O2")

#include "m4a_decoder.h"

#include <cstdio>

#include <cstdlib>
#include <cstring>
#include <cstddef>
#include <malloc.h>

#include "alac/ALACDecoder.h"
#include "alac/ALACBitUtilities.h"
extern "C" {
#include "libhelix-aac/aacdec.h"
}

// Free heap: the Pico SDK stops the program when malloc fails, so the
// buffers are checked before they are allocated.
#if defined(__arm__)
extern "C" char __StackLimit;
extern "C" void *_sbrk(ptrdiff_t incr);
static size_t heap_free()
{
    struct mallinfo mi = mallinfo();
    char *top = (char *)_sbrk(0);
    return (size_t)(&__StackLimit - top) + mi.fordblks;
}
#else
static size_t heap_free()
{
    return (size_t)1 << 30;
}
#endif
static const size_t heap_reserve = 12 * 1024; // left for the rest of the player

bool M4aDecoder::SourceReader::read_at(uint64_t off, void *buf, uint32_t len)
{
    if (!f || off + len > f->size())
    {
        return false;
    }
    if (f->tell() != (uint32_t)off && !f->seek((uint32_t)off))
    {
        return false;
    }
    uint8_t *p = (uint8_t *)buf;
    uint32_t done = 0;
    while (done < len)
    {
        uint32_t n = f->read(p + done, len - done);
        if (n == 0)
        {
            return false;
        }
        done += n;
    }
    return true;
}

uint64_t M4aDecoder::SourceReader::size()
{
    return f ? f->size() : 0;
}

M4aDecoder::M4aDecoder()
{
    running = false;
}

M4aDecoder::~M4aDecoder()
{
    release();
}

void M4aDecoder::release()
{
    if (alac)
    {
        delete alac;
        alac = nullptr;
    }
    if (aac)
    {
        AACFreeDecoder((HAACDecoder)aac);
        aac = nullptr;
    }
    free(pcm);
    pcm = nullptr;
    free(in);
    in = nullptr;
    in_cap = 0;
    frame_n = frame_pos = 0;
    lr_n = lr_pos = 0;
}

bool M4aDecoder::begin(SdSource *source)
{
    release();
    running = false;
    if (!source || !source->isOpen())
    {
        return false;
    }
    src = source;
    rd.f = source;
    if (!mp4_parse(rd, trk))
    {
        return false;
    }

    if (trk.codec == Mp4Track::codec_alac)
    {
        // frame length from the configuration (big endian), checked before
        // the decoder allocates 3 buffers of this many 32-bit samples
        const uint8_t *cfg = trk.config + 12;
        uint32_t frame_len = ((uint32_t)cfg[0] << 24) | ((uint32_t)cfg[1] << 16) | ((uint32_t)cfg[2] << 8) | cfg[3];
        if (frame_len == 0 || frame_len > 16384)
        {
            return false;
        }
        size_t need = (size_t)frame_len * 4 * 3 + trk.max_sample_size + 16 + sizeof(ALACDecoder);
        if (need + heap_reserve > heap_free())
        {
            printf("m4a: not enough memory for ALAC (%u bytes)\n", (unsigned)need);
            return false;
        }
        // the decoder reads 32-bit fields of the cookie: keep it aligned
        alignas(4) uint8_t cookie[sizeof(trk.config)];
        memcpy(cookie, trk.config, trk.config_len);
        alac = new ALACDecoder();
        if (!alac || alac->Init(cookie, trk.config_len) != 0 || alac->mConfig.frameLength != frame_len)
        {
            release();
            return false;
        }
    }
    else if (trk.codec == Mp4Track::codec_aac)
    {
        // AAC-LC only: this Helix build has no SBR (HE-AAC)
        if (trk.aac_object_type != 2 || trk.channels == 0 || trk.channels > 2)
        {
            return false;
        }
        // Helix AAC decoder state is about 25 kB
        if ((size_t)(30 * 1024) + 4096 + trk.max_sample_size + heap_reserve > heap_free())
        {
            printf("m4a: not enough memory for AAC\n");
            return false;
        }
        aac = AACInitDecoder();
        pcm = (int16_t *)malloc(1024 * 2 * sizeof(int16_t));
        if (!aac || !pcm)
        {
            release();
            return false;
        }
        AACFrameInfo fi;
        memset(&fi, 0, sizeof(fi));
        fi.nChans = trk.channels;
        fi.sampRateCore = trk.sample_rate;
        fi.profile = AAC_PROFILE_LC;
        if (AACSetRawBlockParams((HAACDecoder)aac, 0, &fi) != 0)
        {
            release();
            return false;
        }
        pcm_ch = trk.channels;
    }
    else
    {
        return false;
    }

    in_cap = trk.max_sample_size + 16;
    if (in_cap > 64 * 1024)
    {
        release();
        return false; // not a sane audio sample
    }
    in = (uint8_t *)malloc(in_cap);
    if (!in)
    {
        release();
        return false;
    }
    smp.begin(&rd, &trk);
    skip = trk.skip_frames;
    running = true;
    return true;
}

// decode the next sample (frame) into the decoder's buffer
bool M4aDecoder::decode_next()
{
    uint64_t off;
    uint32_t size;
    while (smp.next(&off, &size))
    {
        if (size > in_cap || !rd.read_at(off, in, size))
        {
            continue; // broken sample: skip it
        }
        if (alac)
        {
            BitBuffer bb;
            BitBufferInit(&bb, in, size);
            uint32_t n = 0;
            uint32_t ch = trk.channels > 1 ? 2 : 1;
            if (alac->Decode(&bb, nullptr, alac->mConfig.frameLength, ch, &n) != 0 || n == 0)
            {
                continue;
            }
            frame_n = n;
            frame_pos = 0;
        }
        else
        {
            unsigned char *p = in;
            int left = (int)size;
            if (AACDecode((HAACDecoder)aac, &p, &left, pcm) != 0)
            {
                continue;
            }
            AACFrameInfo info;
            AACGetLastFrameInfo((HAACDecoder)aac, &info);
            if (info.nChans <= 0)
            {
                continue;
            }
            pcm_ch = info.nChans;
            frame_n = info.outputSamps / info.nChans;
            frame_pos = 0;
        }
        // encoder delay at the start of the track
        if (skip)
        {
            uint32_t s = skip < frame_n ? skip : frame_n;
            frame_pos = s;
            skip -= s;
            if (frame_pos >= frame_n)
            {
                continue;
            }
        }
        return true;
    }
    return false;
}

bool M4aDecoder::loop()
{
    while (running)
    {
        // ALAC: the piece converted from the decoder buffer
        if (lr_pos < lr_n)
        {
            uint32_t w = audio_out_write_s32(lr + lr_pos * 2, lr_n - lr_pos);
            lr_pos += w;
            if (lr_pos < lr_n)
            {
                break; // output is full, come back later
            }
            continue;
        }
        if (frame_pos < frame_n)
        {
            if (alac)
            {
                uint32_t n = frame_n - frame_pos;
                n = n > 256 ? 256 : n;
                alac->GetSamples(frame_pos, n, lr);
                frame_pos += n;
                lr_n = n;
                lr_pos = 0;
            }
            else
            {
                uint32_t w = audio_out_write_s16(pcm + frame_pos * pcm_ch, frame_n - frame_pos, pcm_ch);
                frame_pos += w;
                if (frame_pos < frame_n)
                {
                    break;
                }
            }
            continue;
        }
        if (!decode_next())
        {
            running = false;
            break;
        }
    }
    return running;
}

void M4aDecoder::stop()
{
    running = false;
    release();
}

void M4aDecoder::discard()
{
    frame_n = frame_pos = 0;
    lr_n = lr_pos = 0;
}

bool M4aDecoder::seek_ms(uint32_t ms)
{
    if (!running || trk.sample_delta == 0 || trk.sample_rate == 0)
    {
        return false;
    }
    uint64_t frame = (uint64_t)ms * trk.sample_rate / 1000 + trk.skip_frames;
    uint32_t sample = (uint32_t)(frame / trk.sample_delta);
    frame_n = frame_pos = 0;
    lr_n = lr_pos = 0;
    skip = 0;
    if (aac)
    {
        AACFlushCodec((HAACDecoder)aac);
    }
    return smp.seek_sample(sample);
}
