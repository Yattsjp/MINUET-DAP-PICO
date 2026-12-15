/* 
 * The MIT License (MIT)
 *
 * Copyright (c) 2022 nzc21489
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 *
 */


#include "PicoPiDAPZero.h"
#include "pico/multicore.h"
#include "hardware/adc.h"
#include "hardware/pwm.h"
#include "pico/bootrom.h"
#include "i2c_devices.h"
#include "ui/ui_screens.h"
#include "m4a_tag.h"
#include "ui/spectrum.h"
#include "audio_out.h"
#include <cmath>

FATFS FatFs;
FIL Fil;

vector<string> files;
vector<string> dirs;

uint32_t stack_core1[stack_core1_size];

recursive_mutex_t track_mutex; // initialised at the top of main()
volatile int8_t status_bar_left_request = -1;

dac *dac1 = NULL;

getDirectoryList *get_directory_list;

volatile bool key_interrupt = false;

#define home_items 4

volatile bool home_screen_mode = true;
volatile uint8_t player_mode = 0; //0:explorer, 1:System
enum player_mode_type
{
    player_explorer = 0,
    usb_dac = 1,
    dac = 2,
    player_system = 3
};

volatile uint16_t player_select = 0;   // explorer: selected entry / home: selected card
volatile uint16_t explorer_select = 0; // explorer: row of the selected entry on screen

#define time_long 400         // long press after 400 ms
#define time_long_interval 70 // repeat every 70 ms
volatile uint32_t time_hold = 0;
volatile uint32_t time_hold_multi = 0;

volatile uint8_t key_num = 100;
volatile bool key_long = false;
volatile uint64_t key_count = 100;
volatile bool key_long_pre = false;
volatile uint8_t key_num_pre = 0;

volatile bool music_playing = 0;
volatile bool music_playing_pre = 0;

unsigned int duration;

volatile int play_start;
volatile uint32_t play_update;

volatile bool player_screen_mode = false;

volatile uint8_t volume = 40;

volatile bool get_dir_name_list = false;
volatile bool get_is_dir = false;
volatile bool file_update = false;

volatile bool pico_tag_wait = false;

volatile bool digital_filter_write = false;
volatile bool digital_filter_read = false;

string music_path = "";
vector<string> musics;
uint16_t music_select = 65534;

volatile bool player_screen_update = false;

volatile bool pause = false;

volatile uint32_t pause_time = 0;

volatile bool let_music_stop = false;

uint8_t buttons_pin[10] = {8, 21, 0, 27, 26, 17, 9, 16, 1, 28};

float conversion_factor = 3.3f / (1 << 12);

float v_bat = 0.0;
string v_bat_string = "";

volatile bool display_on = true;

uint32_t system_bat_time = 0;

FIL fil;
DIR dir;
FRESULT fr;
string pmp_file = "file.txt";
string pmp_file2 = "file2.txt";
string pmp_path = ".ppdap";
string pmp_vol = "volume.txt";
string pmp_playing_mode = "playing_mode.txt";

volatile bool file_exist = false;
volatile bool volume_write = false;
volatile bool album_art_write = false;
volatile bool playing_mode_write = false;

// kept for core0 (select_track); the new UI scrolls text by itself
volatile uint16_t rotate_count = 0;
volatile uint8_t player_screen_rotate_num = 1;

pico_tag *pico_tag1;

volatile uint32_t audio_start_seek = 0;

volatile bool seeking = false;
volatile bool seek = false;
volatile bool audio_decoder = false;
volatile bool audio_decoder_pre = false;

TFT_eSPI tft = TFT_eSPI();

uint32_t reboot_count = 0x7fffffff;
bool system_first_time = false;

// backlight levels: the Model B backlight is brighter at the same level
static const uint8_t brightness_standard[5] = {100, 45, 42, 38, 35};
static const uint8_t brightness_model_b[5] = {100, 25, 18, 13, 8};
#define brightness_levels 5
#define brightness (board_model_b ? brightness_model_b : brightness_standard)

#define num_keys 10 // how much keys (buttons)

int brightness_select = 0;

#define seek_step 1000

string jpeg_file_name = "";

volatile bool sd_status = true;

volatile bool usb_dac_mode = false;

int digital_filter = -1;

int playing_mode = playing_mode_normal;
volatile bool repeat_next = false;

volatile bool wait_core1_setup = true;

// x4 for the FPGA delta-sigma DAC (set at start-up)
uint32_t mclk_44_1k = 22579200;
uint32_t mclk_48k = 24576000;

bool softvol = false;
bool board_model_b = false;
bool fpga_delta_sigma = false;

void get_v_bat();
uint8_t get_key();
void gpio_callback(uint gpio, uint32_t events);
void playing_time_update();
void home_up();
void home_down();
void explorer_up();
void explorer_down();
void explorer_in();
void exploer_out();
FRESULT scan_files_to_string(char *path);
FRESULT scan_files(char *path);
void init_key();
void core1();

static inline uint32_t now_ms()
{
    return to_ms_since_boot(get_absolute_time());
}

static string trim(const string &s)
{
    size_t a = s.find_first_not_of(" \t");
    if (a == string::npos)
    {
        return "";
    }
    size_t b = s.find_last_not_of(" \t");
    return s.substr(a, b - a + 1);
}

// ---------------------------------------------------------------------------
// display output for the UI library
// ---------------------------------------------------------------------------
static void tft_push(int x, int y, int w, int h, const uint16_t *pixels)
{
    tft.pushImage(x, y, w, h, (uint16_t *)pixels);
}

// ---------------------------------------------------------------------------
// battery
// ---------------------------------------------------------------------------
void get_v_bat()
{
    v_bat = adc_read() * conversion_factor * 3.0;
    char b[16];
    snprintf(b, sizeof(b), "%.2fV", (double)v_bat);
    v_bat_string = b;
}

static int vbat_mv()
{
    return (int)(v_bat * 1000.0f + 0.5f);
}

// ---------------------------------------------------------------------------
// status bar
// ---------------------------------------------------------------------------
static ui::Status g_status;
static uint32_t vol_highlight_until = 0;

static void status_draw()
{
    g_status.mode = usb_dac_mode ? 0 : playing_mode;
    g_status.sd_error = !sd_status;
    g_status.usb = usb_dac_mode;
    g_status.volume = volume;
    g_status.vbat_mv = vbat_mv();
    g_status.vol_highlight = (int32_t)(vol_highlight_until - now_ms()) > 0;
    ui::draw_status(g_status);
}

// 1: playing, 0: paused (or stopped when nothing is paused)
void status_bar_left_update(uint8_t play_mode)
{
    g_status.play = play_mode ? ui::st_play : (pause ? ui::st_pause : ui::st_stop);
    status_draw();
}

void status_bar_right_update()
{
    status_draw();
}

static void status_volume_changed()
{
    vol_highlight_until = now_ms() + 1500;
    status_draw();
}

// highlight timeout, battery refresh
static void status_service()
{
    static uint32_t bat_t = 0;
    uint32_t now = now_ms();
    if (g_status.vol_highlight && (int32_t)(vol_highlight_until - now) <= 0)
    {
        status_draw();
    }
    if ((now - bat_t) > 5000)
    {
        bat_t = now;
        int old = vbat_mv() / 100;
        get_v_bat();
        if (vbat_mv() / 100 != old)
        {
            status_draw();
        }
    }
}

