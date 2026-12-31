add_library(dnc_platform_defs INTERFACE)
dnc_embed_program(skin engine/graphics/skin.dxbc)
set(dnc_program_modules "${CMAKE_CURRENT_BINARY_DIR}/wrapper/skin.cppm")
set(dnc_tool_apps config archiver)
set(dnc_test_directories test)
set(dnc_sdl_on HIDAPI VULKAN OPENGL OPENGLES OFFSCREEN DIALOG AUDIO)
set(dnc_sdl_off XINPUT)
find_package(Freetype REQUIRED)
find_package(Fontconfig REQUIRED)
set(dnc_engine_libraries Freetype::Freetype Fontconfig::Fontconfig dl pthread)
set(dnc_app_libraries pthread)
function(dnc_configure_gui_app target description rc_file ico_file)
    target_link_options(${target} PRIVATE "$<$<CXX_COMPILER_ID:GNU>:-static-libstdc++;-static-libgcc>")
    set_target_properties(${target} PROPERTIES BUILD_RPATH "" INSTALL_RPATH "")
endfunction()
function(dnc_add_deployment)
endfunction()
set(dnc_platform_sources engine/core/archive_posix.cpp engine/core/directory_posix.cpp
    engine/core/vfs_posix.cpp engine/core/module_linux.cpp)
list(APPEND dnc_platform_sources engine/core/file_posix.cpp engine/asset/unicode_portable.cpp
    third_party/wrapper/codepage_linux.cpp)
set(dnc_image_library stb)
list(APPEND dnc_engine_libraries stb)
list(APPEND dnc_vendor_modules third_party/wrapper/stb.cppm)
list(APPEND dnc_platform_sources engine/asset/image_portable.cpp)
set(dnc_backends VulkanBackend GlBackend)
list(APPEND dnc_platform_sources engine/platform/vulkan_linux.cpp)
list(APPEND dnc_platform_sources engine/script/native_portable.cpp)
find_package(OpenGL REQUIRED)
list(APPEND dnc_engine_libraries OpenGL::GL)
list(APPEND dnc_vendor_modules third_party/wrapper/gl.cppm)
list(APPEND dnc_platform_sources engine/graphics/gl.cpp)
list(APPEND dnc_platform_sources engine/platform/config_time_portable.cpp
    engine/platform/console_portable.cpp engine/platform/dialog_linux.cpp
    engine/platform/identity_posix.cpp engine/platform/update_portable.cpp)
list(APPEND dnc_platform_sources engine/graphics/probe_portable.cpp engine/graphics/shader_portable.cpp)
# Read little-endian SPIR-V words without requiring a host shader compiler.
foreach(stage IN ITEMS vs_main vs_sprite vs_mesh vs_present ps_main ps_skin ps_present ps_simple ps_filtered ps_object)
    set(path "${PROJECT_SOURCE_DIR}/engine/graphics/spirv/${stage}.spv")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${path}")
    file(READ "${path}" hex HEX)
    string(REGEX REPLACE "(..)(..)(..)(..)" "0x\\4\\3\\2\\1u," ${stage}_words "${hex}")
endforeach()
configure_file(engine/graphics/builtin_spirv_linux.cpp.in wrapper/builtin_spirv_linux.cpp @ONLY)
list(APPEND dnc_platform_sources "${CMAKE_CURRENT_BINARY_DIR}/wrapper/builtin_spirv_linux.cpp"
    engine/graphics/probe_linux.cpp)
list(APPEND dnc_vendor_modules third_party/wrapper/audio.cppm)
list(APPEND dnc_platform_sources engine/audio/system_sdl.cpp)
list(APPEND dnc_vendor_modules third_party/wrapper/clock.cppm third_party/wrapper/font.cppm third_party/wrapper/ipc.cppm)
list(APPEND dnc_platform_sources engine/asset/text_portable.cpp engine/platform/desktop_portable.cpp)
list(APPEND dnc_platform_sources engine/platform/process_linux.cpp)
set_property(SOURCE engine/session/dx_binding.cpp engine/stg/stg_stage_binding.cpp
    engine/stg/game_bullet.cpp engine/stg/game_play.cpp engine/stg/game_combat.cpp engine/stg/game.cpp
    APPEND PROPERTY COMPILE_OPTIONS "$<$<CXX_COMPILER_ID:Clang>:-ferror-limit=0>")

# GCC 16's lazy BMI reader loses Callback::operator() in the IPC dispatch lambda.
set_property(SOURCE engine/platform/instance_posix.cpp APPEND PROPERTY COMPILE_OPTIONS "$<$<CXX_COMPILER_ID:GNU>:-fno-module-lazy>")

list(APPEND dnc_vendor_modules third_party/wrapper/intrinsic.cppm)
set(dnc_shader_dependencies spirv_cross)
set(dnc_network_dependencies mbedtls curl)

list(APPEND dnc_platform_sources engine/core/job_posix.cpp engine/platform/instance_posix.cpp
    engine/platform/clock_posix.cpp engine/platform/window_posix.cpp
    engine/platform/crash_linux.cpp engine/platform/order_portable.cpp
    engine/platform/http_posix.cpp engine/platform/log_path_portable.cpp
    engine/core/utility_portable.cpp engine/script/script_host_portable.cpp)
set(dnc_log_adapter engine/core/log_posix.cpp)
