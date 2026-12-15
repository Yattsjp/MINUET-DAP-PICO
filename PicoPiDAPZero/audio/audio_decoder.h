// SPDX-License-Identifier: MIT
// Copyright (c) 2026 bunashimezy (@bushes0)
/*
 * Decoder framework of the player.
 *
 *   SdSource      a file on the SD card (FatFs)
 *   AudioDecoder  common interface of the decoders; every decoder writes its
 *                 output straight into the audio_out ring (audio_out.h)
 *
 * loop() decodes and queues audio until the ring is full and returns false
 * once the track has ended and all of its audio has been queued.
 */
#pragma once

#include <cstdint>

#include "ff.h"

class SdSource
{
public:
    ~SdSource() { close(); }
    bool open(const char *path);
    void close();
    bool isOpen() const { return opened; }
    // up to len bytes; 0 at the end of the file or on an error
    uint32_t read(void *buf, uint32_t len);
    bool seek(uint32_t pos);
    uint32_t tell() const;
    uint32_t size() const;

private:
    FIL f;
    bool opened = false;
};

class AudioDecoder
{
public:
    virtual ~AudioDecoder() {}

    // start decoding the (open) source
    virtual bool begin(SdSource *source) = 0;
    // decode / queue; false when the track has ended
    virtual bool loop() = 0;
    // free the decoder state (end of the track or skipped by the user)
    virtual void stop() = 0;
    bool isRunning() const { return running; }

    // time based seek, for formats with an index (MP4, Ogg)
    virtual bool supports_time_seek() const { return false; }
    virtual bool seek_ms(uint32_t ms)
    {
        (void)ms;
        return false;
    }
    // byte position seek for stream formats (MP3, AAC ADTS, FLAC): the
    // decoder finds the next frame by itself
    virtual bool seek_bytes(uint32_t pos)
    {
        discard();
        return src && src->seek(pos);
    }
    // drop decoded audio that is not in the ring yet
    virtual void discard() {}

protected:
    SdSource *src = nullptr;
    bool running = false;
};
