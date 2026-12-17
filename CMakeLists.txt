cmake_minimum_required(VERSION 4.3)
set(CMAKE_BUILD_TYPE_INIT Release)
set(CMAKE_CXX_STANDARD 26)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
include(third_party/cmake-import-std/import_std.cmake)
project(dnh_woo2 LANGUAGES C CXX RC)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

option(DNH_ENABLE_ANALYZER "Run GCC's static analyzer on engine targets" OFF)
option(DNH_ENABLE_UBSAN "Run GCC trap-mode UBSan and stack protector on engine targets" OFF)
option(DNH_ENABLE_LTO "Enable GCC link-time optimization" OFF)
set(DNH_PGO_MODE OFF CACHE STRING "GCC profile-guided optimization mode")
set_property(CACHE DNH_PGO_MODE PROPERTY STRINGS OFF GENERATE USE)

set(dnh_optimization_flags
    "$<$<BOOL:${DNH_ENABLE_LTO}>:-flto=auto>"
    "$<$<STREQUAL:${DNH_PGO_MODE},GENERATE>:-fprofile-generate=${CMAKE_BINARY_DIR}/pgo>"
    "$<$<STREQUAL:${DNH_PGO_MODE},USE>:-fprofile-use=${CMAKE_BINARY_DIR}/pgo>")
add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:-ffunction-sections;-fdata-sections;-m64;-march=x86-64;-mno-fma;-ffp-contract=off;${dnh_optimization_flags}>")
add_link_options(${dnh_optimization_flags} -Wl,--gc-sections "$<$<CONFIG:Release>:-s>")

# WinLibs auto-detection reports one LTRANS slot on Windows. Give the
# linker the host's count explicitly and run only one LTO link at a time.
cmake_host_system_information(RESULT dnh_cores QUERY NUMBER_OF_LOGICAL_CORES)
cmake_host_system_information(RESULT dnh_ram_mb QUERY TOTAL_PHYSICAL_MEMORY)
# GCC module builds and LTRANS overlap. Budget one pair per 2 GiB of RAM.
math(EXPR dnh_memory_slots "(${dnh_ram_mb} + 2047) / 2048")
set(dnh_limits ${dnh_cores} ${dnh_memory_slots})
list(SORT dnh_limits COMPARE NATURAL)
list(GET dnh_limits 0 dnh_lto_jobs)
find_program(dnh_lto_make mingw32-make REQUIRED)
set(CMAKE_CXX_LINKER_LAUNCHER "${CMAKE_COMMAND};-E;env;MAKE=${dnh_lto_make}")
set_property(GLOBAL PROPERTY JOB_POOLS lto_link=1 module_compile=${dnh_memory_slots})
set(CMAKE_JOB_POOL_LINK lto_link)
add_link_options("$<$<CONFIG:Release>:-flto=auto;-flto=${dnh_lto_jobs}>")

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
foreach(feature IN ITEMS STATIC DISABLE_INSTALL VIDEO EVENTS JOYSTICK HAPTIC HIDAPI XINPUT VULKAN)
    set(SDL_${feature} ON CACHE BOOL "" FORCE)
endforeach()
foreach(feature IN ITEMS SHARED TEST_LIBRARY TESTS EXAMPLES INSTALL AUDIO RENDER GPU CAMERA DIALOG DIRECTX
        POWER SENSOR TRAY OPENGL OPENGLES DUMMYVIDEO OFFSCREEN VIRTUAL_JOYSTICK)
    set(SDL_${feature} OFF CACHE BOOL "" FORCE)
endforeach()
add_subdirectory(third_party/sdl3 EXCLUDE_FROM_ALL)
# Window and input only. SDL's generic surface functions still compile with SDL_RENDER=OFF.
target_compile_definitions(SDL3-static PRIVATE SDL_LEAN_AND_MEAN SDL_DISABLE_STB)
# Discard unused C library internals across archive members, leaving engine modules at -O3.
set_property(TARGET SDL3-static zlib ogg vorbis dr_mp3 PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)

