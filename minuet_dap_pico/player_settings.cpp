// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Bunaudio (bunashimezy)
/*
 * Settings on the SD card, folder .minuet_dap_pico/:
 *   file.txt / file2.txt   folder and index of the last track
 *   volume.txt, playing_mode.txt, usb_volume.txt, theme.txt, spectrum.txt
 *   hw_board.txt, hw_clock.txt, hw_fpga.txt (read before the DAC starts)
 *   digital_filter_<dac>.txt, dac_params_<dac>.txt
 *
 * A card write can keep the card busy for longer than the output buffer
 * lasts, so nothing is written while music plays (player_state_service),
 * except between two tracks changed with a key (player_state_save_now).
 */
#include "player_internal.h"
#include "playlist.h"

#include <cstdlib>
#include <cstring>

int parse_int(const char *text, int def, int lo, int hi)
{
    char *end = nullptr;
    long v = strtol(text, &end, 10);
    if (end == text || v < lo || v > hi)
    {
        return def;
    }
    return (int)v;
}

static string settings_file(const string &name)
{
    return pmp_path + "/" + name;
}

// first line of a settings file ("" if there is none)
static string read_text_file(const string &name)
{
    FIL f;
    char line[300] = {0};
    if (f_open(&f, settings_file(name).c_str(), FA_READ | FA_OPEN_EXISTING) != FR_OK)
    {
        return "";
    }
    f_gets(line, sizeof(line), &f);
    f_close(&f);
    string s = line; // a NUL ends the text (see write_text_file)
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r'))
    {
        s.pop_back();
    }
    return s;
}

// all lines of a text file of at most one sector (read_text_file: the first)
static string read_text_lines(const string &name)
{
    FIL f;
    UINT br = 0;
    char text[513];
    if (f_open(&f, settings_file(name).c_str(), FA_READ | FA_OPEN_EXISTING) != FR_OK)
    {
        return "";
    }
    if (f_read(&f, text, sizeof(text) - 1, &br) != FR_OK)
    {
        br = 0;
    }
    f_close(&f);
    text[br] = 0;
    return text;
}

static int read_number_file(const string &name, int def, int lo, int hi)
{
    string s = read_text_file(name);
    return s.empty() ? def : parse_int(s.c_str(), def, lo, hi);
}

// Text: one whole 512 byte sector written over the existing file, the rest
// filled with NUL. Recreating the file every time would free and allocate a
// cluster: several FAT / directory writes instead of one data sector.
static bool write_text_file(const string &name, const string &text)
{
    static char sector[512];
    FIL f;
    UINT bw = 0;
    memset(sector, 0, sizeof(sector));
    memcpy(sector, text.data(), text.size() < sizeof(sector) - 1 ? text.size() : sizeof(sector) - 1);
    if (f_open(&f, settings_file(name).c_str(), FA_WRITE | FA_OPEN_ALWAYS) != FR_OK)
    {
        return false;
    }
    bool ok = (f_write(&f, sector, sizeof(sector), &bw) == FR_OK) && (bw == sizeof(sector));
    if (f_size(&f) > sizeof(sector))
    {
        f_truncate(&f);
    }
    return (f_close(&f) == FR_OK) && ok;
}

// Numbers: a fixed 8 byte record over the existing file
static bool write_number_file(const string &name, int value)
{
    FIL f;
    UINT bw = 0;
    char text[16];
    snprintf(text, sizeof(text), "%-7d\n", value);
    if (f_open(&f, settings_file(name).c_str(), FA_WRITE | FA_OPEN_ALWAYS) != FR_OK)
    {
        return false;
    }
    bool ok = (f_write(&f, text, 8, &bw) == FR_OK) && (bw == 8);
    if (f_size(&f) > 8)
    {
        f_truncate(&f);
    }
    ok = (f_close(&f) == FR_OK) && ok;
    return ok;
}

// ---------------------------------------------------------------------------
// start-up
// ---------------------------------------------------------------------------

