// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Bunaudio (bunashimezy)
#include "mp4_demux.h"

#include <cstring>

static inline uint32_t be16(const uint8_t *p)
{
    return ((uint32_t)p[0] << 8) | p[1];
}

static inline uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static inline uint64_t be64(const uint8_t *p)
{
    return ((uint64_t)be32(p) << 32) | be32(p + 4);
}

static inline uint32_t fourcc(const char *s)
{
    return ((uint32_t)(uint8_t)s[0] << 24) | ((uint32_t)(uint8_t)s[1] << 16) | ((uint32_t)(uint8_t)s[2] << 8) | (uint8_t)s[3];
}

namespace
{
    struct Box
    {
        uint64_t start; // first byte of the box
        uint64_t body;  // first byte after the header
        uint64_t end;   // first byte after the box
        uint32_t type;
    };

    bool read_box(Mp4Reader &r, uint64_t at, uint64_t limit, Box &b)
    {
        uint8_t h[16];
        if (at + 8 > limit || !r.read_at(at, h, 8))
        {
            return false;
        }
        uint64_t size = be32(h);
        b.type = be32(h + 4);
        b.start = at;
        b.body = at + 8;
        if (size == 1)
        {
            if (!r.read_at(at + 8, h + 8, 8))
            {
                return false;
            }
            size = be64(h + 8);
            b.body = at + 16;
        }
        else if (size == 0)
        {
            size = limit - at;
        }
        if (size < (b.body - at) || at + size > limit)
        {
            return false;
        }
        b.end = at + size;
        return true;
    }

    struct Parser
    {
        Mp4Reader &r;
        Mp4Track &out;
        Mp4Track cur; // track being parsed
        bool have = false;
        int depth = 0;

        Parser(Mp4Reader &rd, Mp4Track &o) : r(rd), out(o) {}

        uint32_t u32(uint64_t at)
        {
            uint8_t b[4] = {0, 0, 0, 0};
            r.read_at(at, b, 4);
            return be32(b);
        }

        // MPEG-4 descriptor length (1..4 bytes, 7 bits each)
        uint32_t desc_len(const uint8_t *p, int n, int *used)
        {
            uint32_t len = 0;
            int i = 0;
            for (; i < 4 && i < n; i++)
            {
                len = (len << 7) | (p[i] & 0x7F);
                if (!(p[i] & 0x80))
                {
                    i++;
                    break;
                }
            }
            *used = i;
            return len;
        }

        void parse_esds(const Box &b)
        {
            uint8_t d[96];
            uint32_t n = (uint32_t)(b.end - b.body);
            if (n > sizeof(d))
            {
                n = sizeof(d);
            }
            if (n < 8 || !r.read_at(b.body, d, n))
            {
                return;
            }
            const uint8_t *p = d + 4, *e = d + n; // skip version / flags
            while (p + 2 <= e)
            {
                uint8_t tag = *p++;
                int used;
                uint32_t len = desc_len(p, (int)(e - p), &used);
                p += used;
                if (tag == 0x03) // ES_Descriptor
                {
                    if (p + 3 > e)
                    {
                        return;
                    }
                    uint8_t flags = p[2];
                    p += 3;
                    if (flags & 0x80)
                    {
                        p += 2;
                    }
                    if (flags & 0x40)
                    {
                        p += 1 + (p < e ? *p : 0);
                    }
                    if (flags & 0x20)
                    {
                        p += 2;
                    }
                    continue; // the sub descriptors follow
                }
                if (tag == 0x04) // DecoderConfigDescriptor
                {
                    p += 13; // object type .. average bitrate; DecSpecificInfo follows
                    continue;
                }
                if (tag == 0x05) // DecSpecificInfo: AudioSpecificConfig
                {
                    if (len > sizeof(cur.config) || p + len > e)
                    {
                        return;
                    }
                    memcpy(cur.config, p, len);
                    cur.config_len = len;
                    // object type, sampling frequency index, channels
                    uint32_t bits = ((uint32_t)p[0] << 24) | ((uint32_t)(len > 1 ? p[1] : 0) << 16) |
                                    ((uint32_t)(len > 2 ? p[2] : 0) << 8) | (len > 3 ? p[3] : 0);
                    int aot = bits >> 27;
                    int pos = 5;
                    if (aot == 31)
                    {
                        aot = 32 + ((bits >> 21) & 63);
                        pos = 11;
                    }
                    static const uint32_t rates[13] = {96000, 88200, 64000, 48000, 44100, 32000, 24000,
                                                       22050, 16000, 12000, 11025, 8000, 7350};
                    int sfi = (bits >> (28 - pos)) & 15;
                    pos += 4;
                    if (sfi < 13)
                    {
                        cur.sample_rate = rates[sfi];
                    }
                    else if (sfi == 15 && len >= 5)
                    {
                        return; // explicit rate: not used by music files
                    }
                    int ch = (bits >> (28 - pos)) & 15;
                    if (ch > 0)
                    {
                        cur.channels = (uint16_t)ch;
                    }
                    cur.aac_object_type = aot;
                    cur.codec = Mp4Track::codec_aac;
                    cur.bits = 16;
                    return;
                }
                p += len;
            }
        }

