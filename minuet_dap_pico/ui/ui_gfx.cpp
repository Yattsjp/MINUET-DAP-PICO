// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Bunaudio (bunashimezy)
#include "ui_gfx.h"

#include "../bmp_shinonome16.h" // font lookup

namespace ui
{
    uint16_t blend(uint16_t dst, uint16_t src, int a);
    namespace col
    {
        uint16_t bg, panel, panel2, line;
        uint16_t text, text2, text3;
        uint16_t accent, accent_dim, accent_dark;
        uint16_t amber, red, blue, violet;
    }

    struct Theme
    {
        const char *name;
        uint8_t bg[3], panel[3], panel2[3], line[3];
        uint8_t text[3], text2[3], text3[3];
        uint8_t accent[3], accent2[3]; // accent2: second colour (amber in the default)
        uint8_t blue[3], violet[3];
    };

#define C(r, g, b) {r, g, b}
    static const Theme themes[theme_count] = {
        {"エメラルド", C(9, 11, 15), C(22, 27, 34), C(31, 38, 48), C(40, 48, 60), C(238, 241, 245), C(156, 166, 180), C(98, 108, 122),
         C(54, 216, 196), C(250, 176, 52), C(96, 156, 255), C(176, 132, 255)},
        {"オーシャン", C(8, 11, 20), C(18, 26, 42), C(27, 38, 60), C(38, 52, 78), C(236, 242, 250), C(150, 166, 190), C(92, 108, 134),
         C(72, 164, 255), C(120, 230, 255), C(96, 156, 255), C(150, 120, 255)},
        {"サンセット", C(14, 9, 10), C(32, 20, 22), C(46, 28, 30), C(62, 38, 40), C(250, 240, 236), C(190, 160, 150), C(128, 100, 94),
         C(255, 128, 64), C(255, 206, 84), C(255, 120, 140), C(220, 110, 200)},
        {"サクラ", C(14, 10, 13), C(32, 22, 30), C(46, 30, 42), C(62, 42, 56), C(250, 240, 246), C(196, 164, 184), C(132, 104, 122),
         C(255, 128, 180), C(255, 200, 220), C(170, 150, 255), C(210, 130, 255)},
        {"ラベンダー", C(11, 10, 17), C(24, 22, 38), C(34, 31, 54), C(48, 44, 72), C(242, 240, 250), C(168, 162, 196), C(110, 104, 140),
         C(170, 140, 255), C(255, 170, 230), C(120, 170, 255), C(210, 150, 255)},
        {"ライム", C(9, 13, 9), C(20, 30, 20), C(28, 42, 28), C(40, 58, 40), C(238, 248, 236), C(160, 184, 156), C(100, 124, 96),
         C(150, 230, 70), C(250, 220, 80), C(90, 200, 220), C(170, 220, 120)},
        {"ゴールド", C(10, 9, 6), C(26, 23, 16), C(38, 34, 22), C(54, 48, 30), C(248, 242, 226), C(188, 174, 140), C(126, 114, 88),
         C(240, 192, 80), C(255, 236, 170), C(230, 150, 70), C(200, 160, 110)},
        {"ルビー", C(13, 8, 9), C(30, 18, 20), C(44, 26, 28), C(62, 36, 40), C(250, 238, 238), C(196, 156, 158), C(132, 98, 100),
         C(240, 70, 90), C(255, 170, 90), C(255, 120, 140), C(200, 90, 170)},
        {"モノクロ", C(8, 8, 8), C(24, 24, 24), C(36, 36, 36), C(52, 52, 52), C(240, 240, 240), C(160, 160, 160), C(104, 104, 104),
         C(230, 230, 230), C(170, 170, 170), C(200, 200, 200), C(140, 140, 140)},
        {"ペーパー", C(240, 238, 232), C(226, 222, 212), C(212, 206, 194), C(196, 190, 178), C(30, 32, 36), C(84, 88, 96), C(130, 132, 136),
         C(0, 140, 128), C(214, 120, 20), C(40, 100, 210), C(120, 80, 200)},
    };
#undef C