// the track that played last: resumed (paused) at start-up
static void restore_last_track(const string &path, int index)
{
    if (is_playlist_name(path))
    {
        vector<string> tracks;
        if (!playlist_load(path, tracks) || index < 0 || index >= (int)tracks.size())
        {
            return;
        }
        getDirectoryList *list = new getDirectoryList; // the explorer shows the playlist's folder
        list->path = path_dir(path);
        list->update();
        get_directory_list = list;
        playlist_file = path;
        music_path = "";
        musics.swap(tracks);
        music_select = (uint16_t)index;
        file_exist = true;
        return;
    }
    getDirectoryList *list = new getDirectoryList;
    list->path = path;
    list->update();
    bool ok = index >= 0 && index < (int)list->name_list.size() && !list->is_dir[index];
    if (!ok)
    {
        delete list; // the file is gone: start at the home screen
        return;
    }
    get_directory_list = list;
    music_path = path;
    musics = list->name_list;
    music_select = (uint16_t)index;
    file_exist = true;
}

bool settings_load_at_boot()
{
    DIR d;
    if (f_opendir(&d, pmp_path.c_str()) != FR_OK)
    {
        // first start with this card: defaults, create the folder
        return f_mkdir(pmp_path.c_str()) == FR_OK;
    }
    f_closedir(&d);

    string last_path = read_text_file(pmp_file);
    int last_index = read_number_file(pmp_file2, -1, 0, 65535);
    if (!last_path.empty() && last_index >= 0)
    {
        restore_last_track(last_path, last_index);
    }
    volume = (uint8_t)read_number_file(pmp_vol, volume, 0, 100);
    read_digital_filter();
    playing_mode = read_number_file(pmp_playing_mode, playing_mode, 0, playing_mode_num - 1);
    return true;
}

// ---------------------------------------------------------------------------
// DAC settings: digital filter and extra parameters (THD compensation ...)
// ---------------------------------------------------------------------------
int dac_param_values[DAC_PARAM_MAX] = {0};

static string dac_params_name()
{
    string name = dac1->get_digital_filter_text_name(); // digital_filter_<dac>.txt
    const string prefix = "digital_filter_";
    if (name.compare(0, prefix.size(), prefix) == 0)
    {
        name = name.substr(prefix.size());
    }
    return "dac_params_" + name;
}

static bool ui_pending = false, ui_quiet = false, hw_pending = false, dac_pending = false;
static UiSettings ui_pending_v;

// what the card holds: nothing is written when a DAC screen was only looked at
static bool dac_saved_known = false;
static int dac_saved_filter = -1;
static int dac_saved_params[DAC_PARAM_MAX] = {0};

static void dac_settings_on_card()
{
    dac_saved_known = true;
    dac_saved_filter = digital_filter;
    memcpy(dac_saved_params, dac_param_values, sizeof(dac_saved_params));
}

void read_digital_filter()
{
    if (dac_pending)
    {
        return; // changed while music played, not written yet: the card is older
    }
    int filters = dac1->get_digital_filter_num();
    if (filters > 0)
    {
        digital_filter = read_number_file(dac1->get_digital_filter_text_name(), -1, 0, filters - 1);
    }

    int n = dac1->get_param_num();
    for (int i = 0; i < DAC_PARAM_MAX; i++)
    {
        dac_param_values[i] = (i < n) ? dac1->get_param_default(i) : 0;
    }
    FIL f;
    if (n > 0 && f_open(&f, settings_file(dac_params_name()).c_str(), FA_READ | FA_OPEN_EXISTING) == FR_OK)
    {
        char line[32];
        int i = 0;
        for (; i < n && i < DAC_PARAM_MAX && f_gets(line, sizeof(line), &f); i++)
        {
            dac_param_values[i] = parse_int(line, dac1->get_param_default(i), dac1->get_param_min(i), dac1->get_param_max(i));
        }
        for (; i < n && i < DAC_PARAM_MAX; i++)
        {
            // an older file: one value was used for both channels
            int left = dac1->get_param_left_of(i);
            if (left >= 0)
            {
                dac_param_values[i] = dac_param_values[left];
            }
        }
        f_close(&f);
    }
    dac_settings_on_card();
}

