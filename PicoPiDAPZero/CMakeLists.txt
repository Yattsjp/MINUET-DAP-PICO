project(PicoPiDAPZero)

set_source_files_properties(player_main.cpp player_engine.cpp player_settings.cpp clock_gen.cpp PROPERTIES COMPILE_FLAGS -fexceptions)
set_source_files_properties(PicoPiDAPZero_core1.cpp PROPERTIES COMPILE_FLAGS -fexceptions)
set_source_files_properties(bmp_shinonome16.cpp PROPERTIES COMPILE_FLAGS -fexceptions)

add_subdirectory(Si5351)
add_subdirectory(uac2)
add_subdirectory(DAC)
add_subdirectory(audio)

#-- MINUET DAP PICO: one firmware for the Pico Pi DAP Zero boards --
# (standard / Model B / external clock board / FPGA delta-sigma DAC are
#  found at start-up or chosen on the System screen)
add_executable(MINUET_DAP_PICO
        player_main.cpp
        player_engine.cpp
        player_settings.cpp
        clock_gen.cpp
        PicoPiDAPZero_core1.cpp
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
        )

target_link_libraries(MINUET_DAP_PICO pico_stdlib pico_multicore fatfs sd_pico hardware_i2c hardware_adc pico_tag tft_espi TJpg_Decoder hardware_pwm si5351 tinyusb_device tinyusb_board pico_uac2 dac audio_out hardware_vreg pngle)

# a failed malloc returns NULL (the decoders stop with an error) instead of
# stopping the whole player
target_compile_definitions(MINUET_DAP_PICO PRIVATE PICO_MALLOC_PANIC=0)

pico_enable_stdio_usb(MINUET_DAP_PICO 1)

pico_add_extra_outputs(MINUET_DAP_PICO)
#-------------------------------------