    static int theme_index = -1;

    static uint16_t c565(const uint8_t *c)
    {
        return rgb(c[0], c[1], c[2]);
    }

    void set_theme(int index)
    {
        if (index < 0 || index >= theme_count)
        {
            index = 0;
        }
        theme_index = index;
        const Theme &t = themes[index];
        col::bg = c565(t.bg);
        col::panel = c565(t.panel);
        col::panel2 = c565(t.panel2);
        col::line = c565(t.line);
        col::text = c565(t.text);
        col::text2 = c565(t.text2);
        col::text3 = c565(t.text3);
        col::accent = c565(t.accent);
        col::amber = c565(t.accent2);
        col::blue = c565(t.blue);
        col::violet = c565(t.violet);
        col::red = rgb(242, 86, 86);
        // dark / very dark versions of the accent over the background
        col::accent_dim = blend(col::bg, col::accent, 80);
        col::accent_dark = blend(col::bg, col::accent, 36);
    }

    int current_theme()
    {
        return theme_index < 0 ? 0 : theme_index;
    }

    const char *theme_name(int index)
    {
        return themes[(index >= 0 && index < theme_count) ? index : 0].name;
    }

    uint16_t theme_accent(int index)
    {
        return c565(themes[(index >= 0 && index < theme_count) ? index : 0].accent);
    }

    static uint16_t strip[strip_pixels];
    static push_fn push_cb = nullptr;

    void set_push(push_fn fn)
    {
        push_cb = fn;
    }

    void Canvas::clip(int x0, int y0, int x1, int y1)
    {
        cx0 = x0 < x ? x : x0;
        cy0 = y0 < y ? y : y0;
        cx1 = x1 > (x + w) ? (x + w) : x1;
        cy1 = y1 > (y + h) ? (y + h) : y1;
    }

    void Canvas::unclip()
    {
        cx0 = x;
        cy0 = y;
        cx1 = x + w;
        cy1 = y + h;
    }

    Canvas begin(int x, int y, int w, int h, uint16_t background)
    {
        Canvas c;
        if (w * h > strip_pixels)
        {
            h = strip_pixels / w; // caller error: keep it safe
        }
        c.x = x;
        c.y = y;
        c.w = w;
        c.h = h;
        c.buf = strip;
        c.unclip();
        for (int i = 0; i < w * h; i++)
        {
            strip[i] = background;
        }
        return c;
    }

    void end(Canvas &c)
    {
        if (push_cb && c.w > 0 && c.h > 0)
        {
            push_cb(c.x, c.y, c.w, c.h, c.buf);
        }
    }

    uint16_t blend(uint16_t dst, uint16_t src, int a)
    {
        if (a >= 256)
        {
            return src;
        }
        if (a <= 0)
        {
            return dst;
        }
        int dr = dst >> 11, dg = (dst >> 5) & 63, db = dst & 31;
        int sr = src >> 11, sg = (src >> 5) & 63, sb = src & 31;
        dr += ((sr - dr) * a) >> 8;
        dg += ((sg - dg) * a) >> 8;
        db += ((sb - db) * a) >> 8;
        return (uint16_t)((dr << 11) | (dg << 5) | db);
    }

    void blend_px(Canvas &c, int x, int y, uint16_t color, int alpha)
    {
        if (x < c.cx0 || x >= c.cx1 || y < c.cy0 || y >= c.cy1)
        {
            return;
        }
        uint16_t &p = c.buf[(y - c.y) * c.w + (x - c.x)];
        p = blend(p, color, alpha);
    }

    void fill_rect(Canvas &c, int x, int y, int w, int h, uint16_t color)
    {
        int x0 = x < c.cx0 ? c.cx0 : x;
        int y0 = y < c.cy0 ? c.cy0 : y;
        int x1 = (x + w) > c.cx1 ? c.cx1 : (x + w);
        int y1 = (y + h) > c.cy1 ? c.cy1 : (y + h);
        for (int py = y0; py < y1; py++)
        {
            uint16_t *p = c.buf + (py - c.y) * c.w + (x0 - c.x);
            for (int px = x0; px < x1; px++)
            {
                *p++ = color;
            }
        }
    }