// ---------------------------------------------------------------------------
// album art: decoded by TJpgDec straight into the art rectangle of the
// player screen, scaled to fit (shrunk or enlarged), centred, with rounded
// corners
// ---------------------------------------------------------------------------
static ui::Player g_player;

static ui::Rect art_box;
static uint32_t art_f = 65536; // source pixels per screen pixel, 16.16
static int art_dw = 0, art_dh = 0, art_ox = 0, art_oy = 0;
static uint16_t art_corner_bg = 0;
static uint8_t art_corner[8][8]; // image coverage of a corner pixel, 0..255
static uint16_t jpeg_block_buf[32 * 32];
static volatile bool album_art_incomplete = false; // drawing was interrupted by a key
static uint32_t art_tick_t = 0;

static ui::TimeInfo time_info();

static void art_corner_init()
{
    static bool done = false;
    if (done)
    {
        return;
    }
    done = true;
    const int r = 8;
    for (int y = 0; y < r; y++)
    {
        for (int x = 0; x < r; x++)
        {
            int n = 0;
            for (int sy = 0; sy < 4; sy++)
            {
                for (int sx = 0; sx < 4; sx++)
                {
                    int px = x * 8 + 1 + sx * 2, py = y * 8 + 1 + sy * 2; // 1/8 px
                    int dx = px - r * 8, dy = py - r * 8;
                    if (dx * dx + dy * dy <= r * 8 * r * 8)
                    {
                        n++;
                    }
                }
            }
            art_corner[y][x] = (uint8_t)(n * 16 > 255 ? 255 : n * 16);
        }
    }
}

static inline uint16_t art_mask(uint16_t pixel, int dx, int dy)
{
    const int r = 8;
    int cx = dx < r ? dx : ((dx >= art_dw - r) ? (art_dw - 1 - dx) : -1);
    int cy = dy < r ? dy : ((dy >= art_dh - r) ? (art_dh - 1 - dy) : -1);
    if (cx < 0 || cy < 0)
    {
        return pixel;
    }
    return ui::blend(art_corner_bg, pixel, art_corner[cy][cx] + 1);
}

// The picture is read from the same SD card as the music. Right after a
// track starts the output buffer is still filling up, so the picture waits
// whenever the buffer is low: the decoder on core0 gets the card first.
static void art_yield_to_audio(uint32_t max_wait_ms)
{
    if (!music_playing || pause || !audio_out_running())
    {
        return;
    }
    uint32_t t0 = now_ms();
    while ((audio_out_buffered_frames() < (AUDIO_OUT_RING_FRAMES * 5) / 8) && ((now_ms() - t0) < max_wait_ms))
    {
        sleep_us(500);
    }
}

bool tft_output(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t *bitmap)
{
    art_yield_to_audio(150);
    uint32_t f = art_f;
    // screen pixels whose source pixel (floor(d * f)) lies in this block
    int dx0 = (int)((((uint32_t)x << 16) + f - 1) / f);
    int dx1 = (int)((((uint32_t)(x + w) << 16) + f - 1) / f);
    int dy0 = (int)((((uint32_t)y << 16) + f - 1) / f);
    int dy1 = (int)((((uint32_t)(y + h) << 16) + f - 1) / f);
    if (dx1 > art_dw)
    {
        dx1 = art_dw;
    }
    if (dy1 > art_dh)
    {
        dy1 = art_dh;
    }
    int dw = dx1 - dx0;
    if (dw > 0 && dy1 > dy0)
    {
        int rows_per_push = (int)(sizeof(jpeg_block_buf) / sizeof(jpeg_block_buf[0])) / dw;
        if (rows_per_push < 1)
        {
            rows_per_push = 1;
        }
        for (int ry = dy0; ry < dy1; ry += rows_per_push)
        {
            int ry1 = ry + rows_per_push < dy1 ? ry + rows_per_push : dy1;
            uint16_t *dst = jpeg_block_buf;
            for (int dy = ry; dy < ry1; dy++)
            {
                int sy = (int)(((uint32_t)dy * f) >> 16) - y;
                sy = sy < 0 ? 0 : (sy >= h ? h - 1 : sy);
                const uint16_t *row = bitmap + sy * w;
                for (int dx = dx0; dx < dx1; dx++)
                {
                    int sx = (int)(((uint32_t)dx * f) >> 16) - x;
                    sx = sx < 0 ? 0 : (sx >= w ? w - 1 : sx);
                    *dst++ = art_mask(row[sx], dx, dy);
                }
            }
            tft.pushImage(art_box.x + art_ox + dx0, art_box.y + art_oy + ry, dw, ry1 - ry, jpeg_block_buf);
        }
    }

    // stop drawing as soon as a navigation key is pressed: prev / select /
    // next / back / player (keys 4 5 6 7 9), so the UI reacts immediately
    static const uint8_t nav_keys[5] = {4, 5, 6, 7, 9};
    for (int k = 0; k < 5; k++)
    {
        if (!gpio_get(buttons_pin[nav_keys[k] - 1]))
        {
            album_art_incomplete = true;
            return 0;
        }
    }

    // keep the time and the scrolling text moving while the picture loads
    uint32_t now = now_ms();
    if ((now - art_tick_t) >= 30)
    {
        art_tick_t = now;
        g_player.tick(now, time_info(), true);
    }

    // Return 1 to decode next block
    return 1;
}

// sets up the scaling for a w x h picture; false if it cannot be drawn
static bool art_prepare(uint16_t w, uint16_t h)
{
    if (w == 0 || h == 0)
    {
        return false;
    }
    art_corner_init();
    int big = w > h ? w : h;
    // largest JPEG scale that still leaves at least the box size
    int scale = 1;
    while (scale < 8 && (big / (scale * 2)) >= art_box.w)
    {
        scale *= 2;
    }
    TJpgDec->setJpgScale(scale);
    int sw = (w + scale - 1) / scale, sh = (h + scale - 1) / scale;
    if (w >= h)
    {
        art_dw = art_box.w;
        art_dh = (int)((uint32_t)art_box.w * h / w);
    }
    else
    {
        art_dh = art_box.h;
        art_dw = (int)((uint32_t)art_box.h * w / h);
    }
    if (art_dw < 1)
    {
        art_dw = 1;
    }
    if (art_dh < 1)
    {
        art_dh = 1;
    }
    art_f = (uint32_t)(((uint64_t)(w >= h ? sw : sh) << 16) / (w >= h ? art_dw : art_dh));
    if (art_f == 0)
    {
        art_f = 1;
    }
    art_ox = (art_box.w - art_dw) / 2;
    art_oy = (art_box.h - art_dh) / 2;
    bool fills = (art_dw == art_box.w) && (art_dh == art_box.h);
    art_corner_bg = fills ? ui::col::bg : ui::col::panel;
    return true;
}

uint32_t get_cover_offset(string file_name, uint32_t offset) // get jpeg offset for embedded album art
{
    // look for the JPEG SOI + marker in the first bytes of the picture block
    FIL jpeg_fil;
    if (f_open(&jpeg_fil, file_name.c_str(), FA_READ) != FR_OK)
    {
        return 0;
    }
    f_lseek(&jpeg_fil, offset);
    static uint8_t buf[1200 + 4];
    UINT br = 0;
    f_read(&jpeg_fil, buf, sizeof(buf), &br);
    f_close(&jpeg_fil);
    for (UINT i = 0; i + 3 < br; i++)
    {
        if (buf[i] == 0xFF && buf[i + 1] == 0xD8 && buf[i + 2] == 0xFF &&
            (buf[i + 3] == 0xE0 || buf[i + 3] == 0xE1 || buf[i + 3] == 0xDB))
        {
            return offset + i;
        }
    }
    return 0;
}

