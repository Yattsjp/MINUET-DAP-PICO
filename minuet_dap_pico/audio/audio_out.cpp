// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Bunaudio (bunashimezy)
/*
 * audio_out : I2S output engine for Pico Pi DAP Zero
 * See audio_out.h for the design notes.
 */
#pragma GCC optimize("O2")

#include "audio_out.h"

#include <string.h>
#include <math.h>

#include "pico/stdlib.h"
#include "hardware/dma.h"
#include "hardware/irq.h"
#include "hardware/pio.h"
#include "hardware/sync.h"

#include "audio_i2s_slave.pio.h"
#include "upsampler.h"
#include "eq.h"
#include "fx.h"

#ifndef PICO_AUDIO_I2S_DATA_PIN
#define PICO_AUDIO_I2S_DATA_PIN 18
#endif
#ifndef PICO_AUDIO_I2S_CLOCK_PIN_BASE
#define PICO_AUDIO_I2S_CLOCK_PIN_BASE 19
#endif

#define P AUDIO_OUT_PERIOD_FRAMES
#define N AUDIO_OUT_PERIODS
#define RING AUDIO_OUT_RING_FRAMES

// DMA channels used (without claiming) by pico_sdio
#define SD_DMA_CHANNEL_MASK ((1u << 8) | (1u << 9) | (1u << 10) | (1u << 11))

static PIO const pio = pio0;
static uint sm;
static uint pio_offset;
static uint dma_ch[2];
static bool initialised = false;

static uint32_t ring[RING * 2] __attribute__((aligned(8)));
static uint32_t silence[P * 2] __attribute__((aligned(8)));

// writer side (core0, thread context)
static uint32_t wr_index;              // frame index in ring
static uint32_t wr_partial;            // frames in the current (incomplete) period
static volatile uint32_t wr_periods;   // completed periods, total

// DMA side (IRQ context)
static volatile uint32_t assigned_periods; // real periods handed to the DMA
static volatile uint32_t released_periods; // real periods that finished playing
static volatile bool ch_real[2];
static volatile bool started;              // prefill reached
static volatile bool running;
static volatile uint32_t underruns;
static uint32_t prefill;

// gain, Q30 (1 << 30 == unity)
static volatile int32_t gain_q30 = 1 << 30;
static volatile bool gain_unity = true;
static float gain_linear = 1.0f;

static inline const uint32_t *next_source(bool *real)
{
    if (started && (int32_t)(wr_periods - assigned_periods) > 0)
    {
        const uint32_t *src = &ring[(assigned_periods % N) * P * 2];
        assigned_periods = assigned_periods + 1;
        *real = true;
        return src;
    }
    if (started)
    {
        underruns = underruns + 1;
    }
    *real = false;
    return silence;
}

static void __isr __time_critical_func(audio_out_dma_irq)(void)
{
    for (int i = 0; i < 2; i++)
    {
        uint ch = dma_ch[i];
        if (dma_irqn_get_channel_status(1, ch))
        {
            dma_irqn_acknowledge_channel(1, ch);
            if (ch_real[i])
            {
                released_periods = released_periods + 1;
            }
            bool real;
            const uint32_t *src = next_source(&real);
            ch_real[i] = real;
            dma_channel_set_read_addr(ch, src, false);
        }
    }
}

