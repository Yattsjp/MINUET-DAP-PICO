// SPDX-License-Identifier: MIT
// Copyright (c) 2026 bunashimezy (@bushes0)
#pragma GCC optimize("O2")

#include "flac_decoder.h"

#include <cstring>

volatile uint32_t FlacDecoder::errors = 0;
volatile uint32_t FlacDecoder::max_block = 0;
volatile bool FlacDecoder::out_of_memory = false;

FlacDecoder::~FlacDecoder()
{
    free_decoder();
}

void FlacDecoder::free_decoder()
{
    if (dec)
    {
        FLAC__stream_decoder_delete(dec);
        dec = nullptr;
    }
    pend_len = pend_pos = 0;
}

bool FlacDecoder::begin(SdSource *source)
{
    free_decoder();
    running = false;
    if (!source || !source->isOpen())
    {
        return false;
    }
    src = source;

    // skip the metadata: hand libFLAC a stream made of the STREAMINFO block
    // (flagged as the last metadata block) and then the audio frames
    head_len = head_pos = 0;
    if (audio_start > sizeof(head))
    {
        src->seek(0);
        bool ok = src->read(head, sizeof(head)) == sizeof(head) && memcmp(head, "fLaC", 4) == 0 &&
                  (head[4] & 0x7F) == 0 /* STREAMINFO */ && head[5] == 0 && head[6] == 0 && head[7] == 34;
        if (ok)
        {
            max_block = ((uint32_t)head[10] << 8) | head[11];
            head[4] |= 0x80;
            head_len = sizeof(head);
            src->seek(audio_start);
        }
        else
        {
            src->seek(0);
        }
    }
    audio_start = 0; // set again for every track

    dec = FLAC__stream_decoder_new();
    if (!dec)
    {
        return false;
    }
    FLAC__stream_decoder_set_md5_checking(dec, false);
    if (FLAC__stream_decoder_init_stream(dec, on_read, on_seek, on_tell, on_length, on_eof, on_write, on_meta, on_error,
                                         this) != FLAC__STREAM_DECODER_INIT_STATUS_OK)
    {
        free_decoder();
        return false;
    }
    finished = false;
    running = true;
    out_of_memory = false;
    return true;
}

bool FlacDecoder::loop()
{
    uint32_t t0 = time_us_32();
    while (running)
    {
        if (decode_slice_over(t0))
        {
            return true;
        }
        // queue what is left of the last block first
        if (pend_pos < pend_len)
        {
            pend_pos += audio_out_write_planar((const int32_t *)pend[0] + pend_pos, (const int32_t *)pend[1] + pend_pos,
                                               pend_len - pend_pos, pend_bits);
            if (pend_pos < pend_len)
            {
                return true; // the ring is full
            }
        }
        if (finished)
        {
            running = false; // everything of the track is queued
            break;
        }
        if (!FLAC__stream_decoder_process_single(dec) ||
            FLAC__stream_decoder_get_state(dec) == FLAC__STREAM_DECODER_END_OF_STREAM)
        {
            if (FLAC__stream_decoder_get_state(dec) == FLAC__STREAM_DECODER_MEMORY_ALLOCATION_ERROR)
            {
                out_of_memory = true; // the block buffers (block size x channels x 4 bytes)
            }
            finished = true; // the block it may have produced is still queued above
        }
    }
    return false;
}

void FlacDecoder::stop()
{
    running = false;
    free_decoder();
}

FLAC__StreamDecoderReadStatus FlacDecoder::on_read(const FLAC__StreamDecoder *, FLAC__byte *buf, size_t *len, void *p)
{
    FlacDecoder *d = static_cast<FlacDecoder *>(p);
    if (*len == 0)
    {
        return FLAC__STREAM_DECODER_READ_STATUS_ABORT;
    }
    if (d->head_pos < d->head_len)
    {
        size_t n = d->head_len - d->head_pos;
        n = n < *len ? n : *len;
        memcpy(buf, d->head + d->head_pos, n);
        d->head_pos += n;
        *len = n;
        return FLAC__STREAM_DECODER_READ_STATUS_CONTINUE;
    }
    *len = d->src->read(buf, (uint32_t)*len);
    return *len ? FLAC__STREAM_DECODER_READ_STATUS_CONTINUE : FLAC__STREAM_DECODER_READ_STATUS_END_OF_STREAM;
}

FLAC__StreamDecoderSeekStatus FlacDecoder::on_seek(const FLAC__StreamDecoder *, FLAC__uint64 pos, void *p)
{
    return static_cast<FlacDecoder *>(p)->src->seek((uint32_t)pos) ? FLAC__STREAM_DECODER_SEEK_STATUS_OK
                                                                     : FLAC__STREAM_DECODER_SEEK_STATUS_ERROR;
}

FLAC__StreamDecoderTellStatus FlacDecoder::on_tell(const FLAC__StreamDecoder *, FLAC__uint64 *pos, void *p)
{
    *pos = static_cast<FlacDecoder *>(p)->src->tell();
    return FLAC__STREAM_DECODER_TELL_STATUS_OK;
}

FLAC__StreamDecoderLengthStatus FlacDecoder::on_length(const FLAC__StreamDecoder *, FLAC__uint64 *len, void *p)
{
    *len = static_cast<FlacDecoder *>(p)->src->size();
    return FLAC__STREAM_DECODER_LENGTH_STATUS_OK;
}

FLAC__bool FlacDecoder::on_eof(const FLAC__StreamDecoder *, void *p)
{
    const SdSource *s = static_cast<FlacDecoder *>(p)->src;
    return s->tell() >= s->size();
}

FLAC__StreamDecoderWriteStatus FlacDecoder::on_write(const FLAC__StreamDecoder *, const FLAC__Frame *frame,
                                                     const FLAC__int32 *const data[], void *p)
{
    FlacDecoder *d = static_cast<FlacDecoder *>(p);
    d->pend[0] = data[0];
    d->pend[1] = frame->header.channels > 1 ? data[1] : data[0];
    d->pend_len = frame->header.blocksize;
    d->pend_pos = 0;
    if (frame->header.bits_per_sample)
    {
        d->pend_bits = frame->header.bits_per_sample;
    }
    return FLAC__STREAM_DECODER_WRITE_STATUS_CONTINUE;
}
