# Hardware notes / ハードウェアのメモ

Pin use of the firmware, for the schematic of a new board.
新しい基板の回路図を作るときのための、ファームウェアのピン割り当てです。

> TODO: 回路図を作る（ホールドスイッチを含む）。このファイルを元にする。

## Raspberry Pi Pico (standard board / 標準基板)

| GPIO | Use / 用途 | Note |
|---|---|---|
| 0, 1, 8, 9, 16, 17, 21, 26, 27, 28 | Joystick keys (2 × 5-way) / ジョイスティック | input, pull-up, active low |
| 2 / 3 | I2C SDA / SCL (DAC, Si5351A, Si5340, MachXO2) | |
| 4 | LCD D/C | |
| 5 | LCD backlight (PWM) | |
| 6 / 7 | LCD SPI SCK / MOSI | |
| 10 / 11 / 12 | SD card CLK / CMD / DAT0 (SDIO, 1-bit) | |
| 13, 15 | (SD DAT1 / DAT3 on a 4-bit bus) | not used by the firmware |
| **14** | **Hold switch / ホールドスイッチ** (all boards) | input, pull-up; switch to GND = hold. (SD DAT2 on a 4-bit bus) |
| 18 | I2S DATA (out) | |
| 19 / 20 | I2S LRCK / BCK (in, from the clock generator) | JP1 / JP2 on rev.3 |
| 22 | LCD CS | |
| 23 | (Pico: SMPS mode) | not touched |
| 24 / 25 | (Pico: VBUS sense / LED) | probed once at start-up for the Model B |
| 29 | Battery voltage (ADC3, VSYS/3) | |

## Model B differences / Model B の違い

| GPIO | Use / 用途 |
|---|---|
| 24 / 25 | I2C SDA / SCL of the on-board Si5351A (found at start-up = Model B) |
| 14 | **Hold switch** (same as the standard board) |
| 23 | Slide switch: also works as a hold switch (on = GND = hold) |

## Clock generators / クロック

- Si5351A (0x60): internal board CLK0 = MCLK (inv.), CLK1 = BCK (inv.), CLK2 = LRCK;
  external clock board CLK0 = LRCK, CLK1 = BCK (inv.), CLK2 = MCLK (inv.).
- Si5340 Rev D (0x74-0x77, 48 MHz crystal): OUT0 = LRCK, OUT1 = BCK, OUT3 = MCLK,
  OUT2 unused. LVCMOS 3.3 V 22 Ω: **VDDO0 / VDDO1 / VDDO3 = 3.3 V**, VDDA = 3.3 V,
  VDD (core) = 1.8 V, I2C at 3.3 V (IO_VDD_SEL = VDDA).
  Designs: hardware/si5340/MINUET_Si5340_44k / _48k (ClockBuilder Pro).
- MCLK = 512 fs (22.5792 / 24.576 MHz), ×4 for the FPGA delta-sigma DAC.