        void parse_stsd(const Box &b)
        {
            uint8_t h[16];
            if (!r.read_at(b.body, h, 8) || be32(h + 4) == 0)
            {
                return;
            }
            Box e;
            if (!read_box(r, b.body + 8, b.end, e))
            {
                return;
            }
            uint8_t s[28];
            if (!r.read_at(e.body, s, 28))
            {
                return;
            }
            uint32_t version = be16(s + 8);
            cur.channels = (uint16_t)be16(s + 16);
            cur.bits = (uint16_t)be16(s + 18);
            cur.sample_rate = be32(s + 24) >> 16;
            uint64_t child = e.body + 28 + (version == 1 ? 16 : (version == 2 ? 36 : 0));
            Box c;
            for (uint64_t at = child; read_box(r, at, e.end, c); at = c.end)
            {
                if (e.type == fourcc("mp4a") && c.type == fourcc("esds"))
                {
                    parse_esds(c);
                }
                else if (e.type == fourcc("alac") && c.type == fourcc("alac"))
                {
                    uint32_t n = (uint32_t)(c.end - c.start);
                    if (n > sizeof(cur.config) || n < 12 + 24 || !r.read_at(c.start, cur.config, n))
                    {
                        return;
                    }
                    cur.config_len = n;
                    const uint8_t *a = cur.config + 12; // ALACSpecificConfig
                    cur.bits = a[5];
                    cur.channels = a[9];
                    cur.sample_rate = be32(a + 20);
                    cur.codec = Mp4Track::codec_alac;
                }
            }
        }

        void parse_item(const Box &item)
        {
            Box d;
            if (!read_box(r, item.body, item.end, d) || d.type != fourcc("data"))
            {
                return;
            }
            uint64_t payload = d.body + 8; // type indicator, locale
            if (payload > d.end)
            {
                return;
            }
            uint32_t len = (uint32_t)(d.end - payload);
            uint32_t t = item.type;
            std::string *text = nullptr;
            if (t == 0xA96E616D) // (c)nam
            {
                text = &out.title;
            }
            else if (t == 0xA9415254) // (c)ART
            {
                text = &out.artist;
            }
            else if (t == 0xA9616C62) // (c)alb
            {
                text = &out.album;
            }
            else if (t == fourcc("aART"))
            {
                text = &out.album_artist;
            }
            if (text)
            {
                if (len > 255)
                {
                    len = 255;
                }
                char buf[256];
                if (r.read_at(payload, buf, len))
                {
                    text->assign(buf, len);
                }
                return;
            }
            if (t == fourcc("trkn") && len >= 6)
            {
                uint8_t b[8];
                if (r.read_at(payload, b, 6))
                {
                    out.track = std::to_string(be16(b + 2));
                }
                return;
            }
            if (t == fourcc("covr") && out.cover_size == 0)
            {
                out.cover_offset = payload;
                out.cover_size = len;
            }
        }

