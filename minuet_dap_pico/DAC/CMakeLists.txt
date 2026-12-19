project(DAC)

add_library(dac STATIC
    cs4398.cpp
    pcm512x.cpp
    pcm1795.cpp
    ak449x.cpp
    bd34352.cpp
    bd34301.cpp
    general_i2s.cpp
    es9038q2m.cpp
    es9039.cpp
    ak4191.cpp
)

target_link_libraries(dac pico_stdlib hardware_i2c)