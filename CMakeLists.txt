cmake_minimum_required(VERSION 4.3)
set(CMAKE_BUILD_TYPE_INIT Release)
project(dnh_woo2 LANGUAGES C CXX RC)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_CXX_STANDARD 26)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

option(DNH_ENABLE_ANALYZER "Run GCC's static analyzer on engine targets" OFF)
option(DNH_ENABLE_LTO "Enable GCC link-time optimization" OFF)
set(DNH_PGO_MODE OFF CACHE STRING "GCC profile-guided optimization mode")
set_property(CACHE DNH_PGO_MODE PROPERTY STRINGS OFF GENERATE USE)

set(dnh_optimization_flags
    "$<$<BOOL:${DNH_ENABLE_LTO}>:-flto>"
    "$<$<STREQUAL:${DNH_PGO_MODE},GENERATE>:-fprofile-generate=${CMAKE_BINARY_DIR}/pgo>"
    "$<$<STREQUAL:${DNH_PGO_MODE},USE>:-fprofile-use=${CMAKE_BINARY_DIR}/pgo>")
add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:-m64;-march=x86-64;-mno-fma;-ffp-contract=off;${dnh_optimization_flags}>")
add_link_options(${dnh_optimization_flags})

function(dnh_apply_engine_checks target)
    target_compile_options(${target} PRIVATE
        "$<$<COMPILE_LANGUAGE:C,CXX>:-Wall;-Wextra;-Wshadow;-Wconversion>"
        "$<$<AND:$<COMPILE_LANGUAGE:C,CXX>,$<BOOL:${DNH_ENABLE_ANALYZER}>>:-fanalyzer>")
endfunction()

file(GLOB zlib_sources CONFIGURE_DEPENDS third_party/zlib/*.c)
add_library(zlib STATIC ${zlib_sources})
target_include_directories(zlib PUBLIC third_party/zlib)

add_library(ogg STATIC third_party/ogg/src/bitwise.c third_party/ogg/src/framing.c)
target_include_directories(ogg PUBLIC third_party/ogg/include)

file(GLOB vorbis_sources CONFIGURE_DEPENDS third_party/vorbis/lib/*.c)
add_library(vorbis STATIC ${vorbis_sources})
target_include_directories(vorbis PUBLIC third_party/vorbis/include PRIVATE third_party/vorbis/lib)
target_link_libraries(vorbis PUBLIC ogg)

add_library(dr_mp3 STATIC third_party/dr_mp3/dr_mp3.c)
target_include_directories(dr_mp3 PUBLIC third_party/dr_mp3)
target_compile_definitions(dr_mp3 PUBLIC DR_MP3_NO_STDIO PRIVATE DR_MP3_IMPLEMENTATION DR_MP3_FLOAT_OUTPUT)

add_library(dnh_engine STATIC)
target_sources(dnh_engine
    PUBLIC FILE_SET CXX_MODULES BASE_DIRS engine FILES
        engine/core/type.cppm engine/audio/audio.cppm engine/core/context.cppm
    PRIVATE engine/audio/decoder.cpp engine/audio/system.cpp)
target_compile_definitions(dnh_engine PRIVATE OV_EXCLUDE_STATIC_CALLBACKS)
target_link_libraries(dnh_engine PRIVATE vorbis dr_mp3 ole32)
dnh_apply_engine_checks(dnh_engine)

enable_testing()
add_executable(dnh_audio_test tests/audio.cpp)
target_link_libraries(dnh_audio_test PRIVATE dnh_engine -l:libstdc++.a -l:libwinpthread.a)
target_link_options(dnh_audio_test PRIVATE -static-libgcc -static-libstdc++)
add_test(NAME audio COMMAND dnh_audio_test)

set(executor source/TouhouDanmakufu/DnhExecutor)
file(GLOB woo_sources CONFIGURE_DEPENDS
    source/GcLib/gstd/*.cpp source/GcLib/directx/*.cpp
    source/TouhouDanmakufu/Common/*.cpp ${executor}/*.cpp)
add_executable(dnh_woo2 WIN32 ${woo_sources} ${executor}/DnhExecuter.rc)
target_include_directories(dnh_woo2 PRIVATE ${executor})
target_compile_definitions(dnh_woo2 PRIVATE WIN32 _WINDOWS UNICODE _UNICODE)
target_link_options(dnh_woo2 PRIVATE -municode -static-libgcc -static-libstdc++)
target_link_libraries(dnh_woo2 PRIVATE
    zlib dnh_engine d3d9 d3dx9_43 dxguid dinput8 d3dxof dxerr9
    winmm comctl32 pdh gdi32 shlwapi psapi
    # Resolve libstdc++ thread and clock symbols before GCC adds its implicit libraries.
    -l:libstdc++.a -l:libwinpthread.a)

foreach(game IN ITEMS hsob dlw)
    set(playtest "${PROJECT_SOURCE_DIR}/playtest/${game}")
    add_custom_command(TARGET dnh_woo2 POST_BUILD
        COMMAND cmd /C if $<CONFIG:Release>==1 if exist "${playtest}/." "${CMAKE_COMMAND}" -E copy_if_different
                "$<TARGET_FILE:dnh_woo2>" "${playtest}/dnh_woo2.exe"
        VERBATIM)
endforeach()