    void hline(Canvas &c, int x, int y, int w, uint16_t color)
    {
        fill_rect(c, x, y, w, 1, color);
    }

    void vgradient(Canvas &c, int x, int y, int w, int h, uint16_t top, uint16_t bottom)
    {
        for (int i = 0; i < h; i++)
        {
            fill_rect(c, x, y + i, w, 1, blend(top, bottom, h > 1 ? (i * 256) / (h - 1) : 0));
        }
    }

    static inline bool in_circle(int X, int Y, int cx, int cy, int r)
    {
        int dx = X - cx, dy = Y - cy;
        return dx * dx + dy * dy <= r * r;
    }

    void fill_rrect(Canvas &c, int x, int y, int w, int h, int r, uint16_t color)
    {
        if (r * 2 > w)
        {
            r = w / 2;
        }
        if (r * 2 > h)
        {
            r = h / 2;
        }
        if (r <= 0)
        {
            fill_rect(c, x, y, w, h, color);
            return;
        }
        fill_rect(c, x, y + r, w, h - 2 * r, color);
        fill_rect(c, x + r, y, w - 2 * r, r, color);
        fill_rect(c, x + r, y + h - r, w - 2 * r, r, color);
        int r8 = r * 8;
        shade(c, x, y, r, r, color, [r8](int X, int Y) { return in_circle(X, Y, r8, r8, r8); });
        shade(c, x + w - r, y, r, r, color, [r8](int X, int Y) { return in_circle(X, Y, 0, r8, r8); });
        shade(c, x, y + h - r, r, r, color, [r8](int X, int Y) { return in_circle(X, Y, r8, 0, r8); });
        shade(c, x + w - r, y + h - r, r, r, color, [r8](int X, int Y) { return in_circle(X, Y, 0, 0, r8); });
    }

    void frame_rrect(Canvas &c, int x, int y, int w, int h, int r, int t, uint16_t color, uint16_t inside)
    {
        fill_rrect(c, x, y, w, h, r, color);
        fill_rrect(c, x + t, y + t, w - 2 * t, h - 2 * t, r > t ? r - t : 0, inside);
    }

    void fill_circle8(Canvas &c, int cx8, int cy8, int r8, uint16_t color)
    {
        int x0 = (cx8 - r8) >> 3;
        int y0 = (cy8 - r8) >> 3;
        int x1 = (cx8 + r8 + 7) >> 3;
        int y1 = (cy8 + r8 + 7) >> 3;
        int ox = cx8 - x0 * 8, oy = cy8 - y0 * 8;
        shade(c, x0, y0, x1 - x0, y1 - y0, color, [=](int X, int Y) { return in_circle(X, Y, ox, oy, r8); });
    }

    // ---- text -----------------------------------------------------------------

    static uint32_t next_cp(const std::string &s, size_t &i)
    {
        const unsigned char *p = (const unsigned char *)s.data();
        size_t n = s.size();
        unsigned char c = p[i];
        if (c < 0x80)
        {
            i++;
            return c;
        }
        int len;
        uint32_t cp;
        if ((c & 0xE0) == 0xC0)
        {
            len = 2;
            cp = c & 0x1F;
        }
        else if ((c & 0xF0) == 0xE0)
        {
            len = 3;
            cp = c & 0x0F;
        }
        else if ((c & 0xF8) == 0xF0)
        {
            len = 4;
            cp = c & 0x07;
        }
        else
        {
            i++;
            return '?';
        }
        if (i + len > n)
        {
            i = n;
            return '?';
        }
        for (int k = 1; k < len; k++)
        {
            if ((p[i + k] & 0xC0) != 0x80)
            {
                i++;
                return '?';
            }
            cp = (cp << 6) | (p[i + k] & 0x3F);
        }
        i += len;
        return cp;
    }

