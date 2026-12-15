#include "ui_screens.h"

#include <cstdio>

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

        if (s.mode > 0 && s.mode <= 3)
        {
            static const char *names[4] = {"", "1", "DIR", "ALL"};
            int tw = str_width(names[s.mode], 16);
            int w = 6 + 12 + 3 + tw + 7;
            fill_rrect(c, x, 2, w, 18, 9, col::panel2);
            icon(c, icon_repeat, x + 6, 5, 12, col::accent);
            draw_str(c, x + 21, 3, names[s.mode], 16, col::text);
            x += w + 4;
        }
        if (s.sd_error)
        {
            int w = str_width("SD ERR", 16) + 14;
            fill_rrect(c, x, 2, w, 18, 9, col::red);
            draw_str(c, x + 7, 3, "SD ERR", 16, col::bg);
        }

        // battery
        int level;
        if (s.vbat_mv > 4400)
        {
            level = -1; // USB / external power
        }
        else
        {
            level = (s.vbat_mv - 3300) / 9;
            level = level < 0 ? 0 : (level > 100 ? 100 : level);
        }
        uint16_t bcol = level < 0 ? col::accent : (level < 15 ? col::red : (level < 35 ? col::amber : col::accent));
        battery(c, 210, 5, 25, 12, level, col::text2, bcol);
        char vb[12];
        snprintf(vb, sizeof(vb), "%d.%dV", s.vbat_mv / 1000, (s.vbat_mv % 1000) / 100);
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

    void draw_art_placeholder(const Rect &r)
    {
        compose(r.y, r.y + r.h, col::bg, [&](Canvas &c) {
            c.clip(r.x, r.y, r.x + r.w, r.y + r.h);
            fill_rrect(c, r.x, r.y, r.w, r.h, 8, col::panel);
            int s = r.w * 2 / 5;
            icon(c, icon_note, r.x + (r.w - s) / 2, r.y + (r.h - s) / 2, s, col::panel2);
        });
    }

    const char *view_name(ViewMode m)
    {
        static const char *n[view_modes] = {"標準表示", "ジャケット拡大", "ジャケットのみ", "文字情報", "スペクトラム"};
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
        layout(now, tm);
    }

    void Player::redraw(uint32_t now, const TimeInfo &tm)
    {
        toast_on = false;
        layout(now, tm);
    }

    void Player::next_view(uint32_t now, const TimeInfo &tm)
    {
        vmode = (ViewMode)((vmode + 1) % view_modes);
        toast_on = false;
        large = false;
        auto_switch_done = false;
        layout(now, tm);
        if (vmode != view_art)
        {
            toast_message(icon_right, view_name(vmode), col::text, now);
        }
    }

    void Player::set_view(bool large_view, uint32_t now, const TimeInfo &tm)
    {
        large = large_view;
        layout(now, tm);
    }

    void Player::layout(uint32_t now, const TimeInfo &tm)
    {
        view_t = now;
        large = (vmode == view_large);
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
        static const uint16_t cc[text_rows] = {col::text, col::accent, col::text2, col::amber, col::text2, col::text3};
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

    void draw_spectrum(const uint8_t *levels, const uint8_t *peaks, int bands)
    {
        int pitch = 216 / (bands > 0 ? bands : 1);
        int bw = pitch - 2;
        int x0 = (screen_w - pitch * bands) / 2 + 1;
        const uint16_t off = rgb(20, 25, 32);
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

    void Player::spectrum_frame(const uint8_t *levels, const uint8_t *peaks, int bands)
    {
        if (vmode == view_spectrum)
        {
            draw_spectrum(levels, peaks, bands);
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
        static const uint16_t cc[4] = {col::text, col::accent, col::text2, col::amber};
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
        else if (vmode == view_spectrum)
        {
            static const uint8_t zero[64] = {0};
            draw_spectrum(zero, zero, 24);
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

    void Player::draw_detail_row(int row)
    {
        int y = detail_row_y[row];
        Canvas c = begin(0, y, screen_w, 24, col::bg);
        const Text &t = row == 0 ? t_title : (row == 1 ? t_artist : t_album);
        uint16_t cc = row == 0 ? col::text : (row == 1 ? col::accent : col::text2);
        boxed_text(c, 8, 234, y + 2, t, font_main, cc, 0, col::bg);
        end(c);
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
        return has_info_row() ? info_row_y : detail_row_y[2];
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

    void Player::toast_level(Icon ic, int level, int levels, uint32_t now)
    {
        if (vmode == view_art)
        {
            return; // nothing may cover the artwork
        }
        toast_kind = 3;
        toast_icon = ic;
        toast_level_v = level;
        toast_levels = levels;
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
        else if (toast_kind == 2)
        {
            draw_str(c, 36, y + 2, toast_text, 18, toast_color);
        }
        else
        {
            int bx = 36, bw = 192;
            int sw = bw / (toast_levels > 0 ? toast_levels : 1);
            for (int i = 0; i < toast_levels; i++)
            {
                fill_rrect(c, bx + i * sw, y + 8, sw - 4, 8, 3, i < toast_level_v ? col::accent : col::line);
            }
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
        else if (vmode == view_standard)
        {
            draw_detail_row(2);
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
        (void)light; // the view changes only with the key (next_view)

        if (toast_on && (int32_t)(now - toast_end) >= 0)
        {
            toast_on = false;
            restore_toast_row(now);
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
            draw_art_placeholder(art_rect());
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
        if (e == "flac" || e == "wav" || e == "mp3" || e == "aac" || e == "opus" || e == "m4a")
        {
            return entry_audio;
        }
        if (e == "jpg" || e == "jpeg" || e == "png" || e == "bmp")
        {
            return entry_image;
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
        static const uint16_t kc[4] = {col::amber, col::accent, col::blue, col::text3};
        static const Icon ki[4] = {icon_folder, icon_note, icon_image, icon_file};
        icon(c, ki[kind], 12, y + 3, 15, kc[kind]);
        Text t;
        t.set(name);
        boxed_text(c, 34, 34 + explorer_text_box, y + 1, t, font_main, selected ? col::text : rgb(200, 206, 214), scroll_px, rowbg);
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
    static const HomeEntry home_entries[4] = {
        {"Explorer", "SDカードから再生", icon_folder},
        {"USB-DAC", "PCの音をこのDACで", icon_usb},
        {"DAC", "フィルター・音質調整", icon_sliders},
        {"System", "情報・アップデート", icon_gear},
    };

    void home_card(int i, bool selected)
    {
        int y = 28 + i * 52;
        Canvas c = begin(6, y, 228, 46, col::bg);
        if (selected)
        {
            frame_rrect(c, 8, y, 224, 46, 10, 2, col::accent, col::accent_dark);
        }
        else
        {
            fill_rrect(c, 8, y, 224, 46, 10, col::panel);
        }
        icon(c, home_entries[i].ic, 20, y + 10, 26, selected ? col::accent : col::text2);
        draw_str(c, 60, y + 2, home_entries[i].label, font_main, col::text);
        draw_str(c, 60, y + 26, home_entries[i].sub, 16, selected ? col::text2 : col::text3);
        icon(c, icon_right, 208, y + 16, 14, selected ? col::accent : col::line);
        end(c);
    }

    void home_draw(int sel)
    {
        clear_body();
        for (int i = 0; i < 4; i++)
        {
            home_card(i, i == sel);
        }
    }

    // ---- information screens --------------------------------------------------

    void clear_body()
    {
        compose(status_h, screen_h, col::bg, [](Canvas &) {});
    }

    static std::string sys_model, sys_version, sys_battery;
    static std::vector<KeyValue> sys_rows;
    static const int sys_panel_y = 76;

    static void system_compose(int y0, int y1)
    {
        int panel_h = 10 + (int)(sys_rows.size() + 1) * 24;
        compose(y0, y1, col::bg, [&](Canvas &c) {
            draw_str_center(c, 120, 28, sys_model, font_main, col::text);
            draw_str_center(c, 120, 52, sys_version, 16, col::text3);
            fill_rrect(c, 6, sys_panel_y, 228, panel_h, 10, col::panel);
            int y = sys_panel_y + 6;
            for (size_t i = 0; i <= sys_rows.size(); i++)
            {
                const std::string &k = i < sys_rows.size() ? sys_rows[i].key : std::string("Battery");
                const std::string &v = i < sys_rows.size() ? sys_rows[i].value : sys_battery;
                draw_str(c, 16, y + 3, k, 16, col::text3);
                draw_str_right(c, 226, y + 1, v, 18, i < sys_rows.size() ? col::text : col::accent);
                y += 24;
            }
            draw_str_center(c, 120, 220, "2/3長押しで書き換えモード", 16, col::text3);
        });
    }

    void system_draw(const std::string &model, const std::string &version, const std::vector<KeyValue> &rows,
                     const std::string &battery)
    {
        sys_model = model;
        sys_version = version;
        sys_rows = rows;
        if (sys_rows.size() > 4)
        {
            sys_rows.resize(4);
        }
        sys_battery = battery;
        system_compose(status_h, screen_h);
    }

    void system_battery(const std::string &battery)
    {
        sys_battery = battery;
        int y = sys_panel_y + 6 + (int)sys_rows.size() * 24;
        system_compose(y, y + 24);
    }

    static std::string usb_dac, usb_mode;
    static int usb_bits = 0, usb_rate = 0, usb_vol = 0;
    static bool usb_nomem = false;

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
                draw_str_center(c, 120, 141, "PCからの再生待ち", 18, col::text3);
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

    void usb_volume(int volume)
    {
        usb_vol = volume;
        usb_compose(188, 218);
    }

    void dac_menu_draw(const std::string &dac_name, const std::vector<MenuItem> &items, int sel)
    {
        const int item_h = 38;
        const int y0 = 50;
        int visible = 5;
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
                draw_str(c, 16, y + 2, items[i].name, 16, s ? col::text2 : col::text3);
                Text v;
                v.set(items[i].value);
                boxed_text(c, 16, 186, y + 18, v, 18, s ? col::text : col::text2, 0, s ? col::panel2 : col::bg);
                if (s)
                {
                    icon(c, icon_left, 190, y + 13, 14, col::accent);
                    icon(c, icon_right, 214, y + 13, 14, col::accent);
                }
            }
        });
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
