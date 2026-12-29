// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Bunaudio (bunashimezy)
/*
 * Lyrics that move with the music, as in Bunaudio Player for Windows: the sung
 * line lights up letter by letter in the light of a prism, the lines before and
 * after it wait out of focus and follow as if they hung on springs, a pause is
 * shown as three lights. Lyrics without times pass evenly, like film credits.
 *
 * All data lives in a work area of the caller (the RP2040 has little RAM). The
 * library has no dependency on the Pico SDK or the file system.
 */
#pragma once

#include <cstdint>
#include <string>

namespace ui
{
    enum LyricsKind
    {
        lyrics_none,
        lyrics_timed,
        lyrics_plain,
    };

    // reads up to n bytes at pos, returns how many (less at the end)
    typedef int (*lyrics_read_fn)(void *ctx, uint32_t pos, uint8_t *buf, int n);
    // Shift_JIS (one or two bytes in a word) -> Unicode, 0 if there is none
    typedef uint16_t (*lyrics_sjis_fn)(uint16_t code);

    constexpr int lyrics_sizes = 3; // small, standard, large

    // LRC or plain text in UTF-8, UTF-16 (with a byte order mark) or
    // Shift_JIS. work: 4 byte aligned; what does not fit is left out.
    LyricsKind lyrics_load(void *work, int work_size, lyrics_read_fn read, void *ctx, lyrics_sjis_fn sjis,
                           const std::string &title, const std::string &artist, int size);
    // the work area is used for something else now
    void lyrics_forget();
    LyricsKind lyrics_kind();

    struct LyricsPulse
    {
        int elapsed_ms = 0, duration_ms = 0;
        bool playing = false;
        int loudness = 0; // 0 .. 256
        int bass = 0;     // 0 .. 256
    };
    // draws the rows y0 .. y1 (the picture itself is laid out for the whole
    // area lyrics_y0 .. lyrics_y1); false: nothing moved, nothing drawn
    constexpr int lyrics_y0 = 24, lyrics_y1 = 216;
    bool lyrics_frame(const LyricsPulse &p, uint32_t now_ms, int y1);
    void lyrics_redraw(); // the next frame is drawn in any case
}
