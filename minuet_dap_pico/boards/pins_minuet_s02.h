// SPDX-License-Identifier: MIT
// Copyright (c) 2026 bunashimezy (@bushes0)
/*
 * MINUET DAP PICO, RP2354B, S02 draft (2026-12-18). GPIO numbers, not QFN pins.
 * Taken from the board design (minuet_s02_pins.h of the S02 schematic); the
 * board is always a Model B type (on-board I2C bus with the Si5351A and the
 * PCA9536).
 */
#pragma once

#define MINUET_BOARD_FIXED_MODEL_B 1

// keys (input, pull-up, pressed = low)
#define MINUET_PIN_KEY_L_UP 22u
#define MINUET_PIN_KEY_L_DOWN 21u
#define MINUET_PIN_KEY_L_LEFT 24u
#define MINUET_PIN_KEY_L_RIGHT 20u
#define MINUET_PIN_KEY_L_PUSH 23u
#define MINUET_PIN_KEY_R_UP 4u
#define MINUET_PIN_KEY_R_DOWN 3u
#define MINUET_PIN_KEY_R_LEFT 6u
#define MINUET_PIN_KEY_R_RIGHT 1u
#define MINUET_PIN_KEY_R_PUSH 5u

// hold switch (to GND = hold)
#define MINUET_PIN_HOLD_SW 0u
#define MINUET_HOLD_ONLY_MODEL_B 0

// display (SPI0, CS by software), backlight PWM
#define MINUET_PIN_LCD_BL 2u
#define MINUET_PIN_LCD_DC 16u
#define MINUET_PIN_LCD_CS 17u
#define MINUET_PIN_LCD_SCK 18u
#define MINUET_PIN_LCD_MOSI 19u

// SD card, 4-bit SDIO (CLK and CMD after the data pins: the driver takes
// them one by one)
#define MINUET_PIN_SD_DAT0 8u
#define MINUET_PIN_SD_DAT1 9u
#define MINUET_PIN_SD_DAT2 10u
#define MINUET_PIN_SD_DAT3 11u
#define MINUET_PIN_SD_CLK 12u
#define MINUET_PIN_SD_CMD 13u

// I2S: data out, LRCK / BCK in (from the Si5351A)
#define MINUET_PIN_I2S_DATA 28u
#define MINUET_PIN_I2S_LRCK 29u
#define MINUET_PIN_I2S_BCK 30u

// I2C1: DAC bus; I2C0: on-board bus (Si5351A, PCA9536)
#define MINUET_PIN_I2C_SDA 34u
#define MINUET_PIN_I2C_SCL 35u
#define MINUET_PIN_CLK_SDA 32u
#define MINUET_PIN_CLK_SCL 33u

// battery voltage: GPIO 43 = ADC 3 on the RP2354B; divider 200 k / 100 k
// (ADC voltage x 3) from SYS_SW, the BQ24074 PowerPath output: from USB it is
// the USB supply, not the battery
#define MINUET_PIN_VBAT_SENSE 43u
#define MINUET_VBAT_ADC_CHANNEL 3u

// ---- memory (RP2354B, 520 KB SRAM) ----
#define MINUET_AUDIO_OUT_PERIODS 64         // output ring: 64 x 256 frames (128 KB)
#define MINUET_DHEAP_SIZE (160 * 1024)      // decoder heap (FLAC blocks of 16384)
#define MINUET_SD_CACHE_BYTES 32768         // SD read-ahead blocks (2 of them)
#define MINUET_EQ_BANDS 10                  // equalizer bands
