cmake_minimum_required(VERSION 4.3)
# Check pinned dependencies before import_std attempts a metadata download.
set(io_headers
    llfio/include/llfio/llfio.hpp
    llfio/include/llfio/ntkernel-error-category/include/ntkernel-error-category/ntkernel_category.hpp
    llfio/include/llfio/wg14_signals/include/wg14_signals/thrd_signal_handle.h
    outcome/include/outcome/outcome.hpp
    outcome/include/outcome/experimental/status-code/include/status-code/status_code.hpp
    outcome/include/outcome/experimental/wg14_result/include/wg14_result/result.h
    quickcpplib/include/quickcpplib/config.hpp
    quickcpplib/include/quickcpplib/span-lite/include/nonstd/span.hpp)
list(TRANSFORM io_headers PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/third_party/")
file(GLOB available_headers LIST_DIRECTORIES false ${io_headers})
list(REMOVE_ITEM io_headers ${available_headers})
foreach(missing IN LISTS io_headers)
    message(FATAL_ERROR "Missing ${missing}. Run from the repository root:\n"
        "  git submodule update --init\n"
        "  git -C third_party/llfio submodule update --init -- include\n"
        "  git -C third_party/outcome submodule update --init -- include\n"
        "  git -C third_party/quickcpplib submodule update --init -- include")
endforeach()

set(CMAKE_BUILD_TYPE_INIT Release)
set(CMAKE_CXX_STANDARD 26)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
include(third_party/cmake-import-std/import_std.cmake)
project(danmakufu_nc VERSION 0.1.2 LANGUAGES C CXX RC)
set(DNC_VERSION_TAG "v${PROJECT_VERSION}")
set(DNC_VERSION_NUMBER "${PROJECT_VERSION_MAJOR},${PROJECT_VERSION_MINOR},${PROJECT_VERSION_PATCH},0")

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

option(DNH_ENABLE_ANALYZER "Run GCC's static analyzer on engine targets" OFF)
option(DNH_ENABLE_UBSAN "Run GCC trap-mode UBSan and stack protector on engine targets" OFF)
option(DNH_ENABLE_LTO "Enable GCC link-time optimization" OFF)
set(DNH_PGO_MODE OFF CACHE STRING "GCC profile-guided optimization mode")
set_property(CACHE DNH_PGO_MODE PROPERTY STRINGS OFF GENERATE USE)

set(dnc_optimization_flags
    "$<$<BOOL:${DNH_ENABLE_LTO}>:-flto=1>"
    "$<$<STREQUAL:${DNH_PGO_MODE},GENERATE>:-fprofile-generate=${CMAKE_BINARY_DIR}/pgo>"
    "$<$<STREQUAL:${DNH_PGO_MODE},USE>:-fprofile-use=${CMAKE_BINARY_DIR}/pgo>")
add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:-freflection;-fno-exceptions>"
    "$<$<COMPILE_LANGUAGE:C,CXX>:-ffunction-sections;-fdata-sections;-m64;-march=x86-64;-mno-fma;-ffp-contract=off;${dnc_optimization_flags}>")
add_link_options(${dnc_optimization_flags} -Wl,--gc-sections "$<$<CONFIG:Release>:-s>")

set(DNC_COMPILE_JOBS 4 CACHE STRING "Maximum concurrent compilation jobs")
set(DNC_LINK_JOBS 1 CACHE STRING "Maximum concurrent link jobs")
option(DNC_TEST_LTO "Link Release tests and the asset audit with LTO" OFF)
find_program(dnc_lto_make mingw32-make REQUIRED)
set(CMAKE_CXX_LINKER_LAUNCHER "${CMAKE_COMMAND};-E;env;MAKE=${dnc_lto_make}")
set_property(GLOBAL PROPERTY JOB_POOLS dnc_compile=${DNC_COMPILE_JOBS} dnc_link=${DNC_LINK_JOBS})
set(CMAKE_JOB_POOL_COMPILE dnc_compile)
set(CMAKE_JOB_POOL_LINK dnc_link)

function(dnc_test_link target)
    # WinLibs keeps the std::print terminal backend in the experimental archive.
    target_link_libraries(${target} PRIVATE stdc++exp)
    set_property(TARGET ${target} PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE ${DNC_TEST_LTO})
    target_link_options(${target} PRIVATE "$<$<CONFIG:Release>:$<IF:$<BOOL:${DNC_TEST_LTO}>,-flto=4,-fno-lto>>")
endfunction()

function(dnc_apply_engine_checks target)
    target_compile_options(${target} PRIVATE
        "$<$<COMPILE_LANGUAGE:C,CXX>:-Wall;-Wextra;-Wshadow;-Wconversion>"
        "$<$<AND:$<COMPILE_LANGUAGE:C,CXX>,$<BOOL:${DNH_ENABLE_ANALYZER}>>:-fanalyzer>"
        "$<$<BOOL:${DNH_ENABLE_UBSAN}>:-fsanitize=undefined;-fsanitize-undefined-trap-on-error;-fstack-protector-strong>")
endfunction()

add_library(ogg STATIC third_party/ogg/src/bitwise.c third_party/ogg/src/framing.c)
target_include_directories(ogg PUBLIC third_party/ogg/include)

