// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Bunaudio (bunashimezy)
#include "ui_screens.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace ui
{
    // compose a band of the screen in strips: draw(c) is called once per
    // strip and draws everything (clipped to the strip)
    template <class F>
    static void compose(int y0, int y1, uint16_t bg, F draw)
    {
        const int step = strip_pixels / screen_w;
        for (int y = y0; y < y1; y += step)
        {
            int h = (y1 - y) < step ? (y1 - y) : step;
            Canvas c = begin(0, y, screen_w, h, bg);
            draw(c);
            end(c);
        }
    }

    // fade the left / right edge of a text box into the background
    static void fade_edges(Canvas &c, int x0, int x1, int y0, int y1, uint16_t bg, int left, int right)
    {
        for (int y = y0; y < y1; y++)
        {
            for (int i = 0; i < left; i++)
            {
                blend_px(c, x0 + i, y, bg, 256 - ((i + 1) * 256) / (left + 1));
            }
            for (int i = 0; i < right; i++)
            {
                blend_px(c, x1 - 1 - i, y, bg, 256 - ((i + 1) * 256) / (right + 1));
            }
        }
    }

    // text in a box, shifted left by offset, edges faded where it is cut
    static void boxed_text(Canvas &c, int x0, int x1, int y, const Text &t, int size, uint16_t color, int offset, uint16_t bg)
    {
        int w = text_width(t, size);
        int sx0 = c.cx0, sy0 = c.cy0, sx1 = c.cx1, sy1 = c.cy1;
        c.clip(x0 > sx0 ? x0 : sx0, sy0, x1 < sx1 ? x1 : sx1, sy1);
        draw_text(c, x0 - offset, y, t, size, color);
        int ya = y < c.cy0 ? c.cy0 : y;
        int yb = (y + size) > c.cy1 ? c.cy1 : (y + size);
        fade_edges(c, x0, x1, ya, yb, bg, offset > 0 ? 10 : 0, (w - offset) > (x1 - x0) ? 14 : 0);
        c.cx0 = sx0;
        c.cy0 = sy0;
        c.cx1 = sx1;
        c.cy1 = sy1;
    }

    std::string rate_string(int rate)
    {
        char b[16];
        if (rate <= 0)
        {
            return "";
        }
        if (rate % 1000 == 0)
        {
            snprintf(b, sizeof(b), "%dkHz", rate / 1000);
        }
        else
        {
            snprintf(b, sizeof(b), "%d.%dkHz", rate / 1000, (rate % 1000) / 100);
        }
        return b;
    }

    std::string time_string(int s)
    {
        char b[16];
        if (s < 0)
        {
            s = 0;
        }
        if (s >= 3600)
        {
            snprintf(b, sizeof(b), "%d:%02d:%02d", s / 3600, (s / 60) % 60, s % 60);
        }
        else
        {
            snprintf(b, sizeof(b), "%d:%02d", s / 60, s % 60);
        }
        return b;
    }

    // ---- status bar -------------------------------------------------------

    void draw_status(const Status &s)
    {
        Canvas c = begin(0, 0, screen_w, status_h, col::bg);

        int x = 6;
        if (s.usb)
        {
            icon(c, icon_usb, x, 3, 16, s.play == st_play ? col::accent : col::text3);
            x += 20;
        }
        else
        {
            Icon ic = s.play == st_play ? icon_play : (s.play == st_pause ? icon_pause : icon_stop);
            uint16_t ccol = s.play == st_play ? col::accent : (s.play == st_pause ? col::amber : col::text3);
            icon(c, ic, x, 4, 14, ccol);
            x += 20;
        }

        if (s.mode > 0 && s.mode <= 5)
        {
            static const char *names[6] = {"", "1", "DIR", "ALL", "DIR", "ALL"};
            int tw = str_width(names[s.mode], 16);
            int w = 6 + 12 + 3 + tw + 7;
            fill_rrect(c, x, 2, w, 18, 9, col::panel2);
            icon(c, s.mode >= 4 ? icon_shuffle : icon_repeat, x + 6, 5, 12, col::accent);
            draw_str(c, x + 21, 3, names[s.mode], 16, col::text);
            x += w + 4;
        }
        if (s.hold)
        {
            fill_rrect(c, x, 2, 22, 18, 9, col::panel2);
            icon(c, icon_lock, x + 5, 4, 13, col::amber);
            x += 26;
        }
        if (s.sd_error)
        {
            int w = str_width("SD ERR", 16) + 14;
            fill_rrect(c, x, 2, w, 18, 9, col::red);
            draw_str(c, x + 7, 3, "SD ERR", 16, col::bg);
        }

        // battery
        int level;
        if ((s.charge == 0) && (s.vbat_mv > 4400))
        {
            level = -1; // USB / external power (boards without charge control)
        }
        else
        {
            level = (s.vbat_mv - 3300) / 9;
            level = level < 0 ? 0 : (level > 100 ? 100 : level);
        }
        // with charge control, from USB: the ADC measures the USB supply (the
        // PowerPath output), not the battery, so no level is shown, only a bolt:
        // charging = it blinks, not charging (done or stopped: CHG_N high alone
        // does not mean full) = white, stopped while playing = amber
        uint16_t bolt = 0;
        if (s.charge >= 2 && s.charge <= 5)
        {
            level = 0;
        }
        if (s.charge == 2)
        {
            bolt = s.blink ? col::accent : 0;
        }
        else if (s.charge == 3)
        {
            bolt = col::text;
        }
        else if (s.charge == 4)
        {
            bolt = col::amber;
        }
        uint16_t bcol = level < 0 ? col::accent : (level < 15 ? col::red : (level < 35 ? col::amber : col::accent));
        uint16_t outline = col::text2;
        if (s.charge == 6)
        {
            outline = col::amber; // charge control not answering
        }
        if (s.charge == 5)
        {
            // charge timer fault: a red battery with a bolt (System screen: 充電エラー)
            outline = col::red;
            bcol = col::red;
            bolt = col::text;
        }
        battery(c, 210, 5, 25, 12, level, outline, bcol, bolt);
        char vb[12];
        if (s.charge >= 2 && s.charge <= 5)
        {
            // from USB the ADC reads the supply (about 4.4 V), not the battery
            snprintf(vb, sizeof(vb), "USB");
        }
        else
        {
            snprintf(vb, sizeof(vb), "%d.%dV", s.vbat_mv / 1000, (s.vbat_mv % 1000) / 100);
        }
        int vw = str_width(vb, 16);
        draw_str(c, 205 - vw, 3, vb, 16, col::text2);

        // volume
        char vs[8];
        snprintf(vs, sizeof(vs), "%d", s.volume);
        int nw = str_width(vs, 18);
        int pw = 6 + 14 + 4 + nw + 7;
        int px = 205 - vw - 8 - pw;
        uint16_t vcol = col::text;
        uint16_t icol = col::text2;
        if (s.vol_highlight)
        {
            fill_rrect(c, px, 1, pw, 20, 10, col::accent);
            vcol = col::bg;
            icol = col::bg;
        }
        icon(c, s.volume == 0 ? icon_mute : icon_speaker, px + 6, 4, 14, icol);
        draw_str(c, px + 24, 2, vs, 18, vcol);

        hline(c, 0, status_h - 1, screen_w, col::line);
        end(c);
    }

    // ---- marquee ----------------------------------------------------------

    void Marquee::start(int text_width, int box_width, uint32_t now)
    {
        text_w = text_width;
        box_w = box_width;
        t0 = now;
    }

    uint32_t Marquee::duration() const
    {
        if (fits())
        {
            return 3500;
        }
        return hold_start + (uint32_t)(text_w - box_w) * 1000 / speed + hold_end;
    }

    int Marquee::offset(uint32_t now) const
    {
        if (fits())
        {
            return 0;
        }
        uint32_t dt = now - t0;
        if (dt < (uint32_t)hold_start)
        {
            return 0;
        }
        int len = text_w - box_w;
        int off = (int)((dt - hold_start) * speed / 1000);
        return off > len ? len : off;
    }

    bool Marquee::finished(uint32_t now) const
    {
        return (now - t0) >= duration();
    }

    // ---- player -------------------------------------------------------------

    static const int detail_row_y[3] = {142, 166, 190};
    static const int info_row_y = 194;
    static const int info_text_x = 30;
    static const int info_text_x1 = 234;

    const char *view_name(ViewMode m)
    {
        static const char *n[view_modes] = {"標準表示", "ジャケット拡大", "ジャケットのみ", "文字情報", "スペクトラム", "歌詞"};
        return n[m < view_modes ? m : 0];
    }

    void Player::show(const TrackInfo &t, uint32_t now, const TimeInfo &tm)
    {
        info = t;
        t_title.set(t.title);
        t_album.set(t.album);
        t_artist.set(t.artist);
        std::string f = t.codec;
        if (t.bits > 0)
        {
            f += "  " + std::to_string(t.bits) + "bit";
        }
        if (t.rate > 0)
        {
            f += " / " + rate_string(t.rate);
        }
        if (t.bits >= 24 || t.rate > 48000)
        {
            f += "  Hi-Res";
        }
        t_format.set(f);
        t_track.set(t.count > 0 ? ("Track " + std::to_string(t.index) + " / " + std::to_string(t.count)) : std::string(""));
        t_file.set(t.file);
        toast_on = false;
        auto_switch_done = false;
        large = false;
        lyrics_ready = false;
        layout(now, tm);
    }

    void Player::redraw(uint32_t now, const TimeInfo &tm)
    {
        toast_on = false;
        layout(now, tm);
    }

    // order of the styles for the user, similar ones together; the style
    // numbers themselves are saved on the card and never change
    static const uint8_t style_order[] = {
        0, 9, 2, 6, 3,      // bars and lines
        5, 11, 16,          // with a history
        8, 10,              // waveform
        1, 7, 13, 15,       // meters
        4, 14, 12, 17, 21,  // light and patterns
        18, 19, 20, 22,     // scenes
    };
    static_assert(sizeof(style_order) == spectrum_styles, "every style once");

    int spectrum_style_at(int pos)
    {
        return style_order[(pos >= 0 && pos < spectrum_styles) ? pos : 0];
    }

    const char *spectrum_group_name(int pos)
    {
        return pos < 5 ? "棒グラフ" : pos < 8 ? "時間の流れ" : pos < 10 ? "波形" : pos < 14 ? "メーター" : pos < 19 ? "光と模様" : "風景・キャラクター";
    }

    // the next chosen style after `after` (-1: the first one)
    static int next_style(uint32_t mask, int after)
    {
        int pos = 0;
        while (after >= 0 && pos < spectrum_styles && style_order[pos++] != after)
        {
        }
        for (; pos < spectrum_styles; pos++)
        {
            if (mask & (1u << style_order[pos]))
            {
                return style_order[pos];
            }
        }
        return -1;
    }

    void Player::restore_view(int mode, int style)
    {
        if (style >= 0 && style < spectrum_styles)
        {
            spec_style = style;
        }
        vmode = (mode >= 0 && mode < view_modes) ? (ViewMode)mode : view_standard;
        if (vmode == view_lyrics && !lyrics_size_v)
        {
            vmode = view_standard;
        }
        if ((vmode == view_spectrum) && !(spec_mask & (1u << spec_style)))
        {
            int n = next_style(spec_mask, -1);
            if (n < 0)
            {
                vmode = view_standard;
            }
            else
            {
                spec_style = n;
            }
        }
        large = false;
        toast_on = false;
    }

    void Player::set_spectrum_styles(uint32_t mask)
    {
        spec_mask = mask;
        if (!(spec_mask & (1u << spec_style)))
        {
            int n = next_style(spec_mask, -1);
            spec_style = n < 0 ? 0 : n;
        }
    }

    void Player::next_view(uint32_t now, const TimeInfo &tm)
    {
        if (vmode == view_spectrum)
        {
            // the spectrum view steps through the chosen styles first
            int n = next_style(spec_mask, spec_style);
            if (n >= 0)
            {
                spec_style = n;
                layout(now, tm);
                toast_message(icon_wave, spectrum_style_name(spec_style), col::text, now);
                return;
            }
        }
        // lyrics come before the spectrum with its many styles
        static const uint8_t next[view_modes] = {view_large, view_art, view_text, view_lyrics, view_standard, view_spectrum};
        vmode = (ViewMode)next[vmode];
        if (vmode == view_lyrics && !lyrics_size_v)
        {
            vmode = view_spectrum;
        }
        if (vmode == view_spectrum)
        {
            int n = next_style(spec_mask, -1);
            if (n < 0)
            {
                vmode = view_standard; // no style chosen: no spectrum view
            }
            else
            {
                spec_style = n;
            }
        }
        toast_on = false;
        large = false;
        auto_switch_done = false;
        layout(now, tm);
        if (vmode == view_spectrum)
        {
            toast_message(icon_wave, spectrum_style_name(spec_style), col::text, now);
        }
        else if (vmode != view_art)
        {
            toast_message(icon_right, view_name(vmode), col::text, now);
        }
    }

    void Player::layout(uint32_t now, const TimeInfo &tm)
    {
        view_t = now;
        large = (vmode == view_large);
        disc_on = false;
        art_wanted = (vmode == view_standard) || (vmode == view_large) || (vmode == view_art);
        item = 0;
        tx_row = -1;
        draw_body();
        if (has_info_row())
        {
            enter_item(0, now);
        }
        if (vmode == view_text)
        {
            text_rows_start(now, 0);
        }
        dt_row = -1;
        if (vmode == view_standard)
        {
            detail_rows_start(now, 0);
        }
        time_dirty = true;
        if (has_time_row())
        {
            draw_time(tm, now);
        }
    }

    // ---- text view ----------------------------------------------------------
    static const int text_row_y0 = 27;
    static const int text_row_pitch = 31;
    static const int text_rows = 6;

    const Text &Player::text_row_text(int r) const
    {
        switch (r)
        {
        case 0:
            return t_title;
        case 1:
            return t_artist;
        case 2:
            return t_album;
        case 3:
            return t_format;
        case 4:
            return t_track;
        default:
            return t_file;
        }
    }

    void Player::draw_text_row(int r, int offset)
    {
        static const Icon ic[text_rows] = {icon_note, icon_person, icon_disc, icon_wave, icon_folder, icon_file};
        const uint16_t cc[text_rows] = {col::text, col::accent, col::text2, col::amber, col::text2, col::text3};
        int y = text_row_y0 + r * text_row_pitch;
        Canvas c = begin(0, y, screen_w, 24, col::bg);
        icon(c, ic[r], 8, y + 4, 16, r == 0 ? col::accent : col::text3);
        boxed_text(c, info_text_x, info_text_x1, y + 2, text_row_text(r), font_main, cc[r], offset, col::bg);
        end(c);
    }

    // scroll the next row (from `from`) that does not fit
    void Player::text_rows_start(uint32_t now, int from)
    {
        tx_row = -1;
        for (int k = 0; k < text_rows; k++)
        {
            int r = (from + k) % text_rows;
            if (text_width(text_row_text(r), font_main) > info_text_x1 - info_text_x)
            {
                tx_row = r;
                break;
            }
        }
        tx_offset = 0;
        if (tx_row >= 0)
        {
            tx_mq.start(text_width(text_row_text(tx_row), font_main), info_text_x1 - info_text_x, now);
        }
    }

    // ---- spectrum -------------------------------------------------------------
    static const int spec_y0 = 26;
    static const int spec_base = 170; // bars grow up from here
    static const int spec_y1 = 192;   // reflection below the base line
    static const int spec_seg = 5;    // 4 px segment + 1 px gap
    static const int spec_segs = (spec_base - spec_y0 - 2) / spec_seg;

    static uint16_t seg_color(int j)
    {
        // teal -> amber -> red from the bottom to the top
        int t = (j * 256) / (spec_segs - 1);
        if (t < 180)
        {
            return blend(col::accent, col::amber, (t * 256) / 180);
        }
        return blend(col::amber, col::red, ((t - 180) * 256) / 76);
    }

    // colour at height t (0 bottom .. 256 top)
    static uint16_t height_color(int t)
    {
        if (t < 180)
        {
            return blend(col::accent, col::amber, (t * 256) / 180);
        }
        return blend(col::amber, col::red, ((t - 180) * 256) / 76);
    }

    const char *spectrum_style_name(int style)
    {
        static const char *n[spectrum_styles] = {"LED", "アナログメーター", "ミラー", "ライン", "サークル",
                                                 "ウォーターフォール", "ドットマトリクス", "レベルメーター", "オシロスコープ", "レインボー",
                                                 "ゴニオメーター", "3Dスペクトラム", "パーティクル", "ニキシー管",
                                                 "カレイドスコープ", "テープデッキ", "ピアノ", "デジタルレイン",
                                                 "夜の街", "水面", "オーロラ", "星空ワープ", "ドット絵バンド"};
        return n[(style >= 0 && style < spectrum_styles) ? style : 0];
    }

    // integer atan2: 0..1023 for a full turn, 0 = up, clockwise
    static int angle1024(int dx, int dy)
    {
        static uint8_t tab[129];
        static bool init = false;
        if (!init)
        {
            init = true;
            for (int i = 0; i <= 128; i++)
            {
                tab[i] = (uint8_t)lround(atan(i / 128.0) * 512.0 / 3.14159265358979);
            }
        }
        // angle measured from "up" clockwise: x = dx, y = -dy
        int x = dx, y = -dy;
        int ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
        int a; // angle from the +y axis towards +x in 0..128 (one octant) units
        if (ax == 0 && ay == 0)
        {
            return 0;
        }
        if (ax <= ay)
        {
            a = tab[(ax * 128) / ay]; // 0..128
        }
        else
        {
            a = 256 - tab[(ay * 128) / ax];
        }
        // quadrant
        if (x >= 0 && y >= 0)
        {
            return a;
        }
        if (x >= 0 && y < 0)
        {
            return 512 - a;
        }
        if (x < 0 && y < 0)
        {
            return 512 + a;
        }
        return (1024 - a) & 1023;
    }

    // ---- analogue VU meters ------------------------------------------------------
    static int vu_pos_v[2] = {0, 0};
    static bool vu_peak_v[2] = {false, false};

    void set_vu(int pos_l, int pos_r, bool peak_l, bool peak_r)
    {
        vu_pos_v[0] = pos_l;
        vu_pos_v[1] = pos_r;
        vu_peak_v[0] = peak_l;
        vu_peak_v[1] = peak_r;
    }

    // anti-aliased line for a steep line (|dx| < |dy|), width w
    static void needle_line(Canvas &c, float x0, float y0, float x1, float y1, float w, uint16_t color)
    {
        if (y1 < y0)
        {
            float t = x0;
            x0 = x1;
            x1 = t;
            t = y0;
            y0 = y1;
            y1 = t;
        }
        float dxdy = (x1 - x0) / (y1 - y0);
        float cosv = 1.0f / sqrtf(1.0f + dxdy * dxdy); // horizontal -> perpendicular distance
        float hw = w * 0.5f;
        int ya = (int)floorf(y0), yb = (int)ceilf(y1);
        if (ya < c.cy0)
        {
            ya = c.cy0;
        }
        if (yb > c.cy1)
        {
            yb = c.cy1;
        }
        for (int y = ya; y < yb; y++)
        {
            float xc = x0 + ((float)y + 0.5f - y0) * dxdy;
            int xa = (int)floorf(xc - hw / cosv - 1.0f), xb = (int)ceilf(xc + hw / cosv + 1.0f);
            for (int x = xa; x <= xb; x++)
            {
                float d = fabsf((float)x + 0.5f - xc) * cosv;
                float cov = hw + 0.5f - d;
                if (cov > 0.0f)
                {
                    blend_px(c, x, y, color, cov >= 1.0f ? 256 : (int)(cov * 256.0f));
                }
            }
        }
    }

    // needle angle in degrees for a VU value (scale linear in voltage)
    static float vu_angle_of(float vu)
    {
        float p = (powf(10.0f, vu / 20.0f) - 0.1f) / (1.2589f - 0.1f); // -20 .. +2 VU
        return -40.0f + 80.0f * p;
    }

    static void draw_one_meter(Canvas &c, int fy, int ch)
    {
        const int fx = 4, fw = 232, fh = 78;
        const int px = fx + fw / 2, py = fy + fh + 46; // needle pivot (below the face)
        const int R = 96;                              // scale arc radius
        // face: backlit, warm
        fill_rrect(c, fx, fy, fw, fh, 8, rgb(60, 46, 24));
        c.clip(fx + 3, fy + 3, fx + fw - 3, fy + fh - 3);
        vgradient(c, fx + 3, fy + 3, fw - 6, fh - 6, rgb(252, 232, 172), rgb(226, 184, 104));

        // scale: arc, red zone, ticks (per pixel in the band around the arc)
        static const float marks[] = {-20, -10, -7, -5, -3, -2, -1, 0, 1, 2};
        const int nmarks = sizeof(marks) / sizeof(marks[0]);
        int mark_a[nmarks];
        for (int i = 0; i < nmarks; i++)
        {
            mark_a[i] = (int)(vu_angle_of(marks[i]) * 1024.0f / 360.0f);
        }
        const int a_zero = mark_a[7];
        const int a_lo = mark_a[0] - 2, a_hi = mark_a[nmarks - 1] + 2;
        const uint16_t ink = rgb(40, 30, 20);
        const uint16_t red = rgb(206, 40, 30);
        int y_top = py - R - 12, y_bot = py - (int)(R * 0.74f);
        for (int y = (y_top > c.cy0 ? y_top : c.cy0); y < y_bot && y < c.cy1; y++)
        {
            int dy = y - py;
            for (int x = fx + 6; x < fx + fw - 6; x++)
            {
                int dx = x - px;
                int d2 = dx * dx + dy * dy;
                if (d2 < (R - 1) * (R - 1) || d2 > (R + 11) * (R + 11))
                {
                    continue;
                }
                int a = angle1024(dx, dy);
                if (a > 512)
                {
                    a -= 1024;
                }
                if (a < a_lo || a > a_hi)
                {
                    continue;
                }
                bool on_arc = d2 <= (R + 1) * (R + 1);
                bool in_red = a >= a_zero && d2 <= (R + 3) * (R + 3);
                bool tick = false;
                for (int i = 0; i < nmarks; i++)
                {
                    int da = a - mark_a[i];
                    da = da < 0 ? -da : da;
                    bool major = (i == 0 || i == 1 || i == 3 || i == 4 || i == 7 || i == 9);
                    int len = major ? 11 : 7;
                    if (da * R <= (major ? 190 : 120) && d2 <= (R + len) * (R + len))
                    {
                        tick = true;
                        break;
                    }
                }
                if (in_red)
                {
                    c.buf[(y - c.y) * c.w + (x - c.x)] = red;
                }
                else if (tick || on_arc)
                {
                    c.buf[(y - c.y) * c.w + (x - c.x)] = a >= a_zero ? red : ink;
                }
            }
        }
        // numbers above the arc
        static const char *labels[] = {"20", "10", "7", "5", "3", "0", "2"};
        static const int label_mark[] = {0, 1, 2, 3, 4, 7, 9};
        for (int i = 0; i < 7; i++)
        {
            float a = vu_angle_of(marks[label_mark[i]]) * 3.14159265f / 180.0f;
            int tx = px + (int)(sinf(a) * (R + 19));
            int ty = py - (int)(cosf(a) * (R + 19)) - 6;
            draw_str_center(c, tx, ty, labels[i], 12, label_mark[i] >= 7 ? red : ink);
        }
        draw_str(c, fx + 10, fy + 5, "-", 12, ink);
        draw_str_right(c, fx + fw - 8, fy + 5, "+", 12, red);
        draw_str_center(c, px, fy + 44, "VU", 19, ink);
        draw_str(c, fx + 12, fy + fh - 22, ch == 0 ? "L" : "R", 16, ink);
        // peak lamp
        fill_circle8(c, (fx + fw - 44) * 8, (fy + fh - 14) * 8, 34, vu_peak_v[ch] ? rgb(255, 60, 40) : rgb(120, 70, 50));
        draw_str(c, fx + fw - 36, fy + fh - 21, "PEAK", 12, ink);

        // needle
        float pos = vu_pos_v[ch] / 1024.0f;
        float ang = (-40.0f + 80.0f * pos) * 3.14159265f / 180.0f;
        float tipx = px + sinf(ang) * (R + 8), tipy = py - cosf(ang) * (R + 8);
        float basex = px + sinf(ang) * 40.0f, basey = py - cosf(ang) * 40.0f;
        needle_line(c, basex + 1.5f, basey + 2.0f, tipx + 1.5f, tipy + 2.0f, 2.0f, rgb(170, 130, 70)); // shadow
        needle_line(c, basex, basey, tipx, tipy, 1.6f, rgb(25, 20, 18));
        // needle base cover
        fill_circle8(c, px * 8, py * 8, 46 * 8, rgb(52, 40, 26));
        c.unclip();
    }

    static void draw_meters()
    {
        compose(spec_y0, spec_y1, col::bg, [&](Canvas &c) {
            draw_one_meter(c, spec_y0 + 2, 0);
            c.unclip();
            draw_one_meter(c, spec_y0 + 84, 1);
        });
    }

    // ---- work area -----------------------------------------------------------
    // what the spectrum styles keep between frames; the lyrics view uses the
    // same memory (the two are never shown together)
    struct Particle
    {
        int16_t x, y, vx, vy; // 1/16 px
        uint8_t life, hue;
    };
    static const int max_particles = 96;
    struct Star
    {
        int8_t x, y;
        uint8_t band;
        uint16_t z; // distance, 1/16
    };
    static const int max_stars = 90;
    struct SpectrumArea
    {
        int16_t wave[512];
        uint8_t waterfall[55][32];
        int8_t gonio_x[4][256], gonio_y[4][256];
        uint8_t ridge[16][32];
        Particle parts[max_particles];
        uint8_t piano[26][48];
        Star stars[max_stars];
    };
#if PICO_RP2040 || !defined(PICO_ON_DEVICE)
    static const int work_bytes = sizeof(SpectrumArea);
#else
    static const int work_bytes = 24 * 1024; // room for longer lyrics
#endif
    alignas(8) static uint8_t work_area[work_bytes];
    static SpectrumArea &spectrum_area = *(SpectrumArea *)work_area;
    static bool work_is_lyrics = false;

    static void work_for_spectrum()
    {
        if (work_is_lyrics)
        {
            work_is_lyrics = false;
            lyrics_forget();
            memset(work_area, 0, sizeof(work_area));
        }
    }

    // ---- data for the waveform / level meter styles ----------------------------
    static int16_t (&wave_buf)[512] = spectrum_area.wave;
    static int wave_n = 0;
    static int lr_v[4] = {0, 0, 0, 0}; // rms l, rms r, peak l, peak r (0..1024)

    void set_wave(const int16_t *samples, int n)
    {
        work_for_spectrum();
        wave_n = n > 512 ? 512 : n;
        for (int i = 0; i < wave_n; i++)
        {
            wave_buf[i] = samples[i];
        }
    }

    void set_lr(int rms_l, int rms_r, int peak_l, int peak_r)
    {
        lr_v[0] = rms_l;
        lr_v[1] = rms_r;
        lr_v[2] = peak_l;
        lr_v[3] = peak_r;
    }

    // hue 0..1535 -> colour
    static uint16_t hue_color(int h)
    {
        h %= 1536;
        int x = h % 256;
        switch (h / 256)
        {
        case 0:
            return rgb(255, x, 0);
        case 1:
            return rgb(255 - x, 255, 0);
        case 2:
            return rgb(0, 255, x);
        case 3:
            return rgb(0, 255 - x, 255);
        case 4:
            return rgb(x, 0, 255);
        default:
            return rgb(255, 0, 255 - x);
        }
    }

    // 5: waterfall
    static const int wf_row_h = 3;
    static const int wf_rows = (spec_y1 - spec_y0) / wf_row_h;
    static uint8_t (&wf)[wf_rows][32] = spectrum_area.waterfall;

    static uint16_t heat(int v)
    {
        // background -> accent -> secondary -> white
        if (v < 96)
        {
            return blend(col::bg, col::accent, (v * 256) / 96 * 3 / 4);
        }
        if (v < 192)
        {
            return blend(blend(col::bg, col::accent, 192), col::amber, ((v - 96) * 256) / 96);
        }
        return blend(col::amber, rgb(255, 255, 255), ((v - 192) * 256) / 64);
    }

    static void draw_waterfall(const uint8_t *levels, int bands)
    {
        memmove(&wf[1][0], &wf[0][0], sizeof(wf) - sizeof(wf[0]));
        for (int b = 0; b < bands && b < 32; b++)
        {
            wf[0][b] = levels[b];
        }
        int pitch = 216 / bands;
        int x0 = (screen_w - pitch * bands) / 2;
        compose(spec_y0, spec_y1, col::bg, [&](Canvas &c) {
            for (int r = 0; r < wf_rows; r++)
            {
                int y = spec_y0 + r * wf_row_h;
                if (y + wf_row_h <= c.cy0 || y >= c.cy1)
                {
                    continue;
                }
                for (int b = 0; b < bands; b++)
                {
                    fill_rect(c, x0 + b * pitch, y, pitch, wf_row_h, heat(wf[r][b]));
                }
            }
        });
    }

    // 6: dot matrix
    static void draw_dots(const uint8_t *levels, const uint8_t *peaks, int bands)
    {
        static uint8_t mask[8][8];
        static bool init = false;
        if (!init)
        {
            init = true;
            for (int y = 0; y < 8; y++)
            {
                for (int x = 0; x < 8; x++)
                {
                    int n = 0;
                    for (int sy = 0; sy < 4; sy++)
                    {
                        for (int sx = 0; sx < 4; sx++)
                        {
                            int px = x * 8 + 1 + sx * 2 - 32, py = y * 8 + 1 + sy * 2 - 32;
                            n += (px * px + py * py) <= 28 * 28;
                        }
                    }
                    mask[y][x] = (uint8_t)(n * 16 > 255 ? 255 : n * 16);
                }
            }
        }
        const int rows = 16, pitch = 9;
        int x0 = (screen_w - pitch * bands) / 2;
        int ybase = spec_y1 - 6;
        uint16_t off = blend(col::bg, col::line, 140);
        compose(spec_y0, spec_y1, col::bg, [&](Canvas &c) {
            for (int b = 0; b < bands; b++)
            {
                int lit = (levels[b] * rows + 127) / 255;
                int pk = (peaks[b] * rows + 127) / 255;
                for (int j = 0; j < rows; j++)
                {
                    int y = ybase - (j + 1) * pitch;
                    if (y + 8 <= c.cy0 || y >= c.cy1)
                    {
                        continue;
                    }
                    uint16_t cl = j < lit ? height_color((j * 256) / rows) : (j == pk - 1 ? col::text : off);
                    int x = x0 + b * pitch;
                    for (int dy = 0; dy < 8; dy++)
                    {
                        for (int dx = 0; dx < 8; dx++)
                        {
                            if (mask[dy][dx])
                            {
                                blend_px(c, x + dx, y + dy, cl, mask[dy][dx] + 1);
                            }
                        }
                    }
                }
            }
        });
    }

    // 7: L / R level meters (dBFS)
    static void draw_level_meters()
    {
        const int x0 = 30, w = 198;
        const int segs = 40, sw = w / segs;
        const int ys[2] = {50, 128};
        const int bh = 28;
        uint16_t off = blend(col::bg, col::line, 140);
        compose(spec_y0, spec_y1, col::bg, [&](Canvas &c) {
            for (int ch = 0; ch < 2; ch++)
            {
                int y = ys[ch];
                draw_str(c, 8, y + 6, ch == 0 ? "L" : "R", 16, col::text2);
                int rms = (lr_v[ch] * segs) / 1024;
                int pk = (lr_v[2 + ch] * segs) / 1024;
                for (int s = 0; s < segs; s++)
                {
                    // -48 .. 0 dB: red above -3 dB, secondary above -12 dB
                    int db = -48 + (s * 48) / segs;
                    uint16_t lit = db >= -3 ? col::red : (db >= -12 ? col::amber : col::accent);
                    uint16_t cl = s < rms ? lit : off;
                    if (s == pk - 1 && pk > rms)
                    {
                        cl = col::text;
                    }
                    fill_rect(c, x0 + s * sw, y, sw - 1, bh, cl);
                }
            }
            // scale
            static const int marks[] = {-48, -36, -24, -18, -12, -6, -3, 0};
            for (int m : marks)
            {
                int x = x0 + ((m + 48) * w) / 48;
                fill_rect(c, x - 1, 84, 1, 5, col::text3);
                fill_rect(c, x - 1, 117, 1, 5, col::text3);
                draw_str_center(c, x, 93, std::to_string(m < 0 ? -m : m), 12, m >= -3 ? col::red : col::text3);
            }
            draw_str(c, 8, 93, "dB", 12, col::text3);
        });
    }

    // 8: oscilloscope
    static void draw_scope()
    {
        const int x0 = 10, w = 220;
        const int yc = (spec_y0 + spec_y1) / 2, half = (spec_y1 - spec_y0) / 2 - 6;
        static int16_t ys[240];
        // trigger on a rising zero crossing so the picture stands still
        int start = 0;
        for (int i = 1; i < wave_n / 2; i++)
        {
            if (wave_buf[i - 1] < 0 && wave_buf[i] >= 0)
            {
                start = i;
                break;
            }
        }
        int span = wave_n - start;
        if (span > w)
        {
            span = w;
        }
        int peak = 1;
        for (int i = 0; i < wave_n; i++)
        {
            int a = wave_buf[i] < 0 ? -wave_buf[i] : wave_buf[i];
            peak = a > peak ? a : peak;
        }
        // mild automatic gain: quiet passages up to x4
        int gain256 = (int)(((int64_t)32767 * 256 * 9 / 10) / peak);
        gain256 = gain256 > 1024 ? 1024 : (gain256 < 256 ? 256 : gain256);
        for (int x = 0; x < w; x++)
        {
            int i = start + (x * span) / w;
            int v = (wave_n > 0 && i < wave_n) ? wave_buf[i] : 0;
            ys[x] = (int16_t)(yc - (int)(((int64_t)v * gain256 / 256) * half / 32768));
        }
        uint16_t grid = blend(col::bg, col::line, 120);
        compose(spec_y0, spec_y1, col::bg, [&](Canvas &c) {
            for (int g = 0; g <= 8; g++)
            {
                fill_rect(c, x0 + (g * w) / 8, spec_y0 + 4, 1, spec_y1 - spec_y0 - 8, grid);
            }
            for (int g = 0; g <= 4; g++)
            {
                hline(c, x0, spec_y0 + 4 + (g * (spec_y1 - spec_y0 - 8)) / 4, w, grid);
            }
            for (int x = 0; x < w - 1; x++)
            {
                int a = ys[x], b = ys[x + 1];
                int lo = a < b ? a : b, hi = a < b ? b : a;
                // glow, then the trace
                fill_rect(c, x0 + x, lo - 2, 1, hi - lo + 5, blend(col::bg, col::accent, 70));
                fill_rect(c, x0 + x, lo - 1, 1, hi - lo + 3, blend(col::bg, col::accent, 150));
                fill_rect(c, x0 + x, lo, 1, hi - lo + 1, blend(col::accent, rgb(255, 255, 255), 90));
            }
        });
    }

    // 9: rainbow bars
    static void draw_rainbow(const uint8_t *levels, const uint8_t *peaks, int bands)
    {
        int pitch = 216 / bands, bw = pitch - 3;
        int x0 = (screen_w - pitch * bands) / 2 + 1;
        const int max_h = spec_base - spec_y0 - 4;
        compose(spec_y0, spec_y1, col::bg, [&](Canvas &c) {
            for (int b = 0; b < bands; b++)
            {
                uint16_t cl = hue_color((b * 1300) / bands);
                int x = x0 + b * pitch;
                int h = (levels[b] * max_h) / 255;
                if (h > 0)
                {
                    fill_rrect(c, x, spec_base - h, bw, h, 2, cl);
                    // reflection
                    int rh = h / 4 > 18 ? 18 : h / 4;
                    for (int i = 0; i < rh; i++)
                    {
                        fill_rect(c, x, spec_base + 2 + i, bw, 1, blend(col::bg, cl, 90 - i * 5));
                    }
                }
                int ph = (peaks[b] * max_h) / 255;
                if (ph > h + 3)
                {
                    fill_circle8(c, (x * 8) + bw * 4, (spec_base - ph - 2) * 8, 22, cl);
                }
            }
        });
    }


    // sine table, one turn = 256 steps, Q14 (also used by the vinyl record)
    static int16_t sin_q14[256];
    static void trig_init()
    {
        static bool done = false;
        if (done)
        {
            return;
        }
        done = true;
        for (int i = 0; i < 256; i++)
        {
            sin_q14[i] = (int16_t)lround(16384.0 * sin(i * 2.0 * 3.14159265358979 / 256.0));
        }
    }

    // ---- 10: goniometer (stereo vectorscope) ----------------------------------
    // mid (L+R) up, side (L-R) across: a mono signal is a vertical line, wide
    // stereo a cloud; the last frames stay visible, fading out
    static const int gonio_pts = 256, gonio_frames = 4;
    static int8_t (&gonio_x)[gonio_frames][gonio_pts] = spectrum_area.gonio_x;
    static int8_t (&gonio_y)[gonio_frames][gonio_pts] = spectrum_area.gonio_y;
    static int gonio_head = 0;

    void set_stereo(const int16_t *mid, const int16_t *side, int n)
    {
        work_for_spectrum();
        int peak = 1;
        for (int i = 0; i < n; i++)
        {
            int a = mid[i] < 0 ? -mid[i] : mid[i];
            int b = side[i] < 0 ? -side[i] : side[i];
            peak = a > peak ? a : peak;
            peak = b > peak ? b : peak;
        }
        // automatic gain (up to x8) so quiet music still fills the scope
        int g = (int)((int64_t)32767 * 256 * 9 / 10 / peak);
        g = g > 2048 ? 2048 : (g < 256 ? 256 : g);
        gonio_head = (gonio_head + 1) % gonio_frames;
        for (int i = 0; i < gonio_pts; i++)
        {
            int k = (n > 0) ? (i * n) / gonio_pts : 0;
            int m = (n > 0) ? (int)(((int64_t)mid[k] * g / 256) >> 9) : 0;  // +-64
            int s = (n > 0) ? (int)(((int64_t)side[k] * g / 256) >> 9) : 0;
            gonio_y[gonio_head][i] = (int8_t)(m > 63 ? 63 : (m < -63 ? -63 : m));
            gonio_x[gonio_head][i] = (int8_t)(s > 63 ? 63 : (s < -63 ? -63 : s));
        }
    }

    static void draw_goniometer()
    {
        const int cx = screen_w / 2, cy = (spec_y0 + spec_y1) / 2;
        const int r = (spec_y1 - spec_y0) / 2 - 4; // 79
        uint16_t grid = blend(col::bg, col::line, 140);
        compose(spec_y0, spec_y1, col::bg, [&](Canvas &c) {
            // diamond frame (L / R axes at 45 degrees) and the M / S axes
            for (int i = -r; i <= r; i++)
            {
                int d = r - (i < 0 ? -i : i);
                fill_rect(c, cx + i, cy - d, 1, 1, grid);
                fill_rect(c, cx + i, cy + d, 1, 1, grid);
            }
            fill_rect(c, cx, cy - r, 1, 2 * r + 1, blend(col::bg, col::line, 90));
            hline(c, cx - r, cy, 2 * r + 1, blend(col::bg, col::line, 90));
            for (int f = gonio_frames - 1; f >= 0; f--)
            {
                int fr = (gonio_head - f + gonio_frames) % gonio_frames;
                uint16_t cl = blend(col::bg, f == 0 ? blend(col::accent, rgb(255, 255, 255), 100) : col::accent,
                                    256 - f * 56);
                for (int i = 0; i < gonio_pts; i++)
                {
                    int x = cx + (gonio_x[fr][i] * r) / 64;
                    int y = cy - (gonio_y[fr][i] * r) / 64;
                    fill_rect(c, x, y, 2, 2, cl);
                }
            }
        });
    }

    // ---- 11: 3D spectrum (ridge lines) ---------------------------------------
    // the last frames as lines one behind the other; the newest in front
    static const int ridge_rows = 16;
    static uint8_t (&ridge)[ridge_rows][32] = spectrum_area.ridge;
    static int ridge_head = 0;

    static void draw_ridges(const uint8_t *levels, int bands)
    {
        ridge_head = (ridge_head + 1) % ridge_rows;
        for (int b = 0; b < 32; b++)
        {
            ridge[ridge_head][b] = (b < bands) ? levels[b] : 0;
        }
        const int front = spec_y1 - 4, back = spec_y0 + 44;
        compose(spec_y0, spec_y1, col::bg, [&](Canvas &c) {
            for (int k = ridge_rows - 1; k >= 0; k--) // oldest (back) first
            {
                const uint8_t *row = ridge[(ridge_head - k + ridge_rows) % ridge_rows];
                int base = front - (k * (front - back)) / (ridge_rows - 1);
                int width = 216 - k * 6;                      // narrower further back
                int x0 = (screen_w - width) / 2;
                int amp = 70 - k * 3;                         // lower further back
                uint16_t line = blend(col::bg, blend(col::accent, rgb(255, 255, 255), k == 0 ? 120 : 0),
                                      256 - k * 13);
                int prev = -1;
                for (int x = 0; x < width; x++)
                {
                    // smooth interpolation between band centres
                    int pos = (x * (bands - 1) * 256) / (width - 1);
                    int b = pos >> 8, f = pos & 255;
                    int s = (f * f * (768 - 2 * f)) >> 16;
                    int v = (b + 1 < bands) ? ((row[b] * (256 - s) + row[b + 1] * s) >> 8) : row[b];
                    // the ends of each line taper to the base line
                    int edge = width / 8;
                    int d = x < width - 1 - x ? x : width - 1 - x;
                    if (d < edge)
                    {
                        v = (v * d) / edge;
                    }
                    int top = base - (v * amp) / 255;
                    // hide what is behind, then the line
                    fill_rect(c, x0 + x, top, 1, base - top + 1, col::bg);
                    int y0 = prev < 0 ? top : prev;
                    int lo = y0 < top ? y0 : top, hi = y0 < top ? top : y0;
                    fill_rect(c, x0 + x, lo, 1, hi - lo + 1, line);
                    prev = top;
                }
            }
        });
    }

    // ---- 12: particles ---------------------------------------------------------
    // bursts from the centre on the beat (low bands); each band shoots its own
    // colour, louder = faster; a ring breathes with the bass
    static Particle (&parts)[max_particles] = spectrum_area.parts;
    static uint32_t part_rng = 0x2545F491u;
    static int bass_avg = 0;

    static uint32_t prand()
    {
        part_rng ^= part_rng << 13;
        part_rng ^= part_rng >> 17;
        part_rng ^= part_rng << 5;
        return part_rng;
    }

    static void draw_particles(const uint8_t *levels, int bands)
    {
        trig_init();
        const int cx = screen_w / 2, cy = (spec_y0 + spec_y1) / 2;
        int bass = (levels[0] + levels[1] + levels[2] + levels[3]) / 4;
        int kick = bass - bass_avg;
        bass_avg = (bass_avg * 7 + bass) / 8;
        // new particles: each band now and then (more often when loud), and
        // a burst on a kick
        auto spawn_one = [&](int b, int level) {
            for (int i = 0; i < max_particles; i++)
            {
                if (parts[i].life == 0)
                {
                    int a = (int)(prand() & 255);
                    int sp = 12 + (level * 48) / 255 + (int)(prand() & 7);
                    parts[i].x = (int16_t)(cx * 16);
                    parts[i].y = (int16_t)(cy * 16);
                    parts[i].vx = (int16_t)((sin_q14[(a + 64) & 255] * sp) >> 14);
                    parts[i].vy = (int16_t)((sin_q14[a] * sp) >> 14);
                    parts[i].life = 255;
                    parts[i].hue = (uint8_t)((b * 255) / (bands > 1 ? bands - 1 : 1));
                    return;
                }
            }
        };
        for (int b = 0; b < bands; b += 2)
        {
            if ((int)(prand() & 511) < levels[b])
            {
                spawn_one(b, levels[b]);
            }
        }
        for (int k = 0; kick > 10 && k < kick / 2; k++)
        {
            spawn_one((int)(prand() % 4), 255);
        }
        for (int i = 0; i < max_particles; i++)
        {
            Particle &p = parts[i];
            if (p.life == 0)
            {
                continue;
            }
            p.x = (int16_t)(p.x + p.vx);
            p.y = (int16_t)(p.y + p.vy);
            int px = p.x / 16, py = p.y / 16;
            if (px < -4 || px > screen_w + 4 || py < spec_y0 - 4 || py > spec_y1 + 4 || p.life < 12)
            {
                p.life = 0;
                continue;
            }
            p.life = (uint8_t)(p.life - 6);
        }
        int ring_r = 10 + (bass * 40) / 255;
        compose(spec_y0, spec_y1, col::bg, [&](Canvas &c) {
            // the ring and a soft core
            for (int a = 0; a < 256; a += 2)
            {
                int x = cx + ((sin_q14[(a + 64) & 255] * ring_r) >> 14);
                int y = cy + ((sin_q14[a] * ring_r) >> 14);
                fill_rect(c, x, y, 2, 2, blend(col::bg, col::accent, 120 + bass / 2));
            }
            fill_circle8(c, cx * 8, cy * 8, (4 + bass / 32) * 8, blend(col::bg, col::accent, 160));
            for (int i = 0; i < max_particles; i++)
            {
                const Particle &p = parts[i];
                if (p.life == 0)
                {
                    continue;
                }
                uint16_t cl = blend(col::bg, hue_color(p.hue * 5), p.life);
                int px = p.x / 16, py = p.y / 16;
                // a short tail along the way it came
                int tx = (p.x - p.vx * 2) / 16, ty = (p.y - p.vy * 2) / 16;
                fill_rect(c, (px + tx) / 2, (py + ty) / 2, 2, 2, blend(col::bg, cl, 120));
                fill_rect(c, tx, ty, 1, 1, blend(col::bg, cl, 70));
                fill_rect(c, px - 1, py - 1, 3, 3, blend(col::bg, cl, 110));
                fill_rect(c, px, py, 2, 2, cl);
            }
        });
    }

    // direct pixel write inside the canvas clip
    static inline void put_px(Canvas &c, int x, int y, uint16_t color)
    {
        if (x >= c.cx0 && x < c.cx1 && y >= c.cy0 && y < c.cy1)
        {
            c.buf[(y - c.y) * c.w + (x - c.x)] = color;
        }
    }

    // ---- 13: nixie tubes (level in dB) ----------------------------------------
    static void draw_nixie()
    {
        const uint16_t glass = rgb(26, 14, 8), rim = rgb(70, 44, 28);
        const uint16_t glow = rgb(255, 120, 30), halo = rgb(120, 40, 8), off = rgb(48, 26, 14);
        compose(spec_y0, spec_y1, col::bg, [&](Canvas &c) {
            for (int ch = 0; ch < 2; ch++)
            {
                int y = spec_y0 + 6 + ch * 82;
                // dB of the RMS level (the level meter scale: 0 .. 1024 = -48 .. 0 dB)
                int tenths = (lr_v[ch] * 480) / 1024 - 480; // -480 .. 0
                bool neg = tenths < 0;
                int a = neg ? -tenths : tenths;
                char d[4] = {(char)('0' + (a / 100) % 10), (char)('0' + (a / 10) % 10), (char)('0' + a % 10), 0};
                draw_str(c, 8, y + 26, ch ? "R" : "L", 22, col::text2);
                for (int t = 0; t < 4; t++)
                {
                    int x = 34 + t * 48;
                    fill_rrect(c, x, y, 42, 74, 12, rim);
                    fill_rrect(c, x + 2, y + 2, 38, 70, 10, glass);
                    // the cathode mesh and the unlit digits behind
                    for (int g = 0; g < 70; g += 6)
                    {
                        hline(c, x + 5, y + 3 + g, 32, blend(glass, off, 90));
                    }
                    draw_str_center(c, x + 21, y + 10, "8", 54, off);
                    std::string s;
                    if (t == 0)
                    {
                        s = neg ? "-" : " ";
                    }
                    else
                    {
                        s = std::string(1, d[t - 1]);
                    }
                    if (s != " ")
                    {
                        // glow: the digit spread, then the bright digit
                        for (int o = -2; o <= 2; o += 2)
                        {
                            draw_str_center(c, x + 21 + o, y + 10, s, 54, blend(glass, halo, 140));
                        }
                        draw_str_center(c, x + 21, y + 10, s, 54, glow);
                    }
                    if (t == 2)
                    {
                        fill_circle8(c, (x + 40) * 8, (y + 62) * 8, 20, glow); // decimal point
                    }
                }
                // peak as a row of small neon dots under the tubes
                int dots = (lr_v[2 + ch] * 24) / 1024;
                for (int k = 0; k < 24; k++)
                {
                    fill_rect(c, 34 + k * 8, y + 77, 5, 2, k < dots ? glow : off);
                }
            }
        });
    }

    // ---- 14: kaleidoscope ------------------------------------------------------
    // the bands mirrored around 12 sectors, turning slowly
    static int kaleido_rot = 0;

    static void draw_kaleidoscope(const uint8_t *levels, int bands)
    {
        kaleido_rot = (kaleido_rot + 3) & 1023;
        const int cx = screen_w / 2, cy = (spec_y0 + spec_y1) / 2, rmax = 80;
        static uint16_t lut[24][16]; // colour per band and radius step
        static int lut_theme = -1;
        if (lut_theme != current_theme())
        {
            lut_theme = current_theme();
            for (int b = 0; b < 24; b++)
            {
                for (int k = 0; k < 16; k++)
                {
                    uint16_t h = hue_color(b * 1536 / 24);
                    lut[b][k] = blend(blend(col::bg, col::accent, 140), h, 60 + k * 12);
                }
            }
        }
        compose(spec_y0, spec_y1, col::bg, [&](Canvas &c) {
            for (int y = c.cy0; y < c.cy1; y++)
            {
                int dy = y - cy;
                if (dy < -rmax || dy > rmax)
                {
                    continue;
                }
                for (int x = cx - rmax; x <= cx + rmax; x++)
                {
                    int dx = x - cx;
                    int r2 = dx * dx + dy * dy;
                    if (r2 > rmax * rmax)
                    {
                        continue;
                    }
                    int a = (angle1024(dx, dy) + kaleido_rot) & 1023;
                    int s12 = a * 12;
                    int f = s12 & 1023;
                    if ((s12 >> 10) & 1)
                    {
                        f = 1023 - f;
                    }
                    int b = (f * bands) >> 10;
                    int lim = 10 + (levels[b] * (rmax - 10)) / 255;
                    if (r2 < lim * lim)
                    {
                        int k = (r2 * 15) / (lim * lim);
                        put_px(c, x, y, lut[b < 24 ? b : 23][k]);
                    }
                }
            }
        });
    }

    // ---- 15: tape deck ---------------------------------------------------------
    static int tape_elapsed = 0, tape_duration = 0;
    static bool tape_playing = false;
    static int reel_angle[2] = {0, 0};

    void set_transport(int elapsed_s, int duration_s, bool playing)
    {
        tape_elapsed = elapsed_s;
        tape_duration = duration_s;
        tape_playing = playing;
    }

    static int isqrt(int v)
    {
        int r = 0;
        while ((r + 1) * (r + 1) <= v)
        {
            r++;
        }
        return r;
    }

    static void draw_tape()
    {
        trig_init();
        const int cy = 88, cxs[2] = {66, 174};
        const int hub = 14, full = 46;
        int prog = (tape_duration > 0) ? (tape_elapsed * 1000) / tape_duration : 0;
        prog = prog < 0 ? 0 : (prog > 1000 ? 1000 : prog);
        // equal tape area: radius^2 grows linearly with the tape on the reel
        int area = full * full - hub * hub;
        int rr[2] = {isqrt(hub * hub + (area * (1000 - prog)) / 1000), isqrt(hub * hub + (area * prog) / 1000)};
        for (int i = 0; i < 2; i++)
        {
            if (tape_playing)
            {
                // the same tape speed: a small reel turns faster
                reel_angle[i] = (reel_angle[i] + (6 * 40) / (rr[i] > 1 ? rr[i] : 1)) & 255;
            }
        }
        const uint16_t tape = rgb(70, 40, 24), flange = blend(col::bg, col::line, 120);
        compose(spec_y0, spec_y1, col::bg, [&](Canvas &c) {
            // cassette body
            fill_rrect(c, 10, spec_y0 + 6, 220, 156, 12, blend(col::bg, col::panel, 200));
            fill_rrect(c, 30, spec_y0 + 30, 180, 72, 10, blend(col::bg, col::panel2, 160));
            for (int i = 0; i < 2; i++)
            {
                int cx = cxs[i];
                fill_circle8(c, cx * 8, cy * 8, (full + 3) * 8, flange);
                fill_circle8(c, cx * 8, cy * 8, rr[i] * 8, tape);
                fill_circle8(c, cx * 8, cy * 8, hub * 8, blend(col::bg, col::text3, 200));
                fill_circle8(c, cx * 8, cy * 8, 5 * 8, col::bg);
                // three spokes of the hub
                for (int k = 0; k < 3; k++)
                {
                    int a = (reel_angle[i] + k * 85) & 255;
                    for (int d = 6; d <= hub - 2; d++)
                    {
                        int x = cx + ((sin_q14[(a + 64) & 255] * d) >> 14);
                        int y = cy + ((sin_q14[a] * d) >> 14);
                        fill_rect(c, x - 1, y - 1, 3, 3, col::bg);
                    }
                }
            }
            // tape path to the head
            int hy = spec_y0 + 140;
            for (int i = 0; i < 2; i++)
            {
                int x = cxs[i] + (i ? rr[i] : -rr[i]);
                for (int y = cy; y < hy; y++)
                {
                    int xx = x + ((cxs[i] < 120 ? 1 : -1) * (y - cy) * 3) / 10;
                    fill_rect(c, xx, y, 2, 1, tape);
                }
            }
            hline(c, 60, hy, 120, tape);
            fill_rrect(c, 104, hy - 4, 32, 12, 3, col::text3); // head
            // levels as two small bars on the head block
            int l = (lr_v[0] * 48) / 1024, r = (lr_v[1] * 48) / 1024;
            fill_rect(c, 70, hy + 10, l, 3, col::accent);
            fill_rect(c, 122 + 48 - r, hy + 10, r, 3, col::accent);
            draw_str_center(c, 120, spec_y0 + 10, tape_playing ? "PLAY" : "STOP", 16, tape_playing ? col::accent : col::text3);
        });
    }

    // ---- 16: piano -------------------------------------------------------------
    // four octaves: the keys light with the band at their pitch, notes rise
    static const int piano_keys = 48;
    static const int piano_rows = 26;
    static uint8_t (&piano_hist)[piano_rows][piano_keys] = spectrum_area.piano;
    static int piano_head = 0;

    static bool is_black(int k)
    {
        int n = k % 12;
        return n == 1 || n == 3 || n == 6 || n == 8 || n == 10;
    }

    static void draw_piano(const uint8_t *levels, int bands)
    {
        uint8_t now[piano_keys];
        for (int k = 0; k < piano_keys; k++)
        {
            int pos = (k * (bands - 1) * 256) / (piano_keys - 1);
            int b = pos >> 8, f = pos & 255;
            int v = (b + 1 < bands) ? ((levels[b] * (256 - f) + levels[b + 1] * f) >> 8) : levels[b];
            now[k] = (uint8_t)(v > 100 ? (v - 100) * 255 / 155 : 0); // only the louder parts
        }
        piano_head = (piano_head + 1) % piano_rows;
        memcpy(piano_hist[piano_head], now, piano_keys);
        const int whites = 28, ww = 8, x0 = (screen_w - whites * ww) / 2;
        const int ky = spec_y1 - 46, row_h = 4;
        auto key_x = [&](int k, int *w) {
            int oct = k / 12, n = k % 12;
            static const int wi[12] = {0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6};
            int x = x0 + (oct * 7 + wi[n]) * ww;
            if (is_black(k))
            {
                *w = 6;
                return x + ww - 3;
            }
            *w = ww - 1;
            return x;
        };
        compose(spec_y0, spec_y1, col::bg, [&](Canvas &c) {
            // rising notes
            for (int r = 0; r < piano_rows; r++)
            {
                const uint8_t *row = piano_hist[(piano_head - r + piano_rows) % piano_rows];
                int y = ky - 4 - (r + 1) * row_h;
                for (int k = 0; k < piano_keys; k++)
                {
                    if (row[k] > 20)
                    {
                        int w, x = key_x(k, &w);
                        uint16_t cl = blend(col::bg, hue_color((k % 12) * 128), (row[k] * (piano_rows - r)) / piano_rows);
                        fill_rect(c, x, y, w, row_h - 1, cl);
                    }
                }
            }
            // white keys, then black keys on top
            for (int pass = 0; pass < 2; pass++)
            {
                for (int k = 0; k < piano_keys; k++)
                {
                    if (is_black(k) != (pass == 1))
                    {
                        continue;
                    }
                    int w, x = key_x(k, &w);
                    uint16_t lit = hue_color((k % 12) * 128);
                    if (pass == 0)
                    {
                        fill_rect(c, x, ky, w, 44, blend(rgb(225, 225, 225), lit, now[k]));
                    }
                    else
                    {
                        fill_rect(c, x, ky, w, 27, blend(rgb(20, 20, 20), lit, now[k]));
                    }
                }
            }
        });
    }

    // ---- 17: digital rain ------------------------------------------------------
    static const int rain_cols = 24, rain_cell = 8, rain_trail = 16;
    static int16_t rain_head[rain_cols]; // 1/4 cell
    static uint8_t rain_seed[rain_cols];

    static void draw_rain(const uint8_t *levels, int bands)
    {
        const int rows = (spec_y1 - spec_y0) / rain_cell;
        static bool started = false;
        if (!started)
        {
            started = true;
            for (int i = 0; i < rain_cols; i++)
            {
                rain_head[i] = (int16_t)(prand() % (rows * 4));
                rain_seed[i] = (uint8_t)prand();
            }
        }
        for (int i = 0; i < rain_cols; i++)
        {
            int b = (i * bands) / rain_cols;
            rain_head[i] = (int16_t)(rain_head[i] + 1 + levels[b] / 40);
            if (rain_head[i] / 4 - rain_trail > rows)
            {
                rain_head[i] = (int16_t)(-(int)(prand() % 24));
                rain_seed[i] = (uint8_t)prand();
            }
        }
        const int x0 = (screen_w - rain_cols * 10) / 2;
        compose(spec_y0, spec_y1, col::bg, [&](Canvas &c) {
            for (int i = 0; i < rain_cols; i++)
            {
                int b = (i * bands) / rain_cols;
                int head = rain_head[i] / 4;
                for (int t = 0; t < rain_trail; t++)
                {
                    int row = head - t;
                    if (row < 0 || row >= rows)
                    {
                        continue;
                    }
                    int fade = 256 - (t * 256) / rain_trail;
                    uint16_t cl = (t == 0) ? blend(col::accent, rgb(255, 255, 255), 200)
                                           : blend(col::bg, blend(col::accent, rgb(255, 255, 255), levels[b] / 3), fade);
                    // a small pseudo glyph: 4 x 6 dots from the column, row and seed
                    uint32_t h = (uint32_t)(i * 7919 + row * 104729 + rain_seed[i] * 31 + (t == 0 ? (int)(prand() & 3) : 0));
                    h ^= h >> 13;
                    h *= 0x5bd1e995u;
                    h ^= h >> 15;
                    int x = x0 + i * 10 + 2, y = spec_y0 + row * rain_cell + 1;
                    for (int k = 0; k < 24; k++)
                    {
                        if ((h >> k) & 1)
                        {
                            put_px(c, x + (k & 3), y + (k >> 2), cl);
                        }
                    }
                }
            }
        });
    }

    // ---- 18 .. 22: scenes --------------------------------------------------------
    // a level that jumps above its running average (a drum, a plucked string)
    struct Onset
    {
        int16_t avg;
        uint8_t t, side; // frames left of the reaction; alternates per hit
        bool step(int level, int rise, int frames)
        {
            bool hit = (level - avg > rise) && (t <= frames / 2);
            avg = (int16_t)(avg + (level - avg) / 4);
            if (hit)
            {
                t = (uint8_t)frames;
                side ^= 1;
            }
            else if (t)
            {
                t--;
            }
            return hit;
        }
    };

    static int band_mean(const uint8_t *levels, int bands, int from, int to) // of 24
    {
        int s = 0, n = 0;
        for (int b = from * bands / 24; b < to * bands / 24; b++, n++)
        {
            s += levels[b];
        }
        return n ? s / n : 0;
    }

    static uint32_t cell_hash(uint32_t a, uint32_t b)
    {
        uint32_t h = a * 7919u + b * 104729u + 12345u;
        h ^= h >> 13;
        h *= 0x5bd1e995u;
        return h ^ (h >> 15);
    }

    static uint16_t scene_frame = 0; // time of the scenes

    // ---- 18: city at night -----------------------------------------------------
    // two bands per building: the lit floors are the level
    static void draw_city(const uint8_t *levels, int bands)
    {
        static const uint8_t floors[12] = {12, 16, 10, 14, 17, 11, 15, 9, 16, 12, 14, 10};
        static Onset beat;
        beat.step(band_mean(levels, bands, 0, 4), 16, 6);
        scene_frame++;
        const int ground = 180, n = 12, bw = 20;
        const uint16_t white = rgb(255, 255, 255);
        const uint16_t sky = blend(col::bg, col::blue, 70);
        const uint16_t wall = blend(col::bg, col::panel2, 150), dark = blend(wall, rgb(0, 0, 0), 110);
        const uint16_t back = blend(col::bg, col::blue, 34), warm = rgb(255, 206, 110);
        compose(spec_y0, spec_y1, col::bg, [&](Canvas &c) {
            for (int y = c.cy0; y < c.cy1 && y < ground; y++)
            {
                fill_rect(c, 0, y, screen_w, 1, blend(col::bg, sky, ((y - spec_y0) * 256) / (ground - spec_y0)));
            }
            for (uint32_t i = 0; i < 36; i++) // stars
            {
                uint32_t h = cell_hash(i, 5);
                int tw = ((h >> 20) + scene_frame) & 63;
                put_px(c, (int)(h % screen_w), spec_y0 + (int)((h >> 9) % 60),
                       blend(col::bg, white, tw < 6 ? 90 : 170));
            }
            fill_circle8(c, 206 * 8, 44 * 8, 9 * 8, blend(warm, white, 140));
            fill_circle8(c, 202 * 8, 41 * 8, 8 * 8, blend(col::bg, sky, 30));
            for (int i = 0; i < 9; i++) // far away
            {
                int h = 58 + (int)(cell_hash((uint32_t)i, 9) % 62);
                fill_rect(c, i * 28 - 6, ground - h, 24, h, back);
            }
            for (int i = 0; i < n; i++)
            {
                int b = i * bands / n;
                int lv = levels[b] > levels[b + 1] ? levels[b] : levels[b + 1];
                int fl = floors[i], x = i * bw, top = ground - fl * 8 - 4;
                int lit = (lv * fl + 128) / 255;
                fill_rect(c, x + 1, top, bw - 2, ground - top, wall);
                fill_rect(c, x + bw - 3, top, 2, ground - top, dark);
                if (fl >= 15) // aerial, its lamp flashes on the beat
                {
                    fill_rect(c, x + 9, top - 10, 1, 10, wall);
                    fill_rect(c, x + 8, top - 12, 3, 3, beat.t ? col::red : blend(col::bg, col::red, 90));
                }
                for (int f = 0; f < fl; f++)
                {
                    int y = ground - (f + 1) * 8;
                    if (y >= c.cy1 || y + 5 <= c.cy0)
                    {
                        continue;
                    }
                    for (int k = 0; k < 3; k++)
                    {
                        uint32_t h = cell_hash((uint32_t)(i * 4 + k), (uint32_t)f);
                        uint16_t cl = dark;
                        if (f < lit)
                        {
                            cl = blend(warm, (h & 3) == 0 ? white : col::amber, (int)(h >> 8) & 127);
                            cl = blend(cl, dark, (h & 28) == 0 ? 120 : 0); // someone is out
                        }
                        else if ((h & 15) == 0)
                        {
                            cl = blend(dark, warm, 90);
                        }
                        fill_rect(c, x + 3 + k * 5, y, 4, 5, cl);
                    }
                }
            }
            // the street with cars, one lane each way
            fill_rect(c, 0, ground, screen_w, spec_y1 - ground, blend(col::bg, col::line, 90));
            for (int i = 0; i < 4; i++)
            {
                int a = (scene_frame * 2 + i * 67) % 268 - 14, d = 254 - (scene_frame + i * 71) % 284;
                fill_rect(c, a, ground + 2, 9, 3, blend(col::bg, col::text3, 160));
                fill_rect(c, a + 9, ground + 3, 2, 2, white);
                fill_rect(c, a + 11, ground + 4, 7, 1, blend(col::bg, warm, 130));
                fill_rect(c, d, ground + 7, 9, 3, blend(col::bg, col::text3, 110));
                fill_rect(c, d + 9, ground + 8, 2, 2, col::red);
            }
        });
    }

    // ---- 19: water -------------------------------------------------------------
    // rings on a pond: the bass drops in the middle, the other bands along the
    // width; the moon mirrors in it. No height field in RAM: each ring is a
    // short wave packet around its radius, seen from a low angle.
    struct Drop
    {
        int16_t x, y, r;
        uint8_t amp;
    };
    static const int max_drops = 10;
    static Drop drops[max_drops];

    static void draw_water(const uint8_t *levels, int bands)
    {
        trig_init();
        scene_frame++;
        static Onset hits[4];
        static const uint8_t range[5] = {0, 5, 11, 17, 24};
        for (Drop &d : drops)
        {
            if (d.amp)
            {
                d.r += 3;
                d.amp = (uint8_t)(d.amp - (d.amp / 24 + 1));
                d.amp = d.amp < 6 ? 0 : d.amp;
            }
        }
        for (int k = 0; k < 4; k++)
        {
            int lv = band_mean(levels, bands, range[k], range[k + 1]);
            if (!hits[k].step(lv, k ? 9 : 14, 8))
            {
                continue;
            }
            Drop *q = &drops[0]; // the weakest one
            for (Drop &d : drops)
            {
                q = d.amp < q->amp ? &d : q;
            }
            uint32_t h = prand();
            q->x = (int16_t)(k ? 10 + (int)(h % 220) : 90 + (int)(h % 60));
            q->y = (int16_t)(spec_y0 + 20 + (int)((h >> 10) % (k ? 135 : 80)));
            q->r = 2;
            q->amp = (uint8_t)(k ? 60 + lv / 4 : 110 + lv / 3);
        }
        // deep to bright
        uint16_t lut[64];
        const uint16_t deep = blend(col::bg, col::blue, 36), mid = blend(deep, blend(col::blue, col::accent, 128), 150);
        for (int i = 0; i < 64; i++)
        {
            lut[i] = i < 36 ? blend(deep, mid, i * 7) : blend(mid, rgb(255, 255, 255), (i - 36) * 9);
        }
        const int cw = 3, ch = 2;
        compose(spec_y0, spec_y1, deep, [&](Canvas &c) {
            for (int y = spec_y0; y < spec_y1; y += ch)
            {
                if (y + ch <= c.cy0 || y >= c.cy1)
                {
                    continue;
                }
                // the drops that reach this row
                struct
                {
                    int x, dy2, r2, inv, amp;
                } act[max_drops];
                int na = 0;
                for (const Drop &d : drops)
                {
                    int dy = (y - d.y) * 2; // seen from the side
                    if (d.amp && dy <= d.r + 12 && dy >= -d.r - 12)
                    {
                        act[na++] = {d.x, dy * dy, d.r * d.r, 32768 / d.r, d.amp};
                    }
                }
                const int depth = ((y - spec_y0) * 14) / (spec_y1 - spec_y0);
                const int swell = sin_q14[(y * 5 + scene_frame * 3) & 255] >> 12;
                const int moon_w = 9 + (y - spec_y0) / 10;
                for (int x = 0; x < screen_w; x += cw)
                {
                    int h = 0;
                    for (int i = 0; i < na; i++)
                    {
                        int dx = x - act[i].x;
                        int e = ((dx * dx + act[i].dy2 - act[i].r2) / 4 * act[i].inv) >> 14; // distance from the ring, 1/2 px
                        if (e > -24 && e < 24)
                        {
                            int win = 24 - (e < 0 ? -e : e);
                            h += ((sin_q14[(e * 11 + 64) & 255] >> 7) * win * act[i].amp) >> 14;
                        }
                    }
                    int v = 10 + depth + swell + h / 2;
                    int m = x - screen_w / 2 + swell * 2 + h / 2;
                    m = m < 0 ? -m : m;
                    if (m < moon_w && ((y / ch + (h >> 3)) & 3) != 0)
                    {
                        v += 28 - (m * 24) / moon_w;
                    }
                    fill_rect(c, x, y, cw, ch, lut[v < 0 ? 0 : (v > 63 ? 63 : v)]);
                }
            }
        });
    }

    // ---- 20: aurora ------------------------------------------------------------
    // two curtains; bass on the left, treble on the right: the louder, the higher
    // and brighter. Everything moves slowly.
    static void draw_aurora(const uint8_t *levels, int bands)
    {
        trig_init();
        scene_frame++;
        static uint8_t slow[32];
        for (int b = 0; b < bands && b < 32; b++)
        {
            int d = levels[b] - slow[b];
            slow[b] = (uint8_t)(slow[b] + (d > 0 ? (d + 3) / 4 : (d - 7) / 8));
        }
        const int n = screen_w / 2, t = scene_frame;
        // per column (2 px): lower edge, height and brightness of both curtains
        uint8_t edge[2][screen_w / 2], tall[2][screen_w / 2], lum[2][screen_w / 2];
        for (int i = 0; i < n; i++)
        {
            int p = i * (bands - 1) * 16 / n, b = p >> 4, f = p & 15;
            int lv = (slow[b] * (16 - f) + slow[b + 1] * f) >> 4;
            for (int k = 0; k < 2; k++)
            {
                int s1 = sin_q14[(i * (k ? 3 : 2) + t + k * 90) & 255] >> 8;       // +-64
                int s2 = sin_q14[(i * (k ? 7 : 5) - t * 2 + k * 40) & 255] >> 8;
                int s3 = sin_q14[(i * (k ? 17 : 13) + t * 3 + (s1 >> 1)) & 255] >> 8; // folds
                edge[k][i] = (uint8_t)((k ? 118 : 146) + s1 / 5 + s2 / 9);
                tall[k][i] = (uint8_t)(24 + (lv * (k ? 62 : 84)) / 255 + s2 / 12 + s3 / 16);
                int l = 60 + (lv * 195) / 255;
                lum[k][i] = (uint8_t)((l * (190 + s3) * (k ? 3 : 4)) >> 10);
            }
        }
        uint16_t hue[2][16];
        const uint16_t green = blend(col::accent, rgb(120, 255, 150), 110);
        for (int i = 0; i < 16; i++)
        {
            hue[0][i] = i < 8 ? blend(green, col::accent, i * 32) : blend(col::accent, col::violet, (i - 8) * 32);
            hue[1][i] = blend(col::blue, col::violet, i * 16);
        }
        const uint16_t sky = blend(col::bg, col::blue, 26);
        compose(spec_y0, spec_y1, col::bg, [&](Canvas &c) {
            for (int y = c.cy0 & ~1; y < c.cy1; y += 2)
            {
                const uint16_t base = blend(col::bg, sky, ((y - spec_y0) * 256) / (spec_y1 - spec_y0));
                fill_rect(c, 0, y, screen_w, 2, base);
                for (int i = 0; i < n; i++)
                {
                    uint16_t cl = base;
                    for (int k = 1; k >= 0; k--)
                    {
                        int up = edge[k][i] - y; // above the lower edge
                        if (up < -6 || up >= tall[k][i])
                        {
                            continue;
                        }
                        int a = lum[k][i];
                        if (up < 0)
                        {
                            a = (a * (6 + up)) / 6;
                            up = 0;
                        }
                        int rel = (up * 256) / tall[k][i], left = 256 - rel;
                        a = (a * ((left * left) >> 8)) >> 8;
                        cl = blend(cl, hue[k][rel >> 4], a);
                    }
                    if (cl != base)
                    {
                        fill_rect(c, i * 2, y, 2, 2, cl);
                    }
                }
            }
            for (uint32_t i = 0; i < 40; i++)
            {
                uint32_t h = cell_hash(i, 77);
                int tw = ((h >> 20) + scene_frame) & 63;
                blend_px(c, (int)(h % screen_w), spec_y0 + (int)((h >> 9) % 130), rgb(255, 255, 255), tw < 8 ? 60 : 130);
            }
            // hills with trees
            const uint16_t hill = blend(col::bg, rgb(0, 0, 0), 150);
            for (int x = 0; x < screen_w; x++)
            {
                int y = 176 + (sin_q14[(x + 30) & 255] >> 11) + (sin_q14[(x * 3) & 255] >> 13);
                int tr = x % 9, tree = (int)(cell_hash((uint32_t)(x / 9), 3) % 14);
                tr = tr > 4 ? 8 - tr : tr;
                y -= (tree > 4) ? tr * tree / 5 : 0;
                fill_rect(c, x, y, 1, spec_y1 - y, hill);
            }
        });
    }

    // ---- 21: flight through the stars ------------------------------------------
    static Star (&stars)[max_stars] = spectrum_area.stars;

    static void draw_warp(const uint8_t *levels, int bands)
    {
        static int speed = 0; // 1/16
        static Onset beat;
        const int bass = band_mean(levels, bands, 0, 4);
        beat.step(bass, 14, 6);
        int want = 16 + bass / 4 + beat.t * 22;
        speed += (want - speed) / (want > speed ? 2 : 6);
        const int cx = screen_w / 2, cy = (spec_y0 + spec_y1) / 2;
        for (Star &s : stars)
        {
            int z = s.z - speed;
            if (z < 90 || (s.x == 0 && s.y == 0))
            {
                uint32_t h = prand();
                s.x = (int8_t)((int)(h & 255) - 128);
                s.y = (int8_t)((int)((h >> 8) & 255) - 128);
                s.x = (s.x > -8 && s.x < 8) ? 20 : s.x; // not straight at us
                s.band = (uint8_t)((h >> 16) % (uint32_t)bands);
                z = (s.z == 0) ? 200 + (int)((h >> 20) % 3800) : 3600 + (int)((h >> 20) & 511);
            }
            s.z = (uint16_t)z;
        }
        const uint16_t white = rgb(255, 255, 255);
        const int trail = speed * 2 + speed * speed / 64;
        compose(spec_y0, spec_y1, col::bg, [&](Canvas &c) {
            // a glow far ahead that breathes with the bass
            for (int i = 0; i < 4; i++)
            {
                fill_circle8(c, cx * 8, cy * 8, (4 - i) * (5 + bass / 32) * 8,
                             blend(col::bg, col::violet, 14 + i * (10 + bass / 12)));
            }
            for (const Star &s : stars)
            {
                int z = s.z, zt = z + trail;
                int x1 = cx + s.x * 1100 / z, y1 = cy + s.y * 1100 / z;
                int x0 = cx + s.x * 1100 / zt, y0 = cy + s.y * 1100 / zt;
                int hi = y0 < y1 ? y0 : y1, lo = y0 < y1 ? y1 : y0;
                if (lo < c.cy0 - 2 || hi > c.cy1 + 2)
                {
                    continue;
                }
                int near = 256 - z / 17;
                near = near < 24 ? 24 : near;
                int lv = levels[s.band];
                uint16_t tint = blend(white, hue_color(s.band * 1300 / bands), 40 + lv / 2);
                int br = (near + (256 - near) / 3) * (150 + lv * 106 / 255) / 256;
                int dx = x1 - x0, dy = y1 - y0, ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
                int len = ax > ay ? ax : ay;
                len = len > 90 ? 90 : (len < 1 ? 1 : len);
                for (int i = 0; i < len; i++)
                {
                    blend_px(c, x0 + dx * i / len, y0 + dy * i / len, tint, br * i * 3 / len / 4 + 8);
                }
                int d = near > 190 ? 3 : (near > 70 ? 2 : 1);
                fill_rect(c, x1, y1, d, d, blend(col::bg, tint, br));
            }
        });
    }

    // ---- 22: pixel art band ----------------------------------------------------
    // guitar, singer, bass and drums on a stage; everyone plays when the bands
    // of the instrument jump, the wall behind shows the spectrum
    static const char *const px_head[9] = {"..hhhhhh..", ".hhhhhhhh.", "hhhhhhhhhh", "hhhsshsshh", "hssssssssh",
                                           "hsessssesh", "hsessssesh", ".ssssssss.", "..ssssss.."};
    static const char *const px_body[6] = {"..cccccc..", ".cccccccc.", ".cccccccc.", "..cccccc..", "..cccccc..", "..dddddd.."};
    static const char *const px_legs[5] = {"..pppppp..", "..pp..pp..", "..pp..pp..", "..pp..pp..", ".kkk..kkk."};
    static const char *const px_guitar[7] = {".............nnmm", "...........nnn...", ".gg..g...nnn.....", "gggggggnnn.......",
                                             "ggwwwggg.........", "gggggggg.........", ".ggg..gg........."};
    static const char *const px_kick[9] = {"...ooooo...", ".oowwwwwoo.", ".owwwwwwwo.", "owwwwwwwwwo", "owwwwawwwwo",
                                           "owwwwwwwwwo", ".owwwwwwwo.", ".oowwwwwoo.", "...ooooo..."};

    static void draw_band(const uint8_t *levels, int bands)
    {
        trig_init();
        scene_frame++;
        static Onset kick, bs, gt, vo, hat;
        const int voice = band_mean(levels, bands, 10, 17);
        kick.step(band_mean(levels, bands, 0, 4), 12, 5);
        bs.step(band_mean(levels, bands, 3, 8), 8, 5);
        gt.step(band_mean(levels, bands, 8, 15), 7, 5);
        vo.step(voice, 6, 6);
        hat.step(band_mean(levels, bands, 18, 24), 6, 4);
        const int S = 3, floor_y = 172;
        const uint16_t white = rgb(255, 255, 255), black = rgb(16, 16, 22), skin = rgb(250, 208, 172);
        const uint16_t metal = rgb(176, 184, 196), gold = rgb(240, 196, 84), wood = rgb(150, 96, 56);
        const uint16_t wall = blend(col::bg, col::violet, 26), stage = blend(col::bg, col::amber, 60);

        compose(spec_y0, spec_y1, wall, [&](Canvas &c) {
            // art pixels: x from the left of the screen, y up from the stage floor (0 = lowest row)
            auto R = [&](int x, int up, int w, int h, uint16_t cl) {
                fill_rect(c, x * S, floor_y - (up + h) * S, w * S, h * S, cl);
            };
            struct Look
            {
                uint16_t hair, cloth, pants, inst;
            };
            auto sprite = [&](const char *const *rows, int n, int x, int up, const Look &k) {
                for (int r = 0; r < n; r++)
                {
                    int y = up + n - 1 - r;
                    for (int i = 0; rows[r][i]; i++)
                    {
                        uint16_t cl;
                        switch (rows[r][i])
                        {
                        case 'h': cl = k.hair; break;
                        case 's': cl = skin; break;
                        case 'c': cl = k.cloth; break;
                        case 'd': cl = blend(k.cloth, black, 130); break;
                        case 'p': cl = k.pants; break;
                        case 'g': cl = k.inst; break;
                        case 'o': cl = k.inst; break;
                        case 'a': cl = col::accent; break;
                        case 'n': cl = wood; break;
                        case 'm': cl = metal; break;
                        case 'w': cl = white; break;
                        case 'e':
                        case 'k': cl = black; break;
                        default: continue;
                        }
                        R(x + i, y, 1, 1, cl);
                    }
                }
            };

            // LED wall
            fill_rect(c, 12, 32, 216, 66, blend(col::bg, black, 120));
            for (int b = 0; b < bands; b++)
            {
                int on = levels[b] * 10 / 255;
                for (int j = 0; j < 10; j++)
                {
                    uint16_t cl = j < on ? blend(col::bg, hue_color(b * 1300 / bands), 190) : blend(col::bg, col::line, 80);
                    fill_rect(c, 14 + b * 9, 91 - j * 6, 7, 4, cl);
                }
            }
            // spotlights from both corners swing over the stage
            for (int k = 0; k < 2; k++)
            {
                int sw = sin_q14[(scene_frame * 2 + k * 100) & 255] >> 9; // +-32
                int x0 = k ? 214 : 26, x1 = (k ? 150 : 90) + sw;
                uint16_t cl = k ? col::amber : col::accent;
                int a = 34 + kick.t * 12;
                for (int y = c.cy0 < 30 ? 30 : c.cy0; y < c.cy1 && y < floor_y; y++)
                {
                    int q = ((y - 30) * 256) / (floor_y - 30), m = x0 + (((x1 - x0) * q) >> 8), w = 2 + ((26 * q) >> 8);
                    for (int x = m - w; x < m + w; x++)
                    {
                        blend_px(c, x, y, cl, a);
                    }
                }
            }
            fill_rect(c, 0, floor_y, screen_w, spec_y1 - floor_y, stage);
            fill_rect(c, 0, floor_y, screen_w, 2, blend(stage, white, 60));

            // legs stay, the rest goes down one step on a hit
            auto person = [&](int x, int dip, const Look &k) {
                sprite(px_legs, 5, x, 0, k);
                sprite(px_body, 6, x, 5 - dip, k);
                sprite(px_head, 9, x, 11 - dip, k);
            };
            // guitar and bass: strumming hand and the hand on the neck
            auto guitarist = [&](int x, const Onset &o, const Look &k, bool cap) {
                int dip = o.t > 2 ? 1 : 0, u = -dip;
                person(x + 2, dip, k);
                if (cap)
                {
                    R(x + 2, 17 + u, 10, 2, k.inst);
                    R(x + 11, 17 + u, 3, 1, k.inst);
                }
                sprite(px_guitar, 7, x, 4 + u, k);
                int hand = (o.t && o.side) ? 5 : 7;
                R(x + 2, 8 + u, 2, 2, k.cloth);
                R(x + 3, hand + u, 2, 2, skin);
                R(x + 10, 8 + u, 2, 2, skin);
                if (o.t > 1)
                {
                    R(x + 6, 11 - dip, 2, 1, black); // mouth
                }
            };
            const Look guitar = {rgb(240, 120, 60), rgb(214, 60, 70), rgb(60, 80, 140), rgb(238, 74, 60)};
            const Look singer = {rgb(250, 140, 190), rgb(120, 90, 220), rgb(60, 50, 90), white};
            const Look bassist = {rgb(70, 90, 170), rgb(50, 150, 130), rgb(52, 56, 70), rgb(70, 150, 240)};
            const Look drummer = {rgb(240, 214, 110), rgb(240, 170, 60), black, rgb(200, 50, 70)};
            guitarist(1, gt, guitar, false);

            // singer: long hair, sings with the level of the voice
            {
                int dip = vo.t > 3 ? 1 : 0, x = 21;
                R(x - 1, 7 - dip, 2, 9, singer.hair);
                R(x + 9, 7 - dip, 2, 9, singer.hair);
                person(x, dip, singer);
                int open = voice > 150 ? 2 : (voice > 70 ? 1 : 0);
                R(x + 4, 12 - open - dip, 2, 1 + open, rgb(170, 40, 60));
                if (voice > 130 || vo.t > 3) // an arm goes up
                {
                    int w = (scene_frame >> 2) & 1;
                    R(x - 2, 9 - dip, 3, 2, singer.cloth);
                    R(x - 3 - w, 11 - dip, 2, 4, skin);
                }
                else
                {
                    R(x, 6 - dip, 2, 3, singer.cloth);
                    R(x, 5 - dip, 2, 1, skin);
                }
                R(x + 11, 0, 1, 10, metal); // microphone on its stand
                R(x + 9, 0, 5, 1, metal);
                R(x + 8, 10, 4, 1, metal);
                R(x + 7, 10, 2, 2, black);
                R(x + 8, 8 - dip, 3, 2, singer.cloth);
                R(x + 10, 8 - dip, 2, 2, skin);
            }
            guitarist(36, bs, bassist, true);

            // drums
            {
                int x = 60;
                sprite(px_body, 6, x, 5, drummer);
                sprite(px_head, 9, x, 11 - (kick.t > 3 ? 1 : 0), drummer);
                int hl = hat.t > 1 ? 1 : 0;
                R(x - 4, 0, 1, 12, metal); // cymbals
                R(x + 13, 0, 1, 13, metal);
                R(x - 6, 12 - (hl && hat.side), 6, 1, gold);
                R(x + 10, 13 - (hl && !hat.side), 7, 1, gold);
                R(x - 5, 4, 5, 4, drummer.inst); // toms
                R(x - 5, 8, 5, 1, white);
                R(x + 10, 4, 5, 4, drummer.inst);
                R(x + 10, 8, 5, 1, white);
                bool left = hl && hat.side, right = hl && !hat.side;
                R(x, 8, 1, 2, skin);
                R(x + 9, 8, 1, 2, skin);
                for (int i = 0; i < 4; i++) // sticks: up, or on the cymbal
                {
                    R(x - 1 - i, left ? 10 + i / 2 : 10 + i * 2, 1, left ? 1 : 2, wood);
                    R(x + 10 + i, right ? 11 + i / 2 : 10 + i * 2, 1, right ? 1 : 2, wood);
                }
                sprite(px_kick, 9, x, 0, drummer);
                if (kick.t > 2)
                {
                    R(x + 3, 3, 5, 3, col::accent);
                }
            }
            // the audience
            for (int i = 0; i < 11; i++)
            {
                uint32_t h = cell_hash((uint32_t)i, 41);
                int x = i * 23 + 4 + (int)(h % 7), up = ((h >> 5) & 1) == kick.side ? kick.t : 0;
                fill_circle8(c, x * 8, (190 - up) * 8, 8 * 8, black);
                if ((h >> 7) % 3 == 0)
                {
                    fill_rect(c, x + 8, 176 - up * 2, 3, 20, black);
                }
            }
        });
    }

    void draw_spectrum(const uint8_t *levels, const uint8_t *peaks, int bands, int style)
    {
        work_for_spectrum();
        int pitch = 216 / (bands > 0 ? bands : 1);
        int bw = pitch - 2;
        int x0 = (screen_w - pitch * bands) / 2 + 1;
        const uint16_t off = blend(col::bg, col::line, 110);
        const int max_h = spec_base - spec_y0 - 2;

        if (style == 1) // analogue VU meters
        {
            draw_meters();
        }
        else if (style == 5)
        {
            draw_waterfall(levels, bands);
        }
        else if (style == 6)
        {
            draw_dots(levels, peaks, bands);
        }
        else if (style == 7)
        {
            draw_level_meters();
        }
        else if (style == 8)
        {
            draw_scope();
        }
        else if (style == 9)
        {
            draw_rainbow(levels, peaks, bands);
        }
        else if (style == 10)
        {
            draw_goniometer();
        }
        else if (style == 11)
        {
            draw_ridges(levels, bands);
        }
        else if (style == 12)
        {
            draw_particles(levels, bands);
        }
        else if (style == 13)
        {
            draw_nixie();
        }
        else if (style == 14)
        {
            draw_kaleidoscope(levels, bands);
        }
        else if (style == 15)
        {
            draw_tape();
        }
        else if (style == 16)
        {
            draw_piano(levels, bands);
        }
        else if (style == 17)
        {
            draw_rain(levels, bands);
        }
        else if (style == 18)
        {
            draw_city(levels, bands);
        }
        else if (style == 19)
        {
            draw_water(levels, bands);
        }
        else if (style == 20)
        {
            draw_aurora(levels, bands);
        }
        else if (style == 21)
        {
            draw_warp(levels, bands);
        }
        else if (style == 22)
        {
            draw_band(levels, bands);
        }
        else if (style == 2) // mirrored around the centre line
        {
            const int mid = (spec_y0 + spec_y1) / 2;
            const int half = (spec_y1 - spec_y0) / 2 - 2;
            compose(spec_y0, spec_y1, col::bg, [&](Canvas &c) {
                for (int b = 0; b < bands; b++)
                {
                    int x = x0 + b * pitch;
                    int h = (levels[b] * half) / 255;
                    for (int i = 0; i < h; i++)
                    {
                        uint16_t cl = blend(col::accent, col::violet, (i * 256) / half);
                        fill_rect(c, x, mid - 1 - i, bw, 1, cl);
                        fill_rect(c, x, mid + 1 + i, bw, 1, blend(col::bg, cl, 200));
                    }
                    int ph = (peaks[b] * half) / 255;
                    if (ph > h + 1)
                    {
                        fill_rect(c, x, mid - 1 - ph, bw, 1, col::text);
                        fill_rect(c, x, mid + 1 + ph, bw, 1, col::text2);
                    }
                }
                hline(c, 10, mid, 220, col::line);
            });
        }
        else if (style == 3) // line with a filled area
        {
            // height per column, interpolated between the band centres
            static int16_t hcol[screen_w];
            int xa = x0 + bw / 2, xb = x0 + (bands - 1) * pitch + bw / 2;
            for (int x = 0; x < screen_w; x++)
            {
                int h;
                if (x <= xa)
                {
                    h = levels[0];
                }
                else if (x >= xb)
                {
                    h = levels[bands - 1];
                }
                else
                {
                    int k = (x - xa) / pitch;
                    int f = ((x - xa) % pitch) * 256 / pitch;
                    // smoothstep between the two bands
                    int s = (f * f * (768 - 2 * f)) >> 16;
                    h = (levels[k] * (256 - s) + levels[k + 1] * s) >> 8;
                }
                hcol[x] = (int16_t)((h * max_h) / 255);
            }
            compose(spec_y0, spec_y1, col::bg, [&](Canvas &c) {
                // grid
                for (int g = 1; g < 4; g++)
                {
                    hline(c, 10, spec_base - (max_h * g) / 4, 220, blend(col::bg, col::line, 90));
                }
                for (int x = 10; x < 230; x++)
                {
                    int h = hcol[x];
                    int top = spec_base - 1 - h;
                    for (int y = top + 2; y < spec_base; y++)
                    {
                        if (y >= c.cy0 && y < c.cy1)
                        {
                            int t = ((spec_base - y) * 256) / (max_h + 1);
                            c.buf[(y - c.y) * c.w + (x - c.x)] = blend(col::bg, col::accent, 40 + t / 2);
                        }
                    }
                    // the line itself, thick where it is steep
                    int hn = hcol[x + 1 < screen_w ? x + 1 : x];
                    int y0 = spec_base - 1 - (h > hn ? h : hn);
                    int y1 = spec_base - 1 - (h < hn ? h : hn);
                    fill_rect(c, x, y0 - 1, 1, y1 - y0 + 3, col::text);
                    blend_px(c, x, y0 - 2, col::accent, 128);
                    blend_px(c, x, y1 + 2, col::accent, 128);
                }
                for (int b = 0; b < bands; b++)
                {
                    int ph = (peaks[b] * max_h) / 255;
                    if (ph > 2)
                    {
                        fill_circle8(c, (x0 + b * pitch + bw / 2) * 8 + 4, (spec_base - 1 - ph) * 8, 14, col::amber);
                    }
                }
                hline(c, 10, spec_base + 1, 220, col::line);
            });
        }
        else if (style == 4) // radial bars around a circle
        {
            const int cx = 120, cy = (spec_y0 + spec_y1) / 2;
            const int r0 = 30, len = 50;
            const int spokes = bands * 2; // mirrored left / right
            compose(spec_y0, spec_y1, col::bg, [&](Canvas &c) {
                for (int y = c.cy0; y < c.cy1; y++)
                {
                    int dy = y - cy;
                    if (dy < -(r0 + len + 2) || dy > (r0 + len + 2))
                    {
                        continue;
                    }
                    uint16_t *row = c.buf + (y - c.y) * c.w - c.x;
                    for (int x = cx - r0 - len - 2; x <= cx + r0 + len + 2; x++)
                    {
                        int dx = x - cx;
                        int d2 = dx * dx + dy * dy;
                        if (d2 < (r0 - 3) * (r0 - 3) || d2 > (r0 + len + 2) * (r0 + len + 2))
                        {
                            continue;
                        }
                        if (d2 < r0 * r0)
                        {
                            if (d2 >= (r0 - 2) * (r0 - 2))
                            {
                                row[x] = col::line; // inner ring
                            }
                            continue;
                        }
                        int a = angle1024(dx, dy);
                        int pos = (a * spokes) >> 10;      // spoke
                        int in = ((a * spokes) & 1023);    // position inside it, 0..1023
                        if (in < 200 || in > 824)
                        {
                            continue; // gap between spokes
                        }
                        int band = pos < bands ? pos : (spokes - 1 - pos);
                        // radius (integer sqrt is avoided: compare squares)
                        int h = (levels[band] * len) / 255;
                        int ph = (peaks[band] * len) / 255;
                        int rl = r0 + h, rp = r0 + ph;
                        if (d2 <= rl * rl)
                        {
                            int t = h > 0 ? ((d2 - r0 * r0) * 256) / (rl * rl - r0 * r0 + 1) : 0;
                            row[x] = blend(col::accent, col::violet, (t * h) / len);
                        }
                        else if (ph > h + 1 && d2 >= (rp - 1) * (rp - 1) && d2 <= (rp + 1) * (rp + 1))
                        {
                            row[x] = col::text2;
                        }
                    }
                }
                icon(c, icon_note, cx - 10, cy - 10, 20, col::text3);
            });
        }
        else // 0: LED segments
        {
            compose(spec_y0, spec_y1, col::bg, [&](Canvas &c) {
                for (int b = 0; b < bands; b++)
                {
                    int x = x0 + b * pitch;
                    int lit = (levels[b] * spec_segs + 127) / 255;
                    int pk = (peaks[b] * spec_segs + 127) / 255;
                    for (int j = 0; j < spec_segs; j++)
                    {
                        int y = spec_base - (j + 1) * spec_seg + 1;
                        uint16_t cl = j < lit ? seg_color(j) : off;
                        if (j == pk - 1 && pk > lit)
                        {
                            cl = col::text;
                        }
                        fill_rect(c, x, y, bw, 4, cl);
                        // reflection, fading out
                        int ry = spec_base + 2 + j * spec_seg;
                        if (ry + 4 <= spec_y1 && j < lit)
                        {
                            int a = 90 - j * 22;
                            if (a > 0)
                            {
                                fill_rect(c, x, ry, bw, 4, blend(col::bg, seg_color(j), a));
                            }
                        }
                    }
                }
                hline(c, 10, spec_base + 1, 220, col::line);
            });
        }
    }

    void Player::spectrum_frame(const uint8_t *levels, const uint8_t *peaks, int bands)
    {
        if (vmode == view_spectrum)
        {
            draw_spectrum(levels, peaks, bands, spec_style);
        }
    }

    void Player::set_lyrics_size(int size) // 0: no lyrics view
    {
        if (size != lyrics_size_v)
        {
            lyrics_size_v = size;
            lyrics_ready = false; // the lines are broken again
        }
        if (!size && vmode == view_lyrics)
        {
            vmode = view_standard;
        }
    }

    LyricsKind Player::load_lyrics(lyrics_read_fn read, void *ctx, lyrics_sjis_fn sjis)
    {
        if (!work_is_lyrics)
        {
            work_is_lyrics = true;
        }
        lyrics_forget();
        lyrics_ready = true;
        lyrics_shown = false;
        return read ? lyrics_load(work_area, sizeof(work_area), read, ctx, sjis, info.title, info.artist, lyrics_size_v - 1)
                    : lyrics_none;
    }

    void Player::lyrics_draw(const LyricsPulse &p, uint32_t now)
    {
        if (vmode != view_lyrics || !lyrics_ready)
        {
            return;
        }
        const int y1 = toast_on ? info_row_y : lyrics_y1;
        if (lyrics_kind() != lyrics_none)
        {
            lyrics_frame(p, now, y1);
        }
        else if (!lyrics_shown)
        {
            lyrics_shown = true;
            compose(lyrics_y0, y1, col::bg, [&](Canvas &c) {
                icon(c, icon_note, 104, 62, 32, col::text3);
                draw_str_center(c, screen_w / 2, 112, "歌詞ファイルがありません", 18, col::text2);
                draw_str_center(c, screen_w / 2, 144, "曲と同じ名前の .lrc を", 16, col::text3);
                draw_str_center(c, screen_w / 2, 164, "同じフォルダーに入れます", 16, col::text3);
            });
        }
    }

    // ---- vinyl record (no artwork) ----------------------------------------------
    // Drawn once; while playing only the label is redrawn, rotated.

    struct Disc
    {
        int cx2, cy2; // centre in half pixels
        int R2, L2;   // radius / label radius in half pixels
        int s, c;     // rotation, Q14
        int bg[3], lab[3], lab2[3]; // background, label, darker label half
    };

    static void rgb_of(uint16_t c, int *o)
    {
        o[0] = ((c >> 11) & 31) * 255 / 31;
        o[1] = ((c >> 5) & 63) * 255 / 63;
        o[2] = (c & 31) * 255 / 31;
    }

    // colour of one sample (half pixel coordinates relative to the centre)
    static void disc_sample(const Disc &d, int x, int y, int &r, int &g, int &b)
    {
        int d2 = x * x + y * y;
        if (d2 > d.R2 * d.R2)
        {
            r = d.bg[0];
            g = d.bg[1];
            b = d.bg[2];
            return;
        }
        if (d2 > d.L2 * d.L2)
        {
            // vinyl: dark, fine grooves, a lighter rim, a static sheen
            int base = 16;
            int rr = d2 > (d.R2 - 4) * (d.R2 - 4) ? 34 : base;
            int rad = 0;
            // groove pattern from the squared radius (cheap, looks concentric)
            int q = d2 >> 5;
            if (rr == base && d2 < (d.R2 - 6) * (d.R2 - 6) && d2 > (d.L2 + 8) * (d.L2 + 8))
            {
                rad = ((q * 37) >> 4) & 7;
                rr += (rad < 2) ? 5 : 0;
            }
            int xy = -x * y; // > 0: top-right / bottom-left
            if (xy > 0)
            {
                int sh = (xy * 512) / (d2 + 1); // 0..256 (fits in 32 bits)
                sh = (sh * sh) >> 8;
                rr += (sh * 46) >> 8;
            }
            r = rr;
            g = rr + 2;
            b = rr + 6;
            return;
        }
        // label, rotated
        int u = (x * d.c + y * d.s) >> 14;
        int v = (-x * d.s + y * d.c) >> 14;
        int hole = d.L2 / 7 + 2;
        if (d2 < hole * hole)
        {
            r = d.bg[0];
            g = d.bg[1];
            b = d.bg[2];
            return;
        }
        // teal label, darker half, a ring and two "text" lines that show the
        // rotation
        r = d.lab[0];
        g = d.lab[1];
        b = d.lab[2];
        if (v > 0)
        {
            r = d.lab2[0];
            g = d.lab2[1];
            b = d.lab2[2];
        }
        int l2 = d.L2 * d.L2;
        if (d2 > (l2 * 3) / 4 && d2 < (l2 * 17) / 20)
        {
            r = 230;
            g = 240;
            b = 238;
        }
        int lw = d.L2 / 9 + 1;
        if (((v > -d.L2 * 6 / 10 - lw && v < -d.L2 * 6 / 10 + lw) && u > -d.L2 / 3 && u < d.L2 / 3) ||
            ((v > -d.L2 * 4 / 10 - lw && v < -d.L2 * 4 / 10 + lw) && u > -d.L2 / 5 && u < d.L2 / 5))
        {
            r = 245;
            g = 250;
            b = 250;
        }
    }

    // draw the disc (label_only: just the label square)
    static void disc_render(const Rect &rc, int angle, bool label_only)
    {
        trig_init();
        Disc d;
        d.cx2 = rc.x * 2 + rc.w;
        d.cy2 = rc.y * 2 + rc.h;
        d.R2 = rc.w - 2;
        d.L2 = (d.R2 * 36) / 100;
        rgb_of(col::bg, d.bg);
        rgb_of(col::accent, d.lab);
        rgb_of(blend(col::accent, rgb(0, 0, 0), 80), d.lab2);
        int a = (angle >> 2) & 255;
        d.s = sin_q14[a];
        d.c = sin_q14[(a + 64) & 255];
        int x0 = rc.x, y0 = rc.y, x1 = rc.x + rc.w, y1 = rc.y + rc.h;
        if (label_only)
        {
            int lr = d.L2 / 2 + 2;
            x0 = d.cx2 / 2 - lr;
            x1 = d.cx2 / 2 + lr;
            y0 = d.cy2 / 2 - lr;
            y1 = d.cy2 / 2 + lr;
        }
        int w = x1 - x0;
        int rows = strip_pixels / w;
        for (int y = y0; y < y1; y += rows)
        {
            int h = (y1 - y) < rows ? (y1 - y) : rows;
            Canvas c = begin(x0, y, w, h, col::bg);
            for (int py = y; py < y + h; py++)
            {
                uint16_t *row = c.buf + (py - y) * w;
                for (int px = x0; px < x1; px++)
                {
                    int R = 0, G = 0, B = 0;
                    for (int sy = 0; sy < 2; sy++)
                    {
                        for (int sx = 0; sx < 2; sx++)
                        {
                            int r, g, b;
                            disc_sample(d, px * 2 + sx - d.cx2, py * 2 + sy - d.cy2, r, g, b);
                            R += r;
                            G += g;
                            B += b;
                        }
                    }
                    row[px - x0] = rgb((uint8_t)(R >> 2), (uint8_t)(G >> 2), (uint8_t)(B >> 2));
                }
            }
            end(c);
        }
    }

    int Player::item_count() const
    {
        return 4;
    }

    const Text &Player::item_text(int i) const
    {
        switch (i)
        {
        case 0:
            return t_title;
        case 1:
            return t_artist;
        case 2:
            return t_album;
        default:
            return t_format;
        }
    }

    Icon Player::item_icon(int i) const
    {
        static const Icon ic[4] = {icon_note, icon_person, icon_disc, icon_wave};
        return ic[i & 3];
    }

    uint16_t Player::item_color(int i) const
    {
        const uint16_t cc[4] = {col::text, col::accent, col::text2, col::amber};
        return cc[i & 3];
    }

    void Player::draw_body()
    {
        Rect a = art_rect();
        int bottom = has_time_row() ? time_row_y : screen_h;
        compose(status_h, bottom, col::bg, [&](Canvas &c) {
            if (art_wanted)
            {
                // keep a dark frame where the artwork will appear
                fill_rrect(c, a.x, a.y, a.w, a.h, 8, col::panel);
            }
        });
        if (vmode == view_standard && !large)
        {
            draw_badges();
            draw_detail_rows();
        }
        else if (vmode == view_text)
        {
            for (int r = 0; r < text_rows; r++)
            {
                draw_text_row(r, 0);
            }
        }
        else if (vmode == view_lyrics)
        {
            lyrics_shown = false;
            if (!work_is_lyrics)
            {
                lyrics_ready = false;
            }
            if (lyrics_ready)
            {
                lyrics_redraw();
            }
        }
        else if (vmode == view_spectrum)
        {
            static const uint8_t zero[64] = {0};
            draw_spectrum(zero, zero, 24, spec_style);
        }
    }

    void Player::draw_badges()
    {
        const int x0 = 126;
        compose(26, 138, col::bg, [&](Canvas &c) {
            c.clip(x0, 26, screen_w, 138);
            int y = 28;
            if (!info.codec.empty())
            {
                int tw = str_width(info.codec, 18);
                fill_rrect(c, x0, y, tw + 20, 24, 12, col::accent);
                draw_str(c, x0 + 10, y + 3, info.codec, 18, col::bg);
            }
            if (info.bits > 0)
            {
                draw_str(c, x0 + 2, 56, std::to_string(info.bits) + "bit", font_main, col::text);
            }
            if (info.rate > 0)
            {
                draw_str(c, x0 + 2, 79, rate_string(info.rate), font_main, col::text2);
            }
            if (info.bits >= 24 || info.rate > 48000)
            {
                int tw = str_width("Hi-Res", 16);
                frame_rrect(c, x0, 104, tw + 14, 18, 9, 1, col::amber, col::bg);
                draw_str(c, x0 + 7, 105, "Hi-Res", 16, col::amber);
            }
            if (info.count > 0)
            {
                char b[24];
                snprintf(b, sizeof(b), "%d / %d", info.index, info.count);
                icon(c, icon_note, x0 + 1, 125, 12, col::text3);
                draw_str(c, x0 + 17, 122, b, 16, col::text3);
            }
        });
    }

    void Player::draw_detail_rows()
    {
        for (int r = 0; r < 3; r++)
        {
            draw_detail_row(r);
        }
    }

    const Text &Player::detail_text(int row) const
    {
        return row == 0 ? t_title : (row == 1 ? t_artist : t_album);
    }

    void Player::draw_detail_row(int row, int offset)
    {
        int y = detail_row_y[row];
        Canvas c = begin(0, y, screen_w, 24, col::bg);
        uint16_t cc = row == 0 ? col::text : (row == 1 ? col::accent : col::text2);
        boxed_text(c, 8, 234, y + 2, detail_text(row), font_main, cc, offset, col::bg);
        end(c);
    }

    // standard view: scroll the next row (from `from`) that does not fit
    void Player::detail_rows_start(uint32_t now, int from)
    {
        dt_row = -1;
        dt_offset = 0;
        for (int k = 0; k < 3; k++)
        {
            int r = (from + k) % 3;
            if (text_width(detail_text(r), font_main) > 234 - 8)
            {
                dt_row = r;
                dt_mq.start(text_width(detail_text(r), font_main), 234 - 8, now);
                break;
            }
        }
    }

    void Player::draw_info_item(Canvas &c, int i, int y, int offset)
    {
        icon(c, item_icon(i), 8, y + 4, 16, i == 0 ? col::accent : col::text3);
        boxed_text(c, info_text_x, info_text_x1, y + 2, item_text(i), font_main, item_color(i), offset, col::bg);
    }

    void Player::draw_info_row(uint32_t now, int y_old, int y_new)
    {
        Canvas c = begin(0, info_row_y, screen_w, 24, col::bg);
        if (istate == 0)
        {
            draw_info_item(c, item, info_row_y, mq.offset(now));
        }
        else
        {
            draw_info_item(c, item, info_row_y + y_old, mq.offset(now));
            draw_info_item(c, item_next, info_row_y + y_new, 0);
        }
        end(c);
    }

    void Player::enter_item(int i, uint32_t now)
    {
        item = i % item_count();
        // skip empty entries (no album / artist tag)
        for (int n = 0; n < item_count() && item_text(item).empty(); n++)
        {
            item = (item + 1) % item_count();
        }
        istate = 0;
        mq.start(text_width(item_text(item), font_main), info_text_x1 - info_text_x, now);
        last_offset = mq.offset(now);
        if (!toast_on)
        {
            draw_info_row(now, 0, 0);
        }
    }

    int Player::toast_row_y() const
    {
        if (vmode == view_text)
        {
            return text_row_y0 + (text_rows - 1) * text_row_pitch;
        }
        return (has_info_row() || vmode == view_lyrics) ? info_row_y : detail_row_y[2];
    }

    void Player::toast_volume(int volume, uint32_t now)
    {
        if (vmode == view_art)
        {
            return; // nothing may cover the artwork
        }
        toast_kind = 1;
        toast_level_v = volume;
        toast_icon = volume == 0 ? icon_mute : icon_speaker;
        toast_on = true;
        toast_end = now + 1500;
        draw_toast();
    }

    void Player::toast_message(Icon ic, const std::string &text, uint16_t color, uint32_t now)
    {
        if (vmode == view_art)
        {
            return; // nothing may cover the artwork
        }
        toast_kind = 2;
        toast_icon = ic;
        toast_text = text;
        toast_color = color;
        toast_on = true;
        toast_end = now + 1400;
        draw_toast();
    }

    void Player::draw_toast()
    {
        int y = toast_row_y();
        Canvas c = begin(0, y, screen_w, 24, col::bg);
        fill_rrect(c, 4, y + 1, 232, 22, 11, col::panel2);
        icon(c, toast_icon, 12, y + 4, 16, col::accent);
        if (toast_kind == 1)
        {
            char b[8];
            snprintf(b, sizeof(b), "%d", toast_level_v);
            int bx = 36, bw = 150;
            fill_rrect(c, bx, y + 9, bw, 6, 3, col::line);
            int fw = bw * toast_level_v / 100;
            if (fw > 0)
            {
                fill_rrect(c, bx, y + 9, fw < 6 ? 6 : fw, 6, 3, col::accent);
            }
            draw_str_right(c, 228, y + 2, b, 18, col::text);
        }
        else
        {
            draw_str(c, 36, y + 2, toast_text, 18, toast_color);
        }
        end(c);
    }

    void Player::restore_toast_row(uint32_t now)
    {
        if (vmode == view_text)
        {
            draw_text_row(text_rows - 1, tx_row == text_rows - 1 ? tx_offset : 0);
        }
        else if (has_info_row())
        {
            enter_item(item, now);
        }
        else if (vmode == view_lyrics)
        {
            lyrics_shown = false; // the row is part of the picture
            lyrics_redraw();
        }
        else if (vmode == view_standard)
        {
            draw_detail_row(2, dt_row == 2 ? dt_offset : 0);
        }
    }

    void Player::draw_time(const TimeInfo &tm, uint32_t now)
    {
        bool blink = tm.paused && ((now / 500) & 1);
        last_elapsed = tm.elapsed_s;
        last_blink = blink;
        last_paused = tm.paused;
        last_seeking = tm.seeking;
        time_dirty = false;

        int y = time_row_y;
        Canvas c = begin(0, y, screen_w, time_row_h, col::bg);
        std::string e = time_string(tm.elapsed_s);
        std::string d = tm.duration_s > 0 ? time_string(tm.duration_s) : "--:--";
        uint16_t ecol = tm.seeking ? col::accent : (blink ? col::text3 : (tm.paused ? col::amber : col::text));
        int ex = draw_str(c, 6, y + 3, e, 16, ecol);
        int dw = str_width(d, 16);
        draw_str(c, 234 - dw, y + 3, d, 16, col::text3);

        int bx0 = ex + 8, bx1 = 234 - dw - 8;
        int bw = bx1 - bx0;
        int by = y + 9;
        fill_rrect(c, bx0, by, bw, 5, 2, col::panel2);
        if (tm.duration_s > 0 && bw > 0)
        {
            int e2 = tm.elapsed_s > tm.duration_s ? tm.duration_s : tm.elapsed_s;
            int fw = (int)((int64_t)bw * e2 / tm.duration_s);
            uint16_t fcol = tm.paused ? col::amber : col::accent;
            if (fw > 0)
            {
                fill_rrect(c, bx0, by, fw < 5 ? 5 : fw, 5, 2, fcol);
            }
            int r8 = tm.seeking ? 52 : 36;
            fill_circle8(c, (bx0 + fw) * 8, by * 8 + 20, r8, tm.seeking ? col::text : fcol);
        }
        end(c);
    }

    void Player::tick(uint32_t now, const TimeInfo &tm, bool light)
    {
        // the view changes only with the key (next_view)
        if (disc_on && !light && !tm.paused && !tm.stopped && (now - disc_t) >= 50)
        {
            uint32_t dt = now - disc_t;
            disc_t = now;
            if (dt > 200)
            {
                dt = 50;
            }
            // 33 1/3 rpm = 0.5556 turns / s; 1024 units per turn
            disc_angle = (disc_angle + (int)(dt * 569 / 1000)) & 1023;
            disc_render(art_rect(), disc_angle, true);
        }

        if (toast_on && (int32_t)(now - toast_end) >= 0)
        {
            toast_on = false;
            restore_toast_row(now);
        }

        if (vmode == view_standard && dt_row >= 0)
        {
            bool covered = toast_on && dt_row == 2;
            int off = dt_mq.offset(now);
            if (dt_mq.finished(now))
            {
                int done = dt_row;
                if (!covered)
                {
                    draw_detail_row(done, 0);
                }
                detail_rows_start(now, done + 1);
            }
            else if (off != dt_offset)
            {
                dt_offset = off;
                if (!covered)
                {
                    draw_detail_row(dt_row, off);
                }
            }
        }

        if (vmode == view_text && tx_row >= 0)
        {
            bool covered = toast_on && tx_row == text_rows - 1;
            int off = tx_mq.offset(now);
            if (tx_mq.finished(now))
            {
                int done = tx_row;
                if (!covered)
                {
                    draw_text_row(done, 0);
                }
                text_rows_start(now, done + 1);
            }
            else if (off != tx_offset)
            {
                tx_offset = off;
                if (!covered)
                {
                    draw_text_row(tx_row, off);
                }
            }
        }

        if (has_info_row() && !toast_on)
        {
            if (istate == 0)
            {
                int off = mq.offset(now);
                if (off != last_offset)
                {
                    last_offset = off;
                    draw_info_row(now, 0, 0);
                }
                if (mq.finished(now))
                {
                    // next non-empty item
                    int n = item;
                    for (int k = 0; k < item_count(); k++)
                    {
                        n = (n + 1) % item_count();
                        if (!item_text(n).empty())
                        {
                            break;
                        }
                    }
                    if (n != item)
                    {
                        item_next = n;
                        istate = 1;
                        istate_t = now;
                    }
                    else
                    {
                        enter_item(item, now); // only one item: scroll it again
                    }
                }
            }
            else
            {
                const uint32_t dur = 300;
                uint32_t dt = now - istate_t;
                if (dt >= dur)
                {
                    enter_item(item_next, now);
                }
                else
                {
                    int p = (int)(dt * 256 / dur);         // 0..256
                    int e = 256 - ((256 - p) * (256 - p) >> 8); // ease out
                    int k = (24 * e) >> 8;
                    draw_info_row(now, -k, 24 - k);
                }
            }
        }

        if (!has_time_row())
        {
            return;
        }
        bool blink = tm.paused && ((now / 500) & 1);
        if (time_dirty || tm.elapsed_s != last_elapsed || blink != last_blink || tm.paused != last_paused ||
            tm.seeking != last_seeking)
        {
            draw_time(tm, now);
        }
    }

    void Player::art_done(bool drawn)
    {
        art_wanted = false;
        if (!drawn)
        {
            // no picture: a vinyl record that turns while the music plays
            disc_on = true;
            disc_render(art_rect(), disc_angle, false);
        }
    }

    // ---- explorer -----------------------------------------------------------

    static std::string lower_ext(const std::string &name)
    {
        size_t p = name.find_last_of('.');
        if (p == std::string::npos)
        {
            return "";
        }
        std::string e = name.substr(p + 1);
        for (auto &ch : e)
        {
            if (ch >= 'A' && ch <= 'Z')
            {
                ch = ch - 'A' + 'a';
            }
        }
        return e;
    }

    EntryKind entry_kind(const std::string &name, bool is_dir)
    {
        if (is_dir)
        {
            return entry_dir;
        }
        std::string e = lower_ext(name);
        if (e == "flac" || e == "wav" || e == "mp3" || e == "aac" || e == "opus" || e == "m4a" || e == "m4b")
        {
            return entry_audio;
        }
        if (e == "jpg" || e == "jpeg" || e == "png" || e == "bmp")
        {
            return entry_image;
        }
        if (e == "m3u" || e == "m3u8")
        {
            return entry_playlist;
        }
        return entry_other;
    }

    void explorer_header(const std::string &path_in, int sel, int total)
    {
        std::string path;
        for (char ch : path_in)
        {
            if (ch == '/' && !path.empty() && path.back() == '/')
            {
                continue;
            }
            path += ch;
        }
        if (path.empty() || path == "/")
        {
            path = "SD";
        }
        else if (path[0] == '/')
        {
            path = path.substr(1);
        }
        int y = status_h;
        Canvas c = begin(0, y, screen_w, 24, col::bg);
        char cnt[24];
        cnt[0] = 0;
        if (total > 0)
        {
            snprintf(cnt, sizeof(cnt), "%d/%d", sel + 1, total);
        }
        int cw = str_width(cnt, 16);
        draw_str(c, 232 - cw, y + 4, cnt, 16, col::text3);
        icon(c, icon_folder, 8, y + 5, 15, col::amber);
        Text t;
        t.set(path);
        int x1 = 232 - cw - 8;
        int box = x1 - 28;
        int w = text_width(t, 16);
        boxed_text(c, 28, x1, y + 4, t, 16, col::text2, w > box ? (w - box) : 0, col::bg);
        hline(c, 6, y + 23, 228, col::line);
        end(c);
    }

    int explorer_text_width(const std::string &name)
    {
        return str_width(name, font_main);
    }

    static void explorer_scrollbar(Canvas &c, int top, int total)
    {
        if (total <= explorer_rows)
        {
            return;
        }
        int h = explorer_rows * explorer_row_h;
        int th = h * explorer_rows / total;
        if (th < 14)
        {
            th = 14;
        }
        int ty = explorer_y + (h - th) * top / (total - explorer_rows);
        fill_rect(c, 236, explorer_y, 2, h, col::panel);
        fill_rrect(c, 235, ty, 4, th, 2, col::text3);
    }

    void explorer_row(int row, const std::string &name, EntryKind kind, bool selected, int scroll_px, int top, int total)
    {
        int y = explorer_y + row * explorer_row_h;
        Canvas c = begin(0, y, screen_w, explorer_row_h, col::bg);
        uint16_t rowbg = col::bg;
        if (selected)
        {
            rowbg = col::panel2;
            fill_rrect(c, 4, y + 1, 228, explorer_row_h - 2, 6, rowbg);
            fill_rrect(c, 4, y + 4, 3, explorer_row_h - 8, 1, col::accent);
        }
        const uint16_t kc[5] = {col::amber, col::accent, col::blue, col::accent, col::text3};
        static const Icon ki[5] = {icon_folder, icon_note, icon_image, icon_playlist, icon_file};
        icon(c, ki[kind], 12, y + 3, 15, kc[kind]);
        Text t;
        t.set(name);
        boxed_text(c, 34, 34 + explorer_text_box, y + 1, t, font_main, selected ? col::text : blend(col::text2, col::text, 150), scroll_px, rowbg);
        explorer_scrollbar(c, top, total);
        end(c);
    }

    void explorer_clear_rows(int from_row)
    {
        if (from_row < explorer_rows)
        {
            compose(explorer_y + from_row * explorer_row_h, screen_h, col::bg, [](Canvas &) {});
        }
    }

    void explorer_empty()
    {
        compose(explorer_y, screen_h, col::bg, [](Canvas &c) {
            draw_str_center(c, 120, explorer_y + 40, "(空のフォルダ)", 18, col::text3);
        });
    }

    // ---- home -----------------------------------------------------------------

    struct HomeEntry
    {
        const char *label;
        const char *sub;
        Icon ic;
    };
    static const HomeEntry home_entries[home_count] = {
        {"Explorer", "SDカードから再生", icon_folder},
        {"USB-DAC", "PCやスマホから再生", icon_usb},
        {"音質", "EQ・クロスフィードなど", icon_wave},
        {"DAC", "DACのフィルター", icon_sliders},
        {"System", "設定・情報・更新", icon_gear},
    };

    void home_card(int i, bool selected)
    {
        int y = 26 + i * 43;
        Canvas c = begin(6, y, 228, 39, col::bg);
        if (selected)
        {
            frame_rrect(c, 8, y, 224, 39, 9, 2, col::accent, col::accent_dark);
        }
        else
        {
            fill_rrect(c, 8, y, 224, 39, 9, col::panel);
        }
        icon(c, home_entries[i].ic, 19, y + 8, 23, selected ? col::accent : col::text2);
        draw_str(c, 56, y + 1, home_entries[i].label, 18, col::text);
        draw_str(c, 56, y + 21, home_entries[i].sub, 14, selected ? col::text2 : col::text3);
        icon(c, icon_right, 208, y + 13, 13, selected ? col::accent : col::line);
        end(c);
    }

    void home_draw(int sel)
    {
        clear_body();
        for (int i = 0; i < home_count; i++)
        {
            home_card(i, i == sel);
        }
    }

    // ---- information screens --------------------------------------------------

    void clear_body()
    {
        compose(status_h, screen_h, col::bg, [](Canvas &) {});
    }

    static std::string usb_dac, usb_mode;
    static int usb_bits = 0, usb_rate = 0, usb_vol = 0;
    static bool usb_nomem = false;
    static std::string usb_diag; // state of the stream, for reports

    static void usb_compose(int y0, int y1)
    {
        compose(y0, y1, col::bg, [&](Canvas &c) {
            icon(c, icon_usb, 100, 30, 40, col::accent);
            draw_str_center(c, 120, 76, "USB-DAC", font_main, col::text);
            std::string d = usb_dac + (usb_mode.empty() ? "" : "  " + usb_mode);
            draw_str_center(c, 120, 100, d, 16, col::text2);
            fill_rrect(c, 10, 124, 220, 52, 12, col::panel);
            if (usb_nomem)
            {
                draw_str_center(c, 120, 140, "メモリ不足", font_main, col::red);
            }
            else if (usb_bits > 0 && usb_rate > 0)
            {
                std::string f = std::to_string(usb_bits) + "bit / " + rate_string(usb_rate);
                int size = str_width(f, 24) > 200 ? font_main : 24;
                draw_str_center(c, 120, 150 - size / 2, f, size, col::accent);
            }
            else
            {
                draw_str_center(c, 120, 141, "PC・スマホからの再生待ち", 18, col::text3);
            }
            if (!usb_diag.empty())
            {
                size_t nl = usb_diag.find('\n');
                if (nl == std::string::npos)
                {
                    draw_str_center(c, 120, 178, usb_diag, 12, col::text3);
                }
                else
                {
                    draw_str_center(c, 120, 164, usb_diag.substr(0, nl), 12, col::text3);
                    draw_str_center(c, 120, 178, usb_diag.substr(nl + 1), 12, col::text3);
                }
            }
            // volume
            icon(c, usb_vol == 0 ? icon_mute : icon_speaker, 14, 194, 18, col::text2);
            fill_rrect(c, 40, 200, 150, 6, 3, col::line);
            int fw = 150 * usb_vol / 100;
            if (fw > 0)
            {
                fill_rrect(c, 40, 200, fw < 6 ? 6 : fw, 6, 3, col::accent);
            }
            draw_str_right(c, 228, 192, std::to_string(usb_vol), font_main, col::text);
        });
    }

    void usb_draw(const std::string &dac_name, const std::string &mode, int bits, int rate, int volume, bool no_memory)
    {
        usb_dac = dac_name;
        usb_mode = mode;
        usb_bits = bits;
        usb_rate = rate;
        usb_vol = volume;
        usb_nomem = no_memory;
        usb_compose(status_h, screen_h);
    }

    void usb_format(int bits, int rate, bool no_memory)
    {
        usb_bits = bits;
        usb_rate = rate;
        usb_nomem = no_memory;
        usb_compose(120, 180);
    }

    void usb_diagnosis(const std::string &text)
    {
        if (text != usb_diag)
        {
            usb_diag = text;
            usb_compose(text.find('\n') == std::string::npos ? 176 : 124, 190);
        }
    }

    void usb_volume(int volume)
    {
        usb_vol = volume;
        usb_compose(188, 218);
    }

    // ---- the note line under a list (one line, scrolls when long) ----
    static const int note_y = 197, note_x0 = 8, note_x1 = 232;
    static const int note_size = 16;
    static std::string note_text;
    static int note_w = 0, note_offset = 0;
    static uint32_t note_start = 0; // 0: starts at the next tick

    static void note_paint(Canvas &c)
    {
        if (note_text.empty())
        {
            return;
        }
        Text t;
        t.set(note_text);
        boxed_text(c, note_x0, note_x1, note_y, t, note_size, col::text2, note_offset, col::bg);
    }

    // the note for the line: a new one starts from its beginning; the same
    // one keeps scrolling (the System screen is drawn again every 2 s)
    static void note_set(const std::string &s)
    {
        if (s != note_text)
        {
            note_text = s;
            note_w = str_width(s, note_size);
            note_offset = 0;
            note_start = 0;
        }
    }

    void list_note_tick(uint32_t now)
    {
        const int avail = note_x1 - note_x0;
        if (note_text.empty() || note_w <= avail)
        {
            return;
        }
        if (note_start == 0)
        {
            note_start = now ? now : 1;
            return;
        }
        // 1.5 s still, then 32 px/s to the end, 2.5 s still on the end,
        // back to the start
        const uint32_t hold_start = 1500, hold_end = 2500, travel = (uint32_t)(note_w - avail);
        const uint32_t move_ms = travel * 1000 / 32;
        uint32_t t = (now - note_start) % (hold_start + move_ms + hold_end);
        int off = (t < hold_start) ? 0 : (t < hold_start + move_ms) ? (int)((t - hold_start) * 32 / 1000) : (int)travel;
        if (off == note_offset)
        {
            return;
        }
        note_offset = off;
        compose(note_y - 1, note_y + note_size + 2, col::bg, [&](Canvas &c) { note_paint(c); });
    }

    void dac_menu_draw(const std::string &dac_name, const std::vector<MenuItem> &items, int sel, const std::string &hint)
    {
        const int item_h = 36;
        const int y0 = 50;
        int visible = 4; // the note line and the key guide below
        note_set((sel >= 0 && sel < (int)items.size()) ? items[sel].note : "");
        int first = 0;
        if ((int)items.size() > visible && sel >= visible)
        {
            first = sel - visible + 1;
        }
        compose(status_h, screen_h, col::bg, [&](Canvas &c) {
            icon(c, icon_sliders, 8, 26, 18, col::accent);
            draw_str(c, 32, 24, "DAC", font_main, col::text);
            Text t;
            t.set(dac_name);
            int w = text_width(t, 16);
            draw_text(c, 232 - w, 28, t, 16, col::text2);
            hline(c, 6, 47, 228, col::line);
            if (items.empty())
            {
                draw_str_center(c, 120, 120, "調整できる項目はありません", 16, col::text3);
                return;
            }
            for (int i = first; i < (int)items.size() && i < first + visible; i++)
            {
                int y = y0 + (i - first) * item_h;
                bool s = i == sel;
                if (s)
                {
                    fill_rrect(c, 4, y + 1, 232, item_h - 2, 8, col::panel2);
                    fill_rrect(c, 4, y + 8, 3, item_h - 16, 1, col::accent);
                }
                draw_str(c, 16, y + 1, items[i].name, 16, s ? col::text2 : col::text3);
                Text v;
                v.set(items[i].value);
                boxed_text(c, 16, 186, y + 17, v, 18, s ? col::text : col::text2, 0, s ? col::panel2 : col::bg);
                if (s)
                {
                    icon(c, icon_left, 190, y + 12, 14, col::accent);
                    icon(c, icon_right, 214, y + 12, 14, col::accent);
                }
            }
            hline(c, 6, note_y - 3, 228, col::line);
            note_paint(c);
            draw_str_center(c, 120, 222, hint, 16, col::text3);
        });
    }

    void geq_draw(const std::vector<GeqBar> &bars, int sel, const std::string &title,
                  const std::vector<std::string> &fields, int field, const std::string &hint)
    {
        const int gx0 = 8, gx1 = 232;         // graph
        const int gy0 = 54, gy1 = 166;        // +12 .. -12 dB
        const int zero = (gy0 + gy1) / 2;
        const int n = (int)bars.size();
        const int slot = n > 0 ? (gx1 - gx0) / n : 1;
        const int bw = slot * 5 / 9 < 6 ? 6 : slot * 5 / 9;
        auto gy = [&](int tenth) { return zero - tenth * (gy1 - gy0) / 240; };
        compose(status_h, screen_h, col::bg, [&](Canvas &c) {
            icon(c, icon_sliders, 8, 26, 18, col::accent);
            draw_str(c, 32, 24, "カスタムEQ", font_main, col::text);
            draw_str_right(c, 232, 28, title, 16, col::text2);
            // grid: 0, +-6, +-12 dB
            for (int g = -120; g <= 120; g += 60)
            {
                hline(c, gx0, gy(g), gx1 - gx0, g == 0 ? col::text3 : col::line);
            }
            for (int i = 0; i < n; i++)
            {
                int cx = gx0 + slot * i + slot / 2;
                int y = gy(bars[i].gain);
                int top = y < zero ? y : zero, h = y < zero ? zero - y : y - zero;
                uint16_t color = (i == sel) ? col::accent : col::accent_dim;
                if (i == sel)
                {
                    fill_rect(c, cx - slot / 2 + 1, gy0 - 4, slot - 2, gy1 - gy0 + 8, col::panel);
                    hline(c, gx0, zero, gx1 - gx0, col::text3);
                }
                fill_rect(c, cx - bw / 2, top, bw, h < 2 ? 2 : h, color);
                fill_rect(c, cx - bw / 2 - 1, y - 1, bw + 2, 3, i == sel ? col::text : col::text2); // the level
                draw_str_center(c, cx, gy1 + 6, bars[i].label, 12, i == sel ? col::text : col::text3);
            }
            // values of the selected band; the one being changed highlighted
            int w = 0;
            for (size_t i = 0; i < fields.size(); i++)
            {
                w += str_width(fields[i], 16) + (i ? 10 : 0);
            }
            int x = 120 - w / 2;
            for (size_t i = 0; i < fields.size(); i++)
            {
                int fw = str_width(fields[i], 16);
                if ((int)i == field)
                {
                    fill_rrect(c, x - 4, 186, fw + 8, 22, 6, col::accent_dark);
                }
                draw_str(c, x, 189, fields[i], 16, (int)i == field ? col::text : col::text2);
                x += fw + 10;
            }
            draw_str_center(c, 120, 222, hint, 16, col::text3);
        });
    }

    void list_draw(const std::vector<ListItem> &items, int sel, int top, const std::string &hint)
    {
        // the note of the selected item, else of its section header
        std::string note;
        if (sel >= 0 && sel < (int)items.size())
        {
            note = items[sel].note;
            for (int i = sel - 1; note.empty() && i >= 0; i--)
            {
                if (items[i].kind == list_header)
                {
                    note = items[i].note;
                    break;
                }
            }
        }
        note_set(note);
        const int y0 = status_h + 2, rh = 24;
        compose(status_h, screen_h, col::bg, [&](Canvas &c) {
            for (int r = 0; r < list_rows; r++)
            {
                int i = top + r;
                if (i < 0 || i >= (int)items.size())
                {
                    break;
                }
                const ListItem &it = items[i];
                int y = y0 + r * rh;
                bool s = (i == sel);
                uint16_t rowbg = col::bg;
                if (s)
                {
                    rowbg = col::panel2;
                    fill_rrect(c, 4, y + 1, 228, rh - 2, 6, rowbg);
                    fill_rrect(c, 4, y + 5, 3, rh - 10, 1, col::accent);
                }
                if (it.kind == list_header)
                {
                    draw_str(c, 10, y + 5, it.label, 16, col::accent);
                    hline(c, 10 + str_width(it.label, 16) + 6, y + 13, 220 - str_width(it.label, 16) - 6, col::line);
                    continue;
                }
                if (it.kind == list_check)
                {
                    uint16_t box = it.checked ? col::accent : col::text3;
                    frame_rrect(c, 14, y + 4, 16, 16, 4, 2, box, it.checked ? col::accent : rowbg);
                    if (it.checked)
                    {
                        // tick mark
                        shade(c, 14, y + 4, 16, 16, col::bg, [](int X, int Y) {
                            auto segd = [](int u, int v, int ax, int ay, int bx, int by) {
                                int dx = bx - ax, dy = by - ay, px = u - ax, py = v - ay;
                                int dot = px * dx + py * dy, len2 = dx * dx + dy * dy;
                                if (dot < 0 || dot > len2)
                                {
                                    return false;
                                }
                                int64_t cr = (int64_t)px * dy - (int64_t)py * dx;
                                return cr * cr <= (int64_t)12 * 12 * len2;
                            };
                            return segd(X, Y, 28, 66, 56, 94) || segd(X, Y, 56, 94, 104, 40);
                        });
                    }
                    draw_str(c, 38, y + 3, it.label, font_main, s ? col::text : col::text2);
                    continue;
                }
                if ((it.kind == list_value) && (it.icon >= 0))
                {
                    // icon in place of the label, the value beside it
                    icon(c, (Icon)it.icon, 14, y + 4, 16, s ? col::accent : col::text3);
                    int avail = (s ? 200 : 226) - 40;
                    int size = (str_width(it.value, font_main) <= avail) ? font_main
                               : (str_width(it.value, 16) <= avail)     ? 16
                                                                        : 14;
                    draw_str(c, 40, y + (size == font_main ? 3 : (size == 16 ? 5 : 6)), it.value, size, s ? col::text : col::text2);
                    if (s)
                    {
                        icon(c, icon_left, 204, y + 6, 12, col::accent);
                        icon(c, icon_right, 218, y + 6, 12, col::accent);
                    }
                    continue;
                }
                if (it.kind == list_value)
                {
                    int xr = s ? 200 : 226;
                    // a long label is drawn smaller when the value would not fit
                    int lsize = font_main;
                    if (14 + str_width(it.label, font_main) + 8 + str_width(it.value, 16) > xr)
                    {
                        lsize = 16;
                    }
                    draw_str(c, 14, y + (lsize == font_main ? 3 : 5), it.label, lsize, s ? col::text : col::text2);
                    // a value that does not fit next to the label is shortened
                    std::string value = it.value;
                    int avail = xr - (14 + str_width(it.label, lsize) + 8);
                    if (str_width(value, 16) > avail)
                    {
                        const std::string dots = "…";
                        while (!value.empty() && str_width(value + dots, 16) > avail)
                        {
                            // one UTF-8 character: continuation bytes, then the first byte
                            uint8_t b;
                            do
                            {
                                b = (uint8_t)value.back();
                                value.pop_back();
                            } while (!value.empty() && ((b & 0xC0) == 0x80));
                        }
                        value += dots;
                    }
                    int vw = str_width(value, 16);
                    draw_str(c, xr - vw, y + 5, value, 16, col::text);
                    if (it.swatch)
                    {
                        fill_circle8(c, (xr - vw - 12) * 8, (y + 12) * 8, 44, it.swatch);
                    }
                    if (s)
                    {
                        icon(c, icon_left, 204, y + 6, 12, col::accent);
                        icon(c, icon_right, 218, y + 6, 12, col::accent);
                    }
                    continue;
                }
                if (it.kind == list_action)
                {
                    draw_str(c, 14, y + 3, it.label, font_main, s ? col::text : col::text2);
                    icon(c, icon_right, 214, y + 6, 12, s ? col::accent : col::text3);
                    continue;
                }
                // info
                draw_str(c, 14, y + 5, it.label, 16, col::text3);
                Text v;
                v.set(it.value);
                int vw = text_width(v, 16);
                draw_text(c, 226 - vw, y + 5, v, 16, col::text);
            }
            // scroll bar
            if ((int)items.size() > list_rows)
            {
                int h = list_rows * rh;
                int th = h * list_rows / (int)items.size();
                int ty = y0 + (h - th) * top / ((int)items.size() - list_rows);
                fill_rect(c, 236, y0, 2, h, col::panel);
                fill_rrect(c, 235, ty, 4, th, 2, col::text3);
            }
            hline(c, 6, note_y - 3, 228, col::line);
            note_paint(c);
            draw_str_center(c, 120, 222, hint, 16, col::text3);
        });
    }

    void guide_draw(const std::string &text)
    {
        compose(screen_h - 26, screen_h, col::bg, [&](Canvas &c) {
            fill_rrect(c, 4, screen_h - 25, 232, 24, 8, col::panel2);
            draw_str_center(c, 120, screen_h - 21, text, 16, col::text);
        });
    }

    void dialog_draw(Icon ic, const std::string &text, uint16_t color)
    {
        const int w = 184, h = 56, x = (screen_w - w) / 2, y = 92;
        // only the box is sent: the screen around it stays as it is
        const int step = strip_pixels / w;
        for (int yy = y; yy < y + h; yy += step)
        {
            int hh = (y + h - yy) < step ? (y + h - yy) : step;
            Canvas c = begin(x, yy, w, hh, col::bg);
            // square outer corners: the box is sent whole, so a rounded
            // corner would show the background colour over the screen
            fill_rect(c, x, y, w, h, col::line);
            fill_rect(c, x + 2, y + 2, w - 4, h - 4, col::panel2);
            icon(c, ic, x + 16, y + 16, 24, color);
            draw_str(c, x + 52, y + (h - 16) / 2 - 1, text, font_main, col::text);
            end(c);
        }
    }

    void message_draw(Icon ic, const std::string &title, const std::string &sub, uint16_t color)
    {
        compose(status_h, screen_h, col::bg, [&](Canvas &c) {
            icon(c, ic, 96, 64, 48, color);
            draw_str_center(c, 120, 128, title, font_main, col::text);
            draw_str_center(c, 120, 156, sub, 16, col::text3);
        });
    }
}
