dnc_dependency(dr_libs mackron/dr_libs aec2dd20667f54acfdb66031217df6d240f56c52
    DOWNLOAD_ONLY YES)
add_library(dr_mp3 STATIC third_party/wrapper/dr_mp3.c)
target_include_directories(dr_mp3 PUBLIC "${dr_libs_SOURCE_DIR}")
target_compile_definitions(dr_mp3 PUBLIC DR_MP3_NO_STDIO PRIVATE DR_MP3_IMPLEMENTATION DR_MP3_FLOAT_OUTPUT)

add_library(dr_flac STATIC third_party/wrapper/dr_flac.c)
target_include_directories(dr_flac PUBLIC "${dr_libs_SOURCE_DIR}")
target_compile_definitions(dr_flac PUBLIC DR_FLAC_NO_STDIO DR_FLAC_NO_OGG PRIVATE DR_FLAC_IMPLEMENTATION)