// 0: no picture, 1: drawn, 2: interrupted by a key
int draw_album_art()
{
    album_art_incomplete = false;
    art_box = g_player.art_rect();
    // take a consistent snapshot of the track state; core0 may switch
    // tracks while we are decoding the picture
    recursive_mutex_enter_blocking(&track_mutex);
    string jpeg_name = jpeg_file_name;
    string music_filename = "";
    uint32_t cover_offset = 0;
    uint32_t cover_size = 0;
    if (!musics.empty() && music_select < musics.size())
    {
        music_filename = music_path + "/" + musics[music_select];
    }
    if (pico_tag1)
    {
        cover_offset = pico_tag1->cover_art_offset;
        cover_size = pico_tag1->cover_art_size;
    }
    recursive_mutex_exit(&track_mutex);

    if (!TJpgDec)
    {
        TJpgDec = new TJpg_Decoder();
    }
    TJpgDec->setJpgScale(1);
    TJpgDec->setCallback(tft_output);

    bool drawn = false;
    art_tick_t = now_ms();
    // let the new track fill the output buffer before the card is shared
    art_yield_to_audio(800);
    if (jpeg_name != "")
    {
        uint16_t w = 0, h = 0;
        TJpgDec->getSdJpgSize(&w, &h, jpeg_name.c_str());
        if (art_prepare(w, h))
        {
            TJpgDec->drawSdJpg(0, 0, jpeg_name.c_str());
            drawn = true;
        }
    }
    else if ((music_filename != "") && (cover_size > 0))
    {
        uint32_t art_offset = get_cover_offset(music_filename, cover_offset);
        if (art_offset >= cover_offset && art_offset > 0)
        {
            uint32_t size = cover_size - (art_offset - cover_offset);
            uint16_t w = 0, h = 0;
            TJpgDec->getSdAudioJpgSize(&w, &h, music_filename.c_str(), art_offset, size);
            if (art_prepare(w, h))
            {
                TJpgDec->drawSdAudioJpg(0, 0, music_filename.c_str(), art_offset, size);
                drawn = true;
            }
        }
    }

    delete TJpgDec;
    TJpgDec = NULL;

    if (album_art_incomplete)
    {
        return 2;
    }
    return drawn ? 1 : 0;
}

// ---------------------------------------------------------------------------
// player screen
// ---------------------------------------------------------------------------
static ui::TimeInfo time_info()
{
    ui::TimeInfo t;
    int ms;
    if (pause || !music_playing)
    {
        ms = (int)((long)pause_time - (long)play_start);
    }
    else
    {
        ms = (int)now_ms() - play_start;
    }
    t.elapsed_s = ms < 0 ? 0 : ms / 1000;
    t.duration_s = (int)duration;
    t.paused = pause && music_playing;
    t.seeking = seeking;
    t.stopped = !music_playing;
    return t;
}

bool is_audio_file(string file_to_check);

static string codec_name(const string &file)
{
    size_t p = file.find_last_of('.');
    if (p == string::npos)
    {
        return "";
    }
    string e = file.substr(p + 1);
    for (auto &ch : e)
    {
        ch = (char)toupper((unsigned char)ch);
    }
    return e;
}

// show the player screen for the current track (detail view first)
static void player_open()
{
    ui::TrackInfo info;
    recursive_mutex_enter_blocking(&track_mutex);
    string file = (music_select < musics.size()) ? musics[music_select] : "";
    if (pico_tag1)
    {
        info.title = pico_tag1->title;
        info.album = pico_tag1->album;
        info.artist = pico_tag1->artist;
        info.bits = pico_tag1->bits_per_sample;
        info.rate = pico_tag1->sampling_rate;
    }
    int count = 0, index = 0;
    for (size_t i = 0; i < musics.size(); i++)
    {
        if (is_audio_file(musics[i]))
        {
            count++;
            if (i == music_select)
            {
                index = count;
            }
        }
    }
    recursive_mutex_exit(&track_mutex);
    if (info.title == "")
    {
        size_t p = file.find_last_of('.');
        info.title = (p == string::npos) ? file : file.substr(0, p);
    }
    info.codec = codec_name(file);
    if (info.codec == "OPUS")
    {
        info.codec = "Opus";
    }
    if (is_m4a_name(file))
    {
        // AAC or ALAC inside the MP4 container
        recursive_mutex_enter_blocking(&track_mutex);
        if (pico_tag1)
        {
            string c = static_cast<m4a_tag *>(pico_tag1)->codec;
            info.codec = c.empty() ? "M4A" : c;
        }
        recursive_mutex_exit(&track_mutex);
    }
    info.index = index;
    info.count = count;
    info.file = file;
    g_player.show(info, now_ms(), time_info());
}

// draws the artwork the player asks for; an interrupted picture is retried
// once the keys are released
static void player_art_service()
{
    if (!g_player.art_wanted)
    {
        return;
    }
    if (album_art_incomplete)
    {
        for (int k = 0; k < num_keys; k++)
        {
            if (!gpio_get(buttons_pin[k]))
            {
                return;
            }
        }
    }
    int r = draw_album_art();
    if (r != 2)
    {
        g_player.art_done(r == 1);
    }
}

// spectrum view: analyse what is about to be played, ~25 frames / s
static void spectrum_service()
{
    static uint32_t last = 0;
    static int16_t buf[spectrum::fft_n];
    static bool idle_drawn = false;
    uint32_t now = now_ms();
    // the level meter (style 7) is updated more often: it should be quick
    uint32_t interval = (g_player.spectrum_style() == 7) ? 25 : 40;
    if ((now - last) < interval)
    {
        return;
    }
    last = now;
    uint32_t rate = sampling_rate_pre;
    uint32_t step = rate >= 176400 ? 4 : (rate >= 88200 ? 2 : 1);
    float g = audio_out_get_gain();
    uint32_t ms_l = 0, ms_r = 0, pk_l = 0, pk_r = 0;
    bool have = music_playing && !pause && (g > 0.0f) && (rate > 0) &&
                (audio_out_peek_mono(buf, spectrum::fft_n, step, &ms_l, &ms_r, &pk_l, &pk_r) == (uint32_t)spectrum::fft_n);
    if (have)
    {
        spectrum::configure((int)(rate / step));
        int gain_db = (g < 1.0f) ? (int)(-20.0f * log10f(g) + 0.5f) : 0;
        spectrum::analyze(buf, gain_db);
        spectrum::vu_update(ms_l, ms_r, gain_db);
        spectrum::lr_update(ms_l, ms_r, pk_l, pk_r, gain_db);
        ui::set_wave(buf, spectrum::fft_n);
        idle_drawn = false;
    }
    else
    {
        spectrum::vu_decay();
        spectrum::lr_decay();
        static const int16_t flat[2] = {0, 0};
        ui::set_wave(flat, 2);
        if (spectrum::idle())
        {
            if (idle_drawn)
            {
                return;
            }
            idle_drawn = true;
        }
        spectrum::decay();
    }
    ui::set_vu(spectrum::vu_pos(0), spectrum::vu_pos(1), spectrum::vu_peak(0), spectrum::vu_peak(1));
    ui::set_lr(spectrum::lr_rms(0), spectrum::lr_rms(1), spectrum::lr_peak(0), spectrum::lr_peak(1));
    g_player.spectrum_frame(spectrum::levels(), spectrum::peaks(), spectrum::bands);
}

