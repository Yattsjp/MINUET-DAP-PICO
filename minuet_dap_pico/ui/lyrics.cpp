// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Bunaudio (bunashimezy)
#include "lyrics.h"

#include <cmath>
#include <new>
#include <cstring>

#include "../bmp_shinonome16.h"
#include "lyrics_font.h"
#include "ui_gfx.h"

namespace ui
{
    // ---- times and proportions of the Windows version --------------------------
    static const float row_pitch = 1.3f, line_gap = 0.78f, side_scale = 0.8f, small_scale = 0.62f;
    static const float lead_ms = 420.0f; // a line moves this much before it is sung
    static const float lit_soft = 0.28f; // part of a line on its way into the light at once
    static const uint32_t pause_ms = 5000;
    static const int spacing8 = 8;       // between letters: 0.05 em, in 1/8 px at 20 px
    static const float dp = 0.7f;        // the light's measures on this small screen

    // ---- data in the work area --------------------------------------------------
    enum
    {
        f_cont = 1,    // sung together with the entry before it (a translation)
        f_title = 2,   // title and artist
        f_gap = 4,     // an empty line before it
        f_credit = 8,
        f_time = 16,
    };
    struct Entry
    {
        uint32_t ms;
        uint16_t text; // offset in the work area, 0: none (a pause)
        uint8_t flags;
        uint8_t height; // of the whole group, px (first entry of it)
    };
    struct Row
    {
        uint16_t text, width8; // width at 20 px, 1/8 px
        uint8_t letters;
        bool small;
    };
    static const int max_rows = 7;
    struct Slot // a line on the screen
    {
        int16_t entry; // -1: none
        uint8_t rows, letters;
        float at, speed, focus, wanted;
        Row row[max_rows];
    };
    static const int slots_before = 4, slot_count = 10;
    struct Spark
    {
        float x, y, vx, vy;
        uint8_t life, age; // 1/50 s; life 0: free
        uint8_t hue, big;
    };
    static const int max_sparks = 20;
    struct Scene
    {
        int kind, size, entries, cur;
        uint32_t seed, rng, last_frame, moved_at;
        float base; // letter size
        float shown_ms, end_ms;
        bool settled, dirty, all_before;
        float time, loud, beat, usual_bass;
        // the light: shape of the line, wandering to the next one
        int16_t old_y0, old_y1; // rows that changed in the last frame
        float shape[11], hue, light_y, light_half, light_tall, light;
        Slot slot[slot_count];
        Spark spark[max_sparks];
    };

    static uint8_t *work = nullptr;
    static Scene *sc = nullptr;
    static Entry *en = nullptr;

    // ---- letters ------------------------------------------------------------
    static int letter_lookup(uint32_t code)
    {
        switch (code) // the same sign with another number
        {
        case 0x301C:
            code = 0xFF5E;
            break;
        case 0x2212:
            code = 0xFF0D;
            break;
        case 0x2014:
            code = 0x2015;
            break;
        case 0x2016:
            code = 0x2225;
            break;
        case 0x00A0:
        case '\t':
            code = ' ';
            break;
        }
        int i = shinonome16_lookup(code);
        if (i >= 0)
        {
            return i;
        }
        int lo = 0, hi = (int)(sizeof(lyrics_font_extra) / sizeof(lyrics_font_extra[0])) - 1;
        while (lo <= hi)
        {
            int m = (lo + hi) / 2;
            if (lyrics_font_extra[m] == code)
            {
                return lyrics_font_shared + m;
            }
            if (lyrics_font_extra[m] < code)
            {
                lo = m + 1;
            }
            else
            {
                hi = m - 1;
            }
        }
        return -1;
    }

    static uint32_t letter_code(int index)
    {
        return index < lyrics_font_shared ? shinonome16_code(index) : lyrics_font_extra[index - lyrics_font_shared];
    }

    static int letter_advance(int index)
    {
        const uint8_t *g = lyrics_font_data + lyrics_font_at[index];
        return g[0] == 255 ? (shinonome16_wide(index) ? 160 : 80) : g[4];
    }

    // text in the work area: ASCII in one byte (1..127), the others in two
    // (bit 15 set, glyph number); ends with 0
    static int next_letter(const uint8_t *&p)
    {
        int b = *p;
        if (b == 0)
        {
            return -1;
        }
        p++;
        return b < 128 ? b - 1 : ((b & 127) << 8) | *p++;
    }

    static bool is_space(uint32_t c)
    {
        return c == ' ' || c == 0x3000 || c == '\t' || c == '\r' || c == 0xA0;
    }

