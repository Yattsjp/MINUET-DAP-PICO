// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Bunaudio (bunashimezy)
/*
 * Start-up and main loop of core0 (audio). The user interface runs on core1
 * (minuet_dap_pico_core1.cpp) and asks core0 for work through the volatile
 * request flags declared in minuet_dap_pico.h.
 */
#pragma GCC optimize("O2")

#include "player_internal.h"

#include "pico/multicore.h"
#include "hardware/pwm.h"
#include "hardware/vreg.h"
#include "hardware/clocks.h"

#include "audio_out.h"
#include "flac_decoder.h"
#include "heap_util.h"
#include "i2c_devices.h"
#include "charger.h"
#include "hardware/clocks.h"

// USB names and current (uac2/usb_descriptors.cpp)
extern const char usb_device_name[] = FW_NAME;
extern const char usb_dac_name[] = FW_NAME " USB DAC";
extern const char usb_mic_name[] = FW_NAME " Microphone";
#ifdef MINUET_PPDZ
extern const uint16_t usb_max_power_ma = 100; // as the original firmware
#else
extern const uint16_t usb_max_power_ma = 500; // the charger of the board draws up to that
#endif

// ---------------------------------------------------------------------------
// system clock: 200 MHz at 1.15 V gives the decoders headroom (FLAC 192 kHz /
// 24 bit). The I2S bus is clocked from outside, so no audio clock changes.
// ---------------------------------------------------------------------------
#ifndef SYS_CLOCK_KHZ
#define SYS_CLOCK_KHZ 200000
#endif

static void start_system_clock()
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
        set_sys_clock_pll(1596 * MHZ, 6, 2); // 133 MHz
    }
}

// ---------------------------------------------------------------------------
// I2C devices: clock generator and DAC
// ---------------------------------------------------------------------------
struct FoundDevices
{
    uint8_t clock = 0;     // 1: Si5351A found
    uint8_t dac_type = 0;  // dac_type value of i2c_devices
    uint8_t dac_addr = 0;
};

static FoundDevices scan(i2c_inst_t bus, bool with_clock)
{
    uint8_t r[3] = {0, 0, 0};
    get_i2c_devices(bus, r, with_clock);
    FoundDevices f;
    f.clock = r[0];
    f.dac_type = r[1];
    f.dac_addr = r[2];
    return f;
}

static i2c_inst_t open_bus(uint8_t sda, uint8_t scl)
{
    i2c_inst_t bus = get_i2c_port(sda, scl);
    setup_i2c(sda, scl, bus);
    return bus;
}

// The Model B has its Si5351A on GPIO 24/25. On a Raspberry Pi Pico those
// pins are VBUS sense and the LED: nothing answers there. The MINUET DAP
// PICO board is found by its charge control (PCA9536) as well, so it is
// recognised when its Si5351A is not fitted.
static bool detect_model_b()
{
    i2c_inst_t bus = open_bus(sda_pin2, scl_pin2);
    uint8_t d = 0;
    bool found = i2c_read_timeout_us(&bus, 0x60, &d, 1, false, 2000) == 1;
    if (!found)
    {
        found = charger_probe();
    }
    if (!found)
    {
        i2c_deinit(&bus);
        gpio_init(sda_pin2); // plain inputs again
        gpio_init(scl_pin2);
        gpio_disable_pulls(sda_pin2);
        gpio_disable_pulls(scl_pin2);
    }
    return found;
}

