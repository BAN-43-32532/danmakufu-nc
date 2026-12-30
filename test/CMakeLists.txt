include("${CMAKE_CURRENT_SOURCE_DIR}/${platform}.cmake")

add_library(dnc_test_quadmath STATIC EXCLUDE_FROM_ALL)
target_sources(dnc_test_quadmath PUBLIC FILE_SET CXX_MODULES BASE_DIRS "${PROJECT_SOURCE_DIR}/third_party/wrapper"
    FILES "${PROJECT_SOURCE_DIR}/third_party/wrapper/quadmath.cppm")
target_compile_options(dnc_test_quadmath PRIVATE "$<$<CXX_COMPILER_ID:Clang>:-idirafter;${dnc_quadmath_dir}>")
dnc_configure_compiler(dnc_test_quadmath)
foreach(target IN ITEMS dnc_script_test dnc_simd_test)
    target_link_libraries(${target} PRIVATE dnc_test_quadmath)
endforeach()