add_library(vorbis STATIC
    third_party/vorbis/lib/analysis.c third_party/vorbis/lib/bitrate.c third_party/vorbis/lib/block.c
    third_party/vorbis/lib/codebook.c third_party/vorbis/lib/envelope.c third_party/vorbis/lib/floor0.c
    third_party/vorbis/lib/floor1.c third_party/vorbis/lib/info.c third_party/vorbis/lib/lookup.c
    third_party/vorbis/lib/lpc.c third_party/vorbis/lib/lsp.c third_party/vorbis/lib/mapping0.c
    third_party/vorbis/lib/mdct.c third_party/vorbis/lib/psy.c third_party/vorbis/lib/registry.c
    third_party/vorbis/lib/res0.c third_party/vorbis/lib/sharedbook.c third_party/vorbis/lib/smallft.c
    third_party/vorbis/lib/synthesis.c third_party/vorbis/lib/vorbisfile.c third_party/vorbis/lib/window.c)
target_include_directories(vorbis PUBLIC third_party/vorbis/include PRIVATE third_party/vorbis/lib)
target_link_libraries(vorbis PUBLIC ogg)

add_library(dr_mp3 STATIC third_party/wrappers/dr_mp3.c)
target_include_directories(dr_mp3 PUBLIC third_party/dr_libs)
target_compile_definitions(dr_mp3 PUBLIC DR_MP3_NO_STDIO PRIVATE DR_MP3_IMPLEMENTATION DR_MP3_FLOAT_OUTPUT)

# Keep Windows video and HID/XInput, without SDL's legacy DirectInput backend.
foreach(feature IN ITEMS STATIC DISABLE_INSTALL VIDEO EVENTS JOYSTICK HIDAPI XINPUT VULKAN DIALOG)
    set(SDL_${feature} ON CACHE BOOL "" FORCE)
endforeach()
foreach(feature IN ITEMS SHARED TEST_LIBRARY TESTS EXAMPLES INSTALL AUDIO RENDER GPU CAMERA DIRECTX
        HAPTIC POWER SENSOR TRAY OPENGL OPENGLES DUMMYVIDEO OFFSCREEN VIRTUAL_JOYSTICK)
    set(SDL_${feature} OFF CACHE BOOL "" FORCE)
endforeach()
add_subdirectory(third_party/sdl3 EXCLUDE_FROM_ALL)
# Window and input only. SDL's generic surface functions still compile with SDL_RENDER=OFF.
# This pinned SDL rejects a command-line override inside its dynapi switch header.
# Supply the complete static switch here without editing the upstream submodule.
target_compile_definitions(SDL3-static PRIVATE SDL_LEAN_AND_MEAN SDL_DISABLE_STB SDL_dynapi_h_ SDL_DYNAMIC_API=0)

set(deflate_dir third_party/libdeflate/lib)
add_library(deflate STATIC
    ${deflate_dir}/utils.c ${deflate_dir}/adler32.c ${deflate_dir}/crc32.c
    ${deflate_dir}/deflate_compress.c ${deflate_dir}/zlib_compress.c
    ${deflate_dir}/x86/cpu_features.c ${deflate_dir}/deflate_decompress.c ${deflate_dir}/zlib_decompress.c)
target_include_directories(deflate SYSTEM PUBLIC third_party/libdeflate)

add_library(core_math STATIC third_party/core-math/sincos.c third_party/core-math/product_sum.c)
foreach(fn IN ITEMS tan atan asin acos atan2 log log10 pow)
    target_sources(core_math PRIVATE third_party/core-math/${fn}/${fn}.c)
endforeach()
add_library(spdlog STATIC third_party/spdlog/src/spdlog.cpp third_party/spdlog/src/async.cpp)
target_include_directories(spdlog SYSTEM BEFORE PUBLIC third_party/overlays/spdlog/include)
target_include_directories(spdlog SYSTEM PUBLIC third_party/spdlog/include)
target_compile_definitions(spdlog PUBLIC SPDLOG_COMPILED_LIB SPDLOG_USE_STD_FORMAT SPDLOG_DISABLE_DEFAULT_LOGGER)
target_compile_definitions(spdlog PRIVATE SPDLOG_NO_EXCEPTIONS)
set_target_properties(spdlog PROPERTIES CXX_SCAN_FOR_MODULES OFF)
set_source_files_properties(third_party/wrappers/spdlog_bridge.cpp PROPERTIES
    CXX_SCAN_FOR_MODULES ON COMPILE_DEFINITIONS SPDLOG_NO_EXCEPTIONS)

set(DNC_UPDATE_PUBLIC_KEY "981efb027b07ddb36fc80ba3913f3308f16c6ac7d409a4d15cd6c18544df98026cf49fee4f5dda133518b912a71d3fc121f9bb29f743bcfb1f9c98ad2a9616ea" CACHE STRING "ECDSA P-256 public X and Y coordinates in hex")
set_source_files_properties(engine/platform/update.cpp PROPERTIES COMPILE_DEFINITIONS
    "_WIN32_WINNT=0x0A00;DNC_ENGINE_VERSION=\"${PROJECT_VERSION}\";DNC_UPDATE_PUBLIC_KEY=\"${DNC_UPDATE_PUBLIC_KEY}\"")
# The MinGW build uses Win32 views for mapped archives. LLFIO's optional
# mapped-file signal guard requires MSVC structured exception handling.
set(ntkernel third_party/llfio/include/llfio/ntkernel-error-category)
add_library(llfio STATIC third_party/llfio/src/llfio.cpp ${ntkernel}/src/ntkernel_category.cpp)
target_include_directories(llfio SYSTEM PUBLIC third_party/llfio/include
    third_party/quickcpplib/include third_party/outcome/include ${ntkernel}/include)
