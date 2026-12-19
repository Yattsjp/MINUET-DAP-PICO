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
#include "minuet_dap_pico.h"

// Feedback to the host, a 16.16 value (samples per 1 ms frame). The USB
// spec says 10.14 in 3 bytes at full speed, but the USB Audio 2.0 driver of
// Windows (10 / 11) takes only 16.16 in 4 bytes and stops the stream at once
// otherwise; Linux takes either, macOS only 10.14 in 3 bytes. So 16.16 is
// sent as it is, and for a Mac (System › ハードウェア › USB-DACの相手) TinyUSB
// converts it (tud_audio_feedback_format_correction_cb) and the endpoint
// says 3 bytes (usb_descriptors.cpp).
static volatile uint32_t fb_sent_n = 0;
static void send_feedback(uint32_t fb_16_16)
{
    if (tud_audio_fb_set(fb_16_16))
    {
        fb_sent_n = fb_sent_n + 1;
    }
}

bool usb_feedback_mac()
{
    return hw_settings[hw_usb_host] == 1;
}

bool tud_audio_feedback_format_correction_cb(uint8_t func_id)
{
    (void)func_id;
    return usb_feedback_mac();
}

volatile uint8_t spk_buf_cnt = 0;
volatile bool uac_runnnig = false;
volatile int feedback = 0x300000;

volatile int bit_uac2 = 0;
volatile int freq_uac2 = 0;

// target fill level of the ring while streaming
// fill level the feedback aims at: half of the RP2040 ring (4096 frames) on
// every chip, so the USB latency stays the same with the larger RP2350 ring
#define UAC_TARGET_FRAMES ((AUDIO_OUT_RING_FRAMES / 2) < 4096 ? (AUDIO_OUT_RING_FRAMES / 2) : 4096)

static volatile bool stream_active = false;   // data is arriving
static volatile bool clocks_pending = false;  // clocks must be (re)configured
static uint32_t nominal_fb = 0;               // 16.16 samples per 1 ms frame
static int32_t level_filtered = 0;            // buffered frames, 8.8 fixed point
static uint32_t last_fb_ms = 0;
static volatile uint32_t dropped_frames = 0;
volatile uint32_t uac_packets = 0; // received packets (diagnosis on the USB-DAC screen)

// The feedback value may only be sent while the streaming interface (and so
// its feedback endpoint) is open. send_feedback() with no open feedback
// endpoint queues the value on endpoint 0 and breaks the control transfer
// in progress (this happened on the host's "set sample rate" request).
static volatile bool itf_open = false;
static volatile bool fb_pending = false;

// one line about the stream for the USB-DAC screen (core1)
extern volatile uint16_t uac_ev_open, uac_ev_close, uac_ev_rate, uac_ev_suspend, uac_ev_mount, uac_ev_get;
extern volatile uint8_t uac_ev_alt;
extern volatile uint32_t uac_last_get, uac_loops;
extern volatile uint16_t uac_ev_other;
extern volatile uint32_t uac_open_ms, uac_open_len;
static volatile uint8_t best_state = 0;    // furthest the stream got: 1 data, 2 clocks set, 3 playing

void uac2_diagnosis(char *out, int size)
{
    if (!uac_runnnig)
    {
        // not playing: what the host asked for, and how far the stream got
        // line 1: state, stream opened / closed, rate set, configured,
        //         unhandled requests, loop counter (core0 alive)
        // line 2: packets received, feedback sent, furthest state, how long
        //         the stream stayed open (ms)
        static const char *const best[4] = {"なし", "受信", "準備", "出力"};
        snprintf(out, size, "%s 開%u 閉%u 周%u 接%u 他%u L%lu\n受%lu FB%lu 到達%s 保%lums", !itf_open ? "未" : (!stream_active ? "待" : "準"),
                 uac_ev_open % 100, uac_ev_close % 100, uac_ev_rate % 100, uac_ev_mount % 10, uac_ev_other % 100,
                 (unsigned long)((uac_loops >> 10) % 100), (unsigned long)(uac_packets % 100000),
                 (unsigned long)(fb_sent_n % 10000), best[best_state & 3],
                 (unsigned long)(itf_open ? (to_ms_since_boot(get_absolute_time()) - uac_open_ms) : uac_open_len) % 100000);
        return;
    }
    if (audio_out_started())
    {
        best_state = 3;
    }
    const char *st = !itf_open ? "未接続" : (!stream_active ? "受信待ち" : (!uac_runnnig ? "準備中" : (audio_out_started() ? "出力中" : "バッファ中")));
    snprintf(out, size, "%s 受信%lu 欠落%lu 途切れ%lu", st, (unsigned long)(uac_packets % 100000), (unsigned long)(dropped_frames % 100000),
             (unsigned long)(audio_out_underruns() % 10000));
}

void uac2_streaming_interface(bool open)
{
    itf_open = open;
    if (open)
    {
        fb_pending = true;
    }
}

extern void change_volume(uint8_t vol);

void pico_uac2_init()
{
    audio_out_init();
    change_volume(volume);
}

static void set_clocks(int sample_rate)
{
    dac1->set_bit_freq(32, sample_rate); // before the master clock changes
    set_si5351(sample_rate);             // Si5340 or Si5351A, chosen automatically
}

static volatile int stream_bits = 16; // format of the incoming packets

void stop_i2s()
{
    stream_active = false;
    clocks_pending = true; // e.g. resume without a new SET_INTERFACE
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
    stream_bits = bit;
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
    fb_pending = true; // sent from audio_task_pico(), outside the control request
}

// called from tud_audio_rx_done_pre_read_cb with the packet in spk_buf
void got_audio_buffer(int bytes_received)
{
    uac_packets = uac_packets + 1;
    stream_active = true;
    if (best_state < 1)
    {
        best_state = 1;
    }
    if (!uac_runnnig)
    {
        return; // clocks are being set up in audio_task_pico()
    }

    uint32_t frames;
    uint32_t written;
    const void *src = &spk_buf[spk_buf_cnt][0];
    if (stream_bits == 24)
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

    if (fb_pending && itf_open && (nominal_fb != 0))
    {
        fb_pending = false;
        feedback = nominal_fb;
        send_feedback(nominal_fb);
    }

    if (clocks_pending && stream_active && (sample_rate > 0))
    {
        clocks_pending = false;
        stream_bits = resolution;
        bit_uac2 = resolution;   // shown on the display
        freq_uac2 = sample_rate;
        nominal_fb = (uint32_t)(((uint64_t)sample_rate << 16) / 1000);
        fb_pending = true;
        audio_out_stop();
        audio_out_set_upsampling(1, 0); // never in the USB-DAC mode
        audio_out_set_source_rate(sample_rate); // the equalizer works for this rate
        set_clocks(sample_rate);
        sleep_ms(20); // let the clocks settle
        dac1->after_clock_change();
        audio_out_start(UAC_TARGET_FRAMES);
        uac_runnnig = true;
        if (best_state < 2)
        {
            best_state = 2;
        }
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
        if (((int32_t)fb != feedback) && itf_open)
        {
            feedback = fb;
            send_feedback(fb);
        }
    }

    static uint8_t volume_applied = 255;
    if (volume != volume_applied)
    {
        volume_applied = volume;
        change_volume(volume);
    }
}
