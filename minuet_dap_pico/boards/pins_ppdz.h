// SPDX-License-Identifier: MIT
// Copyright (c) 2026 bunashimezy (@bushes0)
/*
 * RP2040 boards: Pico Pi DAP Zero (standard board, a Raspberry Pi Pico),
 * Pico Pi DAP Zero Model B and the MINUET DAP PICO (Si5351A) boards up to
 * rev 0.4 (Model B pins). The Model B type boards are found at start-up
 * (Si5351A or PCA9536 on the on-board I2C bus).
 */
#pragma once

// keys (input, pull-up, pressed = low)
#define MINUET_PIN_KEY_L_UP 0u
#define MINUET_PIN_KEY_L_DOWN 1u
#define MINUET_PIN_KEY_L_LEFT 9u
#define MINUET_PIN_KEY_L_RIGHT 28u
#define MINUET_PIN_KEY_L_PUSH 8u
#define MINUET_PIN_KEY_R_UP 21u
#define MINUET_PIN_KEY_R_DOWN 16u
#define MINUET_PIN_KEY_R_LEFT 27u
#define MINUET_PIN_KEY_R_RIGHT 17u
#define MINUET_PIN_KEY_R_PUSH 26u

// hold switch (to GND = hold): the Model B slide switch; the standard board
// (a Raspberry Pi Pico) has no free pin for one (GPIO 23 sets its power supply
// mode there)
#define MINUET_PIN_HOLD_SW 23u
#define MINUET_HOLD_ONLY_MODEL_B 1

// display (SPI0, CS by software), backlight PWM
#define MINUET_PIN_LCD_DC 4u
#define MINUET_PIN_LCD_BL 5u
#define MINUET_PIN_LCD_SCK 6u
#define MINUET_PIN_LCD_MOSI 7u
#define MINUET_PIN_LCD_CS 22u

// SD card, 4-bit SDIO
#define MINUET_PIN_SD_CLK 10u
#define MINUET_PIN_SD_CMD 11u
#define MINUET_PIN_SD_DAT0 12u
#define MINUET_PIN_SD_DAT1 13u
#define MINUET_PIN_SD_DAT2 14u
#define MINUET_PIN_SD_DAT3 15u

// I2S: data out, LRCK / BCK in (from the clock generator)
#define MINUET_PIN_I2S_DATA 18u
#define MINUET_PIN_I2S_LRCK 19u
#define MINUET_PIN_I2S_BCK 20u

// I2C: DAC bus (and an external clock board / Si5340 / FPGA), on-board bus of
// the Model B type boards (Si5351A, PCA9536)
#define MINUET_PIN_I2C_SDA 2u
#define MINUET_PIN_I2C_SCL 3u
#define MINUET_PIN_CLK_SDA 24u
#define MINUET_PIN_CLK_SCL 25u

// battery voltage (VSYS / 3)
#define MINUET_PIN_VBAT_SENSE 29u
#define MINUET_VBAT_ADC_CHANNEL 3u

// ---- memory (RP2040, 264 KB SRAM) ----
#define MINUET_AUDIO_OUT_PERIODS 32         // output ring: 32 x 256 frames (64 KB)
#define MINUET_DHEAP_SIZE (56 * 1024)       // decoder heap
#define MINUET_SD_CACHE_BYTES 8192          // SD read-ahead blocks (2 of them)
#define MINUET_EQ_BANDS 5                   // equalizer bands (about 9% CPU each at 48 kHz)
