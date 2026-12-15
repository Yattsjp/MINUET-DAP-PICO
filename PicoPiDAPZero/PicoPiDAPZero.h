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

#ifndef PICOPIDAPZERO_H
#define PICOPIDAPZERO_H

#include <stdio.h>
#include <string>
#include <string.h>
#include "pico/stdlib.h"

#include <vector>

#include <array>
#include <vector>

#include "utf8.h"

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
#include "es9038q2m.h"
#include "es9039.h"
#include "dac_dual.h"
#include "ak4191.h"
#include "si5340.h"
#include "i2c_devices.h"
#include "dac.h"

#include "version_picopidap_zero.h"

extern FATFS FatFs;
extern FIL Fil;

extern vector<string> files;
extern vector<string> dirs;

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

extern volatile bool pico_tag_wait;

extern volatile bool digital_filter_write;
extern volatile bool digital_filter_read;

extern string music_path;
extern vector<string> musics;
extern uint16_t music_select;

extern volatile bool player_screen_update;

extern volatile bool pause;
extern volatile uint32_t pause_time;

extern volatile bool let_music_stop;

extern uint8_t buttons_pin[10];

extern FIL fil;
extern DIR dir;
extern FRESULT fr;
extern string pmp_file;
extern string pmp_file2;
extern string pmp_path;
extern string pmp_vol;
extern string pmp_playing_mode;

extern volatile bool file_exist;
extern volatile bool volume_write;
extern volatile bool album_art_write;
extern volatile bool playing_mode_write;

extern volatile uint16_t rotate_count;
extern volatile uint8_t player_screen_rotate_num;

extern pico_tag *pico_tag1;

extern volatile uint32_t audio_start_seek;

extern volatile bool seeking;
extern volatile bool seek;
extern volatile bool audio_decoder;
extern volatile bool audio_decoder_pre;

extern uint8_t bit_pre;
extern uint32_t sampling_rate_pre;
extern volatile bool decoder_begin_ok; // the last track's decoder started

// recent playback events (core0 writes, the System screen shows them)
#define play_log_size 6
void play_log_add(const char *fmt, ...);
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
#define DAC_PARAM_MAX 4
extern int dac_param_values[DAC_PARAM_MAX];
void read_digital_filter();
void write_digital_filter();
void apply_dac_settings();
void set_si5351(uint32_t sample_rate); // master clock (Si5340 or Si5351A)
void load_current_tag(); // caller holds track_mutex
void player_state_service(); // core1: save .ppdap settings when it is safe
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
    bool operator==(const UiSettings &o) const
    {
        return theme == o.theme && spectrum_mask == o.spectrum_mask && brightness == o.brightness &&
               view == o.view && spec_style == o.spec_style && display_off == o.display_off &&
               soft_volume == o.soft_volume;
    }
};
void settings_save_later_ui(const UiSettings &u);
void settings_save_later_hw();
void settings_save_later_dac();
void player_state_save_now(); // core1: save while no track is playing
void ui_settings_load(UiSettings *u); // core1
void ui_settings_save(const UiSettings &u);
int usb_volume_load();       // core1: USB-DAC volume (default 50)
void usb_volume_save(int v); // core1: remember the USB-DAC volume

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

#ifdef i2c_sda_pin
#define sda_pin i2c_sda_pin
#else
#define sda_pin 2
#endif

#ifdef i2c_scl_pin
#define scl_pin i2c_scl_pin
#else
#define scl_pin 3
#endif

// Model B: on-board Si5351A on its own I2C pins
#ifdef i2c_sda_pin2
#define sda_pin2 i2c_sda_pin2
#else
#define sda_pin2 24
#endif

#ifdef i2c_scl_pin2
#define scl_pin2 i2c_scl_pin2
#else
#define scl_pin2 25
#endif

// Hold switch (all keys locked while it connects the pin to GND): the Model B
// slide switch (GPIO 23). The SD card runs on a 4-bit bus (GPIO 12-15), so
// a Raspberry Pi Pico has no free pin for one on the standard board (GPIO 14,
// used before, is DAT2 of the card: it read the card's data as "hold").
#define hold_pin_model_b 23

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
    hw_settings_num
};
extern int hw_settings[hw_settings_num];
void hardware_settings_load();
void hardware_settings_save();

void status_bar_left_update(uint8_t play_mode);
void status_bar_right_update();

#ifdef NO_SOFT_VOL
extern void change_volume(uint8_t vol);
#endif
extern void cs4398_setup();
extern void init_key();
extern void core1();
extern int draw_album_art(); // core1: 0 no picture, 1 drawn, 2 interrupted


#endif // PICOPIDAPZERO_H