void playing_time_update()
{
    if (player_screen_mode && display_on)
    {
        g_player.force_time();
        g_player.tick(now_ms(), time_info(), true);
    }
}

static void player_volume_changed()
{
    volume_write = 1;
    status_volume_changed();
    if (player_screen_mode && display_on)
    {
        g_player.toast_volume(volume, now_ms());
    }
}

static const char *mode_names[4] = {"通常再生", "1曲リピート", "フォルダリピート", "全曲リピート"};

bool is_audio_file(string file_to_check)
{
    string e = codec_name(file_to_check);
    return e == "FLAC" || e == "OPUS" || e == "WAV" || e == "MP3" || e == "AAC" || e == "M4A" || e == "M4B";
}

uint8_t get_key()
{
    sleep_ms(10);
    uint8_t key = 0;
    for (key = 0; key < num_keys; key++)
    {
        if (!gpio_get(buttons_pin[key]))
        {
            break;
        }
    }
    key++;

    return key;
}

void gpio_callback(uint gpio, uint32_t events)
{
    key_interrupt = true;
}

// ---------------------------------------------------------------------------
// home
// ---------------------------------------------------------------------------
void home_tft()
{
    ui::home_draw(player_select);
}

void home_up()
{
    if (player_select != 0)
    {
        ui::home_card(player_select, false);
        player_select--;
        ui::home_card(player_select, true);
    }
}

void home_down()
{
    if (player_select + 1 < home_items)
    {
        ui::home_card(player_select, false);
        player_select++;
        ui::home_card(player_select, true);
    }
}

// ---------------------------------------------------------------------------
// explorer
// ---------------------------------------------------------------------------
static ui::Marquee ex_mq;
static int ex_mq_offset = 0;

static int ex_total()
{
    return (int)get_directory_list->name_list.size();
}

static int ex_top()
{
    return (int)player_select - (int)explorer_select;
}

static void ex_draw_row(int row, int scroll)
{
    int idx = ex_top() + row;
    if (idx < 0 || idx >= ex_total())
    {
        return;
    }
    const string &name = get_directory_list->name_list[idx];
    bool is_dir = (idx < (int)get_directory_list->is_dir.size()) && get_directory_list->is_dir[idx];
    ui::explorer_row(row, name, ui::entry_kind(name, is_dir), idx == (int)player_select, scroll, ex_top(), ex_total());
}

static void ex_marquee_restart()
{
    ex_mq_offset = 0;
    if (ex_total() > 0)
    {
        ex_mq.start(ui::explorer_text_width(get_directory_list->name_list[player_select]), ui::explorer_text_box, now_ms());
    }
    else
    {
        ex_mq.start(0, 1, now_ms());
    }
}

static void ex_header()
{
    ui::explorer_header(get_directory_list->path, player_select, ex_total());
}

static void explorer_draw_all()
{
    ex_header();
    int total = ex_total();
    if (total == 0)
    {
        ui::explorer_empty();
        ex_marquee_restart();
        return;
    }
    int rows = 0;
    for (int r = 0; r < ui::explorer_rows && ex_top() + r < total; r++)
    {
        ex_draw_row(r, 0);
        rows++;
    }
    ui::explorer_clear_rows(rows);
    ex_marquee_restart();
}

// scroll the selected name when it does not fit
static void rotate_file_name_explorer()
{
    if (ex_total() == 0 || ex_mq.fits())
    {
        return;
    }
    uint32_t now = now_ms();
    int off = ex_mq.offset(now);
    if (ex_mq.finished(now))
    {
        ex_mq.start(ex_mq.text_w, ex_mq.box_w, now);
        off = 0;
    }
    if (off != ex_mq_offset)
    {
        ex_mq_offset = off;
        ex_draw_row(explorer_select, off);
    }
}

void explorer_up()
{
    if (player_select == 0)
    {
        return;
    }
    int old_row = explorer_select;
    player_select--;
    if (explorer_select > 0)
    {
        explorer_select--;
        ex_draw_row(old_row, 0);
        ex_draw_row(explorer_select, 0);
    }
    else
    {
        for (int r = 0; r < ui::explorer_rows && ex_top() + r < ex_total(); r++)
        {
            ex_draw_row(r, 0);
        }
    }
    ex_header();
    ex_marquee_restart();
}

void explorer_down()
{
    if (player_select + 1 >= ex_total())
    {
        return;
    }
    int old_row = explorer_select;
    player_select++;
    if (explorer_select + 1 < ui::explorer_rows)
    {
        explorer_select++;
        ex_draw_row(old_row, 0);
        ex_draw_row(explorer_select, 0);
    }
    else
    {
        for (int r = 0; r < ui::explorer_rows && ex_top() + r < ex_total(); r++)
        {
            ex_draw_row(r, 0);
        }
    }
    ex_header();
    ex_marquee_restart();
}

// read the tag of the selected track directly on core1
static void load_tag_core1()
{
    recursive_mutex_enter_blocking(&track_mutex);
    load_current_tag();
    recursive_mutex_exit(&track_mutex);
}

static void stop_music_wait()
{
    if (music_playing || pause)
    {
        music_playing = 0;
        music_playing_pre = 1;

        let_music_stop = true;

        while (let_music_stop)
        {
        }
        pause = false;
    }
}

void explorer_in()
{
    if (ex_total() == 0)
    {
        return;
    }
    if (get_directory_list->is_dir[player_select]) // selected is directory
    {
        get_directory_list->path = get_directory_list->path + "/" + get_directory_list->name_list[player_select];
        get_directory_list->update(); // read on core1 (FatFs is reentrant)
        player_select = 0;
        explorer_select = 0;
        explorer_draw_all();
    }
    else // selected is file
    {
        string file_name = get_directory_list->name_list[player_select];
        if (!is_audio_file(file_name))
        {
            return;
        }

        stop_music_wait();

        recursive_mutex_enter_blocking(&track_mutex);
        music_path = get_directory_list->path;
        musics = get_directory_list->name_list;
        music_select = player_select;
        if (get_directory_list->jpeg_file != "")
        {
            jpeg_file_name = music_path + "/" + get_directory_list->jpeg_file;
        }
        else
        {
            jpeg_file_name = "";
        }
        recursive_mutex_exit(&track_mutex);

        load_tag_core1();
        if (sd_status)
        {
            player_state_save_now(); // nothing is playing right now
        }
        music_playing = 1;
        music_playing_pre = 0;
        player_screen_mode = true;
        play_start = now_ms();
        play_update = now_ms();

        status_bar_left_update(1);
        player_open();
    }
}

void exploer_out()
{
    if (get_directory_list->path == "/")
    {
        return;
    }
    string path_string = "";
    vector<string> path_splitted = split(get_directory_list->path, "/");
    if (path_splitted.size() <= 2)
    {
        path_string = "/";
    }
    else
    {
        for (size_t i = 1; i < (path_splitted.size() - 1); i++)
        {
            path_string += "/" + path_splitted[i];
        }
    }
    string came_from = path_splitted.empty() ? "" : path_splitted[path_splitted.size() - 1];
    get_directory_list->path = path_string;
    get_directory_list->update(); // read on core1 (FatFs is reentrant)

    int total = ex_total();
    int sel = 0;
    for (int i = 0; i < total; i++)
    {
        if (get_directory_list->name_list[i] == came_from)
        {
            sel = i;
            break;
        }
    }
    // put the folder we came from in the middle of the list when possible
    int row = sel < ui::explorer_rows / 2 ? sel : ui::explorer_rows / 2;
    int top = sel - row;
    if (total > ui::explorer_rows && top > total - ui::explorer_rows)
    {
        top = total - ui::explorer_rows;
    }
    if (total <= ui::explorer_rows)
    {
        top = 0;
    }
    player_select = sel;
    explorer_select = sel - top;
    explorer_draw_all();
}

