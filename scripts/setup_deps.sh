#!/usr/bin/env bash
# Clone the libraries used by Pico Pi DAP Zero at the tested commits and
# apply the v0.4 patches from ./patches.
#
#   ./scripts/setup_deps.sh            # in the repository root
#
# Optional: SDK_DIR=/path/to/sdk ./scripts/setup_deps.sh --sdk
#   also fetches pico-sdk 2.3.1 (with its TinyUSB) into $SDK_DIR/pico-sdk-2.
#   picotool is fetched and built by the SDK at the first cmake run.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

clone() { # name url commit
    local name=$1 url=$2 commit=$3
    if [ ! -d "$name/.git" ]; then
        git clone -q "$url" "$name"
    fi
    git -C "$name" checkout -q "$commit"
    if [ -f "patches/$name.patch" ]; then
        if git -C "$name" apply --check "$ROOT/patches/$name.patch" 2>/dev/null; then
            git -C "$name" apply "$ROOT/patches/$name.patch"
            echo "$name: patched"
        else
            echo "$name: patch already applied or does not apply cleanly (skipped)"
        fi
    else
        echo "$name: ok"
    fi
}

clone pico_tag     https://github.com/nzc21489/pico_tag.git     54e28dc3e9eebed07d7496c02221126c7bfd46ac
clone TFT_eSPI     https://github.com/nzc21489/TFT_eSPI.git     bcd4273aaefce84083123be9558c73998538cbc7
clone TJpg_Decoder https://github.com/nzc21489/TJpg_Decoder.git 2ca5b02faed2d710344db9f14d6405d918b9575d
clone fatfs        https://github.com/nzc21489/fatfs.git        abb3eb78e7b2de1c935dc98f4e00bb6f60d0e523
clone ESP8266Audio https://github.com/nzc21489/ESP8266Audio.git bfd3e3a11c9aaa875b56b5370359178224bf1071
clone sd_pico      https://github.com/nzc21489/sd_pico.git      62f126ccffd28f63260daf1b886c70a661a3530f
clone pico_sdio    https://github.com/nzc21489/pico_sdio.git    f5b48c6f2613d053bb1c26c6e9c47efad34298c7
clone SPI_pico     https://github.com/nzc21489/SPI_pico.git     b0724f8f97060b18883495ec8a5f02a671fbf5ac
# USB stack of the RP2040 build: the TinyUSB of pico-sdk 1.3.1 (0.12). The
# USB-DAC did not work with Windows 11 on the TinyUSB 0.18 of pico-sdk 2.x.
clone tinyusb-0.12 https://github.com/hathach/tinyusb.git        4bfab30c02279a0530e1a56f4a7c539f2d35a293

if [ "${1:-}" = "--sdk" ]; then
    SDK_DIR="${SDK_DIR:-$ROOT/../sdk}"
    mkdir -p "$SDK_DIR"
    if [ ! -d "$SDK_DIR/pico-sdk-2" ]; then
        git clone -q --depth 1 -b 2.3.1 https://github.com/raspberrypi/pico-sdk.git "$SDK_DIR/pico-sdk-2"
        git -C "$SDK_DIR/pico-sdk-2" submodule update -q --init --depth 1 lib/tinyusb
    fi
    echo
    echo "export PICO_SDK_PATH=$SDK_DIR/pico-sdk-2"
fi