    void Text::set(const std::string &utf8)
    {
        glyph.clear();
        units = 0;
        wides = 0;
        size_t i = 0;
        while (i < utf8.size())
        {
            uint32_t cp = next_cp(utf8, i);
            if (cp == '\r' || cp == '\n' || cp == '\t')
            {
                cp = ' ';
            }
            if (cp == 0x3000) // ideographic space
            {
                cp = ' ';
            }
            int idx = shinonome16_lookup(cp);
            if (idx < 0)
            {
                idx = shinonome16_lookup('?');
                if (idx < 0)
                {
                    continue;
                }
            }
            bool wide = shinonome16_wide(idx);
            glyph.push_back((uint16_t)(idx | (wide ? 0x8000 : 0)));
            units += wide ? 2 : 1;
            wides += wide ? 1 : 0;
        }
    }

    int text_width(const Text &t, int size)
    {
        // a half-width glyph is rounded up to whole pixels (odd sizes)
        return (t.units - 2 * t.wides) * ((size + 1) / 2) + t.wides * size;
    }

    int str_width(const std::string &s, int size)
    {
        Text t;
        t.set(s);
        return text_width(t, size);
    }

    // area sampling table: output pixel o of a `size` px cell covers source
    // pixels k with weight w (sum of weights = 16)
    struct Axis
    {
        uint8_t n[32];
        uint8_t k[32][3];
        uint8_t w[32][3];
        int size = 0;
    };

    static const Axis &axis_for(int size)
    {
        static Axis a;
        if (a.size == size)
        {
            return a;
        }
        a.size = size;
        for (int o = 0; o < size && o < 32; o++)
        {
            int lo = o * 16, hi = (o + 1) * 16; // in units of 1/size source px
            a.n[o] = 0;
            for (int k = lo / size; k < 16 && k * size < hi && a.n[o] < 3; k++)
            {
                int s0 = k * size, s1 = (k + 1) * size;
                int ov = (hi < s1 ? hi : s1) - (lo > s0 ? lo : s0);
                if (ov > 0)
                {
                    a.k[o][a.n[o]] = (uint8_t)k;
                    a.w[o][a.n[o]] = (uint8_t)ov; // out of 16 per axis
                    a.n[o]++;
                }
            }
        }
        return a;
    }

    int draw_text(Canvas &c, int x, int y, const Text &t, int size, uint16_t color)
    {
        if (size > 32)
        {
            size = 32;
        }
        const Axis &ax = axis_for(size);
        int half = (size + 1) / 2;
        int oy0 = c.cy0 - y, oy1 = c.cy1 - y;
        if (oy0 < 0)
        {
            oy0 = 0;
        }
        if (oy1 > size)
        {
            oy1 = size;
        }
        for (size_t g = 0; g < t.glyph.size(); g++)
        {
            bool wide = (t.glyph[g] & 0x8000) != 0;
            int gw = wide ? size : half;
            if (x >= c.cx1)
            {
                // still report the full width
                x += gw;
                continue;
            }
            if (x + gw <= c.cx0 || oy0 >= oy1)
            {
                x += gw;
                continue;
            }
            const unsigned char *bm = shinonome16_bitmap(t.glyph[g] & 0x7FFF);
            int ox0 = c.cx0 - x, ox1 = c.cx1 - x;
            if (ox0 < 0)
            {
                ox0 = 0;
            }
            if (ox1 > gw)
            {
                ox1 = gw;
            }
            for (int oy = oy0; oy < oy1; oy++)
            {
                // per source column: sum of row weights where the pixel is set
                uint16_t colw[16];
                for (int k = 0; k < 16; k++)
                {
                    colw[k] = 0;
                }
                bool any = false;
                for (int e = 0; e < ax.n[oy]; e++)
                {
                    int ky = ax.k[oy][e];
                    unsigned bits = ((unsigned)bm[2 * ky] << 8) | bm[2 * ky + 1];
                    if (!bits)
                    {
                        continue;
                    }
                    any = true;
                    int wy = ax.w[oy][e];
                    for (int k = 0; k < 16; k++)
                    {
                        if (bits & (0x8000u >> k))
                        {
                            colw[k] += wy;
                        }
                    }
                }
                if (!any)
                {
                    continue;
                }
                uint16_t *row = c.buf + (y + oy - c.y) * c.w + (x - c.x);
                for (int ox = ox0; ox < ox1; ox++)
                {
                    int acc = 0;
                    for (int e = 0; e < ax.n[ox]; e++)
                    {
                        acc += ax.w[ox][e] * colw[ax.k[ox][e]];
                    }
                    if (acc)
                    {
                        // acc is 0..256; lift the partially covered pixels a
                        // little so the strokes keep their weight
                        int a = (acc * 330) >> 8;
                        row[ox] = blend(row[ox], color, a > 256 ? 256 : a);
                    }
                }
            }
            x += gw;
        }
        return x;
    }

