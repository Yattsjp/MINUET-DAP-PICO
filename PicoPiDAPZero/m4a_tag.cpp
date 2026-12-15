// SPDX-License-Identifier: MIT
// Copyright (c) 2026 bunashimezy (@bushes0)
#include "m4a_tag.h"
#include "mp4_demux.h"
#include "ff.h"

namespace
{
    class FatReader : public Mp4Reader
    {
    public:
        FIL f;
        bool ok = false;
        explicit FatReader(const string &path)
        {
            ok = f_open(&f, path.c_str(), FA_READ) == FR_OK;
        }
        ~FatReader() override
        {
            if (ok)
            {
                f_close(&f);
            }
        }
        bool read_at(uint64_t off, void *buf, uint32_t len) override
        {
            if (!ok || off + len > f_size(&f))
            {
                return false;
            }
            if (f_tell(&f) != off && f_lseek(&f, (FSIZE_t)off) != FR_OK)
            {
                return false;
            }
            UINT br = 0;
            return f_read(&f, buf, len, &br) == FR_OK && br == len;
        }
        uint64_t size() override
        {
            return ok ? f_size(&f) : 0;
        }
    };

    bool ends_with_ci(const string &s, const char *ext)
    {
        size_t n = strlen(ext);
        if (s.size() < n)
        {
            return false;
        }
        for (size_t i = 0; i < n; i++)
        {
            char c = s[s.size() - n + i];
            if (c >= 'A' && c <= 'Z')
            {
                c = c - 'A' + 'a';
            }
            if (c != ext[i])
            {
                return false;
            }
        }
        return true;
    }
}

bool is_m4a_name(const string &name)
{
    return ends_with_ci(name, ".m4a") || ends_with_ci(name, ".m4b");
}

void m4a_tag::get_tag(string &audio_file)
{
    path = audio_file;
    FatReader r(audio_file);
    Mp4Track t;
    if (!r.ok || !mp4_parse(r, t, true))
    {
        return;
    }
    title = t.title;
    artist = t.artist.empty() ? t.album_artist : t.artist;
    album = t.album;
    track_num = t.track;
    sampling_rate = t.sample_rate ? t.sample_rate : 44100;
    bits_per_sample = t.bits ? t.bits : 16;
    channel = t.channels ? t.channels : 2;
    duration = t.duration_ms() / 1000;
    codec = (t.codec == Mp4Track::codec_alac) ? "ALAC" : (t.codec == Mp4Track::codec_aac ? "AAC" : "");
    if (t.codec == Mp4Track::codec_aac)
    {
        bits_per_sample = 16;
    }
    // JPEG and PNG pictures can be shown
    if (t.cover_size > 8)
    {
        uint8_t h[4];
        if (r.read_at(t.cover_offset, h, 4) &&
            ((h[0] == 0xFF && h[1] == 0xD8 && h[2] == 0xFF) || (h[0] == 0x89 && h[1] == 'P' && h[2] == 'N' && h[3] == 'G')))
        {
            cover_art_offset = (uint32_t)t.cover_offset;
            cover_art_size = t.cover_size;
        }
    }
}

uint32_t m4a_tag::get_duration(string &audio_file)
{
    (void)audio_file;
    return duration;
}

pico_tag *get_tag_any(string &audio_file)
{
    if (is_m4a_name(audio_file))
    {
        m4a_tag *t = new m4a_tag;
        t->get_tag(audio_file);
        return t;
    }
    return pico_tag_get_tag(audio_file);
}
