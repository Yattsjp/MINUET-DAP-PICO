# pngle: streaming PNG decoder (MIT, kikuchan), inflate from miniz (public domain)
add_library(pngle STATIC pngle.c miniz.c)
target_include_directories(pngle PUBLIC ${CMAKE_CURRENT_LIST_DIR})
# no gamma correction (no floating point tables), smaller and faster
target_compile_definitions(pngle PUBLIC PNGLE_NO_GAMMA_CORRECTION MINIZ_NO_STDIO MINIZ_NO_TIME MINIZ_NO_ARCHIVE_APIS)
target_compile_options(pngle PRIVATE -O2 -w)
