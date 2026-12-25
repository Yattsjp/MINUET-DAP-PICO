// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Bunaudio (bunashimezy)
/*
 * Playback engine (core0): starts tracks, chooses the next one, seeks.
 *
 * The shared track state (musics, music_path, music_select, pico_tag1,
 * jpeg_file_name) is changed only under track_mutex: core1 reads it while
 * it draws the screen.
 */
#pragma GCC optimize("O2")

#include "player_internal.h"

#include "audio_out.h"
#include "flac_decoder.h"
#include "m4a_decoder.h"
#include "m4a_tag.h"
#include "stream_decoders.h"
#include "wav_decoder.h"
#include "i2c_devices.h"
#include "playlist.h"
#include "heap_util.h"
#include "upsampler.h"
#include "eq_settings.h"
#include <cstdarg>

volatile file_type audio_type_pre = file_start; // format of the current decoder
uint8_t bit_pre = 0;
uint32_t sampling_rate_pre = 0;                 // rate of the current track
uint32_t bus_rate = 0;                          // rate the bus runs at (x upsampling)

// upsampling (System / quick menu): 0 off, 1 x2, 2 x4; filter ups_filter_*
int upsampling_mode = 0;
int upsampling_filter = ups_filter_sharp;
volatile bool upsampling_changed = false; // core1: apply to the playing track
volatile uint8_t dac_mute_request = 0;

SdSource *source = NULL;
AudioDecoder *decoder = NULL;
volatile uint8_t volume_pre = 0;

// output starts once half of the ring is filled
static const uint32_t prefill_frames = AUDIO_OUT_RING_FRAMES / 2;

// ---------------------------------------------------------------------------
// volume and clocks
// ---------------------------------------------------------------------------

// The DAC's own volume is used when it has one (the data stays bit perfect),
// otherwise, or with the digital volume setting (System screen), the samples
// are scaled in audio_out and the DAC stays at full level.
void change_volume(uint8_t vol)
{
    bool in_dac = false;
#ifndef SOFT_VOL
    if (softvol)
    {
        dac1->set_volume(100);
    }
    else
    {
        in_dac = dac1->set_volume(vol);
    }
#endif
    if (in_dac)
    {
        audio_out_set_gain(1.0f);
    }
    else
    {
        audio_out_set_volume_step(vol);
    }
}

// ---- playback event log (diagnosis) ----
static char play_log_text[play_log_size][36];
static uint32_t play_log_time[play_log_size];
static volatile int play_log_count = 0;

void play_log_add(const char *fmt, ...)
{
    int slot = play_log_count % play_log_size;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(play_log_text[slot], sizeof(play_log_text[slot]), fmt, ap);
    va_end(ap);
    play_log_time[slot] = to_ms_since_boot(get_absolute_time()) / 1000;
    play_log_count = play_log_count + 1;
}

int play_log_get(int i, char *out, int n)
{
    int count = play_log_count;
    if (i >= count || i >= play_log_size)
    {
        return 0;
    }
    int slot = (count - 1 - i) % play_log_size;
    snprintf(out, n, "%lus %s", (unsigned long)play_log_time[slot], play_log_text[slot]);
    return 1;
}

// result of the last decoder start (System screen)
volatile bool decoder_begin_ok = false;

// the volume is not restored before this time (after a clock change)
uint32_t volume_hold_until = 0;

// The DAC first (it stops driving BCK / LRCK when it is no longer the I2S
// master), then the clock generator, then the DAC on the new clocks
static void change_clocks(uint32_t rate)
{
    I2cLock lock;
    dac1->set_bit_freq(32, rate); // the bus always carries 32-bit slots
    set_si5351(rate);
    sleep_ms(50);
    dac1->after_clock_change();
}

