cmake_minimum_required(VERSION 3.12)

# RP2350 (cmake -DPICO_PLATFORM=rp2350-arm-s): the MINUET DAP PICO RP2354B
# board, its pico-sdk board header is minuet_dap_pico/boards/sdk
if(PICO_PLATFORM MATCHES "^rp2350" AND NOT PICO_BOARD)
  set(PICO_BOARD minuet_dap_pico_s02)
endif()
list(APPEND PICO_BOARD_HEADER_DIRS ${CMAKE_CURRENT_LIST_DIR}/minuet_dap_pico/boards/sdk)

# RP2040: the USB stack of pico-sdk 1.3.1 (TinyUSB 0.12, scripts/setup_deps.sh
# puts it in tinyusb-0.12/). With the TinyUSB 0.18 of pico-sdk 2.x, Windows 11
# could not open the USB-DAC stream ("形式を設定できませんでした"). The RP2350
# needs the newer one.
if(NOT PICO_PLATFORM MATCHES "^rp2350" AND NOT PICO_TINYUSB_PATH AND EXISTS ${CMAKE_CURRENT_LIST_DIR}/tinyusb-0.12/hw/bsp/rp2040)
  set(PICO_TINYUSB_PATH ${CMAKE_CURRENT_LIST_DIR}/tinyusb-0.12)
endif()
include(pico_sdk_import.cmake)

project(PicoPiDAP)

pico_sdk_init()

set(PICO_GCC_TRIPLE "")

set(CMAKE_C_FLAGS_RELEASE "${CMAKE_C_FLAGS_RELEASE} -Os -Wl,-s -ffunction-sections -fdata-sections -ffat-lto-objects")
set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE} -Os -Wl,-s -ffunction-sections -fdata-sections -fno-threadsafe-statics -ffat-lto-objects")
set(CMAKE_EXE_LINKER_FLAGS_RELEASE "${CMAKE_EXE_LINKER_FLAGS_RELEASE} -Wl,--gc-sections --use-linker-plugin -Wl,--print-memory-usage")

set(INCLUDE_DIR
  ${PROJECT_SOURCE_DIR}/minuet_dap_pico
  ${PROJECT_SOURCE_DIR}/minuet_dap_pico/Si5351
  ${PROJECT_SOURCE_DIR}/minuet_dap_pico/uac2
  ${PROJECT_SOURCE_DIR}/minuet_dap_pico/DAC
  ${PROJECT_SOURCE_DIR}/pico_tag
  ${PROJECT_SOURCE_DIR}/TJpg_Decoder/src
  ${PROJECT_SOURCE_DIR}/ESP8266Audio/src
  ${PROJECT_SOURCE_DIR}/codecs/helix-mp3/pub
  ${PROJECT_SOURCE_DIR}/fatfs
  ${PROJECT_SOURCE_DIR}/sd_pico
  ${PROJECT_SOURCE_DIR}/pico_sdio
  ${PROJECT_SOURCE_DIR}/pico_sdio/include
  ${PROJECT_SOURCE_DIR}/TFT_eSPI
  ${PROJECT_SOURCE_DIR}/SPI_pico
  ${PICO_SDK_PATH}
)

# GPIO numbers of the board: minuet_dap_pico/boards/board_pins.h, included
# into every C / C++ file (the libraries too). The RP2350 build is the coming
# MINUET DAP PICO board (RP2354B, S02 draft); the RP2040 build the Pico Pi DAP
# Zero series and the MINUET DAP PICO (Si5351A) boards up to rev 0.4.
if(PICO_PLATFORM MATCHES "^rp2350")
  add_compile_definitions(MINUET_BOARD_S02=1)
endif()
add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:SHELL:-include ${CMAKE_CURRENT_LIST_DIR}/minuet_dap_pico/boards/board_pins.h>")

add_compile_definitions(
        ARDUINO_ARCH_RP2040
        sdio_4pin=1
        CFG_TUSB_MCU=OPT_MCU_RP2040
        CFG_TUD_AUDIO_ENABLE_FEEDBACK_EP=1
        CFG_TUD_AUDIO_ENABLE_EP_OUT=1
        )

# ---- build option (cmake -DSYS_CLOCK_KHZ=...); SD fast reads and 250 MHz are
# ---- chosen on the System screen
set(SYS_CLOCK_KHZ 200000 CACHE STRING "System clock in kHz (133000 = v0.3 setting)")
add_compile_definitions(SYS_CLOCK_KHZ=${SYS_CLOCK_KHZ})

include_directories("${INCLUDE_DIR}")

add_subdirectory(minuet_dap_pico)
add_subdirectory(codecs)
add_subdirectory(fatfs)
add_subdirectory(sd_pico)
add_subdirectory(pico_sdio)
add_subdirectory(TFT_eSPI)
add_subdirectory(SPI_pico)
add_subdirectory(pico_tag)
add_subdirectory(TJpg_Decoder)

# the C decoder libraries allocate from the decoder heap: their buffers are
# kept apart from the small objects of the player (no fragmentation)
cmake_policy(SET CMP0079 NEW)
foreach(lib libflac libhelix-aac libhelix-mp3 opusfile libopus celt silk fixed libogg pngle)
  if(TARGET ${lib})
    target_compile_options(${lib} PRIVATE "$<$<COMPILE_LANGUAGE:C>:SHELL:-include ${CMAKE_CURRENT_LIST_DIR}/minuet_dap_pico/audio/dec_heap_redirect.h>")
    target_link_libraries(${lib} dec_heap)
  endif()
endforeach()
