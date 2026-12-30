dnc_dependency(libdeflate ebiggers/libdeflate d168ceba9e89e6db03f463dfb0b05e1cf5dd2cf3
    DOWNLOAD_ONLY YES)
set(deflate_dir "${libdeflate_SOURCE_DIR}/lib")
add_library(deflate STATIC
    ${deflate_dir}/utils.c ${deflate_dir}/adler32.c ${deflate_dir}/crc32.c
    ${deflate_dir}/deflate_compress.c ${deflate_dir}/zlib_compress.c
    ${deflate_dir}/deflate_decompress.c ${deflate_dir}/zlib_decompress.c)
target_include_directories(deflate SYSTEM PUBLIC "${libdeflate_SOURCE_DIR}")

# Static MinGW builds have no ELF visibility. Preserve stack alignment and LTO diagnostics.
file(READ "${deflate_dir}/lib_common.h" deflate_header)
string(REPLACE [[__attribute__((visibility("default")))]] "" deflate_header "${deflate_header}")
string(REPLACE "../common_defs.h" "common_defs.h" deflate_header "${deflate_header}")
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/deflate_static.h" CONTENT "${deflate_header}" @ONLY)
target_compile_options(deflate PRIVATE "$<$<BOOL:${MINGW}>:-include${CMAKE_CURRENT_BINARY_DIR}/deflate_static.h>")

foreach(source IN LISTS dnc_deflate_cpu)
    target_sources(deflate PRIVATE "${deflate_dir}/${source}")
endforeach()