// new sample rate: let the queued audio finish, then change the clocks
static void restart_bus(uint32_t rate)
{
    if (audio_out_running())
    {
        audio_out_flush();
        // as long as the queued audio lasts at the old rate (larger ring on the
        // RP2350), at least 400 ms
        uint32_t old = bus_rate ? bus_rate : 44100;
        uint32_t ms = (uint32_t)((uint64_t)AUDIO_OUT_RING_FRAMES * 1000 / old) + 100;
        absolute_time_t until = make_timeout_time_ms(ms > 400 ? ms : 400);
        while ((audio_out_buffered_frames() > 0) && !time_reached(until))
        {
            tight_loop_contents();
        }
    }
    bus_rate = rate;
    // Rate change without a click: the DAC gets zeros for a while at the old
    // rate, is muted, the clocks stop cleanly (low) and start again on the
    // new rate, and the DAC gets zeros again until it has locked; only then
    // the music and the volume come back.
    sleep_ms(30); // the output plays zeros (the ring is empty)
    change_volume(0);
    volume_pre = 0;
    audio_out_stop(); // the data line is held low
    change_clocks(rate);
    audio_out_start(prefill_frames);
    // zeros on the new clocks (the DMA plays silence until the prefill is
    // reached) while the DAC locks; the volume comes back right after
    sleep_ms(150);
    volume_hold_until = to_ms_since_boot(get_absolute_time()) + 20;
}

volatile bool dac_clock_reconfig_request = false;

// a DAC parameter changed who makes BCK / LRCK (core1): the clocks are set
// up again on the current rate, as for a rate change
void service_clock_request()
{
    if (!dac_clock_reconfig_request)
    {
        return;
    }
    dac_clock_reconfig_request = false;
    uint32_t r = bus_rate ? bus_rate : 44100;
    if (!audio_out_running())
    {
        // nothing playing: only the clocks
        change_clocks(r);
        return;
    }
    restart_bus(r);
}

// drop everything that is queued (skip, stop, seek)
static void drop_queued_audio()
{
    if (decoder)
    {
        decoder->discard();
    }
    audio_out_clear();
}

// ---------------------------------------------------------------------------
// formats
// ---------------------------------------------------------------------------

static bool has_ext(const string &name, const char *ext)
{
    size_t n = strlen(ext);
    if (name.size() < n)
    {
        return false;
    }
    for (size_t i = 0; i < n; i++)
    {
        char c = name[name.size() - n + i];
        if (c >= 'A' && c <= 'Z')
        {
            c = (char)(c - 'A' + 'a');
        }
        if (c != ext[i])
        {
            return false;
        }
    }
    return true;
}

static file_type format_of(const string &name)
{
    if (has_ext(name, ".flac"))
    {
        return flac_file;
    }
    if (has_ext(name, ".wav"))
    {
        return wav_file;
    }
    if (has_ext(name, ".mp3"))
    {
        return mp3_file;
    }
    if (has_ext(name, ".aac"))
    {
        return aac_file;
    }
    if (has_ext(name, ".opus"))
    {
        return opus_file;
    }
    if (is_m4a_name(name))
    {
        return m4a_file;
    }
    return file_start;
}

bool is_audio_name(const string &name)
{
    return format_of(name) != file_start;
}

static AudioDecoder *new_decoder(file_type type)
{
    switch (type)
    {
    case flac_file:
        return new FlacDecoder();
    case mp3_file:
        return new Mp3Decoder();
    case aac_file:
        return new AacDecoder();
    case opus_file:
        return new OpusDecoder();
    case m4a_file:
        return new M4aDecoder();
    case wav_file:
        return new WavDecoder();
    default:
        return NULL;
    }
}

void release_decoder()
{
    if (decoder)
    {
        delete decoder;
        decoder = NULL;
    }
}

// ---------------------------------------------------------------------------
// start / stop / seek
// ---------------------------------------------------------------------------