static bool write_digital_filter()
{
    bool ok = true;
    if (dac1->get_digital_filter_num() > 0)
    {
        ok = write_number_file(dac1->get_digital_filter_text_name(), digital_filter);
    }
    int n = dac1->get_param_num();
    FIL f;
    if (n > 0)
    {
        if (f_open(&f, settings_file(dac_params_name()).c_str(), FA_WRITE | FA_CREATE_ALWAYS) != FR_OK)
        {
            return false;
        }
        string text;
        for (int i = 0; i < n && i < DAC_PARAM_MAX; i++)
        {
            text += to_string(dac_param_values[i]) + "\n";
        }
        UINT bw = 0;
        ok = (f_write(&f, text.data(), text.size(), &bw) == FR_OK) && (bw == text.size()) && ok;
        ok = (f_close(&f) == FR_OK) && ok;
    }
    if (ok)
    {
        dac_settings_on_card();
    }
    return ok;
}

void apply_dac_settings()
{
    I2cLock lock;
    if (digital_filter >= 0)
    {
        dac1->set_digital_filter(digital_filter);
    }
    for (int i = 0; i < dac1->get_param_num() && i < DAC_PARAM_MAX; i++)
    {
        dac1->set_param(i, dac_param_values[i]);
    }
}

// ---------------------------------------------------------------------------
// USB-DAC volume, colour theme, spectrum styles (core1)
// ---------------------------------------------------------------------------
static const int usb_default_volume = 50;
static const char *usb_volume_name = "usb_volume.txt";

int usb_volume_load()
{
    // a player volume change that is not saved yet is saved first
    if (volume_write)
    {
        volume_write = false;
        write_number_file(pmp_vol, volume);
    }
    return read_number_file(usb_volume_name, usb_default_volume, 0, 100);
}

bool usb_volume_save(int v)
{
    f_mkdir(pmp_path.c_str());
    // written, and reads back the same
    return write_number_file(usb_volume_name, v) && (read_number_file(usb_volume_name, -1, 0, 100) == v);
}

void ui_settings_load(UiSettings *u)
{
    u->theme = read_number_file("theme.txt", u->theme, 0, 99);
    u->spectrum_mask = read_number_file("spectrum.txt", u->spectrum_mask, 0, 0xFFFFFF);
    u->brightness = read_number_file("brightness.txt", u->brightness, 0, 9);
    u->view = read_number_file("view.txt", u->view, 0, 99);
    u->spec_style = read_number_file("spectrum_style.txt", u->spec_style, 0, 99);
    u->display_off = read_number_file("display_off.txt", u->display_off, 0, 9);
    u->soft_volume = read_number_file("soft_volume.txt", u->soft_volume, 0, 1);
    u->upsampling = read_number_file("upsampling.txt", u->upsampling, 0, 2);
    u->ups_filter = read_number_file("upsampling_filter.txt", u->ups_filter, 0, 2);
    u->charge_hold = read_number_file("charge_hold.txt", u->charge_hold, 0, 1);
    u->eq_on = read_number_file("eq.txt", u->eq_on, 0, 1);
    u->eq_preset = read_number_file("eq_preset.txt", u->eq_preset, 0, 99);
    u->crossfeed = read_number_file("crossfeed.txt", u->crossfeed, 0, 3);
    u->loudness = read_number_file("loudness.txt", u->loudness, 0, 3);
    u->tone_tilt = read_number_file("tone_tilt.txt", u->tone_tilt, -6, 6);
    u->vocal = read_number_file("vocal.txt", u->vocal, -3, 3);
    u->width = read_number_file("width.txt", u->width, -3, 3);
    u->tube = read_number_file("tube.txt", u->tube, 0, 3);
    u->bass = read_number_file("bass_harmonics.txt", u->bass, 0, 3);
    u->night = read_number_file("night.txt", u->night, 0, 3);
    u->lyrics = read_number_file("lyrics.txt", u->lyrics, 0, 3);
    // custom bands: one line each, "type Hz 0.1dB Qx100"
    string t = read_text_lines("eq_custom.txt");
    const char *c = t.c_str();
    for (int i = 0; i < MINUET_EQ_BANDS && *c; i++)
    {
        int v[4];
        char *e;
        bool ok = true;
        for (int k = 0; k < 4; k++)
        {
            long x = strtol(c, &e, 10);
            ok = ok && (e != c);
            v[k] = (int)x;
            c = e;
        }
        if (!ok)
        {
            break;
        }
        if (v[0] >= 0 && v[0] < 3 && v[1] >= 10 && v[1] <= 24000 && v[2] >= -120 && v[2] <= 120 && v[3] >= 30 && v[3] <= 1000)
        {
            for (int k = 0; k < 4; k++)
            {
                u->eq_band[i][k] = v[k];
            }
        }
    }
}

