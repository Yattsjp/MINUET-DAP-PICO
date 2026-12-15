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

// USB-DAC streaming on top of the audio_out engine.
//
// - USB packets are converted straight into the output ring (no
//   intermediate DMA buffers, no reset of the DMA block)
// - the asynchronous feedback is derived from the exact number of frames
//   buffered, filtered, and sent as a small correction around the nominal
//   rate (the old code used 1 second steps of 1/10 ring)
// - volume set on the player (keys) is applied; host volume stays fixed
//   (the feature unit exposes no controls, so the stream is bit perfect at
//   volume 100)

#pragma GCC optimize("O2")

#include "pico_uac2_program.h"
#include "bsp/board.h"
#include <cstdio>
#include "audio_out.h"
#include "si5351.h"
#include "PicoPiDAPZero.h"

volatile uint8_t spk_buf_cnt = 0;
volatile bool uac_runnnig = false;
volatile uint32_t spk_recieved_buf_size[spk_buf_size];
volatile int feedback = 0x300000;

volatile int bit_uac2 = 0;
volatile int freq_uac2 = 0;

// target fill level of the ring while streaming
#define UAC_TARGET_FRAMES (AUDIO_OUT_RING_FRAMES / 2)

static volatile bool stream_active = false;   // data is arriving
static volatile bool clocks_pending = false;  // clocks must be (re)configured
static uint32_t nominal_fb = 0;               // 16.16 samples per 1 ms frame
static int32_t level_filtered = 0;            // buffered frames, 8.8 fixed point
static uint32_t last_fb_ms = 0;
static volatile uint32_t dropped_frames = 0;

extern void change_volume(uint8_t vol);

void pico_uac2_init()
{
    audio_out_init();
    change_volume(volume);
}

static void set_clocks(int sample_rate)
{
    if (dac1->get_dac() == dac_pcm512x)
    {
#ifdef ModelB
        i2c_inst_t i2c_port1 = get_i2c_port(sda_pin2, scl_pin2);
        setup_i2c(sda_pin2, scl_pin2, i2c_port1);
#endif
        si5351_set_clock(si5351_i2c_port, 0x60, 0, 0, 0);
#ifdef ModelB
        i2c_inst_t i2c_port2 = get_i2c_port(sda_pin, scl_pin);
        setup_i2c(sda_pin, scl_pin, i2c_port2);
#endif
    }
    else if (external_si5351)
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
        else if (sample_rate % 48000 == 0)
        {
            si5351_set_clock(si5351_i2c_port, 0x60, -mclk_48k, -sample_rate * 64, sample_rate);
        }
        else
        {
            si5351_set_clock(si5351_i2c_port, 0x60, -mclk_44_1k, -sample_rate * 64, sample_rate);
        }
#ifdef ModelB
        i2c_inst_t i2c_port2 = get_i2c_port(sda_pin, scl_pin);
        setup_i2c(sda_pin, scl_pin, i2c_port2);
#endif
    }
    dac1->set_bit_freq(32, sample_rate);
}

void stop_i2s()
{
    stream_active = false;
    if (uac_runnnig)
    {
        audio_out_stop();
        uac_runnnig = false;
    }
    bit_uac2 = 0;
    freq_uac2 = 0;
}

void bit_sample_rate_changed(int bit, int sample_rate)
{
    bit_uac2 = bit;
    freq_uac2 = sample_rate;
    if (uac_runnnig)
    {
        audio_out_stop();
        uac_runnnig = false;
    }
    stream_active = false;
    clocks_pending = true;
    nominal_fb = (uint32_t)(((uint64_t)sample_rate << 16) / 1000);
    feedback = nominal_fb;
    level_filtered = UAC_TARGET_FRAMES << 8;
    if (nominal_fb)
    {
        tud_audio_fb_set(nominal_fb);
    }
    printf("uac2: %d bit / %d Hz\n", bit, sample_rate);
}

// called from tud_audio_rx_done_pre_read_cb with the packet in spk_buf
void got_audio_buffer(int bytes_received)
{
    stream_active = true;
    if (!uac_runnnig)
    {
        return; // clocks are being set up in audio_task_pico()
    }

    uint32_t frames;
    uint32_t written;
    const void *src = &spk_buf[spk_buf_cnt][0];
    if (bit_uac2 == 24)
    {
        frames = bytes_received / 6;
        written = audio_out_write_s24le((const uint8_t *)src, frames, 2);
    }
    else
    {
        frames = bytes_received / 4;
        written = audio_out_write_s16((const int16_t *)src, frames, 2);
    }
    if (written < frames)
    {
        dropped_frames += frames - written;
    }

    spk_buf_cnt++;
    spk_buf_cnt %= spk_buf_size;
}

void audio_task_pico(int resolution, int sample_rate)
{
    (void)resolution;

    if (clocks_pending && stream_active && (sample_rate > 0))
    {
        clocks_pending = false;
        audio_out_stop();
        set_clocks(sample_rate);
        sleep_ms(20); // let the clocks settle
        audio_out_start(UAC_TARGET_FRAMES);
        uac_runnnig = true;
        level_filtered = UAC_TARGET_FRAMES << 8;
        last_fb_ms = board_millis();
    }

    if (!uac_runnnig || nominal_fb == 0)
    {
        return;
    }

    // feedback: proportional to the (filtered) distance from the target
    // level. Correct the whole error in about 2 s, limited to +-0.5 %.
    uint32_t now = board_millis();
    if (now - last_fb_ms >= 4)
    {
        last_fb_ms = now;
        int32_t level = (int32_t)audio_out_buffered_frames() << 8;
        level_filtered += (level - level_filtered) / 16;
        int32_t error = (level_filtered >> 8) - UAC_TARGET_FRAMES;       // frames
        // frames per 2000 ms -> samples per ms in 16.16
        int32_t corr = (int32_t)(((int64_t)error * 65536) / 2000);
        int32_t limit = (int32_t)(nominal_fb / 200);
        if (corr > limit)
        {
            corr = limit;
        }
        else if (corr < -limit)
        {
            corr = -limit;
        }
        uint32_t fb = nominal_fb - corr;
        if ((int32_t)fb != feedback)
        {
            feedback = fb;
            tud_audio_fb_set(fb);
        }
    }

    static uint8_t volume_applied = 255;
    if (volume != volume_applied)
    {
        volume_applied = volume;
        change_volume(volume);
    }
}