void player_screen_to_explorer()
{
    player_screen_mode = false;
    explorer_draw_all();
}

// ---------------------------------------------------------------------------
// DAC menu: 2 / 8 select the item, 4 / 6 change it (long press repeats and
// speeds up), any other key saves and returns to the home screen.
// Changes are applied to the DAC immediately.
// ---------------------------------------------------------------------------
static int dac_menu_sel = 0;

static int dac_menu_item_num()
{
    return ((dac1->get_digital_filter_num() > 0) ? 1 : 0) + dac1->get_param_num();
}

// item index -> parameter index (-1 = digital filter)
static int dac_menu_param(int item)
{
    return (dac1->get_digital_filter_num() > 0) ? (item - 1) : item;
}

static void dac_menu_draw()
{
    vector<ui::MenuItem> items;
    int n = dac_menu_item_num();
    for (int item = 0; item < n; item++)
    {
        int p = dac_menu_param(item);
        if (p < 0)
        {
            items.push_back({"Digital filter", trim(dac1->get_digital_filter_strs(digital_filter < 0 ? 0 : digital_filter))});
        }
        else
        {
            items.push_back({dac1->get_param_name(p), trim(dac1->get_param_value_str(p, dac_param_values[p]))});
        }
    }
    ui::dac_menu_draw(trim(dac_data_string[2]), items, dac_menu_sel);
}

static void dac_menu_change(int dir, int step)
{
    int p = dac_menu_param(dac_menu_sel);
    if (p < 0)
    {
        int num = dac1->get_digital_filter_num();
        digital_filter = (digital_filter + dir + num) % num;
        dac1->set_digital_filter(digital_filter);
    }
    else if (p < DAC_PARAM_MAX)
    {
        int v = dac_param_values[p] + dir * step;
        if (v < dac1->get_param_min(p))
        {
            v = dac1->get_param_min(p);
        }
        if (v > dac1->get_param_max(p))
        {
            v = dac1->get_param_max(p);
        }
        dac_param_values[p] = v;
        dac1->set_param(p, v);
    }
    dac_menu_draw();
}

// ---------------------------------------------------------------------------
// System / USB-DAC screens
// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// System screen: colour theme, spectrum styles, information
// ---------------------------------------------------------------------------
static uint16_t spectrum_mask = ui::spectrum_default_mask;
static bool ui_settings_dirty = false;
static vector<ui::ListItem> sys_items;
static int sys_sel = 1, sys_top = 0;
static const int sys_theme_row = 1, sys_spec_first = 3;
static const int sys_hw_first = sys_spec_first + ui::spectrum_styles + 1;
static bool hw_settings_dirty = false;

static const char *hw_setting_label(int i)
{
    static const char *l[hw_settings_num] = {"ボード", "クロック", "FPGA ΔΣ"};
    return l[i];
}

static const char *hw_setting_value(int i, int v)
{
    static const char *names[hw_settings_num][3] = {
        {"自動", "標準", "Model B"},
        {"自動", "内蔵", "外部ボード"},
        {"自動", "オン", "オフ"},
    };
    return names[i][(v >= 0 && v < 3) ? v : 0];
}

static void system_build()
{
    sys_items.clear();
    ui::ListItem it;
    it.kind = ui::list_header;
    it.label = "表示";
    sys_items.push_back(it);

    it = ui::ListItem();
    it.kind = ui::list_value;
    it.label = "カラー";
    it.value = ui::theme_name(ui::current_theme());
    it.swatch = ui::theme_accent(ui::current_theme());
    sys_items.push_back(it);

    it = ui::ListItem();
    it.kind = ui::list_header;
    it.label = "スペクトラム（キー9で表示）";
    sys_items.push_back(it);
    for (int i = 0; i < ui::spectrum_styles; i++)
    {
        it = ui::ListItem();
        it.kind = ui::list_check;
        it.label = ui::spectrum_style_name(i);
        it.checked = (spectrum_mask >> i) & 1;
        sys_items.push_back(it);
    }

    it = ui::ListItem();
    it.kind = ui::list_header;
    it.label = "ハードウェア（再起動で反映）";
    sys_items.push_back(it);
    for (int i = 0; i < hw_settings_num; i++)
    {
        it = ui::ListItem();
        it.kind = ui::list_value;
        it.label = hw_setting_label(i);
        it.value = hw_setting_value(i, hw_settings[i]);
        sys_items.push_back(it);
    }

    it = ui::ListItem();
    it.kind = ui::list_header;
    it.label = "情報";
    sys_items.push_back(it);
    auto info = [&](const string &k, const string &v) {
        ui::ListItem i2;
        i2.kind = ui::list_info;
        i2.label = k;
        i2.value = v;
        sys_items.push_back(i2);
    };
    info("Board", board_model_b ? "Model B" : "Standard");
    info("Version", trim(dac_data_string[4]));
    info("DAC", trim(dac_data_string[2]));
    if (trim(dac_data_string[3]) != "")
    {
        info("Mode", trim(dac_data_string[3]));
    }
    for (int i = 8; i <= 11; i++)
    {
        string t = trim(dac_data_string[i]);
        if (t == "")
        {
            continue;
        }
        size_t c = t.find(':');
        if (c == string::npos)
        {
            info("", t);
        }
        else
        {
            info(trim(t.substr(0, c)), trim(t.substr(c + 1)));
        }
    }
    get_v_bat();
    info("Battery", v_bat_string);
    info("License", "MIT");
    info("Authors", "nzc21489 / bunashimezy");
}

static void system_draw_list()
{
    // keep the selection visible (with its section header)
    if (sys_sel < sys_top + 1)
    {
        sys_top = sys_sel - 1;
        if (sys_top < 0)
        {
            sys_top = 0;
        }
    }
    if (sys_sel >= sys_top + ui::list_rows)
    {
        sys_top = sys_sel - ui::list_rows + 1;
    }
    ui::list_draw(sys_items, sys_sel, sys_top, "キー3長押しで書き換えモード");
}

static void system_screen()
{
    system_build();
    system_draw_list();
}

static void system_move(int dir)
{
    int n = (int)sys_items.size();
    int i = sys_sel;
    do
    {
        i += dir;
    } while (i >= 0 && i < n && sys_items[i].kind == ui::list_header);
    if (i >= 0 && i < n)
    {
        sys_sel = i;
        system_draw_list();
    }
}

static void system_change(int dir)
{
    if (sys_sel == sys_theme_row)
    {
        int t = (ui::current_theme() + dir + ui::theme_count) % ui::theme_count;
        ui::set_theme(t);
        ui_settings_dirty = true;
        status_draw();
        system_screen();
    }
    else if (sys_sel >= sys_spec_first && sys_sel < sys_spec_first + ui::spectrum_styles)
    {
        spectrum_mask ^= (uint16_t)(1u << (sys_sel - sys_spec_first));
        g_player.set_spectrum_styles(spectrum_mask);
        ui_settings_dirty = true;
        system_screen();
    }
    else if (sys_sel >= sys_hw_first && sys_sel < sys_hw_first + hw_settings_num)
    {
        int i = sys_sel - sys_hw_first;
        hw_settings[i] = (hw_settings[i] + dir + 3) % 3;
        hw_settings_dirty = true;
        system_screen();
    }
}