# Upstream instantiates its static implementation with LLFIO_SOURCE and
# requires LLFIO_HEADERS_ONLY to be defined only on the consumer side.
target_compile_definitions(llfio PRIVATE LLFIO_SOURCE=1 INTERFACE LLFIO_HEADERS_ONLY=0
    PUBLIC LLFIO_STATIC_LINK=1 LLFIO_EXCLUDE_MAPPED_FILE_HANDLE=1 LLFIO_LOGGING_LEVEL=0
    NTKERNEL_ERROR_CATEGORY_STATIC=1 NTKERNEL_ERROR_CATEGORY_INLINE=0 _WIN32_WINNT=0x0A00)
target_link_libraries(llfio PRIVATE ntdll psapi bcrypt ole32 uuid ws2_32)
set_property(TARGET llfio PROPERTY CXX_SCAN_FOR_MODULES OFF)

add_library(imgui STATIC third_party/imgui/imgui.cpp third_party/imgui/imgui_draw.cpp
    third_party/imgui/imgui_tables.cpp third_party/imgui/imgui_widgets.cpp)
set_target_properties(imgui PROPERTIES CXX_SCAN_FOR_MODULES OFF)
target_compile_options(imgui PRIVATE -fno-exceptions)
set(imgui_options IMGUI_DISABLE_OBSOLETE_FUNCTIONS IMGUI_DISABLE_DEMO_WINDOWS IMGUI_DISABLE_DEBUG_TOOLS
    IMGUI_DISABLE_WIN32_DEFAULT_CLIPBOARD_FUNCTIONS IMGUI_DISABLE_WIN32_DEFAULT_IME_FUNCTIONS)
target_compile_definitions(imgui PRIVATE ${imgui_options})
set_property(SOURCE third_party/wrappers/imgui.cppm APPEND PROPERTY COMPILE_DEFINITIONS ${imgui_options})
set_property(SOURCE third_party/wrappers/imgui.cppm APPEND PROPERTY COMPILE_OPTIONS "-isystem${PROJECT_SOURCE_DIR}/third_party/imgui")
# Refuse new build and test runs below the project volume reserve.
set(space_guard "${PROJECT_SOURCE_DIR}/tools/check-space.py")
add_custom_target(dnc_space_check
    COMMAND python "${space_guard}" "${PROJECT_BINARY_DIR}"
    VERBATIM)
# GCC 16.2 hits Bad file data on dnc.engine.runtime.client.gcm without -fno-module-lazy.
set_property(SOURCE tests/replay.cpp tests/components.cpp engine/stg/system.cppm engine/script/client.cppm engine/stg/records.cpp engine/stg/library.cpp
 APPEND PROPERTY COMPILE_OPTIONS "$<$<CXX_COMPILER_ID:GNU>:-fno-module-lazy>")
add_library(dnc_engine STATIC)
add_dependencies(dnc_engine dnc_space_check)
target_link_libraries(dnc_engine PRIVATE imgui)
# Bind native cache records to the compiler, IR, host ABI and code generator.
set(native_signature "${CMAKE_CXX_COMPILER_VERSION}:${CMAKE_BUILD_TYPE}:${DNH_ENABLE_UBSAN}")
foreach(unit IN ITEMS engine/script/native.cpp engine/script/native.cppm engine/script/script.cppm
 engine/script/vm.cppm engine/script/host.cppm engine/script/dialect.cppm engine/script/bind.cppm engine/script/vm.cpp engine/script/frontend.cpp engine/script/host.cpp engine/script/analyze.cpp engine/script/value.cpp engine/script/cache.cpp
 engine/script/client.cppm engine/session/dx.cppm engine/session/dx_bindings.cpp engine/session/dx_registry.cpp engine/script/runtime_client.cpp )
 set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${unit}")
 file(SHA256 "${CMAKE_CURRENT_SOURCE_DIR}/${unit}" unit_hash)
 string(APPEND native_signature "${unit_hash}")
endforeach()
string(SHA256 native_signature "${native_signature}")
string(SUBSTRING "${native_signature}" 0 16 native_signature)
set_property(SOURCE engine/script/native.cpp APPEND PROPERTY COMPILE_DEFINITIONS
    _WIN32_WINNT=0x0A00 DNC_NATIVE_BUILD=0x${native_signature}ULL)