void start_current_track()
{
    music_playing = false;
    settings_track_changed();

    const string name = musics[music_select];
    const file_type type = format_of(name);
    if (type == file_start)
    {
        printf("not an audio file: %s\n", name.c_str());
        return;
    }
    if ((type != audio_type_pre) || !decoder)
    {
        release_decoder();
        decoder = new_decoder(type);
    }

    // Same rate: the bus keeps running and the new track follows the queued
    // end of the previous one without a gap. The bit depth needs nothing.
    const uint32_t rate = pico_tag1->sampling_rate;
    const int factor = upsampling_factor(rate);
    if ((rate * (uint32_t)factor != bus_rate) || !audio_out_running())
    {
        restart_bus(rate * (uint32_t)factor);
    }
    audio_out_set_source_rate(rate); // the equalizer works for this rate
    audio_out_set_upsampling(factor, upsampling_filter);
    bit_pre = pico_tag1->bits_per_sample;
    sampling_rate_pre = rate;
    audio_type_pre = type;

    const string path = music_path + "/" + name;
    // MP3: start after the ID3 tag (WAV: the decoder starts at its data)
    audio_start_seek = (type == mp3_file) ? pico_tag1->audio_start : 0;
    bool opened = decoder && source->open(path.c_str());
    if (decoder && !opened)
    {
        // the card may be in a bad state after an error: mount it again (the
        // card is initialised afresh on the next access) and try once more
        int err = source->last_error();
        f_unmount("");
        f_mount(&FatFs, "", 0);
        opened = source->open(path.c_str());
        play_log_add("#%d 開けない(%d)→再マウント%s", (int)music_select, err, opened ? "OK" : "NG");
    }
    if (decoder && opened)
    {
        if (type == flac_file)
        {
            static_cast<FlacDecoder *>(decoder)->set_audio_start(pico_tag1->audio_start);
        }
        else if (type == wav_file)
        {
            static_cast<WavDecoder *>(decoder)->set_format(pico_tag1->bits_per_sample, pico_tag1->channel,
                                                           pico_tag1->audio_start, pico_tag1->audio_end);
        }
        decoder_begin_ok = decoder->begin(source);
        // free memory: general heap / decoder heap
        play_log_add("#%d %s %lu %s %luK/%luK", (int)music_select,
                     (type == flac_file) ? "FLAC" : (type == mp3_file) ? "MP3" : (type == m4a_file) ? "M4A" : (type == wav_file) ? "WAV" : "他",
                     (unsigned long)rate, decoder_begin_ok ? "OK" : "NG", (unsigned long)(heap_free() / 1024),
                     (unsigned long)((dheap_size() - dheap_used()) / 1024));
        if (audio_start_seek > 0)
        {
            decoder->seek_bytes(audio_start_seek);
        }
    }
    else
    {
        printf("cannot open %s\n", path.c_str());
        play_log_add("#%d 開けない(%d) %luK", (int)music_select, source->last_error(), (unsigned long)(heap_free() / 1024));
    }

    play_start = to_ms_since_boot(get_absolute_time());
    music_playing = true;


}

void stop_playback()
{
    if (decoder)
    {
        decoder->stop();
    }
    drop_queued_audio();
    pause = false;
    music_playing = false;
}

// byte position for a time, between the first and last audio byte
static uint32_t byte_position(uint32_t ms, bool align_to_frame)
{
    uint32_t first = pico_tag1->audio_start;
    uint32_t last = pico_tag1->audio_end ? pico_tag1->audio_end : (source ? source->size() : 0);
    if (last <= first)
    {
        return first;
    }
    uint64_t total_ms = (uint64_t)(duration ? duration : 300) * 1000; // 300 s if unknown
    uint64_t offset = (uint64_t)(last - first) * ms / total_ms;
    if (offset > last - first)
    {
        offset = last - first;
    }
    uint32_t pos = first + (uint32_t)offset;
    if (align_to_frame)
    {
        uint32_t frame_bytes = pico_tag1->channel * (pico_tag1->bits_per_sample / 8);
        if (frame_bytes)
        {
            pos -= (pos - first) % frame_bytes;
        }
    }
    return pos;
}

// ---------------------------------------------------------------------------
// upsampling
// ---------------------------------------------------------------------------

// Only for DACs that are fed I2S alone: a DAC set up over I2C has filters
// of its own to choose from.
bool upsampling_available()
{
    return (dac1 != NULL) && (dac1->get_dac() == dac_general_i2s) && !usb_dac_mode;
}

// factor for a track of `rate` Hz: 44.1 / 48 kHz only (the upsampler would
// be too heavy for higher rates)
int upsampling_factor(uint32_t rate)
{
    if (!upsampling_available() || (upsampling_mode <= 0) || ((rate != 44100) && (rate != 48000)) ||
        eq_blocks_upsampling())
    {
        return 1;
    }
    return (upsampling_mode == 1) ? 2 : 4;
}

// the setting changed while a track plays: change the clocks if the output
// rate is different and continue at the current time (like a seek)
void apply_upsampling()
{
    if (!music_playing || !decoder || (sampling_rate_pre == 0))
    {
        return; // used by the next track
    }
    const int factor = upsampling_factor(sampling_rate_pre);
    if ((factor == audio_out_upsampling_factor()) && (upsampling_filter == ups_filter()))
    {
        return;
    }
    drop_queued_audio();
    const uint32_t out = sampling_rate_pre * (uint32_t)factor;
    if (out != bus_rate)
    {
        restart_bus(out);
    }
    audio_out_set_upsampling(factor, upsampling_filter);
    seek_playback();
}

