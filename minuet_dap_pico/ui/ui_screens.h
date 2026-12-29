// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Bunaudio (bunashimezy)
/*
 * Screens of the player, drawn with ui_gfx. Portable (no Pico SDK), so the
 * same code renders previews on a PC.
 */
#pragma once

#include "lyrics.h"
#include "ui_gfx.h"
#include <string>
#include <vector>

namespace ui
{
    // ---- layout -----------------------------------------------------------
    constexpr int status_h = 22;
    constexpr int time_row_y = 218; // elapsed / progress / total, both views
    constexpr int time_row_h = 22;

    struct Rect
    {
        int x, y, w, h;
    };
    constexpr Rect art_small = {6, 26, 112, 112};  // detail view
    constexpr Rect art_large = {35, 24, 170, 170}; // artwork view
    constexpr Rect art_full = {13, 25, 214, 214};  // artwork only

    // player screen layouts, cycled with a key
    enum ViewMode
    {
        view_standard, // artwork with format details and title / artist / album
        view_large,    // large artwork with a scrolling info line
        view_art,      // artwork only
        view_text,     // text information only
        view_spectrum, // spectrum analyser with the info line
        view_lyrics,   // lyrics that move with the music
        view_modes,
    };
    const char *view_name(ViewMode m);

    constexpr int spectrum_styles = 23; // at most 23: the mask is saved as 7 digits
    constexpr uint32_t spectrum_default_mask = 0x1F; // the first five

    // ---- status bar -----------------------------------------------------
    enum PlayState
    {
        st_stop,
        st_play,
        st_pause,
    };

    struct Status
    {
        PlayState play = st_stop;
        int mode = 0; // 0 normal, 1 repeat one, 2 repeat folder, 3 repeat all,
                      // 4 shuffle folder, 5 shuffle all
        bool sd_error = false;
        bool hold = false; // keys locked (Model B slide switch)
        bool usb = false;
        int volume = 0;
        int vbat_mv = 0;
        bool vol_highlight = false;
        // charge control (MINUET DAP PICO board): ChargeState of charger.h,
        // 0 = not on this board
        int charge = 0;
        bool blink = false; // charging: the bolt is shown every other second
    };
    void draw_status(const Status &s);

    // ---- horizontal scrolling of a text that does not fit -----------------
    struct Marquee
    {
        int text_w = 0, box_w = 0;
        uint32_t t0 = 0;
        int hold_start = 1200, hold_end = 1800, speed = 40; // ms, ms, px/s
        void start(int text_width, int box_width, uint32_t now);
        bool fits() const { return text_w <= box_w; }
        int offset(uint32_t now) const;   // current scroll position
        bool finished(uint32_t now) const; // scrolled to the end and held
        uint32_t duration() const;
    };

    // ---- player screen ----------------------------------------------------
    struct TrackInfo
    {
        std::string title, album, artist;
        std::string codec; // "FLAC", "WAV", ...
        std::string file;  // file name
        int bits = 0;
        int rate = 0;
        int index = 0, count = 0; // 1 based
    };

    struct TimeInfo
    {
        int elapsed_s = 0;
        int duration_s = 0;
        bool paused = false;
        bool seeking = false;
        bool stopped = false;
    };

    std::string rate_string(int rate);
    std::string time_string(int s);

