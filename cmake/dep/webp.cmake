# libwebp 1.6.0. Only the upstream webpdecoder dependency graph is built.
dnc_dependency(webp webmproject/libwebp 4fa21912338357f89e4fd51cf2368325b59e9bd9
    DOWNLOAD_ONLY YES)
function(dnc_webp_decoder)
    foreach(tool IN ITEMS ANIM_UTILS CWEBP DWEBP GIF2WEBP IMG2WEBP VWEBP WEBPINFO
            LIBWEBPMUX WEBPMUX EXTRAS WEBP_JS FUZZTEST)
        set(WEBP_BUILD_${tool} OFF CACHE BOOL "" FORCE)
    endforeach()
    set(WEBP_ENABLE_SIMD ON CACHE BOOL "" FORCE)
    set(BUILD_SHARED_LIBS OFF)
    add_subdirectory("${webp_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/vendor/webp" EXCLUDE_FROM_ALL)
    foreach(target IN ITEMS webpdecode webpdspdecode webputilsdecode)
        target_compile_options(${target} PRIVATE -ffunction-sections -fdata-sections
            "$<$<PLATFORM_ID:Emscripten>:-msimd128>")
    endforeach()
endfunction()
dnc_webp_decoder()
