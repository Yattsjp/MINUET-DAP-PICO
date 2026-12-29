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

#ifndef MINUET_DAP_PICO_H
#define MINUET_DAP_PICO_H

// FW_NAME and the two firmware images: version_minuet_dap_pico.h

#include <stdio.h>
#include <string>
#include <string.h>
#include "pico/stdlib.h"

#include <vector>

#include <array>
#include <vector>

#include "SPI.h"
#include "TFT_eSPI.h"

#include "bmp_shinonome16.h"

#include "getDirectoryList.h"

#include "split.h"

#include <TJpg_Decoder.h>

#include <sstream>
#include <ios>
#include <iomanip>


#include "pico_tag.h"

#include "ff.h"

#include "si5351.h"

#include "tusb.h"

#include "usb_serial.h"
#include "bsp/board.h"

#include "uac2_main.h"
#include "pico_uac2_program.h"

#include "pico_i2c.h"

#include "general_i2s.h"
#include "cs4398.h"
#include "pcm512x.h"
#include "pcm1795.h"
#include "ak449x.h"
#include "bd34352.h"
#include "bd34301.h"
#include "es9038q2m.h"
#include "es9039.h"
#include "dac_dual.h"
#include "ak4191.h"
#include "si5340.h"
#include "i2c_devices.h"
#include "dac.h"

#include "version_minuet_dap_pico.h"

extern FATFS FatFs;


// core1 stack: 24 kB, statically allocated
#define stack_core1_size (12 * 1024 / 4) // its peak use is shown on the System screen
extern uint32_t stack_core1[stack_core1_size];

#include "pico/mutex.h"
// protects musics / music_path / music_select / pico_tag1 / jpeg_file_name
extern recursive_mutex_t track_mutex;
// status bar redraw request from core0 (-1: none, 0: pause icon, 1: play icon)
extern volatile int8_t status_bar_left_request;

extern getDirectoryList *get_directory_list;

extern volatile bool music_playing;
extern volatile bool music_playing_pre;

extern unsigned int duration;
extern volatile int play_start;

extern volatile uint8_t volume;

// playlist being played ("" = a folder); then music_path is "" and musics
// holds card paths without the leading '/' (see playlist.h)
extern string playlist_file;



extern string music_path;
extern vector<string> musics;
extern uint16_t music_select;

extern volatile bool player_screen_update;

extern volatile bool pause;
extern volatile uint32_t pause_time;

extern volatile bool let_music_stop;

extern uint8_t buttons_pin[10];

extern string pmp_file;
extern string pmp_file2;
extern string pmp_path;
extern string pmp_vol;
extern string pmp_playing_mode;

extern volatile bool file_exist;
extern volatile bool volume_write;
extern volatile bool playing_mode_write;


extern pico_tag *pico_tag1;

extern volatile uint32_t audio_start_seek;

extern volatile bool seeking;
extern volatile bool seek;

extern uint8_t bit_pre;
extern uint32_t sampling_rate_pre; // rate of the current track
extern uint32_t bus_rate;          // rate of the I2S bus (track rate x upsampling)
// upsampling for DACs that are fed I2S only (System / quick menu)
extern int upsampling_mode;               // 0 off, 1 x2, 2 x4
extern int upsampling_filter;             // ups_filter_* (audio/upsampler.h)
extern volatile bool upsampling_changed;  // core1 -> core0: apply now
extern volatile uint8_t dac_mute_request; // core1 -> core0: 1 mute the DAC, 2 unmute (low battery)
bool upsampling_available();
int upsampling_factor(uint32_t rate);
extern volatile bool decoder_begin_ok; // the last track's decoder started

// recent playback events (core0 writes, the System screen shows them)
#define play_log_size 10
void play_log_add(const char *fmt, ...);
extern volatile uint32_t pause_count, pause_longest_ms; // output empty for > 1 s while playing
int play_log_get(int i, char *out, int n); // i = 0 newest; 0 if none

#define sd_init_skip_button1 6
#define sd_init_skip_button2 3

#define usb_dac_button1 5
#define usb_dac_button2 9

extern volatile bool sd_status;

enum file_type
{
    wav_file,
    flac_file,
    mp3_file,
    aac_file,
    opus_file,
    m4a_file, // AAC-LC or ALAC in MP4
    file_start,
};
extern volatile file_type audio_type_pre;

extern volatile bool usb_dac_mode;