static void usb_screen()
{
    status_draw();
    bool nomem = (bit_uac2 < 0) || (freq_uac2 < 0);
    ui::usb_draw(trim(dac_data_string[2]), trim(dac_data_string[3]), bit_uac2, freq_uac2, volume, nomem);
}

static void enter_usb_dac_mode()
{
    if (dac1->get_digital_filter_num() > 0)
    {
        read_digital_filter(); // core1 reads the card itself
        if (digital_filter >= 0)
        {
            dac1->set_digital_filter(digital_filter);
        }
    }

    home_screen_mode = false;
    player_mode = usb_dac;
    usb_dac_mode = true;
    system_bat_time = now_ms();
    get_v_bat();
    volume = sd_status ? usb_volume_load() : 50; // separate from the player volume
    playing_mode = playing_mode_normal;
    g_status.play = ui::st_stop;
    usb_screen();
}

void home_select()
{
    player_mode = player_select;
    home_screen_mode = false;
    player_select = 0;
    if (player_mode == player_explorer) // explorer
    {
        get_directory_list = new getDirectoryList;
        get_directory_list->path = "/";
        get_directory_list->get_dir_name_list(); // read on core1 (FatFs is reentrant)
        explorer_select = 0;
        ui::clear_body();
        explorer_draw_all();
    }
    else if (player_mode == player_system) // system
    {
        key_num = 100;
        key_count = 100;
        sys_sel = 1;
        sys_top = 0;
        system_screen();
        system_bat_time = now_ms();
    }
    else if (player_mode == usb_dac)
    {
        enter_usb_dac_mode();
    }
    else if (player_mode == dac) // dac setting
    {
        read_digital_filter(); // core1 reads the card itself
        if ((dac1->get_digital_filter_num() > 0) && (digital_filter < 0))
        {
            digital_filter = 0;
        }
        dac_menu_sel = 0;
        dac_menu_draw();
    }
}

static void go_home()
{
    home_screen_mode = true;
    player_select = 0;
    ui::home_draw(0);
}

FRESULT scan_files_to_string(
    char *path /* Start node to be scanned (***also used as work area***) */
)
{
    FRESULT res;
    DIR dir;
    UINT i;
    static FILINFO fno;

    res = f_opendir(&dir, path); /* Open the directory */
    if (res == FR_OK)
    {
        for (;;)
        {
            res = f_readdir(&dir, &fno); /* Read a directory item */
            if (res != FR_OK || fno.fname[0] == 0)
                break; /* Break on error or end of dir */
            if (fno.fattrib & AM_DIR)
            { /* It is a directory */
                i = strlen(path);
                dirs.push_back(string(&path[i]) + string(fno.fname));
                res = scan_files_to_string(path); /* Enter the directory */
                if (res != FR_OK)
                    break;
                path[i] = 0;
            }
            else
            { /* It is a file. */
                dirs.push_back(string(path) + string(fno.fname));
            }
        }
        f_closedir(&dir);
    }

    return res;
}

FRESULT scan_files(
    char *path /* Start node to be scanned (***also used as work area***) */
)
{
    FRESULT res;
    DIR dir;
    UINT i;
    static FILINFO fno;

    res = f_opendir(&dir, path); /* Open the directory */
    if (res == FR_OK)
    {
        for (;;)
        {
            res = f_readdir(&dir, &fno); /* Read a directory item */
            if (res != FR_OK || fno.fname[0] == 0)
                break; /* Break on error or end of dir */
            if (fno.fattrib & AM_DIR)
            { /* It is a directory */
                i = strlen(path);
                sprintf(&path[i], "/%s", fno.fname);
                res = scan_files(path); /* Enter the directory */
                if (res != FR_OK)
                    break;
                path[i] = 0;
            }
        }
        f_closedir(&dir);
    }

    return res;
}

void init_key()
{
    for (int i = 0; i < num_keys; i++)
    {
        gpio_init(buttons_pin[i]);
        gpio_set_dir(buttons_pin[i], GPIO_IN);
        gpio_pull_up(buttons_pin[i]);
        gpio_set_irq_enabled_with_callback(buttons_pin[i], GPIO_IRQ_EDGE_RISE | GPIO_IRQ_EDGE_FALL, true, &gpio_callback);
    }
}

// common key state machine: press / long press / repeat
static void read_keys()
{
    if (key_interrupt)
    {
        key_num_pre = key_num;
        key_num = get_key();
        key_interrupt = false;
        if (key_num < 11)
        {
            time_hold = now_ms();
            time_hold_multi = time_hold + time_long + time_long_interval;
            key_long = false;
            key_count = 0;
        }
        else
        {
            key_long = false;
            key_count = 100;
        }
    }

    if (key_num < 11)
    {
        key_long_pre = key_long;
        if ((now_ms() - time_hold) > time_long)
        {
            key_long = true;
        }
    }
}

// true on the first press and then every time_long_interval while held
static bool key_step()
{
    if (key_count == 0)
    {
        return true;
    }
    uint32_t now = now_ms();
    if (((now - time_hold) > time_long) && (time_hold_multi < now))
    {
        time_hold_multi += time_long_interval;
        return true;
    }
    return false;
}

static void toggle_display()
{
    display_on = !display_on;
    if (display_on)
    {
        pwm_set_gpio_level(TFT_BL, brightness[brightness_select]);
        status_draw();
        if (player_screen_mode)
        {
            playing_time_update();
        }
    }
    else
    {
        pwm_set_gpio_level(TFT_BL, 0);
    }
}

// a new track was selected with keys 4 / 6 on the player screen
static void player_track_selected(bool save = true)
{
    if (save && sd_status)
    {
        player_state_save_now(); // the card is free between the two tracks
    }
    music_playing = 1;
    music_playing_pre = 0;
    player_screen_mode = true;
    play_start = now_ms();
    play_update = now_ms();
    status_bar_left_update(1);
    player_open();
}