// core1 has moved play_start to the wanted time
void seek_playback()
{
    drop_queued_audio();
    uint32_t now = to_ms_since_boot(get_absolute_time());
    int32_t ms = pause ? (int32_t)(pause_time - play_start) : (int32_t)(now - play_start);
    uint32_t t = ms > 0 ? (uint32_t)ms : 0;

    if (!decoder)
    {
        return;
    }
    if (decoder->supports_time_seek())
    {
        decoder->seek_ms(t); // MP4 / Ogg: the decoder knows where a time is
        return;
    }
    // stream formats: the decoder finds the next frame after the position
    decoder->seek_bytes(t == 0 ? pico_tag1->audio_start : byte_position(t, false));
}

// ---------------------------------------------------------------------------
// track tags and the next track
// ---------------------------------------------------------------------------

// tag of the track that will probably play next, read while the current one
// plays (the ring is full then), so the next track starts at once
static pico_tag *next_tag = nullptr;
static string next_tag_name = "";

// tag of musics[music_select]; the caller holds track_mutex
void load_current_tag()
{
    string name = music_path + "/" + musics[music_select];
    pico_tag *old = pico_tag1;
    if (next_tag && (next_tag_name == name))
    {
        pico_tag1 = next_tag;
        next_tag = nullptr;
        next_tag_name = "";
    }
    else
    {
        pico_tag1 = get_tag_any(name);
    }
    duration = pico_tag1->duration;
    if (old)
    {
        delete old;
    }
}

static void select_track(int index)
{
    recursive_mutex_enter_blocking(&track_mutex);
    music_select = index;
    play_start = to_ms_since_boot(get_absolute_time());
    load_current_tag();
    recursive_mutex_exit(&track_mutex);

    player_screen_update = true; // core1 shows the new track
    start_current_track();
}

// next playable file in `musics` after `current`, optionally from the start
static int next_file_index(int current, bool wrap)
{
    int n = (int)musics.size();
    for (int i = current + 1; i < n; i++)
    {
        if (is_audio_name(musics[i]))
        {
            return i;
        }
    }
    for (int i = 0; wrap && i <= current && i < n; i++)
    {
        if (is_audio_name(musics[i]))
        {
            return i;
        }
    }
    return -1;
}

// shuffle: one random pick per current track, so the prefetched tag, the
// next key and the end of the track agree
static uint32_t rng_state = 0;
static int shuffle_for = -1, shuffle_pick = -1;
static string shuffle_folder;

static uint32_t rng_next()
{
    if (rng_state == 0)
    {
        rng_state = time_us_32() | 1;
    }
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 17;
    rng_state ^= rng_state << 5;
    return rng_state;
}

static int shuffle_index(int current)
{
    if ((shuffle_for == current) && (shuffle_folder == music_path))
    {
        return shuffle_pick;
    }
    int n = (int)musics.size();
    int count = 0;
    for (int i = 0; i < n; i++)
    {
        count += is_audio_name(musics[i]) ? 1 : 0;
    }
    int pick = -1;
    if (count == 1)
    {
        pick = next_file_index(-1, false);
    }
    else if (count > 1)
    {
        for (int tries = 0; tries < 64 && (pick < 0 || pick == current); tries++)
        {
            int k = (int)(rng_next() % (uint32_t)count);
            for (int i = 0; i < n; i++)
            {
                if (is_audio_name(musics[i]) && (k-- == 0))
                {
                    pick = i;
                    break;
                }
            }
        }
    }
    shuffle_for = current;
    shuffle_folder = music_path;
    shuffle_pick = pick;
    return pick;
}

int next_track_index(int current)
{
    if (playing_mode == playing_mode_shuffle)
    {
        return shuffle_index(current);
    }
    return next_file_index(current, playing_mode == playing_mode_repeat_directory);
}

void playback_finished()
{
    audio_out_flush(); // the last partial period of the last track
    if (music_playing)
    {
        pause_time = to_ms_since_boot(get_absolute_time());
        status_bar_left_request = 0; // stop icon, drawn by core1
    }
    music_playing = false;
    pause = false;
}