// only the files whose value changed are written
bool ui_settings_save(const UiSettings &u)
{
    static UiSettings on_card;
    static bool known = false;
    if (!known)
    {
        ui_settings_load(&on_card);
        known = true;
    }
    f_mkdir(pmp_path.c_str());
    bool ok = true;
    struct
    {
        const char *name;
        int value, old;
    } f[] = {{"theme.txt", u.theme, on_card.theme},
             {"spectrum.txt", u.spectrum_mask, on_card.spectrum_mask},
             {"brightness.txt", u.brightness, on_card.brightness},
             {"view.txt", u.view, on_card.view},
             {"spectrum_style.txt", u.spec_style, on_card.spec_style},
             {"display_off.txt", u.display_off, on_card.display_off},
             {"soft_volume.txt", u.soft_volume, on_card.soft_volume},
             {"upsampling.txt", u.upsampling, on_card.upsampling},
             {"upsampling_filter.txt", u.ups_filter, on_card.ups_filter},
             {"charge_hold.txt", u.charge_hold, on_card.charge_hold},
             {"eq.txt", u.eq_on, on_card.eq_on},
             {"eq_preset.txt", u.eq_preset, on_card.eq_preset},
             {"crossfeed.txt", u.crossfeed, on_card.crossfeed},
             {"loudness.txt", u.loudness, on_card.loudness},
             {"tone_tilt.txt", u.tone_tilt, on_card.tone_tilt},
             {"vocal.txt", u.vocal, on_card.vocal},
             {"width.txt", u.width, on_card.width},
             {"tube.txt", u.tube, on_card.tube},
             {"bass_harmonics.txt", u.bass, on_card.bass},
             {"night.txt", u.night, on_card.night},
             {"lyrics.txt", u.lyrics, on_card.lyrics}};
    for (auto &e : f)
    {
        if (e.value != e.old)
        {
            ok = write_number_file(e.name, e.value) && ok;
        }
    }
    if (memcmp(u.eq_band, on_card.eq_band, sizeof(u.eq_band)) != 0)
    {
        string t;
        char line[40];
        for (int i = 0; i < MINUET_EQ_BANDS; i++)
        {
            snprintf(line, sizeof(line), "%d %d %d %d\n", u.eq_band[i][0], u.eq_band[i][1], u.eq_band[i][2], u.eq_band[i][3]);
            t += line;
        }
        ok = write_text_file("eq_custom.txt", t) && ok;
    }
    if (ok)
    {
        on_card = u; // else all of it is tried again with the next change
    }
    return ok;
}

// ---------------------------------------------------------------------------
// hardware settings (core0 at start-up, core1 saves them from the System
// screen; they are used from the next start)
// ---------------------------------------------------------------------------
int hw_settings[hw_settings_num] = {0, 0, 0, 0, 0, 0, 0};
static const char *hw_setting_files[hw_settings_num] = {"hw_board.txt", "hw_clock.txt", "hw_fpga.txt", "hw_sd_fast.txt",
                                                        "hw_cpu_fast.txt", "hw_clock_drive.txt", "hw_usb_host.txt"};
// number of choices of each setting
static const int hw_setting_choices[hw_settings_num] = {3, 3, 3, 2, 2, 5, 2};

int hardware_setting_choices(int i)
{
    return (i >= 0 && i < hw_settings_num) ? hw_setting_choices[i] : 1;
}

void hardware_settings_load()
{
    for (int i = 0; i < hw_settings_num; i++)
    {
        hw_settings[i] = read_number_file(hw_setting_files[i], 0, 0, hw_setting_choices[i] - 1);
    }
}