set_source_files_properties(engine/platform/dialog.cpp PROPERTIES COMPILE_DEFINITIONS "_WIN32_WINNT=0x0A00")
target_link_libraries(dnc_engine PRIVATE bcrypt shell32 llfio "$<$<PLATFORM_ID:Windows>:pathcch;imm32>")
target_sources(dnc_engine
    PUBLIC FILE_SET CXX_MODULES BASE_DIRS engine third_party/wrappers FILES
 third_party/wrappers/llfio.cppm third_party/wrappers/sdl.cppm
 third_party/wrappers/imgui.cppm third_party/wrappers/deflate.cppm third_party/wrappers/codecs.cppm third_party/wrappers/vulkan.cppm
 engine/platform/config_text.cppm engine/platform/config_ui.cppm
 engine/graphics/com.cppm engine/graphics/builtin.cppm engine/graphics/vk_instance.cppm engine/graphics/spirv.cppm
 engine/platform/update.cppm engine/sim/world.cppm engine/session/session.cppm engine/session/content.cppm engine/session/render_types.cppm engine/stg/actors.cppm engine/stg/data.cppm engine/stg/shots.cppm engine/stg/replay.cppm engine/stg/metadata.cppm engine/stg/controller.cppm
 engine/audio/sound.cppm engine/session/render_session.cppm engine/session/input.cppm 
 
 
 
 engine/script/client.cppm
 engine/session/entities.cppm engine/session/dx.cppm engine/stg/system.cppm engine/stg/game.cppm
 engine/session/vfs_host.cppm
 
 engine/core/config.cppm engine/platform/input_map.cppm engine/core/utility.cppm engine/core/record.cppm
 engine/core/runtime.cppm engine/assets/text.cppm engine/graphics/shader_state.cppm engine/assets/elfreina.cppm engine/script/file.cppm engine/session/preload.cppm engine/session/presentation.cppm
 engine/script/native.cppm engine/script/script.cppm engine/script/vm.cppm engine/script/host.cppm engine/script/dialect.cppm engine/script/bind.cppm engine/sim/ecs.cppm engine/simd/simd.cppm engine/core/pacing.cppm engine/core/callback.cppm engine/core/types.cppm engine/core/vfs.cppm engine/core/archive.cppm engine/core/jobs.cppm engine/core/log.cppm engine/core/diag.cppm engine/assets/unicode.cppm engine/audio/limiter.cppm engine/audio/audio.cppm engine/core/core.cppm
 engine/platform/order.cppm engine/platform/platform.cppm engine/core/math.cppm engine/assets/mesh.cppm engine/assets/image.cppm engine/graphics/graphics.cppm engine/graphics/overlay.cppm engine/graphics/imgui_host.cppm
 engine/graphics/shader.cppm
 PRIVATE third_party/wrappers/dxbc.cpp third_party/wrappers/llfio_bridge.cpp engine/core/file.cpp engine/platform/update.cpp engine/script/native.cpp engine/script/vm.cpp engine/script/frontend.cpp engine/script/host.cpp engine/script/analyze.cpp engine/script/cache.cpp engine/script/value.cpp engine/core/elementary.cpp engine/sim/ecs.cpp engine/sim/collision.cpp engine/simd/dispatch.cpp engine/simd/reference.cpp engine/assets/mesh.cpp engine/core/vfs.cpp engine/core/archive.cpp engine/core/archive_windows.cpp engine/core/jobs.cpp engine/assets/unicode.cpp engine/audio/decoder.cpp engine/audio/system.cpp
        engine/platform/order.cpp engine/platform/dialog.cpp engine/platform/log_path.cpp engine/platform/clock.cpp engine/platform/input.cpp engine/platform/window.cpp
        engine/stg/motion.cpp engine/stg/collision.cpp engine/stg/data.cpp engine/stg/shots.cpp engine/stg/items.cpp engine/stg/actors.cpp engine/stg/replay.cpp engine/stg/metadata.cpp engine/stg/controller.cpp
        engine/audio/sound.cpp engine/session/texture.cpp engine/session/input.cpp engine/session/graphics_host.cpp engine/session/host.cpp
        engine/session/text_host.cpp
        engine/session/mesh_host.cpp
        engine/session/render_host.cpp
        engine/script/script_host.cpp
        engine/session/drawables.cpp
        engine/session/entities.cpp
        engine/session/dx.cpp engine/session/dx_bindings.cpp engine/session/dx_registry.cpp
        engine/script/runtime_client.cpp engine/stg/records.cpp engine/stg/library.cpp
        engine/stg/game_scripts.cpp engine/stg/game_combat.cpp engine/stg/game_bullets.cpp engine/stg/game_play.cpp
        engine/stg/stg_control_bindings.cpp engine/stg/stg_stage_bindings.cpp engine/stg/stg_package_bindings.cpp
        engine/stg/stg_registry.cpp
        engine/session/vfs_host.cpp
        engine/session/dx_objects.cpp
        engine/core/config.cpp engine/platform/input_map.cpp engine/core/utility.cpp engine/core/record.cpp
        engine/session/render_objects.cpp engine/script/client.cpp engine/core/runtime.cpp engine/assets/layout.cpp engine/graphics/shader_state.cpp engine/assets/elfreina.cpp engine/stg/session.cpp engine/script/file.cpp engine/session/scene.cpp engine/session/geometry.cpp engine/session/render_session.cpp engine/session/preload.cpp engine/assets/image.cpp engine/graphics/probe.cpp engine/graphics/layout.cpp engine/graphics/overlay.cpp engine/graphics/imgui_host.cpp engine/graphics/d3d12.cpp engine/graphics/d3d11.cpp engine/graphics/vulkan.cpp engine/assets/text.cpp engine/graphics/shader.cpp
        engine/graphics/vk_instance.cpp engine/graphics/spirv.cpp engine/graphics/shader_cache.cpp engine/graphics/shader_validate.cpp)
target_include_directories(dnc_engine SYSTEM PRIVATE third_party/xsimd/include)
set_property(SOURCE third_party/wrappers/sdl.cppm app/archive/main.cpp app/config/main.cpp app/dnc/main.cpp
    tests/config_ui.cpp tests/session.cpp
    APPEND PROPERTY COMPILE_OPTIONS "-isystem${PROJECT_SOURCE_DIR}/third_party/sdl3/include")
