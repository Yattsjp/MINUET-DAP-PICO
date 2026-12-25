// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Bunaudio (bunashimezy)
/*
 * Shared declarations of the core0 modules:
 *   player_main.cpp      start-up, hardware bring-up, main loop
 *   player_engine.cpp    playback: start / stop / seek / next track
 *   player_settings.cpp  settings on the SD card (.minuet_dap_pico/)
 *   clock_gen.cpp        master clock (Si5340 / Si5351A)
 */
#pragma once

#include "minuet_dap_pico.h"
#include "audio_decoder.h"

// ---- player_engine.cpp ----
extern SdSource *source;
extern AudioDecoder *decoder;
extern volatile uint8_t volume_pre;

bool is_audio_name(const string &name);
void start_current_track();      // open and start musics[music_select]
void stop_playback();            // user stop (core1 request)
void seek_playback();            // to the time core1 has set in play_start
void apply_upsampling();         // the upsampling setting changed (core0)
void service_clock_request();    // DAC master / slave changed (core0)
void track_finished();           // decoder reached the end of the track
void playback_finished();        // nothing more to play
void play_next_repeat_all();     // repeat-all: next file in the tree
void play_album_step(int dir);   // first track of the next / previous folder
void play_shuffle_all();         // a random file of the whole card
void shuffle_all_service(bool may_read); // builds the folder index bit by bit
void prefetch_next_tag();
void release_decoder();          // before the USB-DAC mode
dac *create_dac(uint8_t type, uint8_t address);
void change_volume(uint8_t vol);
extern uint32_t volume_hold_until; // ms: keep the DAC muted until then

// ---- player_settings.cpp ----
int parse_int(const char *text, int def, int lo, int hi);
bool settings_load_at_boot();    // false if the card cannot be used
void settings_track_changed();   // a new track started (saved later)

// ---- sd_pico (fatfs_sdio.c) ----
extern "C" void sd_set_multi_block(bool on);
extern "C" void sd_reclock(void);
extern "C" volatile uint32_t sd_recoveries;
extern "C" volatile uint32_t sd_busy_ms, sd_errors;

// ---- clock_gen.cpp ----
// set_si5351() (declared in minuet_dap_pico.h)