set(CMAKE_JOB_POOL_COMPILE module_compile)
add_library(spdlog STATIC third_party/spdlog/src/spdlog.cpp third_party/spdlog/src/async.cpp)
target_include_directories(spdlog SYSTEM PUBLIC third_party/spdlog/include)
target_compile_definitions(spdlog PUBLIC SPDLOG_COMPILED_LIB SPDLOG_USE_STD_FORMAT SPDLOG_DISABLE_DEFAULT_LOGGER)
# spdlog's exception diagnostic pulls in the full format parser for unused source locations.
target_compile_definitions(spdlog PRIVATE SPDLOG_NO_EXCEPTIONS)
set_property(SOURCE engine/core/log.cpp APPEND PROPERTY COMPILE_DEFINITIONS SPDLOG_NO_EXCEPTIONS)
set_property(TARGET spdlog PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)

set(deflate_dir third_party/libdeflate/lib)
add_library(deflate STATIC
    ${deflate_dir}/utils.c ${deflate_dir}/adler32.c ${deflate_dir}/crc32.c
    ${deflate_dir}/x86/cpu_features.c ${deflate_dir}/deflate_decompress.c ${deflate_dir}/zlib_decompress.c)
target_include_directories(deflate SYSTEM PUBLIC third_party/libdeflate)
set_property(TARGET deflate PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)

add_library(core_math STATIC third_party/core-math/sincos.c third_party/core-math/product_sum.c)
foreach(fn IN ITEMS tan atan asin acos atan2 log log10 pow)
    target_sources(core_math PRIVATE third_party/core-math/${fn}/${fn}.c)