void prefetch_next_tag()
{
    if ((playing_mode == playing_mode_repeat_1) || (playing_mode == playing_mode_shuffle_all) || musics.empty())
    {
        return;
    }
    recursive_mutex_enter_blocking(&track_mutex);
    int next = next_track_index(music_select);
    string name = (next >= 0) ? (music_path + "/" + musics[next]) : "";
    recursive_mutex_exit(&track_mutex);
    if (name.empty() || name == next_tag_name)
    {
        return;
    }
    pico_tag *tag = get_tag_any(name);
    recursive_mutex_enter_blocking(&track_mutex);
    if (next_tag)
    {
        delete next_tag;
    }
    next_tag = tag;
    next_tag_name = name;
    recursive_mutex_exit(&track_mutex);
}

void track_finished()
{
    switch (playing_mode)
    {
    case playing_mode_repeat_1:
        play_start = to_ms_since_boot(get_absolute_time());
        start_current_track();
        break;
    case playing_mode_repeat_all:
        play_next_repeat_all();
        break;
    case playing_mode_shuffle_all:
        play_shuffle_all();
        break;
    default:
    {
        int next = next_track_index(music_select);
        if (next >= 0)
        {
            select_track(next);
        }
        else
        {
            playback_finished();
        }
        break;
    }
    }
}

// ---- repeat all: walk the folder tree (depth first, in name order) --------

static string path_clean(const string &p)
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

static string path_join(const string &dir, const string &name)
{
    return (dir.empty() || dir == "/") ? "/" + name : dir + "/" + name;
}

static string path_parent(const string &p)
{
    string n = path_clean(p);
    size_t pos = n.find_last_of('/');
    return (pos == string::npos || pos == 0) ? "/" : n.substr(0, pos);
}

static string path_last(const string &p)
{
    string n = path_clean(p);
    size_t pos = n.find_last_of('/');
    return (pos == string::npos) ? n : n.substr(pos + 1);
}

// play file `index` of the folder the walker is in
static void play_from_walker(getDirectoryList &walker, int index)
{
    recursive_mutex_enter_blocking(&track_mutex);
    playlist_file = ""; // a folder plays now
    music_path = walker.path;
    musics = walker.name_list;
    jpeg_file_name = (walker.jpeg_file != "") ? (walker.path + "/" + walker.jpeg_file) : "";
    recursive_mutex_exit(&track_mutex);
    select_track(index);
}

static int first_file(const getDirectoryList &walker)
{
    for (int j = 0; j < (int)walker.name_list.size(); j++)
    {
        if (!walker.is_dir[j])
        {
            return j;
        }
    }
    return -1;
}

// Depth first from the folder the walker is in, `from` = first entry to
// look at: plays the first file of the next folder that has one.
static bool walk_forward(getDirectoryList &walker, int from)
{
    // bounded: a card without any playable file must not hang the player
    for (int guard = 0; guard < 4096; guard++)
    {
        // into the next sub folder
        int sub = -1;
        for (int i = from; i < (int)walker.name_list.size(); i++)
        {
            if (walker.is_dir[i])
            {
                sub = i;
                break;
            }
        }
        if (sub >= 0)
        {
            walker.path = path_join(walker.path, walker.name_list[sub]);
            walker.update();
            from = 0;
            int f = first_file(walker);
            if (f >= 0)
            {
                play_from_walker(walker, f);
                return true;
            }
            continue;
        }
        // no more sub folders here
        if (walker.path == "/")
        {
            // wrapped around: the files of the root folder come next
            int f = first_file(walker);
            if (f >= 0)
            {
                play_from_walker(walker, f);
                return true;
            }
            from = 0;
            continue;
        }
        // back up, continue after the folder we came from
        string child = path_last(walker.path);
        walker.path = path_parent(walker.path);
        walker.update();
        from = 0;
        for (int i = 0; i < (int)walker.name_list.size(); i++)
        {
            if (walker.name_list[i] == child)
            {
                from = i + 1;
                break;
            }
        }
    }
    return false;
}