extern int digital_filter;
#define DAC_PARAM_MAX 7
extern int dac_param_values[DAC_PARAM_MAX];
void read_digital_filter();
void apply_dac_settings();
void set_si5351(uint32_t sample_rate); // master clock (Si5340 or Si5351A)
void load_current_tag(); // caller holds track_mutex
void player_state_service(); // core1: save the settings (.minuet_dap_pico/) when it is safe
// core1: settings changed in a menu, written by player_state_service() once
// nothing plays (a card write during playback can starve the output)
// display settings of core1, kept on the card
struct UiSettings
{
    int theme = 0;
    int spectrum_mask = 0x1F;
    int brightness = 0;   // index into the brightness table, 0 = brightest
    int view = 0;         // ui::ViewMode of the player screen
    int spec_style = 0;   // spectrum style of the spectrum view
    int display_off = 0;  // automatic display off: index of the time choice
    int soft_volume = 0;  // 1: digital volume instead of the DAC's
    int upsampling = 0;   // 0 off, 1 x2, 2 x4 (DACs fed I2S only)
    int ups_filter = 0;   // 0 sharp, 1 slow, 2 minimum phase
    int charge_hold = 0;  // 1: no charging while playing (MINUET DAP PICO board)
    int eq_on = 0;        // equalizer (eq_settings.h)
    int eq_preset = 0;
    int crossfeed = 0;    // 0 off .. 3 strong
    int loudness = 0;     // 0 off .. 3 strong
    int tone_tilt = 0;    // -6 .. 6
    int vocal = 0;        // -3 .. 3
    int width = 0;        // -3 .. 3
    int tube = 0;         // 0 off .. 3 strong
    int bass = 0;
    int night = 0;
    int lyrics = 2;       // lyrics view: 0 off, 1 small, 2 standard, 3 large
    int eq_band[MINUET_EQ_BANDS][4] = {}; // custom bands: type, Hz, 0.1 dB, Q x 100
    bool operator==(const UiSettings &o) const
    {
        if (eq_on != o.eq_on || eq_preset != o.eq_preset || crossfeed != o.crossfeed || loudness != o.loudness || memcmp(eq_band, o.eq_band, sizeof(eq_band)) != 0)
        {
            return false;
        }
        return theme == o.theme && spectrum_mask == o.spectrum_mask && brightness == o.brightness &&
               view == o.view && spec_style == o.spec_style && display_off == o.display_off &&
               soft_volume == o.soft_volume && upsampling == o.upsampling && ups_filter == o.ups_filter &&
               charge_hold == o.charge_hold && tone_tilt == o.tone_tilt && vocal == o.vocal && width == o.width &&
               tube == o.tube && bass == o.bass && night == o.night && lyrics == o.lyrics;
    }
};
void settings_save_later_ui(const UiSettings &u, bool quiet = false); // quiet: no dialog
void settings_save_later_hw();
void settings_save_later_dac();
// settings changed but not written yet (they are written when nothing plays)
bool settings_pending();
// core1: shows a dialog while the settings are written (false: starts, true:
// done; ok: whether everything was written)
void settings_saving_notify(bool done, bool ok = true);
void player_state_save_now(); // core1: save while no track is playing
void ui_settings_load(UiSettings *u); // core1
bool ui_settings_save(const UiSettings &u);
int usb_volume_load();       // core1: USB-DAC volume (default 50)
bool usb_volume_save(int v); // core1: remember the USB-DAC volume (false: not written)

extern int playing_mode;

enum playing_mode_type
{
    playing_mode_normal,
    playing_mode_repeat_1,
    playing_mode_repeat_directory,
    playing_mode_repeat_all,
    playing_mode_shuffle,     // random order in the folder, endless
    playing_mode_shuffle_all, // random order over the whole card, endless
};

#define playing_mode_num 6

// next / previous album (folder) asked by core1: +1 / -1, cleared by core0
extern volatile int8_t album_step;
// track that follows `current` in the playing mode (-1 = none); keys and
// the end of a track give the same answer. Hold track_mutex.
int next_track_index(int current);

extern volatile bool repeat_next;
extern string jpeg_file_name;

extern dac *dac1;

extern uint32_t mclk_44_1k;
extern uint32_t mclk_48k;

extern volatile bool wait_core1_setup;

// GPIO numbers: boards/board_pins.h (included into every file by CMake)
// DAC bus, and the on-board bus of the Model B type boards (Si5351A, PCA9536)
#define sda_pin MINUET_PIN_I2C_SDA
#define scl_pin MINUET_PIN_I2C_SCL
#define sda_pin2 MINUET_PIN_CLK_SDA
#define scl_pin2 MINUET_PIN_CLK_SCL

// Hold switch (all keys locked while it connects the pin to GND):
// MINUET_PIN_HOLD_SW. On the Pico Pi DAP Zero only the Model B has one (its
// slide switch); the SD card uses GPIO 12-15 there (GPIO 14, used before, is
// DAT2 of the card: it read the card's data as "hold").
#define hold_pin MINUET_PIN_HOLD_SW

// One firmware for every board: found at start-up, the System screen can
// override it (hardware settings, 0 = automatic, used after a restart).
extern bool board_model_b;     // Pico Pi DAP Zero Model B
extern bool fpga_delta_sigma;  // FPGA delta-sigma DAC: 4x master clock
extern bool softvol;           // digital volume (System screen), the DAC at full level
extern volatile uint8_t volume_pre; // core0: volume last applied (255: apply again)
enum hw_setting_index
{
    hw_board,  // 0 auto, 1 standard, 2 Model B
    hw_clock,  // 0 auto, 1 internal Si5351A, 2 external clock board
    hw_fpga,   // 0 auto, 1 on, 2 off
    hw_sd_fast, // 0 off, 1 on: multi block SD reads (faster, not every card)
    hw_cpu_fast, // 0: 200 MHz, 1: 250 MHz (headroom for 192 kHz / 24 bit)
    hw_clock_drive, // Si5351A output drive: 0 auto, 1 2 mA, 2 4 mA, 3 6 mA, 4 8 mA
    hw_usb_host,    // USB-DAC feedback format: 0 Windows / Linux (16.16), 1 Mac (10.14, 3 bytes)
    hw_settings_num
};
extern int hw_settings[hw_settings_num];
void hardware_settings_load();
int hardware_setting_choices(int i); // choices of hardware setting i

void status_bar_left_update(uint8_t play_mode);

#ifdef NO_SOFT_VOL
extern void change_volume(uint8_t vol);
#endif
extern void init_key();
extern void core1();
extern int draw_album_art(); // core1: 0 no picture, 1 drawn, 2 interrupted


#endif // MINUET_DAP_PICO_H