    int draw_str(Canvas &c, int x, int y, const std::string &s, int size, uint16_t color)
    {
        Text t;
        t.set(s);
        return draw_text(c, x, y, t, size, color);
    }

    void draw_str_center(Canvas &c, int cx, int y, const std::string &s, int size, uint16_t color)
    {
        Text t;
        t.set(s);
        draw_text(c, cx - text_width(t, size) / 2, y, t, size, color);
    }

    void draw_str_right(Canvas &c, int right, int y, const std::string &s, int size, uint16_t color)
    {
        Text t;
        t.set(s);
        draw_text(c, right - text_width(t, size), y, t, size, color);
    }

    // ---- icons -----------------------------------------------------------------
    // Icons are designed on a 128 x 128 grid. Sample positions arrive in
    // 1/8 px and are converted to the grid.

    static inline bool tri(int u, int v, int ax, int ay, int bx, int by, int cx, int cy)
    {
        int d1 = (u - bx) * (ay - by) - (ax - bx) * (v - by);
        int d2 = (u - cx) * (by - cy) - (bx - cx) * (v - cy);
        int d3 = (u - ax) * (cy - ay) - (cx - ax) * (v - ay);
        bool neg = (d1 < 0) || (d2 < 0) || (d3 < 0);
        bool pos = (d1 > 0) || (d2 > 0) || (d3 > 0);
        return !(neg && pos);
    }

    static inline bool rect(int u, int v, int x0, int y0, int x1, int y1)
    {
        return u >= x0 && u < x1 && v >= y0 && v < y1;
    }

    static inline bool rrect(int u, int v, int x0, int y0, int x1, int y1, int r)
    {
        if (!rect(u, v, x0, y0, x1, y1))
        {
            return false;
        }
        int cx = u < x0 + r ? x0 + r : (u > x1 - r ? x1 - r : u);
        int cy = v < y0 + r ? y0 + r : (v > y1 - r ? y1 - r : v);
        return in_circle(u, v, cx, cy, r);
    }

    // thick line segment, half width hw
    static inline bool seg(int u, int v, int ax, int ay, int bx, int by, int hw)
    {
        int dx = bx - ax, dy = by - ay;
        int px = u - ax, py = v - ay;
        int dot = px * dx + py * dy;
        int len2 = dx * dx + dy * dy;
        if (dot <= 0)
        {
            return px * px + py * py <= hw * hw;
        }
        if (dot >= len2)
        {
            int qx = u - bx, qy = v - by;
            return qx * qx + qy * qy <= hw * hw;
        }
        int64_t cr = (int64_t)px * dy - (int64_t)py * dx;
        return cr * cr <= (int64_t)hw * hw * len2;
    }

    static inline bool ring(int u, int v, int cx, int cy, int r0, int r1)
    {
        int dx = u - cx, dy = v - cy;
        int d = dx * dx + dy * dy;
        return d <= r1 * r1 && d >= r0 * r0;
    }

