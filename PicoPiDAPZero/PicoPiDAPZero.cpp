/*
  Copyright (C) 2022  nzc21489

  This program is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.

  This program is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#pragma GCC optimize("O2")

#include "PicoPiDAPZero.h"
#include "pico/multicore.h"
#include "hardware/pwm.h"

#include "AudioFileSourceSD.h"
#include "AudioGeneratorFLACPico.h"
#include "AudioGeneratorMP3.h"
#include "AudioGeneratorAAC.h"
#include "AudioGeneratorOpus.h"
#include "AudioGeneratorM4A.h"
#include "m4a_tag.h"
#include "AudioOutputPico.h"
#include "audio_out.h"

#include "hardware/pll.h"
#include "hardware/vreg.h"
#include "hardware/clocks.h"
#include "hardware/structs/pll.h"
#include "hardware/structs/clocks.h"

#include "i2c_devices.h"

#include <math.h>

volatile file_type audio_type_pre = file_start;

AudioFileSourceSD *source = NULL;
AudioGenerator *decoder = NULL;

void set_si5351(uint32_t sample_rate);

static AudioOutputPico out_pico;
AudioOutputPico *out = &out_pico;

// start playing once half of the ring is filled
#define AUDIO_PREFILL_FRAMES (AUDIO_OUT_RING_FRAMES / 2)

// (re)start the I2S bus for a new sample rate
static void audio_bus_restart(uint32_t sample_rate)
{
    // let the end of the previous track play out before the clocks change
    if (audio_out_running())
    {
        audio_out_flush();
        absolute_time_t until = make_timeout_time_ms(400);
        while ((audio_out_buffered_frames() > 0) && !time_reached(until))
        {
            tight_loop_contents();
        }
    }
    audio_out_stop();
    dac1->set_bit_freq(32, sample_rate);
    set_si5351(sample_rate);
    sleep_ms(50); // let the clocks settle
    dac1->after_clock_change();
    audio_out_start(AUDIO_PREFILL_FRAMES);
}

// drop queued audio (user skipped / stopped / seeked)
static void audio_discard()
{
    out_pico.discard();
    audio_out_clear();
}

uint8_t bit_pre = 0;
uint32_t sampling_rate_pre = 0;

volatile bool wav_playing = true;

volatile uint8_t volume_pre = 0;

void change_volume(uint8_t vol)
{
#ifndef SOFT_VOL
#ifdef ModelB
    if (dac1->set_volume(vol) && (!softvol))
#else
    if (dac1->set_volume(vol))
#endif
    {
        // the DAC has a hardware volume: keep the data bit-perfect
        audio_out_set_gain(1.0f);
    }
    else
#endif
    {
        audio_out_set_volume_step(vol);
    }
}

// Master clock for `sample_rate` (0 = off). The clock generator is chosen
// automatically: an Si5340 with frequency plans is preferred, otherwise the
// Si5351A is used.
void set_si5351(uint32_t sample_rate)
{
    si5340_set_mclk_44k(mclk_44_1k);
    if ((si5340_address != 0) && si5340_has_plans())
    {
        bool dac_is_master = (dac1 != NULL) && (dac1->get_dac() == dac_pcm512x);
        if (si5340_set_rate(si5340_port, si5340_address, dac_is_master ? 0 : sample_rate))
        {
            return;
        }
        // no plan for this rate: fall back to the Si5351A
    }

    if (dac1 != NULL)
    {
        if (dac1->get_dac() == dac_pcm512x)
        {
#ifdef ModelB
            i2c_inst_t i2c_port1 = get_i2c_port(sda_pin2, scl_pin2);
            setup_i2c(sda_pin2, scl_pin2, i2c_port1);
            si5351_set_clock(si5351_i2c_port, 0x60, 0, 0, 0);
            i2c_inst_t i2c_port2 = get_i2c_port(sda_pin, scl_pin);
            setup_i2c(sda_pin, scl_pin, i2c_port2);
#else
            si5351_set_clock(si5351_i2c_port, 0x60, 0, 0, 0);
#endif
            return;
        }
    }

    if (external_si5351)
    {
#ifdef ModelB
        i2c_inst_t i2c_port2 = get_i2c_port(sda_pin, scl_pin);
        setup_i2c(sda_pin, scl_pin, i2c_port2);
#endif
        if (sample_rate == 0)
        {
            si5351_set_clock(si5351_i2c_port, 0x60, 0, 0, 0);
        }
        else if (sample_rate % 48000 == 0)
        {
            si5351_set_clock(si5351_i2c_port, 0x60, sample_rate, -sample_rate * 64, -mclk_48k);
        }
        else
        {
            si5351_set_clock(si5351_i2c_port, 0x60, sample_rate, -sample_rate * 64, -mclk_44_1k);
        }
    }
    else
    {
#ifdef ModelB
        i2c_inst_t i2c_port1 = get_i2c_port(sda_pin2, scl_pin2);
        setup_i2c(sda_pin2, scl_pin2, i2c_port1);
#endif
        if (sample_rate == 0)
        {
            si5351_set_clock(si5351_i2c_port, 0x60, 0, 0, 0);
        }
        else 
        if (sample_rate % 48000 == 0)
        {
            si5351_set_clock(si5351_i2c_port, 0x60, -mclk_48k, -sample_rate * 64, sample_rate);
        }
        else
        {
            si5351_set_clock(si5351_i2c_port, 0x60, -mclk_44_1k, -sample_rate * 64, sample_rate);
        }
    }
#ifdef ModelB
    i2c_inst_t i2c_port2 = get_i2c_port(sda_pin, scl_pin);
    setup_i2c(sda_pin, scl_pin, i2c_port2);
#endif
}

// std::stoi() throws on a damaged settings file, which stopped the player
// at boot. Returns `def` for anything that is not a number in [lo, hi].
static int safe_int(const string &text, int def, int lo, int hi)
{
    const char *p = text.c_str();
    char *endp = nullptr;
    long v = strtol(p, &endp, 10);
    if (endp == p || v < lo || v > hi)
    {
        return def;
    }
    return (int)v;
}

void read_digital_filter();

bool init_sd()
{
    FRESULT fr;
    fr = f_opendir(&dir, (pmp_path.c_str()));
    if (fr == FR_OK)
    {
        fr = f_open(&fil, (pmp_path + "/" + pmp_file).c_str(), FA_READ | FA_OPEN_EXISTING);
        if (fr == FR_OK)
        {
            char line[300] = {0};
            f_gets(line, sizeof(line), &fil);
            string m_path = line;
            f_close(&fil);

            fr = f_open(&fil, (pmp_path + "/" + pmp_file2).c_str(), FA_READ | FA_OPEN_EXISTING);
            if (fr == FR_OK)
            {
                f_gets(line, sizeof(line), &fil);
                string m_sel = line;
                f_close(&fil);

                if ((m_path.size() > 0) && (m_sel.size() > 0))
                {
                    file_exist = true;
                    music_path = m_path;
                    music_select = safe_int(m_sel, 0, 0, 65535);
                    get_directory_list = new getDirectoryList;

                    get_directory_list->path = music_path;
                    get_directory_list->update();
                    musics = get_directory_list->name_list;

                    // the saved position may point to a file that is gone
                    if ((music_select >= musics.size()) || get_directory_list->is_dir[music_select])
                    {
                        file_exist = false;
                        music_select = 0;
                    }
                }
            }
        }

        fr = f_open(&fil, (pmp_path + "/" + pmp_vol).c_str(), FA_READ | FA_OPEN_EXISTING);
        if (fr == FR_OK)
        {
            char line[100] = {0};
            f_gets(line, sizeof(line), &fil);
            string vol = line;
            if (vol.size() > 0)
            {
                volume = safe_int(vol, 40, 0, 100);
            }
            f_close(&fil);
        }

        read_digital_filter();

        fr = f_open(&fil, (pmp_path + "/" + pmp_playing_mode).c_str(), FA_READ | FA_OPEN_EXISTING);
        if (fr == FR_OK)
        {
            char line[100] = {0};
            f_gets(line, sizeof(line), &fil);
            string p_m = line;
            if (p_m.size() > 0)
            {
                playing_mode = safe_int(p_m, playing_mode_normal, 0, playing_mode_num - 1);
            }
            f_close(&fil);
        }

        f_closedir(&dir);
    }
    else
    {
        FRESULT res;
        res = f_mkdir(pmp_path.c_str());
        if (res != FR_OK)
        {
            return false;
        }
    }
    return true;
}

static bool ends_with(const string &name, const char *ext)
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
            c = c - 'A' + 'a';
        }
        if (c != ext[i])
        {
            return false;
        }
    }
    return true;
}

// ---------------------------------------------------------------------------
// Player state on the card (.ppdap/).
// Saved from core1 (player_state_service), never on the audio core, and only
// while the output ring is well filled. The volume is saved 3 s after the
// last change, so pressing the volume keys does not write the card each time.
// ---------------------------------------------------------------------------
static volatile bool state_save_pending = false;

// Text is written as one whole 512 byte sector over the existing file (the
// rest is filled with NUL, which ends the string when it is read back with
// f_gets). Recreating the file (FA_CREATE_ALWAYS) freed and allocated a
// cluster on every save: several FAT / directory writes during which the
// card cannot serve the decoder, long enough to empty the output buffer.
static void write_text_file(const string &name, const string &text)
{
    FIL f;
    UINT bw = 0;
    static char sector[512];
    memset(sector, 0, sizeof(sector));
    size_t n = text.size() < sizeof(sector) - 1 ? text.size() : sizeof(sector) - 1;
    memcpy(sector, text.data(), n);
    if (f_open(&f, (pmp_path + "/" + name).c_str(), FA_WRITE | FA_OPEN_ALWAYS) == FR_OK)
    {
        f_write(&f, sector, sizeof(sector), &bw);
        if (f_size(&f) > sizeof(sector))
        {
            f_truncate(&f);
        }
        f_close(&f);
    }
}

// Numbers are written as a fixed 8 byte record over the existing file:
// no truncation / cluster allocation, so only the data sector and the
// directory entry are written.
static void write_number_file(const string &name, int value)
{
    FIL f;
    UINT bw = 0;
    char text[16];
    snprintf(text, sizeof(text), "%-7d\n", value);
    if (f_open(&f, (pmp_path + "/" + name).c_str(), FA_WRITE | FA_OPEN_ALWAYS) == FR_OK)
    {
        f_write(&f, text, 8, &bw);
        if (f_size(&f) > 8)
        {
            f_truncate(&f);
        }
        f_close(&f);
    }
}

// USB-DAC mode has its own volume (.ppdap/usb_volume.txt, default 50).
// Called from core1; in USB-DAC mode core0 does not use the card.
#define USB_DAC_DEFAULT_VOLUME 50
static const string pmp_usb_vol = "usb_volume.txt";

int usb_volume_load()
{
    // a player volume change that is not saved yet is saved first
    if (volume_write)
    {
        volume_write = false;
        write_number_file(pmp_vol, volume);
    }
    int v = USB_DAC_DEFAULT_VOLUME;
    FIL f;
    if (f_open(&f, (pmp_path + "/" + pmp_usb_vol).c_str(), FA_READ | FA_OPEN_EXISTING) == FR_OK)
    {
        char line[32] = {0};
        f_gets(line, sizeof(line), &f);
        f_close(&f);
        if (line[0])
        {
            v = safe_int(line, USB_DAC_DEFAULT_VOLUME, 0, 100);
        }
    }
    return v;
}

void usb_volume_save(int v)
{
    f_mkdir(pmp_path.c_str()); // the folder may not exist yet
    write_number_file(pmp_usb_vol, v);
}

// last position written to the card (to skip writing the same again)
static string saved_path;
static int saved_select = -1;

static void save_position(const string &path, int select)
{
    if (path == saved_path && select == saved_select)
    {
        return;
    }
    write_text_file(pmp_file, path);
    write_number_file(pmp_file2, select);
    saved_path = path;
    saved_select = select;
}

// core1, between two tracks changed with a key: the previous track is
// stopped and the next one not started, so the card is free and the write
// cannot interrupt the music (it only delays the start a little)
void player_state_save_now()
{
    recursive_mutex_enter_blocking(&track_mutex);
    string path = music_path;
    int select = music_select;
    recursive_mutex_exit(&track_mutex);
    save_position(path, select);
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

// colour theme and spectrum styles (.ppdap/theme.txt, spectrum.txt)
static int read_number_file(const string &name, int def, int lo, int hi)
{
    FIL f;
    int v = def;
    if (f_open(&f, (pmp_path + "/" + name).c_str(), FA_READ | FA_OPEN_EXISTING) == FR_OK)
    {
        char line[32] = {0};
        f_gets(line, sizeof(line), &f);
        f_close(&f);
        if (line[0])
        {
            v = safe_int(line, def, lo, hi);
        }
    }
    return v;
}

void ui_settings_load(int *theme, int *spectrum_mask)
{
    *theme = read_number_file("theme.txt", *theme, 0, 99);
    *spectrum_mask = read_number_file("spectrum.txt", *spectrum_mask, 0, 0xFFFF);
}

void ui_settings_save(int theme, int spectrum_mask)
{
    f_mkdir(pmp_path.c_str());
    write_number_file("theme.txt", theme);
    write_number_file("spectrum.txt", spectrum_mask);
}

void player_state_service()
{
    static uint8_t last_volume = 255;
    static uint32_t volume_changed_ms = 0;
    static bool file2_pending = false;
    static uint32_t idle_since = 0;
    static bool was_idle = false;
    static string save_path;
    static int save_select = 0;
    uint32_t now = to_ms_since_boot(get_absolute_time());
    if (volume != last_volume)
    {
        last_volume = volume;
        volume_changed_ms = now;
    }
    if (music_playing && !pause)
    {
        was_idle = false;
    }
    bool volume_ready = volume_write && ((now - volume_changed_ms) > 3000);
    if (!(volume_ready || state_save_pending || file2_pending || playing_mode_write))
    {
        return;
    }
    // The card is shared with the decoder, and a card write can keep the
    // card busy for tens to hundreds of milliseconds, longer than the
    // output buffer lasts (85 ms at 96 kHz). So nothing is written while
    // music plays: the settings are saved when playback is paused or stops
    // (or in the explorer / home / USB-DAC screens with nothing playing).
    if (music_playing && !pause)
    {
        return;
    }
    // just paused: give the end of the buffer a moment
    if (!was_idle)
    {
        was_idle = true;
        idle_since = now;
    }
    if ((now - idle_since) < 300)
    {
        return;
    }

    if (state_save_pending)
    {
        state_save_pending = false;
        recursive_mutex_enter_blocking(&track_mutex);
        save_path = music_path;
        save_select = music_select;
        recursive_mutex_exit(&track_mutex);
        if (save_path == saved_path && save_select == saved_select)
        {
            return; // already written when the track was changed
        }
        write_text_file(pmp_file, save_path);
        file2_pending = true;
        return;
    }
    if (file2_pending)
    {
        file2_pending = false;
        write_number_file(pmp_file2, save_select);
        saved_path = save_path;
        saved_select = save_select;
        return;
    }
    if (volume_ready)
    {
        volume_write = false;
        write_number_file(pmp_vol, volume);
        return;
    }
    if (playing_mode_write)
    {
        playing_mode_write = false;
        write_number_file(pmp_playing_mode, playing_mode);
    }
}

void music_decoder_start()
{
    music_playing = false;

    // remember the track on the card, but not right now: writing the card
    // delays the start of the track (see save_player_state())
    if (!file_exist)
    {
        state_save_pending = true;
    }
    else
    {
        file_exist = false;
    }

    string file_name = musics[music_select];

    audio_start_seek = 0;

    file_type audio_type = file_start;
    if (ends_with(file_name, ".flac"))
    {
        audio_type = flac_file;
    }
    else if (ends_with(file_name, ".opus"))
    {
        audio_type = opus_file;
    }
    else if (ends_with(file_name, ".wav"))
    {
        audio_type = wav_file;
    }
    else if (ends_with(file_name, ".mp3"))
    {
        audio_type = mp3_file;
    }
    else if (ends_with(file_name, ".aac"))
    {
        audio_type = aac_file;
    }
    else if (is_m4a_name(file_name))
    {
        audio_type = m4a_file;
    }

    if (audio_type == file_start)
    {
        printf("not an audio file\n");
        return;
    }

    // (re)create the decoder when the format changes
    if (audio_type != audio_type_pre)
    {
        if (decoder)
        {
            delete decoder;
            decoder = NULL;
        }
        if (audio_type_pre == wav_file)
        {
            wav_end();
        }
        switch (audio_type)
        {
        case flac_file:
            decoder = new AudioGeneratorFLACPico();
            break;
        case opus_file:
            decoder = new AudioGeneratorOpus();
            break;
        case mp3_file:
            decoder = new AudioGeneratorMP3();
            break;
        case aac_file:
            decoder = new AudioGeneratorAAC();
            break;
        case m4a_file:
            decoder = new AudioGeneratorM4A();
            break;
        default:
            break;
        }
    }

    // the I2S clocks only have to be touched when the sample rate changes;
    // otherwise the new track continues right after the queued end of the
    // previous one (gapless)
    bool bus_restarted = false;
    if ((pico_tag1->sampling_rate != sampling_rate_pre) || !audio_out_running())
    {
        audio_bus_restart(pico_tag1->sampling_rate);
        bus_restarted = true;
    }
    // a different bit depth at the same rate needs nothing: the bus always
    // carries 32-bit slots (keeps 16 / 24-bit tracks gapless)

    bit_pre = pico_tag1->bits_per_sample;
    sampling_rate_pre = pico_tag1->sampling_rate;
    audio_type_pre = audio_type;

    string music_file_path = music_path + "/" + musics[music_select];
    printf("file path = %s\n", music_file_path.c_str());

    if (audio_type == wav_file)
    {
        audio_start_seek = pico_tag1->audio_start;
        wav_start(pico_tag1->bits_per_sample);
        wav_set_channels(pico_tag1->channel);
        wav_open(music_file_path);
        wav_seek(audio_start_seek);
        wav_set_end_byte(pico_tag1->audio_end);
        wav_playing = true;
    }
    else
    {
        if (audio_type == mp3_file)
        {
            audio_start_seek = pico_tag1->audio_start - pico_tag1->audio_start % pico_tag1->frame_size;
        }
        out_pico.SetRate(pico_tag1->sampling_rate);
        out_pico.SetBitsPerSample(pico_tag1->bits_per_sample);

        if (decoder && source->open(music_file_path.c_str()))
        {
            if (audio_type == flac_file)
            {
                static_cast<AudioGeneratorFLACPico *>(decoder)->setAudioStart(pico_tag1->audio_start);
            }
            decoder->begin(source, out);
            if (audio_start_seek > 0)
            {
                source->seek(audio_start_seek, SEEK_SET);
            }
        }
        else
        {
            printf("failed to open music file\n");
        }
    }

    play_start = to_ms_since_boot(get_absolute_time());
    music_playing = true;

    if (bus_restarted)
    {
        // start silent after a clock change, the main loop restores the
        // volume (avoids a pop)
        change_volume(0);
        volume_pre = 0;
    }
}

void seek_audio()
{
    audio_discard();
    uint32_t seek_point = 0;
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
        playing_time_now = (int)((to_ms_since_boot(get_absolute_time()) - play_start));
    }

    if (audio_type_pre == m4a_file)
    {
        // MP4: the sample table gives the position of a time
        if (decoder)
        {
            static_cast<AudioGeneratorM4A *>(decoder)->seek_ms(playing_time_now > 0 ? (uint32_t)playing_time_now : 0);
        }
        return;
    }

    if (playing_time_now == 0)
    {
        if (audio_type_pre == wav_file)
        {
            wav_seek(audio_start_seek);
        }
        else
        {
            source->seek(audio_start_seek, SEEK_SET);
        }
    }
    else
    {
        seek_point = (uint32_t)(((uint64_t)pico_tag1->audio_end - (uint64_t)pico_tag1->audio_start) * (uint64_t)playing_time_now / (uint64_t)(duration4seek * 1000));
        if (pico_tag1->bits_per_sample == 24)
        {
            seek_point += (6 - (seek_point - pico_tag1->audio_start) % (pico_tag1->channel * pico_tag1->bits_per_sample / 8)); // wav
        }
        else
        {
            seek_point += (8 * (pico_tag1->bits_per_sample / 32) - (seek_point - pico_tag1->audio_start) % (pico_tag1->channel * pico_tag1->bits_per_sample / 8)); // wav
        }

        if (audio_type_pre == wav_file)
        {
            wav_seek(seek_point);
        }
        else
        {
            source->seek(seek_point, SEEK_SET);
        }
    }
}

// ---------------------------------------------------------------------------
// DAC settings (digital filter + extra parameters such as THD compensation).
// Local FIL objects: these run on core0 at boot and on core1 from the menu.
// ---------------------------------------------------------------------------
int dac_param_values[DAC_PARAM_MAX] = {0};

static string dac_params_file_name()
{
    string name = dac1->get_digital_filter_text_name(); // digital_filter_XXX.txt
    const string prefix = "digital_filter_";
    if (name.compare(0, prefix.size(), prefix) == 0)
    {
        name = "dac_params_" + name.substr(prefix.size());
    }
    else
    {
        name = "dac_params_" + name;
    }
    return pmp_path + "/" + name;
}

void read_digital_filter()
{
    FIL f;
    if (dac1->get_digital_filter_num() > 0)
    {
        digital_filter = -1;
        if (f_open(&f, (pmp_path + "/" + dac1->get_digital_filter_text_name()).c_str(), FA_READ | FA_OPEN_EXISTING) == FR_OK)
        {
            char line[100] = {0};
            f_gets(line, sizeof(line), &f);
            digital_filter = safe_int(line, -1, 0, (int)dac1->get_digital_filter_num() - 1);
            f_close(&f);
        }
    }

    int n = dac1->get_param_num();
    for (int i = 0; i < DAC_PARAM_MAX; i++)
    {
        dac_param_values[i] = (i < n) ? dac1->get_param_default(i) : 0;
    }
    if (n > 0 && f_open(&f, dac_params_file_name().c_str(), FA_READ | FA_OPEN_EXISTING) == FR_OK)
    {
        for (int i = 0; i < n && i < DAC_PARAM_MAX; i++)
        {
            char line[32] = {0};
            if (!f_gets(line, sizeof(line), &f))
            {
                break;
            }
            dac_param_values[i] = safe_int(line, dac1->get_param_default(i), dac1->get_param_min(i), dac1->get_param_max(i));
        }
        f_close(&f);
    }
}

void write_digital_filter()
{
    FIL f;
    UINT bw;
    if (dac1->get_digital_filter_num() > 0)
    {
        if (f_open(&f, (pmp_path + "/" + dac1->get_digital_filter_text_name()).c_str(), FA_WRITE | FA_CREATE_ALWAYS) == FR_OK)
        {
            string v = to_string(digital_filter);
            f_write(&f, v.c_str(), v.size(), &bw);
            f_close(&f);
        }
    }
    int n = dac1->get_param_num();
    if (n > 0 && f_open(&f, dac_params_file_name().c_str(), FA_WRITE | FA_CREATE_ALWAYS) == FR_OK)
    {
        for (int i = 0; i < n && i < DAC_PARAM_MAX; i++)
        {
            string v = to_string(dac_param_values[i]) + "\n";
            f_write(&f, v.c_str(), v.size(), &bw);
        }
        f_close(&f);
    }
}

// apply the stored filter / parameters to the DAC
void apply_dac_settings()
{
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
// Track navigation (core0). The shared track state (musics, music_path,
// music_select, pico_tag1, jpeg_file_name) is only changed under track_mutex
// because core1 reads it while drawing.
// ---------------------------------------------------------------------------

static bool is_audio_name(const string &name)
{
    return ends_with(name, ".flac") || ends_with(name, ".wav") || ends_with(name, ".mp3") ||
           ends_with(name, ".aac") || ends_with(name, ".opus") || is_m4a_name(name);
}

static string path_join(const string &dir, const string &name)
{
    if (dir.empty() || dir == "/")
    {
        return "/" + name;
    }
    return dir + "/" + name;
}

static string path_normalize(const string &p)
{
    string out;
    for (char c : p)
    {
        if (c == '/' && !out.empty() && out.back() == '/')
        {
            continue;
        }
        out.push_back(c);
    }
    if (out.size() > 1 && out.back() == '/')
    {
        out.pop_back();
    }
    if (out.empty())
    {
        out = "/";
    }
    return out;
}

static string path_parent(const string &p)
{
    string n = path_normalize(p);
    size_t pos = n.find_last_of('/');
    if (pos == string::npos || pos == 0)
    {
        return "/";
    }
    return n.substr(0, pos);
}

static string path_last(const string &p)
{
    string n = path_normalize(p);
    size_t pos = n.find_last_of('/');
    return (pos == string::npos) ? n : n.substr(pos + 1);
}

// Tag of the track that will most likely play next, read while the current
// one plays (the ring is full then), so the next track starts without
// waiting for the card (gapless playback).
static pico_tag *prefetch_tag = nullptr;
static string prefetch_name = "";

// load the tag of musics[music_select]; caller holds track_mutex
void load_current_tag()
{
    string music_filename = music_path + "/" + musics[music_select];
    pico_tag *old = pico_tag1;
    if (prefetch_tag && (prefetch_name == music_filename))
    {
        pico_tag1 = prefetch_tag;
        prefetch_tag = nullptr;
        prefetch_name = "";
    }
    else
    {
        pico_tag1 = get_tag_any(music_filename);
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
    player_screen_rotate_num = 1;
    rotate_count = 0xffff - 1;
    play_start = to_ms_since_boot(get_absolute_time());
    load_current_tag();
    recursive_mutex_exit(&track_mutex);

    player_screen_update = true;
    music_decoder_start();
}

// next playable file in `musics` after `current`, optionally wrapping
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
    if (wrap)
    {
        for (int i = 0; i <= current && i < n; i++)
        {
            if (is_audio_name(musics[i]))
            {
                return i;
            }
        }
    }
    return -1;
}

static void playback_finished()
{
    audio_out_flush(); // play the last partial period of the last track
    if (music_playing)
    {
        pause_time = to_ms_since_boot(get_absolute_time());
        status_bar_left_request = 0; // drawn by core1
    }
    music_playing = false;
    pause = false;
    wav_playing = false; // a later "play" restarts through music_decoder_start()
}

// Walk the directory tree (depth first, in name order) from the current
// directory and play the first file found. Uses its own directory list so
// the explorer shown on core1 is not modified underneath it.
void next_music_repeat_all()
{
    // repeat_next is cleared only once the new track is selected: core1
    // waits for it before drawing the player screen
    int next = next_file_index(music_select, false);
    if (next >= 0)
    {
        select_track(next);
        repeat_next = false;
        return;
    }

    getDirectoryList walker;
    walker.path = path_normalize(music_path);
    walker.update();
    int count = 0;

    // bounded: a card without any playable file must not hang the player
    for (int guard = 0; guard < 4096; guard++)
    {
        bool descended = false;
        for (int i = count; i < (int)walker.name_list.size(); i++)
        {
            if (walker.is_dir[i])
            {
                walker.path = path_join(walker.path, walker.name_list[i]);
                walker.update();
                for (int j = 0; j < (int)walker.name_list.size(); j++)
                {
                    if (!walker.is_dir[j])
                    {
                        recursive_mutex_enter_blocking(&track_mutex);
                        music_path = walker.path;
                        musics = walker.name_list;
                        jpeg_file_name = (walker.jpeg_file != "") ? (walker.path + "/" + walker.jpeg_file) : "";
                        recursive_mutex_exit(&track_mutex);
                        select_track(j);
                        repeat_next = false;
                        return;
                    }
                }
                count = 0;
                descended = true;
                break;
            }
        }
        if (descended)
        {
            continue;
        }

        if (walker.path == "/")
        {
            // wrapped around: files in the root directory come next
            for (int j = 0; j < (int)walker.name_list.size(); j++)
            {
                if (!walker.is_dir[j])
                {
                    recursive_mutex_enter_blocking(&track_mutex);
                    music_path = walker.path;
                    musics = walker.name_list;
                    jpeg_file_name = (walker.jpeg_file != "") ? (walker.path + "/" + walker.jpeg_file) : "";
                    recursive_mutex_exit(&track_mutex);
                    select_track(j);
                    repeat_next = false;
                    return;
                }
            }
            count = 0;
            continue;
        }

        string child = path_last(walker.path);
        walker.path = path_parent(walker.path);
        walker.update();
        count = 0;
        for (int i = 0; i < (int)walker.name_list.size(); i++)
        {
            if (walker.name_list[i] == child)
            {
                count = i + 1;
                break;
            }
        }
    }

    printf("repeat all: no playable file found\n");
    playback_finished();
    repeat_next = false;
}

static void prefetch_next_tag()
{
    if ((playing_mode == playing_mode_repeat_1) || musics.empty())
    {
        return;
    }
    recursive_mutex_enter_blocking(&track_mutex);
    int next = next_file_index(music_select, playing_mode == playing_mode_repeat_directory);
    string name = (next >= 0) ? (music_path + "/" + musics[next]) : "";
    recursive_mutex_exit(&track_mutex);
    if ((name == "") || (name == prefetch_name))
    {
        return;
    }
    pico_tag *tag = get_tag_any(name);
    recursive_mutex_enter_blocking(&track_mutex);
    if (prefetch_tag)
    {
        delete prefetch_tag;
    }
    prefetch_tag = tag;
    prefetch_name = name;
    recursive_mutex_exit(&track_mutex);
}

// called on core0 when a track has played to its end
static void handle_track_end()
{
    if (playing_mode == playing_mode_repeat_1)
    {
        play_start = to_ms_since_boot(get_absolute_time());
        music_decoder_start();
    }
    else if (playing_mode == playing_mode_normal)
    {
        int next = next_file_index(music_select, false);
        if (next >= 0)
        {
            select_track(next);
        }
        else
        {
            playback_finished();
        }
    }
    else if (playing_mode == playing_mode_repeat_directory)
    {
        int next = next_file_index(music_select, true);
        if (next >= 0)
        {
            select_track(next);
        }
        else
        {
            playback_finished();
        }
    }
    else if (playing_mode == playing_mode_repeat_all)
    {
        next_music_repeat_all();
    }
}

// One DAC object for the detected chip. When a second chip of the same type
// was found and it can output a single channel, both are driven as dual
// mono (first = left, second = right).
static dac *create_one_dac(uint8_t type)
{
    switch (type)
    {
    case dac_pcm1795:
        return new pcm1795();
    case dac_ak449x:
        return new ak449x();
    case dac_bd34352:
        return new bd34352();
    case dac_es9038q2m:
        return new es9038q2m();
    case dac_es9039q2m:
        return new es9039(es9039::es9039q2m_variant);
    case dac_es9039spro:
        return new es9039(es9039::es9039spro_variant);
    case dac_ak4191:
        return new ak4191(mclk_44_1k);
    default:
        return new general_i2s();
    }
}

static dac *create_dac(uint8_t type, uint8_t address)
{
    dac *first = create_one_dac(type);
    first->set_dac_address(address);
    if ((i2c_dac_second_address != 0) && first->can_mono())
    {
        dac *second = create_one_dac(type);
        second->set_dac_address(i2c_dac_second_address);
        dac_data_string[2] += " x2";
        dac_data_string[3] = "          Dual Mono";
        return new dac_dual(first, second);
    }
    return first;
}

// System clock. 200 MHz is within the RP2040's supported range at 1.15 V
// and gives the decoders (FLAC 192 kHz / 24 bit) enough headroom.
// The I2S bus is clocked externally, so this does not change any audio clock.
#ifndef SYS_CLOCK_KHZ
#define SYS_CLOCK_KHZ 200000
#endif

static void setup_system_clock()
{
#if SYS_CLOCK_KHZ > 200000
    vreg_set_voltage(VREG_VOLTAGE_1_20);
    sleep_ms(2);
#elif SYS_CLOCK_KHZ > 133000
    vreg_set_voltage(VREG_VOLTAGE_1_15);
    sleep_ms(2);
#endif
    if (!set_sys_clock_khz(SYS_CLOCK_KHZ, false))
    {
        set_sys_clock_pll(1596 * MHZ, 6, 2); // 133 MHz (original setting)
    }
}

int main()
{
    setup_system_clock();
    recursive_mutex_init(&track_mutex);

#ifdef ModelB
    i2c_inst_t i2c_port1 = get_i2c_port(sda_pin2, scl_pin2);
    setup_i2c(sda_pin2, scl_pin2, i2c_port1);
    uint8_t i2c_dac_clk[3]; // [0] : 0 -> no clock, 1 -> Si5351A, [1] : DAC, [2] : DAC Address

    get_i2c_devices(i2c_port1, i2c_dac_clk, true);

    for (int i = 0; i < 3; i++)
    {
        i2c_dac_clk[i] = 0;
    }

    i2c_inst_t i2c_port2 = get_i2c_port(sda_pin, scl_pin);
    setup_i2c(sda_pin, scl_pin, i2c_port2);

    get_i2c_devices(i2c_port2, i2c_dac_clk, false);

    if (i2c_dac_clk[0] == 1)
    {
        setup_i2c(sda_pin2, scl_pin2, i2c_port1);
        si5351_i2c_port = i2c_port1;
        set_si5351(0);
        external_si5351 = true;
        setup_i2c(sda_pin, scl_pin, i2c_port2);
        si5351_i2c_port = i2c_port2;
    }
    else
    {
        si5351_i2c_port = i2c_port1;
    }

    gpio_init(sw1_pin);
    gpio_set_dir(sw1_pin, GPIO_IN);
    gpio_pull_up(sw1_pin);
#else
    i2c_inst_t i2c_port1 = get_i2c_port(sda_pin, scl_pin);
    setup_i2c(sda_pin, scl_pin, i2c_port1);
    uint8_t i2c_dac_clk[3]; // [0] : 0 -> no clock, 1 -> Si5351A, [1] : DAC, [2] : DAC Address

    si5351_i2c_port = i2c_port1;

#ifdef EXT_CLK
    external_si5351 = true;
    get_i2c_devices(i2c_port1, i2c_dac_clk, false);
#else
    get_i2c_devices(i2c_port1, i2c_dac_clk, true);
#endif
#endif // ModelB
    if (i2c_dac_clk[1] == dac_cs4398)
    {
        dac1 = new cs4398();
        dac1->set_dac_address(i2c_dac_clk[2]);
#ifdef ModelB
        dac1->set_i2c_port(i2c_port2);
#else
        dac1->set_i2c_port(i2c_port1);
#endif
        dac1->setup();
        set_si5351(44100);
    }
    else if ((i2c_dac_clk[1] == dac_DacPlusPro) || (i2c_dac_clk[1] == dac_pcm512x))
    {
        dac1 = new pcm512x();
        dac1->set_dac_address(i2c_dac_clk[2]);
#ifdef ModelB
        dac1->set_i2c_port(i2c_port2);
#else
        dac1->set_i2c_port(i2c_port1);
#endif
        set_si5351(0);
        dac1->setup();
    }
    else
    {
        set_si5351(44100);
        sleep_ms(300);
#ifdef ModelB
        get_i2c_devices(i2c_port2, i2c_dac_clk, false);
#else
#ifdef EXT_CLK
        get_i2c_devices(i2c_port1, i2c_dac_clk, false);
#else
        get_i2c_devices(i2c_port1, i2c_dac_clk, true);
#endif
#endif // ModelB

        dac1 = create_dac(i2c_dac_clk[1], i2c_dac_clk[2]);
#ifdef DAC_FPGA_DeltaSigma
        if (dac1->get_dac() == dac_general_i2s)
        {
            dac_data_string[2] = "         FPGA DeltaSigma";
        }
#endif
#ifdef ModelB
        dac1->set_i2c_port(i2c_port2);
#else
        dac1->set_i2c_port(i2c_port1);
#endif
        dac1->setup();
    }

#ifdef ModelB
    if (!gpio_get(sw1_pin))
    {
        if (dac1->get_dac() == dac_general_i2s)
        {
            dac_data_string[2] = "         FPGA DeltaSigma";
            mclk_44_1k *= 4;
            mclk_48k *= 4;
        }
        else
        {
            softvol = true;
            dac_data_string[2].erase(dac_data_string[2].begin(), dac_data_string[2].begin() + 3);
            dac_data_string[2] += " SoftVol";
        }
    }
#endif

    board_init();
    tusb_init();
    usb_serial_init();

    gpio_set_function(TFT_BL, GPIO_FUNC_PWM);
    uint slice_num = pwm_gpio_to_slice_num(TFT_BL);

    pwm_config config = pwm_get_default_config();
    pwm_config_set_wrap(&config, 100);
    pwm_init(slice_num, &config, true);
    pwm_set_gpio_level(TFT_BL, 0);

    // sleep_ms(2000);
    // printf("Pico Pi DAP Zero\n");

    // buttons as inputs only; the key interrupt is enabled on core1, which
    // handles the keys (keeps button IRQs away from the audio core)
    for (int i = 0; i < 10; i++)
    {
        gpio_init(buttons_pin[i]);
        gpio_set_dir(buttons_pin[i], GPIO_IN);
        gpio_pull_up(buttons_pin[i]);
    }
    sleep_ms(1);

    int status = f_mount(&FatFs, "", 0); /* Give a work area to the default drive */

    if (gpio_get(buttons_pin[sd_init_skip_button1]) && gpio_get(buttons_pin[sd_init_skip_button2]))
    {
        if (!init_sd())
        {
            printf("init_sd error\n");
            sd_status = false;
        }
    }
    change_volume(volume);

    // the stack size argument is in bytes (the old code passed a word count,
    // leaving core1 with 2.5 kB of a 10 kB allocation)
    multicore_launch_core1_with_stack(core1, stack_core1, sizeof(stack_core1));

    while(wait_core1_setup)
    {
    }
    
    // audio decoder source
    source = new AudioFileSourceSD();

    char buff[256];
    strcpy(buff, "/");

    while (1)
    {
        audio_decoder_pre = audio_decoder;
        audio_decoder = true;

        if ((audio_type_pre == wav_file) && wav_playing)
        {
            if (!pause)
            {
                if (!wav_loop())
                {
                    wav_end(); // natural end: keep the queued tail playing
                    handle_track_end();
                }
            }
        }
        else
        {
            if ((decoder) && (decoder->isRunning()))
            {
                if (!pause)
                {
                    if (!decoder->loop())
                    {
                        if (!seeking)
                        {
                            decoder->stop(); // flushes, keeps the queued tail
                            handle_track_end();
                        }
                    }
                }
            }
            else
            {
                if (music_playing)
                {
                    if (!seeking)
                    {
                        if ((playing_mode == playing_mode_repeat_all) && (repeat_next))
                        {
                            next_music_repeat_all();
                            repeat_next = false;
                        }
                        else
                        {
                            music_decoder_start();
                            if ((audio_type_pre != wav_file) && !(decoder && decoder->isRunning()))
                            {
                                // could not start (missing / broken file): do not retry forever
                                printf("decoder did not start\n");
                                playback_finished();
                            }
                        }
                    }
                    else
                    {
                        audio_decoder = false;
                    }
                }
            }
        }

        if (let_music_stop)
        {
            printf("stop\n");
            if (audio_type_pre == wav_file)
            {
                wav_stop();
            }
            else if (decoder)
            {
                decoder->stop();
            }
            audio_discard();
            pause = false;
            let_music_stop = false;
            music_playing = false;
            wav_playing = false;
        }

        if (seek)
        {
            printf("seek audio\n");
            seek_audio();
            seek = false;
        }

        if (!audio_decoder_pre)
        {
            seek_audio();
        }

        // read the next tag while the ring is well filled
        static uint32_t prefetch_check_ms = 0;
        if (music_playing && !pause &&
            (audio_out_buffered_frames() >= (AUDIO_OUT_RING_FRAMES * 3) / 4) &&
            ((to_ms_since_boot(get_absolute_time()) - prefetch_check_ms) > 500))
        {
            prefetch_check_ms = to_ms_since_boot(get_absolute_time());
            prefetch_next_tag();
        }

        if (get_dir_name_list)
        {
            printf("get_directory_name_list\n");
            get_directory_list->get_dir_name_list();
            get_dir_name_list = false;
        }

        if (get_is_dir)
        {
            printf("get_directory_list\n");
            get_directory_list->get_is_dir();
            get_is_dir = false;
        }

        if (file_update)
        {
            printf("file_update\n");
            get_directory_list->update();
            file_update = false;
        }

        if (pico_tag_wait)
        {
            recursive_mutex_enter_blocking(&track_mutex);
            load_current_tag();
            recursive_mutex_exit(&track_mutex);
            pico_tag_wait = false;
        }

        if (usb_dac_mode)
        {
            printf("USB-DAC mode\n");
            if (decoder)
            {
                delete decoder;
                decoder = NULL;
            }

            if (audio_type_pre == wav_file)
            {
                wav_end();
            }
            audio_out_stop();
            uac2_main();
        }

        if (digital_filter_read)
        {
            read_digital_filter();
            digital_filter_read = false;
        }

        if (digital_filter_write)
        {
            write_digital_filter();
            digital_filter_write = false;
        }

        if (volume != volume_pre)
        {
            change_volume(volume);
            volume_pre = volume;
        }

        music_playing_pre = music_playing;
    }

    return 0;
}