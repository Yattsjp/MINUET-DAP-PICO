project(audio_out)

add_library(audio_out STATIC
    audio_out.cpp
    AudioGeneratorFLACPico.cpp
)

pico_generate_pio_header(audio_out ${CMAKE_CURRENT_LIST_DIR}/audio_i2s_slave.pio)

target_include_directories(audio_out PUBLIC ${CMAKE_CURRENT_LIST_DIR})

target_link_libraries(audio_out pico_stdlib hardware_pio hardware_dma hardware_irq libflac)
