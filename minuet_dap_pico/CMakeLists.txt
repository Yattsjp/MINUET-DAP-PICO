project(minuet_dap_pico)

set_source_files_properties(player_main.cpp player_engine.cpp player_settings.cpp clock_gen.cpp PROPERTIES COMPILE_FLAGS -fexceptions)
set_source_files_properties(minuet_dap_pico_core1.cpp PROPERTIES COMPILE_FLAGS -fexceptions)

add_subdirectory(Si5351)
add_subdirectory(uac2)
add_subdirectory(DAC)
add_subdirectory(audio)

#-- Two firmware images from the same sources --
#   MINUET_DAP_PICO       the MINUET DAP PICO boards
#   MINUET_DAP_PICO_PPDZ  the Pico Pi DAP Zero series (MINUET_PPDZ: no charge
#                         control / low battery standby, original backlight
#                         PWM and USB current, settings in .ppdap)
# (standard / Model B / external clock board / FPGA delta-sigma DAC are
#  found at start-up or chosen on the System screen)
set(MINUET_SOURCES
        player_main.cpp
        player_engine.cpp
        player_settings.cpp
        clock_gen.cpp
        minuet_dap_pico_core1.cpp
        getDirectoryList.cpp
        split.cpp
        bmp_shinonome16.cpp
        ui/ui_gfx.cpp
        ui/ui_screens.cpp
        ui/spectrum.cpp
        usb_serial.c
        pico_i2c.cpp
        i2c_devices.cpp
        m4a_tag.cpp
        playlist.cpp
        charger.cpp
        eq_settings.cpp
        )

# the Pico Pi DAP Zero series is RP2040 only
if(PICO_PLATFORM MATCHES "^rp2350")
  set(MINUET_IMAGES MINUET_DAP_PICO)
else()
  set(MINUET_IMAGES MINUET_DAP_PICO MINUET_DAP_PICO_PPDZ)
endif()
foreach(fw ${MINUET_IMAGES})
  add_executable(${fw} ${MINUET_SOURCES})
  target_link_libraries(${fw} pico_stdlib pico_multicore fatfs sd_pico hardware_i2c hardware_adc pico_tag tft_espi TJpg_Decoder hardware_pwm si5351 tinyusb_device tinyusb_board pico_uac2 dac audio_out hardware_vreg pngle)
  # a failed malloc returns NULL (the decoders stop with an error) instead of
  # stopping the whole player
  target_compile_definitions(${fw} PRIVATE PICO_MALLOC_PANIC=0)
  # USB serial: usb_serial.c (the USB device is shared with the USB-DAC, so
  # the pico-sdk's own USB stdio is not used)
  pico_enable_stdio_usb(${fw} 0)
  pico_add_extra_outputs(${fw})
endforeach()
if(TARGET MINUET_DAP_PICO_PPDZ)
  target_compile_definitions(MINUET_DAP_PICO_PPDZ PRIVATE MINUET_PPDZ=1)
endif()
#-------------------------------------