static void start_dac_and_clock()
{
    // ---- board ----
    bool model_b_found = detect_model_b();
#ifdef MINUET_BOARD_FIXED_MODEL_B
    // this board always has the on-board I2C bus (Si5351A, PCA9536)
    (void)model_b_found;
    board_model_b = true;
#else
    board_model_b = (hw_settings[hw_board] == 0) ? model_b_found : (hw_settings[hw_board] == 2);
#endif
    if (board_model_b)
    {
        dac_data_string[1] = "    " FW_NAME " Model B";
    }

    // ---- clock generator and DAC bus ----
    i2c_inst_t bus;
    FoundDevices found;
    bool scan_clock;
    if (board_model_b)
    {
        // on-board Si5351A on its own pins, DAC (and an optional clock board)
        // on the main pins
        i2c_inst_t onboard = open_bus(sda_pin2, scl_pin2);
        // MINUET DAP PICO (Si5351A) board: charge control on this bus
        charger_init();
        if (charger_present)
        {
            dac_data_string[1] = "    MINUET DAP PICO (Si5351A)";
        }
        i2c_scan_onboard = true;
        scan(onboard, true);
        i2c_scan_onboard = false;
        bus = open_bus(sda_pin, scl_pin);
        scan_clock = false;
        found = scan(bus, scan_clock);
        si5351_i2c_port = onboard;
        bool clock_board = (hw_settings[hw_clock] == 0) ? (found.clock == 1) : (hw_settings[hw_clock] == 2);
        if (clock_board)
        {
            // the on-board Si5351A is switched off
            set_si5351(0);
            external_si5351 = true;
            si5351_i2c_port = bus;
        }
    }
    else
    {
        // The Si5351A of the board and one of an external clock board answer
        // on the same address: the external board is a setting.
        bus = open_bus(sda_pin, scl_pin);
        si5351_i2c_port = bus;
        external_si5351 = (hw_settings[hw_clock] == 2);
        scan_clock = !external_si5351;
        found = scan(bus, scan_clock);
    }

    // Si5351A output drive (System screen): standard = 8 mA (the jitter of
    // the Si5351 is specified at this drive only); 2 / 4 / 6 mA for tests
    if (hw_settings[hw_clock_drive] == 0)
    {
        si5351_drive = 3;
    }
    else
    {
        si5351_drive = (uint8_t)(hw_settings[hw_clock_drive] - 1);
    }

    if (found.dac_type == dac_cs4398)
    {
        dac1 = new cs4398();
        dac1->set_dac_address(found.dac_addr);
        dac1->set_i2c_port(bus);
        dac1->setup();
        set_si5351(44100);
    }
    else if ((found.dac_type == dac_DacPlusPro) || (found.dac_type == dac_pcm512x))
    {
        // the PCM512x makes its own clocks
        dac1 = new pcm512x();
        dac1->set_dac_address(found.dac_addr);
        dac1->set_i2c_port(bus);
        set_si5351(0);
        dac1->setup();
    }
    else
    {
        // most DACs answer on I2C only once they get a master clock
        set_si5351(44100);
        sleep_ms(300);
        found = scan(bus, scan_clock);
        // a DAC board with its own supplies (an ES9039SPRO board: battery
        // -> 7.8 V -> 5 V -> 3.3 V) can need longer after power-on: look
        // again for up to 2 s more before taking a plain I2S DAC
        for (int i = 0; (i < 10) && (found.dac_type == 0) && !mach_xo2; i++)
        {
            sleep_ms(200);
            found = scan(bus, scan_clock);
        }
        dac1 = create_dac(found.dac_type, found.dac_addr);
        dac1->set_i2c_port(bus);
        dac1->setup();
    }

    // ---- FPGA delta-sigma DAC (4x master clock) ----
    // automatic: a MachXO2 FPGA on the DAC bus (the Model B slide switch is
    // not used any more: the System screen has the setting)
    bool general_i2s = (dac1->get_dac() == dac_general_i2s);
    bool fpga = (hw_settings[hw_fpga] == 0) ? mach_xo2 : (hw_settings[hw_fpga] == 1);
    if (general_i2s && fpga)
    {
        fpga_delta_sigma = true;
        dac_data_string[2] = "         FPGA DeltaSigma";
        mclk_44_1k *= 4;
        mclk_48k *= 4;
        set_si5351(44100);
    }
}

// ---------------------------------------------------------------------------
// other peripherals
// ---------------------------------------------------------------------------
static void start_backlight()
{
    gpio_set_function(TFT_BL, GPIO_FUNC_PWM);
    pwm_config cfg = pwm_get_default_config();
    pwm_config_set_wrap(&cfg, 100); // level = brightness in %
#ifndef MINUET_PPDZ
    // about 25 kHz (above hearing, few switching edges for the slow
    // backlight transistor of the MINUET DAP PICO board), from the system
    // clock (200 / 250 MHz); the Pico Pi DAP Zero keeps its original 2 MHz
    pwm_config_set_clkdiv(&cfg, (float)clock_get_hz(clk_sys) / (25000.0f * 101.0f));
#endif
    pwm_init(pwm_gpio_to_slice_num(TFT_BL), &cfg, true);
    pwm_set_gpio_level(TFT_BL, 0);  // core1 switches it on
}

static void start_buttons()
{
    // inputs only; core1 enables the key interrupt and reads the keys
    for (int i = 0; i < 10; i++)
    {
        gpio_init(buttons_pin[i]);
        gpio_set_dir(buttons_pin[i], GPIO_IN);
        gpio_pull_up(buttons_pin[i]);
    }
    sleep_ms(1);
}

// keys held at start-up skip the settings on the card (recovery)
static bool skip_settings()
{
    return !gpio_get(buttons_pin[sd_init_skip_button1]) || !gpio_get(buttons_pin[sd_init_skip_button2]);
}