    static bool icon_inside(Icon id, int u, int v)
    {
        switch (id)
        {
        case icon_play:
            return tri(u, v, 34, 20, 34, 108, 110, 64);
        case icon_pause:
            return rrect(u, v, 28, 22, 54, 106, 6) || rrect(u, v, 74, 22, 100, 106, 6);
        case icon_stop:
            return rrect(u, v, 28, 28, 100, 100, 10);
        case icon_note:
            return in_circle(u, v, 42, 96, 22) || rect(u, v, 54, 18, 66, 96) ||
                   tri(u, v, 60, 18, 104, 40, 60, 54) || tri(u, v, 104, 40, 104, 62, 60, 54);
        case icon_folder:
            return rrect(u, v, 8, 22, 58, 46, 6) || rrect(u, v, 8, 34, 120, 106, 8);
        case icon_file:
        {
            if (!rrect(u, v, 24, 10, 104, 118, 8))
            {
                return false;
            }
            if (u > 72 && v < 42 && (u - 72) > (v - 10))
            {
                return false; // folded corner cut
            }
            return true;
        }
        case icon_speaker:
            return rect(u, v, 10, 46, 38, 82) || tri(u, v, 30, 46, 66, 16, 66, 112) || tri(u, v, 30, 46, 66, 112, 30, 82) ||
                   (u > 76 && ring(u, v, 66, 64, 20, 30)) || (u > 80 && ring(u, v, 66, 64, 40, 50));
        case icon_mute:
            return rect(u, v, 10, 46, 38, 82) || tri(u, v, 30, 46, 66, 16, 66, 112) || tri(u, v, 30, 46, 66, 112, 30, 82) ||
                   seg(u, v, 80, 46, 116, 82, 6) || seg(u, v, 80, 82, 116, 46, 6);
        case icon_repeat:
            return (ring(u, v, 64, 64, 34, 46) && !(u > 64 && v < 64 && (u - 64) > (64 - v) / 2 && v > 10)) ||
                   tri(u, v, 70, 6, 70, 46, 100, 26);
        case icon_usb:
            return rect(u, v, 59, 26, 69, 100) || tri(u, v, 46, 30, 82, 30, 64, 4) || in_circle(u, v, 64, 104, 14) ||
                   seg(u, v, 64, 86, 34, 66, 5) || seg(u, v, 34, 66, 34, 54, 5) || in_circle(u, v, 34, 48, 10) ||
                   seg(u, v, 64, 74, 94, 56, 5) || seg(u, v, 94, 56, 94, 46, 5) || rect(u, v, 84, 30, 104, 48);
        case icon_sliders:
            return seg(u, v, 30, 14, 30, 114, 5) || seg(u, v, 64, 14, 64, 114, 5) || seg(u, v, 98, 14, 98, 114, 5) ||
                   in_circle(u, v, 30, 82, 15) || in_circle(u, v, 64, 40, 15) || in_circle(u, v, 98, 70, 15);
        case icon_gear:
        {
            int dx = u - 64, dy = v - 64;
            int adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;
            int s1 = dx - dy, s2 = dx + dy;
            int as1 = s1 < 0 ? -s1 : s1, as2 = s2 < 0 ? -s2 : s2;
            bool teeth = (adx < 12 && ady < 58) || (ady < 12 && adx < 58) || (as1 < 17 && as2 < 82) || (as2 < 17 && as1 < 82);
            bool body = dx * dx + dy * dy <= 44 * 44;
            return (teeth || body) && !(dx * dx + dy * dy <= 18 * 18);
        }
        case icon_disc:
            return ring(u, v, 64, 64, 12, 56) && !ring(u, v, 64, 64, 30, 34);
        case icon_person:
            return in_circle(u, v, 64, 40, 24) || (in_circle(u, v, 64, 124, 50) && v < 116);
        case icon_wave:
            return seg(u, v, 16, 50, 16, 78, 7) || seg(u, v, 40, 30, 40, 98, 7) || seg(u, v, 64, 14, 64, 114, 7) ||
                   seg(u, v, 88, 36, 88, 92, 7) || seg(u, v, 112, 54, 112, 74, 7);
        case icon_sun:
            return in_circle(u, v, 64, 64, 26) || seg(u, v, 64, 6, 64, 22, 6) || seg(u, v, 64, 106, 64, 122, 6) ||
                   seg(u, v, 6, 64, 22, 64, 6) || seg(u, v, 106, 64, 122, 64, 6) || seg(u, v, 23, 23, 34, 34, 6) ||
                   seg(u, v, 105, 105, 94, 94, 6) || seg(u, v, 105, 23, 94, 34, 6) || seg(u, v, 23, 105, 34, 94, 6);
        case icon_left:
            return seg(u, v, 80, 24, 44, 64, 9) || seg(u, v, 44, 64, 80, 104, 9);
        case icon_right:
            return seg(u, v, 48, 24, 84, 64, 9) || seg(u, v, 84, 64, 48, 104, 9);
        case icon_up:
            return seg(u, v, 24, 80, 64, 44, 9) || seg(u, v, 64, 44, 104, 80, 9);
        case icon_image:
            return (rrect(u, v, 10, 20, 118, 108, 10) && !rrect(u, v, 20, 30, 108, 98, 4)) ||
                   tri(u, v, 24, 96, 56, 54, 84, 96) || tri(u, v, 64, 96, 84, 70, 104, 96) || in_circle(u, v, 88, 48, 9);
        case icon_shuffle: // two crossing arrows
            return seg(u, v, 14, 36, 42, 36, 7) || seg(u, v, 42, 36, 80, 92, 7) || seg(u, v, 80, 92, 96, 92, 7) ||
                   seg(u, v, 14, 92, 42, 92, 7) || seg(u, v, 42, 92, 80, 36, 7) || seg(u, v, 80, 36, 96, 36, 7) ||
                   tri(u, v, 94, 18, 94, 54, 120, 36) || tri(u, v, 94, 74, 94, 110, 120, 92);
        case icon_playlist: // three lines and a note
            return seg(u, v, 10, 24, 82, 24, 7) || seg(u, v, 10, 52, 82, 52, 7) || seg(u, v, 10, 80, 54, 80, 7) ||
                   in_circle(u, v, 82, 104, 15) || seg(u, v, 94, 104, 94, 46, 6) || seg(u, v, 94, 46, 118, 58, 6);
        case icon_lock: // padlock
            return rrect(u, v, 22, 56, 106, 120, 10) || (ring(u, v, 64, 56, 22, 34) && v < 60);
        case icon_sd:
        {
            if (!rrect(u, v, 26, 8, 102, 120, 8))
            {
                return false;
            }
            return !(u < 52 && v < 34 && (52 - u) > (v - 8));
        }
        }
        return false;
    }

