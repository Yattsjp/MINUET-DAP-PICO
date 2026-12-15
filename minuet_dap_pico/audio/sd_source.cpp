// SPDX-License-Identifier: MIT
// Copyright (c) 2026 bunashimezy (@bushes0)

#include "audio_decoder.h"

#include <cstring>

#include "hardware/sync.h"

// The FIL is used by one core at a time: by the other core only while
// pf_state == pf_busy, by the decoding core only when it is not.

SdSource::SdSource()
{
    lock = (void *)spin_lock_instance((uint)spin_lock_claim_unused(true));
}

static inline uint32_t lock_take(void *l)
{
    return spin_lock_blocking((spin_lock_t *)l);
}

static inline void lock_give(void *l, uint32_t save)
{
    spin_unlock((spin_lock_t *)l, save);
}

bool SdSource::open(const char *path)
{
    close();
    FRESULT r = f_open(&f, path, FA_OPEN_EXISTING | FA_READ);
    opened = (r == FR_OK);
    if (!opened)
    {
        error = (int)r;
    }
    file_size = opened ? (uint32_t)f_size(&f) : 0;
    pos = 0;
    blk_len[0] = blk_len[1] = 0;
    return opened;
}

void SdSource::cancel_prefetch()
{
    while (true)
    {
        uint32_t save = lock_take(lock);
        if (pf_state != pf_busy)
        {
            pf_state = pf_idle;
            lock_give(lock, save);
            return;
        }
        lock_give(lock, save);
        tight_loop_contents(); // the other core is reading: a few ms
    }
}

void SdSource::close()
{
    cancel_prefetch();
    if (opened)
    {
        f_close(&f);
        opened = false;
    }
    blk_len[0] = blk_len[1] = 0;
}

bool SdSource::fill(int b, uint32_t at)
{
    uint32_t start = at & ~511u;
    blk_len[b] = 0;
    FRESULT r = FR_OK;
    if ((uint32_t)f_tell(&f) != start && (r = f_lseek(&f, (FSIZE_t)start)) != FR_OK)
    {
        error = (int)r;
        return false;
    }
    UINT br = 0;
    if ((r = f_read(&f, cache[b], cache_bytes, &br)) != FR_OK)
    {
        error = (int)r;
        return false;
    }
    blk_pos[b] = start;
    blk_len[b] = br;
    return at < start + br;
}

// ask the other core for the block after the current one
void SdSource::request_next()
{
    uint32_t next = blk_pos[cur] + blk_len[cur];
    if (blk_len[cur] < cache_bytes || next >= file_size)
    {
        return; // end of the file
    }
    uint32_t save = lock_take(lock);
    pf_pos = next;
    pf_state = pf_requested;
    lock_give(lock, save);
}

// the read-ahead block, if it holds `at`
bool SdSource::take_prefetched(uint32_t at)
{
    int other = cur ^ 1;
    while (true)
    {
        uint32_t save = lock_take(lock);
        int st = pf_state;
        if (st == pf_done)
        {
            pf_state = pf_idle;
            lock_give(lock, save);
            if (at >= blk_pos[other] && at < blk_pos[other] + blk_len[other])
            {
                cur = other;
                return true;
            }
            return false;
        }
        if (st == pf_requested)
        {
            pf_state = pf_idle; // not started: read it here
            lock_give(lock, save);
            return false;
        }
        lock_give(lock, save);
        if (st == pf_idle)
        {
            return false;
        }
        tight_loop_contents(); // pf_busy: it is being read right now
    }
}

void SdSource::prefetch_service()
{
    if (pf_state != pf_requested)
    {
        return;
    }
    uint32_t save = lock_take(lock);
    if (pf_state != pf_requested)
    {
        lock_give(lock, save);
        return;
    }
    pf_state = pf_busy;
    uint32_t at = pf_pos;
    lock_give(lock, save);

    fill(cur ^ 1, at);

    save = lock_take(lock);
    pf_state = pf_done;
    lock_give(lock, save);
}

uint32_t SdSource::read(void *buf, uint32_t len)
{
    if (!opened)
    {
        return 0;
    }
    uint8_t *dst = (uint8_t *)buf;
    uint32_t done = 0;
    while (done < len)
    {
        if (pos < blk_pos[cur] || pos >= blk_pos[cur] + blk_len[cur])
        {
            if (!take_prefetched(pos))
            {
                if (!fill(cur, pos))
                {
                    break; // end of the file or an error
                }
            }
            request_next();
        }
        uint32_t off = pos - blk_pos[cur];
        uint32_t n = blk_len[cur] - off;
        if (n > len - done)
        {
            n = len - done;
        }
        memcpy(dst + done, (const uint8_t *)cache[cur] + off, n);
        done += n;
        pos += n;
    }
    return done;
}

bool SdSource::seek(uint32_t p)
{
    if (!opened || p > file_size)
    {
        return false;
    }
    pos = p; // read() fetches the block when needed
    return true;
}

uint32_t SdSource::tell() const
{
    return opened ? pos : 0;
}

uint32_t SdSource::size() const
{
    return opened ? file_size : 0;
}
