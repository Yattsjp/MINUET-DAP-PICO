# Pico Pi DAP Zero

v0.4 (improved) — see [CHANGES_v0.4.md](CHANGES_v0.4.md) for what changed and how to test it.

## Building

Requires `arm-none-eabi-gcc`, CMake and git.

```sh
./scripts/setup_deps.sh --sdk      # libraries at tested commits + patches, pico-sdk 1.3.1
export PICO_SDK_PATH=<printed path>/pico-sdk
export PICO_EXTRAS_PATH=<printed path>/pico-extras
mkdir build
cd build
cmake ..          # options: -DSYS_CLOCK_KHZ=200000 -DSD_MULTI_BLOCK_READ=ON -DES9039_EXPERIMENTAL=ON
make -j
```

The firmware images are written to `build/PicoPiDAPZero/*.uf2`.

pico-sdk **1.3.1** is required (newer SDKs clash with `usb_serial.c`).
Without `setup_deps.sh` the libraries are:

```sh
git clone https://github.com/nzc21489/pico_tag.git
git clone https://github.com/nzc21489/TFT_eSPI.git
git clone https://github.com/nzc21489/pico_i2s.git
git clone https://github.com/nzc21489/TJpg_Decoder.git
git clone https://github.com/nzc21489/fatfs.git
git clone https://github.com/nzc21489/ESP8266Audio.git
git clone https://github.com/nzc21489/sd_pico.git
git clone https://github.com/nzc21489/pico_sdio.git
git clone https://github.com/nzc21489/SPI_pico.git
git clone https://github.com/nemtrif/utfcpp.git
```

and the files in `patches/` must be applied to pico_tag, sd_pico, pico_sdio,
fatfs and ESP8266Audio.