void audio_out_init(void)
{
    if (initialised)
    {
        return;
    }
    initialised = true;

    memset(silence, 0, sizeof(silence));
    memset(ring, 0, sizeof(ring));

    // keep the channels used by the SD card driver away from other users
    for (uint c = 8; c <= 11; c++)
    {
        if (!dma_channel_is_claimed(c))
        {
            dma_channel_claim(c);
        }
    }

    pio_gpio_init(pio, PICO_AUDIO_I2S_CLOCK_PIN_BASE);
    pio_gpio_init(pio, PICO_AUDIO_I2S_CLOCK_PIN_BASE + 1);
    pio_gpio_init(pio, PICO_AUDIO_I2S_DATA_PIN);
    gpio_set_dir(PICO_AUDIO_I2S_CLOCK_PIN_BASE, GPIO_IN);
    gpio_set_dir(PICO_AUDIO_I2S_CLOCK_PIN_BASE + 1, GPIO_IN);

    sm = pio_claim_unused_sm(pio, true);
    pio_offset = pio_add_program(pio, &audio_i2s_slave_program);

    dma_ch[0] = dma_claim_unused_channel(true);
    dma_ch[1] = dma_claim_unused_channel(true);

    for (int i = 0; i < 2; i++)
    {
        dma_channel_config c = dma_channel_get_default_config(dma_ch[i]);
        channel_config_set_transfer_data_size(&c, DMA_SIZE_32);
        channel_config_set_read_increment(&c, true);
        channel_config_set_write_increment(&c, false);
        channel_config_set_dreq(&c, pio_get_dreq(pio, sm, true));
        channel_config_set_chain_to(&c, dma_ch[i ^ 1]);
        dma_channel_configure(dma_ch[i], &c, &pio->txf[sm], silence, P * 2, false);
        dma_irqn_set_channel_enabled(1, dma_ch[i], true);
    }

    irq_add_shared_handler(DMA_IRQ_1, audio_out_dma_irq, PICO_SHARED_IRQ_HANDLER_HIGHEST_ORDER_PRIORITY);
    irq_set_priority(DMA_IRQ_1, 0x40); // above USB / timers
    irq_set_enabled(DMA_IRQ_1, true);
}

static void reset_counters(void)
{
    wr_index = 0;
    wr_partial = 0;
    wr_periods = 0;
    assigned_periods = 0;
    released_periods = 0;
    started = false;
}

void audio_out_stop(void)
{
    fx_reset();
    eq_reset(); // the next audio starts from silence
    if (!initialised)
    {
        return;
    }
    uint32_t save = save_and_disable_interrupts();
    running = false;
    // break the chain first so the abort cannot re-trigger the other channel
    for (int i = 0; i < 2; i++)
    {
        dma_channel_config c = dma_get_channel_config(dma_ch[i]);
        channel_config_set_chain_to(&c, dma_ch[i]);
        dma_channel_set_config(dma_ch[i], &c, false);
    }
    dma_channel_abort(dma_ch[0]);
    dma_channel_abort(dma_ch[1]);
    for (int i = 0; i < 2; i++)
    {
        dma_irqn_acknowledge_channel(1, dma_ch[i]);
        dma_channel_config c = dma_get_channel_config(dma_ch[i]);
        channel_config_set_chain_to(&c, dma_ch[i ^ 1]);
        dma_channel_set_config(dma_ch[i], &c, false);
        ch_real[i] = false;
    }
    pio_sm_set_enabled(pio, sm, false);
    pio_sm_clear_fifos(pio, sm);
    pio_sm_restart(pio, sm);
    reset_counters();
    restore_interrupts(save);
    pio_sm_set_pins(pio, sm, 0);
    ups_reset(); // the next audio starts from silence
}

void audio_out_start(uint32_t prefill_frames)
{
    audio_out_init();
    if (running)
    {
        audio_out_stop();
    }

    if (prefill_frames > RING - 2 * P)
    {
        prefill_frames = RING - 2 * P;
    }
    prefill = prefill_frames;
    underruns = 0;

    audio_i2s_slave_program_init(pio, sm, pio_offset, PICO_AUDIO_I2S_DATA_PIN, PICO_AUDIO_I2S_CLOCK_PIN_BASE);

    uint32_t save = save_and_disable_interrupts();
    reset_counters();
    ch_real[0] = false;
    ch_real[1] = false;
    dma_channel_set_read_addr(dma_ch[1], silence, false);
    dma_channel_set_read_addr(dma_ch[0], silence, false);
    dma_channel_set_trans_count(dma_ch[0], P * 2, false);
    dma_channel_set_trans_count(dma_ch[1], P * 2, false);
    running = true;
    restore_interrupts(save);

    dma_channel_start(dma_ch[0]);
    pio_sm_set_enabled(pio, sm, true);
}

bool audio_out_running(void)
{
    return running;
}

bool audio_out_started(void)
{
    return running && started;
}