endforeach()
set_property(TARGET core_math PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
add_library(dnh_engine STATIC)
# Bind native cache records to the compiler, IR, host ABI and code generator.
set(native_signature "${CMAKE_CXX_COMPILER_VERSION}:${CMAKE_BUILD_TYPE}:${DNH_ENABLE_UBSAN}")
foreach(unit IN ITEMS engine/script/native.cpp engine/script/native.cppm engine/script/script.cppm
        engine/script/analyze.cpp engine/script/value.cpp engine/script/cache.cpp
        source/GcLib/gstd/Script.cpp source/GcLib/gstd/Script.hpp source/GcLib/gstd/ScriptClient.cpp)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${unit}")
    file(SHA256 "${CMAKE_CURRENT_SOURCE_DIR}/${unit}" unit_hash)
    string(APPEND native_signature "${unit_hash}")
endforeach()
string(SHA256 native_signature "${native_signature}")
string(SUBSTRING "${native_signature}" 0 16 native_signature)
configure_file(engine/script/native_build.in "${CMAKE_CURRENT_BINARY_DIR}/native_build.inc" @ONLY)
set_property(SOURCE engine/script/native.cpp APPEND PROPERTY COMPILE_DEFINITIONS _WIN32_WINNT=0x0A00)
set_property(SOURCE engine/script/native.cpp APPEND PROPERTY INCLUDE_DIRECTORIES "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(dnh_engine PRIVATE bcrypt)
target_sources(dnh_engine
    PUBLIC FILE_SET CXX_MODULES BASE_DIRS engine FILES
        engine/world/world.cppm engine/session/session.cppm engine/session/content.cppm engine/session/presentation.cppm
        engine/script/native.cppm engine/script/script.cppm engine/ecs/ecs.cppm engine/simd/simd.cppm engine/core/type.cppm engine/vfs/vfs.cppm engine/jobs/jobs.cppm engine/core/log.cppm engine/text/unicode.cppm engine/audio/audio.cppm engine/core/context.cppm
        engine/platform/platform.cppm engine/math/math.cppm engine/mesh/mesh.cppm engine/image/image.cppm engine/graphics/graphics.cppm
        engine/text/text.cppm engine/shader/shader.cppm
    PRIVATE engine/script/native.cpp engine/script/analyze.cpp engine/script/cache.cpp engine/script/value.cpp engine/math/elementary.cpp engine/ecs/ecs.cpp engine/simd/dispatch.cpp engine/simd/reference.cpp engine/mesh/mesh.cpp engine/vfs/vfs.cpp engine/jobs/jobs.cpp engine/core/log.cpp engine/text/unicode.cpp engine/audio/decoder.cpp engine/audio/system.cpp
        engine/platform/clock.cpp engine/platform/input.cpp engine/platform/window.cpp
        engine/image/image.cpp engine/graphics/probe.cpp engine/graphics/d3d12.cpp engine/graphics/d3d11.cpp engine/graphics/vulkan.cpp engine/text/text.cpp engine/shader/shader.cpp
        engine/shader/spirv.cpp engine/shader/cache.cpp engine/shader/validate.cpp)
target_include_directories(dnh_engine SYSTEM PRIVATE third_party/xsimd/include)
set(isa_scalar -fno-tree-vectorize)
set(isa_sse2 -msse2)
set(isa_sse41 -msse4.1)
set(isa_avx2 -mavx2)
set(isa_avx512 -mavx512f)
set(logic_avx2 -mno-fma)
set(media_avx2 -mfma)
set(media_avx512 -mfma)
foreach(isa IN ITEMS scalar sse2 sse41 avx2 avx512)
    foreach(kind IN ITEMS logic media)
        set(unit engine/simd/${isa}_${kind}.cpp)
        target_sources(dnh_engine PRIVATE ${unit})
        set_source_files_properties(${unit} PROPERTIES
            COMPILE_OPTIONS "-fno-lto;-ffp-contract=off;${isa_${isa}};${${kind}_${isa}}")
    endforeach()
endforeach()
set_source_files_properties(engine/image/image.cpp engine/graphics/probe.cpp engine/graphics/d3d12.cpp engine/graphics/d3d11.cpp engine/graphics/vulkan.cpp engine/text/text.cpp engine/shader/shader.cpp
    PROPERTIES COMPILE_DEFINITIONS "CINTERFACE;COBJMACROS;WIDL_C_INLINE_WRAPPERS")
set_source_files_properties(engine/graphics/probe.cpp engine/graphics/vulkan.cpp
    PROPERTIES COMPILE_OPTIONS "-isystem${CMAKE_CURRENT_SOURCE_DIR}/third_party/sdl3/src/video/khronos")
set_source_files_properties(engine/jobs/jobs.cpp PROPERTIES COMPILE_DEFINITIONS "_WIN32_WINNT=0x0A00")
set_source_files_properties(engine/audio/system.cpp PROPERTIES COMPILE_DEFINITIONS "CINTERFACE;COBJMACROS")
target_compile_definitions(dnh_engine PRIVATE OV_EXCLUDE_STATIC_CALLBACKS)
target_link_libraries(dnh_engine PRIVATE core_math spdlog deflate zlib d3d12 d3d11 dxgi d3dcompiler_47 dwrite vorbis dr_mp3 ole32 windowscodecs shlwapi SDL3::SDL3-static
    # Resolve GCC TLS and unwind helpers before the implicit dynamic pthread import.
    -l:libstdc++.a -l:libgcc.a -l:libgcc_eh.a -l:libwinpthread.a)
dnh_apply_engine_checks(dnh_engine)

enable_testing()
add_test(NAME legacy_boundary COMMAND python "${PROJECT_SOURCE_DIR}/tools/check-legacy.py"
    --db "${CMAKE_CURRENT_BINARY_DIR}/compile_commands.json")
foreach(name IN ITEMS audio platform graphics shader vulkan log unicode jobs latency resources replay algorithms simd ecs script jit world)
    set(target dnh_${name}_test)
    add_executable(${target} tests/${name}.cpp)
    target_link_libraries(${target} PRIVATE dnh_engine)
    target_link_options(${target} PRIVATE -static-libgcc -static-libstdc++)
    set_property(TARGET ${target} PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
    dnh_apply_engine_checks(${target})
    add_test(NAME ${name} COMMAND ${target})
endforeach()
target_link_libraries(dnh_simd_test PRIVATE quadmath)
configure_file(third_party/core-math/cases.wc cases.wc COPYONLY)
target_link_options(dnh_simd_test PRIVATE -Wl,-Map=dnh_simd_test.map)
target_compile_options(dnh_algorithms_test PRIVATE -fno-tree-vectorize)
target_link_libraries(dnh_graphics_test PRIVATE zlib)
target_link_libraries(dnh_vulkan_test PRIVATE SDL3::SDL3-static)
target_include_directories(dnh_vulkan_test SYSTEM PRIVATE third_party/sdl3/src/video/khronos)
target_compile_definitions(dnh_vulkan_test PRIVATE VK_NO_PROTOTYPES)
set_tests_properties(vulkan PROPERTIES SKIP_RETURN_CODE 77)
target_link_libraries(dnh_latency_test PRIVATE SDL3::SDL3-static)
set_tests_properties(latency PROPERTIES TIMEOUT 60 RUN_SERIAL TRUE)
target_link_libraries(dnh_platform_test PRIVATE SDL3::SDL3-static)
target_compile_definitions(dnh_platform_test PRIVATE _WIN32_WINNT=0x0A00)

set(executor source/TouhouDanmakufu/DnhExecutor)
set(config source/TouhouDanmakufu/DnhConfig)
set(common source/TouhouDanmakufu/Common)
set(gstd source/GcLib/gstd)
set(base_sources
    ${gstd}/Application.cpp ${gstd}/File.cpp ${gstd}/GstdUtility.cpp
    ${gstd}/Logger.cpp ${gstd}/Thread.cpp ${gstd}/Window.cpp
    source/GcLib/directx/DirectInput.cpp ${common}/DnhConfiguration.cpp)
add_library(woo_base STATIC ${base_sources})
target_compile_options(woo_base PUBLIC
    $<$<COMPILE_LANGUAGE:CXX>:-Wstrict-aliasing=2>
    "$<$<COMPILE_LANGUAGE:CXX>:-include;${CMAKE_CURRENT_SOURCE_DIR}/${gstd}/ModulePrelude.hpp>")
target_compile_definitions(woo_base PUBLIC WIN32 _WINDOWS UNICODE _UNICODE)
target_link_libraries(woo_base PUBLIC zlib dnh_engine SDL3::SDL3-static
    winmm comctl32 gdi32 shlwapi psapi)

target_include_directories(dnh_resources_test SYSTEM PRIVATE source/GcLib)
target_link_libraries(dnh_resources_test PRIVATE woo_base)
target_sources(dnh_jobs_test PRIVATE tests/loading.cpp)
target_include_directories(dnh_jobs_test SYSTEM PRIVATE source/GcLib)
target_link_libraries(dnh_jobs_test PRIVATE woo_base)
set_tests_properties(jobs PROPERTIES TIMEOUT 60)

add_executable(dnh_asset_audit EXCLUDE_FROM_ALL tests/assets.cpp)
target_link_libraries(dnh_asset_audit PRIVATE woo_base bcrypt deflate)
target_link_options(dnh_asset_audit PRIVATE -static-libgcc -static-libstdc++)

file(GLOB woo_sources CONFIGURE_DEPENDS ${gstd}/*.cpp source/GcLib/directx/*.cpp ${common}/*.cpp)
list(TRANSFORM base_sources PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/")
list(REMOVE_ITEM woo_sources ${base_sources})
add_library(woo_common STATIC ${woo_sources})
target_link_libraries(woo_common PUBLIC woo_base)
target_sources(dnh_resources_test PRIVATE tests/residency.cpp)
target_link_libraries(dnh_resources_test PRIVATE woo_common)
target_include_directories(dnh_replay_test SYSTEM PRIVATE ${common})
target_link_libraries(dnh_replay_test PRIVATE woo_common)
target_include_directories(dnh_ecs_test SYSTEM PRIVATE ${common} source/GcLib)
target_link_libraries(dnh_ecs_test PRIVATE woo_common)
target_include_directories(dnh_script_test SYSTEM PRIVATE source/GcLib)
target_link_libraries(dnh_script_test PRIVATE woo_common quadmath)
# Keep expected<T, E> instantiations in one GCC LTO domain across module importers.
set_property(TARGET woo_base woo_common dnh_engine dnh_asset_audit PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)

# Compile the offline shader cache importer in the same LTO domain as Shader.cpp.
set_source_files_properties(${executor}/Precompile.cpp PROPERTIES COMPILE_OPTIONS "$<$<CONFIG:Release>:-flto=auto>")
file(GLOB executor_sources CONFIGURE_DEPENDS ${executor}/*.cpp)
file(GLOB config_sources CONFIGURE_DEPENDS ${config}/*.cpp)
add_executable(dnh_woo2 WIN32 ${executor_sources} ${executor}/DnhExecuter.rc)
add_executable(dnh_config WIN32 ${config_sources} ${config}/DnhConfig.rc)
set_target_properties(dnh_config PROPERTIES OUTPUT_NAME config)
set_property(SOURCE ${executor}/DnhExecuter.rc ${config}/DnhConfig.rc APPEND PROPERTY OBJECT_DEPENDS
    "${PROJECT_SOURCE_DIR}/${executor}/dnh_woo2.manifest")

# Keep GCC's end files except the second RT_MANIFEST injected by WinLibs.
execute_process(COMMAND "${CMAKE_CXX_COMPILER}" -dumpspecs OUTPUT_VARIABLE gcc_specs)
string(REGEX MATCH "\\*endfile:\n[^\n]+" end_files "${gcc_specs}")
string(REPLACE "%{!shared:%:if-exists(default-manifest.o%s)}" "" end_files "${end_files}")
file(CONFIGURE OUTPUT woo.specs CONTENT "@end_files@\n\n" @ONLY)
target_link_libraries(dnh_config PRIVATE woo_base)
target_link_libraries(dnh_woo2 PRIVATE woo_common)

# Use the same SDL callbacks in-process, without SDL's generated main.
add_executable(dnh_session_test tests/session.cpp ${executor_sources})
target_include_directories(dnh_session_test PRIVATE ${executor})
target_compile_definitions(dnh_session_test PRIVATE DNH_SESSION_TEST SDL_MAIN_NOIMPL)
target_link_libraries(dnh_session_test PRIVATE woo_common)
target_link_options(dnh_session_test PRIVATE -static-libgcc -static-libstdc++)
add_test(NAME session COMMAND pwsh -NoProfile -File "${PROJECT_SOURCE_DIR}/tests/session.ps1"
    -Exe "$<TARGET_FILE:dnh_session_test>")
add_test(NAME offline_compilation COMMAND pwsh -NoProfile -File "${PROJECT_SOURCE_DIR}/tests/precompile.ps1"
    -Exe "$<TARGET_FILE:dnh_woo2>")
add_test(NAME replay_flow COMMAND pwsh -NoProfile -File "${PROJECT_SOURCE_DIR}/tests/replay-flow.ps1"
    -Exe "$<TARGET_FILE:dnh_woo2>")
add_test(NAME script_unicode COMMAND pwsh -NoProfile -File "${PROJECT_SOURCE_DIR}/tests/unicode.ps1"
    -Exe "$<TARGET_FILE:dnh_woo2>")

# Importers of instrumented GCC module templates must use the same sanitizer settings.
foreach(target IN ITEMS woo_base woo_common dnh_asset_audit dnh_session_test)
    target_compile_options(${target} PRIVATE
        "$<$<BOOL:${DNH_ENABLE_UBSAN}>:-fsanitize=undefined;-fsanitize-undefined-trap-on-error;-fstack-protector-strong>")
endforeach()

foreach(app IN ITEMS dnh_woo2 dnh_config)
    target_include_directories(${app} PRIVATE ${executor})
    target_link_options(${app} PRIVATE -specs=${CMAKE_CURRENT_BINARY_DIR}/woo.specs -municode -static-libgcc -static-libstdc++)
    target_compile_options(${app} PRIVATE
        "$<$<AND:$<COMPILE_LANGUAGE:CXX>,$<BOOL:${DNH_ENABLE_UBSAN}>>:-fsanitize=undefined;-fsanitize-undefined-trap-on-error;-fstack-protector-strong>")
    target_link_options(${app} PRIVATE "$<$<CONFIG:Release>:-Wl,-Map=${app}.map>")
    foreach(game IN ITEMS hsob dlw)
        set(playtest "${PROJECT_SOURCE_DIR}/playtest/${game}")
        add_custom_command(TARGET ${app} POST_BUILD
            COMMAND cmd /C if $<CONFIG:Release>==1 if exist "${playtest}/." "${CMAKE_COMMAND}" -E copy_if_different
                    "$<TARGET_FILE:${app}>" "${playtest}/$<TARGET_FILE_NAME:${app}>"
            VERBATIM)
    endforeach()
endforeach()
