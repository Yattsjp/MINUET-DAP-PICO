// SPDX-License-Identifier: MIT
// Copyright (c) 2026 bunashimezy (@bushes0)

#include "audio_decoder.h"

#include <cstring>

bool SdSource::open(const char *path)
{
    close();
    opened = (f_open(&f, path, FA_OPEN_EXISTING | FA_READ) == FR_OK);
    pos = 0;
    cache_pos = 0;
    cache_len = 0;
    return opened;
}

void SdSource::close()
{
    if (opened)
    {
        f_close(&f);
        opened = false;
    }
    cache_len = 0;
}

bool SdSource::fill(uint32_t at)
{
    uint32_t start = at & ~511u;
    if ((uint32_t)f_tell(&f) != start && f_lseek(&f, (FSIZE_t)start) != FR_OK)
    {
        cache_len = 0;
        return false;
    }
    UINT br = 0;
    if (f_read(&f, cache, cache_bytes, &br) != FR_OK)
    {
        cache_len = 0;
        return false;
    }
    cache_pos = start;
    cache_len = br;
    return at < cache_pos + cache_len;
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
        if (pos < cache_pos || pos >= cache_pos + cache_len)
        {
            if (!fill(pos))
            {
                break; // end of the file or an error
            }
        }
        uint32_t off = pos - cache_pos;
        uint32_t n = cache_len - off;
        if (n > len - done)
        {
            n = len - done;
        }
        memcpy(dst + done, (const uint8_t *)cache + off, n);
        done += n;
        pos += n;
    }
    return done;
}

bool SdSource::seek(uint32_t p)
{
    if (!opened || p > (uint32_t)f_size(&f))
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
    return opened ? (uint32_t)f_size(&f) : 0;
}
