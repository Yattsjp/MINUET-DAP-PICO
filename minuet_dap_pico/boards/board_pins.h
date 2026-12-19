// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Bunaudio (bunashimezy)
/*
 * GPIO numbers of the boards. Every GPIO number of the firmware comes from
 * here (no pin numbers in the program itself), so a board can change while
 * it is designed. This header is included into every C / C++ file of the
 * build (CMakeLists.txt, -include), the libraries (SD card, I2S, display)
 * included.
 *
 *   pins_ppdz.h        RP2040: Pico Pi DAP Zero series (standard board,
 *                      Model B) and the MINUET DAP PICO (Si5351A) boards up to
 *                      rev 0.4, which use the Model B pins
 *   pins_minuet_s02.h  RP2354B: the coming MINUET DAP PICO board (S02 draft)
 *
 * Names: MINUET_PIN_* (GPIO numbers, not package pins). The board headers
 * also give the buffer sizes for the chip's memory (MINUET_AUDIO_OUT_PERIODS,
 * MINUET_DHEAP_SIZE, MINUET_SD_CACHE_BYTES).
 */
#pragma once

#if defined(MINUET_BOARD_S02)
#include "pins_minuet_s02.h"
#else
#include "pins_ppdz.h"
#endif

// keys in the order of the firmware's key numbers (k_lc .. k_lr = 1 .. 10)
#define MINUET_BUTTON_PINS                                                                                          \
    {                                                                                                              \
        MINUET_PIN_KEY_L_PUSH, MINUET_PIN_KEY_R_UP, MINUET_PIN_KEY_L_UP, MINUET_PIN_KEY_R_LEFT, MINUET_PIN_KEY_R_PUSH, \
            MINUET_PIN_KEY_R_RIGHT, MINUET_PIN_KEY_L_LEFT, MINUET_PIN_KEY_R_DOWN, MINUET_PIN_KEY_L_DOWN,              \
            MINUET_PIN_KEY_L_RIGHT                                                                                 \
    }

// ---- names used by the libraries --------------------------------------------
// SD card (pico_sdio, 4-bit SDIO on a PIO): DAT0..3 must be consecutive
#define PICO_SD_CLK_PIN MINUET_PIN_SD_CLK
#define PICO_SD_CMD_PIN MINUET_PIN_SD_CMD
#define PICO_SD_DAT0_PIN MINUET_PIN_SD_DAT0
// I2S output (audio/audio_out.cpp): LRCK and BCK are inputs, BCK = LRCK + 1
#define PICO_AUDIO_I2S_DATA_PIN MINUET_PIN_I2S_DATA
#define PICO_AUDIO_I2S_CLOCK_PIN_BASE MINUET_PIN_I2S_LRCK

// ---- checks -------------------------------------------------------------------
#if (MINUET_PIN_SD_DAT1 != MINUET_PIN_SD_DAT0 + 1) || (MINUET_PIN_SD_DAT2 != MINUET_PIN_SD_DAT0 + 2) || \
    (MINUET_PIN_SD_DAT3 != MINUET_PIN_SD_DAT0 + 3)
#error "SD data pins must be consecutive (DAT0..DAT3)"
#endif
#if MINUET_PIN_I2S_BCK != MINUET_PIN_I2S_LRCK + 1
#error "I2S BCK must follow LRCK (the PIO program reads them as a pair)"
#endif
// PIO programs here use GPIO base 0, the display driver 32-bit SIO masks
#if (MINUET_PIN_SD_DAT3 > 31) || (MINUET_PIN_SD_CLK > 31) || (MINUET_PIN_SD_CMD > 31) || \
    (MINUET_PIN_I2S_DATA > 31) || (MINUET_PIN_I2S_BCK > 31) || (MINUET_PIN_LCD_DC > 31) || (MINUET_PIN_LCD_CS > 31)
#error "SD, I2S and the LCD DC / CS must be on GPIO 0..31"
#endif
// I2C pins: SDA on an even GPIO, SCL on the next one, both of the same block
#if (MINUET_PIN_I2C_SDA % 2) || (MINUET_PIN_I2C_SCL != MINUET_PIN_I2C_SDA + 1) || \
    (MINUET_PIN_CLK_SDA % 2) || (MINUET_PIN_CLK_SCL != MINUET_PIN_CLK_SDA + 1)
#error "I2C: SDA on an even GPIO and SCL right after it"
#endif