// ---------------------------------------------------------------------------
// player / explorer keys
//   key1 : display on/off
//   key2 : up (explorer) / volume up (player)          long press repeats
//   key3 : display brightness
//   key4 : back (explorer) / previous track, long press seeks back (player)
//   key5 : open (explorer) / play-pause (player), long press: explorer
//   key6 : next track, long press seeks forward (player)
//   key7 : back
//   key8 : down (explorer) / volume down (player)      long press repeats
//   key9 : player screen; on the player screen: next view (standard /
//          large artwork / artwork only / text only / spectrum, which
//          steps through its 5 styles first);
//          long press: home screen
//   key10: playing mode
// ---------------------------------------------------------------------------
static void explorer_player_keys()
{
    read_keys();

    if ((key_num == 1) && (key_count == 0)) // display on / off
    {
        toggle_display();
    }
    else if (key_num == 2)
    {
        if (key_step())
        {
            if (player_screen_mode) // volume up
            {
                if (volume < 100)
                {
                    volume++;
                }
                player_volume_changed();
            }
            else
            {
                explorer_up();
            }
        }
    }
    else if ((key_num == 3) && (key_count == 0)) // change brightness
    {
        brightness_select++;
        if (brightness_select >= brightness_levels)
        {
            brightness_select = 0;
        }
        pwm_set_gpio_level(TFT_BL, brightness[brightness_select]);
        if (player_screen_mode)
        {
            int levels = brightness_levels;
            g_player.toast_level(ui::icon_sun, levels - brightness_select, levels, now_ms());
        }
    }
    else if ((key_num == 4) && key_long) // seek back
    {
        if (player_screen_mode)
        {
            seeking = true;
            if (key_step())
            {
                play_start += seek_step;
                if (pause)
                {
                    if ((int)pause_time < play_start)
                    {
                        play_start = pause_time;
                    }
                }
                else
                {
                    if (play_start > (int)now_ms())
                    {
                        play_start = now_ms();
                    }
                }
                playing_time_update();
            }
        }
    }
    else if ((key_num_pre == 4) && (key_num >= (num_keys + 1)) && key_long_pre) // seek
    {
        key_num_pre = key_num;
        if (player_screen_mode)
        {
            seek = true;
            while (seek)
            {
            }
        }
        seeking = false;
        playing_time_update();
    }
    else if ((key_num_pre == 4) && (key_num >= (num_keys + 1)))
    {
        key_num_pre = key_num;
        if (player_screen_mode) // previous music file
        {
            stop_music_wait();
            recursive_mutex_enter_blocking(&track_mutex);
            if (music_select == 0 || music_select > musics.size())
            {
                music_select = musics.size() - 1;
            }
            else
            {
                music_select--;
            }
            string file_name = musics[music_select];
            recursive_mutex_exit(&track_mutex);
            if (is_audio_file(file_name))
            {
                load_tag_core1();
                player_track_selected();
            }
        }
    }
    else if ((key_num == 4) && (key_count == 0)) // back
    {
        if (!player_screen_mode)
        {
            exploer_out();
        }
    }
    else if ((key_num == 5) && !key_long_pre && key_long) // long press: explorer
    {
        if (player_screen_mode)
        {
            player_screen_to_explorer();
        }
    }
    else if ((key_num_pre == 5) && (key_num >= (num_keys + 1)) && key_long_pre)
    {
        key_num_pre = (num_keys + 1);
        key_long = false;
    }
    else if ((key_num_pre == 5) && (key_num >= (num_keys + 1)))
    {
        key_num_pre = key_num;
        if (player_screen_mode)
        {
            if (music_playing)
            {
                if (pause) // play
                {
                    pause = false;
                    play_start = now_ms() - (pause_time - play_start);
                    status_bar_left_update(1);
                    g_player.toast_message(ui::icon_play, "再生", ui::col::accent, now_ms());
                }
                else // pause
                {
                    pause = true;
                    pause_time = now_ms();
                    status_bar_left_update(0);
                    g_player.toast_message(ui::icon_pause, "一時停止", ui::col::amber, now_ms());
                }
            }
            else // play
            {
                music_playing = 1;
                play_start = now_ms();
                status_bar_left_update(1);
                g_player.toast_message(ui::icon_play, "再生", ui::col::accent, now_ms());
            }
            playing_time_update();
        }
        else // select / in folder
        {
            explorer_in();
        }
    }
    else if ((key_num == 6) && key_long) // seek forward
    {
        if (player_screen_mode)
        {
            seeking = true;
            if (key_step())
            {
                play_start -= seek_step;
                uint32_t duration4seek = 300; // set 300 for unknown duration music file
                if (duration != 0)
                {
                    duration4seek = duration;
                }
                int playing_time_now;
                if (pause)
                {
                    playing_time_now = (int)((pause_time - play_start));
                }
                else
                {
                    playing_time_now = (int)((now_ms() - play_start));
                }
                if (playing_time_now > (int)(duration4seek * 1000))
                {
                    play_start += playing_time_now - duration4seek * 1000;
                }
                playing_time_update();
            }
        }
    }
    else if ((key_num_pre == 6) && (key_num >= (num_keys + 1)) && key_long_pre) // seek
    {
        key_num_pre = key_num;
        if (player_screen_mode)
        {
            seek = true;
            while (seek)
            {
            }
        }
        seeking = false;
        playing_time_update();
    }
    else if ((key_num_pre == 6) && (key_num >= (num_keys + 1)))
    {
        key_num_pre = key_num;
        if (player_screen_mode) // next music file
        {
            if (playing_mode == playing_mode_repeat_all)
            {
                repeat_next = true;
                music_playing = 0;
                music_playing_pre = 1;

                let_music_stop = true;

                while (let_music_stop)
                {
                }
                pause = false;

                music_playing = 1;
                music_playing_pre = 0;

                while (music_playing_pre == 0)
                {
                }

                while (repeat_next)
                {
                }

                player_screen_update = false; // shown right here
                player_track_selected(false); // already playing: saved on pause / stop
            }
            else
            {
                stop_music_wait();
                recursive_mutex_enter_blocking(&track_mutex);
                if ((music_select + 1) < musics.size())
                {
                    music_select++;
                }
                else
                {
                    music_select = 0;
                }
                string file_name = musics[music_select];
                recursive_mutex_exit(&track_mutex);
                if (is_audio_file(file_name))
                {
                    load_tag_core1();
                    player_track_selected();
                }
            }
        }
    }
    else if ((key_num == 7) && (key_count == 0)) // back
    {
        if (player_screen_mode)
        {
            player_screen_to_explorer();
        }
        else
        {
            exploer_out();
        }
    }
    else if (key_num == 8)
    {
        if (key_step())
        {
            if (player_screen_mode) // volume down
            {
                if (volume != 0)
                {
                    volume--;
                }
                player_volume_changed();
            }
            else
            {
                explorer_down();
            }
        }
    }
    else if ((key_num == 9) && !key_long_pre && key_long) // go home screen
    {
        key_long = false;
        key_num = 100;
        key_num_pre = 0;
        player_mode = player_explorer;
        explorer_select = 0;
        key_count = 100;
        player_screen_mode = false;
        music_playing = 0;
        music_playing_pre = 0;
        delete get_directory_list;
        get_directory_list = NULL;
        go_home();
    }
    else if ((key_num_pre == 9) && (key_num >= (num_keys + 1))) // show player screen
    {
        key_num_pre = key_num;
        if (!player_screen_mode)
        {
            if (music_select < musics.size())
            {
                player_screen_mode = true;
                player_open();
            }
        }
        else
        {
            g_player.next_view(now_ms(), time_info());
        }
    }
    else if ((key_num == 10) && (key_count == 0)) // change playing mode
    {
        playing_mode++;
        playing_mode %= playing_mode_num;
        playing_mode_write = true;
        status_draw();
        if (player_screen_mode)
        {
            g_player.toast_message(ui::icon_repeat, mode_names[playing_mode], ui::col::text, now_ms());
        }
    }

    if (key_num < 11)
    {
        key_count++;
    }

    if (display_on)
    {
        if (player_screen_mode)
        {
            g_player.tick(now_ms(), time_info());
            player_art_service();
            if (g_player.spectrum_on())
            {
                spectrum_service();
            }
        }
        else if (get_directory_list)
        {
            rotate_file_name_explorer();
        }
    }
}