set(isa_scalar -fno-tree-vectorize)
set(isa_sse2 -msse2)
set(isa_sse41 -msse4.1)
set(isa_avx2 -mavx2)
set(isa_avx512 -mavx512f)
set(logic_avx2 -mno-fma)
set(media_avx2 -mfma)
set(media_avx512 -mfma)
set(arch_sse2 xsimd::sse2)
set(arch_sse41 xsimd::sse4_1)
set(arch_avx2 xsimd::avx2)
set(arch_avx512 xsimd::avx512f)
foreach(isa IN ITEMS sse2 sse41 avx2 avx512)
    set(arch_${isa}_logic ${arch_${isa}})
    set(arch_${isa}_media ${arch_${isa}})
endforeach()
set(arch_avx2_media "xsimd::fma3<xsimd::avx2>")
foreach(isa IN ITEMS sse2 sse41 avx2 avx512)
    foreach(kind IN ITEMS logic media)
        set(arch ${arch_${isa}_${kind}})
        set(wrapper "${CMAKE_CURRENT_BINARY_DIR}/wrappers/xsimd_${isa}_${kind}.cppm")
        configure_file(third_party/wrappers/xsimd_${kind}.cppm.in "${wrapper}" @ONLY)
        target_sources(dnc_engine PUBLIC FILE_SET lanes TYPE CXX_MODULES
            BASE_DIRS "${CMAKE_CURRENT_BINARY_DIR}/wrappers" FILES "${wrapper}")
        set_source_files_properties("${wrapper}" PROPERTIES
            COMPILE_OPTIONS "-fno-lto;-ffp-contract=off;${isa_${isa}};${${kind}_${isa}}")
    endforeach()
endforeach()
foreach(isa IN ITEMS scalar sse2 sse41 avx2 avx512)
    foreach(kind IN ITEMS logic media)
        set(unit engine/simd/${isa}_${kind}.cpp)
        target_sources(dnc_engine PRIVATE ${unit})
        set_source_files_properties(${unit} PROPERTIES
            COMPILE_OPTIONS "-fno-lto;-ffp-contract=off;${isa_${isa}};${${kind}_${isa}}")
    endforeach()
endforeach()
set_source_files_properties(engine/assets/image.cpp engine/graphics/probe.cpp engine/graphics/d3d12.cpp engine/graphics/d3d11.cpp engine/graphics/vulkan.cpp engine/assets/text.cpp engine/graphics/shader.cpp
    PROPERTIES COMPILE_DEFINITIONS "CINTERFACE;COBJMACROS;WIDL_C_INLINE_WRAPPERS")
set_source_files_properties(third_party/wrappers/vulkan.cppm engine/graphics/vk_instance.cpp engine/graphics/probe.cpp engine/graphics/vulkan.cpp
    PROPERTIES COMPILE_OPTIONS "-isystem${CMAKE_CURRENT_SOURCE_DIR}/third_party/sdl3/src/video/khronos")
set_source_files_properties(engine/core/jobs.cpp PROPERTIES COMPILE_DEFINITIONS "_WIN32_WINNT=0x0A00")
set_source_files_properties(engine/audio/system.cpp PROPERTIES COMPILE_DEFINITIONS "CINTERFACE;COBJMACROS")
target_compile_definitions(dnc_engine
    PUBLIC "$<$<COMPILE_LANGUAGE:CXX>:NOMINMAX;WIN32_LEAN_AND_MEAN>"
    PRIVATE OV_EXCLUDE_STATIC_CALLBACKS)
target_link_libraries(dnc_engine PRIVATE core_math deflate d3d12 d3d11 dxgi d3dcompiler_47 dwrite
    "$<$<NOT:$<IN_LIST:$<TARGET_PROPERTY:NAME>,dnc_config;dnc_archive;dnc_archive_test>>:vorbis;dr_mp3>" ole32 windowscodecs shlwapi "$<LINK_ONLY:SDL3::SDL3-static>"
    # Resolve GCC TLS and unwind helpers before the implicit dynamic pthread import.
    -l:libstdc++.a -l:libgcc.a -l:libgcc_eh.a -l:libwinpthread.a)
dnc_apply_engine_checks(dnc_engine)

add_library(dnc_log STATIC engine/core/log.cpp third_party/wrappers/spdlog_bridge.cpp)
target_sources(dnc_log PRIVATE FILE_SET CXX_MODULES FILES third_party/wrappers/spdlog.cppm)
target_link_libraries(dnc_log PRIVATE dnc_engine spdlog)
target_compile_definitions(dnc_log PRIVATE _WIN32_WINNT=0x0A00)
dnc_apply_engine_checks(dnc_log)

enable_testing()
file(CONFIGURE OUTPUT "${PROJECT_BINARY_DIR}/check-space.cmake" CONTENT [[
execute_process(COMMAND python "@space_guard@" "@PROJECT_BINARY_DIR@" COMMAND_ERROR_IS_FATAL ANY)
]] @ONLY)
set_property(DIRECTORY APPEND PROPERTY TEST_INCLUDE_FILES "${PROJECT_BINARY_DIR}/check-space.cmake")
add_test(NAME legacy_boundary COMMAND python "${PROJECT_SOURCE_DIR}/tools/check-legacy.py"
    --db "${CMAKE_CURRENT_BINARY_DIR}/compile_commands.json")
