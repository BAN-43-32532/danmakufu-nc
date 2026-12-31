add_library(dnc_platform_defs INTERFACE)
enable_testing()
find_program(dnc_node NAMES node nodejs REQUIRED NO_CMAKE_FIND_ROOT_PATH)
add_test(NAME web_session COMMAND "${dnc_node}" "${PROJECT_SOURCE_DIR}/test/web.cjs"
    "$<TARGET_FILE_DIR:dnc>/dnc.js")
add_test(NAME web_zlabel COMMAND "${dnc_node}" "${PROJECT_SOURCE_DIR}/test/web.cjs"
    "$<TARGET_FILE_DIR:dnc>/dnc.js" zlabel)
add_test(NAME web_mixed_codepage COMMAND "${dnc_node}" "${PROJECT_SOURCE_DIR}/test/web.cjs"
    "$<TARGET_FILE_DIR:dnc>/dnc.js" mixed)
dnc_embed_program(skin engine/graphics/skin.dxbc)
set(dnc_program_modules "${CMAKE_CURRENT_BINARY_DIR}/wrapper/skin.cppm")
set(dnc_sdl_on OPENGLES AUDIO)
set(dnc_sdl_off HIDAPI XINPUT VULKAN OPENGL DIALOG OFFSCREEN)
# WebAssembly has no observable floating-point exception flags.
set(dnc_math_definitions FE_INVALID=0 FE_INEXACT=0 FE_OVERFLOW=0 FE_UNDERFLOW=0 FE_DIVBYZERO=0)
set(dnc_tool_apps)
set(dnc_log_bridge third_party/wrapper/spdlog_web.cpp)
# SDL 3.4.22 registers three anonymous document mouse listeners and leaves
# Emscripten_QuitMouse empty. Keep the checkout intact and scope them to video.
function(dnc_web_mouse)
    set(folder "${SDL3_SOURCE_DIR}/src/video/emscripten")
    set(source "${folder}/SDL_emscriptenmouse.c")
    set(unit "${CMAKE_CURRENT_BINARY_DIR}/wrapper/SDL_emscriptenmouse.c")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}")
    file(READ "${source}" mouse)
    string(REPLACE "document.addEventListener(" "listen(" mouse "${mouse}")
    string(REPLACE "SDL3['mouse_x'] = 0;" [=[SDL3['mouse_x'] = 0;
        SDL3.mouseEvents = new AbortController();
        var listen = (type, fn) => document.addEventListener(type, fn, {signal: SDL3.mouseEvents.signal});]=]
        mouse "${mouse}")
    string(REPLACE "void Emscripten_QuitMouse(void)\n{\n}" [=[void Emscripten_QuitMouse(void)
{
    MAIN_THREAD_EM_ASM({ Module['SDL3'].mouseEvents.abort(); });
}]=] mouse "${mouse}")
    file(CONFIGURE OUTPUT "${unit}" CONTENT "// dnc: release global mouse listeners on SDL shutdown.\n${mouse}" @ONLY)
    set_source_files_properties("${source}" TARGET_DIRECTORY SDL3-static PROPERTIES HEADER_FILE_ONLY ON)
    set_source_files_properties("${unit}" TARGET_DIRECTORY SDL3-static PROPERTIES INCLUDE_DIRECTORIES "${folder}")
    target_sources(SDL3-static PRIVATE "${unit}")
endfunction()

function(dnc_configure_gui_app target description rc_file ico_file)
    dnc_web_mouse()
    set_target_properties(${target} PROPERTIES SUFFIX ".html")
    target_sources(${target} PRIVATE third_party/wrapper/session_web.cpp)
    target_link_libraries(${target} PRIVATE dnc::sdl3_headers)
    set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS
        "${PROJECT_SOURCE_DIR}/app/dnc/web_shell.html" "${PROJECT_SOURCE_DIR}/app/dnc/host.js")
    target_link_options(${target} PRIVATE
        -sUSE_FREETYPE=1 -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 -sFULL_ES3=1
        -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=268435456 -sSTACK_SIZE=4194304
        -sMODULARIZE=1 -sEXPORT_NAME=DncModule -sINVOKE_RUN=0
        -sEXIT_RUNTIME=1 -sEXPORTED_FUNCTIONS=_main,_dnc_web_stop,_dnc_web_bind,_dnc_web_resize
        --extern-post-js "${PROJECT_SOURCE_DIR}/app/dnc/host.js"
        -sFORCE_FILESYSTEM=1 -sEXPORTED_RUNTIME_METHODS=FS,callMain,ccall
        --shell-file "${PROJECT_SOURCE_DIR}/app/dnc/web_shell.html")
endfunction()
function(dnc_add_deployment)
endfunction()
set(dnc_platform_sources engine/core/archive_posix.cpp engine/core/directory_posix.cpp
    engine/core/vfs_posix.cpp engine/core/module_web.cpp)
list(APPEND dnc_platform_sources engine/core/file_posix.cpp engine/asset/unicode_portable.cpp
    third_party/wrapper/codepage_web.cpp)
set(dnc_image_library stb)
list(APPEND dnc_engine_libraries stb)
list(APPEND dnc_vendor_modules third_party/wrapper/stb.cppm)
list(APPEND dnc_platform_sources engine/asset/image_portable.cpp)
set(dnc_backends GlBackend)
list(APPEND dnc_platform_sources engine/script/native_portable.cpp)
set(dnc_source_exclusions "/platform/http[.]cppm?$" "/graphics/(vulkan|vk_instance|com)[.]cppm?$")
list(APPEND dnc_vendor_modules third_party/wrapper/gl.cppm)
list(APPEND dnc_platform_sources engine/graphics/gl.cpp)
list(APPEND dnc_platform_sources engine/platform/config_time_portable.cpp
    engine/platform/console_portable.cpp engine/platform/dialog_web.cpp
    engine/platform/identity_posix.cpp engine/platform/update_portable.cpp)
list(APPEND dnc_platform_sources engine/graphics/probe_portable.cpp engine/graphics/shader_portable.cpp)
list(APPEND dnc_vendor_modules third_party/wrapper/audio.cppm)
list(APPEND dnc_platform_sources engine/audio/system_sdl.cpp)
list(APPEND dnc_vendor_modules third_party/wrapper/clock.cppm third_party/wrapper/font.cppm)
list(APPEND dnc_platform_sources engine/asset/text_portable.cpp engine/platform/desktop_portable.cpp
    third_party/wrapper/font_web.cpp)
find_path(dnc_ft2include ft2build.h PATH_SUFFIXES freetype2 REQUIRED)
set_source_files_properties(third_party/wrapper/font.cppm PROPERTIES COMPILE_OPTIONS "-isystem${dnc_ft2include}")
set_property(SOURCE engine/session/dx_binding.cpp engine/stg/stg_stage_binding.cpp
    engine/stg/game_bullet.cpp engine/stg/game_play.cpp engine/stg/game_combat.cpp engine/stg/game.cpp
    APPEND PROPERTY COMPILE_OPTIONS "$<$<CXX_COMPILER_ID:Clang>:-ferror-limit=0>")
set(dnc_shader_dependencies spirv_cross)
set(dnc_cross_eh -fwasm-exceptions)

list(APPEND dnc_platform_sources engine/core/job_web.cpp engine/platform/instance_web.cpp
    engine/platform/clock_web.cpp engine/platform/window_posix.cpp
    engine/platform/crash_web.cpp engine/platform/order_portable.cpp
    engine/platform/log_path_portable.cpp
    engine/core/utility_portable.cpp engine/script/script_host_portable.cpp)
set(dnc_log_adapter engine/core/log_posix.cpp)
