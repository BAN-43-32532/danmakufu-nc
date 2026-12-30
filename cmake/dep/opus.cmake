# Xiph Opus 1.6.1 with its architecture dispatch, and opusfile 0.12 without HTTP/TLS.
dnc_dependency(opus xiph/opus 22244de5a79bd1d6d623c32e72bf1954b56235be DOWNLOAD_ONLY YES)
function(dnc_opus_decoder)
    set(BUILD_TESTING OFF)
    set(BUILD_SHARED_LIBS OFF)
    foreach(feature IN ITEMS BUILD_SHARED_LIBRARY BUILD_TESTING BUILD_PROGRAMS CUSTOM_MODES
            FIXED_POINT DISABLE_INTRINSICS INSTALL_PKG_CONFIG_MODULE INSTALL_CMAKE_CONFIG_MODULE DRED OSCE)
        set(OPUS_${feature} OFF CACHE BOOL "" FORCE)
    endforeach()
    add_subdirectory("${opus_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/vendor/opus" EXCLUDE_FROM_ALL)
    target_compile_options(opus PRIVATE -ffunction-sections -fdata-sections)
endfunction()
dnc_opus_decoder()
dnc_dependency(opusfile xiph/opusfile a55c164e9891a9326188b7d4d216ec9a88373739 DOWNLOAD_ONLY YES)
add_library(opusfile STATIC ${opusfile_SOURCE_DIR}/src/info.c ${opusfile_SOURCE_DIR}/src/internal.c
    ${opusfile_SOURCE_DIR}/src/stream.c ${opusfile_SOURCE_DIR}/src/opusfile.c)
target_include_directories(opusfile PUBLIC "${opusfile_SOURCE_DIR}/include" "${opus_SOURCE_DIR}/include")
target_compile_options(opusfile PRIVATE -ffunction-sections -fdata-sections)
target_link_libraries(opusfile PUBLIC ogg opus)