void audio_out_clear(void)
{
    uint32_t save = save_and_disable_interrupts();
    // everything that is not already owned by the DMA is dropped
    started = false;
    uint32_t in_flight = assigned_periods - released_periods;
    // The DMA still plays the periods it owns, then silence. The last of them
    // (normally waiting behind the one playing) is faded to zero, so the
    // music does not stop with a step (a click on skip / stop / seek).
    if (in_flight > 0)
    {
        int32_t *p = (int32_t *)&ring[((assigned_periods - 1) % N) * P * 2];
        for (uint32_t i = 0; i < P; i++)
        {
            int32_t w = (int32_t)(P - 1 - i); // P-1 .. 0
            p[i * 2] = (int32_t)(((int64_t)p[i * 2] * w) / (int32_t)P);
            p[i * 2 + 1] = (int32_t)(((int64_t)p[i * 2 + 1] * w) / (int32_t)P);
        }
    }
    // restart the ring right after the periods the DMA still owns
    uint32_t base = assigned_periods;
    wr_periods = base;
    wr_partial = 0;
    wr_index = (base % N) * P;
    (void)in_flight;
    restore_interrupts(save);
}

void audio_out_flush(void)
{
    if (wr_partial != 0)
    {
        uint32_t n = P - wr_partial;
        memset(&ring[wr_index * 2], 0, n * 8);
        wr_index += n;
        if (wr_index >= RING)
        {
            wr_index = 0;
        }
        wr_partial = 0;
        __dmb();
        wr_periods = wr_periods + 1;
    }
    started = true;
}

uint32_t audio_out_buffered_frames(void)
{
    return (wr_periods - released_periods) * P + wr_partial;
}

// frames of the ring that are free (output rate)
static inline uint32_t ring_free(void)
{
    uint32_t used = audio_out_buffered_frames();
    return (used >= RING) ? 0 : (RING - used);
}

// in frames of the written audio (before upsampling)
uint32_t audio_out_free_frames(void)
{
    return ring_free() / (uint32_t)ups_factor();
}

void audio_out_set_upsampling(int factor, int filter)
{
    if ((factor != ups_factor()) || (filter != ups_filter()))
    {
        ups_configure(factor, filter);
    }
}

int audio_out_upsampling_factor(void)
{
    return ups_factor();
}

static volatile uint32_t src_rate = 0; // rate of the written audio

void audio_out_set_source_rate(uint32_t rate)
{
    src_rate = rate;
}

uint32_t audio_out_source_rate(void)
{
    return src_rate;
}

// the samples go through the equalizer and/or the upsampler
static inline bool dsp_on(void)
{
    return (ups_factor() > 1) || eq_active(src_rate) || fx_active(src_rate);
}

static volatile uint32_t ups_busy = 0;

uint32_t audio_out_upsampler_busy_us(void)
{
    return ups_busy;
}

uint32_t audio_out_underruns(void)
{
    return underruns;
}

static void update_gain(void)
{
    float g = gain_linear;
    if (g >= 0.99999f)
    {
        gain_q30 = 1 << 30;
        gain_unity = true;
    }
    else
    {
        if (g < 0.0f)
        {
            g = 0.0f;
        }
        gain_q30 = (int32_t)(g * (float)(1 << 30) + 0.5f);
        gain_unity = false;
    }
}

void audio_out_set_gain(float gain)
{
    gain_linear = gain;
    update_gain();
}

void audio_out_set_volume_step(uint8_t vol)
{
    if (vol == 0)
    {
        audio_out_set_gain(0.0f);
    }
    else if (vol >= 100)
    {
        audio_out_set_gain(1.0f);
    }
    else
    {
        audio_out_set_gain(powf(10.0f, ((float)vol - 100.0f) / 20.0f));
    }
}

// ---------------------------------------------------------------------------
// writers
// ---------------------------------------------------------------------------

static inline int32_t apply_gain(int32_t s, int32_t g)
{
    return (int32_t)(((int64_t)s * (int64_t)g) >> 30);
}

