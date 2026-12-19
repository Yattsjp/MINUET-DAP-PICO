# MINUET DAP PICO

Firmware for the **Pico Pi DAP Zero** hardware (RP2040).

MINUET DAP PICO is based on the ideas and the design of
[Pico Pi DAP Zero](https://github.com/nzc21489/PicoPiDAPZero) by nzc21489,
and was developed from its firmware v0.3.0.
MINUET DAP PICO は nzc21489 さんの Pico Pi DAP Zero の思想と設計をベースに、
そのファームウェア v0.3.0 を元に開発しています。

- FLAC / WAV / ALAC up to 192 kHz / 24 bit, MP3, AAC (.aac / .m4a), Opus
- gapless playback, USB-DAC (UAC2, 44.1–192 kHz)
- new user interface: album art, vinyl animation, 10 colour themes,
  10 spectrum / meter styles
- DACs: ES9039Q2M, ES9039SPRO, ES9038Q2M, AK4191 (+AK4499EX), AK449x, PCM512x,
  PCM1795, CS4398, BD34352 (dual mono with two chips), BD34301 (from the datasheet), Si5340 / Si5351A clocks

See [CHANGES_v0.4.md](CHANGES_v0.4.md) for what changed and how to test it.

## Controls

Two 5-way sticks. The left stick moves around and works the same on every
screen; the right stick operates the screen; a long press is the stronger
form of the same key.

| | Left stick | Right stick (player) | Right stick (lists) |
|---|---|---|---|
| up / down | volume | previous / next album (folder) | cursor |
| left | back | previous track (hold: seek) | back / change value |
| right | player screen, next view | next track (hold: seek) | open / change value |
| press | display off / on | play / pause | open |
| long press | home (music keeps playing) | quick menu | quick menu |

The quick menu holds repeat, shuffle (folder / whole card), brightness, the
spectrum style and the DAC filter. Playlists (.m3u / .m3u8) open from the
explorer; album art can be JPEG or PNG. With the display off only volume, track / seek, play / pause and the
display key work. See CHANGES_v0.4.md sections 31 to 33.

## Building

Requires `arm-none-eabi-gcc`, CMake and git.

The RP2040 build uses the USB stack of pico-sdk 1.3.1 (TinyUSB 0.12, fetched into
`tinyusb-0.12/` by `scripts/setup_deps.sh`): with the TinyUSB 0.18 of pico-sdk 2.x
the USB-DAC did not work with Windows 11. The RP2350 build uses the SDK's own TinyUSB.

```sh
./scripts/setup_deps.sh --sdk      # libraries at tested commits + patches, pico-sdk 2.3.1
export PICO_SDK_PATH=<printed path>/pico-sdk-2
mkdir build
cd build
cmake ..          # option: -DSYS_CLOCK_KHZ=200000 (SD fast reads / 250 MHz: System screen)
make -j
```

The first `cmake` run fetches and builds picotool (it makes the UF2 files).
The images above are for the RP2040. For the coming MINUET DAP PICO board
(RP2354B, S02 draft) build in another folder with
`cmake .. -DPICO_PLATFORM=rp2350-arm-s` (its board header and pins are chosen
automatically). GPIO numbers: `minuet_dap_pico/boards/` (see HARDWARE_NOTES.md).

Two firmware images are written to `build/minuet_dap_pico/`:

- `MINUET_DAP_PICO.uf2` — for the MINUET DAP PICO boards
- `MINUET_DAP_PICO_PPDZ.uf2` — for the Pico Pi DAP Zero series (standard board,
  Model B). The parts made for the new boards (charge control, low battery
  standby, 25 kHz backlight PWM, 500 mA USB current) are left out, and the
  settings are kept in `.ppdap/` on the card.
One image serves every board: the Model B and an FPGA delta-sigma DAC are
found at start-up, an external clock board is chosen on the System screen
(Hardware section, applied after a restart).

pico-sdk **2.3.1** is used; the RP2040 build takes TinyUSB 0.12 from
`tinyusb-0.12/` (see above), the RP2350 build the SDK's TinyUSB 0.18. pico-sdk
1.3.1 is no longer supported.
Without `setup_deps.sh` the libraries are:

```sh
git clone https://github.com/nzc21489/pico_tag.git
git clone https://github.com/nzc21489/TFT_eSPI.git
git clone https://github.com/nzc21489/TJpg_Decoder.git
git clone https://github.com/nzc21489/fatfs.git
git clone https://github.com/nzc21489/ESP8266Audio.git
git clone https://github.com/nzc21489/sd_pico.git
git clone https://github.com/nzc21489/pico_sdio.git
git clone https://github.com/nzc21489/SPI_pico.git
```

and the files in `patches/` must be applied to pico_tag, sd_pico, pico_sdio,
fatfs and ESP8266Audio.

## License

MIT — Copyright (c) 2022 nzc21489, Copyright (c) 2026 Bunaudio (bunashimezy).
See [LICENSE](LICENSE). The firmware also contains third-party components under
their own licenses (BSD, MIT, Apache-2.0, LGPL-2.1, RealNetworks RPSL); see
[THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md). No GPL code is used.
