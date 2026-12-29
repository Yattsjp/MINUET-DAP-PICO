# Third-party components / 同梱ソフトウェアのライセンス

The firmware (UF2) of MINUET DAP PICO is built from the code of this
repository (MIT, see [LICENSE](LICENSE)) and the components below.
MINUET DAP PICO is based on the ideas and the design of Pico Pi DAP Zero by
nzc21489 (https://github.com/nzc21489/PicoPiDAPZero). Their full
license texts are in the [licenses/](licenses) folder. When the firmware is
distributed, this file and the licenses/ folder should go with it.

ファームウェアは、このリポジトリのコード（MIT）と以下の部品からできています。
配布するときは、このファイルと licenses/ フォルダーを一緒に付けてください。

| Component | Used for | License | Text |
|---|---|---|---|
| Raspberry Pi Pico SDK; pico_sdio (from pico-extras) | MCU runtime, SD card (SDIO) | BSD-3-Clause | licenses/pico-sdk_BSD-3-Clause.txt, licenses/pico-extras_BSD-3-Clause.txt |
| TinyUSB | USB-DAC, USB serial | MIT | licenses/tinyusb_MIT.txt |
| FatFs R0.14a (ChaN) | file system | FatFs license (BSD-1 style) | licenses/fatfs_ChaN.txt |
| TFT_eSPI (Bodmer) | display driver | FreeBSD / MIT (see text) | licenses/TFT_eSPI.txt |
| Arduino core files in SPI_pico (Print, Stream, String, SPI) | used by TFT_eSPI | **LGPL-2.1** | licenses/ArduinoCore_LGPL-2.1.txt |
| TJpg_Decoder (Bodmer) + TJpgDec (ChaN) | album art | FreeBSD / ChaN license | licenses/TJpg_Decoder.txt |
| pico_tag, sd_pico (nzc21489) | tag reading, SD driver | MIT | licenses/pico_tag_MIT.txt, licenses/sd_pico_MIT.txt |
| libFLAC 1.3.2 (Xiph.Org) | FLAC | BSD-3-Clause | licenses/libFLAC_BSD-3-Clause.txt |
| libogg, libopus, opusfile (Xiph.Org) | Opus | BSD-3-Clause | licenses/libogg_*.txt, licenses/libopus_*.txt, licenses/opusfile_*.txt |
| Helix AAC decoder (RealNetworks) | AAC (.aac / .m4a) | **RealNetworks Public Source License 1.0** | licenses/Helix_RPSL-1.0.txt |
| Helix MP3 decoder (RealNetworks) | MP3 | **RealNetworks Public Source License 1.0** | licenses/Helix_RPSL-1.0.txt |
| Apple Lossless (ALAC) decoder (Apple) | ALAC (.m4a) | Apache License 2.0 | licenses/ALAC_Apache-2.0.txt |
| pngle (kikuchan) | PNG album art | MIT | licenses/pngle_MIT.txt |
| miniz inflate (Rich Geldreich), part of pngle | PNG album art | public domain (Unlicense) | licenses/miniz_public_domain.txt |
| Shinonome font | text | public domain | licenses/shinonome_font_public_domain.txt |
| Noto Serif JP SemiBold (Adobe / Google), as bitmaps in `minuet_dap_pico/ui/lyrics_font.h` | lyrics view | SIL Open Font License 1.1 | licenses/NotoSerifJP_OFL-1.1.txt |

The libFLAC / Opus / Ogg / Helix AAC sources are taken from the ESP8266Audio
port (fetched by `scripts/setup_deps.sh`). **The GPL parts of ESP8266Audio
(its AudioGenerator / AudioFileSource / AudioOutput classes) and libmad are
not used**: playback uses this repository's own decoder framework
(`minuet_dap_pico/audio/`).

## Notes / 注意

- The original project published `PicoPiDAPZero.cpp` under the GPL v3. That
  file has been replaced by new code (`player_main.cpp`, `player_engine.cpp`,
  `player_settings.cpp`, `clock_gen.cpp`, MIT), so no GPL code is left.
  元のプロジェクトで唯一 GPLv3 だった PicoPiDAPZero.cpp は、新しく書いた
  ファイル（MIT）に置き換え、削除しました。GPL のコードは残っていません。

- **Helix (RPSL 1.0)**: the RPSL asks that the source code of the Helix files,
  including any modification, is made available, and that its notices are kept.
  The Helix MP3 sources are in `codecs/helix-mp3/`
  (one change: a portable C branch in `real/assembly.h`, marked in the file).
  RPSL is generally considered incompatible with the GPL; the firmware
  contains no GPL code.
- **LGPL-2.1 (SPI_pico)**: the firmware is statically linked. Recipients must be
  able to rebuild it with a modified version of these files; publishing the
  source of the firmware (this repository) meets this.
- **Apache 2.0 (ALAC)**: modified files are marked "Modified for Pico Pi DAP Zero".
- **Si5340 register values** (`minuet_dap_pico/Si5351/si5340_plans.h`) are this
  project's own designs, made with Skyworks ClockBuilder Pro
  (`hardware/si5340/`: project files, register export, design reports).
  No values from other firmware are used any more.
  Si5340 の設定値は、この プロジェクトで ClockBuilder Pro を使って作った
  ものです（hardware/si5340/）。他のファームウェアの値は使っていません。
- **AAC patents**: selling devices with an AAC decoder may need a patent
  license (Via LA). MP3 patents have expired; FLAC, Opus and ALAC are
  royalty free.