    class Player
    {
    public:
        // new track or screen entered: detail view, artwork requested
        void show(const TrackInfo &t, uint32_t now, const TimeInfo &tm);
        // redraw everything in the current view (e.g. after the display
        // was switched on again)
        void redraw(uint32_t now, const TimeInfo &tm);
        void next_view(uint32_t now, const TimeInfo &tm); // cycle the ViewMode
        void set_spectrum_styles(uint32_t mask);            // styles shown in the spectrum view
        // view kept on the card (mode = ViewMode, style = spectrum style)
        void restore_view(int mode, int style);
        ViewMode view() const { return vmode; }
        bool spectrum_on() const { return vmode == view_spectrum; }
        int spectrum_style() const { return spec_style; }
        // one frame of the spectrum view (levels / peaks 0..255 per band)
        void spectrum_frame(const uint8_t *levels, const uint8_t *peaks, int bands);
        // lyrics view: the caller loads the lyrics of the track when they are
        // wanted (read = nullptr: there is no file) and then draws the frames
        bool lyrics_on() const { return vmode == view_lyrics; }
        bool lyrics_wanted() const { return lyrics_on() && !lyrics_ready; }
        void set_lyrics_size(int size); // 0 no lyrics view, 1 .. lyrics_sizes
        int lyrics_size() const { return lyrics_size_v; }
        LyricsKind load_lyrics(lyrics_read_fn read, void *ctx, lyrics_sjis_fn sjis);
        void lyrics_draw(const LyricsPulse &p, uint32_t now);
        // animations, view change, time row; call often (light = only the
        // parts that do not touch the artwork area, used while it is drawn)
        void tick(uint32_t now, const TimeInfo &tm, bool light = false);
        void force_time() { time_dirty = true; }

        // interactive feedback, shown in place of a text row for a moment
        void toast_volume(int volume, uint32_t now);
        void toast_message(Icon ic, const std::string &text, uint16_t color, uint32_t now);

        // artwork: the caller draws it into art_rect() when art_wanted
        bool art_wanted = false;
        Rect art_rect() const { return vmode == view_art ? art_full : (large ? art_large : art_small); }
        void art_done(bool drawn); // false: no picture, draw the placeholder

    private:
        TrackInfo info;
        Text t_title, t_album, t_artist, t_format, t_track, t_file;
        ViewMode vmode = view_standard;
        int spec_style = 0;
        uint32_t spec_mask = spectrum_default_mask;
        // vinyl record shown when there is no artwork
        bool disc_on = false;
        int disc_angle = 0;
        uint32_t disc_t = 0;
        bool large = false;
        bool lyrics_ready = false; // loaded (or known to be missing) for this track
        bool lyrics_shown = false; // the note that there are none
        int lyrics_size_v = 2;

        // text view: one long row scrolls at a time
        int tx_row = -1;
        Marquee tx_mq;
        int tx_offset = 0;
        const Text &text_row_text(int r) const;
        void draw_text_row(int r, int offset);
        void text_rows_start(uint32_t now, int from);
        bool has_time_row() const { return vmode != view_art; }
        bool has_info_row() const { return vmode == view_large || vmode == view_spectrum; }
        uint32_t view_t = 0;
        bool auto_switch_done = false;

        // info row (artwork view)
        int item = 0;
        int item_next = 0;
        int istate = 0; // 0 hold / scroll, 1 transition
        uint32_t istate_t = 0;
        Marquee mq;
        int last_offset = -1;

        // toast
        bool toast_on = false;
        uint32_t toast_end = 0;
        int toast_kind = 0;
        Icon toast_icon = icon_note;
        std::string toast_text;
        uint16_t toast_color = 0;
        int toast_level_v = 0;

        // time row
        bool time_dirty = true;
        int last_elapsed = -1;
        bool last_blink = false;
        bool last_paused = false;
        bool last_seeking = false;

        int item_count() const;
        const Text &item_text(int i) const;
        Icon item_icon(int i) const;
        uint16_t item_color(int i) const;
        void draw_body();
        void draw_badges();
        void draw_detail_rows();
        void draw_detail_row(int row, int offset = 0);
        const Text &detail_text(int row) const;
        void detail_rows_start(uint32_t now, int from);
        int dt_row = -1;   // standard view: the row that scrolls
        int dt_offset = 0;
        Marquee dt_mq;
        void draw_info_row(uint32_t now, int y_shift_old, int y_shift_new);
        void draw_info_item(Canvas &c, int i, int y, int offset);
        void draw_time(const TimeInfo &tm, uint32_t now);
        void draw_toast();
        void restore_toast_row(uint32_t now);
        int toast_row_y() const;
        void enter_item(int i, uint32_t now);
        void layout(uint32_t now, const TimeInfo &tm);
    };