foreach(name IN ITEMS audio pacing platform overlay graphics shader vulkan log unicode jobs latency resources residency replay algorithms simd ecs collision script jit world vm scene stg components)
    set(target dnc_${name}_test)
    if(name STREQUAL "ecs")
        add_executable(${target} tests/ecs_native.cpp)
    else()
        add_executable(${target} tests/${name}.cpp)
    endif()
    target_link_libraries(${target} PRIVATE dnc_engine dnc_log)
    target_link_options(${target} PRIVATE -static-libgcc -static-libstdc++)
    dnc_test_link(${target})
    dnc_apply_engine_checks(${target})
    add_test(NAME ${name} COMMAND ${target})
endforeach()
target_link_libraries(dnc_overlay_test PRIVATE SDL3::SDL3-static imgui)
add_executable(dnc_config_ui_test tests/config_ui.cpp app/config/view.cpp app/config/windows.cpp app/config/DnhConfig.rc
    app/config/CacheAction.cpp "$<$<PLATFORM_ID:Windows>:third_party/wrappers/config_file.cpp>")
target_include_directories(dnc_config_ui_test PRIVATE "$<$<COMPILE_LANGUAGE:RC>:${PROJECT_SOURCE_DIR}/app>")
target_link_options(dnc_config_ui_test PRIVATE -specs=${CMAKE_CURRENT_BINARY_DIR}/dnc.specs)
target_sources(dnc_config_ui_test PRIVATE FILE_SET CXX_MODULES FILES
    app/config/view.cppm app/config/platform.cppm app/config/cache.cppm app/config/cli.cppm)
target_link_libraries(dnc_config_ui_test PRIVATE dnc_engine imgui)
target_link_options(dnc_config_ui_test PRIVATE -static-libgcc -static-libstdc++)
dnc_test_link(dnc_config_ui_test)
dnc_apply_engine_checks(dnc_config_ui_test)
add_test(NAME config_ui COMMAND dnc_config_ui_test)
foreach(name IN ITEMS graphics shader)
    target_sources(dnc_${name}_test PRIVATE FILE_SET pixels TYPE CXX_MODULES FILES tests/pixel.cppm)
endforeach()
foreach(name IN ITEMS shader vulkan)
    target_sources(dnc_${name}_test PRIVATE FILE_SET dxbc TYPE CXX_MODULES FILES tests/dxbc.cppm)
endforeach()
add_executable(dnc_update_test tests/update.cpp tests/update.rc)
target_link_options(dnc_update_test PRIVATE -specs=${CMAKE_CURRENT_BINARY_DIR}/dnc.specs)
target_link_libraries(dnc_update_test PRIVATE dnc_engine)
target_link_options(dnc_update_test PRIVATE -static-libgcc -static-libstdc++)
dnc_test_link(dnc_update_test)
dnc_apply_engine_checks(dnc_update_test)
add_test(NAME update COMMAND python "${PROJECT_SOURCE_DIR}/tests/update.py" "$<TARGET_FILE:dnc_update_test>")
set_tests_properties(update PROPERTIES TIMEOUT 60)
target_link_libraries(dnc_simd_test PRIVATE quadmath)
configure_file(third_party/core-math/cases.wc cases.wc COPYONLY)
target_link_options(dnc_simd_test PRIVATE -Wl,-Map=dnc_simd_test.map)
target_compile_options(dnc_algorithms_test PRIVATE -fno-tree-vectorize)
target_link_libraries(dnc_graphics_test PRIVATE deflate)
target_link_libraries(dnc_resources_test PRIVATE deflate)
target_link_libraries(dnc_vulkan_test PRIVATE SDL3::SDL3-static)
target_include_directories(dnc_vulkan_test SYSTEM PRIVATE third_party/sdl3/src/video/khronos)
target_compile_definitions(dnc_vulkan_test PRIVATE VK_NO_PROTOTYPES)
set_tests_properties(vulkan PROPERTIES SKIP_RETURN_CODE 77)
target_link_libraries(dnc_latency_test PRIVATE SDL3::SDL3-static)
set_tests_properties(latency PROPERTIES TIMEOUT 60 RUN_SERIAL TRUE)
target_link_libraries(dnc_platform_test PRIVATE SDL3::SDL3-static)
target_compile_definitions(dnc_platform_test PRIVATE _WIN32_WINNT=0x0A00)

set(executor app/dnc)
set(fingerprint "${PROJECT_BINARY_DIR}/dnc_version.h")
add_custom_target(dnc_version COMMAND python "${PROJECT_SOURCE_DIR}/tools/version.py" "${fingerprint}"
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}" BYPRODUCTS "${fingerprint}" VERBATIM)
set_property(SOURCE ${executor}/session.cpp APPEND PROPERTY COMPILE_OPTIONS "-include${fingerprint}")
set_property(SOURCE ${executor}/session.cpp APPEND PROPERTY COMPILE_DEFINITIONS
    "DNC_ENGINE_VERSION=\"${DNC_VERSION_TAG}\""
    "DNC_BUILD_CONFIG=\"$<IF:$<BOOL:${DNH_ENABLE_UBSAN}>,UBSan,$<CONFIG>> LTO=$<IF:$<OR:$<CONFIG:Release>,$<BOOL:${DNH_ENABLE_LTO}>>,ON,OFF> UBSan=${DNH_ENABLE_UBSAN}\"")
set(config app/config)
target_sources(dnc_jobs_test PRIVATE tests/loading.cpp)
set_tests_properties(jobs PROPERTIES TIMEOUT 60)

add_executable(dnc_asset_audit EXCLUDE_FROM_ALL tests/assets.cpp)
target_link_libraries(dnc_asset_audit PRIVATE dnc_engine dnc_log bcrypt deflate)
target_link_options(dnc_asset_audit PRIVATE -static-libgcc -static-libstdc++)

