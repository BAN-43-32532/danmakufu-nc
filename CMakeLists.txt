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
option(DNH_ENABLE_UBSAN "Run GCC trap-mode UBSan and stack protector on engine targets" OFF)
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
        "$<$<AND:$<COMPILE_LANGUAGE:C,CXX>,$<BOOL:${DNH_ENABLE_ANALYZER}>>:-fanalyzer>"
        "$<$<BOOL:${DNH_ENABLE_UBSAN}>:-fsanitize=undefined;-fsanitize-undefined-trap-on-error;-fstack-protector-strong>")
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

# Keep Windows video and HID/XInput, without SDL's legacy DirectInput backend.
foreach(feature IN ITEMS STATIC DISABLE_INSTALL VIDEO EVENTS JOYSTICK HAPTIC HIDAPI XINPUT)
    set(SDL_${feature} ON CACHE BOOL "" FORCE)
endforeach()
foreach(feature IN ITEMS SHARED TEST_LIBRARY TESTS EXAMPLES INSTALL AUDIO RENDER GPU CAMERA DIALOG DIRECTX)
    set(SDL_${feature} OFF CACHE BOOL "" FORCE)
endforeach()
add_subdirectory(third_party/sdl3 EXCLUDE_FROM_ALL)

add_library(dnh_engine STATIC)
target_sources(dnh_engine
    PUBLIC FILE_SET CXX_MODULES BASE_DIRS engine FILES
        engine/core/type.cppm engine/audio/audio.cppm engine/core/context.cppm
        engine/platform/platform.cppm engine/math/math.cppm engine/image/image.cppm engine/graphics/graphics.cppm
        engine/text/text.cppm engine/shader/shader.cppm
    PRIVATE engine/audio/decoder.cpp engine/audio/system.cpp
        engine/platform/clock.cpp engine/platform/input.cpp engine/platform/window.cpp
        engine/image/image.cpp engine/graphics/d3d12.cpp engine/graphics/d3d11.cpp engine/text/text.cpp engine/shader/shader.cpp)
set_source_files_properties(engine/graphics/d3d12.cpp engine/graphics/d3d11.cpp engine/text/text.cpp engine/shader/shader.cpp
    PROPERTIES COMPILE_DEFINITIONS "CINTERFACE;COBJMACROS;WIDL_C_INLINE_WRAPPERS")
set_source_files_properties(engine/audio/system.cpp PROPERTIES COMPILE_DEFINITIONS "CINTERFACE;COBJMACROS")
target_compile_definitions(dnh_engine PRIVATE OV_EXCLUDE_STATIC_CALLBACKS)
target_link_libraries(dnh_engine PRIVATE zlib d3d12 d3d11 dxgi d3dcompiler_47 dwrite vorbis dr_mp3 ole32 SDL3::SDL3-static
    # Resolve GCC TLS and unwind helpers before the implicit dynamic pthread import.
    -l:libstdc++.a -l:libgcc.a -l:libgcc_eh.a -l:libwinpthread.a)
dnh_apply_engine_checks(dnh_engine)

enable_testing()
foreach(name IN ITEMS audio platform graphics shader)
    set(target dnh_${name}_test)
    add_executable(${target} tests/${name}.cpp)
    target_link_libraries(${target} PRIVATE dnh_engine)
    target_link_options(${target} PRIVATE -static-libgcc -static-libstdc++)
    dnh_apply_engine_checks(${target})
    add_test(NAME ${name} COMMAND ${target})
endforeach()
target_link_libraries(dnh_graphics_test PRIVATE zlib)
target_link_libraries(dnh_platform_test PRIVATE SDL3::SDL3-static)
target_compile_definitions(dnh_platform_test PRIVATE _WIN32_WINNT=0x0A00)

set(executor source/TouhouDanmakufu/DnhExecutor)
file(GLOB woo_sources CONFIGURE_DEPENDS
    source/GcLib/gstd/*.cpp source/GcLib/directx/*.cpp
    source/TouhouDanmakufu/Common/*.cpp ${executor}/*.cpp)
add_executable(dnh_woo2 WIN32 ${woo_sources} ${executor}/DnhExecuter.rc)
set_property(SOURCE ${executor}/DnhExecuter.rc APPEND PROPERTY OBJECT_DEPENDS
    "${PROJECT_SOURCE_DIR}/${executor}/dnh_woo2.manifest")
target_include_directories(dnh_woo2 PRIVATE ${executor})
target_compile_definitions(dnh_woo2 PRIVATE WIN32 _WINDOWS UNICODE _UNICODE)
# Keep GCC's end files except the second RT_MANIFEST injected by WinLibs.
execute_process(COMMAND "${CMAKE_CXX_COMPILER}" -dumpspecs OUTPUT_VARIABLE gcc_specs)
string(REGEX MATCH "\\*endfile:\n[^\n]+" end_files "${gcc_specs}")
string(REPLACE "%{!shared:%:if-exists(default-manifest.o%s)}" "" end_files "${end_files}")
file(CONFIGURE OUTPUT woo.specs CONTENT "@end_files@\n\n" @ONLY)
target_link_options(dnh_woo2 PRIVATE -specs=${CMAKE_CURRENT_BINARY_DIR}/woo.specs -municode -static-libgcc -static-libstdc++)
target_link_libraries(dnh_woo2 PRIVATE
    zlib dnh_engine SDL3::SDL3-static
    winmm comctl32 pdh gdi32 shlwapi psapi)

foreach(game IN ITEMS hsob dlw)
    set(playtest "${PROJECT_SOURCE_DIR}/playtest/${game}")
    add_custom_command(TARGET dnh_woo2 POST_BUILD
        COMMAND cmd /C if $<CONFIG:Release>==1 if exist "${playtest}/." "${CMAKE_COMMAND}" -E copy_if_different
                "$<TARGET_FILE:dnh_woo2>" "${playtest}/dnh_woo2.exe"
        VERBATIM)
endforeach()
