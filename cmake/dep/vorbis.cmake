dnc_dependency(vorbis xiph/vorbis 0657aee69dec8508a0011f47f3b69d7538e9d262
    DOWNLOAD_ONLY YES)
file(GLOB vorbis_sources CONFIGURE_DEPENDS "${vorbis_SOURCE_DIR}/lib/*.c")
# misc.c is upstream's standalone pthread allocation debugger.
list(FILTER vorbis_sources EXCLUDE REGEX "/(psytune|tone|barkmel|vorbisenc|misc)[.]c$")
add_library(vorbis STATIC ${vorbis_sources})
target_include_directories(vorbis PUBLIC "${vorbis_SOURCE_DIR}/include" PRIVATE "${vorbis_SOURCE_DIR}/lib")
target_link_libraries(vorbis PUBLIC ogg)