add_library(dnc_app STATIC)
add_dependencies(dnc_app dnc_version)
target_sources(dnc_app
    PUBLIC FILE_SET CXX_MODULES BASE_DIRS ${executor} FILES
        ${executor}/platform.cppm ${executor}/diagnostics.cppm ${executor}/app.cppm
    PRIVATE ${executor}/platform.cpp ${executor}/app.cpp ${executor}/assets.cpp ${executor}/menu.cpp
        ${executor}/frame.cpp ${executor}/output.cpp ${executor}/precompile.cpp ${executor}/session.cpp)
target_link_libraries(dnc_app PUBLIC dnc_engine PRIVATE dnc_log winmm gdi32 shlwapi psapi)
target_compile_definitions(dnc_app PRIVATE WIN32 _WINDOWS UNICODE _UNICODE _WIN32_WINNT=0x0A00)
target_compile_options(dnc_app PRIVATE -Werror)
dnc_apply_engine_checks(dnc_app)

# Only the lifecycle checkpoints vary for the fault-injection test.
add_executable(dnc_adapters_test tests/ecs.cpp ${executor}/lifecycle.cpp)
target_link_libraries(dnc_adapters_test PRIVATE dnc_app)
target_link_options(dnc_adapters_test PRIVATE -static-libgcc -static-libstdc++)
dnc_test_link(dnc_adapters_test)
dnc_apply_engine_checks(dnc_adapters_test)
add_test(NAME adapters COMMAND dnc_adapters_test)

add_library(dnc_test_files STATIC)
target_sources(dnc_test_files PUBLIC FILE_SET CXX_MODULES FILES tests/fixture.cppm)
dnc_apply_engine_checks(dnc_test_files)
target_link_libraries(dnc_asset_audit PRIVATE dnc_test_files)
foreach(name IN ITEMS adapters audio ecs graphics jobs log resources script shader update vulkan)
    target_link_libraries(dnc_${name}_test PRIVATE dnc_test_files)
endforeach()
target_link_libraries(dnc_script_test PRIVATE dnc_app quadmath)