static void system_keys()
{
    read_keys();

    if ((key_num == 2) || (key_num == 8))
    {
        if (key_step())
        {
            system_move(key_num == 2 ? -1 : 1);
        }
    }
    else if (((key_num == 4) || (key_num == 6) || (key_num == 5)) && (key_count == 0))
    {
        system_change(key_num == 4 ? -1 : 1);
    }
    else if ((key_num == 3) && ((now_ms() - time_hold) > 1000)) // flash mode
    {
        ui::message_draw(ui::icon_usb, "書き換えモード", "PCにUF2ファイルをコピー", ui::col::accent);
        sleep_ms(1000);
        reset_usb_boot(0, 0);
    }
    else if (((key_num == 7) || (key_num == 9) || (key_num == 1) || (key_num == 10)) && (key_count == 0))
    {
        if (ui_settings_dirty && sd_status)
        {
            ui_settings_dirty = false;
            ui_settings_save(ui::current_theme(), spectrum_mask);
        }
        if (hw_settings_dirty && sd_status)
        {
            hw_settings_dirty = false;
            hardware_settings_save();
        }
        go_home();
    }

    if (key_num < 11)
    {
        key_count++;
    }

    if ((now_ms() - system_bat_time) > 2000) // battery
    {
        system_bat_time = now_ms();
        status_draw();
        system_build();
        system_draw_list();
    }
}

static bool usb_volume_dirty = false;
static uint32_t usb_volume_changed_ms = 0;

static void usb_dac_keys()
{
    // save the volume 2 s after the last change
    if (usb_volume_dirty && (now_ms() - usb_volume_changed_ms) > 2000)
    {
        usb_volume_dirty = false;
        if (sd_status)
        {
            usb_volume_save(volume);
        }
    }

    static int uac_bit_pre = 0;
    static int uac_freq_pre = 0;
    if ((uac_bit_pre != bit_uac2) || (uac_freq_pre != freq_uac2))
    {
        uac_bit_pre = bit_uac2;
        uac_freq_pre = freq_uac2;
        bool nomem = (bit_uac2 < 0) || (freq_uac2 < 0);
        bool streaming = !nomem && ((bit_uac2 != 0) || (freq_uac2 != 0));
        if (display_on)
        {
            ui::usb_format(bit_uac2, freq_uac2, nomem);
        }
        status_bar_left_update(streaming);
    }

    if ((now_ms() - system_bat_time) > 10000) // update voltage
    {
        system_bat_time = now_ms();
        if (display_on)
        {
            get_v_bat();
            status_draw();
        }
    }

    read_keys();

    if ((key_num == 1) && (key_count == 0)) // display on / off
    {
        toggle_display();
        if (display_on)
        {
            usb_screen();
        }
    }
    else if ((key_num == 2) || (key_num == 8)) // volume up / down (long press repeats)
    {
        if (key_step())
        {
            if ((key_num == 2) && (volume < 100))
            {
                volume++;
            }
            else if ((key_num == 8) && (volume > 0))
            {
                volume--;
            }
            usb_volume_changed_ms = now_ms();
            usb_volume_dirty = true;
            if (display_on)
            {
                status_volume_changed();
                ui::usb_volume(volume);
            }
        }
    }
    else if ((key_num == 3) && (key_count == 0)) // brightness
    {
        brightness_select = (brightness_select + 1) % brightness_levels;
        if (display_on)
        {
            pwm_set_gpio_level(TFT_BL, brightness[brightness_select]);
        }
    }

    if (key_num < 11)
    {
        key_count++;
    }
}

static void dac_menu_keys()
{
    if ((now_ms() - system_bat_time) > 5000) // update voltage
    {
        system_bat_time = now_ms();
        get_v_bat();
        status_draw();
    }

    read_keys();

    if ((key_num == 2) || (key_num == 8) || (key_num == 4) || (key_num == 6))
    {
        if (key_step())
        {
            if (key_num == 2)
            {
                if (dac_menu_sel > 0)
                {
                    dac_menu_sel--;
                    dac_menu_draw();
                }
            }
            else if (key_num == 8)
            {
                if (dac_menu_sel + 1 < dac_menu_item_num())
                {
                    dac_menu_sel++;
                    dac_menu_draw();
                }
            }
            else if (dac_menu_item_num() > 0)
            {
                // value step grows the longer the key is held
                uint32_t held = now_ms() - time_hold;
                int step = (held > 3000) ? 100 : (held > 1500) ? 10 : 1;
                dac_menu_change((key_num == 6) ? 1 : -1, step);
            }
        }
    }
    else if (key_num == 11)
    {
    }
    else if (key_num == 100)
    {
    }
    else if (key_count == 0)
    {
        write_digital_filter(); // filter + parameters
        apply_dac_settings();
        go_home();
    }

    if (key_num < 11)
    {
        key_count++;
    }
}

void core1()
{
    // ADC for battery voltage sensing
    adc_init();
    adc_gpio_init(29);
    adc_select_input(3);

    // tft
    tft.init();
    tft.setRotation(1);
    tft.setSwapBytes(true); // the UI and the JPEG decoder use native RGB565
    {
        int theme = 0, mask = ui::spectrum_default_mask;
        if (sd_status)
        {
            ui_settings_load(&theme, &mask); // core0 waits for core1 here: the card is free
        }
        ui::set_theme(theme);
        spectrum_mask = (uint16_t)mask;
        g_player.set_spectrum_styles(spectrum_mask);
    }
    tft.fillScreen(ui::col::bg);
    ui::set_push(tft_push);

    // display brightess
    pwm_set_gpio_level(TFT_BL, 100);

    get_v_bat();
    status_bar_left_update(0);

    home_tft();

    init_key();

    apply_dac_settings();

    wait_core1_setup = false;

    if ((!gpio_get(buttons_pin[usb_dac_button1])) || (!gpio_get(buttons_pin[usb_dac_button2])))
    {
        enter_usb_dac_mode();
    }
    else if (file_exist)
    {
        sleep_ms(10); // wait a bit to avoid uncontrollable when usb is connected
        home_screen_mode = false;
        load_tag_core1();
        recursive_mutex_enter_blocking(&track_mutex);
        if (get_directory_list && get_directory_list->jpeg_file != "")
        {
            jpeg_file_name = music_path + "/" + get_directory_list->jpeg_file;
        }
        else
        {
            jpeg_file_name = "";
        }
        recursive_mutex_exit(&track_mutex);

        music_playing = 1;
        music_playing_pre = 0;
        pause = true;
        pause_time = now_ms();
        player_screen_mode = true;
        play_start = now_ms();
        play_update = now_ms();
        status_bar_left_update(0);
        player_open();
    }

    while (1)
    {
        if (home_screen_mode)
        {
            uint8_t key = 100;
            if (key_interrupt)
            {
                key = get_key();
                key_interrupt = false;
            }
            if (key == 2)
            {
                home_up();
            }
            else if (key == 5)
            {
                home_select();
            }
            else if (key == 8)
            {
                home_down();
            }
        }
        else if (player_mode == player_explorer)
        {
            explorer_player_keys();
        }
        else if (player_mode == player_system) // system
        {
            system_keys();
        }
        else if (usb_dac_mode)
        {
            usb_dac_keys();
        }
        else if (player_mode == dac) // dac setting
        {
            dac_menu_keys();
        }

        player_state_service(); // settings are written from this core, not the audio core

        if (display_on)
        {
            status_service();
        }

        if (status_bar_left_request >= 0)
        {
            int8_t req = status_bar_left_request;
            status_bar_left_request = -1;
            status_bar_left_update(req);
        }

        // track changed by core0 (end of track, gapless next, repeat)
        if (player_screen_update)
        {
            player_screen_update = false;
            if (player_screen_mode)
            {
                player_open();
            }
        }
    }
}
