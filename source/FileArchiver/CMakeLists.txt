cmake_minimum_required(VERSION 3.30)
project(dnc_archiver LANGUAGES C CXX RC)

set(CMAKE_CXX_STANDARD 26)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(LIBDEFLATE_BUILD_SHARED_LIB OFF)
set(LIBDEFLATE_BUILD_GZIP OFF)
add_subdirectory(../../third_party/libdeflate libdeflate EXCLUDE_FROM_ALL)

add_library(archive STATIC LibImpl.cpp)
target_link_libraries(archive PRIVATE libdeflate::libdeflate_static)
target_compile_definitions(archive PUBLIC UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(archive PUBLIC
    "$<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra;-Wconversion;-Wshadow;-Werror;-fno-exceptions>")

add_executable(FileArchiver WIN32 WinMain.cpp MainWindow.cpp FileArchiver.rc)
target_link_libraries(FileArchiver PRIVATE archive comctl32 comdlg32 shell32)
target_link_options(FileArchiver PRIVATE -municode -static)

enable_testing()
add_executable(archive_test test.cpp)
target_link_libraries(archive_test PRIVATE archive)
target_link_options(archive_test PRIVATE -static)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_test(NAME archive_roundtrip COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" "$<TARGET_FILE:archive_test>")