set(executor_sources ${executor}/main.cpp ${executor}/lifecycle.cpp)
file(GLOB config_sources CONFIGURE_DEPENDS ${config}/*.cpp)
add_executable(dnc WIN32 ${executor_sources} ${executor}/dnc.rc)
add_executable(dnc_config WIN32 ${config_sources} ${config}/DnhConfig.rc
    "$<$<PLATFORM_ID:Windows>:third_party/wrappers/config_file.cpp>")
add_executable(dnc_archive WIN32 app/archive/main.cpp app/archive/cli.cpp app/archive/view.cpp
    app/archive/windows.cpp app/archive/dnc_archive.rc)
target_sources(dnc_archive PRIVATE FILE_SET CXX_MODULES FILES
    app/archive/platform.cppm app/archive/cli.cppm app/archive/model.cppm app/archive/text.cppm app/archive/view.cppm)
add_executable(dnc_archive_test tests/archive.cpp app/archive/view.cpp)
target_sources(dnc_archive_test PRIVATE FILE_SET CXX_MODULES FILES app/archive/model.cppm app/archive/text.cppm app/archive/view.cppm)
target_link_libraries(dnc_archive_test PRIVATE dnc_engine imgui SDL3::SDL3-static)
target_link_options(dnc_archive_test PRIVATE -static-libgcc -static-libstdc++)
dnc_test_link(dnc_archive_test)
dnc_apply_engine_checks(dnc_archive_test)
add_dependencies(dnc_archive_test dnc_archive)
add_test(NAME archive COMMAND dnc_archive_test)
set_tests_properties(archive PROPERTIES TIMEOUT 60)
set_property(SOURCE ${executor}/dnc.rc app/archive/dnc_archive.rc APPEND PROPERTY OBJECT_DEPENDS
    "${PROJECT_SOURCE_DIR}/app/dnc.manifest"
    "${PROJECT_SOURCE_DIR}/app/dnc.ico")
set_property(SOURCE ${config}/DnhConfig.rc APPEND PROPERTY OBJECT_DEPENDS
    "${PROJECT_SOURCE_DIR}/app/dnc.manifest"
    "${PROJECT_SOURCE_DIR}/app/dnc_config.ico")

# Keep GCC's end files except the second RT_MANIFEST injected by WinLibs.
execute_process(COMMAND "${CMAKE_CXX_COMPILER}" -dumpspecs OUTPUT_VARIABLE gcc_specs)
string(REGEX MATCH "\\*endfile:\n[^\n]+" end_files "${gcc_specs}")
string(REPLACE "%{!shared:%:if-exists(default-manifest.o%s)}" "" end_files "${end_files}")
file(CONFIGURE OUTPUT dnc.specs CONTENT "@end_files@\n\n" @ONLY)
target_sources(dnc_config PRIVATE FILE_SET CXX_MODULES FILES
    app/config/platform.cppm app/config/cache.cppm app/config/view.cppm app/config/cli.cppm)
foreach(tool IN ITEMS dnc_config dnc_archive)
    target_link_libraries(${tool} PRIVATE dnc_engine imgui)
    target_compile_definitions(${tool} PRIVATE WIN32 _WINDOWS UNICODE _UNICODE NOMINMAX)
    target_compile_options(${tool} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra;-Wshadow;-Wconversion;-Werror>")
endforeach()
function(dnc_version_resource target description)
    set(resource "${PROJECT_BINARY_DIR}/${target}_version.rc")
    configure_file(app/version.rc.in "${resource}" @ONLY)
    target_sources(${target} PRIVATE "${resource}")
endfunction()
dnc_version_resource(dnc "Danmakufu: New Classic")
dnc_version_resource(dnc_config "Danmakufu: New Classic Config")
dnc_version_resource(dnc_archive "Danmakufu: New Classic Archive Tool")
add_dependencies(dnc_config_ui_test dnc_config)


# Use the same SDL callbacks in-process, without SDL's generated main.
add_executable(dnc_session_test tests/session.cpp ${executor_sources})
target_compile_definitions(dnc_session_test PRIVATE DNH_SESSION_TEST SDL_MAIN_NOIMPL)
foreach(target IN ITEMS dnc dnc_session_test)
    target_compile_definitions(${target} PRIVATE WIN32 _WINDOWS UNICODE _UNICODE _WIN32_WINNT=0x0A00)
    target_compile_options(${target} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra;-Wshadow;-Wconversion;-Werror>")
    target_link_libraries(${target} PRIVATE dnc_app)
endforeach()
target_link_options(dnc_session_test PRIVATE -static-libgcc -static-libstdc++)

dnc_test_link(dnc_asset_audit)
dnc_test_link(dnc_session_test)

# Production links consume GIMPLE, while tests can link the ordinary object code.
foreach(target IN ITEMS SDL3-static ogg vorbis dr_mp3 deflate core_math spdlog llfio dnc_engine dnc_log dnc_app)
    set_property(TARGET ${target} PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
    target_compile_options(${target} PRIVATE "$<$<AND:$<CONFIG:Release>,$<COMPILE_LANGUAGE:C,CXX>>:-ffat-lto-objects>")
endforeach()
foreach(app IN ITEMS dnc dnc_config dnc_archive)
    set_property(TARGET ${app} PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
    # Normal partitions preserve the libdeflate dispatch symbols in dnc.map.
    target_link_options(${app} PRIVATE "$<$<CONFIG:Release>:-flto=4>")
endforeach()

add_test(NAME session COMMAND pwsh -NoProfile -File "${PROJECT_SOURCE_DIR}/tests/session.ps1"
    -Exe "$<TARGET_FILE:dnc_session_test>")
add_test(NAME offline_compilation COMMAND pwsh -NoProfile -File "${PROJECT_SOURCE_DIR}/tests/precompile.ps1"
    -Exe "$<TARGET_FILE:dnc>")
add_test(NAME replay_flow COMMAND pwsh -NoProfile -File "${PROJECT_SOURCE_DIR}/tests/replay-flow.ps1"
    -Exe "$<TARGET_FILE:dnc>")
add_test(NAME script_unicode COMMAND pwsh -NoProfile -File "${PROJECT_SOURCE_DIR}/tests/unicode.ps1"
    -Exe "$<TARGET_FILE:dnc>")

get_property(regressions DIRECTORY PROPERTY TESTS)
set_tests_properties(${regressions} PROPERTIES ENVIRONMENT "DNC_NO_UPDATE=1")

# Importers of instrumented GCC module templates must use the same sanitizer settings.
foreach(target IN ITEMS dnc_asset_audit dnc_session_test)
    target_compile_options(${target} PRIVATE
        "$<$<BOOL:${DNH_ENABLE_UBSAN}>:-fsanitize=undefined;-fsanitize-undefined-trap-on-error;-fstack-protector-strong>")
endforeach()

foreach(app IN ITEMS dnc dnc_config dnc_archive)
    target_include_directories(${app} PRIVATE "$<$<COMPILE_LANGUAGE:RC>:${PROJECT_SOURCE_DIR}/app>")
    target_link_options(${app} PRIVATE -specs=${CMAKE_CURRENT_BINARY_DIR}/dnc.specs -municode -static-libgcc -static-libstdc++)
    target_compile_options(${app} PRIVATE
        "$<$<AND:$<COMPILE_LANGUAGE:CXX>,$<BOOL:${DNH_ENABLE_UBSAN}>>:-fsanitize=undefined;-fsanitize-undefined-trap-on-error;-fstack-protector-strong>")
    target_link_options(${app} PRIVATE "$<$<CONFIG:Release>:-Wl,-Map=${app}.map>")
    add_custom_command(TARGET ${app} POST_BUILD
        COMMAND "$<$<CONFIG:Release>:${CMAKE_COMMAND};-E;copy_if_different;${app}.map;bin/${app}.map>"
        COMMAND_EXPAND_LISTS VERBATIM)
endforeach()

set(DNC_PLAYTEST_GAMES "hsob;dlw;thrss" CACHE STRING "Playtest directories receiving runtime binaries")
foreach(app IN ITEMS dnc dnc_config)
    foreach(game IN LISTS DNC_PLAYTEST_GAMES)
        set(playtest "${PROJECT_SOURCE_DIR}/playtest/${game}")
        add_custom_command(TARGET ${app} POST_BUILD
            COMMAND cmd /C if $<CONFIG:Release>==1 if exist "${playtest}/." "${CMAKE_COMMAND}" -E copy_if_different
                    "$<TARGET_FILE:${app}>" "${playtest}/$<TARGET_FILE_NAME:${app}>"
            VERBATIM)
    endforeach()
endforeach()
