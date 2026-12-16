// SPDX-License-Identifier: MIT
// Copyright (c) 2026 bunashimezy (@bushes0)
/*
 * Small immediate-mode drawing library for the 240x240 TFT.
 *
 * Everything is composed in a strip buffer (RGB565, native byte order) and
 * pushed to the display in one transfer, so nothing flickers and only the
 * changed parts of the screen are sent. Shapes are anti-aliased with 4x4
 * supersampling in integer arithmetic (the RP2040 has no FPU) and text is the
 * shinonome 16 px font scaled with area sampling, so it stays crisp at any
 * size (22 px = 1.4x is the default text size).
 *
 * The library has no dependency on the Pico SDK or TFT_eSPI: the display is
 * reached through a push callback. This lets the same code render the
 * screens on a PC for previews and tests.
 */
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ui
{
    constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b)
    {
        return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
    }

    // colour scheme of the current theme (set_theme)
    namespace col
    {
        extern uint16_t bg, panel, panel2, line;
        extern uint16_t text, text2, text3;
        extern uint16_t accent, accent_dim, accent_dark;
        extern uint16_t amber, red, blue, violet;
    }
    constexpr int theme_count = 10;
    void set_theme(int index);
    int current_theme();
    const char *theme_name(int index);
    uint16_t theme_accent(int index); // for a colour swatch

    constexpr int font_main = 19; // main text size (shinonome 16 px x 1.2)
    constexpr int screen_w = 240;
    constexpr int screen_h = 240;
    constexpr int strip_pixels = 240 * 44; // shared composition buffer

    typedef void (*push_fn)(int x, int y, int w, int h, const uint16_t *pixels);
    void set_push(push_fn fn);

    // A rectangle of the screen being composed. Coordinates passed to the
    // drawing functions are screen coordinates; drawing is clipped to the
    // canvas (and to the optional clip rectangle).
    struct Canvas
    {
        int x, y, w, h;
        uint16_t *buf;
        int cx0, cy0, cx1, cy1; // clip, exclusive
        void clip(int x0, int y0, int x1, int y1);
        void unclip();
    };

    Canvas begin(int x, int y, int w, int h, uint16_t background);
    void end(Canvas &c); // push to the display

    uint16_t blend(uint16_t dst, uint16_t src, int alpha); // alpha 0..256
    void blend_px(Canvas &c, int x, int y, uint16_t color, int alpha);
    void fill_rect(Canvas &c, int x, int y, int w, int h, uint16_t color);
    void fill_rrect(Canvas &c, int x, int y, int w, int h, int r, uint16_t color);
    void frame_rrect(Canvas &c, int x, int y, int w, int h, int r, int t, uint16_t color, uint16_t inside);
    void hline(Canvas &c, int x, int y, int w, uint16_t color);
    void vgradient(Canvas &c, int x, int y, int w, int h, uint16_t top, uint16_t bottom);
    // circle / ring, centre and radius in 1/8 pixel units
    void fill_circle8(Canvas &c, int cx8, int cy8, int r8, uint16_t color);

    // ---- text -------------------------------------------------------------
    struct Text
    {
        std::vector<uint16_t> glyph; // font index, bit 15 = full width
        int units = 0;               // width in half-width cells
        int wides = 0;               // full-width glyphs among them
        void set(const std::string &utf8);
        bool empty() const { return glyph.empty(); }
    };
    int text_width(const Text &t, int size);
    int str_width(const std::string &s, int size);
    // draws with the top of the 16 px cell at y; returns the x after the text
    int draw_text(Canvas &c, int x, int y, const Text &t, int size, uint16_t color);
    int draw_str(Canvas &c, int x, int y, const std::string &s, int size, uint16_t color);
    void draw_str_center(Canvas &c, int cx, int y, const std::string &s, int size, uint16_t color);
    void draw_str_right(Canvas &c, int right, int y, const std::string &s, int size, uint16_t color);

    // ---- icons ------------------------------------------------------------
    enum Icon
    {
        icon_play,
        icon_pause,
        icon_stop,
        icon_note,
        icon_folder,
        icon_file,
        icon_speaker,
        icon_mute,
        icon_repeat,
        icon_usb,
        icon_sliders,
        icon_gear,
        icon_disc,
        icon_person,
        icon_wave,
        icon_sun,
        icon_left,
        icon_right,
        icon_up,
        icon_image,
        icon_sd,
        icon_shuffle,
        icon_playlist,
        icon_lock,
    };
    // icon in an s x s box
    void icon(Canvas &c, Icon id, int x, int y, int s, uint16_t color);
    // battery outline w x h with fill level 0..100 (-1 = external power)
    // level -1: external power (a bolt); bolt (a colour): a bolt drawn over the level
    void battery(Canvas &c, int x, int y, int w, int h, int level, uint16_t color, uint16_t fill, uint16_t bolt = 0);

    // supersampled shape helper: inside(X, Y) gets the sample position in
    // 1/8 pixel units relative to (x, y)
    template <class F>
    void shade(Canvas &c, int x, int y, int w, int h, uint16_t color, F inside)
    {
        int x0 = x < c.cx0 ? c.cx0 : x;
        int y0 = y < c.cy0 ? c.cy0 : y;
        int x1 = (x + w) > c.cx1 ? c.cx1 : (x + w);
        int y1 = (y + h) > c.cy1 ? c.cy1 : (y + h);
        for (int py = y0; py < y1; py++)
        {
            int Y0 = (py - y) * 8 + 1;
            for (int px = x0; px < x1; px++)
            {
                int X0 = (px - x) * 8 + 1;
                int n = 0;
                for (int sy = 0; sy < 4; sy++)
                {
                    for (int sx = 0; sx < 4; sx++)
                    {
                        if (inside(X0 + sx * 2, Y0 + sy * 2))
                        {
                            n++;
                        }
                    }
                }
                if (n)
                {
                    blend_px(c, px, py, color, n * 16);
                }
            }
        }
    }
}