        void walk(uint64_t from, uint64_t to, uint32_t parent)
        {
            if (++depth > 12)
            {
                depth--;
                return;
            }
            Box b;
            for (uint64_t at = from; read_box(r, at, to, b); at = b.end)
            {
                uint32_t t = b.type;
                if (parent == fourcc("ilst"))
                {
                    parse_item(b);
                    continue;
                }
                if (t == fourcc("trak"))
                {
                    cur = Mp4Track();
                    walk(b.body, b.end, t);
                    if (!have && cur.codec != Mp4Track::codec_none && cur.sample_count > 0)
                    {
                        // keep the tags parsed so far (they belong to the file)
                        Mp4Track keep = out;
                        out = cur;
                        out.title = keep.title;
                        out.artist = keep.artist;
                        out.album = keep.album;
                        out.album_artist = keep.album_artist;
                        out.track = keep.track;
                        out.cover_offset = keep.cover_offset;
                        out.cover_size = keep.cover_size;
                        have = true;
                    }
                }
                else if (t == fourcc("elst"))
                {
                    uint8_t h[24];
                    if (r.read_at(b.body, h, 24) && be32(h + 4) > 0)
                    {
                        int64_t media_time = (h[0] == 1) ? (int64_t)be64(h + 16) : (int32_t)be32(h + 12);
                        if (media_time > 0)
                        {
                            cur.skip_frames = (uint32_t)media_time; // media timescale, converted later
                        }
                    }
                }
                else if (t == fourcc("moov") || t == fourcc("edts") || t == fourcc("mdia") || t == fourcc("minf") || t == fourcc("stbl") ||
                         t == fourcc("udta") || t == fourcc("ilst"))
                {
                    walk(b.body, b.end, t);
                }
                else if (t == fourcc("meta"))
                {
                    walk(b.body + 4, b.end, t); // full box
                }
                else if (t == fourcc("mdhd"))
                {
                    uint8_t h[32];
                    if (r.read_at(b.body, h, 32))
                    {
                        if (h[0] == 1)
                        {
                            cur.timescale = be32(h + 20);
                            cur.duration = be64(h + 24);
                        }
                        else
                        {
                            cur.timescale = be32(h + 12);
                            cur.duration = be32(h + 16);
                        }
                    }
                }
                else if (t == fourcc("stsd"))
                {
                    parse_stsd(b);
                }
                else if (t == fourcc("stts"))
                {
                    uint8_t h[16];
                    if (r.read_at(b.body, h, 16) && be32(h + 4) > 0)
                    {
                        cur.sample_delta = be32(h + 12);
                    }
                }
                else if (t == fourcc("stsz"))
                {
                    uint8_t h[12];
                    if (r.read_at(b.body, h, 12))
                    {
                        cur.fixed_sample_size = be32(h + 4);
                        cur.sample_count = be32(h + 8);
                        cur.stsz_entries = b.body + 12;
                    }
                }
                else if (t == fourcc("stco") || t == fourcc("co64"))
                {
                    uint8_t h[8];
                    if (r.read_at(b.body, h, 8))
                    {
                        cur.chunk_count = be32(h + 4);
                        cur.stco_entries = b.body + 8;
                        cur.co64 = (t == fourcc("co64"));
                    }
                }
                else if (t == fourcc("stsc"))
                {
                    uint8_t h[8];
                    if (r.read_at(b.body, h, 8))
                    {
                        cur.stsc_count = be32(h + 4);
                        cur.stsc_entries = b.body + 8;
                    }
                }
            }
            depth--;
        }
    };
}

bool mp4_parse(Mp4Reader &r, Mp4Track &t, bool tags_only)
{
    t = Mp4Track();
    uint64_t size = r.size();
    Box b;
    bool moov = false;
    for (uint64_t at = 0; read_box(r, at, size, b); at = b.end)
    {
        if (b.type == fourcc("moov"))
        {
            Parser p(r, t);
            p.walk(b.start, b.end, 0);
            moov = p.have;
            break;
        }
    }
    if (!moov || t.chunk_count == 0 || t.stsc_count == 0)
    {
        t.codec = Mp4Track::codec_none;
        return false;
    }
    if (t.skip_frames && t.timescale && t.sample_rate && t.timescale != t.sample_rate)
    {
        t.skip_frames = (uint32_t)((uint64_t)t.skip_frames * t.sample_rate / t.timescale);
    }
    if (!tags_only)
    {
        // largest sample: the decoders need one whole sample in memory
        if (t.fixed_sample_size)
        {
            t.max_sample_size = t.fixed_sample_size;
        }
        else
        {
            uint8_t buf[256];
            uint32_t maxs = 0;
            for (uint32_t i = 0; i < t.sample_count; i += 64)
            {
                uint32_t n = t.sample_count - i < 64 ? t.sample_count - i : 64;
                if (!r.read_at(t.stsz_entries + (uint64_t)i * 4, buf, n * 4))
                {
                    break;
                }
                for (uint32_t k = 0; k < n; k++)
                {
                    uint32_t s = be32(buf + k * 4);
                    maxs = s > maxs ? s : maxs;
                }
            }
            t.max_sample_size = maxs;
        }
    }
    return true;
}

