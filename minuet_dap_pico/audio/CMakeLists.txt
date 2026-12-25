project(audio_out)

add_library(audio_out STATIC
    audio_out.cpp
    upsampler.cpp
    ups_fir.S
    eq.cpp
    fx.cpp
    eq_m0.S
    eq_xf_m0.S
    sd_source.cpp
    flac_decoder.cpp
    m4a_decoder.cpp
    stream_decoders.cpp
    wav_decoder.cpp
    mp4_demux.cpp
    alac/ALACDecoder.cpp
    alac/ALACBitUtilities.c
    alac/ag_dec.c
    alac/dp_dec.c
    alac/matrix_dec.c
    alac/EndianPortable.c
)

pico_generate_pio_header(audio_out ${CMAKE_CURRENT_LIST_DIR}/audio_i2s_slave.pio)

target_include_directories(audio_out PUBLIC ${CMAKE_CURRENT_LIST_DIR})

target_link_libraries(audio_out pico_stdlib hardware_pio hardware_dma hardware_irq fatfs libflac libhelix-aac libhelix-mp3 opusfile libopus libogg)

# heap of the decoders and the artwork decoders (dec_heap.h); the C decoder
# libraries get it through dec_heap_redirect.h (see the top CMakeLists.txt)
add_library(dec_heap STATIC dec_heap.c)
target_include_directories(dec_heap PUBLIC ${CMAKE_CURRENT_LIST_DIR})
# size: MINUET_DHEAP_SIZE of the board header (minuet_dap_pico/boards)
target_link_libraries(dec_heap pico_stdlib)
target_link_libraries(audio_out dec_heap)
