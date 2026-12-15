project(PicoPiDAPZero)

set_source_files_properties(player_main.cpp player_engine.cpp player_settings.cpp clock_gen.cpp PROPERTIES COMPILE_FLAGS -fexceptions)
set_source_files_properties(PicoPiDAPZero_core1.cpp PROPERTIES COMPILE_FLAGS -fexceptions)
set_source_files_properties(PicoPiDAPZero_wav.cpp PROPERTIES COMPILE_FLAGS -fexceptions)
set_source_files_properties(bmp_shinonome16.cpp PROPERTIES COMPILE_FLAGS -fexceptions)

add_subdirectory(Si5351)
add_subdirectory(uac2)
add_subdirectory(DAC)
add_subdirectory(audio)

#-- MINUET DAP PICO (Pico Pi DAP Zero hardware) --
add_executable(MINUET_DAP_PICO
        player_main.cpp
        player_engine.cpp
        player_settings.cpp
        clock_gen.cpp
        PicoPiDAPZero_core1.cpp
        PicoPiDAPZero_wav.cpp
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
        )

target_compile_definitions(MINUET_DAP_PICO PRIVATE

)

target_link_libraries(MINUET_DAP_PICO pico_stdlib pico_multicore fatfs sd_pico hardware_i2c hardware_adc pico_tag tft_espi TJpg_Decoder hardware_pwm si5351 tinyusb_device tinyusb_board pico_uac2 dac audio_out hardware_vreg)

pico_enable_stdio_usb(MINUET_DAP_PICO 1)

pico_add_extra_outputs(MINUET_DAP_PICO)
#-------------------------------------

#-- MINUET DAP PICO (Pico Pi DAP Zero hardware) Model B --
add_executable(MINUET_DAP_PICO_ModelB
        player_main.cpp
        player_engine.cpp
        player_settings.cpp
        clock_gen.cpp
        PicoPiDAPZero_core1.cpp
        PicoPiDAPZero_wav.cpp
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
        )

target_compile_definitions(MINUET_DAP_PICO_ModelB PRIVATE
        ModelB=1
)

target_link_libraries(MINUET_DAP_PICO_ModelB pico_stdlib pico_multicore fatfs sd_pico hardware_i2c hardware_adc pico_tag tft_espi TJpg_Decoder hardware_pwm si5351 tinyusb_device tinyusb_board pico_uac2_ModelB dac audio_out hardware_vreg)

pico_enable_stdio_usb(MINUET_DAP_PICO_ModelB 1)

pico_add_extra_outputs(MINUET_DAP_PICO_ModelB)
#-------------------------------------

#-- MINUET DAP PICO (Pico Pi DAP Zero hardware) External clock --
add_executable(MINUET_DAP_PICO_EXT_CLK
        player_main.cpp
        player_engine.cpp
        player_settings.cpp
        clock_gen.cpp
        PicoPiDAPZero_core1.cpp
        PicoPiDAPZero_wav.cpp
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
        )

target_compile_definitions(MINUET_DAP_PICO_EXT_CLK PRIVATE
        EXT_CLK=1
)

target_link_libraries(MINUET_DAP_PICO_EXT_CLK pico_stdlib pico_multicore fatfs sd_pico hardware_i2c hardware_adc pico_tag tft_espi TJpg_Decoder hardware_pwm si5351 tinyusb_device tinyusb_board pico_uac2 dac audio_out hardware_vreg)

pico_enable_stdio_usb(MINUET_DAP_PICO_EXT_CLK 1)

pico_add_extra_outputs(MINUET_DAP_PICO_EXT_CLK)
#-------------------------------------

#-- MINUET DAP PICO (Pico Pi DAP Zero hardware) + FPGA_DeltaSigma --
add_executable(MINUET_DAP_PICO_FPGA_DeltaSigma
        player_main.cpp
        player_engine.cpp
        player_settings.cpp
        clock_gen.cpp
        PicoPiDAPZero_core1.cpp
        PicoPiDAPZero_wav.cpp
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
        )

target_compile_definitions(MINUET_DAP_PICO_FPGA_DeltaSigma PRIVATE
    DAC_FPGA_DeltaSigma=1
)

target_link_libraries(MINUET_DAP_PICO_FPGA_DeltaSigma pico_stdlib pico_multicore fatfs sd_pico hardware_i2c hardware_adc pico_tag tft_espi TJpg_Decoder hardware_pwm si5351 tinyusb_device tinyusb_board pico_uac2 dac audio_out hardware_vreg)

pico_enable_stdio_usb(MINUET_DAP_PICO_FPGA_DeltaSigma 1)

pico_add_extra_outputs(MINUET_DAP_PICO_FPGA_DeltaSigma)
#-------------------------------------

#-- MINUET DAP PICO (Pico Pi DAP Zero hardware) + FPGA_DeltaSigma_EXT_CLK --
add_executable(MINUET_DAP_PICO_FPGA_DeltaSigma_EXT_CLK
        player_main.cpp
        player_engine.cpp
        player_settings.cpp
        clock_gen.cpp
        PicoPiDAPZero_core1.cpp
        PicoPiDAPZero_wav.cpp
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
        )

target_compile_definitions(MINUET_DAP_PICO_FPGA_DeltaSigma_EXT_CLK PRIVATE
    DAC_FPGA_DeltaSigma=1
    EXT_CLK=1
)

target_link_libraries(MINUET_DAP_PICO_FPGA_DeltaSigma_EXT_CLK pico_stdlib pico_multicore fatfs sd_pico hardware_i2c hardware_adc pico_tag tft_espi TJpg_Decoder hardware_pwm si5351 tinyusb_device tinyusb_board pico_uac2 dac audio_out hardware_vreg)

pico_enable_stdio_usb(MINUET_DAP_PICO_FPGA_DeltaSigma_EXT_CLK 1)

pico_add_extra_outputs(MINUET_DAP_PICO_FPGA_DeltaSigma_EXT_CLK)
#-------------------------------------