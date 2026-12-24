dnc_dependency(libdeflate ebiggers/libdeflate d168ceba9e89e6db03f463dfb0b05e1cf5dd2cf3
    DOWNLOAD_ONLY YES)
set(deflate_dir "${libdeflate_SOURCE_DIR}/lib")
add_library(deflate STATIC
    ${deflate_dir}/utils.c ${deflate_dir}/adler32.c ${deflate_dir}/crc32.c
    ${deflate_dir}/deflate_compress.c ${deflate_dir}/zlib_compress.c
    ${deflate_dir}/deflate_decompress.c ${deflate_dir}/zlib_decompress.c)
target_include_directories(deflate SYSTEM PUBLIC "${libdeflate_SOURCE_DIR}")

if(DNC_X86_64)
    target_sources(deflate PRIVATE "${deflate_dir}/x86/cpu_features.c")
endif()
