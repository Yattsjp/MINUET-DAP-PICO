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


#include "minuet_dap_pico.h"
#include "pico/multicore.h"
#include "hardware/adc.h"
#include "hardware/pwm.h"
#include "hardware/watchdog.h"
#include "pico/bootrom.h"
#include "i2c_devices.h"
#include "ui/ui_screens.h"
#include "m4a_tag.h"
#include "ui/spectrum.h"
#include "audio_out.h"
#include "eq_settings.h"
#include "fx.h"
#include <algorithm>
#include "audio_decoder.h"
#include "playlist.h"
#include "pngle.h"
#include "heap_util.h"
#include "flac_decoder.h"
#include "m4a_decoder.h"
#include "charger.h"
#include <cmath>

FATFS FatFs;


uint32_t stack_core1[stack_core1_size];

recursive_mutex_t track_mutex; // initialised at the top of main()
volatile int8_t status_bar_left_request = -1;

dac *dac1 = NULL;

getDirectoryList *get_directory_list;

volatile bool key_interrupt = false;

#define home_items ui::home_count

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
// home cards: Explorer, USB-DAC, 音質 (the sound page of System), DAC, System
enum
{
    home_explorer,
    home_usb_dac,
    home_sound,
    home_dac,
    home_system
};
static bool sys_sound_only = false; // System opened at its sound page from home: L← goes home
volatile uint16_t explorer_select = 0; // explorer: row of the selected entry on screen
static int ex_saved_sel = 0, ex_saved_row = 0; // explorer position while away
static uint32_t dropouts = 0; // output underruns while playing

#define time_long 400         // long press after 400 ms
#define time_long_interval 70 // repeat every 70 ms
volatile uint32_t time_hold = 0;
volatile uint32_t time_hold_multi = 0;

volatile uint8_t key_num = 100;
volatile bool key_long = false;
volatile uint64_t key_count = 100;
volatile uint8_t key_num_pre = 0;

volatile bool music_playing = 0;
volatile bool music_playing_pre = 0;

unsigned int duration;

volatile int play_start;

volatile bool player_screen_mode = false;

volatile uint8_t volume = 40;

string playlist_file = "";



string music_path = "";
vector<string> musics;
uint16_t music_select = 65534;

volatile bool player_screen_update = false;

volatile bool pause = false;

volatile uint32_t pause_time = 0;

volatile bool let_music_stop = false;

uint8_t buttons_pin[10] = MINUET_BUTTON_PINS; // boards/board_pins.h


float conversion_factor = 3.3f / (1 << 12);

float v_bat = 0.0;
string v_bat_string = "";

volatile bool display_on = true;

uint32_t system_bat_time = 0;

string pmp_file = "file.txt";
string pmp_file2 = "file2.txt";
#ifdef MINUET_PPDZ
string pmp_path = ".ppdap"; // settings folder on the SD card (as the original firmware)
#else
string pmp_path = ".minuet_dap_pico"; // settings folder on the SD card
#endif
string pmp_vol = "volume.txt";
string pmp_playing_mode = "playing_mode.txt";

volatile bool file_exist = false;
volatile bool volume_write = false;
volatile bool playing_mode_write = false;


pico_tag *pico_tag1;

volatile uint32_t audio_start_seek = 0;

volatile bool seeking = false;
volatile bool seek = false;

TFT_eSPI tft = TFT_eSPI();


// backlight levels: the Model B backlight is brighter at the same level
static const uint8_t brightness_standard[5] = {100, 45, 42, 38, 35};
static const uint8_t brightness_model_b[5] = {100, 25, 18, 13, 8};
#define brightness_levels 5
#define brightness_table (board_model_b ? brightness_model_b : brightness_standard)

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
static string path_norm(const string &p);
static void explorer_message(const char *text);
void exploer_out();
void init_key();
void core1();

static inline uint32_t now_ms()
{
    return to_ms_since_boot(get_absolute_time());
}