void play_next_repeat_all()
{
    // core1 waits until repeat_next is cleared, after the track is chosen
    if (!playlist_file.empty())
    {
        // a playlist repeats as a whole
        int n = next_file_index(music_select, true);
        if (n >= 0)
        {
            select_track(n);
        }
        else
        {
            playback_finished();
        }
        repeat_next = false;
        return;
    }
    int next = next_file_index(music_select, false);
    if (next >= 0)
    {
        select_track(next);
        repeat_next = false;
        return;
    }

    // its own directory list: the explorer of core1 is not changed
    getDirectoryList walker;
    walker.path = path_clean(music_path);
    walker.update();
    if (!walk_forward(walker, 0))
    {
        printf("repeat all: no playable file found\n");
        playback_finished();
    }
    repeat_next = false;
}

// ---- next / previous album (folder in depth first order) ------------------
volatile int8_t album_step = 0;

// last folder of the tree below `p` in depth first order (`p` itself if it
// has no sub folder)
static string last_descendant(string p)
{
    getDirectoryList w;
    for (int guard = 0; guard < 64; guard++)
    {
        w.path = p;
        w.update();
        int last = -1;
        for (int i = 0; i < (int)w.name_list.size(); i++)
        {
            if (w.is_dir[i])
            {
                last = i;
            }
        }
        if (last < 0)
        {
            break;
        }
        p = path_join(p, w.name_list[last]);
    }
    return p;
}

// the folder before `p` in depth first order (wraps to the last one)
static string folder_before(const string &p)
{
    if (p == "/")
    {
        return last_descendant("/");
    }
    string parent = path_parent(p);
    string child = path_last(p);
    getDirectoryList w;
    w.path = parent;
    w.update();
    int before = -1;
    for (int i = 0; i < (int)w.name_list.size(); i++)
    {
        if (w.name_list[i] == child)
        {
            break;
        }
        if (w.is_dir[i])
        {
            before = i;
        }
    }
    return (before >= 0) ? last_descendant(path_join(parent, w.name_list[before])) : parent;
}

void play_album_step(int dir)
{
    if (!playlist_file.empty())
    {
        return; // no folders in a playlist (core1 does not ask)
    }
    getDirectoryList walker;
    string start = path_clean(music_path);
    if (dir > 0)
    {
        walker.path = start;
        walker.update();
        if (walk_forward(walker, 0))
        {
            return;
        }
    }
    else
    {
        string p = start;
        for (int guard = 0; guard < 4096; guard++)
        {
            p = folder_before(p);
            walker.path = p;
            walker.update();
            int f = first_file(walker);
            if (f >= 0)
            {
                play_from_walker(walker, f);
                return;
            }
            if (p == start)
            {
                break;
            }
        }
    }
    printf("album: no playable folder found\n");
    playback_finished();
}

// ---- shuffle over the whole card -------------------------------------------
// An index of the folders that hold music (path + number of files) is built
// one folder at a time while the output buffer is well filled, so the
// choice becomes uniform over all files. Until it is complete, files of the
// folders found so far are used, or a random walk down from the top folder.
static const size_t shuffle_pool_max = 24 * 1024; // bytes of folder paths
static const size_t shuffle_folders_max = 1500;
struct ShuffleFolder
{
    uint32_t path_off;
    uint16_t files;
};
static vector<ShuffleFolder> sh_folders;
static string sh_pool;           // folder paths, each ended by a NUL
static vector<string> sh_pending; // folders still to read
static uint32_t sh_files = 0;
static bool sh_started = false, sh_done = false;

static void shuffle_all_reset()
{
    vector<ShuffleFolder>().swap(sh_folders);
    string().swap(sh_pool);
    vector<string>().swap(sh_pending);
    sh_files = 0;
    sh_started = false;
    sh_done = false;
}

static int audio_count(const getDirectoryList &w)
{
    int n = 0;
    for (size_t i = 0; i < w.name_list.size(); i++)
    {
        n += w.is_dir[i] ? 0 : 1;
    }
    return n;
}

// read one folder into the index
static void shuffle_index_step()
{
    if (!sh_started)
    {
        sh_started = true;
        sh_pending.push_back("/");
    }
    if (sh_pending.empty())
    {
        sh_done = true;
        vector<string>().swap(sh_pending);
        return;
    }
    getDirectoryList w;
    w.path = sh_pending.back();
    sh_pending.pop_back();
    w.update();
    int files = audio_count(w);
    if (files > 0)
    {
        // bounded, and only while the general heap keeps room for the rest
        if ((sh_folders.size() >= shuffle_folders_max) || (sh_pool.size() + w.path.size() + 1 > shuffle_pool_max) ||
            (heap_free() < 20 * 1024))
        {
            sh_done = true; // full: the folders found so far are used
            vector<string>().swap(sh_pending);
            return;
        }
        sh_folders.push_back({(uint32_t)sh_pool.size(), (uint16_t)(files > 65535 ? 65535 : files)});
        sh_pool += w.path;
        sh_pool.push_back('\0');
        sh_files += files;
    }
    for (int i = (int)w.name_list.size() - 1; i >= 0; i--)
    {
        if (w.is_dir[i] && sh_pending.size() < 512)
        {
            sh_pending.push_back(path_join(w.path, w.name_list[i]));
        }
    }
}