// Returns how many frames can be written contiguously, and the destination
static inline uint32_t chunk_limit(uint32_t want)
{
    uint32_t free = ring_free();
    uint32_t n = want;
    if (n > free)
    {
        n = free;
    }
    uint32_t to_period_end = P - wr_partial;
    if (n > to_period_end)
    {
        n = to_period_end;
    }
    return n;
}

static inline void commit(uint32_t n)
{
    wr_index += n;
    wr_partial += n;
    if (wr_partial >= P)
    {
        wr_partial = 0;
        if (wr_index >= RING)
        {
            wr_index = 0;
        }
        __dmb();
        wr_periods = wr_periods + 1;
        if (!started && ((wr_periods - released_periods) * P >= prefill))
        {
            started = true;
        }
    }
}

// copy frames that are already in bus format into the ring
static void ring_put(const int32_t *lr, uint32_t frames)
{
    uint32_t done = 0;
    while (done < frames)
    {
        uint32_t n = chunk_limit(frames - done);
        if (n == 0)
        {
            break; // cannot happen: the caller checked the space
        }
        memcpy(&ring[wr_index * 2], lr + done * 2, n * 8);
        commit(n);
        done += n;
    }
}

// Processed write (equalizer and/or upsampling): get(i, &l, &r) gives frame
// i as 32-bit MSB aligned samples. The effects (fx.h) come first: they work
// with the level of the recording. Then the volume, before the filters (a
// lower volume leaves room for their overshoot). The equalizer works on 27-bit
// samples (24 bits + 3 below), the upsampler on 24-bit ones; what goes over
// full scale is clipped there.
#define DSP_BLOCK 32
static int32_t dsp_buf[DSP_BLOCK * 2];
static int32_t ups_out[DSP_BLOCK * 4 * 2];

static inline int32_t sat27(int32_t v)
{
    return v > (1 << 26) - 1 ? (1 << 26) - 1 : (v < -(1 << 26) ? -(1 << 26) : v);
}

template <class Get> static uint32_t write_processed(uint32_t frames, Get get)
{
    const uint32_t f = (uint32_t)ups_factor();
    const uint32_t rate = src_rate;
    const bool fx = fx_active(rate);
    const bool eq = eq_active(rate) || fx;
    uint32_t done = 0;
    uint32_t t0 = time_us_32();
    while (done < frames)
    {
        uint32_t n = ring_free() / f;
        if (n > DSP_BLOCK)
        {
            n = DSP_BLOCK;
        }
        if (n > frames - done)
        {
            n = frames - done;
        }
        if (n == 0)
        {
            break;
        }
        bool unity = gain_unity;
        int32_t g = gain_q30;
        const int sh = eq ? 5 : 8; // to 27 or 24 bits
        for (uint32_t i = 0; i < n; i++)
        {
            int32_t l, r;
            get(done + i, l, r);
            if (!unity && !fx)
            {
                l = apply_gain(l, g);
                r = apply_gain(r, g);
            }
            dsp_buf[i * 2] = l >> sh;
            dsp_buf[i * 2 + 1] = r >> sh;
        }
        if (fx)
        {
            fx_process(dsp_buf, n, rate);
            for (uint32_t i = 0; !unity && (i < n * 2); i++)
            {
                dsp_buf[i] = apply_gain((int32_t)((uint32_t)sat27(dsp_buf[i]) << 5), g) >> 5;
            }
        }
        if (eq)
        {
            eq_process(dsp_buf, n, rate);
            const int out_sh = (f > 1) ? -3 : 5;
            for (uint32_t i = 0; i < n * 2; i++)
            {
                int32_t v = sat27(dsp_buf[i]);
                dsp_buf[i] = (out_sh > 0) ? (int32_t)((uint32_t)v << 5) : (v >> 3);
            }
        }
        if (f > 1)
        {
            ups_process(dsp_buf, n, ups_out);
            ring_put(ups_out, n * f);
        }
        else
        {
            ring_put(dsp_buf, n);
        }
        done += n;
    }
    ups_busy = ups_busy + (time_us_32() - t0);
    return done;
}

