// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Bunaudio (bunashimezy)
/*
 * pico-sdk board header of the MINUET DAP PICO RP2354B board (PICO_BOARD).
 * The GPIO use of the firmware is in ../pins_minuet_s02.h.
 */
#ifndef _BOARDS_MINUET_DAP_PICO_S02_H
#define _BOARDS_MINUET_DAP_PICO_S02_H

pico_board_cmake_set(PICO_PLATFORM, rp2350)

// RP2354B: QFN-80, 48 GPIO, 2 MB flash in the package
#define PICO_RP2350A 0
#define PICO_RP2354 1

#define PICO_FLASH_SPI_CLKDIV 2
pico_board_cmake_set_default(PICO_FLASH_SIZE_BYTES, (2 * 1024 * 1024))
#ifndef PICO_FLASH_SIZE_BYTES
#define PICO_FLASH_SIZE_BYTES (2 * 1024 * 1024)
#endif

// 12 MHz crystal
#ifndef PICO_XOSC_STARTUP_DELAY_MULTIPLIER
#define PICO_XOSC_STARTUP_DELAY_MULTIPLIER 64
#endif

// no LED, no UART on the board (no PICO_DEFAULT_LED_PIN / PICO_DEFAULT_UART)

#endif
