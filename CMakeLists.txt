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
project(danmakufu_nc VERSION 0.1.0 LANGUAGES C CXX RC)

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
    set_property(TARGET ${target} PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE ${DNC_TEST_LTO})
    target_link_options(${target} PRIVATE "$<$<CONFIG:Release>:$<IF:$<BOOL:${DNC_TEST_LTO}>,-flto=4,-fno-lto>>")
endfunction()

function(dnc_apply_engine_checks target)
    target_compile_options(${target} PRIVATE
        "$<$<COMPILE_LANGUAGE:C,CXX>:-Wall;-Wextra;-Wshadow;-Wconversion>"
        "$<$<AND:$<COMPILE_LANGUAGE:C,CXX>,$<BOOL:${DNH_ENABLE_ANALYZER}>>:-fanalyzer>"
        "$<$<BOOL:${DNH_ENABLE_UBSAN}>:-fsanitize=undefined;-fsanitize-undefined-trap-on-error;-fstack-protector-strong>")
endfunction()

add_library(zlib STATIC
    third_party/zlib/adler32.c third_party/zlib/crc32.c third_party/zlib/inffast.c
    third_party/zlib/inflate.c third_party/zlib/inftrees.c third_party/zlib/zutil.c)
target_include_directories(zlib PUBLIC third_party/zlib)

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

