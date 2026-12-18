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
#include "dec_heap.h"
#include "pico/time.h"

// A decoder's loop() returns after this long even when the output ring is
// not full yet, so that the main loop keeps serving its requests (volume,
// keys, seek) when the decoding only just keeps up.
static const uint32_t decode_slice_us = 4000;
static inline bool decode_slice_over(uint32_t t0)
{
    return (uint32_t)(time_us_32() - t0) > decode_slice_us;
}

// Reads go through 16 KB blocks read from 512-byte aligned file positions
// into word aligned buffers: the card driver then reads whole runs of
// sectors in one go (with "SD fast read" in one multi block command), with
// no copy through a bounce buffer, whatever alignment the decoder's buffer
// has. While one block is consumed the next one can be read ahead by the
// other core (prefetch_service(), called by core1), so the decoding core
// does not wait for the card.
class SdSource
{
public:
    SdSource();
    ~SdSource() { close(); }
    bool open(const char *path);
    void close();
    bool isOpen() const { return opened; }
    // up to len bytes; 0 at the end of the file or on an error
    uint32_t read(void *buf, uint32_t len);
    bool seek(uint32_t pos);
    uint32_t tell() const;
    uint32_t size() const;
    int last_error() const { return error; } // FRESULT of the last failed open / read

    // other core: read the requested block ahead, if any (returns at once
    // otherwise); true if a request is waiting
    void prefetch_service();
    bool prefetch_pending() const { return pf_state == pf_requested; }

#ifdef MINUET_SD_CACHE_BYTES
    static const uint32_t cache_bytes = MINUET_SD_CACHE_BYTES; // boards/: more on the RP2350
#else
    static const uint32_t cache_bytes = 8192;
#endif

private:
    enum
    {
        pf_idle,
        pf_requested,
        pf_busy,
        pf_done
    };
    bool fill(int b, uint32_t at); // block `b` holding file position `at`
    void request_next();
    void cancel_prefetch();       // waits while the other core reads
    bool take_prefetched(uint32_t at);

    FIL f;
    bool opened = false;
    int error = 0;
    uint32_t file_size = 0;
    uint32_t pos = 0;                 // logical position
    int cur = 0;                      // block being consumed
    uint32_t blk_pos[2] = {0, 0};     // file position of each block
    uint32_t blk_len[2] = {0, 0};     // valid bytes
    volatile int pf_state = pf_idle;  // read ahead of block cur ^ 1
    volatile uint32_t pf_pos = 0;
    void *lock = nullptr;             // spin lock for pf_state
    uint32_t cache[2][cache_bytes / 4];
};

class AudioDecoder
{
public:
    virtual ~AudioDecoder() {}

    // decoder objects (a few kB with their buffers) live in the decoder heap
    // (dec_heap.h); new gives NULL when there is no room
    static void *operator new(size_t n) noexcept
    {
        return dheap_malloc(n);
    }
    static void operator delete(void *p) noexcept
    {
        dheap_free(p);
    }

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