static void start_card(bool skip)
{
    if (!skip && !settings_load_at_boot())
    {
        printf("SD card: settings folder not usable\n");
        sd_status = false;
    }
}

// ---------------------------------------------------------------------------
// main loop
// ---------------------------------------------------------------------------

volatile uint32_t pause_count = 0, pause_longest_ms = 0;

// Diagnosis: a round of the main loop that took long is a pause of the
// playback. The log gets its length, the longest step and the SD read time.
static const char *step_name = "他", *step_longest = "他";
static uint32_t step_start = 0, step_longest_ms = 0;

static void step(const char *name)
{
    uint32_t now = to_ms_since_boot(get_absolute_time());
    if ((now - step_start) > step_longest_ms)
    {
        step_longest_ms = now - step_start;
        step_longest = step_name;
    }
    step_name = name;
    step_start = now;
}

// A pause is the time from the first empty output period until the ring is
// half full again: slow reads that each come back (a card that answers late
// without an error) count as well as one step that takes long.
static void pause_watch()
{
    static uint32_t last_round = 0, last_underruns = 0;
    static uint32_t sd_ms = 0, recoveries = 0, errors = 0, t0 = 0;
    static bool starving = false;
    step("他");
    uint32_t now = step_start;
    uint32_t u = audio_out_underruns(); // starts at 0 again with new clocks
    bool playing = music_playing && !pause && !seeking;
    if (playing && !starving && (u > last_underruns))
    {
        starving = true;
        t0 = last_round;
    }
    // The time shown and the seek bar follow the clock: silence for lack of
    // data does not count (the bar ran on past the end of the track)
    if (playing && !seek && (u > last_underruns) && (bus_rate > 0))
    {
        static uint32_t rest = 0; // what is left below 1 ms
        uint64_t t = (uint64_t)(u - last_underruns) * AUDIO_OUT_PERIOD_FRAMES * 1000 + rest;
        play_start = play_start + (int)(t / bus_rate);
        rest = (uint32_t)(t % bus_rate);
    }
    last_underruns = u;
    if (starving && (!playing || (audio_out_buffered_frames() >= AUDIO_OUT_RING_FRAMES / 2)))
    {
        uint32_t ms = now - t0;
        if (playing && (ms > 1000))
        {
            uint32_t sd = sd_busy_ms - sd_ms;
            pause_count = pause_count + 1;
            if (ms > pause_longest_ms)
            {
                pause_longest_ms = ms;
            }
            play_log_add("中断%lu.%lus %s", (unsigned long)(ms / 1000), (unsigned long)(ms / 100 % 10), step_longest);
            play_log_add("SD%lu.%lus 誤%lu 復%lu", (unsigned long)(sd / 1000), (unsigned long)(sd / 100 % 10),
                         (unsigned long)(sd_errors - errors), (unsigned long)(sd_recoveries - recoveries));
        }
        starving = false;
    }
    last_round = now;
    if (!starving)
    {
        step_longest_ms = 0;
        sd_ms = sd_busy_ms;
        recoveries = sd_recoveries;
        errors = sd_errors;
    }
}

// decode some audio, or start the next track when nothing decodes
static void service_playback()
{
    step("再生");
    if (decoder && decoder->isRunning())
    {
        if (!pause && !decoder->loop() && !seeking)
        {
            play_log_add("終了%s %luK", FlacDecoder::out_of_memory ? " メモリ不足" : "", (unsigned long)(heap_free() / 1024));
            decoder->stop();
            track_finished();
        }
        return;
    }
    if (!music_playing || seeking)
    {
        return;
    }
    if (album_step != 0)
    {
        play_album_step(album_step);
        album_step = 0;
        return;
    }
    if (repeat_next && (playing_mode == playing_mode_shuffle_all))
    {
        play_shuffle_all();
        repeat_next = false;
        return;
    }
    if ((playing_mode == playing_mode_repeat_all) && repeat_next)
    {
        play_next_repeat_all();
        repeat_next = false;
        return;
    }
    static int failures = 0;
    step("開始");
    start_current_track();
    if (!(decoder && decoder->isRunning()))
    {
        // missing or broken file (a playlist can name files that are gone):
        // the next one, but do not try again and again
        printf("decoder did not start\n");
        play_log_add("開始失敗 %d回目", failures + 1);
        if ((++failures < 8) && (playing_mode != playing_mode_repeat_1))
        {
            track_finished();
        }
        else
        {
            failures = 0;
            playback_finished();
        }
    }
    else
    {
        failures = 0;
    }
}