uint32_t __time_critical_func(audio_out_write_s32)(const int32_t *lr, uint32_t frames)
{
    if (dsp_on())
    {
        return write_processed(frames, [lr](uint32_t i, int32_t &l, int32_t &r) {
            l = lr[i * 2];
            r = lr[i * 2 + 1];
        });
    }
    uint32_t done = 0;
    while (done < frames)
    {
        uint32_t n = chunk_limit(frames - done);
        if (n == 0)
        {
            break;
        }
        int32_t *dst = (int32_t *)&ring[wr_index * 2];
        const int32_t *src = lr + done * 2;
        if (gain_unity)
        {
            memcpy(dst, src, n * 8);
        }
        else
        {
            int32_t g = gain_q30;
            for (uint32_t i = 0; i < n * 2; i++)
            {
                dst[i] = apply_gain(src[i], g);
            }
        }
        commit(n);
        done += n;
    }
    return done;
}

uint32_t __time_critical_func(audio_out_write_s16)(const int16_t *src, uint32_t frames, uint32_t channels)
{
    if (dsp_on())
    {
        return write_processed(frames, [src, channels](uint32_t i, int32_t &l, int32_t &r) {
            const int16_t *s = src + i * channels;
            l = ((int32_t)s[0]) << 16;
            r = (channels == 2) ? (((int32_t)s[1]) << 16) : l;
        });
    }
    uint32_t done = 0;
    while (done < frames)
    {
        uint32_t n = chunk_limit(frames - done);
        if (n == 0)
        {
            break;
        }
        int32_t *dst = (int32_t *)&ring[wr_index * 2];
        const int16_t *s = src + done * channels;
        bool unity = gain_unity;
        int32_t g = gain_q30;
        for (uint32_t i = 0; i < n; i++)
        {
            int32_t l = ((int32_t)s[0]) << 16;
            int32_t r = (channels == 2) ? (((int32_t)s[1]) << 16) : l;
            s += channels;
            if (!unity)
            {
                l = apply_gain(l, g);
                r = apply_gain(r, g);
            }
            dst[0] = l;
            dst[1] = r;
            dst += 2;
        }
        commit(n);
        done += n;
    }
    return done;
}

uint32_t __time_critical_func(audio_out_write_s24le)(const uint8_t *src, uint32_t frames, uint32_t channels)
{
    if (dsp_on())
    {
        return write_processed(frames, [src, channels](uint32_t i, int32_t &l, int32_t &r) {
            const uint8_t *s = src + i * channels * 3;
            l = (int32_t)(((uint32_t)s[0] << 8) | ((uint32_t)s[1] << 16) | ((uint32_t)s[2] << 24));
            r = (channels == 2) ? (int32_t)(((uint32_t)s[3] << 8) | ((uint32_t)s[4] << 16) | ((uint32_t)s[5] << 24)) : l;
        });
    }
    uint32_t done = 0;
    while (done < frames)
    {
        uint32_t n = chunk_limit(frames - done);
        if (n == 0)
        {
            break;
        }
        int32_t *dst = (int32_t *)&ring[wr_index * 2];
        const uint8_t *s = src + done * channels * 3;
        bool unity = gain_unity;
        int32_t g = gain_q30;
        for (uint32_t i = 0; i < n; i++)
        {
            int32_t l = (int32_t)(((uint32_t)s[0] << 8) | ((uint32_t)s[1] << 16) | ((uint32_t)s[2] << 24));
            int32_t r = l;
            if (channels == 2)
            {
                r = (int32_t)(((uint32_t)s[3] << 8) | ((uint32_t)s[4] << 16) | ((uint32_t)s[5] << 24));
            }
            s += channels * 3;
            if (!unity)
            {
                l = apply_gain(l, g);
                r = apply_gain(r, g);
            }
            dst[0] = l;
            dst[1] = r;
            dst += 2;
        }
        commit(n);
        done += n;
    }
    return done;
}

