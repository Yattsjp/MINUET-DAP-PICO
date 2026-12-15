# Hardware notes / ハードウェアのメモ

Pin use of the firmware, for the schematic of a new board.
新しい基板の回路図を作るときのための、ファームウェアのピン割り当てです。

> TODO: 回路図を作る（ホールドスイッチを含む）。このファイルを元にする。
>
> 注意：Raspberry Pi Pico の標準基板には空きピンがありません（SD は 4 ビットで
> GPIO 12〜15 をすべて使用）。ホールドスイッチや外付けミュート（周波数切替の
> ノイズ対策）を付けるには、(a) SD を 1 ビットにして GPIO 13 / 14 を空ける、
> (b) I2C の GPIO エキスパンダ（例：PCA9536 / TCA9534、I2C は GPIO 2 / 3）を使う、
> (c) GPIO 23〜25 が使える RP2040 基板（Model B と同じ）にする、のどれかが必要。

## Raspberry Pi Pico (standard board / 標準基板)

| GPIO | Use / 用途 | Note |
|---|---|---|
| 0, 1, 8, 9, 16, 17, 21, 26, 27, 28 | Joystick keys (2 × 5-way) / ジョイスティック | input, pull-up, active low |
| 2 / 3 | I2C SDA / SCL (DAC, Si5351A, Si5340, MachXO2) | |
| 4 | LCD D/C | |
| 5 | LCD backlight (PWM) | |
| 6 / 7 | LCD SPI SCK / MOSI | |
| 10 / 11 | SD card CLK / CMD | |
| 12 / 13 / 14 / 15 | SD card DAT0 / DAT1 / DAT2 / DAT3 (SDIO, **4-bit** reads) | all four are used: no hold switch here |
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
| 23 | Slide switch: works as the hold switch (on = GND = hold) |

## Clock generators / クロック

- Si5351A (0x60): internal board CLK0 = MCLK (inv.), CLK1 = BCK (inv.), CLK2 = LRCK;
  external clock board CLK0 = LRCK, CLK1 = BCK (inv.), CLK2 = MCLK (inv.).
- Si5340 Rev D (0x74-0x77, 48 MHz crystal): OUT0 = LRCK, OUT1 = BCK, OUT3 = MCLK,
  OUT2 unused. LVCMOS 3.3 V 22 Ω: **VDDO0 / VDDO1 / VDDO3 = 3.3 V**, VDDA = 3.3 V,
  VDD (core) = 1.8 V, I2C at 3.3 V (IO_VDD_SEL = VDDA).
  Designs: hardware/si5340/MINUET_Si5340_44k / _48k (ClockBuilder Pro).
- MCLK = 512 fs (22.5792 / 24.576 MHz), ×4 for the FPGA delta-sigma DAC.
