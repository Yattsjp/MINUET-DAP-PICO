/* 
 * The MIT License (MIT)
 *
 * Copyright (c) 2022 nzc21489
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 *
 */

// WAV player on top of the audio_out engine.
// The file is read in chunks only when the output ring has room, so the
// read size no longer has to match a DMA buffer and there is no extra copy.

#pragma GCC optimize("O2")

#include "PicoPiDAPZero.h"
#include "ff.h"
#include "audio_out.h"

static FIL f_wav;
static bool file_opened = false;
static uint32_t wav_end_byte = 0;
static uint32_t wav_bits = 16;
static uint32_t wav_channels = 2;

// 6144 bytes = 1024 frames of 24-bit stereo, 1536 frames of 16-bit stereo
#define WAV_CHUNK_BYTES 6144
static uint8_t wav_chunk[WAV_CHUNK_BYTES] __attribute__((aligned(4)));

static inline uint32_t frame_bytes()
{
    return wav_channels * (wav_bits / 8);
}

void wav_start(uint8_t bit_num)
{
    wav_bits = bit_num;
}

void wav_set_channels(uint8_t channels)
{
    wav_channels = (channels == 1) ? 1 : 2;
}

void wav_open(string wav_file_path)
{
    if (file_opened)
    {
        f_close(&f_wav);
        file_opened = false;
    }
    if (f_open(&f_wav, wav_file_path.c_str(), FA_OPEN_EXISTING | FA_READ) == FR_OK)
    {
        file_opened = true;
    }
}

void wav_set_end_byte(uint32_t end_byte)
{
    wav_end_byte = end_byte;
}

// returns false at the end of the file
bool wav_loop()
{
    if (!file_opened)
    {
        return false;
    }
    if ((wav_bits != 16) && (wav_bits != 24) && (wav_bits != 32))
    {
        return false;
    }

    uint32_t fb = frame_bytes();
    uint32_t max_frames = WAV_CHUNK_BYTES / fb;
    uint32_t free_frames = audio_out_free_frames();
    if (free_frames < max_frames / 2)
    {
        return true; // ring is (almost) full, nothing to do yet
    }
    uint32_t frames = (free_frames < max_frames) ? free_frames : max_frames;
    uint32_t bytes_to_read = frames * fb;

    uint32_t pos = f_tell(&f_wav);
    uint32_t end = (wav_end_byte != 0) ? wav_end_byte : f_size(&f_wav);
    if (pos >= end)
    {
        audio_out_flush();
        return false;
    }
    if (pos + bytes_to_read > end)
    {
        bytes_to_read = ((end - pos) / fb) * fb;
        if (bytes_to_read == 0)
        {
            audio_out_flush();
            return false;
        }
    }

    UINT byte_read = 0;
    if (f_read(&f_wav, wav_chunk, bytes_to_read, &byte_read) != FR_OK)
    {
        audio_out_flush();
        return false;
    }
    frames = byte_read / fb;

    if (wav_bits == 16)
    {
        audio_out_write_s16((const int16_t *)wav_chunk, frames, wav_channels);
    }
    else if (wav_bits == 24)
    {
        audio_out_write_s24le(wav_chunk, frames, wav_channels);
    }
    else
    {
        if (wav_channels == 2)
        {
            audio_out_write_s32((const int32_t *)wav_chunk, frames);
        }
        else
        {
            // mono 32-bit: duplicate into a small stereo buffer
            const int32_t *s = (const int32_t *)wav_chunk;
            int32_t stereo[128 * 2];
            for (uint32_t i = 0; i < frames;)
            {
                uint32_t n = frames - i;
                if (n > 128)
                {
                    n = 128;
                }
                for (uint32_t k = 0; k < n; k++)
                {
                    stereo[k * 2] = s[i + k];
                    stereo[k * 2 + 1] = s[i + k];
                }
                audio_out_write_s32(stereo, n);
                i += n;
            }
        }
    }

    if (byte_read < bytes_to_read)
    {
        audio_out_flush();
        return false;
    }
    return true;
}

// user stop / track change: drop queued audio
void wav_stop()
{
    if (file_opened)
    {
        f_close(&f_wav);
        file_opened = false;
    }
    audio_out_clear();
}

void wav_seek(uint32_t seek_point)
{
    if (file_opened)
    {
        f_lseek(&f_wav, seek_point);
    }
}

void wav_end()
{
    if (file_opened)
    {
        f_close(&f_wav);
        file_opened = false;
    }
}

void wav_set_gain(float gain)
{
    audio_out_set_gain(gain);
}