set(deflate_dir third_party/libdeflate/lib)
add_library(deflate STATIC
    ${deflate_dir}/utils.c ${deflate_dir}/adler32.c ${deflate_dir}/crc32.c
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
set_source_files_properties(engine/update/update.cpp PROPERTIES COMPILE_DEFINITIONS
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
target_compile_definitions(imgui PRIVATE IMGUI_DISABLE_WIN32_DEFAULT_CLIPBOARD_FUNCTIONS IMGUI_DISABLE_WIN32_DEFAULT_IME_FUNCTIONS)
set_property(SOURCE engine/graphics/overlay.cpp APPEND PROPERTY COMPILE_OPTIONS "-isystem${PROJECT_SOURCE_DIR}/third_party/imgui")
# Refuse new build and test runs below the project volume reserve.
set(space_guard "${PROJECT_SOURCE_DIR}/tools/check-space.py")
add_custom_target(dnc_space_check
    COMMAND python "${space_guard}" "${PROJECT_BINARY_DIR}"
    VERBATIM)
# GCC 16 may read the shared script data destructor before its module dependencies.
set_property(SOURCE tests/replay.cpp tests/components.cpp engine/stg/information.cppm engine/stg/system.cppm engine/runtime/manager.cppm engine/stg/records.cppm engine/stg/records.cpp engine/stg/library.cppm engine/stg/library.cpp
    APPEND PROPERTY COMPILE_OPTIONS "$<$<CXX_COMPILER_ID:GNU>:-fno-module-lazy>")
add_library(dnc_engine STATIC)
add_dependencies(dnc_engine dnc_space_check)
target_link_libraries(dnc_engine PRIVATE imgui)
# Bind native cache records to the compiler, IR, host ABI and code generator.
set(native_signature "${CMAKE_CXX_COMPILER_VERSION}:${CMAKE_BUILD_TYPE}:${DNH_ENABLE_UBSAN}")
foreach(unit IN ITEMS engine/script/native.cpp engine/script/native.cppm engine/script/script.cppm
        engine/script/vm.cppm engine/script/host.cppm engine/script/dialect.cppm engine/script/bind.cppm engine/script/vm.cpp engine/script/frontend.cpp engine/script/host.cpp engine/script/analyze.cpp engine/script/value.cpp engine/script/cache.cpp
        source/GcLib/gstd/Script.cpp source/GcLib/gstd/Script.hpp engine/runtime/client.cpp engine/runtime/client.cppm engine/script/adapter.cppm)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${unit}")
    file(SHA256 "${CMAKE_CURRENT_SOURCE_DIR}/${unit}" unit_hash)
    string(APPEND native_signature "${unit_hash}")
endforeach()
string(SHA256 native_signature "${native_signature}")
string(SUBSTRING "${native_signature}" 0 16 native_signature)
set_property(SOURCE engine/script/native.cpp APPEND PROPERTY COMPILE_DEFINITIONS
    _WIN32_WINNT=0x0A00 DNC_NATIVE_BUILD=0x${native_signature}ULL)
set_source_files_properties(engine/platform/dialog.cpp PROPERTIES COMPILE_DEFINITIONS "_WIN32_WINNT=0x0A00")
target_link_libraries(dnc_engine PRIVATE bcrypt shell32 spdlog llfio "$<$<PLATFORM_ID:Windows>:pathcch>")
target_sources(dnc_engine
    PUBLIC FILE_SET CXX_MODULES BASE_DIRS engine third_party/wrappers FILES
        third_party/wrappers/llfio.cppm third_party/wrappers/spdlog.cppm third_party/wrappers/sdl.cppm
        third_party/wrappers/deflate.cppm third_party/wrappers/codecs.cppm
        engine/platform/config_text.cppm engine/platform/config_controls.cppm
        engine/graphics/com.cppm engine/graphics/builtin.cppm engine/graphics/vk_instance.cppm engine/shader/spirv.cppm
        engine/update/update.cppm engine/world/world.cppm engine/session/session.cppm engine/session/content.cppm engine/session/render_types.cppm engine/stg/motion.cppm engine/stg/collision.cppm engine/stg/data.cppm engine/stg/shots.cppm engine/stg/items.cppm engine/stg/actors.cppm engine/stg/replay.cppm engine/stg/metadata.cppm engine/stg/controller.cppm
        engine/runtime/sound.cppm engine/runtime/texture.cppm engine/runtime/input.cppm engine/runtime/graphics.cppm engine/runtime/host.cppm
        engine/runtime/text_host.cppm
        engine/runtime/mesh_host.cppm
        engine/runtime/render_host.cppm
        engine/runtime/script_host.cppm
        engine/runtime/drawables.cppm engine/runtime/entities.cppm engine/runtime/dx.cppm engine/runtime/objects.cppm engine/runtime/manager.cppm engine/runtime/client.cppm engine/stg/information.cppm engine/stg/system.cppm engine/stg/records.cppm engine/stg/library.cppm engine/stg/game.cppm
        engine/runtime/vfs_host.cppm
        engine/script/dx_objects.cppm engine/script/adapter.cppm engine/script/dx_bindings.cppm
        engine/script/stg_control_bindings.cppm engine/script/stg_stage_bindings.cppm engine/script/stg_package_bindings.cppm
        engine/config/config.cppm engine/platform/input_map.cppm engine/core/utility.cppm engine/core/record.cppm
        engine/session/render_objects.cppm engine/script/client.cppm engine/core/runtime.cppm engine/text/layout.cppm engine/shader/state.cppm engine/mesh/elfreina.cppm engine/stg/session.cppm engine/script/file.cppm engine/session/scene.cppm engine/session/geometry.cppm engine/session/render_session.cppm engine/session/preload.cppm engine/session/presentation.cppm
        engine/script/native.cppm engine/script/script.cppm engine/script/vm.cppm engine/script/host.cppm engine/script/dialect.cppm engine/script/bind.cppm engine/ecs/ecs.cppm engine/collision/collision.cppm engine/simd/simd.cppm engine/core/pacing.cppm engine/core/callback.cppm engine/core/file.cppm engine/core/type.cppm engine/vfs/vfs.cppm engine/jobs/jobs.cppm engine/core/log.cppm engine/core/diag.cppm engine/text/unicode.cppm engine/audio/limiter.cppm engine/audio/audio.cppm engine/core/context.cppm
        engine/platform/order.cppm engine/platform/platform.cppm engine/math/math.cppm engine/mesh/mesh.cppm engine/image/image.cppm engine/graphics/graphics.cppm engine/graphics/overlay.cppm
        engine/text/text.cppm engine/shader/shader.cppm
    PRIVATE third_party/wrappers/llfio_bridge.cpp engine/core/file.cpp engine/update/update.cpp engine/script/native.cpp engine/script/vm.cpp engine/script/frontend.cpp engine/script/host.cpp engine/script/analyze.cpp engine/script/cache.cpp engine/script/value.cpp engine/math/elementary.cpp engine/ecs/ecs.cpp engine/collision/collision.cpp engine/simd/dispatch.cpp engine/simd/reference.cpp engine/mesh/mesh.cpp engine/vfs/vfs.cpp engine/jobs/jobs.cpp engine/core/log.cpp third_party/wrappers/spdlog_bridge.cpp engine/text/unicode.cpp engine/audio/decoder.cpp engine/audio/system.cpp
        engine/platform/order.cpp engine/platform/dialog.cpp engine/platform/clock.cpp engine/platform/input.cpp engine/platform/window.cpp
        engine/stg/motion.cpp engine/stg/collision.cpp engine/stg/data.cpp engine/stg/shots.cpp engine/stg/items.cpp engine/stg/actors.cpp engine/stg/replay.cpp engine/stg/metadata.cpp engine/stg/controller.cpp
        engine/runtime/sound.cpp engine/runtime/texture.cpp engine/runtime/input.cpp engine/runtime/graphics.cpp engine/runtime/host.cpp
        engine/runtime/text_host.cpp
        engine/runtime/mesh_host.cpp
        engine/runtime/render_host.cpp
        engine/runtime/script_host.cpp
        engine/runtime/drawables.cpp
        engine/runtime/entities.cpp
        engine/runtime/dx.cpp
        engine/runtime/client.cpp engine/stg/records.cpp engine/stg/library.cpp
        engine/stg/game_scripts.cpp engine/stg/game_combat.cpp engine/stg/game_bullets.cpp engine/stg/game_play.cpp
        engine/runtime/vfs_host.cpp
        engine/script/dx_objects.cpp engine/script/dx_bindings.cpp
        engine/script/stg_control_bindings.cpp engine/script/stg_stage_bindings.cpp engine/script/stg_package_bindings.cpp
        engine/config/config.cpp engine/platform/input_map.cpp engine/core/utility.cpp engine/core/record.cpp
        engine/session/render_objects.cpp engine/script/client.cpp engine/core/runtime.cpp engine/text/layout.cpp engine/shader/state.cpp engine/mesh/elfreina.cpp engine/stg/session.cpp engine/script/file.cpp engine/session/scene.cpp engine/session/geometry.cpp engine/session/render_session.cpp engine/session/preload.cpp engine/image/image.cpp engine/graphics/probe.cpp engine/graphics/overlay.cpp engine/graphics/d3d12.cpp engine/graphics/d3d11.cpp engine/graphics/vulkan.cpp engine/text/text.cpp engine/shader/shader.cpp
        engine/shader/spirv.cpp engine/shader/cache.cpp engine/shader/validate.cpp)
target_include_directories(dnc_engine SYSTEM PRIVATE third_party/xsimd/include)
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
set_source_files_properties(engine/image/image.cpp engine/graphics/probe.cpp engine/graphics/d3d12.cpp engine/graphics/d3d11.cpp engine/graphics/vulkan.cpp engine/text/text.cpp engine/shader/shader.cpp
    PROPERTIES COMPILE_DEFINITIONS "CINTERFACE;COBJMACROS;WIDL_C_INLINE_WRAPPERS")
set_source_files_properties(engine/graphics/vk_instance.cppm engine/graphics/probe.cpp engine/graphics/vulkan.cpp
    PROPERTIES COMPILE_OPTIONS "-isystem${CMAKE_CURRENT_SOURCE_DIR}/third_party/sdl3/src/video/khronos")
set_source_files_properties(engine/jobs/jobs.cpp PROPERTIES COMPILE_DEFINITIONS "_WIN32_WINNT=0x0A00")
set_source_files_properties(engine/audio/system.cpp PROPERTIES COMPILE_DEFINITIONS "CINTERFACE;COBJMACROS")
target_compile_definitions(dnc_engine
    PUBLIC "$<$<COMPILE_LANGUAGE:CXX>:NOMINMAX;WIN32_LEAN_AND_MEAN>"
    PRIVATE OV_EXCLUDE_STATIC_CALLBACKS)
target_link_libraries(dnc_engine PRIVATE core_math deflate zlib d3d12 d3d11 dxgi d3dcompiler_47 dwrite vorbis dr_mp3 ole32 windowscodecs shlwapi SDL3::SDL3-static
    # Resolve GCC TLS and unwind helpers before the implicit dynamic pthread import.
    -l:libstdc++.a -l:libgcc.a -l:libgcc_eh.a -l:libwinpthread.a)
dnc_apply_engine_checks(dnc_engine)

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
    target_link_libraries(${target} PRIVATE dnc_engine)
    target_link_options(${target} PRIVATE -static-libgcc -static-libstdc++)
    dnc_test_link(${target})
    dnc_apply_engine_checks(${target})
    add_test(NAME ${name} COMMAND ${target})
endforeach()
target_link_libraries(dnc_overlay_test PRIVATE SDL3::SDL3-static)
# WinLibs keeps the std::print terminal backend in the experimental archive.
foreach(name IN ITEMS graphics shader vulkan collision overlay vm scene stg components)
    target_link_libraries(dnc_${name}_test PRIVATE stdc++exp)
endforeach()
foreach(name IN ITEMS graphics shader)
    target_sources(dnc_${name}_test PRIVATE FILE_SET pixels TYPE CXX_MODULES FILES tests/pixel.cppm)
endforeach()
foreach(name IN ITEMS shader vulkan)
    target_sources(dnc_${name}_test PRIVATE FILE_SET dxbc TYPE CXX_MODULES FILES tests/dxbc.cppm)
endforeach()
add_executable(dnc_update_test tests/update.cpp tests/update.rc)
target_link_options(dnc_update_test PRIVATE -specs=${CMAKE_CURRENT_BINARY_DIR}/woo.specs)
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
target_link_libraries(dnc_graphics_test PRIVATE zlib)
target_link_libraries(dnc_vulkan_test PRIVATE SDL3::SDL3-static)
target_include_directories(dnc_vulkan_test SYSTEM PRIVATE third_party/sdl3/src/video/khronos)
target_compile_definitions(dnc_vulkan_test PRIVATE VK_NO_PROTOTYPES)
set_tests_properties(vulkan PROPERTIES SKIP_RETURN_CODE 77)
target_link_libraries(dnc_latency_test PRIVATE SDL3::SDL3-static)
set_tests_properties(latency PROPERTIES TIMEOUT 60 RUN_SERIAL TRUE)
target_link_libraries(dnc_platform_test PRIVATE SDL3::SDL3-static)
target_compile_definitions(dnc_platform_test PRIVATE _WIN32_WINNT=0x0A00)

set(executor source/TouhouDanmakufu/DnhExecutor)
set(fingerprint "${PROJECT_BINARY_DIR}/dnc_version.h")
add_custom_target(dnc_version COMMAND python "${PROJECT_SOURCE_DIR}/tools/version.py" "${fingerprint}"
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}" BYPRODUCTS "${fingerprint}" VERBATIM)
set_property(SOURCE ${executor}/WinMain.cpp APPEND PROPERTY COMPILE_OPTIONS "-include${fingerprint}")
set_property(SOURCE ${executor}/WinMain.cpp APPEND PROPERTY COMPILE_DEFINITIONS
    "DNC_ENGINE_VERSION=\"${PROJECT_VERSION}\""
    "DNC_BUILD_CONFIG=\"$<IF:$<BOOL:${DNH_ENABLE_UBSAN}>,UBSan,$<CONFIG>> LTO=$<IF:$<OR:$<CONFIG:Release>,$<BOOL:${DNH_ENABLE_LTO}>>,ON,OFF> UBSan=${DNH_ENABLE_UBSAN}\"")
set(config app/config)
set(common source/TouhouDanmakufu/Common)
set(gstd source/GcLib/gstd)
set(base_sources
    ${gstd}/Application.cpp ${gstd}/File.cpp ${gstd}/GstdUtility.cpp
    ${gstd}/Logger.cpp ${gstd}/Thread.cpp
    source/GcLib/directx/DirectInput.cpp ${common}/DnhConfiguration.cpp)
add_library(woo_base STATIC ${base_sources})
target_compile_options(woo_base PUBLIC $<$<COMPILE_LANGUAGE:CXX>:-Wstrict-aliasing=2>)
target_compile_definitions(woo_base PUBLIC WIN32 _WINDOWS UNICODE _UNICODE)
target_link_libraries(woo_base PUBLIC zlib dnc_engine SDL3::SDL3-static
    winmm comctl32 gdi32 shlwapi psapi)

target_include_directories(dnc_resources_test SYSTEM PRIVATE source/GcLib)
target_link_libraries(dnc_resources_test PRIVATE woo_base)
target_sources(dnc_jobs_test PRIVATE tests/loading.cpp)
target_include_directories(dnc_jobs_test SYSTEM PRIVATE source/GcLib)
target_link_libraries(dnc_jobs_test PRIVATE woo_base)
set_tests_properties(jobs PROPERTIES TIMEOUT 60)

add_executable(dnc_asset_audit EXCLUDE_FROM_ALL tests/assets.cpp)
target_link_libraries(dnc_asset_audit PRIVATE woo_base bcrypt deflate)
target_link_options(dnc_asset_audit PRIVATE -static-libgcc -static-libstdc++)

file(GLOB woo_sources CONFIGURE_DEPENDS ${gstd}/*.cpp source/GcLib/directx/*.cpp ${common}/*.cpp)
list(TRANSFORM base_sources PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/")
list(REMOVE_ITEM woo_sources ${base_sources})
add_library(woo_common STATIC ${woo_sources})
target_link_libraries(woo_common PUBLIC woo_base)
# Device adapter contracts exercise the executor bridges separately from native ECS.
add_executable(dnc_adapters_test tests/ecs.cpp)
target_include_directories(dnc_adapters_test SYSTEM PRIVATE ${common} source/GcLib)
target_link_libraries(dnc_adapters_test PRIVATE woo_common)
target_link_options(dnc_adapters_test PRIVATE -static-libgcc -static-libstdc++)
dnc_test_link(dnc_adapters_test)
dnc_apply_engine_checks(dnc_adapters_test)
add_test(NAME adapters COMMAND dnc_adapters_test)
target_include_directories(dnc_world_test SYSTEM PRIVATE source/GcLib)
target_link_libraries(dnc_world_test PRIVATE woo_common)
target_include_directories(dnc_script_test SYSTEM PRIVATE source/GcLib)
target_link_libraries(dnc_script_test PRIVATE woo_common quadmath)

file(GLOB executor_sources CONFIGURE_DEPENDS ${executor}/*.cpp)
file(GLOB config_sources CONFIGURE_DEPENDS ${config}/*.cpp)
add_executable(dnc WIN32 ${executor_sources} ${executor}/DnhExecuter.rc)
add_executable(dnc_config WIN32 ${config_sources} ${config}/DnhConfig.rc
    "$<$<PLATFORM_ID:Windows>:third_party/wrappers/config_file.cpp>")
set_property(SOURCE ${executor}/DnhExecuter.rc ${config}/DnhConfig.rc APPEND PROPERTY OBJECT_DEPENDS
    "${PROJECT_SOURCE_DIR}/app/dnc.manifest")

# Keep GCC's end files except the second RT_MANIFEST injected by WinLibs.
execute_process(COMMAND "${CMAKE_CXX_COMPILER}" -dumpspecs OUTPUT_VARIABLE gcc_specs)
string(REGEX MATCH "\\*endfile:\n[^\n]+" end_files "${gcc_specs}")
string(REPLACE "%{!shared:%:if-exists(default-manifest.o%s)}" "" end_files "${end_files}")
file(CONFIGURE OUTPUT woo.specs CONTENT "@end_files@\n\n" @ONLY)
target_link_options(dnc_config PRIVATE "$<$<CONFIG:Release>:-Os>")
target_link_libraries(dnc_config PRIVATE dnc_engine SDL3::SDL3-static winmm comctl32 gdi32 shlwapi)
target_compile_definitions(dnc_config PRIVATE WIN32 _WINDOWS UNICODE _UNICODE NOMINMAX)
target_compile_options(dnc_config PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra;-Wshadow;-Wconversion;-Werror>")
target_link_libraries(dnc PRIVATE woo_common)

# Use the same SDL callbacks in-process, without SDL's generated main.
add_executable(dnc_session_test tests/session.cpp ${executor_sources})
add_dependencies(dnc dnc_version)
add_dependencies(dnc_session_test dnc_version)
target_include_directories(dnc_session_test PRIVATE ${executor})
target_compile_definitions(dnc_session_test PRIVATE DNH_SESSION_TEST SDL_MAIN_NOIMPL)
target_link_libraries(dnc_session_test PRIVATE woo_common)
target_link_options(dnc_session_test PRIVATE -static-libgcc -static-libstdc++)

dnc_test_link(dnc_asset_audit)
dnc_test_link(dnc_session_test)

# Production links consume GIMPLE, while tests can link the ordinary object code.
foreach(target IN ITEMS SDL3-static zlib ogg vorbis dr_mp3 deflate core_math spdlog llfio dnc_engine woo_base woo_common)
    set_property(TARGET ${target} PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
    target_compile_options(${target} PRIVATE "$<$<AND:$<CONFIG:Release>,$<COMPILE_LANGUAGE:C,CXX>>:-ffat-lto-objects>")
endforeach()
foreach(app IN ITEMS dnc dnc_config)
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
foreach(target IN ITEMS woo_base woo_common dnc_asset_audit dnc_session_test)
    target_compile_options(${target} PRIVATE
        "$<$<BOOL:${DNH_ENABLE_UBSAN}>:-fsanitize=undefined;-fsanitize-undefined-trap-on-error;-fstack-protector-strong>")
endforeach()

foreach(app IN ITEMS dnc dnc_config)
    target_include_directories(${app} PRIVATE "$<$<COMPILE_LANGUAGE:RC>:${PROJECT_SOURCE_DIR}/app>")
    target_link_options(${app} PRIVATE -specs=${CMAKE_CURRENT_BINARY_DIR}/woo.specs -municode -static-libgcc -static-libstdc++)
    target_compile_options(${app} PRIVATE
        "$<$<AND:$<COMPILE_LANGUAGE:CXX>,$<BOOL:${DNH_ENABLE_UBSAN}>>:-fsanitize=undefined;-fsanitize-undefined-trap-on-error;-fstack-protector-strong>")
    target_link_options(${app} PRIVATE "$<$<CONFIG:Release>:-Wl,-Map=${app}.map>")
    foreach(game IN ITEMS hsob dlw thrss)
        set(playtest "${PROJECT_SOURCE_DIR}/playtest/${game}")
        add_custom_command(TARGET ${app} POST_BUILD
            COMMAND cmd /C if $<CONFIG:Release>==1 if exist "${playtest}/." "${CMAKE_COMMAND}" -E copy_if_different
                    "$<TARGET_FILE:${app}>" "${playtest}/$<TARGET_FILE_NAME:${app}>"
            VERBATIM)
    endforeach()
endforeach()
