cmake_minimum_required(VERSION 4.5)
set(CMAKE_BUILD_TYPE_INIT Release)
set(CMAKE_CXX_STANDARD 26)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

# Compiler identification and try_compile run before the platform launchers exist.
set(dnc_temp_dir "${CMAKE_BINARY_DIR}/.tmp")
file(MAKE_DIRECTORY "${dnc_temp_dir}")
foreach(name IN ITEMS TMP TEMP TMPDIR)
    set(ENV{${name}} "${dnc_temp_dir}")
endforeach()

project(dnc VERSION 0.3.0 LANGUAGES C CXX)

set(DNC_VERSION_REVISION 0)
set(DNC_VERSION_TAG "v${PROJECT_VERSION}")
set(DNC_VERSION_NUMBER "${PROJECT_VERSION_MAJOR},${PROJECT_VERSION_MINOR},${PROJECT_VERSION_PATCH},${DNC_VERSION_REVISION}")

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

include(cmake/option.cmake)
include(cmake/platform.cmake)
include(cmake/optimization.cmake)
include(cmake/dep.cmake)

# Only project modules import std. Keep vendor targets out of BMI synthesis.
set(CMAKE_CXX_SCAN_FOR_MODULES ON)
set(CMAKE_CXX_MODULE_STD ON)
include(cmake/engine.cmake)
include(cmake/app.cmake)
include(cmake/media.cmake)
foreach(directory IN LISTS dnc_test_directories)
    include(cmake/test.cmake)
    add_subdirectory(${directory})
endforeach()