static bool hardware_settings_save()
{
    bool ok = true;
    f_mkdir(pmp_path.c_str());
    for (int i = 0; i < hw_settings_num; i++)
    {
        ok = write_number_file(hw_setting_files[i], hw_settings[i]) && ok;
    }
    return ok;
}

// ---------------------------------------------------------------------------
// player state (last track, volume, playing mode)
// ---------------------------------------------------------------------------
static volatile bool position_pending = false;
static string saved_path;
static int saved_index = -1;

void settings_track_changed()
{
    if (file_exist)
    {
        file_exist = false; // the resumed track: already on the card
    }
    else
    {
        position_pending = true;
    }
}

static void save_position(const string &path, int index)
{
    if (path == saved_path && index == saved_index)
    {
        return;
    }
    write_text_file(pmp_file, path);
    write_number_file(pmp_file2, index);
    saved_path = path;
    saved_index = index;
}

// core1, between two tracks changed with a key: nothing reads the card then
void player_state_save_now()
{
    recursive_mutex_enter_blocking(&track_mutex);
    string path = playlist_file.empty() ? music_path : playlist_file;
    int index = music_select;
    recursive_mutex_exit(&track_mutex);
    save_position(path, index);
    position_pending = false;
    if (volume_write)
    {
        volume_write = false;
        write_number_file(pmp_vol, volume);
    }
    if (playing_mode_write)
    {
        playing_mode_write = false;
        write_number_file(pmp_playing_mode, playing_mode);
    }
}

void settings_save_later_ui(const UiSettings &u, bool quiet)
{
    ui_pending_v = u;
    ui_quiet = quiet && (ui_quiet || !ui_pending);
    ui_pending = sd_status;
}

void settings_save_later_hw()
{
    hw_pending = sd_status;
}

void settings_save_later_dac()
{
    if (dac_saved_known && (digital_filter == dac_saved_filter) &&
        (memcmp(dac_saved_params, dac_param_values, sizeof(dac_saved_params)) == 0))
    {
        dac_pending = false;
        return;
    }
    dac_pending = sd_status;
}

bool settings_pending()
{
    return (ui_pending && !ui_quiet) || hw_pending || dac_pending;
}

// core1, every loop: saves when nothing plays (paused / stopped)
void player_state_service()
{
    static uint8_t last_volume = 255;
    static uint32_t volume_changed = 0;
    static bool idle = false;
    static uint32_t idle_since = 0;
    uint32_t now = to_ms_since_boot(get_absolute_time());

    if (volume != last_volume)
    {
        last_volume = volume;
        volume_changed = now;
    }
    bool playing = music_playing && !pause;
    if (playing)
    {
        idle = false;
        return;
    }
    if (!idle)
    {
        idle = true; // let the end of the buffer play out first
        idle_since = now;
    }
    if ((now - idle_since) < 300)
    {
        return;
    }

    // one file per call
    if (position_pending)
    {
        position_pending = false;
        recursive_mutex_enter_blocking(&track_mutex);
        string path = playlist_file.empty() ? music_path : playlist_file;
        int index = music_select;
        recursive_mutex_exit(&track_mutex);
        save_position(path, index);
        return;
    }
    if (volume_write && (now - volume_changed) > 3000)
    {
        volume_write = false;
        write_number_file(pmp_vol, volume);
        return;
    }
    if (playing_mode_write)
    {
        playing_mode_write = false;
        write_number_file(pmp_playing_mode, playing_mode);
        return;
    }
    // the settings changed on the screens: a dialog shows the writing
    if (ui_pending)
    {
        ui_pending = false;
        if (ui_quiet)
        {
            ui_settings_save(ui_pending_v); // the view of the player: no dialog
            return;
        }
        settings_saving_notify(false);
        settings_saving_notify(true, ui_settings_save(ui_pending_v));
        return;
    }
    if (hw_pending)
    {
        hw_pending = false;
        settings_saving_notify(false);
        settings_saving_notify(true, hardware_settings_save());
        return;
    }
    if (dac_pending)
    {
        dac_pending = false;
        settings_saving_notify(false);
        settings_saving_notify(true, write_digital_filter()); // filter + parameters
    }
}
