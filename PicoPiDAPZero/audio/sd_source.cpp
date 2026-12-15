// SPDX-License-Identifier: MIT
// Copyright (c) 2026 bunashimezy (@bushes0)

#include "audio_decoder.h"

bool SdSource::open(const char *path)
{
    close();
    opened = (f_open(&f, path, FA_OPEN_EXISTING | FA_READ) == FR_OK);
    return opened;
}

void SdSource::close()
{
    if (opened)
    {
        f_close(&f);
        opened = false;
    }
}

uint32_t SdSource::read(void *buf, uint32_t len)
{
    if (!opened)
    {
        return 0;
    }
    UINT br = 0;
    if (f_read(&f, buf, len, &br) != FR_OK)
    {
        return 0;
    }
    return br;
}

bool SdSource::seek(uint32_t pos)
{
    return opened && (f_lseek(&f, (FSIZE_t)pos) == FR_OK);
}

uint32_t SdSource::tell() const
{
    return opened ? (uint32_t)f_tell(&f) : 0;
}

uint32_t SdSource::size() const
{
    return opened ? (uint32_t)f_size(&f) : 0;
}
