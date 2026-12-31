dnc_embed_program(skin engine/graphics/skin.dxbc)
set(dnc_program_modules "${CMAKE_CURRENT_BINARY_DIR}/wrapper/skin.cppm")
enable_language(RC)
set(dnc_tool_apps config archiver)
set(dnc_test_directories test)
set(dnc_sdl_on HIDAPI XINPUT VULKAN DIALOG)
set(dnc_sdl_off AUDIO OPENGL OPENGLES OFFSCREEN)
add_library(dnc_platform_defs INTERFACE)
target_compile_definitions(dnc_platform_defs INTERFACE
    "$<$<COMPILE_LANGUAGE:C,CXX>:WIN32;_WINDOWS;UNICODE;_UNICODE;NOMINMAX;WIN32_LEAN_AND_MEAN;_WIN32_WINNT=0x0A00>")
set(dnc_engine_libraries d3d12 d3d11 dxgi d3dcompiler_47 dwrite ole32 windowscodecs shlwapi
    bcrypt crypt32 shell32 pathcch imm32 winmm gdi32 version)
set(dnc_app_libraries winmm gdi32 shlwapi psapi)
set(dnc_platform_sources engine/core/archive_windows.cpp engine/core/directory_windows.cpp engine/core/vfs_windows.cpp)
set_source_files_properties(engine/asset/image_windows.cpp engine/graphics/probe_windows.cpp engine/graphics/d3d12.cpp engine/graphics/d3d11.cpp engine/graphics/vulkan.cpp engine/asset/text_windows.cpp engine/graphics/shader_windows.cpp
    PROPERTIES COMPILE_DEFINITIONS "CINTERFACE;COBJMACROS;WIDL_C_INLINE_WRAPPERS")
set_source_files_properties(engine/audio/system_windows.cpp PROPERTIES COMPILE_DEFINITIONS "CINTERFACE;COBJMACROS")

set(dnc_windows_compiler_1_GNU "mingw")
include("${CMAKE_CURRENT_LIST_DIR}/../compiler/${dnc_windows_compiler_${MINGW}_${CMAKE_CXX_COMPILER_ID}}.cmake" OPTIONAL)

function(dnc_configure_gui_app target description rc_file ico_file)
    set_target_properties(${target} PROPERTIES WIN32_EXECUTABLE TRUE)
    target_include_directories(${target} PRIVATE "$<$<COMPILE_LANGUAGE:RC>:${PROJECT_SOURCE_DIR}/app>")
    target_link_options(${target} PRIVATE
        "$<$<BOOL:${MINGW}>:${dnc_resource_specs};-municode>"
        "$<$<AND:$<BOOL:${MINGW}>,$<CONFIG:Release>>:-Wl,-Map=${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/${target}.map>")
    set_property(SOURCE "${rc_file}" APPEND PROPERTY OBJECT_DEPENDS
        "${PROJECT_SOURCE_DIR}/app/dnc.manifest" "${PROJECT_SOURCE_DIR}/app/${ico_file}")
    set(resource "${PROJECT_BINARY_DIR}/${target}_version.rc")
    configure_file(cmake/platform/version.rc.in "${resource}" @ONLY)
    target_sources(${target} PRIVATE "${rc_file}" "${resource}")
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND "${CMAKE_COMMAND}" "-Dconfig=$<CONFIG>" "-Dsource=$<TARGET_FILE:${target}>"
            "-Dgames=${DNC_PLAYTEST_GAMES}" "-Droot=${PROJECT_SOURCE_DIR}/playtest"
            -P "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/deploy.cmake" VERBATIM)
endfunction()

function(dnc_add_deployment)
    add_custom_target(dnc_deploy_playtest
        COMMAND "${CMAKE_COMMAND}" "-Dconfig=$<CONFIG>" "-Dsource=$<TARGET_FILE:dnc>"
            "-Dgames=${DNC_PLAYTEST_GAMES}" "-Droot=${PROJECT_SOURCE_DIR}/playtest"
            -P "${PROJECT_SOURCE_DIR}/cmake/platform/deploy.cmake"
        COMMAND "${CMAKE_COMMAND}" "-Dconfig=$<CONFIG>" "-Dsource=$<TARGET_FILE:dnc_config>"
            "-Dgames=${DNC_PLAYTEST_GAMES}" "-Droot=${PROJECT_SOURCE_DIR}/playtest"
            -P "${PROJECT_SOURCE_DIR}/cmake/platform/deploy.cmake"
        COMMAND "${CMAKE_COMMAND}" "-Dconfig=$<CONFIG>" "-Dsource=$<TARGET_FILE:dnc_archiver>"
            "-Dgames=${DNC_PLAYTEST_GAMES}" "-Droot=${PROJECT_SOURCE_DIR}/playtest"
            -P "${PROJECT_SOURCE_DIR}/cmake/platform/deploy.cmake"
        DEPENDS dnc dnc_config dnc_archiver
        VERBATIM)
endfunction()
list(APPEND dnc_platform_sources engine/core/file_windows.cpp engine/asset/unicode_windows.cpp)
list(APPEND dnc_platform_sources engine/asset/image_windows.cpp)
set(dnc_backends D3d12Backend D3d11Backend VulkanBackend)
list(APPEND dnc_platform_sources engine/platform/vulkan_windows.cpp)
list(APPEND dnc_platform_sources
    engine/asset/text_windows.cpp
    engine/audio/system_windows.cpp
    engine/platform/desktop_windows.cpp
    engine/platform/console_windows.cpp
    engine/platform/config_time_windows.cpp
    engine/platform/dialog_windows.cpp
    engine/platform/identity_windows.cpp
    engine/platform/process_windows.cpp
    engine/platform/update_windows.cpp
    engine/graphics/builtin_windows.cpp
    engine/graphics/shader_windows.cpp
    engine/graphics/probe_windows.cpp
    engine/script/native_windows.cpp
    engine/graphics/d3d11.cpp engine/graphics/d3d12.cpp)
list(APPEND dnc_platform_sources third_party/wrapper/dxbc.cpp)
set(dnc_network_dependencies mbedtls curl)

list(APPEND dnc_platform_sources engine/core/job_windows.cpp engine/platform/instance_windows.cpp
    engine/platform/clock_windows.cpp engine/platform/window_windows.cpp
    engine/platform/crash_windows.cpp engine/platform/order_windows.cpp
    engine/platform/http_windows.cpp engine/platform/log_path_windows.cpp
    engine/core/utility_windows.cpp engine/script/script_host_windows.cpp)
set(dnc_log_adapter engine/core/log_windows.cpp)
