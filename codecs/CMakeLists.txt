# Codec libraries (no GPL code):
#   libFLAC, libogg, libopus, opusfile  BSD (Xiph.Org)  - from ESP8266Audio/src
#   Helix AAC                           RPSL 1.0        - from ESP8266Audio/src
#   Helix MP3                           RPSL 1.0        - codecs/helix-mp3
#   pngle (+ miniz inflate)             MIT / public domain - codecs/pngle
# The GPL parts of ESP8266Audio (its AudioGenerator / AudioFileSource / output
# classes and libmad) are not built.
set(ESPA ${CMAKE_SOURCE_DIR}/ESP8266Audio/src)

include_directories(
  ${ESPA}
  ${ESPA}/libflac
  ${ESPA}/libhelix-aac
  ${ESPA}/libogg
  ${ESPA}/libopus
  ${ESPA}/libopus/celt
  ${ESPA}/libopus/silk
  ${ESPA}/libopus/silk/fixed
  ${ESPA}/opusfile
  ${CMAKE_CURRENT_LIST_DIR}/helix-mp3/pub
  ${CMAKE_CURRENT_LIST_DIR}/helix-mp3/real
)

add_subdirectory(${ESPA}/libflac libflac)
add_subdirectory(${ESPA}/libhelix-aac libhelix-aac)
add_subdirectory(${ESPA}/libogg libogg)
add_subdirectory(${ESPA}/libopus libopus)
add_subdirectory(${ESPA}/opusfile opusfile)

file(GLOB HELIX_MP3_REAL ${CMAKE_CURRENT_LIST_DIR}/helix-mp3/real/*.c)
add_library(libhelix-mp3 STATIC
  ${CMAKE_CURRENT_LIST_DIR}/helix-mp3/mp3dec.c
  ${CMAKE_CURRENT_LIST_DIR}/helix-mp3/mp3tabs.c
  ${HELIX_MP3_REAL}
)
target_include_directories(libhelix-mp3 PUBLIC ${CMAKE_CURRENT_LIST_DIR}/helix-mp3/pub ${CMAKE_CURRENT_LIST_DIR}/helix-mp3/real)
target_link_libraries(libhelix-mp3 pico_stdlib)

# pngle: PNG artwork (MIT), with the inflate of miniz (public domain)
add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/pngle pngle)
