file(GLOB_RECURSE engine_modules CONFIGURE_DEPENDS "engine/*.cppm")
file(GLOB_RECURSE engine_sources CONFIGURE_DEPENDS "engine/*.cpp")
list(FILTER engine_sources EXCLUDE REGEX "/graphics/(d3d11|d3d12|gl)[.]cpp$|/core/log[.]cpp$|/simd/(scalar|sse2|sse41|avx2|avx512)_(logic|media)[.]cpp$|_(windows|linux|macos|web|posix|portable|sdl)[.]cpp$")
foreach(exclusion IN LISTS dnc_source_exclusions)
    list(FILTER engine_sources EXCLUDE REGEX "${exclusion}")
    list(FILTER engine_modules EXCLUDE REGEX "${exclusion}")
endforeach()
file(GLOB vendor_modules CONFIGURE_DEPENDS "third_party/wrapper/*.cppm")
list(FILTER vendor_modules EXCLUDE REGEX "/(audio|clock|curl|font|gl|intrinsic|ipc|quadmath|spirv_cross|stb|spdlog)[.]cppm$")
file(GLOB bridges CONFIGURE_DEPENDS "third_party/wrapper/*.cpp")
list(FILTER bridges EXCLUDE REGEX "/(dxbc|spirv_cross_bridge|spdlog_bridge|sdl_main)[.]cpp$|_(windows|linux|macos|web|posix)[.]cpp$")

add_library(dnc_engine STATIC ${engine_sources} ${bridges} ${dnc_platform_sources})
target_sources(dnc_engine PUBLIC FILE_SET CXX_MODULES BASE_DIRS engine third_party/wrapper
    FILES ${engine_modules} ${vendor_modules} ${dnc_vendor_modules})
string(COMPARE EQUAL "${platform}" "web" browser)
string(COMPARE EQUAL "${platform}" "windows" windows)
string(COMPARE EQUAL "${architecture}" "x86" x86)
configure_file(engine/platform/target.cppm.in wrapper/target.cppm @ONLY)
list(JOIN dnc_backends ", " backend_types)
configure_file(engine/graphics/backend.cppm.in wrapper/backend.cppm @ONLY)
target_sources(dnc_engine PUBLIC FILE_SET selection TYPE CXX_MODULES
    BASE_DIRS "${CMAKE_CURRENT_BINARY_DIR}/wrapper" FILES "${CMAKE_CURRENT_BINARY_DIR}/wrapper/backend.cppm" "${CMAKE_CURRENT_BINARY_DIR}/wrapper/target.cppm" ${dnc_program_modules})
target_compile_definitions(dnc_engine PRIVATE OV_EXCLUDE_STATIC_CALLBACKS)
# Only runtime consumers need the audio archives. The vendor module still needs their headers.
target_link_libraries(dnc_engine PUBLIC dnc_platform_defs dnc_checks
    PRIVATE dnc_vkd3d_shader core_math deflate webpdecoder cgltf imgui ${dnc_vector_library} dnc::sdl3_headers dnc::vulkan_headers
    "$<$<NOT:$<IN_LIST:$<TARGET_PROPERTY:NAME>,dnc_config;dnc_config_ui_test;dnc_archiver;dnc_archiver_test>>:vorbis;dr_mp3;dr_flac;opusfile>"
    ${dnc_engine_libraries} "$<LINK_ONLY:SDL3::SDL3-static>" ${dnc_runtime})
set_property(SOURCE engine/platform/update_windows.cpp engine/platform/update_portable.cpp APPEND PROPERTY COMPILE_DEFINITIONS
    "DNC_ENGINE_VERSION=\"${PROJECT_VERSION}\""
    "DNC_ENGINE_REVISION=${DNC_VERSION_REVISION}"
    "DNC_UPDATE_PUBLIC_KEY=\"${DNC_UPDATE_PUBLIC_KEY}\"")

add_library(dnc_log STATIC engine/core/log.cpp ${dnc_log_adapter} ${dnc_log_bridge})
target_sources(dnc_log PUBLIC FILE_SET CXX_MODULES FILES third_party/wrapper/spdlog.cppm)
target_link_libraries(dnc_log PRIVATE dnc_engine spdlog)

# GCC 16.2 hits Bad file data on dnc.engine.runtime.client.gcm without -fno-module-lazy.
set_property(SOURCE engine/stg/system.cppm engine/script/client.cppm engine/stg/record.cpp engine/stg/library.cpp
 APPEND PROPERTY COMPILE_OPTIONS "$<$<AND:$<PLATFORM_ID:Windows>,$<CXX_COMPILER_ID:GNU>>:-fno-module-lazy>")

file(GLOB signature_sources CONFIGURE_DEPENDS "engine/script/*.cpp" "engine/script/*.cppm"
    "engine/session/dx*.cpp" "engine/session/dx*.cppm")
set(native_signature "${platform}:${architecture}:${compiler}:${CMAKE_CXX_COMPILER_VERSION}:${CMAKE_BUILD_TYPE}:${DNC_ENABLE_UBSAN}")
foreach(unit IN LISTS signature_sources)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${unit}")
    file(SHA256 "${unit}" unit_hash)
    string(APPEND native_signature "${unit_hash}")
endforeach()
string(SHA256 native_signature "${native_signature}")
string(SUBSTRING "${native_signature}" 0 16 native_signature)
set_property(SOURCE engine/script/native_windows.cpp APPEND PROPERTY COMPILE_DEFINITIONS
    DNC_NATIVE_BUILD=0x${native_signature}ULL)
set_property(SOURCE engine/script/cache.cpp APPEND PROPERTY COMPILE_DEFINITIONS
    DNC_NATIVE_BUILD=0x${native_signature}ULL)

file(GLOB shader_signature_sources CONFIGURE_DEPENDS "engine/graphics/shader*.cpp" "engine/graphics/shader*.cppm"
    "engine/graphics/spirv*.cpp" "engine/graphics/spirv*.cppm" "third_party/overlay/integer_power.c.in"
    "third_party/overlay/loop_budget.c.in" "third_party/wrapper/vkd3d_shader*.*" "engine/graphics/rdef.cpp")
set(shader_signature "${dnc_vkd3d_revision}:${platform}:${architecture}:${compiler}:${CMAKE_CXX_COMPILER_VERSION}:${CMAKE_BUILD_TYPE}:${DNC_ENABLE_UBSAN}")
foreach(unit IN LISTS shader_signature_sources)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${unit}")
    file(SHA256 "${unit}" unit_hash)
    string(APPEND shader_signature "${unit_hash}")
endforeach()
string(SHA256 shader_signature "${shader_signature}")
string(SUBSTRING "${shader_signature}" 0 16 shader_signature)
set_property(SOURCE engine/graphics/shader_cache.cpp APPEND PROPERTY COMPILE_DEFINITIONS
    DNC_SHADER_BUILD=0x${shader_signature}ULL)

dnc_configure_simd(dnc_engine)
foreach(target IN ITEMS SDL3-static ogg vorbis dr_mp3 dr_flac opus opusfile cgltf
        deflate core_math spdlog imgui dnc_engine dnc_log)
    dnc_configure_compiler(${target})
endforeach()