// Waits for core0 to finish a request; never forever: a stuck core0 must
// not freeze the keys and the screen as well.
template <class Done>
static bool wait_core0(Done done, uint32_t limit_ms)
{
    uint32_t t0 = now_ms();
    while (!done())
    {
        if ((now_ms() - t0) > limit_ms)
        {
            printf("core0 did not answer in %u ms\n", (unsigned)limit_ms);
            return false;
        }
        tight_loop_contents();
    }
    return true;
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

// hold switch on (pin pulled to GND): keys locked
static bool hold_on()
{
#if MINUET_HOLD_ONLY_MODEL_B
    return board_model_b && !gpio_get(hold_pin);
#else
    return !gpio_get(hold_pin);
#endif
}

static void status_draw()
{
    g_status.hold = hold_on();
    g_status.mode = usb_dac_mode ? 0 : playing_mode;
    g_status.sd_error = !sd_status;
    g_status.usb = usb_dac_mode;
    g_status.volume = volume;
    g_status.vbat_mv = vbat_mv();
    g_status.vol_highlight = (int32_t)(vol_highlight_until - now_ms()) > 0;
    g_status.charge = charger_state;
    g_status.blink = ((now_ms() / 1000) & 1) != 0;
    ui::draw_status(g_status);
}

// 1: playing, 0: paused (or stopped when nothing is paused)
void status_bar_left_update(uint8_t play_mode)
{
    g_status.play = play_mode ? ui::st_play : (pause ? ui::st_pause : ui::st_stop);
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
    // charge state: redrawn when it changes, every second while charging
    // (blinking bolt)
    static uint8_t charge_shown = 0;
    static uint32_t blink_t = 0;
    if ((charger_state != charge_shown) || ((charger_state == charge_charging) && (now - blink_t) >= 1000))
    {
        charge_shown = charger_state;
        blink_t = now;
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

// the file being played: core1 reads its next block ahead (core0 decodes)
extern SdSource *source;
extern "C" volatile uint32_t sd_recoveries, sd_errors, sd_longest_ms;
extern "C" volatile int sd_last_error;
static inline void read_ahead()
{
    SdSource *s = source;
    if (s)
    {
        s->prefetch_service();
    }
}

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
        read_ahead();
        sleep_us(500);
    }
}

bool tft_output(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t *bitmap)
{
    read_ahead();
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

    // stop drawing as soon as a key that changes the screen is pressed (right
    // stick, back, view), so the UI reacts immediately; volume keys do not
    static const uint8_t nav_keys[7] = {2, 4, 5, 6, 7, 8, 10};
    for (int k = 0; k < 7; k++)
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
static bool art_prepare(uint32_t w, uint32_t h, bool jpeg = true)
{
    if (w == 0 || h == 0)
    {
        return false;
    }
    art_corner_init();
    int big = w > h ? w : h;
    // largest JPEG scale that still leaves at least the box size
    int scale = 1;
    while (jpeg && scale < 8 && (big / (scale * 2)) >= art_box.w)
    {
        scale *= 2;
    }
    if (jpeg)
    {
        TJpgDec->setJpgScale(scale);
    }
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

// start of an embedded picture (JPEG or PNG) in the first bytes of the
// picture block; 0 if none
uint32_t get_cover_offset(string file_name, uint32_t offset, bool *png)
{
    *png = false;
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
        if (buf[i] == 0x89 && buf[i + 1] == 'P' && buf[i + 2] == 'N' && buf[i + 3] == 'G')
        {
            *png = true;
            return offset + i;
        }
    }
    return 0;
}

// ---- PNG pictures: decoded as a stream, one row at a time -----------------
static struct
{
    uint16_t *row = nullptr;
    uint32_t w = 0;
    bool started = false;
    bool stop = false;
} png_s;

static void png_init(pngle_t *p, uint32_t w, uint32_t h)
{
    pngle_ihdr_t *hd = pngle_get_ihdr(p);
    // interlaced pictures arrive in passes, not rows: not shown
    if (hd->interlace || w == 0 || w > 4096 || (decoder_heap_room() < w * 2 + 4 * 1024) || !art_prepare(w, h, false))
    {
        png_s.stop = true;
        return;
    }
    png_s.row = (uint16_t *)dheap_malloc(w * 2);
    png_s.w = w;
    png_s.started = (png_s.row != nullptr);
    png_s.stop = !png_s.started;
}

static void png_draw(pngle_t *p, uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint8_t rgba[4])
{
    (void)p;
    (void)w;
    (void)h;
    if (png_s.stop || x >= png_s.w)
    {
        return;
    }
    uint16_t c = (uint16_t)(((rgba[0] & 0xF8) << 8) | ((rgba[1] & 0xFC) << 3) | (rgba[2] >> 3));
    if (rgba[3] != 255)
    {
        c = ui::blend(ui::col::bg, c, rgba[3] + 1); // transparency over the background
    }
    png_s.row[x] = c;
    if (x == png_s.w - 1)
    {
        if (!tft_output(0, (int16_t)y, (uint16_t)png_s.w, 1, png_s.row))
        {
            png_s.stop = true; // a key was pressed
        }
    }
}

// PNG at `offset` of `file` (`size` bytes, 0 = to the end); true if drawing began
static bool draw_png(const string &file, uint32_t offset, uint32_t size)
{
    if (decoder_heap_room() < PNGLE_T_SIZE + 24 * 1024)
    {
        return false; // the decoder needs about 44 KB (decoder heap)
    }
    FIL f;
    if (f_open(&f, file.c_str(), FA_READ) != FR_OK)
    {
        return false;
    }
    if (size == 0)
    {
        size = (uint32_t)f_size(&f) - offset;
    }
    f_lseek(&f, offset);
    pngle_t *p = pngle_new();
    if (!p)
    {
        f_close(&f);
        return false;
    }
    png_s.row = nullptr;
    png_s.w = 0;
    png_s.started = false;
    png_s.stop = false;
    pngle_set_init_callback(p, png_init);
    pngle_set_draw_callback(p, png_draw);

    static uint8_t buf[1024];
    size_t keep = 0;
    while ((size > 0) && !png_s.stop)
    {
        UINT br = 0;
        UINT want = (UINT)(sizeof(buf) - keep);
        if (want > size)
        {
            want = size;
        }
        if (f_read(&f, buf + keep, want, &br) != FR_OK || br == 0)
        {
            break;
        }
        size -= br;
        size_t len = keep + br;
        int fed = pngle_feed(p, buf, len);
        if (fed < 0)
        {
            break; // not a picture we can read
        }
        keep = len - (size_t)fed;
        if (keep > 0)
        {
            memmove(buf, buf + fed, keep);
        }
        if (keep >= sizeof(buf))
        {
            break;
        }
    }
    f_close(&f);
    pngle_destroy(p);
    bool started = png_s.started;
    dheap_free(png_s.row);
    png_s.row = nullptr;
    return started;
}

static bool is_png_name(const string &name)
{
    size_t n = name.size();
    return n > 4 && (name[n - 4] == '.') && ((name[n - 3] | 0x20) == 'p') && ((name[n - 2] | 0x20) == 'n') &&
           ((name[n - 1] | 0x20) == 'g');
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
        // in the decoder heap, like the audio decoders: short lived
        TJpgDec = dheap_new<TJpg_Decoder>();
    }
    if (!TJpgDec)
    {
        return 0; // no room now
    }
    TJpgDec->setJpgScale(1);
    TJpgDec->setCallback(tft_output);

    bool drawn = false;
    art_tick_t = now_ms();
    // let the new track fill the output buffer before the card is shared
    art_yield_to_audio(800);
    if ((jpeg_name != "") && is_png_name(jpeg_name))
    {
        drawn = draw_png(jpeg_name, 0, 0);
    }
    else if (jpeg_name != "")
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
        bool png = false;
        uint32_t art_offset = get_cover_offset(music_filename, cover_offset, &png);
        if (png && art_offset >= cover_offset && art_offset > 0)
        {
            drawn = draw_png(music_filename, art_offset, cover_size - (art_offset - cover_offset));
        }
        else if (art_offset >= cover_offset && art_offset > 0)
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

    dheap_delete(TJpgDec);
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
static int play_position_ms()
{
    int ms;
    if (pause || !music_playing)
    {
        ms = (int)((long)pause_time - (long)play_start);
    }
    else
    {
        ms = (int)now_ms() - play_start;
    }
    return ms < 0 ? 0 : ms;
}

static ui::TimeInfo time_info()
{
    ui::TimeInfo t;
    t.elapsed_s = play_position_ms() / 1000;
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
// folder picture of `dir` (JPEG first, else PNG; the first by name), "" if
// there is none. The last answer is kept: a playlist often stays in a folder.
static string folder_picture(const string &dir)
{
    static string cached_dir = "\x01", cached;
    if (dir == cached_dir)
    {
        return cached;
    }
    getDirectoryList w;
    w.path = dir;
    w.update();
    cached_dir = dir;
    cached = (w.jpeg_file != "") ? path_norm(dir + "/" + w.jpeg_file) : "";
    return cached;
}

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
    bool in_playlist = !playlist_file.empty();
    recursive_mutex_exit(&track_mutex);
    if (in_playlist)
    {
        // the folder picture of each track
        jpeg_file_name = folder_picture(path_dir("/" + file));
    }
    file = path_name(file);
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

// analyses what is about to be played (spectrum.h); false: nothing plays
static int16_t analysed_mid[spectrum::fft_n], analysed_side[spectrum::fft_n];

static bool analyse_audio()
{
    uint32_t rate = bus_rate; // the ring holds audio at the bus rate (upsampled)
    uint32_t step = rate >= 176400 ? 4 : (rate >= 88200 ? 2 : 1);
    float g = audio_out_get_gain();
    uint32_t ms_l = 0, ms_r = 0, pk_l = 0, pk_r = 0;
    // the samples in the output ring are scaled by the software volume: the
    // displays get them back at full level, so they do not depend on it
    uint32_t comp = 65536;
    if (g > 0.0f && g < 1.0f)
    {
        float f = 65536.0f / g;
        comp = (f > 65536.0f * 4096.0f) ? 65536u * 4096u : (uint32_t)f;
    }
    bool have = music_playing && !pause && (g > 0.0f) && (rate > 0) &&
                (audio_out_peek_mono(analysed_mid, spectrum::fft_n, step, &ms_l, &ms_r, &pk_l, &pk_r, analysed_side, comp) ==
                 (uint32_t)spectrum::fft_n);
    if (have)
    {
        spectrum::configure((int)(rate / step));
        const int gain_db = 0; // already compensated above
        spectrum::analyze(analysed_mid, gain_db);
        spectrum::vu_update(ms_l, ms_r, gain_db);
        spectrum::lr_update(ms_l, ms_r, pk_l, pk_r, gain_db);
    }
    else
    {
        spectrum::vu_decay();
        spectrum::lr_decay();
    }
    return have;
}

// spectrum view, ~25 frames / s
static void spectrum_service()
{
    static uint32_t last = 0;
    static bool idle_drawn = false;
    uint32_t now = now_ms();
    // the level meter (style 7) is updated more often: it should be quick
    uint32_t interval = (g_player.spectrum_style() == 7) ? 25 : 40;
    if ((now - last) < interval)
    {
        return;
    }
    last = now;
    if (analyse_audio())
    {
        ui::set_wave(analysed_mid, spectrum::fft_n);
        ui::set_stereo(analysed_mid, analysed_side, spectrum::fft_n);
        idle_drawn = false;
    }
    else
    {
        static const int16_t flat[2] = {0, 0};
        ui::set_wave(flat, 2);
        ui::set_stereo(flat, flat, 2);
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
    {
        ui::TimeInfo t = time_info();
        ui::set_transport(t.elapsed_s, t.duration_s, music_playing && !pause);
    }
    g_player.spectrum_frame(spectrum::levels(), spectrum::peaks(), spectrum::bands);
}

// ---- lyrics view ------------------------------------------------------------
static int lyrics_read(void *ctx, uint32_t pos, uint8_t *buf, int n)
{
    FIL *f = (FIL *)ctx;
    UINT br = 0;
    if ((f_tell(f) != pos) && (f_lseek(f, pos) != FR_OK))
    {
        return 0;
    }
    return f_read(f, buf, (UINT)n, &br) == FR_OK ? (int)br : 0;
}

static uint16_t lyrics_sjis(uint16_t code)
{
    return ff_oem2uni(code, 932);
}

// the file with the name of the song and .lrc (or else .txt) next to it
static void lyrics_load_service()
{
    if (!g_player.lyrics_wanted())
    {
        return;
    }
    recursive_mutex_enter_blocking(&track_mutex);
    string name = (music_select < musics.size()) ? music_path + "/" + musics[music_select] : "";
    recursive_mutex_exit(&track_mutex);
    size_t dot = name.find_last_of('.');
    if ((dot != string::npos) && (name.find('/', dot) == string::npos))
    {
        name.resize(dot);
    }
    static const char *const ext[] = {".lrc", ".txt"};
    for (const char *e : ext)
    {
        FIL f;
        if (name.empty() || (f_open(&f, (name + e).c_str(), FA_READ | FA_OPEN_EXISTING) != FR_OK))
        {
            continue;
        }
        ui::LyricsKind kind = g_player.load_lyrics(lyrics_read, &f, lyrics_sjis);
        f_close(&f);
        if (kind != ui::lyrics_none)
        {
            return;
        }
    }
    g_player.load_lyrics(nullptr, nullptr, nullptr);
}

static void lyrics_service()
{
    static uint32_t last = 0;
    lyrics_load_service();
    uint32_t now = now_ms();
    if ((now - last) < 40)
    {
        return;
    }
    last = now;
    ui::LyricsPulse p;
    p.elapsed_ms = play_position_ms();
    p.duration_ms = (int)duration * 1000;
    p.playing = music_playing && !pause && !seeking;
    if (p.playing && analyse_audio())
    {
        // how loud the music is, and its bass
        int l = spectrum::lr_rms(0), r = spectrum::lr_rms(1);
        l = l > r ? l : r;                  // 0 .. 1024: -48 .. 0 dBFS
        l = (l * 48 / 1024 - 8) * 256 / 28; // -40 .. -12 dBFS
        p.loudness = l < 0 ? 0 : (l > 256 ? 256 : l);
        const uint8_t *b = spectrum::levels();
        int bass = b[0];
        for (int i = 1; i < 4; i++)
        {
            bass = b[i] > bass ? b[i] : bass;
        }
        p.bass = bass;
    }
    g_player.lyrics_draw(p, now);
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
    if (get_directory_list && get_directory_list->truncated)
    {
        explorer_message("多すぎるため一部のみ表示");
    }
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

        wait_core0([] { return !let_music_stop; }, 3000);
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
    else if (is_playlist_name(get_directory_list->name_list[player_select]))
    {
        string list_path = path_norm(get_directory_list->path + "/" + get_directory_list->name_list[player_select]);
        stop_music_wait();
        vector<string> tracks;
        if (!playlist_load(list_path, tracks))
        {
            explorer_message("再生できる曲がありません");
            return;
        }
        recursive_mutex_enter_blocking(&track_mutex);
        playlist_file = list_path;
        music_path = "";
        musics.swap(tracks);
        music_select = 0;
        jpeg_file_name = "";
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
        status_bar_left_update(1);
        player_open();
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
        playlist_file = "";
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
    int pos = (dac1->get_digital_filter_num() > 0) ? (item - 1) : item;
    return (pos < 0) ? pos : dac1->get_param_order(pos);
}

// a note for the last item of a list (a header: for its whole section);
// shown on the line under the list while it is selected
static void attach_note(vector<ui::ListItem> &items, const string &t)
{
    if (t.empty() || items.empty())
    {
        return;
    }
    string &n = items.back().note;
    n += n.empty() ? t : ("　" + t);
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
            items.push_back({dac1->get_param_name(p), trim(dac1->get_param_value_str(p, dac_param_values[p])),
                             dac1->get_param_note(p)});
        }
    }
    ui::dac_menu_draw(trim(dac_data_string[2]), items, dac_menu_sel,
                      items.empty() ? "L←戻る" : "R↑↓選択 R←→変更 L←戻る");
}

static void dac_menu_change(int dir, int step)
{
    int p = dac_menu_param(dac_menu_sel);
    if (p < 0)
    {
        int num = dac1->get_digital_filter_num();
        digital_filter = (digital_filter + dir + num) % num;
        I2cLock lock;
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
        I2cLock lock;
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
static uint32_t spectrum_mask = ui::spectrum_default_mask;
static bool ui_settings_dirty = false;
static vector<ui::ListItem> sys_items;
static int sys_sel = 1, sys_top = 0;
static const int sys_theme_row = 1, sys_display_off_row = 2, sys_lyrics_row = 3, sys_spec_first = 5;

// automatic display off (System screen), seconds; 0 = never
static const int display_off_secs[] = {0, 15, 30, 60, 180, 300};
static const char *display_off_names[] = {"オフ", "15秒", "30秒", "1分", "3分", "5分"};
static const int display_off_choices = 6;
static int display_off_sel = 0;
static uint32_t last_activity_ms = 0;

// display settings kept on the card: saved (when nothing plays) if changed
static UiSettings ui_saved;

static void remember_ui(bool quiet = false)
{
    UiSettings u;
    u.theme = ui::current_theme();
    u.spectrum_mask = spectrum_mask;
    u.brightness = brightness_select;
    u.view = g_player.view();
    u.spec_style = g_player.spectrum_style();
    u.display_off = display_off_sel;
    u.soft_volume = softvol ? 1 : 0;
    u.upsampling = upsampling_mode;
    u.ups_filter = upsampling_filter;
    u.charge_hold = charge_while_playing_off ? 1 : 0;
    u.eq_on = eq_on ? 1 : 0;
    u.eq_preset = eq_preset;
    u.crossfeed = crossfeed_level;
    u.loudness = loudness_level;
    u.tone_tilt = tone_tilt;
    u.vocal = vocal_level;
    u.width = width_level;
    u.tube = tube_level;
    u.bass = bass_level;
    u.night = night_level;
    u.lyrics = g_player.lyrics_size();
    for (int i = 0; i < MINUET_EQ_BANDS; i++)
    {
        u.eq_band[i][0] = eq_custom[i].type;
        u.eq_band[i][1] = eq_custom[i].freq;
        u.eq_band[i][2] = eq_custom[i].gain;
        u.eq_band[i][3] = eq_custom[i].q;
    }
    if (!(u == ui_saved))
    {
        ui_saved = u;
        settings_save_later_ui(u, quiet);
    }
}
static const int sys_volume_row = sys_spec_first + ui::spectrum_styles + 1;
// rows after the upsampling settings (shown for DACs fed I2S only): set by
// system_build()
static int sys_ups_row = -1, sys_ups_filter_row = -1;
static int sys_charge_row = -1; // "no charging while playing" (MINUET DAP PICO board)
static int sys_hw_first = sys_volume_row + 2;
static bool hw_settings_dirty = false;
static int sys_flash_row = sys_hw_first + hw_settings_num + 1;

// upsampling: names and notes (shown under the setting)
static const char *const ups_mode_names[3] = {"オフ", "2倍", "4倍"};
static const char *const ups_filter_names[3] = {"シャープ", "スロー", "最小位相"};
static const char *const ups_mode_notes[3][3] = {
    {"44.1/48kHzの曲を2倍か", "4倍にしてDACへ送ります", ""},
    {"出力 88.2/96kHz", "CPU負荷：中", "変更時は一瞬途切れます"},
    {"出力 176.4/192kHz", "CPU負荷：大 250MHz推奨", "音切れ時は2倍かオフに"},
};
static const char *const ups_filter_notes[3][2] = {
    {"直線位相・急峻な標準型", "20kHzまで平坦"},
    {"直線位相・緩やかな減衰", "20kHzで-1.7dB 超高域が残る"},
    {"プリエコーなし(IIR)", "位相は高域で回ります"},
};
static const char *ups_quick_hint(bool filter_row)
{
    if (filter_row)
    {
        static const char *const h[3] = {"直線位相・急峻な標準型", "緩やかな減衰・柔らかめ", "プリエコーなし"};
        return h[upsampling_filter % 3];
    }
    return "44.1/48kHzの曲のみ有効";
}

// hardware rows shown: the USB-DAC feedback format (the last) only matters
// with the TinyUSB of the RP2350 build
#if PICO_RP2040
static const int hw_rows = hw_usb_host;
#else
static const int hw_rows = hw_settings_num;
#endif

static const char *hw_setting_label(int i)
{
    static const char *l[hw_settings_num] = {"ボード", "クロック", "FPGA ΔΣ", "SD高速読込", "CPU", "クロック駆動", "USB-DACの相手"};
    return l[i];
}

static const char *hw_setting_value(int i, int v)
{
    static const char *names[hw_settings_num][5] = {
        {"自動", "標準", "Model B"},
        {"自動", "内蔵", "外部ボード"},
        {"自動", "オン", "オフ"},
        {"オフ", "オン"},
        {"200MHz", "250MHz"},
        // Si5351A output drive; standard: 8 mA, the others are for tests
        {"標準 8mA", "2mA", "4mA", "6mA", "8mA"},
        // feedback format of the USB-DAC (Windows needs 16.16, macOS 10.14)
        {"Windows/Linux", "Mac"},
    };
    return names[i][(v >= 0 && v < hardware_setting_choices(i)) ? v : 0];
}

// ---- sound page (System › 音声 › 音質調整): equalizer, crossfeed, loudness ----
static bool sys_eq = false;  // the equalizer page is shown
static int sys_eq_row = -1;  // its row on the main page
static vector<int> sys_eq_ids; // what each row of the page changes (-1: nothing)
enum
{
    eqr_on = 1,
    eqr_preset,
    eqr_copy,  // the shown preset into the custom bands
    eqr_reset, // the custom bands back to flat
    eqr_file,  // AutoEQ file to read
    eqr_load,  // read it
    eqr_xfeed,
    eqr_loud,
    eqr_tilt,
    eqr_vocal,
    eqr_width,
    eqr_tube,
    eqr_bass,
    eqr_night,
    eqr_graph, // the graphic view of the custom bands
    eqr_band = 100, // + band * 4 + field (type, frequency, gain, Q)
};
// 1/3 octave frequencies, Q x 10
static const uint16_t eq_freqs[] = {20,   25,   31,   40,   50,   63,   80,   100,  125,   160,   200,
                                    250,  315,  400,  500,  630,  800,  1000, 1250, 1600,  2000,  2500,
                                    3150, 4000, 5000, 6300, 8000, 10000, 12500, 16000, 20000};
static const uint16_t eq_qs[] = {30, 40, 50, 60, 70, 80, 100, 120, 140, 170, 200, 250, 300, 400, 500, 700, 1000};
// AutoEQ files in EQ_AUTOEQ_DIR (read when the page opens)
static vector<string> eq_files;
static int eq_file_sel = 0;
static string eq_load_result;

static void eq_scan_files()
{
    eq_files.clear();
    DIR d;
    FILINFO fi;
    if (f_opendir(&d, EQ_AUTOEQ_DIR) == FR_OK)
    {
        while (f_readdir(&d, &fi) == FR_OK && fi.fname[0] && eq_files.size() < 64)
        {
            string n = fi.fname;
            if (!(fi.fattrib & AM_DIR) && n.size() > 4 &&
                (n.compare(n.size() - 4, 4, ".txt") == 0 || n.compare(n.size() - 4, 4, ".TXT") == 0))
            {
                eq_files.push_back(n);
            }
        }
        f_closedir(&d);
    }
    std::sort(eq_files.begin(), eq_files.end());
    if (eq_file_sel >= (int)eq_files.size())
    {
        eq_file_sel = 0;
    }
}

static string eq_q_text(int q)
{
    char b[12];
    if (q % 10 == 0)
    {
        snprintf(b, sizeof(b), "%d.%d", q / 100, (q % 100) / 10);
    }
    else
    {
        snprintf(b, sizeof(b), "%d.%02d", q / 100, q % 100);
    }
    return b;
}
static const int eq_shelf_q_max = 7; // shelves: Q up to 1.0 (no bump)

static string eq_freq_text(int f)
{
    char b[16];
    if (f >= 1000)
    {
        if (f % 1000 == 0)
        {
            snprintf(b, sizeof(b), "%dkHz", f / 1000);
        }
        else if (f % 100 == 0)
        {
            snprintf(b, sizeof(b), "%d.%dkHz", f / 1000, (f % 1000) / 100);
        }
        else
        {
            snprintf(b, sizeof(b), "%d.%02dkHz", f / 1000, (f % 1000) / 10);
        }
    }
    else
    {
        snprintf(b, sizeof(b), "%dHz", f);
    }
    return b;
}

static string eq_db_text(int tenth)
{
    char b[16];
    int a = tenth < 0 ? -tenth : tenth;
    snprintf(b, sizeof(b), "%s%d.%ddB", tenth < 0 ? "-" : (tenth > 0 ? "+" : "±"), a / 10, a % 10);
    return b;
}

// step through a table: the next entry above / below v
template <class T, size_t N> static int eq_step(const T (&t)[N], int v, int dir, size_t n = N)
{
    if (dir > 0)
    {
        for (size_t i = 0; i < n; i++)
        {
            if (t[i] > v)
            {
                return t[i];
            }
        }
        return t[n - 1];
    }
    for (size_t i = n; i-- > 0;)
    {
        if (t[i] < v)
        {
            return t[i];
        }
    }
    return t[0];
}

// short summary for the main page
static string eq_summary()
{
    string t;
    auto add = [&](const char *w) {
        t += t.empty() ? "" : "・";
        t += w;
    };
    if (eq_on && eq_preset != eq_preset_flat)
    {
        add("EQ");
    }
    if (crossfeed_level > 0)
    {
        add("クロス");
    }
    if (loudness_level > 0)
    {
        add("ラウド");
    }
    if (tone_tilt || vocal_level || width_level || tube_level || bass_level || night_level)
    {
        add("味付け");
    }
    return t.empty() ? string("オフ") : t;
}

static string tone_text()
{
    char b[24];
    snprintf(b, sizeof(b), tone_tilt < 0 ? "暖かい %d" : (tone_tilt > 0 ? "明るい %d" : "標準"), abs(tone_tilt));
    return b;
}

static string signed_text(int v)
{
    char b[12];
    snprintf(b, sizeof(b), v ? "%+d" : "標準", v);
    return b;
}

static int step_limited(int v, int dir, int most) // stops at both ends
{
    v += dir;
    return v > most ? most : (v < -most ? -most : v);
}

static void eq_changed()
{
    eq_settings_apply(); // works out the coefficients (core1)
    ui_settings_dirty = true;
}

static bool sys_diag = false;       // the diagnosis page is shown
static int sys_diag_row = -1;       // its row on the main page
static int sys_main_sel = 1, sys_main_top = 0;
static void system_build_diag();
static void system_build_eq();
static void system_screen();

static void system_build()
{
    if (sys_diag)
    {
        system_build_diag();
        return;
    }
    if (sys_eq)
    {
        system_build_eq();
        return;
    }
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
    it.kind = ui::list_value;
    it.label = "自動消灯";
    it.value = display_off_names[display_off_sel];
    sys_items.push_back(it);

    it = ui::ListItem();
    it.kind = ui::list_value;
    it.label = "歌詞の表示";
    {
        static const char *const names[ui::lyrics_sizes + 1] = {"オフ", "小", "標準", "大"};
        it.value = names[g_player.lyrics_size()];
    }
    it.note = "曲と同じ名前の.lrcを表示 再生画面でL→";
    sys_items.push_back(it);

    it = ui::ListItem();
    it.kind = ui::list_header;
    it.label = "スペクトラム（再生画面でL→）";
    sys_items.push_back(it);
    for (int i = 0; i < ui::spectrum_styles; i++)
    {
        it = ui::ListItem();
        it.kind = ui::list_check;
        const int style = ui::spectrum_style_at(i);
        it.label = ui::spectrum_style_name(style);
        it.checked = (spectrum_mask >> style) & 1;
        it.note = ui::spectrum_group_name(i);
        sys_items.push_back(it);
    }

    it = ui::ListItem();
    it.kind = ui::list_header;
    it.label = "音声";
    sys_items.push_back(it);
    it = ui::ListItem();
    it.kind = ui::list_value;
    it.label = "音量調整";
    it.value = softvol ? "デジタル" : "DAC";
    sys_items.push_back(it);
    auto note = [&](const char *t) { attach_note(sys_items, t); };
    sys_ups_row = sys_ups_filter_row = -1;
    if (upsampling_available())
    {
        int m = upsampling_mode % 3, f = upsampling_filter % 3;
        it = ui::ListItem();
        it.kind = ui::list_value;
        it.label = "アップサンプリング";
        it.value = ups_mode_names[m];
        sys_ups_row = (int)sys_items.size();
        sys_items.push_back(it);
        if (eq_blocks_upsampling() && (m > 0))
        {
            note("イコライザー使用中は停止");
        }
        for (const char *t : ups_mode_notes[m])
        {
            note(t);
        }
        if (m > 0)
        {
            it = ui::ListItem();
            it.kind = ui::list_value;
            it.label = "フィルタ";
            it.value = ups_filter_names[f];
            sys_ups_filter_row = (int)sys_items.size();
            sys_items.push_back(it);
            for (const char *t : ups_filter_notes[f])
            {
                note(t);
            }
        }
    }
    else if (!usb_dac_mode)
    {
        it = ui::ListItem();
        it.kind = ui::list_info;
        it.label = "アップサンプリング";
        it.value = "非対応";
        sys_items.push_back(it);
        note("このDAC(I2C制御)では使えません");
    }

    it = ui::ListItem();
    it.kind = ui::list_value;
    it.label = "音質調整";
    it.value = eq_summary(); // R→ opens the page
    sys_eq_row = (int)sys_items.size();
    sys_items.push_back(it);

    sys_charge_row = -1;
    if (charger_present)
    {
        it = ui::ListItem();
        it.kind = ui::list_header;
        it.label = "電源";
        sys_items.push_back(it);
        it = ui::ListItem();
        it.kind = ui::list_value;
        it.label = "再生中の充電"; // "no charging while playing" = しない
        it.value = charge_while_playing_off ? "しない" : "する";
        sys_charge_row = (int)sys_items.size();
        sys_items.push_back(it);
        note("USB給電で再生中の雑音対策");
        note("一時停止は60秒後に充電再開");
        // not charging from USB: done, or stopped by the charger (CHG_N high
        // alone does not tell which)
        static const char *const cs[7] = {"", "電池", "充電中", "充電なし（完了/停止）", "停止中（再生中）", "充電エラー", "不明（通信エラー）"};
        it = ui::ListItem();
        it.kind = ui::list_info;
        it.label = "状態";
        it.value = cs[charger_state % 7];
        sys_items.push_back(it);
    }

    it = ui::ListItem();
    it.kind = ui::list_header;
    it.label = "ハードウェア（再起動で反映）";
    sys_items.push_back(it);
    sys_hw_first = (int)sys_items.size();
    for (int i = 0; i < hw_rows; i++)
    {
        it = ui::ListItem();
        it.kind = ui::list_value;
        it.label = hw_setting_label(i);
        it.value = hw_setting_value(i, hw_settings[i]);
        sys_items.push_back(it);
    }

    it = ui::ListItem();
    it.kind = ui::list_header;
    it.label = "ファームウェア";
    sys_items.push_back(it);
    it = ui::ListItem();
    it.kind = ui::list_action;
    it.label = "書き換えモード（UF2）";
    sys_flash_row = (int)sys_items.size();
    sys_items.push_back(it);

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
    if (charger_present)
    {
        info("Board", "MINUET DAP PICO");
        info("", "(Si5351A)");
    }
    else
    {
#ifdef MINUET_PPDZ
        info("Board", board_model_b ? "PPDZ Model B" : "PPDZ 標準");
#else
        info("Board", board_model_b ? "Model B" : "Standard");
#endif
    }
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
    // from USB the voltage is the USB supply (PowerPath output), not the battery
    info("Battery", (charger_present && charge_on_usb(charger_state)) ? string("USB給電中") : v_bat_string);
    it = ui::ListItem();
    it.kind = ui::list_action;
    it.label = "診断情報";
    sys_diag_row = (int)sys_items.size();
    sys_items.push_back(it);
    // MIT: the copyright notices of the firmware; the components it is
    // built from are listed in THIRD_PARTY_LICENSES.md
    info("License", "MIT");
    info("Copyright", "2022 nzc21489");
    info("", "2026 Bunaudio");
    info("Others", "THIRD_PARTY_LICENSES");
}

// the sound page
static void system_build_eq()
{
    sys_items.clear();
    sys_eq_ids.clear();
    auto add = [&](ui::ListKind k, const string &label, const string &value, int id) {
        ui::ListItem it;
        it.kind = k;
        it.label = label;
        it.value = value;
        sys_items.push_back(it);
        sys_eq_ids.push_back(id);
    };
    auto note = [&](const char *t) { attach_note(sys_items, t); };
    add(ui::list_header, "音質調整", "", -1);
#if PICO_RP2040
    note("48kHzまでの曲に効きます");
    note("使用中はアップサンプリング停止");
    {
        int cpu = eq_cpu_estimate();
        if (cpu > 0)
        {
            char b[16];
            snprintf(b, sizeof(b), "約%d%%", cpu);
            add(ui::list_info, "CPU負荷（目安）", b, -1);
            if (cpu >= 45)
            {
                note("重いので音切れ時はCPU 250MHzに");
            }
        }
    }
#else
    note("192kHzまでの曲に効きます");
#endif
    uint32_t rate = audio_out_source_rate();
    if ((rate > 0) && !sound_active(rate) && (eq_summary() != "オフ"))
    {
        char b[32];
        snprintf(b, sizeof(b), "%lu.%lukHz: 素通し", (unsigned long)(rate / 1000), (unsigned long)((rate % 1000) / 100));
        add(ui::list_info, "今の曲", b, -1);
    }
    else if ((rate > 0) && sound_active(rate))
    {
        int less = (eq_active(rate) ? eq_preamp_tenth_db() : 0) + fx_headroom_tenth_db();
        if (less < 0)
        {
            add(ui::list_info, "音割れ防止の減衰", eq_db_text(less), -1);
        }
    }

    add(ui::list_header, "かんたん音色", "", -1);
    add(ui::list_value, "トーン", tone_text(), eqr_tilt);
    note("左で暖かく 右で明るく");
    add(ui::list_value, "ボーカル", signed_text(vocal_level), eqr_vocal);
    note("真ん中の歌声を前へ / 後ろへ");
    add(ui::list_value, "広がり", signed_text(width_level), eqr_width);
    note("左右の音場を広く / 狭く");

    add(ui::list_header, "音の味付け", "", -1);
    add(ui::list_value, "真空管風", eq_level_name(tube_level), eqr_tube);
    note("倍音を少し足して質感を変えます");
    add(ui::list_value, "低音の倍音補強", eq_level_name(bass_level), eqr_bass);
    note("小さいイヤホンでも低音を感じやすく");
    add(ui::list_value, "夜モード", eq_level_name(night_level), eqr_night);
    note("小さい音を持ち上げ音量差を縮めます");
    note("大きく感じたら音量を下げてください");

    add(ui::list_header, "クロスフィード（ヘッドホン）", "", -1);
    add(ui::list_value, "強さ", eq_level_name(crossfeed_level), eqr_xfeed);
    note("左右の音を少し混ぜて");
    note("頭の中の定位をやわらげます");
    note("スピーカーでは不要です");

    add(ui::list_header, "ラウドネス補正", "", -1);
    add(ui::list_value, "効き", eq_level_name(loudness_level), eqr_loud);
    note("小音量で低音・高音を補います");
    note("音量85未満で効き始めます");
    if (loudness_level > 0)
    {
        int lb, lt;
        eq_loudness_now(&lb, &lt);
        add(ui::list_info, "今の補正", "低" + eq_db_text(lb) + " 高" + eq_db_text(lt), -1);
        if (!softvol)
        {
            note("DAC音量では全体が少し下がります");
        }
    }

    add(ui::list_header, "イコライザー", "", -1);
    add(ui::list_value, "イコライザー", eq_on ? "オン" : "オフ", eqr_on);
    add(ui::list_value, "プリセット", eq_preset_name(eq_preset), eqr_preset);
    if ((eq_preset != eq_preset_custom) && (eq_preset != eq_preset_flat))
    {
        add(ui::list_action, "カスタムにコピー", "", eqr_copy);
    }

    add(ui::list_header, "AutoEQ読込（カスタムへ）", "", -1);
    if (eq_files.empty())
    {
        add(ui::list_info, "ファイル", "なし", -1);
        note("SDの /EQ/ にAutoEQのParametricEQ.txtを置いてください");
    }
    else
    {
        string n = eq_files[eq_file_sel];
        if (n.size() > 22)
        {
            n = n.substr(0, 20) + "…";
        }
        add(ui::list_value, "ファイル", n, eqr_file);
        add(ui::list_action, "読み込む", "", eqr_load);
#if MINUET_EQ_BANDS < 10
        note("5バンドを超える分は小さい順に省略");
#endif
    }
    if (!eq_load_result.empty())
    {
        add(ui::list_info, "結果", eq_load_result, -1);
    }

    if (eq_preset == eq_preset_custom)
    {
        add(ui::list_header, "カスタムの調整", "", -1);
        add(ui::list_action, "グラフで調整", "", eqr_graph);
        note("バーを上下してゲインを調整");
        static const char *const types[3] = {"ピーク", "低域シェルフ", "高域シェルフ"};
        for (int b = 0; b < MINUET_EQ_BANDS; b++)
        {
            const EqBand &e = eq_custom[b];
            char h[24];
            snprintf(h, sizeof(h), "バンド%d", b + 1);
            add(ui::list_header, h, "", -1);
            add(ui::list_value, "種類", types[e.type % 3], eqr_band + b * 4);
            add(ui::list_value, "周波数", eq_freq_text(e.freq), eqr_band + b * 4 + 1);
            add(ui::list_value, "ゲイン", eq_db_text(e.gain), eqr_band + b * 4 + 2);
            add(ui::list_value, e.type == eq_peak ? "Q（幅）" : "傾き", eq_q_text(e.q), eqr_band + b * 4 + 3);
        }
        add(ui::list_header, "", "", -1);
        add(ui::list_action, "カスタムをリセット", "", eqr_reset);
    }
}

// ---- graphic view of the custom bands ----
static bool geq_open = false;
static int geq_sel = 0, geq_field = 0; // band, value changed by up / down (gain, frequency, Q, type)

static string geq_freq_label(int f)
{
    char b[12];
    if (f >= 1000)
    {
        if (f % 1000 == 0 || f >= 10000)
        {
            snprintf(b, sizeof(b), "%dk", (f + 500) / 1000);
        }
        else
        {
            snprintf(b, sizeof(b), "%d.%dk", f / 1000, (f % 1000 + 50) / 100);
        }
    }
    else
    {
        snprintf(b, sizeof(b), "%d", f);
    }
    return b;
}

static void geq_draw()
{
    static const char *const types[3] = {"ピーク", "低シェルフ", "高シェルフ"};
    vector<ui::GeqBar> bars;
    for (int i = 0; i < MINUET_EQ_BANDS; i++)
    {
        bars.push_back({eq_custom[i].gain, geq_freq_label(eq_custom[i].freq)});
    }
    const EqBand &e = eq_custom[geq_sel];
    vector<string> f = {eq_db_text(e.gain), eq_freq_text(e.freq), "Q" + eq_q_text(e.q), types[e.type % 3]};
    char t[24];
    snprintf(t, sizeof(t), "バンド%d", geq_sel + 1);
    ui::geq_draw(bars, geq_sel, t, f, geq_field, "↑↓変更 ←→選択 押す:項目");
}

// up / down on the selected band
static void geq_change(int dir)
{
    EqBand &e = eq_custom[geq_sel];
    switch (geq_field)
    {
    case 0:
    {
        int g = e.gain + dir * 5; // 0.5 dB
        e.gain = (int16_t)(g > 120 ? 120 : (g < -120 ? -120 : g));
        break;
    }
    case 1:
        e.freq = (uint16_t)eq_step(eq_freqs, e.freq, dir);
        break;
    case 2:
        e.q = (uint16_t)eq_step(eq_qs, e.q, dir, e.type == eq_peak ? sizeof(eq_qs) / sizeof(eq_qs[0]) : eq_shelf_q_max);
        break;
    default:
        e.type = (uint8_t)((e.type + dir + 3) % 3);
        if ((e.type != eq_peak) && (e.q > eq_qs[eq_shelf_q_max - 1]))
        {
            e.q = eq_qs[eq_shelf_q_max - 1];
        }
        break;
    }
    eq_on = true;
    eq_changed();
    geq_draw();
}

static void eq_page_change(int dir)
{
    if (sys_sel < 0 || sys_sel >= (int)sys_eq_ids.size())
    {
        return;
    }
    int id = sys_eq_ids[sys_sel];
    if (id == eqr_on)
    {
        eq_on = !eq_on;
    }
    else if (id == eqr_preset)
    {
        eq_preset = (eq_preset + dir + eq_presets) % eq_presets;
        if (eq_preset != eq_preset_flat)
        {
            eq_on = true;
        }
    }
    else if ((id == eqr_copy) && (dir > 0))
    {
        EqBand b[MINUET_EQ_BANDS];
        int n = eq_preset_bands(eq_preset, b);
        eq_custom_reset();
        for (int i = 0; i < n && i < MINUET_EQ_BANDS; i++)
        {
            eq_custom[i] = b[i];
        }
        eq_preset = eq_preset_custom;
        eq_on = true;
    }
    else if ((id == eqr_reset) && (dir > 0))
    {
        eq_custom_reset();
    }
    else if ((id == eqr_graph) && (dir > 0))
    {
        geq_open = true;
        geq_field = 0;
        geq_draw();
        return;
    }
    else if (id == eqr_xfeed)
    {
        crossfeed_level = (crossfeed_level + dir + 4) % 4;
    }
    else if (id == eqr_loud)
    {
        loudness_level = (loudness_level + dir + 4) % 4;
    }
    else if (id == eqr_tilt)
    {
        tone_tilt = step_limited(tone_tilt, dir, 6);
    }
    else if (id == eqr_vocal)
    {
        vocal_level = step_limited(vocal_level, dir, 3);
    }
    else if (id == eqr_width)
    {
        width_level = step_limited(width_level, dir, 3);
    }
    else if (id == eqr_tube)
    {
        tube_level = (tube_level + dir + 4) % 4;
    }
    else if (id == eqr_bass)
    {
        bass_level = (bass_level + dir + 4) % 4;
    }
    else if (id == eqr_night)
    {
        night_level = (night_level + dir + 4) % 4;
    }
    else if ((id == eqr_file) && !eq_files.empty())
    {
        int n = (int)eq_files.size();
        eq_file_sel = (eq_file_sel + dir + n) % n;
        eq_load_result.clear();
        system_screen();
        return;
    }
    else if ((id == eqr_load) && (dir > 0) && !eq_files.empty())
    {
        int total = 0;
        bool clipped = false;
        int got = eq_import_autoeq((string(EQ_AUTOEQ_DIR "/") + eq_files[eq_file_sel]).c_str(), &total, &clipped);
        if (got == 0)
        {
            eq_load_result = "読めませんでした";
            system_screen();
            return;
        }
        char b[40];
        snprintf(b, sizeof(b), "%dバンド%s%s", got, (total > got) ? "（省略あり）" : "", clipped ? " ±12dBに制限" : "");
        eq_load_result = b;
        eq_preset = eq_preset_custom;
        eq_on = true;
    }
    else if (id >= eqr_band)
    {
        EqBand &e = eq_custom[(id - eqr_band) / 4];
        switch ((id - eqr_band) % 4)
        {
        case 0:
            e.type = (uint8_t)((e.type + dir + 3) % 3);
            if ((e.type != eq_peak) && (e.q > eq_qs[eq_shelf_q_max - 1]))
            {
                e.q = eq_qs[eq_shelf_q_max - 1];
            }
            break;
        case 1:
            e.freq = (uint16_t)eq_step(eq_freqs, e.freq, dir);
            break;
        case 2:
        {
            int g = e.gain + dir * 5; // 0.5 dB
            e.gain = (int16_t)(g > 120 ? 120 : (g < -120 ? -120 : g));
            break;
        }
        default:
            e.q = (uint16_t)eq_step(eq_qs, e.q, dir, e.type == eq_peak ? sizeof(eq_qs) / sizeof(eq_qs[0]) : eq_shelf_q_max);
            break;
        }
    }
    else
    {
        return;
    }
    eq_changed();
    system_screen();
}

// the diagnosis page (System › 情報 › 診断情報): for reports of problems
static void system_build_diag()
{
    sys_items.clear();
    ui::ListItem it;
    it.kind = ui::list_header;
    it.label = "診断情報";
    sys_items.push_back(it);
    auto info = [&](const string &k, const string &v) {
        ui::ListItem i2;
        i2.kind = ui::list_info;
        i2.label = k;
        i2.value = v;
        sys_items.push_back(i2);
    };
    {
        char u[40];
        snprintf(u, sizeof(u), "%lu回", (unsigned long)dropouts);
        info("音切れ", u);
        snprintf(u, sizeof(u), "%lu回 最長%lu.%lus", (unsigned long)pause_count,
                 (unsigned long)(pause_longest_ms / 1000), (unsigned long)(pause_longest_ms / 100 % 10));
        info("再生の中断", u);
        // diagnosis of the playback (for reports)
        snprintf(u, sizeof(u), "%luHz %s", (unsigned long)bus_rate,
                 audio_out_started() ? "出力中" : (audio_out_running() ? "準備中" : "停止"));
        info("出力", u);
        int uf = audio_out_upsampling_factor();
        if (uf > 1)
        {
            // share of the time spent upsampling since the last refresh
            static uint32_t busy_prev = 0, t_prev = 0;
            uint32_t busy = audio_out_upsampler_busy_us(), t = time_us_32();
            uint32_t load = (t != t_prev) ? (uint32_t)((uint64_t)(busy - busy_prev) * 100 / (t - t_prev)) : 0;
            busy_prev = busy;
            t_prev = t;
            snprintf(u, sizeof(u), "%d倍 負荷%lu%%", uf, (unsigned long)load);
            info("アップサンプリング", u);
            info("フィルタ", ups_filter_names[upsampling_filter % 3]);
        }
        snprintf(u, sizeof(u), "%lu%%", (unsigned long)(audio_out_buffered_frames() * 100 / AUDIO_OUT_RING_FRAMES));
        info("バッファ", u);
        snprintf(u, sizeof(u), "%s / 誤り%lu",
                 (FlacDecoder::out_of_memory || M4aDecoder::out_of_memory) ? "メモリ不足" : (decoder_begin_ok ? "OK" : "失敗"),
                 (unsigned long)FlacDecoder::errors);
        info("デコード", u);
        for (int k = 0; k < play_log_size; k++)
        {
            char e[48];
            if (!play_log_get(k, e, sizeof(e)))
            {
                break;
            }
            if (k == 0)
            {
                info("履歴", ""); // the lines need the whole width
            }
            info("", e);
        }
        if (FlacDecoder::max_block)
        {
            snprintf(u, sizeof(u), "%lu", (unsigned long)FlacDecoder::max_block);
            info("FLACブロック", u);
        }
        snprintf(u, sizeof(u), "%luKB", (unsigned long)(heap_free() / 1024));
        info("空きメモリ", u);
        // decoder heap: in use now / most used / size, and allocations that
        // did not fit (taken from the general heap / failed)
        snprintf(u, sizeof(u), "%lu/%lu/%luKB", (unsigned long)(dheap_used() / 1024),
                 (unsigned long)(dheap_peak() / 1024), (unsigned long)(dheap_size() / 1024));
        info("デコーダ領域", u);
        if (dheap_fallbacks() || dheap_failures())
        {
            snprintf(u, sizeof(u), "外%u 失敗%u", dheap_fallbacks(), dheap_failures());
            info("", u);
        }
        snprintf(u, sizeof(u), "%lu回", (unsigned long)sd_recoveries);
        info("SD復帰", u);
        snprintf(u, sizeof(u), "%lu回 (%d)", (unsigned long)sd_errors, sd_last_error);
        info("SD読込エラー", u);
        snprintf(u, sizeof(u), "%lums", (unsigned long)sd_longest_ms);
        info("SD最長読込", u);
        {
            uint32_t untouched = 0; // the stack grows down from the end
            while (untouched < stack_core1_size && stack_core1[untouched] == 0xC0DE5AFEu)
            {
                untouched++;
            }
            snprintf(u, sizeof(u), "%lu / %luKB", (unsigned long)((stack_core1_size - untouched) * 4 / 1024),
                     (unsigned long)(stack_core1_size * 4 / 1024));
            info("core1スタック", u);
        }
    }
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
    ui::list_draw(sys_items, sys_sel, sys_top, sys_diag ? "R↑↓選択 L←戻る" : "R↑↓選択 R←→変更 L←戻る");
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
    if (sys_diag)
    {
        return; // information only
    }
    if (sys_eq)
    {
        eq_page_change(dir);
        return;
    }
    if ((sys_sel == sys_eq_row) && (dir > 0))
    {
        eq_scan_files();
        eq_load_result.clear();
        sys_main_sel = sys_sel;
        sys_main_top = sys_top;
        sys_eq = true;
        sys_sel = 1;
        sys_top = 0;
        system_screen();
        return;
    }
    if ((sys_sel == sys_diag_row) && (dir > 0))
    {
        sys_main_sel = sys_sel;
        sys_main_top = sys_top;
        sys_diag = true;
        sys_sel = 1;
        sys_top = 0;
        system_screen();
        return;
    }
    if (sys_sel == sys_theme_row)
    {
        int t = (ui::current_theme() + dir + ui::theme_count) % ui::theme_count;
        ui::set_theme(t);
        ui_settings_dirty = true;
        status_draw();
        system_screen();
    }
    else if (sys_sel == sys_display_off_row)
    {
        display_off_sel = (display_off_sel + dir + display_off_choices) % display_off_choices;
        ui_settings_dirty = true;
        system_screen();
    }
    else if (sys_sel == sys_lyrics_row)
    {
        const int n = ui::lyrics_sizes + 1;
        g_player.set_lyrics_size((g_player.lyrics_size() + dir + n) % n);
        ui_settings_dirty = true;
        system_screen();
    }
    else if ((sys_sel == sys_charge_row) && (sys_charge_row >= 0))
    {
        charge_while_playing_off = !charge_while_playing_off;
        ui_settings_dirty = true;
        system_screen();
    }
    else if ((sys_sel == sys_ups_row) && (sys_ups_row >= 0))
    {
        upsampling_mode = (upsampling_mode + dir + 3) % 3;
        upsampling_changed = true; // core0 applies it to the playing track
        ui_settings_dirty = true;
        system_screen();
    }
    else if ((sys_sel == sys_ups_filter_row) && (sys_ups_filter_row >= 0))
    {
        upsampling_filter = (upsampling_filter + dir + 3) % 3;
        upsampling_changed = true;
        ui_settings_dirty = true;
        system_screen();
    }
    else if (sys_sel == sys_volume_row)
    {
        softvol = !softvol;
        volume_pre = 255; // core0 applies the volume again
        ui_settings_dirty = true;
        system_screen();
    }
    else if (sys_sel >= sys_spec_first && sys_sel < sys_spec_first + ui::spectrum_styles)
    {
        spectrum_mask ^= (1u << ui::spectrum_style_at(sys_sel - sys_spec_first));
        g_player.set_spectrum_styles(spectrum_mask);
        ui_settings_dirty = true;
        system_screen();
    }
    else if (sys_sel >= sys_hw_first && sys_sel < sys_hw_first + hw_rows)
    {
        int i = sys_sel - sys_hw_first;
        int n = hardware_setting_choices(i);
        hw_settings[i] = (hw_settings[i] + dir + n) % n;
        hw_settings_dirty = true;
        system_screen();
    }
    else if ((sys_sel == sys_flash_row) && (dir > 0))
    {
        ui::message_draw(ui::icon_usb, "書き換えモード", "PCにUF2ファイルをコピー", ui::col::accent);
        // charging allowed again before the reset (core0 owns the bus)
        charger_release_request = true;
        wait_core0([] { return !charger_release_request; }, 500);
        sleep_ms(1000);
        reset_usb_boot(0, 0);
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
    static const uint8_t modes[home_items] = {player_explorer, usb_dac, player_system, dac, player_system};
    int card = player_select;
    player_mode = modes[card < home_items ? card : 0];
    sys_sound_only = (card == home_sound);
    home_screen_mode = false;
    player_select = 0;
    if (player_mode == player_explorer) // explorer, where it was left
    {
        player_screen_mode = false;
        if (!get_directory_list)
        {
            get_directory_list = new getDirectoryList;
            get_directory_list->path = "/";
            get_directory_list->update(); // read on core1 (FatFs is reentrant)
            ex_saved_sel = 0;
            ex_saved_row = 0;
        }
        if (ex_saved_sel >= ex_total())
        {
            ex_saved_sel = 0;
            ex_saved_row = 0;
        }
        player_select = ex_saved_sel;
        explorer_select = ex_saved_row;
        ui::clear_body();
        explorer_draw_all();
    }
    else if (player_mode == player_system) // system
    {
        key_num = 100;
        key_count = 100;
        sys_diag = false;
        sys_eq = sys_sound_only; // 音質: straight to the sound page
        if (sys_eq)
        {
            eq_scan_files();
            eq_load_result.clear();
        }
        sys_sel = 1;
        sys_top = 0;
        system_screen();
        system_bat_time = now_ms();
    }
    else if (player_mode == usb_dac)
    {
        stop_music_wait();
        player_screen_mode = false;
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

static uint32_t key_released_held = 0; // ms the released key was held
static bool key_hold_done = false;     // the long press of this key was used

// common key state machine: press / long press / repeat
static void read_keys()
{
    if (key_interrupt)
    {
        last_activity_ms = now_ms();
        if (key_num < 11)
        {
            key_released_held = now_ms() - time_hold;
        }
        key_num_pre = key_num;
        key_num = get_key();
        key_interrupt = false;
        if (key_num < 11)
        {
            key_hold_done = false;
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
        pwm_set_gpio_level(TFT_BL, brightness_table[brightness_select]);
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
    status_bar_left_update(1);
    player_open();
}

// ---------------------------------------------------------------------------
// keys
//   Left stick: moving around, the same on every screen
//     up / down   volume (held: repeats)
//     left        back
//     right       player screen; on it: next view (and spectrum styles)
//     press       display off / on       long press: home (music keeps playing)
//   Right stick: the screen's own operation
//     player      left / right: previous / next track (held: seek)
//                 up / down: previous / next album (folder)
//                 press: play / pause
//     lists       up / down: cursor (held: fast), right / press: open or
//                 change, left: back (settings: change)
//     long press  quick menu (play mode, brightness, DAC filter)
//   Display off (pocket mode): volume, track / seek, play / pause and the
//   display key only.
//
//   key numbers: left stick 1 press, 3 up, 9 down, 7 left, 10 right
//                right stick 5 press, 2 up, 8 down, 4 left, 6 right
// ---------------------------------------------------------------------------
enum
{
    k_lc = 1,
    k_ru = 2,
    k_lu = 3,
    k_rl = 4,
    k_rc = 5,
    k_rr = 6,
    k_ll = 7,
    k_rd = 8,
    k_ld = 9,
    k_lr = 10,
};
#define k_none (num_keys + 1)
#define time_center_long 600 // ms: long press of a stick press (home / menu)

static bool k_press(int k)
{
    return (key_num == k) && (key_count == 0);
}

static bool k_repeat(int k)
{
    return (key_num == k) && key_step();
}

// once, when the key has been held for `ms`
static bool k_hold(int k, uint32_t ms)
{
    if ((key_num == k) && !key_hold_done && ((now_ms() - time_hold) > ms))
    {
        key_hold_done = true;
        return true;
    }
    return false;
}

// 0: not just released, 1: released before `ms`, 2: released after it
static int k_released(int k, uint32_t ms = time_long)
{
    if ((key_num_pre != k) || (key_num < k_none))
    {
        return 0;
    }
    key_num_pre = k_none;
    return (key_released_held > ms) ? 2 : 1;
}

// ---- screens ----------------------------------------------------------------
enum Screen
{
    scr_home,
    scr_explorer,
    scr_player,
    scr_system,
    scr_dac,
    scr_usb,
    scr_quick,
    scr_count
};

static bool quick_open = false;
// a dialog is shown over the screen until this time (0: none): the
// animations of the screen wait meanwhile, so they do not draw over it
static uint32_t dialog_until = 0;

static Screen screen_base()
{
    if (usb_dac_mode || (player_mode == usb_dac))
    {
        return scr_usb;
    }
    if (home_screen_mode)
    {
        return scr_home;
    }
    if (player_mode == player_system)
    {
        return scr_system;
    }
    if (player_mode == dac)
    {
        return scr_dac;
    }
    return player_screen_mode ? scr_player : scr_explorer;
}

static void quick_draw();

static void redraw_screen(Screen s)
{
    status_draw();
    switch (s)
    {
    case scr_home:
        ui::home_draw(player_select);
        break;
    case scr_explorer:
        explorer_draw_all();
        break;
    case scr_player:
        g_player.redraw(now_ms(), time_info());
        playing_time_update();
        break;
    case scr_system:
        system_screen();
        break;
    case scr_dac:
        dac_menu_draw();
        break;
    case scr_usb:
        usb_screen();
        break;
    case scr_quick:
        quick_draw();
        break;
    default:
        break;
    }
}

// ---- key guide: shown the first time a screen is entered ---------------------
static bool guide_shown[scr_count] = {false};
static uint32_t guide_until = 0;
static Screen guide_screen = scr_home;

static const char *guide_text(Screen s)
{
    switch (s)
    {
    case scr_home:
        return "R↑↓選択 R→開く L↑↓音量";
    case scr_explorer:
        return "R→開く L←戻る L→再生画面";
    case scr_player:
        return "R↑↓アルバム L→表示";
    case scr_dac:
        return "R↑↓選択 R←→変更 L←戻る";
    default:
        return "";
    }
}

static void guide_show(Screen s)
{
    if (guide_shown[s] || !display_on)
    {
        return;
    }
    const char *t = guide_text(s);
    if (t[0] == 0)
    {
        return;
    }
    guide_shown[s] = true;
    if (s == scr_player)
    {
        g_player.toast_message(ui::icon_right, t, ui::col::text, now_ms());
        return;
    }
    ui::guide_draw(t);
    guide_screen = s;
    guide_until = now_ms() + 3000;
}

// a short message over the bottom of the explorer
static void explorer_message(const char *text)
{
    ui::guide_draw(text);
    guide_screen = scr_explorer;
    guide_until = now_ms() + 2000;
}

static void guide_service()
{
    if ((guide_until != 0) && ((int32_t)(now_ms() - guide_until) >= 0))
    {
        guide_until = 0;
        if (!quick_open && (screen_base() == guide_screen) && display_on)
        {
            redraw_screen(guide_screen);
        }
    }
}

// ---- volume (left stick up / down, every screen) -------------------------------
static bool usb_volume_dirty = false;
static uint32_t usb_volume_changed_ms = 0;

static void volume_step(int d)
{
    int v = (int)volume + d;
    if (v < 0 || v > 100)
    {
        return;
    }
    volume = (uint8_t)v;
    if (usb_dac_mode)
    {
        usb_volume_changed_ms = now_ms();
        usb_volume_dirty = true;
        if (display_on)
        {
            status_volume_changed();
            ui::usb_volume(volume);
        }
    }
    else
    {
        player_volume_changed();
    }
}

// ---- moving between screens ---------------------------------------------------
static void leave_explorer()
{
    if (!home_screen_mode && (player_mode == player_explorer))
    {
        ex_saved_sel = player_select;
        ex_saved_row = explorer_select;
    }
}

// home screen; the music keeps playing
static void go_home()
{
    leave_explorer();
    home_screen_mode = true;
    player_screen_mode = false;
    player_select = 0;
    ui::home_draw(0);
    guide_show(scr_home);
}

static string path_norm(const string &p)
{
    string out;
    for (char c : p)
    {
        if (!(c == '/' && !out.empty() && out.back() == '/'))
        {
            out.push_back(c);
        }
    }
    if (out.size() > 1 && out.back() == '/')
    {
        out.pop_back();
    }
    return out.empty() ? "/" : out;
}

// select entry `sel` of the explorer list, near the middle of the screen
static void ex_select_centered(int sel)
{
    int total = ex_total();
    if (sel < 0 || sel >= total)
    {
        sel = 0;
    }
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
}

// explorer showing the folder of the current track (it can be another one
// after an album change or repeat all), or the playlist being played
static void show_explorer_at_track()
{
    recursive_mutex_enter_blocking(&track_mutex);
    string mp = music_path;
    int ms = music_select;
    string pl = playlist_file;
    recursive_mutex_exit(&track_mutex);
    string select_name;
    if (!pl.empty())
    {
        mp = path_dir(pl);
        select_name = path_name(pl);
        ms = -1;
    }
    if (!get_directory_list)
    {
        get_directory_list = new getDirectoryList;
        get_directory_list->path = "/";
        get_directory_list->update();
        player_select = 0;
        explorer_select = 0;
    }
    bool other_folder = !mp.empty() && (path_norm(get_directory_list->path) != path_norm(mp));
    if (other_folder)
    {
        get_directory_list->path = mp;
        get_directory_list->update();
    }
    if (!select_name.empty())
    {
        for (int i = 0; i < ex_total(); i++)
        {
            if (get_directory_list->name_list[i] == select_name)
            {
                ms = i;
                break;
            }
        }
    }
    if ((ms >= 0) && (ms < ex_total()) && (other_folder || (ms != (int)player_select)))
    {
        ex_select_centered(ms);
    }
    else if (other_folder)
    {
        ex_select_centered(0);
    }
    explorer_draw_all();
}

void player_screen_to_explorer()
{
    player_screen_mode = false;
    show_explorer_at_track();
    guide_show(scr_explorer);
}

static bool track_loaded()
{
    recursive_mutex_enter_blocking(&track_mutex);
    bool ok = music_select < musics.size();
    recursive_mutex_exit(&track_mutex);
    return ok;
}

// player screen from the home screen or the explorer
static void open_player()
{
    if (!track_loaded())
    {
        return;
    }
    leave_explorer();
    home_screen_mode = false;
    player_mode = player_explorer;
    player_screen_mode = true;
    player_open();
    guide_show(scr_player);
}

// back from the explorer: up one folder, from the top folder to home
static void explorer_back()
{
    if (!get_directory_list || (path_norm(get_directory_list->path) == "/"))
    {
        go_home();
    }
    else
    {
        exploer_out();
    }
}

// ---- quick menu -----------------------------------------------------------
enum QuickId
{
    qm_repeat,
    qm_shuffle,
    qm_bright,
    qm_filter,
    qm_ups,
    qm_ups_filter,
    qm_eq,
    qm_eq_preset,
    qm_xfeed,
    qm_loud,
    qm_tilt,
    qm_night,
};
static vector<ui::ListItem> qm_items;
static vector<int> qm_ids; // QuickId per row (-1: header)
static int qm_sel = 1;

static bool shuffle_mode()
{
    return (playing_mode == playing_mode_shuffle) || (playing_mode == playing_mode_shuffle_all);
}

static void quick_build()
{
    qm_items.clear();
    qm_ids.clear();
    ui::ListItem it;
    it.kind = ui::list_header;
    it.label = "クイックメニュー";
    qm_items.push_back(it);
    qm_ids.push_back(-1);
    auto row = [&](int id, ui::Icon ic, const string &value) {
        ui::ListItem r;
        r.kind = ui::list_value;
        r.icon = ic;
        r.value = value;
        qm_items.push_back(r);
        qm_ids.push_back(id);
    };
    if (!usb_dac_mode)
    {
        static const char *repeat_names[4] = {"リピート オフ", "1曲リピート", "フォルダリピート", "全曲リピート"};
        row(qm_repeat, ui::icon_repeat, shuffle_mode() ? "リピート －" : repeat_names[playing_mode]);
        const char *sh = (playing_mode == playing_mode_shuffle)       ? "フォルダシャッフル"
                         : (playing_mode == playing_mode_shuffle_all) ? "全曲シャッフル"
                                                                       : "シャッフル オフ";
        row(qm_shuffle, ui::icon_shuffle, sh);
    }
    char b[24];
    snprintf(b, sizeof(b), "明るさ %d / %d", brightness_levels - brightness_select, brightness_levels);
    row(qm_bright, ui::icon_sun, b);
    if (dac1->get_digital_filter_num() > 0)
    {
        row(qm_filter, ui::icon_sliders, trim(dac1->get_digital_filter_strs(digital_filter < 0 ? 0 : digital_filter)));
    }
    row(qm_eq, ui::icon_sliders, string("EQ ") + (eq_on ? "オン" : "オフ"));
    if (eq_on)
    {
        row(qm_eq_preset, ui::icon_sliders, string("EQ ") + eq_preset_name(eq_preset));
    }
    row(qm_xfeed, ui::icon_sliders, string("クロスフィード ") + eq_level_name(crossfeed_level));
    row(qm_loud, ui::icon_sliders, string("ラウドネス ") + eq_level_name(loudness_level));
    row(qm_tilt, ui::icon_sliders, string("トーン ") + tone_text());
    row(qm_night, ui::icon_sliders, string("夜モード ") + eq_level_name(night_level));
    if (!upsampling_available())
    {
        if (!usb_dac_mode)
        {
            row(qm_ups, ui::icon_wave, "アップサンプリング 非対応");
        }
    }
    else
    {
        row(qm_ups, ui::icon_wave, string("アップサンプリング ") + ups_mode_names[upsampling_mode % 3]);
        if (upsampling_mode > 0)
        {
            row(qm_ups_filter, ui::icon_sliders, string("フィルタ ") + ups_filter_names[upsampling_filter % 3]);
        }
    }
    if (qm_sel < 1 || qm_sel >= (int)qm_items.size())
    {
        qm_sel = 1;
    }
}

static void quick_draw()
{
    quick_build();
    int id = (qm_sel >= 0 && qm_sel < (int)qm_ids.size()) ? qm_ids[qm_sel] : -1;
    // a note for the selected row (the line above the key guide)
    const char *note = "";
    if (id == qm_ups && !upsampling_available())
    {
        note = "このDAC(I2C制御)では使えません";
    }
    else if (id == qm_ups || id == qm_ups_filter)
    {
        note = (eq_blocks_upsampling() && id == qm_ups) ? "EQ使用中は停止" : ups_quick_hint(id == qm_ups_filter);
    }
    else if (id == qm_eq_preset)
    {
        note = "カスタムはSystemで編集";
    }
    else if (id == qm_xfeed)
    {
        note = "ヘッドホン用 左右を少し混ぜる";
    }
    else if (id == qm_loud)
    {
        note = "小音量で低音・高音を補う";
    }
    else if (id == qm_tilt)
    {
        note = "左で暖かく 右で明るく";
    }
    else if (id == qm_night)
    {
        note = "小さい音を持ち上げる";
    }
    if (id >= 0)
    {
        qm_items[qm_sel].note = note;
    }
    // keep the selection visible
    static int qm_top = 0;
    if (qm_sel < qm_top + 1)
    {
        qm_top = (qm_sel - 1 < 0) ? 0 : qm_sel - 1;
    }
    if (qm_sel >= qm_top + ui::list_rows)
    {
        qm_top = qm_sel - ui::list_rows + 1;
    }
    if (qm_top > 0 && (int)qm_items.size() <= ui::list_rows)
    {
        qm_top = 0;
    }
    ui::list_draw(qm_items, qm_sel, qm_top, "R←→変更 R押す/L←閉じる");
}

static void quick_open_menu()
{
    quick_open = true;
    qm_sel = 1;
    if (dac1->get_digital_filter_num() > 0 && digital_filter < 0)
    {
        digital_filter = 0;
    }
    quick_draw();
}

static void quick_close()
{
    quick_open = false;
    remember_ui(); // brightness, spectrum view
    redraw_screen(screen_base());
}

static void quick_change(int dir)
{
    switch (qm_ids[qm_sel])
    {
    case qm_repeat:
    {
        // off, repeat one, repeat folder, repeat all (shuffle goes off)
        int r = shuffle_mode() ? (dir > 0 ? 0 : 3) : (playing_mode + dir + 4) % 4;
        playing_mode = r;
        playing_mode_write = true;
        status_draw();
        break;
    }
    case qm_shuffle:
    {
        // off, folder, whole card
        int cur = (playing_mode == playing_mode_shuffle) ? 1 : (playing_mode == playing_mode_shuffle_all) ? 2 : 0;
        int n = (cur + dir + 3) % 3;
        playing_mode = (n == 1) ? playing_mode_shuffle : (n == 2) ? playing_mode_shuffle_all : playing_mode_normal;
        playing_mode_write = true;
        status_draw();
        break;
    }
    case qm_ups:
        if (!upsampling_available())
        {
            break; // not for this DAC (shown as such)
        }
        upsampling_mode = (upsampling_mode + dir + 3) % 3;
        upsampling_changed = true; // core0 applies it to the playing track
        break;
    case qm_eq:
        eq_on = !eq_on;
        eq_changed();
        break;
    case qm_eq_preset:
        eq_preset = (eq_preset + dir + eq_presets) % eq_presets;
        eq_changed();
        break;
    case qm_xfeed:
        crossfeed_level = (crossfeed_level + dir + 4) % 4;
        eq_changed();
        break;
    case qm_loud:
        loudness_level = (loudness_level + dir + 4) % 4;
        eq_changed();
        break;
    case qm_tilt:
        tone_tilt = step_limited(tone_tilt, dir, 6);
        eq_changed();
        break;
    case qm_night:
        night_level = (night_level + dir + 4) % 4;
        eq_changed();
        break;
    case qm_ups_filter:
        upsampling_filter = (upsampling_filter + dir + 3) % 3;
        upsampling_changed = true;
        break;
    case qm_bright:
        brightness_select -= dir; // right: brighter
        if (brightness_select < 0)
        {
            brightness_select = 0;
        }
        if (brightness_select >= brightness_levels)
        {
            brightness_select = brightness_levels - 1;
        }
        pwm_set_gpio_level(TFT_BL, brightness_table[brightness_select]);
        break;
    case qm_filter:
    {
        int num = dac1->get_digital_filter_num();
        digital_filter = (digital_filter + dir + num) % num;
        I2cLock lock;
        dac1->set_digital_filter(digital_filter);
        settings_save_later_dac();
        break;
    }
    default:
        return;
    }
    quick_draw();
}

static void quick_keys()
{
    if (k_repeat(k_ru) && (qm_sel > 1))
    {
        qm_sel--;
        quick_draw();
    }
    else if (k_repeat(k_rd) && (qm_sel + 1 < (int)qm_items.size()))
    {
        qm_sel++;
        quick_draw();
    }
    else if (k_press(k_rl))
    {
        quick_change(-1);
    }
    else if (k_press(k_rr))
    {
        quick_change(1);
    }
    else if ((k_released(k_rc, time_center_long) == 1) || k_press(k_ll))
    {
        quick_close();
    }
}

// ---- player -----------------------------------------------------------------
static void play_pause()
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

static void seek_hold(int dir)
{
    seeking = true;
    if (!key_step())
    {
        return;
    }
    if (dir < 0)
    {
        play_start += seek_step;
        if (pause)
        {
            if ((int)pause_time < play_start)
            {
                play_start = pause_time;
            }
        }
        else if (play_start > (int)now_ms())
        {
            play_start = now_ms();
        }
    }
    else
    {
        play_start -= seek_step;
        uint32_t duration4seek = (duration != 0) ? duration : 300; // 300 s for an unknown length
        int playing_time_now = pause ? (int)(pause_time - play_start) : (int)(now_ms() - play_start);
        if (playing_time_now > (int)(duration4seek * 1000))
        {
            play_start += playing_time_now - duration4seek * 1000;
        }
    }
    playing_time_update();
}

static void seek_commit()
{
    seek = true;
    wait_core0([] { return !seek; }, 5000);
    seeking = false;
    playing_time_update();
}

// next playable file of the folder in direction `dir`, wrapping
static int step_track(int cur, int dir)
{
    int n = (int)musics.size();
    if (n == 0)
    {
        return -1;
    }
    if (cur < 0 || cur >= n)
    {
        cur = (dir > 0) ? n - 1 : 0;
    }
    for (int k = 1; k <= n; k++)
    {
        int i = ((cur + dir * k) % n + n) % n;
        if (is_audio_file(musics[i]))
        {
            return i;
        }
    }
    return -1;
}

static void prev_track()
{
    stop_music_wait();
    recursive_mutex_enter_blocking(&track_mutex);
    int i = step_track(music_select, -1);
    if (i >= 0)
    {
        music_select = i;
    }
    recursive_mutex_exit(&track_mutex);
    if (i >= 0)
    {
        load_tag_core1();
        player_track_selected();
    }
}

static void next_track()
{
    if ((playing_mode == playing_mode_repeat_all) || (playing_mode == playing_mode_shuffle_all))
    {
        // core0 chooses: the next folder when this one is done (repeat all),
        // a random file of the card (shuffle all)
        repeat_next = true;
        music_playing = 0;
        music_playing_pre = 1;
        let_music_stop = true;
        wait_core0([] { return !let_music_stop; }, 3000);
        pause = false;
        music_playing = 1;
        music_playing_pre = 0;
        wait_core0([] { return music_playing_pre != 0; }, 3000);
        wait_core0([] { return !repeat_next; }, 15000);
        player_screen_update = false; // shown right here
        player_track_selected(false); // already playing: saved on pause / stop
        return;
    }
    stop_music_wait();
    recursive_mutex_enter_blocking(&track_mutex);
    int i = (playing_mode == playing_mode_shuffle) ? next_track_index(music_select) : step_track(music_select, 1);
    if (i >= 0)
    {
        music_select = i;
    }
    recursive_mutex_exit(&track_mutex);
    if (i >= 0)
    {
        load_tag_core1();
        player_track_selected();
    }
}

// first track of the next / previous folder (core0 walks the card)
static void album_change(int dir)
{
    if (!playlist_file.empty())
    {
        g_player.toast_message(ui::icon_folder, "プレイリスト再生中", ui::col::text, now_ms());
        return;
    }
    stop_music_wait();
    album_step = (int8_t)dir;
    pause = false;
    music_playing = 1;
    music_playing_pre = 0;
    wait_core0([] { return album_step == 0; }, 15000);
    if (!music_playing)
    {
        status_bar_left_update(0); // nothing to play
        return;
    }
    player_screen_update = false; // shown right here
    player_track_selected(false);
    g_player.toast_message(ui::icon_folder, dir > 0 ? "次のアルバム" : "前のアルバム", ui::col::text, now_ms());
}

static void player_keys(bool pocket)
{
    int r;
    if ((key_num == k_rl) && key_long)
    {
        seek_hold(-1);
    }
    else if ((key_num == k_rr) && key_long)
    {
        seek_hold(1);
    }
    else if ((r = k_released(k_rl)) != 0)
    {
        if (r == 2)
        {
            seek_commit();
        }
        else
        {
            prev_track();
        }
    }
    else if ((r = k_released(k_rr)) != 0)
    {
        if (r == 2)
        {
            seek_commit();
        }
        else
        {
            next_track();
        }
    }
    else if (k_released(k_rc, time_center_long) == 1)
    {
        play_pause();
    }
    else if (pocket)
    {
        // display off: nothing else
    }
    else if (k_hold(k_rc, time_center_long))
    {
        quick_open_menu();
    }
    else if (k_press(k_ru))
    {
        album_change(-1);
    }
    else if (k_press(k_rd))
    {
        album_change(1);
    }
    else if (k_press(k_ll))
    {
        player_screen_to_explorer();
    }
    else if (k_press(k_lr))
    {
        g_player.next_view(now_ms(), time_info());
        remember_ui(true); // changed often: saved without the dialog
    }
}

// ---- explorer / home --------------------------------------------------------
static void explorer_keys()
{
    if (k_repeat(k_ru))
    {
        explorer_up();
    }
    else if (k_repeat(k_rd))
    {
        explorer_down();
    }
    else if (k_press(k_rr) || (k_released(k_rc, time_center_long) == 1))
    {
        explorer_in(); // a file opens the player screen
        if (player_screen_mode)
        {
            guide_show(scr_player);
        }
    }
    else if (k_hold(k_rc, time_center_long))
    {
        quick_open_menu();
    }
    else if (k_press(k_rl) || k_press(k_ll))
    {
        explorer_back();
    }
    else if (k_press(k_lr))
    {
        open_player();
    }
}

static void home_keys()
{
    if (k_repeat(k_ru))
    {
        home_up();
    }
    else if (k_repeat(k_rd))
    {
        home_down();
    }
    else if (k_press(k_rr) || (k_released(k_rc, time_center_long) == 1))
    {
        home_select();
        guide_show(screen_base());
    }
    else if (k_hold(k_rc, time_center_long))
    {
        quick_open_menu();
    }
    else if (k_press(k_lr))
    {
        open_player();
    }
}

// ---- System -----------------------------------------------------------------
static void system_save_later()
{
    if (ui_settings_dirty)
    {
        ui_settings_dirty = false;
        remember_ui();
    }
    if (hw_settings_dirty)
    {
        hw_settings_dirty = false;
        settings_save_later_hw();
    }
}

static void notify_saving_later();

static void system_leave()
{
    system_save_later();
    go_home();
    notify_saving_later();
}

// keys while the graphic view is open; false: it was closed
static bool geq_keys()
{
    if (k_repeat(k_ru))
    {
        geq_change(1);
    }
    else if (k_repeat(k_rd))
    {
        geq_change(-1);
    }
    else if (k_repeat(k_rl) && (geq_sel > 0))
    {
        geq_sel--;
        geq_draw();
    }
    else if (k_repeat(k_rr) && (geq_sel + 1 < MINUET_EQ_BANDS))
    {
        geq_sel++;
        geq_draw();
    }
    else if (k_released(k_rc, time_center_long) == 1)
    {
        geq_field = (geq_field + 1) % 4;
        geq_draw();
    }
    else if (k_press(k_ll))
    {
        geq_open = false;
        return false;
    }
    return true;
}

static void system_keys()
{
    if (geq_open)
    {
        if (!geq_keys())
        {
            system_screen(); // back to the page
        }
        return;
    }
    if (k_repeat(k_ru))
    {
        system_move(-1);
    }
    else if (k_repeat(k_rd))
    {
        system_move(1);
    }
    else if (sys_eq ? k_repeat(k_rl) : k_press(k_rl))
    {
        system_change(-1);
    }
    else if ((sys_eq ? k_repeat(k_rr) : k_press(k_rr)) || (k_released(k_rc, time_center_long) == 1))
    {
        system_change(1);
    }
    else if (k_hold(k_rc, time_center_long))
    {
        quick_open_menu();
    }
    else if (k_press(k_ll))
    {
        if (sys_eq && sys_sound_only)
        {
            sys_eq = false;
            system_leave(); // opened from home: back there
        }
        else if (sys_diag || sys_eq)
        {
            // back to the main page, where it was left
            sys_diag = false;
            sys_eq = false;
            sys_sel = sys_main_sel;
            sys_top = sys_main_top;
            system_screen();
        }
        else
        {
            system_leave();
        }
    }

    if (((now_ms() - system_bat_time) > 2000) && (dialog_until == 0) && (screen_base() == scr_system)) // battery
    {
        system_bat_time = now_ms();
        status_draw();
        system_build();
        system_draw_list();
    }
}

// ---- DAC settings -------------------------------------------------------------
static void dac_menu_keys()
{
    if ((now_ms() - system_bat_time) > 5000) // update voltage
    {
        system_bat_time = now_ms();
        get_v_bat();
        status_draw();
    }

    if (k_repeat(k_ru))
    {
        if (dac_menu_sel > 0)
        {
            dac_menu_sel--;
            dac_menu_draw();
        }
    }
    else if (k_repeat(k_rd))
    {
        if (dac_menu_sel + 1 < dac_menu_item_num())
        {
            dac_menu_sel++;
            dac_menu_draw();
        }
    }
    else if (((key_num == k_rl) || (key_num == k_rr)) && key_step())
    {
        if (dac_menu_item_num() > 0)
        {
            // the step grows the longer the key is held
            uint32_t held = now_ms() - time_hold;
            int step = (held > 3000) ? 100 : (held > 1500) ? 10 : 1;
            dac_menu_change((key_num == k_rr) ? 1 : -1, step);
        }
    }
    else if (k_hold(k_rc, time_center_long))
    {
        quick_open_menu();
    }
    else if (k_press(k_ll))
    {
        settings_save_later_dac(); // the changes are in the DAC already
        go_home();
        notify_saving_later();
    }
}

// ---- USB-DAC --------------------------------------------------------------
static bool on_usb_power();
static void usb_dac_service()
{
    // save the volume 2 s after the last change (no music plays here)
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
        if (display_on && !quick_open)
        {
            ui::usb_format(bit_uac2, freq_uac2, nomem);
        }
        status_bar_left_update(streaming);
    }

    // The USB cable was pulled: back to the player. The USB-DAC loop of core0
    // does not return, so the settings are saved and the player starts again.
    // Pulled = no USB power for 1.5 s after it had been there. A board whose
    // ADC reads the battery itself (the Model B) never sees the USB power:
    // there the host stopping the bus for 1.5 s counts (a computer that goes
    // to sleep does the same).
    {
        static uint32_t check_ms = 0, gone_since = 0;
        static bool power_seen = false;
        if ((now_ms() - check_ms) >= 250)
        {
            check_ms = now_ms();
            get_v_bat();
            bool power = on_usb_power();
            power_seen = power_seen || power;
            bool gone = power_seen ? !power : (uac_configured && uac_bus_suspended);
            if (!gone)
            {
                gone_since = 0;
            }
            else
            {
                if (gone_since == 0)
                {
                    gone_since = now_ms();
                }
                else if ((now_ms() - gone_since) >= 1500)
                {
                    ui::message_draw(ui::icon_usb, "USBが外れました", "通常モードに戻ります", ui::col::accent);
                    remember_ui();
                    if (sd_status)
                    {
                        ui_settings_save(ui_saved); // EQ etc.
                        if (usb_volume_dirty)       // a volume change of the last 2 s
                        {
                            usb_volume_dirty = false;
                            usb_volume_save(volume);
                        }
                    }
                    sleep_ms(800);
                    watchdog_reboot(0, 0, 0);
                    while (true)
                    {
                        tight_loop_contents();
                    }
                }
            }
        }
    }

    // state of the stream, twice a second (for reports of problems)
    static uint32_t diag_ms = 0;
    if (display_on && !quick_open && (now_ms() - diag_ms) > 500)
    {
        diag_ms = now_ms();
        char d[96];
        uac2_diagnosis(d, sizeof(d));
        ui::usb_diagnosis(d);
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
}

// media keys for the computer: R press = play / pause, R right / left = next /
// previous track (HID Consumer Control)
static void usb_media_key(uint16_t usage, const char *text)
{
    uac_media_key = usage;
    ui::guide_draw(text);
    guide_screen = scr_usb;
    guide_until = now_ms() + 1000;
}

static void usb_keys()
{
    if (k_hold(k_rc, time_center_long))
    {
        quick_open_menu();
    }
    else if (k_released(k_rc, time_center_long) == 1)
    {
        usb_media_key(HID_USAGE_CONSUMER_PLAY_PAUSE, "再生 / 一時停止");
    }
    else if (k_press(k_rr))
    {
        usb_media_key(HID_USAGE_CONSUMER_SCAN_NEXT, "次の曲");
    }
    else if (k_press(k_rl))
    {
        usb_media_key(HID_USAGE_CONSUMER_SCAN_PREVIOUS, "前の曲");
    }
}

// ---- all screens ---------------------------------------------------------------
static void keys_service()
{
    read_keys();
    Screen s = quick_open ? scr_quick : screen_base();
    int r;

    // hold switch: every key is ignored, a press only says so
    bool hold = hold_on();
    if (hold != g_status.hold)
    {
        status_draw();
    }
    if (hold)
    {
        if ((key_num < k_none) && (key_count == 0) && display_on)
        {
            if (s == scr_player)
            {
                g_player.toast_message(ui::icon_lock, "ホールド中", ui::col::amber, now_ms());
            }
            else
            {
                ui::guide_draw("ホールド中");
                guide_screen = s;
                guide_until = now_ms() + 1500;
            }
        }
        key_num_pre = k_none; // no release actions afterwards
        if (key_num < k_none)
        {
            key_count++;
        }
        return;
    }

    if (k_repeat(k_lu))
    {
        volume_step(1);
    }
    else if (k_repeat(k_ld))
    {
        volume_step(-1);
    }
    else if (k_hold(k_lc, time_center_long))
    {
        if (s != scr_usb && display_on)
        {
            quick_open = false;
            Screen base = screen_base();
            if (base == scr_system)
            {
                system_save_later();
            }
            else if (base == scr_dac)
            {
                settings_save_later_dac();
            }
            go_home();
            notify_saving_later();
        }
    }
    else if ((r = k_released(k_lc, time_center_long)) != 0)
    {
        if (r == 1)
        {
            toggle_display();
            if (display_on)
            {
                redraw_screen(s);
            }
        }
    }
    else if (!display_on)
    {
        if (s == scr_player)
        {
            player_keys(true); // pocket mode
        }
    }
    else
    {
        switch (s)
        {
        case scr_quick:
            quick_keys();
            break;
        case scr_home:
            home_keys();
            break;
        case scr_explorer:
            explorer_keys();
            break;
        case scr_player:
            player_keys(false);
            break;
        case scr_system:
            system_keys();
            break;
        case scr_dac:
            dac_menu_keys();
            break;
        case scr_usb:
            usb_keys();
            break;
        default:
            break;
        }
    }

    if (key_num < k_none)
    {
        key_count++;
    }
}

// animations of the screen shown
static void screen_service()
{
    if (screen_base() == scr_usb)
    {
        usb_dac_service();
    }
    if (!display_on || (dialog_until != 0))
    {
        return;
    }
    if (quick_open)
    {
        ui::list_note_tick(now_ms()); // a long note scrolls
        return;
    }
    Screen s = screen_base();
    if (((s == scr_system) && !geq_open) || (s == scr_dac))
    {
        ui::list_note_tick(now_ms());
    }
    if (s == scr_player)
    {
        g_player.tick(now_ms(), time_info());
        player_art_service();
        if (g_player.spectrum_on())
        {
            spectrum_service();
        }
        else if (g_player.lyrics_on())
        {
            lyrics_service();
        }
    }
    else if ((s == scr_explorer) && get_directory_list && (guide_until == 0))
    {
        rotate_file_name_explorer();
    }
}

// ---------------------------------------------------------------------------
// low battery: a warning at 3.50 V, and at 3.45 V for 10 s the player stops
// and waits (display off, DAC muted, the settings saved) until there is
// power again. Not while on USB (the MINUET DAP PICO board knows; on the
// others the ADC then reads the USB supply, well above these levels). The ADC
// reference is the 3.3 V supply: when that sags, the battery reads high, so
// the levels keep some margin.
// ---------------------------------------------------------------------------
static const int low_bat_warn_mv = 3500, low_bat_stop_mv = 3450, low_bat_rearm_mv = 3600;
static const int low_bat_resume_mv = 3700;

static bool on_usb_power()
{
    if (charger_present && (charger_state != charge_unknown))
    {
        return charge_on_usb(charger_state);
    }
    return v_bat > 4.3f;
}

static void redraw_screen_now()
{
    redraw_screen(screen_base());
}

// ---- dialog over the screen while the settings are written ----------------

void settings_saving_notify(bool done, bool ok)
{
    if (!display_on)
    {
        return;
    }
    if (!done)
    {
        ui::dialog_draw(ui::icon_sd, "保存中…", ui::col::accent);
        return;
    }
    ui::dialog_draw(ui::icon_sd, ok ? "保存しました" : "保存できません", ok ? ui::col::accent : ui::col::red);
    dialog_until = now_ms() + (ok ? 1200 : 2500);
}

// a screen with changed settings was left while music plays: they are
// written once it stops (paused / stopped)
static void notify_saving_later()
{
    if (display_on && settings_pending() && music_playing && !pause)
    {
        ui::dialog_draw(ui::icon_sd, "停止中に保存", ui::col::amber);
        dialog_until = now_ms() + 1500;
    }
}

// the dialog is removed by drawing the screen again
static void dialog_service()
{
    if ((dialog_until == 0) || ((int32_t)(now_ms() - dialog_until) < 0))
    {
        return;
    }
    dialog_until = 0;
    if (!display_on)
    {
        return;
    }
    if (quick_open)
    {
        quick_draw();
    }
    else if ((screen_base() == scr_system) && geq_open)
    {
        geq_draw();
    }
    else
    {
        redraw_screen(screen_base());
    }
}

static void low_battery_standby()
{
    ui::message_draw(ui::icon_stop, "電池切れ", "再生を止めて待機します", ui::col::red);
    let_music_stop = true;
    wait_core0([] { return !let_music_stop; }, 3000);
    dac_mute_request = 1;
    wait_core0([] { return dac_mute_request == 0; }, 1000);
    remember_ui();
    sleep_ms(2500);
    pwm_set_gpio_level(TFT_BL, 0);
    display_on = false;
    // wait for power; the settings are still written meanwhile
    uint32_t t = 0;
    while (true)
    {
        player_state_service();
        sleep_ms(100);
        if (++t % 20 == 0)
        {
            get_v_bat();
            if (on_usb_power() || (vbat_mv() >= low_bat_resume_mv))
            {
                break;
            }
        }
    }
    dac_mute_request = 2;
    wait_core0([] { return dac_mute_request == 0; }, 1000);
    display_on = true;
    pwm_set_gpio_level(TFT_BL, brightness_table[brightness_select]);
    last_activity_ms = now_ms();
    redraw_screen_now();
}

static void low_battery_service()
{
#ifdef MINUET_PPDZ
    return; // the levels are for the MINUET DAP PICO boards
#endif
    static uint32_t checked = 0, low_since = 0;
    static bool warned = false;
    uint32_t now = now_ms();
    if ((now - checked) < 1000)
    {
        return;
    }
    checked = now;
    get_v_bat();
    int mv = vbat_mv();
    if (on_usb_power() || (mv <= 1000)) // 1 V or less: no battery measurement
    {
        low_since = 0;
        warned = false;
        return;
    }
    if (mv >= low_bat_rearm_mv)
    {
        warned = false;
    }
    if (mv <= low_bat_stop_mv)
    {
        if (low_since == 0)
        {
            low_since = now;
        }
        else if ((now - low_since) >= 10000)
        {
            low_since = 0;
            low_battery_standby();
            return;
        }
    }
    else
    {
        low_since = 0;
    }
    if ((mv <= low_bat_warn_mv) && !warned)
    {
        warned = true;
        if (display_on)
        {
            ui::message_draw(ui::icon_sun, "電池残量わずか", "充電してください", ui::col::amber);
            sleep_ms(2000);
            redraw_screen_now();
        }
    }
}


void core1()
{
    // ADC for battery voltage sensing
    adc_init();
    adc_gpio_init(MINUET_PIN_VBAT_SENSE);
    adc_select_input(MINUET_VBAT_ADC_CHANNEL);

    // tft
    tft.init();
    tft.setRotation(1);
    tft.setSwapBytes(true); // the UI and the JPEG decoder use native RGB565
    {
        UiSettings u;
        u.spectrum_mask = ui::spectrum_default_mask;
        if (sd_status)
        {
            ui_settings_load(&u); // core0 waits for core1 here: the card is free
        }
        ui::set_theme(u.theme);
        spectrum_mask = (uint32_t)u.spectrum_mask;
        g_player.set_spectrum_styles(spectrum_mask);
        g_player.set_lyrics_size(u.lyrics);
        g_player.restore_view(u.view, u.spec_style);
        brightness_select = (u.brightness < brightness_levels) ? u.brightness : 0;
        display_off_sel = (u.display_off < display_off_choices) ? u.display_off : 0;
        softvol = (u.soft_volume == 1);
        upsampling_mode = u.upsampling;
        upsampling_filter = u.ups_filter;
        charge_while_playing_off = (u.charge_hold == 1);
        eq_custom_reset();
        for (int i = 0; i < MINUET_EQ_BANDS; i++)
        {
            if (u.eq_band[i][1] != 0) // saved
            {
                eq_custom[i].type = (uint8_t)u.eq_band[i][0];
                eq_custom[i].freq = (uint16_t)u.eq_band[i][1];
                eq_custom[i].gain = (int16_t)u.eq_band[i][2];
                eq_custom[i].q = (uint16_t)u.eq_band[i][3];
            }
        }
        eq_on = (u.eq_on == 1);
        eq_preset = (u.eq_preset < eq_presets) ? u.eq_preset : eq_preset_flat;
        crossfeed_level = u.crossfeed;
        loudness_level = u.loudness;
        tone_tilt = u.tone_tilt;
        vocal_level = u.vocal;
        width_level = u.width;
        tube_level = u.tube;
        bass_level = u.bass;
        night_level = u.night;
        eq_settings_apply();
        volume_pre = 255; // core0 applies the volume with this setting
        ui_saved = u;
    }
    tft.fillScreen(ui::col::bg);
    ui::set_push(tft_push);

    // display brightness
    pwm_set_gpio_level(TFT_BL, brightness_table[brightness_select]);

    // hold switch: the Model B slide switch, input with pull-up (on a
    // Raspberry Pi Pico GPIO 23 sets the power supply mode: not touched)
    if (board_model_b)
    {
        gpio_init(hold_pin); // its slide switch
        gpio_set_dir(hold_pin, GPIO_IN);
        gpio_pull_up(hold_pin);
    }
    last_activity_ms = now_ms();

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
        status_bar_left_update(0);
        player_open();
    }

    while (1)
    {
        keys_service();
        screen_service();
        guide_service();
        dialog_service();

        // a FLAC whose blocks do not fit in the memory: say so
        {
            static bool oom_shown = false;
            bool oom = FlacDecoder::out_of_memory || M4aDecoder::out_of_memory;
            if (oom && !oom_shown && player_screen_mode && display_on)
            {
                char t[48];
                if (FlacDecoder::out_of_memory)
                {
                    snprintf(t, sizeof(t), "ブロック%luは大きすぎて再生不可", (unsigned long)FlacDecoder::max_block);
                }
                else
                {
                    snprintf(t, sizeof(t), "メモリ不足で再生できません");
                }
                g_player.toast_message(ui::icon_note, t, ui::col::red, now_ms());
            }
            oom_shown = oom;
        }

        // dropouts of the output while music plays (System screen)
        {
            static uint32_t last_underruns = 0;
            uint32_t u = audio_out_underruns();
            if (music_playing && !pause && !seeking && (u > last_underruns))
            {
                dropouts += u - last_underruns;
            }
            last_underruns = u;
        }

        // automatic display off (keys keep working: pocket mode)
        if (display_on && (display_off_secs[display_off_sel] > 0) &&
            ((now_ms() - last_activity_ms) > (uint32_t)display_off_secs[display_off_sel] * 1000u))
        {
            toggle_display();
        }

        player_state_service(); // settings are written from this core, not the audio core
        low_battery_service();
        eq_settings_service(); // the loudness compensation follows the volume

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

        // read ahead the next block of the playing file for core0
        read_ahead();

        // rest between rounds (a key interrupt wakes the core): 1 ms keeps
        // animations smooth, with the display off nothing needs to be fast
        // (but a read-ahead request is served within 1 ms)
        if (!key_interrupt)
        {
            SdSource *s = source;
            bool pending = s && s->prefetch_pending();
            sleep_ms((display_on || pending) ? 1 : 10);
        }
    }
}