    static bool joins(uint32_t c) // part of a word that is not broken
    {
        return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= 0xC0 && c < 0x250) ||
               (c >= 0x400 && c < 0x460) || c == '\'' || c == 0x2019 || c == '-' || c == '.' || c == ',' || c == '!' || c == '?';
    }

    static bool closes(uint32_t c) // stays with the character before it
    {
        static const uint16_t set[] = {0x3001, 0x3002, 0xFF0C, 0xFF0E, 0xFF01, 0xFF1F, 0xFF09, 0x300D, 0x300F, 0x30FC, 0x301C, 0xFF5E,
                                       0x2026, 0x3041, 0x3043, 0x3045, 0x3047, 0x3049, 0x3063, 0x3083, 0x3085, 0x3087, 0x30A1, 0x30A3,
                                       0x30A5, 0x30A7, 0x30A9, 0x30C3, 0x30E3, 0x30E5, 0x30E7};
        for (uint16_t s : set)
        {
            if (s == c)
            {
                return true;
            }
        }
        return false;
    }

    static int text_width8(const uint8_t *p)
    {
        int w = 0, i;
        while ((i = next_letter(p)) >= 0)
        {
            w += letter_advance(i) + spacing8;
        }
        return w > 0 ? w - spacing8 : 0;
    }

    // rows of about the same length, broken at spaces or between Japanese letters
    static int wrap(const uint8_t *text, int room8, bool small, Row *out, int most)
    {
        if (most <= 0)
        {
            return 0;
        }
        const int total = text_width8(text);
        const int aim = total <= room8 ? total : total / ((total + room8 - 1) / room8);
        const uint8_t *p = text;
        int rows = 0;
        const uint8_t *start = text;
        int width = 0, trimmed = 0, count = 0, trimmed_count = 0; // without the spaces at the end
        auto flush = [&]() {
            if (trimmed_count > 0 && rows < most)
            {
                int w = trimmed - spacing8;
                out[rows].text = (uint16_t)(start - work);
                out[rows].width8 = (uint16_t)w;
                out[rows].letters = (uint8_t)(trimmed_count > 255 ? 255 : trimmed_count);
                out[rows].small = small;
                rows++;
            }
            width = trimmed = count = trimmed_count = 0;
        };
        while (*p)
        {
            // one word, or one character with the closing marks after it
            const uint8_t *from = p;
            int i = next_letter(p);
            uint32_t c = letter_code(i);
            int w = letter_advance(i) + spacing8, n = 1;
            if (is_space(c))
            {
                if (count > 0)
                {
                    width += w;
                    count++;
                }
                continue;
            }
            const bool word = joins(c);
            while (*p)
            {
                const uint8_t *q = p;
                i = next_letter(q);
                uint32_t d = letter_code(i);
                int more = letter_advance(i) + spacing8;
                if (!(word ? joins(d) : closes(d)) || w + more - spacing8 > room8)
                {
                    break;
                }
                w += more;
                n++;
                p = q;
            }
            if (count > 0 && total > room8)
            {
                int before = trimmed - spacing8, after = width + w - spacing8;
                if (after > room8 || (after > aim && after - aim > aim - before))
                {
                    flush();
                }
            }
            if (count == 0)
            {
                start = from;
            }
            width += w;
            count += n;
            trimmed = width;
            trimmed_count = count;
        }
        flush();
        return rows;
    }

    static int next_group(int e)
    {
        for (e++; e < sc->entries && (en[e].flags & f_cont); e++)
        {
        }
        return e;
    }

    static int previous_group(int e)
    {
        for (e--; e > 0 && (en[e].flags & f_cont); e--)
        {
        }
        return e;
    }

    // letter size of the first text of a group
    static float group_size(const Entry &e)
    {
        if (e.flags & f_credit)
        {
            return sc->base * 0.5f;
        }
        if (sc->kind == lyrics_timed)
        {
            return (e.flags & f_title) ? sc->base * 0.92f : sc->base;
        }
        return (e.flags & f_title) ? sc->base : sc->base * 0.86f;
    }

    static int group_rows(int e, Row *rows)
    {
        const float size = group_size(en[e]);
        const float room = screen_w * 0.92f * 160.0f; // 1/8 px at 20 px, times the size
        int n = 0;
        const int end = next_group(e);
        for (int i = e; i < end; i++)
        {
            if (en[i].text)
            {
                bool small = i > e;
                n += wrap(work + en[i].text, (int)(room / (small ? size * small_scale : size)), small, rows + n, max_rows - n);
            }
        }
        return n;
    }

    static float rows_height(const Row *rows, int n, float size)
    {
        float h = 0;
        for (int i = 0; i < n; i++)
        {
            h += (rows[i].small ? size * small_scale : size) * row_pitch;
        }
        return n ? h : size;
    }

    static float space_before(const Entry &e)
    {
        return (e.flags & f_credit) ? sc->base : ((e.flags & f_gap) ? sc->base * 0.8f : 0.0f);
    }

    // from the middle of a group to the middle of the next one
    static float step_to(int from, int to)
    {
        return (en[from].height + en[to].height) * 0.5f + sc->base * line_gap + space_before(en[to]);
    }

    // ---- reading ---------------------------------------------------------------
    static const uint32_t max_file = 128 * 1024;

    struct Reader
    {
        lyrics_read_fn fn;
        void *ctx;
        lyrics_sjis_fn sjis;
        uint32_t pos = 0;
        int have = 0, at = 0;
        int code = 0; // 0 UTF-8, 1 Shift_JIS, 2 / 3 UTF-16 LE / BE
        uint8_t buf[256];

        void go(uint32_t p)
        {
            pos = p;
            have = at = 0;
        }
        int byte()
        {
            if (at >= have)
            {
                if (pos >= max_file)
                {
                    return -1;
                }
                have = fn(ctx, pos, buf, sizeof(buf));
                at = 0;
                if (have <= 0)
                {
                    have = 0;
                    return -1;
                }
                pos += (uint32_t)have;
            }
            return buf[at++];
        }
        void find_code()
        {
            go(0);
            int a = byte(), b = byte(), c = byte();
            code = 0;
            if ((a == 0xFF && b == 0xFE) || (a == 0xFE && b == 0xFF))
            {
                code = a == 0xFF ? 2 : 3;
                go(2);
                return;
            }
            if (a == 0xEF && b == 0xBB && c == 0xBF)
            {
                go(3);
                return;
            }
            // not a file in UTF-8: Shift_JIS
            go(0);
            int more = 0;
            while ((a = byte()) >= 0)
            {
                if (more > 0)
                {
                    if ((a & 0xC0) != 0x80)
                    {
                        code = 1;
                        break;
                    }
                    more--;
                }
                else if (a >= 0x80)
                {
                    more = (a >= 0xC2 && a < 0xE0) ? 1 : ((a & 0xF0) == 0xE0 ? 2 : (a >= 0xF0 && a < 0xF5 ? 3 : -1));
                    if (more < 0)
                    {
                        code = 1;
                        break;
                    }
                }
            }
            go(0);
        }
        int32_t next() // -1: end
        {
            int a = byte();
            if (a < 0)
            {
                return -1;
            }
            if (code >= 2)
            {
                int b = byte();
                return b < 0 ? -1 : (code == 2 ? a | (b << 8) : (a << 8) | b);
            }
            if (a < 0x80)
            {
                return a;
            }
            if (code == 1)
            {
                if ((a >= 0x81 && a <= 0x9F) || (a >= 0xE0 && a <= 0xFC))
                {
                    int b = byte();
                    if (b < 0x40) // no second byte: the line may end here
                    {
                        return b < 0 ? -1 : b;
                    }
                    return sjis((uint16_t)((a << 8) | b));
                }
                return sjis((uint16_t)a);
            }
            int more = a >= 0xF0 ? 3 : (a >= 0xE0 ? 2 : 1);
            uint32_t c = a & (0x3F >> more);
            while (more-- > 0)
            {
                int b = byte();
                if (b < 0)
                {
                    return -1;
                }
                c = (c << 6) | (b & 0x3F);
            }
            return (int32_t)c;
        }
    };

    struct Loader
    {
        int low = 0, high = 0; // free part of the work area
        int first = 0;         // entries before it are the title
        int timed_words = 0;
        int32_t offset = 0;
        bool full = false, gap = false, credit = false;

        // the glyphs of a text at the end of the work area; 0: empty
        uint16_t add_text(const uint16_t *s, int n)
        {
            while (n > 0 && is_space(s[n - 1]))
            {
                n--;
            }
            while (n > 0 && is_space(s[0]))
            {
                s++;
                n--;
            }
            int bytes = 1;
            for (int i = 0; i < n; i++)
            {
                int g = letter_lookup(s[i]);
                bytes += g < 0 ? 0 : (g < 127 ? 1 : 2);
            }
            if (bytes == 1)
            {
                return 0;
            }
            if (high - bytes < low)
            {
                full = true;
                return 0;
            }
            high -= bytes;
            uint8_t *p = work + high;
            for (int i = 0; i < n; i++)
            {
                int g = letter_lookup(s[i]);
                if (g >= 0 && g < 127)
                {
                    *p++ = (uint8_t)(g + 1);
                }
                else if (g >= 0)
                {
                    *p++ = (uint8_t)(0x80 | (g >> 8));
                    *p++ = (uint8_t)g;
                }
            }
            *p = 0;
            return (uint16_t)high;
        }
        bool add_entry(uint32_t ms, uint16_t text, uint8_t flags)
        {
            if (low + (int)sizeof(Entry) > high)
            {
                full = true;
                return false;
            }
            en[sc->entries++] = Entry{ms, text, flags, 0};
            low += sizeof(Entry);
            return true;
        }
        void add_utf8(const std::string &s, uint8_t flags)
        {
            uint16_t u[96];
            int n = 0;
            for (size_t i = 0; i < s.size() && n < 96;)
            {
                uint8_t a = (uint8_t)s[i++];
                int more = a >= 0xF0 ? 3 : (a >= 0xE0 ? 2 : (a >= 0xC0 ? 1 : 0));
                uint32_t c = more ? (a & (0x3F >> more)) : a;
                while (more-- > 0 && i < s.size())
                {
                    c = (c << 6) | ((uint8_t)s[i++] & 0x3F);
                }
                u[n++] = (uint16_t)(c > 0xFFFF ? 0 : c);
            }
            uint16_t t = add_text(u, n);
            if (t)
            {
                add_entry(0, t, flags);
            }
        }

        static bool number(const uint16_t *s, int n, int &i, int most, int &value, int &digits)
        {
            value = digits = 0;
            while (i < n && s[i] >= '0' && s[i] <= '9' && digits < most)
            {
                value = value * 10 + (s[i++] - '0');
                digits++;
            }
            return digits > 0;
        }
        // [mm:ss], [mm:ss.xx] or [mm:ss:xx]; returns its length, 0: none
        static int stamp(const uint16_t *s, int n, char open, char close, uint32_t &ms)
        {
            int i = 1, m, sec, frac = 0, d;
            if (n < 6 || s[0] != (uint16_t)open || !number(s, n, i, 3, m, d) || i >= n || s[i++] != ':' || !number(s, n, i, 2, sec, d))
            {
                return 0;
            }
            if (i < n && (s[i] == '.' || s[i] == ':'))
            {
                i++;
                if (!number(s, n, i, 3, frac, d))
                {
                    return 0;
                }
                frac *= d == 1 ? 100 : (d == 2 ? 10 : 1);
            }
            if (i >= n || s[i] != (uint16_t)close)
            {
                return 0;
            }
            ms = (uint32_t)m * 60000u + (uint32_t)sec * 1000u + (uint32_t)frac;
            return i + 1;
        }
        // [name:value]
        bool header(const uint16_t *s, int n)
        {
            if (n < 4 || s[0] != '[' || s[n - 1] != ']')
            {
                return false;
            }
            char name[8] = {0};
            int i = 1;
            for (; i < n && s[i] != ':'; i++)
            {
                uint16_t c = s[i];
                if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '#'))
                {
                    return false;
                }
                if (i <= 7)
                {
                    name[i - 1] = (char)(c | 0x20);
                }
            }
            if (i == 1 || i >= n)
            {
                return false;
            }
            i++;
            if (strcmp(name, "offset") == 0)
            {
                while (i < n && is_space(s[i]))
                {
                    i++;
                }
                bool minus = i < n && s[i] == '-';
                i += (i < n && (s[i] == '-' || s[i] == '+')) ? 1 : 0;
                int v, d;
                if (number(s, n, i, 6, v, d))
                {
                    offset = minus ? -v : v;
                }
            }
            else if (strcmp(name, "re") == 0 && n - i >= 6)
            {
                credit = s[i] == 'L' && s[i + 1] == 'R' && s[i + 2] == 'C' && s[i + 3] == 'L' && s[i + 4] == 'I' && s[i + 5] == 'B';
            }
            return true;
        }
        void line(uint16_t *s, int n)
        {
            while (n > 0 && is_space(s[n - 1]))
            {
                n--;
            }
            while (n > 0 && is_space(s[0]))
            {
                s++;
                n--;
            }
            if (header(s, n))
            {
                return;
            }
            const uint16_t *stamps = s;
            const int whole = n;
            int len, times = 0;
            uint32_t ms;
            while ((len = stamp(s, n, '[', ']', ms)) > 0)
            {
                times++;
                s += len;
                n -= len;
                while (n > 0 && is_space(s[0]))
                {
                    s++;
                    n--;
                }
            }
            // the times of single words are not used
            int k = 0;
            for (int i = 0; i < n;)
            {
                uint32_t none;
                len = stamp(s + i, n - i, '<', '>', none);
                if (len > 0)
                {
                    i += len;
                }
                else
                {
                    s[k++] = s[i++];
                }
            }
            n = k;
            if (times == 0)
            {
                if (timed_words)
                {
                    return;
                }
                uint16_t t = add_text(s, n);
                if (t)
                {
                    add_entry(0, t, gap ? f_gap : 0);
                }
                gap = !t;
                return;
            }
            uint16_t t = add_text(s, n);
            if (t == 0 && full)
            {
                return;
            }
            if (t && !timed_words++)
            {
                // what came without a time is no part of the lyrics
                int w = first;
                for (int i = first; i < sc->entries; i++)
                {
                    if (en[i].flags & f_time)
                    {
                        en[w++] = en[i];
                    }
                }
                low -= (sc->entries - w) * (int)sizeof(Entry);
                sc->entries = w;
            }
            const uint16_t *p = stamps;
            int left = whole;
            while ((len = stamp(p, left, '[', ']', ms)) > 0)
            {
                add_entry(ms, t, f_time);
                p += len;
                left -= len;
                while (left > 0 && is_space(p[0]))
                {
                    p++;
                    left--;
                }
            }
        }
        // timed: in order, texts of one time together, short pauses left out
        void arrange()
        {
            const int n = sc->entries;
            for (int i = first; i < n; i++)
            {
                int64_t ms = (int64_t)en[i].ms - offset;
                Entry e = en[i];
                e.ms = ms < 0 ? 0 : (uint32_t)ms;
                int k = i;
                for (; k > first && en[k - 1].ms > e.ms; k--)
                {
                    en[k] = en[k - 1];
                }
                en[k] = e;
            }
            int w = first;
            for (int i = first; i < n;)
            {
                int end = i, words = 0;
                for (; end < n && en[end].ms == en[i].ms; end++)
                {
                    words += en[end].text ? 1 : 0;
                }
                if (words)
                {
                    bool more = false;
                    for (int k = i; k < end; k++)
                    {
                        if (en[k].text)
                        {
                            en[w] = en[k];
                            en[w++].flags = (uint8_t)(f_time | (more ? f_cont : 0));
                            more = true;
                        }
                    }
                }
                else if (end < n && en[end].ms - en[i].ms >= pause_ms)
                {
                    en[w++] = en[i];
                }
                i = end;
            }
            low -= (n - w) * (int)sizeof(Entry);
            sc->entries = w;
        }
    };

    LyricsKind lyrics_load(void *area, int area_size, lyrics_read_fn read, void *ctx, lyrics_sjis_fn sjis,
                           const std::string &title, const std::string &artist, int size)
    {
        lyrics_forget();
        if (area_size < (int)sizeof(Scene) + 512)
        {
            return lyrics_none;
        }
        area_size = area_size > 65535 ? 65535 : area_size;
        work = (uint8_t *)area;
        sc = new (area) Scene();
        en = (Entry *)(work + sizeof(Scene));
        static const uint8_t sizes[lyrics_sizes] = {16, 20, 24};
        sc->base = sizes[(size >= 0 && size < lyrics_sizes) ? size : 1];

        Loader l;
        l.low = sizeof(Scene);
        l.high = area_size;
        // the credit has its place even if the lyrics are too long
        static const uint16_t credit[] = {0x6B4C, 0x8A5E, 0x3000, 'L', 'R', 'C', 'L', 'I', 'B'};
        const uint16_t credit_text = l.add_text(credit, 9);
        l.high -= sizeof(Entry);
        l.add_utf8(title, f_title);
        l.add_utf8(artist, (uint8_t)(f_title | (sc->entries ? f_cont : 0)));
        l.first = sc->entries;
        l.gap = true;

        Reader r;
        r.fn = read;
        r.ctx = ctx;
        r.sjis = sjis;
        r.find_code();
        uint16_t text[320];
        int n = 0;
        while (!l.full)
        {
            int32_t c = r.next();
            if (c == '\n' || c == '\r' || c < 0)
            {
                if (n > 0 || c != '\r')
                {
                    l.line(text, n);
                }
                n = 0;
                if (c < 0)
                {
                    break;
                }
                if (c == '\r') // CR LF is one end
                {
                    text[0] = 0;
                    c = r.next();
                    if (c < 0)
                    {
                        break;
                    }
                    if (c != '\n')
                    {
                        text[n++] = (uint16_t)c;
                    }
                }
            }
            else if (n < 320 && c > 0 && c <= 0xFFFF)
            {
                text[n++] = (uint16_t)c;
            }
        }
        if (l.timed_words)
        {
            l.arrange();
        }
        else
        {
            int w = l.first;
            for (int i = l.first; i < sc->entries; i++)
            {
                if (!(en[i].flags & f_time))
                {
                    en[w++] = en[i];
                }
            }
            sc->entries = w;
        }
        if (sc->entries == l.first)
        {
            lyrics_forget();
            return lyrics_none;
        }
        sc->kind = l.timed_words ? lyrics_timed : lyrics_plain;
        if (l.credit && credit_text)
        {
            en[sc->entries++] = Entry{0xFFFFFFFFu, credit_text, f_credit, 0};
        }
        Row rows[max_rows];
        for (int e = 0; e < sc->entries; e = next_group(e))
        {
            int count = group_rows(e, rows);
            float h = rows_height(rows, count, group_size(en[e]));
            en[e].height = (uint8_t)(h > 255 ? 255 : h + 0.5f);
        }
        uint32_t seed = 2166136261u;
        for (char c : title + artist)
        {
            seed = (seed ^ (uint8_t)c) * 16777619u;
        }
        sc->seed = seed;
        sc->rng = seed | 1;
        sc->hue = -1.0f;
        sc->cur = -1;
        sc->dirty = true;
        return (LyricsKind)sc->kind;
    }

    void lyrics_forget()
    {
        work = nullptr;
        sc = nullptr;
        en = nullptr;
    }

    LyricsKind lyrics_kind()
    {
        return sc ? (LyricsKind)sc->kind : lyrics_none;
    }

    void lyrics_redraw()
    {
        if (sc)
        {
            sc->dirty = true;
        }
    }

    // ---- small helpers -----------------------------------------------------------
    static float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }
    static float ease(float v)
    {
        v = clamp01(v);
        return v * v * v * (v * (6 * v - 15) + 10);
    }
    static float smooth(float a, float b, float v)
    {
        v = clamp01((v - a) / (b - a));
        return v * v * (3 - 2 * v);
    }
    static float follow(float now, float wanted, float step, float tau)
    {
        return now + (wanted - now) * (1 - expf(-step / tau));
    }
    static uint32_t rnd()
    {
        uint32_t &r = sc->rng;
        r ^= r << 13;
        r ^= r >> 17;
        r ^= r << 5;
        return r;
    }
    static float rnd1() { return (float)(rnd() & 0xFFFF) / 65536.0f; }

    // hue 0..255 -> r, g, b 0..255; pale 0..256: how much white
    static void rainbow(int hue, int pale, uint8_t *o)
    {
        for (int i = 0; i < 3; i++)
        {
            int h = (hue + (i == 0 ? 0 : (i == 1 ? 171 : 85))) & 255;
            int k = (h * 6 - 768);
            k = (k < 0 ? -k : k) - 256;
            k = k < 0 ? 0 : (k > 256 ? 256 : k);
            k = (k * k * (768 - 2 * k)) >> 16;
            k = k + (((256 - k) * pale) >> 8);
            o[i] = (uint8_t)(k > 255 ? 255 : k);
        }
    }

    static inline void add_px(Canvas &c, int x, int y, const uint8_t *rgb, int level) // 0..256
    {
        if (level <= 0 || x < c.cx0 || x >= c.cx1 || y < c.cy0 || y >= c.cy1)
        {
            return;
        }
        uint16_t &p = c.buf[(y - c.y) * c.w + (x - c.x)];
        int r = (p >> 11) + ((rgb[0] * level + 1024) >> 11);
        int g = ((p >> 5) & 63) + ((rgb[1] * level + 512) >> 10);
        int b = (p & 31) + ((rgb[2] * level + 1024) >> 11);
        p = (uint16_t)(((r > 31 ? 31 : r) << 11) | ((g > 63 ? 63 : g) << 5) | (b > 31 ? 31 : b));
    }

    // ---- one letter --------------------------------------------------------------
    // coverage 0..255 of a letter with room around it for blur and glow
    static const int cover_n = 44;
    struct Cover
    {
        int x, y, w, h;
        uint8_t a[cover_n * cover_n];
    };

    // left edge x, base line y; zoom: size / 20
    static bool render(Cover &o, int index, float x, float y, float zoom, int margin)
    {
        const uint8_t *g = lyrics_font_data + lyrics_font_at[index];
        uint8_t src[30 * 30];
        int w, h, xo, yo;
        if (g[0] == 255) // from the other font: 16 px
        {
            w = shinonome16_wide(index) ? 16 : 8;
            h = 16;
            xo = 0;
            yo = -14;
            zoom *= 20.0f / 16.0f;
            memset(src, 0, (size_t)(w + 2) * (h + 2));
            const unsigned char *bm = shinonome16_bitmap(index);
            for (int j = 0; j < h; j++)
            {
                for (int i = 0; i < w; i++)
                {
                    src[(j + 1) * (w + 2) + i + 1] = (bm[j * 2 + i / 8] >> (7 - (i & 7))) & 1 ? 255 : 0;
                }
            }
        }
        else
        {
            w = g[0];
            h = g[1];
            xo = (int8_t)g[2];
            yo = (int8_t)g[3];
            if (w == 0 || w > 28 || h > 28)
            {
                return false;
            }
            memset(src, 0, (size_t)(w + 2) * (h + 2));
            const uint8_t *d = g + 5;
            int k = 0;
            for (int j = 0; j < h; j++)
            {
                uint8_t *s = src + (j + 1) * (w + 2) + 1;
                for (int i = 0; i < w; i++, k++)
                {
                    s[i] = (uint8_t)(((d[k >> 2] >> (6 - 2 * (k & 3))) & 3) * 85);
                }
            }
        }
        if (zoom == 1.0f && margin == 0 && x == floorf(x) && y == floorf(y)) // as it is
        {
            o.x = (int)x + xo;
            o.y = (int)y + yo;
            o.w = w;
            o.h = h;
            for (int j = 0; j < h; j++)
            {
                memcpy(o.a + j * w, src + (j + 1) * (w + 2) + 1, (size_t)w);
            }
            return true;
        }
        const float left = x + xo * zoom, top = y + yo * zoom;
        const int x0 = (int)floorf(left - 0.5f), y0 = (int)floorf(top - 0.5f);
        int iw = (int)ceilf(left + w * zoom + 0.5f) - x0, ih = (int)ceilf(top + h * zoom + 0.5f) - y0;
        margin = margin * 2 + iw > cover_n ? (cover_n - iw) / 2 : margin;
        margin = margin * 2 + ih > cover_n ? (cover_n - ih) / 2 : margin;
        if (margin < 0)
        {
            return false;
        }
        o.x = x0 - margin;
        o.y = y0 - margin;
        o.w = iw + 2 * margin;
        o.h = ih + 2 * margin;
        memset(o.a, 0, (size_t)o.w * o.h);
        const int step = (int)(65536.0f / zoom + 0.5f);
        // places in the padded picture, 16.16
        const int u0 = (int)(((x0 + 0.5f - left) / zoom + 0.5f) * 65536.0f);
        int v = (int)(((y0 + 0.5f - top) / zoom + 0.5f) * 65536.0f);
        const int sw = w + 2, um = (w + 1) << 16, vm = (h + 1) << 16;
        for (int j = 0; j < ih; j++, v += step)
        {
            if (v < 0 || v >= vm)
            {
                continue;
            }
            const uint8_t *s = src + (v >> 16) * sw;
            const int fv = (v >> 8) & 255;
            uint8_t *d = o.a + (j + margin) * o.w + margin;
            int u = u0;
            for (int i = 0; i < iw; i++, u += step)
            {
                if (u < 0 || u >= um)
                {
                    continue;
                }
                const uint8_t *q = s + (u >> 16);
                const int fu = (u >> 8) & 255;
                const int t = q[0] * (256 - fu) + q[1] * fu, b = q[sw] * (256 - fu) + q[sw + 1] * fu;
                d[i] = (uint8_t)((t * (256 - fv) + b * fv) >> 16);
            }
        }
        return true;
    }

    // [a, 1 - 2a, a] in both directions; a in 1/256
    static void soften(uint8_t *a, int w, int h, int k)
    {
        const int m = 256 - 2 * k;
        for (int y = 0; y < h; y++)
        {
            uint8_t *p = a + y * w;
            int before = 0;
            for (int x = 0; x < w; x++)
            {
                int now = p[x];
                p[x] = (uint8_t)(((before + (x + 1 < w ? p[x + 1] : 0)) * k + now * m) >> 8);
                before = now;
            }
        }
        for (int x = 0; x < w; x++)
        {
            uint8_t *p = a + x;
            int before = 0;
            for (int y = 0; y < h; y++, p += w)
            {
                int now = *p;
                *p = (uint8_t)(((before + (y + 1 < h ? p[w] : 0)) * k + now * m) >> 8);
                before = now;
            }
        }
    }

    static void draw_cover(Canvas &c, const Cover &o, int level) // white; 0..256
    {
        const int y0 = o.y < c.cy0 ? c.cy0 : o.y, y1 = o.y + o.h > c.cy1 ? c.cy1 : o.y + o.h;
        const int x0 = o.x < c.cx0 ? c.cx0 : o.x, x1 = o.x + o.w > c.cx1 ? c.cx1 : o.x + o.w;
        const uint16_t bg = col::bg;
        const int dark = (bg >> 5) & 63; // of the background, 0 .. 63
        for (int y = y0; y < y1; y++)
        {
            const uint8_t *s = o.a + (y - o.y) * o.w - o.x;
            uint16_t *d = c.buf + (y - c.y) * c.w - c.x;
            for (int x = x0; x < x1; x++)
            {
                if (s[x] == 0)
                {
                    continue;
                }
                const int a = ((s[x] + 1) * level) >> 8;
                if (d[x] == bg)
                {
                    // a pure grey: faint letters would look green otherwise
                    const int v = (dark * 4 * (256 - a) + 255 * a) >> 11;
                    d[x] = v > (bg & 31) ? (uint16_t)((v << 11) | (v << 6) | (v >> 4 << 5) | v) : bg;
                }
                else
                {
                    d[x] = blend(d[x], 0xFFFF, a);
                }
            }
        }
    }

    // the letter with its colours apart, as through a prism; split in 1/256 px
    static void draw_split(Canvas &c, const Cover &o, int level, int split)
    {
        const int y0 = o.y < c.cy0 ? c.cy0 : o.y, y1 = o.y + o.h > c.cy1 ? c.cy1 : o.y + o.h;
        const int x0 = o.x < c.cx0 ? c.cx0 : o.x, x1 = o.x + o.w > c.cx1 ? c.cx1 : o.x + o.w;
        split = split > 256 ? 256 : split;
        for (int y = y0; y < y1; y++)
        {
            const uint8_t *s = o.a + (y - o.y) * o.w;
            for (int x = x0; x < x1; x++)
            {
                const int i = x - o.x;
                const int l = i > 0 ? s[i - 1] : 0, m = s[i], r = i + 1 < o.w ? s[i + 1] : 0;
                if (!(l | m | r))
                {
                    continue;
                }
                const int ar = (((m * (256 - split) + r * split) >> 8) * level) >> 8; // red to the left
                const int ab = (((m * (256 - split) + l * split) >> 8) * level) >> 8;
                const int ag = (m * level) >> 8;
                uint16_t &p = c.buf[(y - c.y) * c.w + (x - c.x)];
                int pr = p >> 11, pg = (p >> 5) & 63, pb = p & 31;
                pr += ((31 - pr) * ar + 128) >> 8;
                pg += ((63 - pg) * ag + 128) >> 8;
                pb += ((31 - pb) * ab + 128) >> 8;
                p = (uint16_t)((pr << 11) | (pg << 5) | pb);
            }
        }
    }

    // all letters of a row out of focus, at half size: shadow and glow
    static const int halo_w = screen_w / 2 + 2, halo_h = 26, halo_room = 8;
    struct Halo
    {
        int x, y, w, h; // place on the screen (even) and size in points
        uint8_t a[halo_w * halo_h];
        uint8_t glow[halo_w];
        uint8_t hue[halo_w];

        // adds a letter: left edge and base line in 1/256 px, size in 1/256
        void add(int index, int left, int base, int zoom)
        {
            const uint8_t *g = lyrics_font_data + lyrics_font_at[index];
            if (g[0] == 255 || g[0] == 0)
            {
                return;
            }
            const uint8_t *d = g + 5;
            int k = 0;
            int v = base + (int8_t)g[3] * zoom + zoom / 2 - y * 256;
            for (int j = 0; j < g[1]; j++, v += zoom)
            {
                const int py = v >> 9;
                if (py < 0 || py >= h)
                {
                    k += g[0];
                    continue;
                }
                uint8_t *line = a + py * w;
                int u = left + (int8_t)g[2] * zoom + zoom / 2 - x * 256;
                for (int i = 0; i < g[0]; i++, k++, u += zoom)
                {
                    const int c = (d[k >> 2] >> (6 - 2 * (k & 3))) & 3;
                    const int px = u >> 9;
                    if (c && px >= 0 && px < w)
                    {
                        const int sum = line[px] + c * 21;
                        line[px] = (uint8_t)(sum > 255 ? 255 : sum);
                    }
                }
            }
        }
        void draw(Canvas &c, int shadow) // 0 .. 256
        {
            soften(a, w, h, 80);
            soften(a, w, h, 80);
            const uint32_t bg = (col::bg | ((uint32_t)col::bg << 16)) & 0x07E0F81Fu;
            const int y1 = y + 2 * h > c.cy1 ? c.cy1 : y + 2 * h;
            const int xe = 2 * w - 1 + x > c.cx1 ? c.cx1 - x : 2 * w - 1;
            for (int py = y < c.cy0 ? c.cy0 : y; py < y1; py++)
            {
                const int j = (py - y) >> 1;
                const uint8_t *s = a + j * w;
                const uint8_t *t = (((py - y) & 1) && j + 1 < h) ? s + w : s;
                uint16_t *d = c.buf + (py - c.y) * c.w + (x - c.x);
                for (int i = 0; i < xe; i++)
                {
                    const int k = i >> 1;
                    const int v = (i & 1) ? (s[k] + s[k + 1] + t[k] + t[k + 1]) >> 2 : (s[k] + t[k]) >> 1;
                    if (v < 4 || x + i < c.cx0)
                    {
                        continue;
                    }
                    int keep = 32 - ((v * shadow) >> 12); // of 32
                    keep = keep < 5 ? 5 : keep;
                    uint32_t q = (d[i] | ((uint32_t)d[i] << 16)) & 0x07E0F81Fu;
                    q = ((q * keep + bg * (32 - keep)) >> 5) & 0x07E0F81Fu;
                    d[i] = (uint16_t)(q | (q >> 16));
                    const int light = (v * glow[k]) >> 8;
                    if (light > 6)
                    {
                        add_px(c, x + i, py, color[hue[k] >> 3], light);
                    }
                }
            }
        }
        uint8_t color[32][3];
    };

    // ---- the light behind the sung line ------------------------------------------
    // curve, lean, wave, waves, span, along, second, apart, colour, sharp, middle
    // (see Prism.kt of the Windows version)
    static const int shape_count = 21;
    static const float shapes[shape_count][11] = {
        {0, 0, 0, 3, 0.8f, 0, 0, 0, 0.9f, 1, 0},
        {15, 0, 0, 3, 0.8f, 0, 0, 0, 0.9f, 1, 0},
        {8, 9, 0, 3, 0.8f, 0.25f, 0, 0, 0.9f, 1, 0},
        {0, 14, 0, 3, 0.6f, 0, 0, 0, 0.9f, 1, 0},
        {0, 0, 9, 4, 0.8f, 0, 0, 0, 0.9f, 1, 0},
        {0, 0, 6, 8, 0.55f, 0.35f, 0, 0, 0.9f, 1, 0},
        {9, 0, 5, 6, 0.8f, 0, 0, 0, 0.8f, 1, 0},
        {0, 0, 0, 3, 0.16f, 0.9f, 0, 0, 0.9f, 1, 0},
        {11, 0, 0, 3, 0.22f, 0.65f, 0, 0, 0.9f, 1, 0},
        {0, 0, 8, 3, 0.2f, 1.2f, 0, 0, 0.9f, 0.8f, 0},
        {0, 0, 0, 3, 0.5f, 0, 0.75f, 13, 0.9f, 1, 0},
        {6, 6, 0, 3, 0.45f, 0.3f, 0.8f, -15, 0.9f, 1, 0},
        {0, 0, 11, 5, 0.5f, 0, 0.9f, 4, 0.9f, 1, 0},
        {0, 0, 0, 3, 0.24f, 0, 0, 0, 0.9f, 1, 0},
        {13, 0, 0, 3, 0.3f, 0, 0, 0, 0.95f, 1, 0},
        {0, 0, 0, 3, 1, 0.4f, 0, 0, 0.55f, 1, 0},
        {0, 0, 7, 4, 0.7f, -0.5f, 0, 0, 0.6f, 1, 0},
        {5, 0, 0, 3, 1.5f, 0, 0, 0, 0.9f, 1, 0},
        {4, 0, 0, 3, 0.9f, 0, 0, 0, 0.9f, 2, 0},
        {0, 7, 0, 3, 0.8f, 0.4f, 0, 0, 0.9f, 1, 0.35f},
        {10, 0, 0, 3, 0.4f, 0, 0.5f, 11, 0.9f, 1, -0.3f},
    };

    static void shape_of(int line, float *o)
    {
        // never the same twice in a row; seen from the other side it is another one
        const uint32_t h = (sc->seed ^ (uint32_t)line * 0x9E3779B1u) * 0x85EBCA6Bu;
        memcpy(o, shapes[(sc->seed % shape_count + (uint32_t)line * 8) % shape_count], sizeof(shapes[0]));
        if (h & 0x10000000u)
        {
            o[0] = -o[0];
            o[1] = -o[1];
            o[2] = -o[2];
        }
        if (h & 0x20000000u)
        {
            o[5] = -o[5];
            o[10] = -o[10];
        }
    }

    static float hue_of(int line) // 0..1
    {
        float h = (float)(sc->seed >> 8 & 0xFFFF) / 65536.0f + line * (47.0f / 360.0f);
        return h - floorf(h);
    }

    static const int node_step = 8, nodes = screen_w / node_step + 1;
    struct Strand
    {
        int16_t bend[nodes], thick[nodes]; // 1/16 px
        int16_t amp[nodes];                // 0 .. 333
        int16_t hue[nodes];                // 1/256 turn, 1/16
    };
    struct Light
    {
        bool on, two;
        int y16, y0, y1;
        int span; // 1/256 turn, 1/16 from the middle to the edge
        int16_t dark[nodes], thread[nodes];
        Strand s[2];
        uint8_t profile[65];
        uint8_t color[256][3];
    };

    static void light_step(float half_text, float half_tall, float wanted_y, float level, float step, bool quick)
    {
        Scene &s = *sc;
        const float near = 1 - expf(-step * 2.6f);
        float wanted[11];
        shape_of(s.cur, wanted);
        float hue = hue_of(s.cur) + s.time * (12.0f / 360.0f);
        if (s.hue < 0) // the first one
        {
            memcpy(s.shape, wanted, sizeof(wanted));
            s.hue = hue - floorf(hue);
            s.light_y = wanted_y;
            s.light_half = half_text;
            s.light_tall = half_tall;
        }
        for (int i = 0; i < 11; i++)
        {
            s.shape[i] += (wanted[i] - s.shape[i]) * near;
        }
        float turn = hue - s.hue + 0.5f; // the short way round the circle of colours
        s.hue += (turn - floorf(turn) - 0.5f) * near;
        s.hue -= floorf(s.hue);
        s.light_y = follow(s.light_y, wanted_y, step, quick ? 1 / 14.0f : 1 / 5.0f);
        s.light_half = follow(s.light_half, half_text, step, 1 / 3.4f);
        s.light_tall = follow(s.light_tall, half_tall, step, 1 / 3.4f);
        s.light = follow(s.light, level, step, 1 / 3.2f);
    }

    static void light_prepare(Light &o)
    {
        const Scene &s = *sc;
        o.on = s.light > 0.01f;
        if (!o.on)
        {
            return;
        }
        const float *q = s.shape;
        const float curve = (q[0] + 2.5f * sinf(s.time * 0.53f)) * (1 + s.beat * 0.35f) * dp;
        const float lean = q[1] * dp, wave = q[2] * dp, apart = q[7] * dp, middle = q[10];
        const float phase = sinf(s.time * 0.31f) * 1.2f;
        const float tall = s.light_tall * (0.78f + 0.28f * s.loud + 0.12f * s.beat);
        float text = s.light_half / (screen_w / 2);
        text = text < 0.08f ? 0.08f : (text > 1 ? 1 : text);
        const float strength = (s.light > 1 ? 1 : s.light) * 256;
        const float second = q[6] < 0 ? 0 : q[6];
        o.two = second > 0.02f;
        o.y16 = (int)(s.light_y * 16);
        o.span = (int)(q[4] * 128 * 16);
        float lo = 0, hi = 0;
        for (int n = 0; n < nodes; n++)
        {
            const float x = n * node_step / (screen_w / 2.0f) - 1;
            const float t = (x - middle * text) / text, tt = t * t;
            const float calm = tt > 18 ? 0 : expf(-0.5f * tt);
            const float bend = (curve * (1 - 0.9f * tt) + lean * t + wave * sinf(t * q[3] + phase)) * calm;
            const float thick = tall * (0.16f + (tt > 12 ? 0 : 0.84f * expf(-0.85f * tt)));
            const float edge = 1 - x * x;
            const float amp = (tt > 16 ? 0 : expf(-0.62f * tt)) * edge * 1.3f * strength;
            const float along = q[5] * x / (0.35f + text);
            const float at = t < 0 ? -t : t;
            o.dark[n] = (int16_t)(133 * (1 - smooth(0.95f, 1.25f, at)));
            o.thread[n] = (int16_t)(0.40f * strength * edge * smooth(0.85f, 1.35f, at));
            for (int k = 0; k < 2; k++)
            {
                const float b = k ? apart - bend : bend;
                o.s[k].bend[n] = (int16_t)(b * 16);
                o.s[k].thick[n] = (int16_t)(thick * 16 < 16 ? 16 : thick * 16);
                o.s[k].amp[n] = (int16_t)(k ? amp * second : amp);
                float h = s.hue + along + (k ? 0.45f : 0.0f) + q[4] * 0.5f;
                h -= floorf(h * 0.5f) * 2; // 0 .. 2 turns; steps between nodes stay small
                o.s[k].hue[n] = (int16_t)(h * 4096);
                if (k == 0 || o.two)
                {
                    lo = b - thick < lo ? b - thick : lo;
                    hi = b + thick > hi ? b + thick : hi;
                }
            }
        }
        o.y0 = (int)floorf(s.light_y + lo) - 2;
        o.y1 = (int)ceilf(s.light_y + hi) + 2;
        const float sharp = q[9];
        for (int i = 0; i <= 64; i++)
        {
            const float a = i / 64.0f, in = 1 - a * a;
            // in ^ (1 + sharp), sharp from 0.8 to 2
            const float p2 = in * in, p3 = p2 * in;
            const float v = sharp < 1 ? p2 + (1 - sharp) * (in - p2) * 0.6f : p2 + (sharp - 1) * (p3 - p2);
            o.profile[i] = (uint8_t)(v * 255);
        }
        const int pale = (int)((1 - q[8]) * 256);
        for (int i = 0; i < 256; i++)
        {
            rainbow(i, pale, o.color[i]);
        }
    }

    // 255 * (1 - smoothstep(0.12, 0.72, i / 64)): darker behind the words
    static const uint8_t light_centre[64] = {255, 255, 255, 255, 255, 255, 255, 255, 254, 254, 252, 249, 246, 241, 236, 230, 224, 217, 209, 201, 193, 184, 175, 165, 155, 146, 136, 126, 116, 106, 96, 87, 77, 68, 59, 51, 43, 36, 29, 22, 17, 12, 8, 4, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};

    static void light_draw(Canvas &c, const Light &o)
    {
        if (!o.on)
        {
            return;
        }
        static const uint8_t bayer[4][4] = {{0, 4, 1, 5}, {6, 2, 7, 3}, {1, 5, 0, 4}, {7, 3, 6, 2}};
        const int ya = o.y0 > c.cy0 ? o.y0 : c.cy0, yb = o.y1 < c.cy1 ? o.y1 : c.cy1;
        if (ya >= yb)
        {
            return;
        }
        // worked out for every other point: it is smooth
        const int first = ya >> 1, rows = ((yb + 1) >> 1) - first;
        const int base_r = (col::bg >> 11) << 3, base_g = ((col::bg >> 5) & 63) << 2, base_b = (col::bg & 31) << 3;
        uint16_t sum[strip_pixels / screen_w / 2 + 2][3];
        for (int x = c.x; x < c.x + c.w; x += 2)
        {
            const int n = x / node_step, f = x % node_step;
            auto mix = [&](const int16_t *v) { return v[n] + (v[n + 1] - v[n]) * f / node_step; };
            memset(sum, 0, sizeof(sum[0]) * rows);
            const int dark = mix(o.dark);
            int lo = rows, hi = 0; // what is lit
            for (int k = 0; k < (o.two ? 2 : 1); k++)
            {
                const Strand &s = o.s[k];
                const int amp = mix(s.amp);
                if (amp < 3)
                {
                    continue;
                }
                const int thick = mix(s.thick), middle = o.y16 + mix(s.bend);
                // the next node may be a whole number of turns away
                int h0 = s.hue[n], h1 = s.hue[n + 1];
                h1 += h1 - h0 > 4096 ? -8192 : (h1 - h0 < -4096 ? 8192 : 0);
                const int hue = h0 + (h1 - h0) * f / node_step;
                int y0 = ((middle - thick) >> 5) - first, y1 = ((middle + thick) >> 5) + 1 - first;
                y0 = y0 < 0 ? 0 : y0;
                y1 = y1 > rows ? rows : y1;
                if (y0 >= y1)
                {
                    continue; // not in this strip
                }
                const int step = (4096 * 32) / thick; // across, 1/4096
                int a = ((y0 + first) * 32 + 16 - middle) * 4096 / thick;
                while (y0 < y1 && a <= -4096)
                {
                    y0++;
                    a += step;
                }
                lo = y0 < lo ? y0 : lo;
                uint16_t *d = sum[y0];
                for (; y0 < y1 && a < 4096; y0++, a += step, d += 3)
                {
                    const int i = (a < 0 ? -a : a) >> 6;
                    int level = (o.profile[i] * amp) >> 8;
                    level = (level * (256 - ((light_centre[i] * dark) >> 8))) >> 8;
                    const uint8_t *q = o.color[((hue + ((a * o.span) >> 12)) >> 4) & 255];
                    d[0] = (uint16_t)(d[0] + ((q[0] * level) >> 8));
                    d[1] = (uint16_t)(d[1] + ((q[1] * level) >> 8));
                    d[2] = (uint16_t)(d[2] + ((q[2] * level) >> 8));
                }
                hi = y0 > hi ? y0 : hi;
            }
            for (int xx = x; xx < x + 2; xx++)
            {
                for (int j = lo; j < hi; j++)
                {
                    const uint16_t *v = sum[j];
                    for (int y = (j + first) * 2, k = 0; k < 2; k++, y++)
                    {
                        if (y < ya || y >= yb)
                        {
                            continue;
                        }
                        const int e = bayer[y & 3][xx & 3];
                        const int r = (base_r + v[0] + e) >> 3, g = (base_g + v[1] + (e >> 1)) >> 2, b = (base_b + v[2] + e) >> 3;
                        c.buf[(y - c.y) * c.w + (xx - c.x)] =
                            (uint16_t)(((r > 31 ? 31 : r) << 11) | ((g > 63 ? 63 : g) << 5) | (b > 31 ? 31 : b));
                    }
                }
            }
            // the white thread where the colours cross
            const int thread = mix(o.thread);
            if (thread > 4)
            {
                static const uint8_t soft[3] = {110, 255, 110}, white[3] = {255, 255, 255};
                for (int i = 0; i < 3; i++)
                {
                    add_px(c, x, (o.y16 >> 4) - 1 + i, white, (thread * soft[i]) >> 8);
                    add_px(c, x + 1, (o.y16 >> 4) - 1 + i, white, (thread * soft[i]) >> 8);
                }
            }
        }
    }

    // ---- lines -------------------------------------------------------------------
    static const float centre_y = lyrics_y0 + (lyrics_y1 - lyrics_y0) * 0.44f;

    // every row of a line: its letter size and base line from the middle
    template <class F>
    static void each_row(const Slot &s, float size, F draw)
    {
        float top = -rows_height(s.row, s.rows, size) / 2;
        for (int i = 0; i < s.rows; i++)
        {
            const float z = s.row[i].small ? size * small_scale : size;
            draw(s.row[i], z, top + z * (row_pitch / 2 + 0.36f));
            top += z * row_pitch;
        }
    }

    static bool outside(const Canvas &c, float base, float size, float room)
    {
        return base + size * 0.35f + room < c.cy0 || base - size - room > c.cy1;
    }

    static void draw_pause(Canvas &c, const Slot &s, float y, float level, bool now)
    {
        const Entry &e = en[s.entry];
        const float whole = sc->end_ms - e.ms;
        const float done = now && whole > 0 ? clamp01((sc->shown_ms - e.ms) / whole) : 0;
        const float size = sc->base;
        for (int i = 0; i < 3; i++)
        {
            const float part = clamp01(done * 3 - i);
            const float breath = now ? 1 + 0.16f * sinf(sc->shown_ms * 0.0024f - i * 0.7f) : 0.8f;
            const uint16_t color = blend(col::bg, 0xFFFF, (int)(256 * level * (0.35f + 0.65f * part)));
            fill_circle8(c, (int)((screen_w / 2 + (i - 1) * size * 0.62f) * 8), (int)(y * 8), (int)(size * 0.14f * breath * 8), color);
        }
    }

    // a line that is over or still to come: the further away, the darker and
    // the less sharp
    static void draw_waiting(Canvas &c, const Slot &s, bool past)
    {
        const Entry &e = en[s.entry];
        const bool timed = sc->kind == lyrics_timed;
        const float y = centre_y + s.at;
        float distance = fabsf(s.at) / ((lyrics_y1 - lyrics_y0) * 0.5f);
        const float side = timed ? (past ? 0.36f : 0.56f) * (1 - 0.6f * clamp01(distance)) : 0.34f;
        const float level = side + (1 - side) * s.focus * ((e.flags & f_title) && timed ? 0.92f : 1.0f);
        if (s.rows == 0)
        {
            draw_pause(c, s, y, level, false);
            return;
        }
        const float scale = side_scale + (1 - side_scale) * s.focus;
        const float blur = timed ? clamp01((distance - 0.25f) * 1.3f) * (1 - s.focus) : 0;
        const int soft = (int)(blur * 85);
        const bool still = fabsf(s.speed) < 1.5f && !(s.focus > 0.01f && s.focus < 0.99f);
        each_row(s, group_size(e), [&](const Row &r, float size, float base) {
            float by = y + base * scale;
            if (outside(c, by, size * scale, 3))
            {
                return;
            }
            by = still ? floorf(by + 0.5f) : by;
            const float zoom = size * scale / lyrics_font_px;
            const int light = (int)(256 * (r.small ? level * 0.8f : level));
            float x = screen_w / 2 - r.width8 * zoom / 16;
            const uint8_t *p = work + r.text;
            Cover o;
            for (int i = 0; i < r.letters; i++)
            {
                const int g = next_letter(p);
                if (g < 0)
                {
                    break;
                }
                if (render(o, g, still ? floorf(x + 0.5f) : x, by, zoom, soft > 8 ? 2 : 0))
                {
                    if (soft > 8)
                    {
                        soften(o.a, o.w, o.h, soft);
                    }
                    draw_cover(c, o, light);
                }
                x += (letter_advance(g) + spacing8) * zoom / 8;
            }
        });
    }

    // how long the light takes to run over a line. The file only tells when it
    // begins, so this is what sounds likely
    static float reveal_part(const Slot &s)
    {
        const float ms = en[s.entry].ms;
        float whole = (sc->end_ms - ms) * 0.62f;
        const float letters = s.letters * 95.0f;
        whole = whole > letters ? letters : whole;
        whole = whole < 260 ? 260 : whole;
        return (sc->shown_ms - ms + lead_ms * 0.35f) / whole;
    }

    static void draw_sung(Canvas &c, const Slot &s)
    {
        const float y = centre_y + s.at;
        if (s.rows == 0)
        {
            draw_pause(c, s, y, 0.4f + 0.6f * s.focus, true);
            return;
        }
        const float focus = s.focus > 0.98f ? 1.0f : s.focus;
        const float scale = side_scale + (1 - side_scale) * focus;
        const float part = reveal_part(s) * (1 + lit_soft);
        const int hue = (int)(hue_of(s.entry) * 256);
        const float whole_size = group_size(en[s.entry]);
        // resting lights of the letters
        const int rest = (int)((0.10f + 0.34f * sc->loud * focus) * 230);
        const float each = 1.0f / s.letters;
        const bool still = focus == 1.0f && fabsf(s.speed) < 1.5f;

        Halo halo;
        for (int i = 0; i < 32; i++)
        {
            rainbow(i * 8, 115, halo.color[i]);
        }
        // first all the shadows and glows, then the letters over them
        for (int pass = 0; pass < 2; pass++)
        {
            int number = 0;
            each_row(s, whole_size, [&](const Row &r, float size, float base) {
                float by = y + base * scale;
                if (outside(c, by, size * scale, pass == 0 ? 10 : 3))
                {
                    number += r.letters;
                    return;
                }
                by = still ? floorf(by + 0.5f) : by;
                const float zoom = size * scale / lyrics_font_px;
                const int zoom8 = (int)(zoom * 256 + 0.5f), base8 = (int)(by * 256);
                int x8 = screen_w / 2 * 256 - r.width8 * zoom8 / 16;
                if (pass == 0)
                {
                    halo.x = ((x8 >> 8) - halo_room) & ~1;
                    halo.x = halo.x < 0 ? 0 : halo.x;
                    halo.w = ((r.width8 * zoom8 / 2048 + 2 * halo_room) >> 1) + 1;
                    halo.w = halo.x + 2 * halo.w > screen_w ? (screen_w - halo.x) / 2 + 1 : halo.w;
                    halo.w = halo.w > halo_w ? halo_w : halo.w;
                    halo.y = ((int)(by - size * scale * 0.9f) - halo_room) & ~1;
                    halo.h = ((int)(size * scale * 1.12f) + 2 * halo_room) / 2;
                    halo.h = halo.h > halo_h ? halo_h : halo.h;
                    memset(halo.a, 0, (size_t)halo.w * halo.h);
                    memset(halo.glow, 0, sizeof(halo.glow));
                    memset(halo.hue, 0, sizeof(halo.hue));
                }
                const uint8_t *p = work + r.text;
                int column = 0;
                for (int i = 0; i < r.letters; i++)
                {
                    const int g = next_letter(p);
                    if (g < 0)
                    {
                        break;
                    }
                    const float ahead = part - number * each;
                    const float lit = ahead >= lit_soft ? 1.0f : (ahead <= 0 ? 0.0f : ease(ahead / lit_soft));
                    const float moving = 4 * lit * (1 - lit);
                    const int wide = letter_advance(g) * zoom8 / 8; // 1/256 px
                    const int at8 = x8;
                    x8 += wide + spacing8 * zoom8 / 8;
                    if (pass == 0)
                    {
                        int glow = (int)(0.85f * 230 * moving) + (lit == 1.0f ? rest : (int)(lit * rest));
                        glow = glow > 230 ? 230 : glow;
                        halo.add(g, at8, base8, zoom8);
                        const int until = i + 1 == r.letters ? halo.w : (x8 - halo.x * 256) >> 9;
                        const uint8_t h = (uint8_t)(hue + number * 64 / s.letters);
                        for (; column < until && column < halo.w; column++)
                        {
                            halo.glow[column] = (uint8_t)glow;
                            halo.hue[column] = h;
                        }
                        number++;
                        continue;
                    }
                    number++;
                    float gx = at8 / 256.0f, gy = by, grown = zoom;
                    if (moving > 0.02f)
                    {
                        grown = zoom * (1 + 0.05f * moving);
                        gx -= wide * 0.025f * moving / 256;
                        gy -= size * scale * 0.10f * moving;
                    }
                    else if (still)
                    {
                        gx = (float)((at8 + 128) >> 8); // sharp
                    }
                    Cover o;
                    if (!render(o, g, gx, gy, grown, moving > 0.02f ? 1 : 0))
                    {
                        continue;
                    }
                    const int level = (int)(256 * (0.62f + 0.38f * lit) * (r.small ? 0.85f : 1.0f));
                    const int split = (int)(size * 0.045f * moving * 256);
                    if (split > 40)
                    {
                        draw_split(c, o, level, split);
                    }
                    else
                    {
                        draw_cover(c, o, level);
                    }
                }
                if (pass == 0)
                {
                    halo.draw(c, (int)(220 * focus));
                }
            });
        }
    }

    // ---- sparks --------------------------------------------------------------------
    static void spark_add(float x, float y, float size, float hue, float force)
    {
        for (Spark &s : sc->spark)
        {
            if (s.life == 0)
            {
                s.x = x;
                s.y = y;
                s.vx = (rnd1() - 0.5f) * size * 1.2f * force;
                s.vy = -(0.2f + rnd1()) * size * 0.9f * force;
                s.age = 0;
                s.life = (uint8_t)(55 + rnd1() * 80);
                s.hue = (uint8_t)((int)(hue * 256) & 255);
                s.big = (uint8_t)(rnd() & 1);
                return;
            }
        }
    }

    static void sparks_step(float step, float away)
    {
        const float dx = expf(-step * 0.9f), dy = expf(-step * 0.7f);
        for (Spark &s : sc->spark)
        {
            if (s.life == 0)
            {
                continue;
            }
            const int age = s.age + (int)(step * 50 + 0.5f);
            if (age >= s.life)
            {
                s.life = 0;
                continue;
            }
            s.age = (uint8_t)age;
            s.vx = (s.vx + sinf(sc->time * 1.7f + s.y * 0.05f) * step * 18) * dx;
            s.vy *= dy;
            s.x += s.vx * step;
            s.y += s.vy * step + away * 0.5f;
        }
    }

    static void sparks_draw(Canvas &c)
    {
        for (const Spark &s : sc->spark)
        {
            const int x = (int)(s.x * 4), y = (int)(s.y * 4);
            if (s.life == 0 || (y >> 2) < c.cy0 - 4 || (y >> 2) > c.cy1 + 4)
            {
                continue;
            }
            const int part = s.age * 256 / s.life;
            const int level = (part < 128 ? part * 2 : (256 - part) * 2) * (140 + (int)(sc->loud * 110)) >> 8;
            uint8_t rgb[3];
            rainbow(s.hue, 130, rgb);
            const int r = s.big ? 14 : 11; // glow, 1/4 px
            for (int j = (y - r) >> 2; j <= (y + r) >> 2; j++)
            {
                for (int i = (x - r) >> 2; i <= (x + r) >> 2; i++)
                {
                    const int ddx = i * 4 + 2 - x, ddy = j * 4 + 2 - y, d2 = ddx * ddx + ddy * ddy;
                    if (d2 < r * r)
                    {
                        const int core = d2 < 14 ? 230 : 0;
                        add_px(c, i, j, rgb, (level * (core + 60 * (r * r - d2) / (r * r))) >> 8);
                    }
                }
            }
        }
    }

    // ---- moving ----------------------------------------------------------------------
    static void fill_slot(Slot &s, int e)
    {
        s.entry = (int16_t)e;
        s.rows = (uint8_t)group_rows(e, s.row);
        int n = 0;
        for (int i = 0; i < s.rows; i++)
        {
            n += s.row[i].letters;
        }
        s.letters = (uint8_t)(n > 255 ? 255 : (n < 1 ? 1 : n));
        s.speed = s.focus = 0;
    }

    // the lines around `cur`, keeping those that are there already; shift: how
    // far the place looked at is below the middle of `cur`
    static void place_slots(int cur, float shift)
    {
        Scene &s = *sc;
        int list[slot_count];
        float rel[slot_count];
        for (int i = 0; i < slot_count; i++)
        {
            list[i] = -1;
        }
        int e = cur;
        float y = -shift;
        for (int i = slots_before; i < slot_count && e < s.entries; i++)
        {
            list[i] = e;
            rel[i] = y;
            const int n = next_group(e);
            if (n < s.entries)
            {
                y += step_to(e, n);
            }
            e = n;
        }
        e = cur;
        y = -shift;
        for (int i = slots_before - 1; i >= 0 && e > 0; i--)
        {
            const int p = previous_group(e);
            y -= step_to(p, e);
            list[i] = p;
            rel[i] = y;
            e = p;
        }
        if (cur != s.cur)
        {
            // how far the picture moves up; lines are in order, so moving them
            // in the right direction never overwrites one that is still needed
            int from = -1;
            for (int i = 0; i < slot_count; i++)
            {
                if (s.settled && s.slot[i].entry == cur)
                {
                    from = i;
                }
            }
            if (from < 0)
            {
                s.settled = false;
                for (Slot &o : s.slot)
                {
                    o.entry = -1;
                }
            }
            else if (from > slots_before)
            {
                const int by = from - slots_before;
                memmove(&s.slot[0], &s.slot[by], sizeof(Slot) * (slot_count - by));
                for (int i = slot_count - by; i < slot_count; i++)
                {
                    s.slot[i].entry = -1;
                }
            }
            else if (from < slots_before)
            {
                const int by = slots_before - from;
                memmove(&s.slot[by], &s.slot[0], sizeof(Slot) * (slot_count - by));
                for (int i = 0; i < by; i++)
                {
                    s.slot[i].entry = -1;
                }
            }
            s.cur = cur;
        }
        for (int i = 0; i < slot_count; i++)
        {
            Slot &o = s.slot[i];
            if (list[i] < 0)
            {
                o.entry = -1;
                continue;
            }
            const float wanted = rel[i];
            if (o.entry != list[i])
            {
                fill_slot(o, list[i]);
                // comes in together with its neighbour
                const Slot *near = i > 0 && s.slot[i - 1].entry >= 0 ? &s.slot[i - 1] : nullptr;
                o.at = wanted;
                if (s.settled && near)
                {
                    o.at += near->at - near->wanted;
                    o.speed = near->speed;
                }
            }
            o.wanted = wanted;
        }
    }

    static bool move_slots(float step)
    {
        Scene &s = *sc;
        const bool timed = s.kind == lyrics_timed;
        bool moving = false;
        for (int i = 0; i < slot_count; i++)
        {
            Slot &o = s.slot[i];
            if (o.entry < 0)
            {
                continue;
            }
            const float focus = timed ? (i == slots_before ? 1.0f : 0.0f)
                                      : ease(1 - fabsf(o.wanted) / (en[o.entry].height * 1.1f));
            if (!s.settled || !timed)
            {
                o.at = o.wanted;
                o.focus = focus;
                o.speed = 0;
                continue;
            }
            float k = step * 7;
            o.focus += (focus - o.focus) * (k > 1 ? 1 : k);
            // lines further below follow a little later, as if they hung on springs
            const int behind = i > slots_before ? i - slots_before : 0;
            const float stiff = 95.0f / (1 + 0.3f * behind);
            const float damp = 2 * 0.92f * sqrtf(stiff);
            for (float left = step; left > 0; left -= 0.01f)
            {
                const float part = left < 0.01f ? left : 0.01f;
                o.speed += ((o.wanted - o.at) * stiff - o.speed * damp) * part;
                o.at += o.speed * part;
            }
            moving = moving || fabsf(o.speed) > 1 || fabsf(o.wanted - o.at) > 0.5f || fabsf(focus - o.focus) > 0.01f;
        }
        s.settled = true;
        return moving;
    }

    static int timed_index(float ms)
    {
        int cur = 0;
        for (int e = 0; e < sc->entries; e = next_group(e))
        {
            if ((en[e].flags & f_credit) || en[e].ms - lead_ms > ms)
            {
                break;
            }
            cur = e;
        }
        return cur;
    }

    bool lyrics_frame(const LyricsPulse &p, uint32_t now_ms, int y1)
    {
        if (!sc)
        {
            return false;
        }
        Scene &s = *sc;
        const uint32_t dt = now_ms - s.last_frame;
        const bool first = s.last_frame == 0;
        const float step = first ? 0.0f : (dt > 100 ? 0.1f : dt * 0.001f);
        // the position is told in steps, which would make things jump
        const float told = p.elapsed_ms < 0 ? 0 : (float)p.elapsed_ms;
        const float expected = s.shown_ms + (p.playing ? (float)dt : 0.0f);
        const bool jumped = first || fabsf(told - expected) > 400;
        const float shown = jumped ? told : expected + (told - expected) * 0.12f;
        if (p.playing || (jumped && fabsf(told - s.shown_ms) > 1) || s.dirty)
        {
            s.moved_at = now_ms;
        }
        else if (now_ms - s.moved_at > 3000)
        {
            return false; // paused: the picture stands still
        }
        s.last_frame = now_ms ? now_ms : 1;
        s.shown_ms = shown;
        bool all = s.dirty || jumped || !(s.kind == lyrics_timed);
        s.dirty = false;
        s.time += step;
        s.loud = follow(s.loud, p.playing ? p.loudness / 256.0f : 0.0f, step, p.loudness / 256.0f > s.loud ? 0.07f : 0.5f);
        const float bass = p.playing ? p.bass / 256.0f : 0.0f;
        const bool drum = bass > s.usual_bass + 0.13f && s.beat < 0.3f;
        s.beat = drum ? 1.0f : s.beat * expf(-step / 0.22f);
        s.usual_bass = follow(s.usual_bass, bass, step, 0.35f);

        // where the music is
        const bool timed = s.kind == lyrics_timed;
        if (timed)
        {
            const int cur = timed_index(shown);
            all = all || cur != s.cur;
            const int n = next_group(cur);
            s.end_ms = (n < s.entries && !(en[n].flags & f_credit)) ? (float)en[n].ms : 1e9f;
            place_slots(cur, 0);
        }
        else
        {
            float whole = 0;
            int last = 0;
            for (int e = 0, n; (n = next_group(e)) < s.entries && !(en[n].flags & f_credit); e = n)
            {
                whole += step_to(e, n);
                last = n;
            }
            const float end = p.duration_ms > 0 ? p.duration_ms * 0.95f : 240000.0f;
            float at = whole * clamp01((shown - 1500) / ((end < 4000 ? 4000 : end) - 1500));
            int e = 0;
            while (e != last)
            {
                const int n = next_group(e);
                const float d = step_to(e, n);
                if (at < d * 0.5f)
                {
                    break;
                }
                at -= d;
                e = n;
            }
            place_slots(e, at);
        }
        all = move_slots(step) || all;

        // the light
        const Slot &cur = s.slot[slots_before];
        const Entry &ce = en[cur.entry];
        const bool quiet = cur.rows == 0 || ((ce.flags & f_title) && timed);
        const float size = group_size(ce);
        const float since = timed ? (shown - ce.ms + lead_ms) * 0.001f : 1.0f;
        const float level = (quiet ? 0.14f : 0.60f + 0.34f * expf(-(since < 0 ? 0 : since) * 0.6f)) *
                            (0.68f + 0.48f * s.loud + 0.18f * s.beat);
        float text = size * 3;
        for (int i = 0; i < cur.rows; i++)
        {
            const float w = cur.row[i].width8 * (cur.row[i].small ? size * small_scale : size) / 160 + size;
            text = w > text ? w : text;
        }
        const float room = size * 0.5f < 11 * dp ? size * 0.5f : 11 * dp;
        light_step(text / 2, ce.height * 0.45f + room, centre_y + cur.at, level, step, !timed);
        Light light;
        light_prepare(light);

        // sparks, from letters on their way into the light and with a drum
        sparks_step(step, cur.speed * step);
        if (timed && !quiet && s.loud > 0.02f)
        {
            const float part = reveal_part(cur) * (1 + lit_soft);
            int number = 0;
            each_row(cur, size, [&](const Row &r, float z, float base) {
                float x = screen_w / 2 - r.width8 * z / 320;
                const uint8_t *q = work + r.text;
                for (int i = 0; i < r.letters; i++)
                {
                    const int g = next_letter(q);
                    if (g < 0)
                    {
                        break;
                    }
                    const float place = (float)number++ / cur.letters;
                    const float at = (part - place) / lit_soft;
                    if (at > 0.4f && at < 0.6f && rnd1() < step * 9)
                    {
                        spark_add(x, centre_y + cur.at + base - z * 0.35f, z, hue_of(cur.entry) + place * 0.25f, 0.7f);
                    }
                    x += (letter_advance(g) + spacing8) * z / 160;
                }
            });
            if (drum)
            {
                for (int i = 0; i < 4; i++)
                {
                    spark_add(screen_w / 2 + text * 0.6f * (rnd1() * 2 - 1), centre_y + cur.at + ce.height * (rnd1() - 0.5f), size,
                              hue_of(cur.entry) + rnd1() * 0.45f, 1.0f);
                }
            }
        }

        // lines come out of the dark and go back into it
        const int fade_top = (lyrics_y1 - lyrics_y0) * 16 / 100, fade_low = (lyrics_y1 - lyrics_y0) * 20 / 100;
        // rows that change: around the sung line, the light and the sparks
        int from = (int)(centre_y + cur.at - ce.height * 0.5f) - 12, to = (int)(centre_y + cur.at + ce.height * 0.5f) + 12;
        if (light.on)
        {
            from = light.y0 < from ? light.y0 : from;
            to = light.y1 > to ? light.y1 : to;
        }
        for (const Spark &o : s.spark)
        {
            if (o.life)
            {
                from = (int)o.y - 5 < from ? (int)o.y - 5 : from;
                to = (int)o.y + 6 > to ? (int)o.y + 6 : to;
            }
        }
        from = from < lyrics_y0 ? lyrics_y0 : from;
        to = to > lyrics_y1 ? lyrics_y1 : to;
        int draw_from = lyrics_y0, draw_to = lyrics_y1;
        if (!all && !s.all_before)
        {
            draw_from = from < s.old_y0 ? from : s.old_y0;
            draw_to = to > s.old_y1 ? to : s.old_y1;
        }
        s.old_y0 = (int16_t)from;
        s.old_y1 = (int16_t)to;
        s.all_before = all;
        if (y1 < lyrics_y1)
        {
            s.all_before = true; // the rows below come back later
            draw_to = draw_to > y1 ? y1 : draw_to;
        }
        y1 = draw_to;
        const int rows = strip_pixels / screen_w;
        for (int y = draw_from; y < y1; y += rows)
        {
            Canvas c = begin(0, y, screen_w, (y1 - y) < rows ? (y1 - y) : rows, col::bg);
            light_draw(c, light);
            for (int i = 0; i < slot_count; i++)
            {
                const Slot &o = s.slot[i];
                if (o.entry < 0 || centre_y + o.at + en[o.entry].height * 0.5f + 4 < c.cy0 ||
                    centre_y + o.at - en[o.entry].height * 0.5f - 12 > c.cy1)
                {
                    if (i != slots_before)
                    {
                        continue;
                    }
                }
                if (o.entry < 0)
                {
                    continue;
                }
                if (timed && i == slots_before && !(en[o.entry].flags & f_title))
                {
                    draw_sung(c, o);
                }
                else
                {
                    draw_waiting(c, o, i < slots_before);
                }
            }
            sparks_draw(c);
            for (int j = 0; j < c.h; j++)
            {
                const int a = y + j - lyrics_y0, b = lyrics_y1 - 1 - (y + j);
                const int keep = a < fade_top ? a * 256 / fade_top : (b < fade_low ? b * 256 / fade_low : 256);
                if (keep < 256)
                {
                    uint16_t *d = c.buf + j * c.w;
                    for (int x = 0; x < c.w; x++)
                    {
                        if (d[x] != col::bg)
                        {
                            d[x] = blend(col::bg, d[x], keep);
                        }
                    }
                }
            }
            end(c);
        }
        return true;
    }
}