    const char *spectrum_style_name(int style);
    int spectrum_style_at(int pos);           // the style at a place of the list
    const char *spectrum_group_name(int pos); // what kind of styles stand there
    // needle positions (0..1024, see spectrum::vu_pos) for the meter style
    void set_vu(int pos_l, int pos_r, bool peak_l, bool peak_r);
    void set_wave(const int16_t *samples, int n);                // oscilloscope
    void set_stereo(const int16_t *mid, const int16_t *side, int n); // goniometer
    void set_transport(int elapsed_s, int duration_s, bool playing);  // tape deck
    void set_lr(int rms_l, int rms_r, int peak_l, int peak_r);   // level meter, 0..1024
    void draw_spectrum(const uint8_t *levels, const uint8_t *peaks, int bands, int style);

    // ---- explorer -----------------------------------------------------------
    enum EntryKind
    {
        entry_dir,
        entry_audio,
        entry_image,
        entry_playlist,
        entry_other,
    };
    constexpr int explorer_rows = 9;
    constexpr int explorer_row_h = 21;
    constexpr int explorer_y = 46;
    EntryKind entry_kind(const std::string &name, bool is_dir);
    void explorer_header(const std::string &path, int sel, int total);
    // row 0..explorer_rows-1; scroll_px shifts a long name to the left
    void explorer_row(int row, const std::string &name, EntryKind kind, bool selected, int scroll_px, int top, int total);
    void explorer_clear_rows(int from_row);
    void explorer_empty();
    int explorer_text_width(const std::string &name);
    constexpr int explorer_text_box = 196;

    // ---- home -----------------------------------------------------------
    constexpr int home_count = 5; // Explorer, USB-DAC, 音質, DAC, System
    void home_draw(int sel);
    void home_card(int i, bool selected);

    // ---- information screens -----------------------------------------------
    void clear_body();
    void usb_draw(const std::string &dac_name, const std::string &mode, int bits, int rate, int volume, bool no_memory);
    void usb_format(int bits, int rate, bool no_memory);
    void usb_diagnosis(const std::string &text); // small line under the format
    void usb_volume(int volume);
    struct MenuItem
    {
        std::string name, value;
        std::string note; // one line under the list for the selected item (scrolls when long)
    };
    void dac_menu_draw(const std::string &dac_name, const std::vector<MenuItem> &items, int sel, const std::string &hint);
    // settings list (System screen)
    enum ListKind
    {
        list_header,
        list_value, // 4 / 6 change it
        list_check, // 4 / 5 / 6 toggle it
        list_info,
        list_action, // press to run it
    };
    struct ListItem
    {
        std::string label, value;
        ListKind kind = list_info;
        uint16_t swatch = 0; // list_value: colour dot when not 0
        bool checked = false;
        int icon = -1;       // list_value: an icon in place of the label (Icon)
        // one-line note shown under the list while this item (or, for a
        // header, an item of its section) is selected; scrolls when long
        std::string note;
    };
    constexpr int list_rows = 7;
    // the list, the note of the selected item and the key guide
    void list_draw(const std::vector<ListItem> &items, int sel, int top, const std::string &hint);
    // scrolls a note that is longer than the line (call it often while a
    // list or the DAC menu is shown)
    void list_note_tick(uint32_t now_ms);

    // graphic equalizer view of the custom bands: one bar per band (gain in
    // 0.1 dB, +-12 dB), the selected one with its values below; `field`: the
    // value the up / down keys change (index into fields)
    struct GeqBar
    {
        int gain;
        std::string label; // frequency under the bar
    };
    void geq_draw(const std::vector<GeqBar> &bars, int sel, const std::string &title,
                  const std::vector<std::string> &fields, int field, const std::string &hint);

    // key guide over the bottom of the screen (the screen is redrawn after)
    void guide_draw(const std::string &text);

    void message_draw(Icon ic, const std::string &title, const std::string &sub, uint16_t color);
    // a small box in the middle of the screen, over what is shown (e.g.
    // "保存中…"); the caller draws the screen again to remove it
    void dialog_draw(Icon ic, const std::string &text, uint16_t color);
}
