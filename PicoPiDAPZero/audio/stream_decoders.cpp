// SPDX-License-Identifier: MIT
// Copyright (c) 2026 bunashimezy (@bushes0)
#pragma GCC optimize("O2")

#include "stream_decoders.h"

#include <cstdio>
#include <cstring>

extern "C" {
#include "mp3dec.h"
#include "libhelix-aac/aacdec.h"
#include "opusfile/opusfile.h"
}

// ---- frame stream (MP3, AAC ADTS) ---------------------------------------------

void FrameStreamDecoder::start_stream()
{
    in_len = in_off = 0;
    eof = false;
    finished = false;
    pcm_frames = pcm_pos = 0;
}

void FrameStreamDecoder::discard()
{
    pcm_frames = pcm_pos = 0;
}

bool FrameStreamDecoder::seek_bytes(uint32_t pos)
{
    discard();
    in_len = in_off = 0;
    eof = false;
    finished = false;
    reset_decoder();
    return src && src->seek(pos);
}

// keep the unread bytes at the start of the buffer and fill it up
void FrameStreamDecoder::refill()
{
    if (in_off > 0)
    {
        memmove(in, in + in_off, in_len - in_off);
        in_len -= in_off;
        in_off = 0;
    }
    while (!eof && in_len < in_size)
    {
        uint32_t n = src->read(in + in_len, in_size - in_len);
        if (n == 0)
        {
            eof = true;
        }
        in_len += n;
    }
}

bool FrameStreamDecoder::loop()
{
    uint32_t t0 = time_us_32();
    while (running)
    {
        if (decode_slice_over(t0))
        {
            return true;
        }
        // queue what is left of the last frame first
        if (pcm_pos < pcm_frames)
        {
            pcm_pos += audio_out_write_s16(pcm + pcm_pos * pcm_ch, pcm_frames - pcm_pos, pcm_ch);
            if (pcm_pos < pcm_frames)
            {
                return true; // the ring is full
            }
            continue;
        }
        if (finished)
        {
            running = false;
            break;
        }

        if (in_len - in_off < in_size / 2)
        {
            refill();
        }
        int avail = (int)(in_len - in_off);
        if (avail <= 0)
        {
            finished = eof;
            continue;
        }

        int s = find_sync(in + in_off, avail);
        if (s < 0)
        {
            // no frame start: keep the last bytes, a sync word may be split
            if (eof)
            {
                finished = true;
                continue;
            }
            in_off = in_len - (avail < 3 ? avail : 3);
            refill();
            continue;
        }
        in_off += s;
        avail -= s;

        uint8_t *p = in + in_off;
        int left = avail;
        pcm_frames = pcm_pos = 0;
        Result r = decode(&p, &left);
        if (r == need_more)
        {
            if (eof)
            {
                finished = true; // truncated last frame
            }
            else if (in_off == 0 && in_len == in_size)
            {
                in_off++; // cannot be a frame: larger than the buffer
            }
            else
            {
                refill();
            }
            continue;
        }
        if (r == frame_bad)
        {
            in_off++; // step past this sync word
            continue;
        }
        in_off = (uint32_t)(p - in);
    }
    return false;
}

// ---- MP3 (Helix) ------------------------------------------------------------------

Mp3Decoder::~Mp3Decoder()
{
    stop();
}

bool Mp3Decoder::begin(SdSource *source)
{
    stop();
    if (!source || !source->isOpen())
    {
        return false;
    }
    src = source;
    dec = MP3InitDecoder();
    if (!dec)
    {
        return false;
    }
    start_stream();
    running = true;
    return true;
}

void Mp3Decoder::stop()
{
    running = false;
    if (dec)
    {
        MP3FreeDecoder((HMP3Decoder)dec);
        dec = nullptr;
    }
}

int Mp3Decoder::find_sync(const uint8_t *buf, int len)
{
    return MP3FindSyncWord((unsigned char *)buf, len);
}

FrameStreamDecoder::Result Mp3Decoder::decode(uint8_t **p, int *left)
{
    unsigned char *q = *p;
    int n = *left;
    int err = MP3Decode((HMP3Decoder)dec, &q, &n, pcm, 0);
    if (err == ERR_MP3_INDATA_UNDERFLOW)
    {
        return need_more;
    }
    if (err == ERR_MP3_MAINDATA_UNDERFLOW)
    {
        // the bit reservoir of the previous frames is missing (start of the
        // stream or after a seek): the frame is consumed without output
        *p = q;
        *left = n;
        return frame_ok;
    }
    if (err != ERR_MP3_NONE)
    {
        return frame_bad;
    }
    MP3FrameInfo info;
    MP3GetLastFrameInfo((HMP3Decoder)dec, &info);
    if (info.nChans < 1 || info.nChans > 2)
    {
        return frame_bad;
    }
    pcm_ch = info.nChans;
    pcm_frames = info.outputSamps / info.nChans;
    *p = q;
    *left = n;
    return frame_ok;
}

