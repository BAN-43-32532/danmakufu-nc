add_executable(dnc_preview_test preview.cpp)
target_link_libraries(dnc_preview_test PRIVATE dnc_engine dnc_log)
include("${CMAKE_CURRENT_SOURCE_DIR}/${platform}.cmake")
target_sources(dnc_graphics_test PRIVATE FILE_SET texture TYPE CXX_MODULES FILES texture.cppm)
add_test(NAME media COMMAND dnc_media_test "${CMAKE_CURRENT_SOURCE_DIR}/media")
set_tests_properties(media PROPERTIES ENVIRONMENT "SDL_VIDEO_DRIVER=offscreen;SDL_AUDIO_DRIVER=dummy;LIBGL_ALWAYS_SOFTWARE=1")
add_dependencies(dnc_graphics_test dnc_media_test)

target_sources(dnc_stg_test PRIVATE motion_smooth.cpp)

add_library(dnc_test_quadmath STATIC EXCLUDE_FROM_ALL)
target_sources(dnc_test_quadmath PUBLIC FILE_SET CXX_MODULES BASE_DIRS "${PROJECT_SOURCE_DIR}/third_party/wrapper"
    FILES "${PROJECT_SOURCE_DIR}/third_party/wrapper/quadmath.cppm")
set_property(SOURCE "${PROJECT_SOURCE_DIR}/third_party/wrapper/quadmath.cppm" APPEND PROPERTY
    COMPILE_OPTIONS "$<$<CXX_COMPILER_ID:Clang>:-idirafter;${dnc_quadmath_dir}>")
target_link_libraries(dnc_test_quadmath PRIVATE dnc_checks)
dnc_configure_compiler(dnc_test_quadmath)
foreach(target IN ITEMS dnc_script_test dnc_simd_test)
    target_link_libraries(${target} PRIVATE dnc_test_quadmath)
endforeach()
