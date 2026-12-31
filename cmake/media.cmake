# Shared offline media fixture. The Web runner embeds only the deterministic test inputs.
add_executable(dnc_media_test EXCLUDE_FROM_ALL test/media.cpp)
target_sources(dnc_media_test PRIVATE FILE_SET CXX_MODULES FILES test/texture.cppm)
target_link_libraries(dnc_media_test PRIVATE dnc_engine dnc_log)
target_compile_definitions(dnc_media_test PRIVATE "$<$<PLATFORM_ID:Windows>:DNC_MEDIA_WINDOWS>")
target_link_options(dnc_media_test PRIVATE
    "$<$<PLATFORM_ID:Emscripten>:-sUSE_FREETYPE=1;-sMIN_WEBGL_VERSION=2;-sMAX_WEBGL_VERSION=2;-sFULL_ES3=1;-sALLOW_MEMORY_GROWTH=1;-sINITIAL_MEMORY=268435456;-sSTACK_SIZE=4194304;-sEXIT_RUNTIME=1;--embed-file;${PROJECT_SOURCE_DIR}/test/media@/media>")
dnc_configure_executable_lto(dnc_media_test dnc_link_test "$<BOOL:${DNC_TEST_LTO}>")