uint32_t __time_critical_func(audio_out_write_planar)(const int32_t *left, const int32_t *right, uint32_t frames, uint32_t bits)
{
    uint32_t shift = (bits >= 32) ? 0 : (32 - bits);
    if (dsp_on())
    {
        return write_processed(frames, [left, right, shift](uint32_t i, int32_t &l, int32_t &r) {
            l = (int32_t)((uint32_t)left[i] << shift);
            r = (int32_t)((uint32_t)right[i] << shift);
        });
    }
    uint32_t done = 0;
    while (done < frames)
    {
        uint32_t n = chunk_limit(frames - done);
        if (n == 0)
        {
            break;
        }
        int32_t *dst = (int32_t *)&ring[wr_index * 2];
        const int32_t *l_src = left + done;
        const int32_t *r_src = right + done;
        bool unity = gain_unity;
        int32_t g = gain_q30;
        if (unity)
        {
            for (uint32_t i = 0; i < n; i++)
            {
                dst[0] = (int32_t)((uint32_t)l_src[i] << shift);
                dst[1] = (int32_t)((uint32_t)r_src[i] << shift);
                dst += 2;
            }
        }
        else
        {
            for (uint32_t i = 0; i < n; i++)
            {
                dst[0] = apply_gain((int32_t)((uint32_t)l_src[i] << shift), g);
                dst[1] = apply_gain((int32_t)((uint32_t)r_src[i] << shift), g);
                dst += 2;
            }
        }
        commit(n);
        done += n;
    }
    return done;
}

// Mono copy of the audio that is about to be played, for the spectrum
// display (core1). Starts at the period the DMA has queued and reads only
// periods that are written and not yet played, so the writer cannot
// overwrite them while they are copied. `step` frames are averaged into one
// sample (decimation for high sample rates).
uint32_t audio_out_peek_mono(int16_t *dst, uint32_t n, uint32_t step, uint32_t *ms_l, uint32_t *ms_r, uint32_t *pk_l, uint32_t *pk_r,
                             int16_t *side, uint32_t comp_q16)
{
    if (!initialised || step == 0)
    {
        return 0;
    }
    uint32_t save = save_and_disable_interrupts();
    uint32_t a = assigned_periods;
    uint32_t w = wr_periods;
    bool ok = running && started && (a > 0);
    restore_interrupts(save);
    if (!ok)
    {
        return 0;
    }
    uint32_t start_p = a - 1;
    if ((int32_t)(w - start_p) <= 0 || (w - start_p) * P < n * step)
    {
        return 0;
    }
    uint32_t idx = (start_p % N) * P;
    uint64_t sl = 0, sr = 0;
    int32_t ml = 0, mr = 0;
    for (uint32_t i = 0; i < n; i++)
    {
        int32_t acc = 0, acc_s = 0;
        for (uint32_t k = 0; k < step; k++)
        {
            // 24 bits of the sample, times comp_q16 / 65536, to 16 bits
            int32_t l = (int32_t)(((int64_t)(((int32_t)ring[idx * 2]) >> 8) * comp_q16) >> 24);
            int32_t r = (int32_t)(((int64_t)(((int32_t)ring[idx * 2 + 1]) >> 8) * comp_q16) >> 24);
            l = l > 32767 ? 32767 : (l < -32768 ? -32768 : l);
            r = r > 32767 ? 32767 : (r < -32768 ? -32768 : r);
            sl += (uint32_t)(l * l);
            sr += (uint32_t)(r * r);
            int32_t al = l < 0 ? -l : l, ar = r < 0 ? -r : r;
            ml = al > ml ? al : ml;
            mr = ar > mr ? ar : mr;
            acc += (l >> 1) + (r >> 1);
            acc_s += (l >> 1) - (r >> 1);
            idx++;
            if (idx >= RING)
            {
                idx = 0;
            }
        }
        dst[i] = (int16_t)(acc / (int32_t)step);
        if (side)
        {
            side[i] = (int16_t)(acc_s / (int32_t)step);
        }
    }
    if (ms_l)
    {
        *ms_l = (uint32_t)(sl / (n * step));
    }
    if (ms_r)
    {
        *ms_r = (uint32_t)(sr / (n * step));
    }
    if (pk_l)
    {
        *pk_l = (uint32_t)ml;
    }
    if (pk_r)
    {
        *pk_r = (uint32_t)mr;
    }
    return n;
}

float audio_out_get_gain(void)
{
    return gain_linear;
}