    void icon(Canvas &c, Icon id, int x, int y, int s, uint16_t color)
    {
        shade(c, x, y, s, s, color, [id, s](int X, int Y) { return icon_inside(id, X * 16 / s, Y * 16 / s); });
    }

    void battery(Canvas &c, int x, int y, int w, int h, int level, uint16_t color, uint16_t fill, uint16_t bolt)
    {
        int W = (w - 3) * 8, H = h * 8;
        shade(c, x, y, w - 3, h, color, [W, H](int X, int Y) {
            return rrect(X, Y, 0, 0, W, H, 24) && !rrect(X, Y, 12, 12, W - 12, H - 12, 12);
        });
        fill_rrect(c, x + w - 3, y + h / 2 - 3, 3, 6, 1, color);
        if (level >= 0)
        {
            int inner = w - 3 - 6;
            int fw = (inner * (level > 100 ? 100 : level) + 50) / 100;
            if (fw > 0)
            {
                fill_rrect(c, x + 3, y + 3, fw, h - 6, 1, fill);
            }
            if (bolt)
            {
                // charging / charge state: a bolt over the level
                int bx = x + (w - 3) / 2 - 5, by = y + 1;
                shade(c, bx, by, 10, h - 2, bolt, [](int X, int Y) {
                    return tri(X, Y, 50, 0, 10, 48, 44, 48) || tri(X, Y, 36, 40, 70, 40, 30, 96);
                });
            }
        }
        else
        {
            // external power: lightning bolt
            int bx = x + (w - 3) / 2 - 5, by = y + 1;
            shade(c, bx, by, 10, h - 2, fill, [](int X, int Y) {
                return tri(X, Y, 50, 0, 10, 48, 44, 48) || tri(X, Y, 36, 40, 70, 40, 30, 96);
            });
        }
    }
}