// ---- sample iteration ---------------------------------------------------------

void Mp4Samples::begin(Mp4Reader *r, const Mp4Track *t)
{
    rd = r;
    tr = t;
    sz_base = 0xFFFFFFFF;
    cur = 0;
    stsc_i = 0;
    uint32_t first = 1, per = 0;
    load_stsc(0, &first, &per);
    spc = per;
    uint32_t nf = 0, np = 0;
    next_first = (tr->stsc_count > 1 && load_stsc(1, &nf, &np)) ? nf - 1 : 0xFFFFFFFF;
    enter_chunk(0);
}

bool Mp4Samples::load_stsc(uint32_t i, uint32_t *first, uint32_t *per)
{
    uint8_t b[12];
    if (i >= tr->stsc_count || !rd->read_at(tr->stsc_entries + (uint64_t)i * 12, b, 12))
    {
        return false;
    }
    *first = be32(b);
    *per = be32(b + 4);
    return true;
}

uint32_t Mp4Samples::sample_size(uint32_t i)
{
    if (tr->fixed_sample_size)
    {
        return tr->fixed_sample_size;
    }
    if (sz_base == 0xFFFFFFFF || i < sz_base || i >= sz_base + 64)
    {
        sz_base = i & ~63u;
        uint32_t n = tr->sample_count - sz_base < 64 ? tr->sample_count - sz_base : 64;
        uint8_t buf[256];
        if (!rd->read_at(tr->stsz_entries + (uint64_t)sz_base * 4, buf, n * 4))
        {
            sz_base = 0xFFFFFFFF;
            return 0;
        }
        for (uint32_t k = 0; k < n; k++)
        {
            sz_cache[k] = be32(buf + k * 4);
        }
    }
    return sz_cache[i - sz_base];
}

uint64_t Mp4Samples::chunk_offset(uint32_t c)
{
    uint8_t b[8];
    if (tr->co64)
    {
        return rd->read_at(tr->stco_entries + (uint64_t)c * 8, b, 8) ? be64(b) : 0;
    }
    return rd->read_at(tr->stco_entries + (uint64_t)c * 4, b, 4) ? be32(b) : 0;
}

bool Mp4Samples::enter_chunk(uint32_t c)
{
    if (c >= tr->chunk_count)
    {
        return false;
    }
    chunk = c;
    while (c >= next_first)
    {
        stsc_i++;
        uint32_t f, p;
        if (load_stsc(stsc_i, &f, &p))
        {
            spc = p;
        }
        uint32_t nf, np;
        next_first = load_stsc(stsc_i + 1, &nf, &np) ? nf - 1 : 0xFFFFFFFF;
    }
    left_in_chunk = spc;
    pos = chunk_offset(c);
    return true;
}

bool Mp4Samples::next(uint64_t *offset, uint32_t *size)
{
    if (!tr || cur >= tr->sample_count)
    {
        return false;
    }
    while (left_in_chunk == 0)
    {
        if (!enter_chunk(chunk + 1))
        {
            return false;
        }
    }
    uint32_t s = sample_size(cur);
    *offset = pos;
    *size = s;
    pos += s;
    left_in_chunk--;
    cur++;
    return s > 0;
}

bool Mp4Samples::seek_sample(uint32_t sample)
{
    begin(rd, tr);
    if (sample >= tr->sample_count)
    {
        sample = tr->sample_count ? tr->sample_count - 1 : 0;
    }
    // whole chunks first (no sample sizes needed), then inside the chunk
    while (cur + left_in_chunk <= sample)
    {
        cur += left_in_chunk;
        left_in_chunk = 0;
        // advance without reading the chunk offset until we stop
        uint32_t c = chunk + 1;
        if (c >= tr->chunk_count)
        {
            return false;
        }
        chunk = c;
        while (c >= next_first)
        {
            stsc_i++;
            uint32_t f, p;
            if (load_stsc(stsc_i, &f, &p))
            {
                spc = p;
            }
            uint32_t nf, np;
            next_first = load_stsc(stsc_i + 1, &nf, &np) ? nf - 1 : 0xFFFFFFFF;
        }
        left_in_chunk = spc;
    }
    pos = chunk_offset(chunk);
    while (cur < sample)
    {
        pos += sample_size(cur);
        cur++;
        left_in_chunk--;
    }
    return true;
}
