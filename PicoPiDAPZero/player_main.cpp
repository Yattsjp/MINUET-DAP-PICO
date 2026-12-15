// SPDX-License-Identifier: MIT
// Copyright (c) 2026 bunashimezy (@bushes0)
/*
 * Start-up and main loop of core0 (audio). The user interface runs on core1
 * (PicoPiDAPZero_core1.cpp) and asks core0 for work through the volatile
 * request flags declared in PicoPiDAPZero.h.
 */
#pragma GCC optimize("O2")

#include "player_internal.h"

#include "pico/multicore.h"
#include "hardware/pwm.h"
#include "hardware/vreg.h"
#include "hardware/clocks.h"

#include "audio_out.h"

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

static void start_dac_and_clock()
{
#ifdef ModelB
    // Model B: on-board Si5351A on its own pins, DAC (and an optional clock
    // board) on the main pins
    i2c_inst_t onboard = open_bus(sda_pin2, scl_pin2);
    scan(onboard, true);
    i2c_inst_t bus = open_bus(sda_pin, scl_pin);
    const bool scan_clock = false;
    FoundDevices found = scan(bus, scan_clock);
    si5351_i2c_port = onboard;
    if (found.clock == 1)
    {
        // a clock board is fitted: the on-board Si5351A is switched off
        set_si5351(0);
        external_si5351 = true;
        si5351_i2c_port = bus;
    }
    gpio_init(sw1_pin);
    gpio_set_dir(sw1_pin, GPIO_IN);
    gpio_pull_up(sw1_pin);
#else
    i2c_inst_t bus = open_bus(sda_pin, scl_pin);
    si5351_i2c_port = bus;
#ifdef EXT_CLK
    external_si5351 = true;
    const bool scan_clock = false;
#else
    const bool scan_clock = true;
#endif
    FoundDevices found = scan(bus, scan_clock);
#endif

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
        dac1 = create_dac(found.dac_type, found.dac_addr);
#ifdef DAC_FPGA_DeltaSigma
        if (dac1->get_dac() == dac_general_i2s)
        {
            dac_data_string[2] = "         FPGA DeltaSigma";
        }
#endif
        dac1->set_i2c_port(bus);
        dac1->setup();
    }

#ifdef ModelB
    // SW1 held at start-up: FPGA delta-sigma clocks, or software volume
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
            dac_data_string[2].erase(0, 3);
            dac_data_string[2] += " SoftVol";
        }
    }
#endif
}

// ---------------------------------------------------------------------------
// other peripherals
// ---------------------------------------------------------------------------
static void start_backlight()
{
    gpio_set_function(TFT_BL, GPIO_FUNC_PWM);
    pwm_config cfg = pwm_get_default_config();
    pwm_config_set_wrap(&cfg, 100); // level = brightness in %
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

static void start_card()
{
    f_mount(&FatFs, "", 0);
    // keys held at start-up skip the card (recovery)
    bool skip = !gpio_get(buttons_pin[sd_init_skip_button1]) || !gpio_get(buttons_pin[sd_init_skip_button2]);
    if (!skip && !settings_load_at_boot())
    {
        printf("SD card: settings folder not usable\n");
        sd_status = false;
    }
}

// ---------------------------------------------------------------------------
// main loop
// ---------------------------------------------------------------------------

// decode some audio, or start the next track when nothing decodes
static void service_playback()
{
    if ((audio_type_pre == wav_file) && wav_playing)
    {
        if (!pause && !wav_loop())
        {
            wav_end(); // the queued end keeps playing
            track_finished();
        }
        return;
    }
    if (decoder && decoder->isRunning())
    {
        if (!pause && !decoder->loop() && !seeking)
        {
            decoder->stop();
            track_finished();
        }
        return;
    }
    if (!music_playing || seeking)
    {
        return;
    }
    if ((playing_mode == playing_mode_repeat_all) && repeat_next)
    {
        play_next_repeat_all();
        repeat_next = false;
        return;
    }
    start_current_track();
    if ((audio_type_pre != wav_file) && !(decoder && decoder->isRunning()))
    {
        // missing or broken file: do not try again and again
        printf("decoder did not start\n");
        playback_finished();
    }
}

// work asked for by core1
static void service_requests()
{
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

    // read the next tag while the ring is well filled
    static uint32_t prefetch_checked = 0;
    uint32_t now = to_ms_since_boot(get_absolute_time());
    if (music_playing && !pause && (audio_out_buffered_frames() >= (AUDIO_OUT_RING_FRAMES * 3) / 4) &&
        (now - prefetch_checked) > 500)
    {
        prefetch_checked = now;
        prefetch_next_tag();
    }

    if (get_dir_name_list)
    {
        get_directory_list->get_dir_name_list();
        get_dir_name_list = false;
    }
    if (get_is_dir)
    {
        get_directory_list->get_is_dir();
        get_is_dir = false;
    }
    if (file_update)
    {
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

    start_dac_and_clock();

    board_init();
    tusb_init();
    usb_serial_init();

    start_backlight();
    start_buttons();
    start_card();
    change_volume(volume);

    // stack size in bytes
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
        music_playing_pre = music_playing;
    }
}