void shuffle_all_service(bool may_read)
{
    if (playing_mode != playing_mode_shuffle_all)
    {
        if (sh_started)
        {
            shuffle_all_reset(); // the memory is given back
        }
        return;
    }
    if (may_read && !sh_done)
    {
        shuffle_index_step();
    }
}

// file `k` (0 based) among the audio files of folder `path`
static bool play_nth_file(const string &path, int k)
{
    getDirectoryList w;
    w.path = path;
    w.update();
    for (int i = 0; i < (int)w.name_list.size(); i++)
    {
        if (!w.is_dir[i] && (k-- == 0))
        {
            play_from_walker(w, i);
            return true;
        }
    }
    return false;
}

// random walk from the top folder: any entry (file or folder) at each level
static bool play_random_walk()
{
    getDirectoryList w;
    w.path = "/";
    for (int step = 0; step < 64; step++)
    {
        w.update();
        int n = (int)w.name_list.size();
        if (n == 0)
        {
            if (w.path == "/")
            {
                return false;
            }
            w.path = "/"; // dead end: start again
            continue;
        }
        int i = (int)(rng_next() % (uint32_t)n);
        if (!w.is_dir[i])
        {
            play_from_walker(w, i);
            return true;
        }
        w.path = path_join(w.path, w.name_list[i]);
    }
    return false;
}

void play_shuffle_all()
{
    string cur_path = path_clean(music_path);
    int cur = music_select;
    for (int tries = 0; tries < 4; tries++)
    {
        bool played = false;
        if (sh_files > 0)
        {
            uint32_t k = rng_next() % sh_files;
            for (size_t f = 0; f < sh_folders.size(); f++)
            {
                if (k < sh_folders[f].files)
                {
                    played = play_nth_file(string(&sh_pool[sh_folders[f].path_off]), (int)k);
                    break;
                }
                k -= sh_folders[f].files;
            }
        }
        else
        {
            played = play_random_walk();
        }
        if (!played)
        {
            continue;
        }
        bool same = (path_clean(music_path) == cur_path) && (music_select == cur);
        if (!same || tries == 3)
        {
            return;
        }
    }
    printf("shuffle all: no playable file found\n");
    playback_finished();
}

// ---------------------------------------------------------------------------
// DAC objects
// ---------------------------------------------------------------------------

static dac *new_dac(uint8_t type)
{
    switch (type)
    {
    case dac_pcm1795:
        return new pcm1795();
    case dac_ak449x:
        return new ak449x();
    case dac_bd34352:
        return new bd34352();
    case dac_bd34301:
        return new bd34301();
    case dac_es9038q2m:
        return new es9038q2m();
    case dac_es9039q2m:
        return new es9039(es9039::es9039q2m_variant);
    case dac_es9039spro:
        return new es9039(es9039::es9039spro_variant);
    case dac_ak4191:
        return new ak4191(mclk_44_1k);
    case dac_cs4398:
        // found only once the master clock runs (the scan after the clock
        // started): was a plain I2S DAC here, never set up (no sound)
        return new cs4398();
    case dac_DacPlusPro:
    case dac_pcm512x:
        return new pcm512x();
    default:
        return new general_i2s();
    }
}

// Two chips of the same type that can output one channel each are driven
// as dual mono (first = left, second = right).
dac *create_dac(uint8_t type, uint8_t address)
{
    dac *first = new_dac(type);
    first->set_dac_address(address);
    if ((i2c_dac_second_address != 0) && first->can_mono())
    {
        dac *second = new_dac(type);
        second->set_dac_address(i2c_dac_second_address);
        dac_data_string[2] += " x2";
        dac_data_string[3] = "          Dual Mono";
        return new dac_dual(first, second);
    }
    return first;
}
