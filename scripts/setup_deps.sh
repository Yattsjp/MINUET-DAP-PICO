#!/usr/bin/env bash
# Clone the libraries used by Pico Pi DAP Zero at the tested commits and
# apply the v0.4 patches from ./patches.
#
#   ./scripts/setup_deps.sh            # in the repository root
#
# Optional: SDK_DIR=/path/to/sdk ./scripts/setup_deps.sh --sdk
#   also fetches pico-sdk 1.3.1 + pico-extras sdk-1.3.1 into $SDK_DIR and
#   patches the SDK host tools (pioasm / elf2uf2) for GCC 13 or newer.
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
clone pico_i2s     https://github.com/nzc21489/pico_i2s.git     3f011ed82a94ed3da4ea2e5ac9f600b04782b58b
clone TJpg_Decoder https://github.com/nzc21489/TJpg_Decoder.git 2ca5b02faed2d710344db9f14d6405d918b9575d
clone fatfs        https://github.com/nzc21489/fatfs.git        abb3eb78e7b2de1c935dc98f4e00bb6f60d0e523
clone ESP8266Audio https://github.com/nzc21489/ESP8266Audio.git bfd3e3a11c9aaa875b56b5370359178224bf1071
clone sd_pico      https://github.com/nzc21489/sd_pico.git      62f126ccffd28f63260daf1b886c70a661a3530f
clone pico_sdio    https://github.com/nzc21489/pico_sdio.git    f5b48c6f2613d053bb1c26c6e9c47efad34298c7
clone SPI_pico     https://github.com/nzc21489/SPI_pico.git     b0724f8f97060b18883495ec8a5f02a671fbf5ac
clone utfcpp       https://github.com/nemtrif/utfcpp.git        e8d9f678e249b8553a168c5b3656231745428a33

if [ "${1:-}" = "--sdk" ]; then
    SDK_DIR="${SDK_DIR:-$ROOT/../sdk}"
    mkdir -p "$SDK_DIR"
    if [ ! -d "$SDK_DIR/pico-sdk" ]; then
        git clone -q --depth 1 -b 1.3.1 https://github.com/raspberrypi/pico-sdk.git "$SDK_DIR/pico-sdk"
        git -C "$SDK_DIR/pico-sdk" submodule update -q --init --depth 1 lib/tinyusb
    fi
    if git -C "$SDK_DIR/pico-sdk" apply --check "$ROOT/patches/pico-sdk-1.3.1-host-tools-gcc13.patch" 2>/dev/null; then
        git -C "$SDK_DIR/pico-sdk" apply "$ROOT/patches/pico-sdk-1.3.1-host-tools-gcc13.patch"
        echo "pico-sdk: host tools patched for GCC 13"
    fi
    if [ ! -d "$SDK_DIR/pico-extras" ]; then
        git clone -q -b sdk-1.3.1 https://github.com/raspberrypi/pico-extras.git "$SDK_DIR/pico-extras"
    fi
    echo
    echo "export PICO_SDK_PATH=$SDK_DIR/pico-sdk"
    echo "export PICO_EXTRAS_PATH=$SDK_DIR/pico-extras"
fi
