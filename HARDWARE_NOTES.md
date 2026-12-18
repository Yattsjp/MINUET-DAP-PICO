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

All GPIO numbers of the firmware are in `minuet_dap_pico/boards/` (one header per
board; the program has no pin numbers of its own). ファームウェアの GPIO 番号は
すべて `minuet_dap_pico/boards/` のヘッダーにまとめてある（基板ごとに 1 つ）。

- `pins_ppdz.h` — RP2040: Pico Pi DAP Zero series, MINUET DAP PICO (Si5351A) up to rev 0.4
- `pins_minuet_s02.h` — RP2354B: the coming MINUET DAP PICO board (S02 draft)
- `board_pins.h` — chooses one (RP2350 build = S02) and checks the rules below

Rules checked at build time: SD DAT0..3 consecutive; I2S BCK = LRCK + 1; SD, I2S
and LCD DC / CS on GPIO 0..31 (PIO GPIO base 0, 32-bit SIO masks); I2C SDA on an
even GPIO with SCL right after it.

## MINUET DAP PICO, RP2354B (pins fixed with board B07)

| GPIO | Use |
|---|---|
| 0 | Hold switch (to GND = hold) |
| 1 / 3 / 4 / 5 / 6 | Right stick: right / down / up / push / left |
| 20 / 21 / 22 / 23 / 24 | Left stick: right / down / up / push / left |
| 2 | LCD backlight (PWM) |
| 16 / 17 / 18 / 19 | LCD D/C, CS (software), SPI0 SCK, MOSI |
| 8 / 9 / 10 / 11 | SD DAT0..3 (4-bit SDIO on a PIO) |
| 12 / 13 | SD CLK / CMD |
| 28 | I2S DATA (out) |
| 29 / 30 | I2S LRCK / BCK (in, from the Si5351A) |
| 32 / 33 | I2C0 SDA / SCL: on-board bus (Si5351A 0x60, PCA9536 0x41) |
| 34 / 35 | I2C1 SDA / SCL: DAC bus |
| 43 | Battery voltage (ADC 3): SYS_SW (charger PowerPath output) through 200 k / 100 k, x 3 |

- PIO0: I2S, PIO1: SD card.
- Hold: input, internal pull-up, active low.
- GPIO 43 measures SYS_SW, the PowerPath output of the charger: from USB it is the
  USB supply, so no battery level is worked out then.
- PCA9536 (0x41): IO0 CHG_DIS (out), IO1 DAC_MUTE (input, not fitted), IO2 PGOOD_N,
  IO3 CHG_N (inputs). CHG_N high alone is not taken as a full battery.
- No SWD test pads (from B06): firmware is written over USB (BOOTSEL, or System ›
  書き換えモード).
- Memory: output ring 128 KB, decoder heap 160 KB, SD read-ahead 2 x 32 KB
  (MINUET_* sizes in pins_minuet_s02.h).

## Raspberry Pi Pico (standard board / 標準基板)

| GPIO | Use / 用途 | Note |
|---|---|---|
| 0, 1, 8, 9, 16, 17, 21, 26, 27, 28 | Joystick keys (2 × 5-way) / ジョイスティック | input, pull-up, active low |
| 2 / 3 | I2C SDA / SCL (DAC, Si5351A, Si5340, MachXO2) | |
| 4 | LCD D/C | |
| 5 | LCD backlight (PWM, about 25 kHz) | |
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

## MINUET DAP PICO (Si5351A) board / 充電制御

Same pins as the Model B. If a PCA9536 (I2C GPIO expander, address 0x41) answers
on the on-board I2C bus (GPIO 24 / 25, the bus of the Si5351A), the charge control
is used and the board is shown as "MINUET DAP PICO (Si5351A)".
Model B と同じピン割り当て。オンボードの I2C（GPIO 24 / 25）に PCA9536（0x41）が
あれば充電制御を使う。

| PCA9536 | Direction | Signal | Meaning |
|---|---|---|---|
| IO0 | output | CHG_DIS | charger CE: H = charging stopped, L = may charge |
| IO1 | (input, Hi-Z) | DAC_MUTE | spare, not used by the firmware |
| IO2 | input | PGOOD_N | L = powered from USB |
| IO3 | input | CHG_N | L = charging; toggling at about 2 Hz = charge timer fault |

- Start-up: output register = 0x00 first, then configuration = 0x0E (IO0 output).
- Read every 125 ms by core0 (the only core that uses this bus, as for the Si5351A).
- 0x41 on this bus is not taken for a MachXO2 FPGA (those sit on the DAC bus).
- The board is also recognised by the PCA9536 alone (Si5351A not fitted).
- The registers are read back about once a second and written again if the
  expander was reset on its own; 3 tries per transfer, "unknown" when it does
  not answer.
- Si5351A output drive: 8 mA (standard, the jitter is specified at this drive);
  System › ハードウェア › クロック駆動 offers 2 / 4 / 6 mA for tests.
- USB: the device asks for 500 mA (the charger draws up to that).



- Si5351A (0x60): internal board CLK0 = MCLK (inv.), CLK1 = BCK (inv.), CLK2 = LRCK;
  external clock board CLK0 = LRCK, CLK1 = BCK (inv.), CLK2 = MCLK (inv.).
- Si5340 Rev D (0x74-0x77, 48 MHz crystal): OUT0 = LRCK, OUT1 = BCK, OUT3 = MCLK,
  OUT2 unused. LVCMOS 3.3 V 22 Ω: **VDDO0 / VDDO1 / VDDO3 = 3.3 V**, VDDA = 3.3 V,
  VDD (core) = 1.8 V, I2C at 3.3 V (IO_VDD_SEL = VDDA).
  Designs: hardware/si5340/MINUET_Si5340_44k / _48k (ClockBuilder Pro).
- MCLK = 512 fs (22.5792 / 24.576 MHz), ×4 for the FPGA delta-sigma DAC.