// work asked for by core1
static void service_requests()
{
    step("他");
    if (let_music_stop)
    {
        stop_playback();
        let_music_stop = false;
    }
    if (seek)
    {
        seek_playback();
        seek = false;
    }
    if (upsampling_changed)
    {
        upsampling_changed = false;
        apply_upsampling();
    }
    service_clock_request();
    charger_service(); // charge control (MINUET DAP PICO board), every 125 ms
    if (dac_mute_request)
    {
        // low battery standby (core1): the DAC is muted while it waits
        if (dac_mute_request == 1)
        {
            dac1->mute();
        }
        else
        {
            dac1->unmute();
            volume_pre = 255; // the volume is set again
        }
        dac_mute_request = 0;
    }

    // read the next tag while the ring is well filled
    static uint32_t prefetch_checked = 0;
    uint32_t now = to_ms_since_boot(get_absolute_time());
    if (music_playing && !pause && (audio_out_buffered_frames() >= (AUDIO_OUT_RING_FRAMES * 3) / 4) &&
        (now - prefetch_checked) > 500)
    {
        prefetch_checked = now;
        step("次曲");
        prefetch_next_tag();
        step("他");
    }

    // shuffle over the card: read one more folder while there is time
    // (a full buffer, at most 96 kHz) or while nothing plays
    static uint32_t index_checked = 0;
    bool idle = !music_playing || pause;
    bool buffer_ok = music_playing && !pause && (sampling_rate_pre <= 96000) &&
                     (audio_out_buffered_frames() >= (AUDIO_OUT_RING_FRAMES * 3) / 4);
    if ((now - index_checked) > 40)
    {
        index_checked = now;
        step("一覧");
        shuffle_all_service(idle || buffer_ok);
        step("他");
    }

    // The DAC volume is an I2C write (core0 waits for it): while playing it is
    // sent at most every 60 ms (a held key sends one step per write) and when
    // the output ring has some audio in hand, so a hi-res stream does not run
    // dry while the bus is busy.
    static uint32_t volume_sent = 0;
    bool playing_now = music_playing && !pause;
    bool ring_ok = !playing_now || (audio_out_buffered_frames() >= AUDIO_OUT_RING_FRAMES / 2) ||
                   ((now - volume_sent) > 300);
    if ((volume != volume_pre) && ((int32_t)(now - volume_hold_until) >= 0) && ring_ok &&
        (!playing_now || (now - volume_sent) >= 60))
    {
        change_volume(volume);
        volume_pre = volume;
        volume_sent = now;
    }
    if (usb_dac_mode)
    {
        // the USB-DAC loop does not return
        release_decoder();
        audio_out_stop();
        uac2_main();
    }
}

int main()
{
    start_system_clock();
    recursive_mutex_init(&track_mutex);

    // the hardware settings are needed before the DAC starts
    start_buttons();
    bool skip = skip_settings();
    f_mount(&FatFs, "", 0);
    if (!skip)
    {
        hardware_settings_load();
        sd_set_multi_block(hw_settings[hw_sd_fast] == 1);
        if (hw_settings[hw_cpu_fast] == 1)
        {
            // 250 MHz at 1.2 V; nothing but the card has been set up from
            // the system clock yet (I2C, SPI, PWM come later)
            vreg_set_voltage(VREG_VOLTAGE_1_20);
            sleep_ms(2);
            if (set_sys_clock_khz(250000, false))
            {
                sd_reclock();
            }
        }
    }

    start_dac_and_clock();

    // TinyUSB's board_init() is not called: it only sets up the Pico LED
    // (GPIO 25, the on-board I2C clock of a Model B type board) and, with the
    // pico-sdk 2.x TinyUSB, a UART stdio on GPIO 0 / 1 (key pins here; every
    // printf would wait for the UART)
    tusb_init();
    usb_serial_init();

    start_backlight();
    start_buttons();
    start_card(skip);
    change_volume(volume);

    // stack size in bytes
    // paint the stack of core1: the System screen shows how much was used
    for (uint32_t i = 0; i < stack_core1_size; i++)
    {
        stack_core1[i] = 0xC0DE5AFEu;
    }
    multicore_launch_core1_with_stack(core1, stack_core1, sizeof(stack_core1));
    while (wait_core1_setup)
    {
        tight_loop_contents();
    }

    source = new SdSource();

    while (true)
    {
        service_playback();
        service_requests();
        pause_watch();
        music_playing_pre = music_playing;

        // idle, or the output ring nearly full: rest a little (wakes on an
        // interrupt); 0.3 ms is far below the time the ring lasts
        bool playing = music_playing && !pause;
        if (!playing || (audio_out_buffered_frames() >= (AUDIO_OUT_RING_FRAMES * 7) / 8))
        {
            sleep_us(playing ? 300 : 1000);
        }
    }
}
