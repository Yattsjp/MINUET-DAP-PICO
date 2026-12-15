/*
 * AudioGeneratorFLACPico
 * Based on AudioGeneratorFLAC (C) 2017 Earle F. Philhower, III
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */
#pragma GCC optimize("O2")

#include "AudioGeneratorFLACPico.h"
#include <string.h>

AudioGeneratorFLACPico::AudioGeneratorFLACPico()
{
    running = false;
    file = nullptr;
    output = nullptr;
}

AudioGeneratorFLACPico::~AudioGeneratorFLACPico()
{
    if (flac)
    {
        FLAC__stream_decoder_delete(flac);
        flac = nullptr;
    }
}

bool AudioGeneratorFLACPico::begin(AudioFileSource *source, AudioOutput *out)
{
    if (!source || !out || !source->isOpen())
    {
        return false;
    }
    file = source;
    output = out;

    if (flac)
    {
        FLAC__stream_decoder_delete(flac);
        flac = nullptr;
    }

    headerLen = 0;
    headerPos = 0;
    if (audioStart > sizeof(header))
    {
        // "fLaC", then a STREAMINFO block header (type 0, length 34)
        file->seek(0, SEEK_SET);
        if ((file->read(header, sizeof(header)) == sizeof(header)) &&
            (header[0] == 'f') && (header[1] == 'L') && (header[2] == 'a') && (header[3] == 'C') &&
            ((header[4] & 0x7F) == 0) && (header[5] == 0) && (header[6] == 0) && (header[7] == 34))
        {
            header[4] |= 0x80; // last metadata block
            headerLen = sizeof(header);
            file->seek(audioStart, SEEK_SET);
        }
        else
        {
            file->seek(0, SEEK_SET);
        }
    }
    audioStart = 0; // one shot, set again for the next track

    flac = FLAC__stream_decoder_new();
    if (!flac)
    {
        return false;
    }
    FLAC__stream_decoder_set_md5_checking(flac, false);
    FLAC__StreamDecoderInitStatus ret = FLAC__stream_decoder_init_stream(
        flac, read_cb, seek_cb, tell_cb, length_cb, eof_cb, write_cb, metadata_cb, error_cb, this);
    if (ret != FLAC__STREAM_DECODER_INIT_STATUS_OK)
    {
        FLAC__stream_decoder_delete(flac);
        flac = nullptr;
        return false;
    }
    buffPtr = 0;
    buffLen = 0;
    channels = 0;
    sampleRate = 0;
    bitsPerSample = 0;
    output->begin();
    running = true;
    return true;
}

bool AudioGeneratorFLACPico::loop()
{
    while (running)
    {
        if (buffPtr < buffLen)
        {
            uint32_t n = audio_out_write_planar((const int32_t *)(buff[0] + buffPtr), (const int32_t *)(buff[1] + buffPtr),
                                                buffLen - buffPtr, bitsPerSample);
            buffPtr += n;
            if (buffPtr < buffLen)
            {
                break; // output is full, come back later
            }
        }

        if (!FLAC__stream_decoder_process_single(flac))
        {
            running = false;
            break;
        }
        if (FLAC__stream_decoder_get_state(flac) == FLAC__STREAM_DECODER_END_OF_STREAM)
        {
            running = false;
            break;
        }
        uint32_t sr = FLAC__stream_decoder_get_sample_rate(flac);
        uint32_t bps = FLAC__stream_decoder_get_bits_per_sample(flac);
        if (sr != sampleRate)
        {
            output->SetRate(sampleRate = sr);
        }
        if (bps != bitsPerSample)
        {
            output->SetBitsPerSample(bitsPerSample = bps);
        }
    }
    file->loop();
    return running;
}

bool AudioGeneratorFLACPico::stop()
{
    if (flac)
    {
        FLAC__stream_decoder_delete(flac);
        flac = nullptr;
    }
    buffPtr = buffLen = 0;
    running = false;
    output->stop();
    return true;
}

FLAC__StreamDecoderReadStatus AudioGeneratorFLACPico::read_cb(const FLAC__StreamDecoder *, FLAC__byte buffer[], size_t *bytes, void *ctx)
{
    AudioGeneratorFLACPico *self = static_cast<AudioGeneratorFLACPico *>(ctx);
    if (*bytes == 0)
    {
        return FLAC__STREAM_DECODER_READ_STATUS_ABORT;
    }
    if (self->headerPos < self->headerLen)
    {
        size_t n = self->headerLen - self->headerPos;
        if (n > *bytes)
        {
            n = *bytes;
        }
        memcpy(buffer, self->header + self->headerPos, n);
        self->headerPos += n;
        *bytes = n;
        return FLAC__STREAM_DECODER_READ_STATUS_CONTINUE;
    }
    *bytes = self->file->read(buffer, *bytes);
    if (*bytes == 0)
    {
        return FLAC__STREAM_DECODER_READ_STATUS_END_OF_STREAM;
    }
    return FLAC__STREAM_DECODER_READ_STATUS_CONTINUE;
}

FLAC__StreamDecoderSeekStatus AudioGeneratorFLACPico::seek_cb(const FLAC__StreamDecoder *, FLAC__uint64 offset, void *ctx)
{
    AudioGeneratorFLACPico *self = static_cast<AudioGeneratorFLACPico *>(ctx);
    if (!self->file->seek((int32_t)offset, SEEK_SET))
    {
        return FLAC__STREAM_DECODER_SEEK_STATUS_ERROR;
    }
    return FLAC__STREAM_DECODER_SEEK_STATUS_OK;
}

FLAC__StreamDecoderTellStatus AudioGeneratorFLACPico::tell_cb(const FLAC__StreamDecoder *, FLAC__uint64 *offset, void *ctx)
{
    *offset = static_cast<AudioGeneratorFLACPico *>(ctx)->file->getPos();
    return FLAC__STREAM_DECODER_TELL_STATUS_OK;
}

FLAC__StreamDecoderLengthStatus AudioGeneratorFLACPico::length_cb(const FLAC__StreamDecoder *, FLAC__uint64 *length, void *ctx)
{
    *length = static_cast<AudioGeneratorFLACPico *>(ctx)->file->getSize();
    return FLAC__STREAM_DECODER_LENGTH_STATUS_OK;
}

FLAC__bool AudioGeneratorFLACPico::eof_cb(const FLAC__StreamDecoder *, void *ctx)
{
    AudioGeneratorFLACPico *self = static_cast<AudioGeneratorFLACPico *>(ctx);
    return self->file->getPos() >= self->file->getSize();
}

FLAC__StreamDecoderWriteStatus AudioGeneratorFLACPico::write_cb(const FLAC__StreamDecoder *, const FLAC__Frame *frame, const FLAC__int32 *const buffer[], void *ctx)
{
    AudioGeneratorFLACPico *self = static_cast<AudioGeneratorFLACPico *>(ctx);
    // libFLAC keeps these buffers valid until the next process call
    self->buffLen = frame->header.blocksize;
    self->buffPtr = 0;
    self->buff[0] = buffer[0];
    self->buff[1] = (frame->header.channels > 1) ? buffer[1] : buffer[0];
    self->channels = frame->header.channels;
    if (frame->header.bits_per_sample != 0)
    {
        self->bitsPerSample = frame->header.bits_per_sample;
    }
    return FLAC__STREAM_DECODER_WRITE_STATUS_CONTINUE;
}