// ---- AAC in ADTS (Helix) ----------------------------------------------------------

AacDecoder::~AacDecoder()
{
    stop();
}

bool AacDecoder::begin(SdSource *source)
{
    stop();
    if (!source || !source->isOpen())
    {
        return false;
    }
    src = source;
    dec = AACInitDecoder();
    if (!dec)
    {
        return false;
    }
    start_stream();
    running = true;
    return true;
}

void AacDecoder::stop()
{
    running = false;
    if (dec)
    {
        AACFreeDecoder((HAACDecoder)dec);
        dec = nullptr;
    }
}

void AacDecoder::reset_decoder()
{
    if (dec)
    {
        AACFlushCodec((HAACDecoder)dec);
    }
}

int AacDecoder::find_sync(const uint8_t *buf, int len)
{
    return AACFindSyncWord((unsigned char *)buf, len);
}

FrameStreamDecoder::Result AacDecoder::decode(uint8_t **p, int *left)
{
    unsigned char *q = *p;
    int n = *left;
    int err = AACDecode((HAACDecoder)dec, &q, &n, pcm);
    if (err == ERR_AAC_INDATA_UNDERFLOW)
    {
        return need_more;
    }
    if (err != ERR_AAC_NONE)
    {
        return frame_bad;
    }
    AACFrameInfo info;
    AACGetLastFrameInfo((HAACDecoder)dec, &info);
    if (info.nChans < 1 || info.nChans > 2 || info.outputSamps > (int)(sizeof(pcm) / sizeof(pcm[0])))
    {
        return frame_bad;
    }
    pcm_ch = info.nChans;
    pcm_frames = info.outputSamps / info.nChans;
    *p = q;
    *left = n;
    return frame_ok;
}

// ---- Ogg Opus (opusfile) ------------------------------------------------------------

static int op_cb_read(void *s, unsigned char *ptr, int n)
{
    return (int)static_cast<SdSource *>(s)->read(ptr, (uint32_t)n);
}

static int op_cb_seek(void *s, opus_int64 off, int whence)
{
    SdSource *src = static_cast<SdSource *>(s);
    opus_int64 pos = off;
    if (whence == SEEK_CUR)
    {
        pos += src->tell();
    }
    else if (whence == SEEK_END)
    {
        pos += src->size();
    }
    if (pos < 0 || pos > (opus_int64)src->size())
    {
        return -1;
    }
    return src->seek((uint32_t)pos) ? 0 : -1;
}

static opus_int64 op_cb_tell(void *s)
{
    return static_cast<SdSource *>(s)->tell();
}

OpusDecoder::~OpusDecoder()
{
    stop();
}

bool OpusDecoder::begin(SdSource *source)
{
    stop();
    if (!source || !source->isOpen())
    {
        return false;
    }
    src = source;
    OpusFileCallbacks cb = {op_cb_read, op_cb_seek, op_cb_tell, nullptr};
    int err = 0;
    of = op_open_callbacks(src, &cb, nullptr, 0, &err);
    if (!of)
    {
        return false;
    }
    pcm_frames = pcm_pos = 0;
    finished = false;
    running = true;
    return true;
}

void OpusDecoder::stop()
{
    running = false;
    if (of)
    {
        op_free((OggOpusFile *)of);
        of = nullptr;
    }
}

bool OpusDecoder::loop()
{
    uint32_t t0 = time_us_32();
    while (running)
    {
        if (decode_slice_over(t0))
        {
            return true;
        }
        if (pcm_pos < pcm_frames)
        {
            pcm_pos += audio_out_write_s16(pcm + pcm_pos * 2, pcm_frames - pcm_pos, 2);
            if (pcm_pos < pcm_frames)
            {
                return true;
            }
            continue;
        }
        if (finished)
        {
            running = false;
            break;
        }
        int n = op_read_stereo((OggOpusFile *)of, pcm, (int)(sizeof(pcm) / sizeof(pcm[0])));
        if (n == OP_HOLE)
        {
            continue; // a gap in the data: carry on
        }
        if (n <= 0)
        {
            finished = true; // end of the stream or an error
            continue;
        }
        pcm_frames = (uint32_t)n;
        pcm_pos = 0;
    }
    return false;
}

bool OpusDecoder::seek_ms(uint32_t ms)
{
    if (!of)
    {
        return false;
    }
    discard();
    finished = false;
    running = true;
    return op_pcm_seek((OggOpusFile *)of, (ogg_int64_t)ms * 48) == 0;
}
