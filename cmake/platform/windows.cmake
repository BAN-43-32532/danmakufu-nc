add_library(dnc_platform_defs INTERFACE)
target_compile_definitions(dnc_platform_defs INTERFACE
    "$<$<COMPILE_LANGUAGE:C,CXX>:WIN32;_WINDOWS;UNICODE;_UNICODE;NOMINMAX;WIN32_LEAN_AND_MEAN;_WIN32_WINNT=0x0A00>")
set(dnc_llfio_libraries ntdll psapi bcrypt ole32 uuid ws2_32)
set(dnc_engine_libraries d3d12 d3d11 dxgi d3dcompiler_47 dwrite ole32 windowscodecs shlwapi
    bcrypt crypt32 shell32 pathcch imm32 winmm gdi32)
set(dnc_app_libraries winmm gdi32 shlwapi psapi)
set(dnc_platform_sources engine/core/archive_windows.cpp)
set(dnc_config_bridge third_party/wrapper/config_file.cpp)
set_source_files_properties(engine/asset/image.cpp engine/graphics/probe.cpp engine/graphics/d3d12.cpp engine/graphics/d3d11.cpp engine/graphics/vulkan.cpp engine/asset/text.cpp engine/graphics/shader.cpp
    PROPERTIES COMPILE_DEFINITIONS "CINTERFACE;COBJMACROS;WIDL_C_INLINE_WRAPPERS")
set_source_files_properties(engine/audio/system.cpp PROPERTIES COMPILE_DEFINITIONS "CINTERFACE;COBJMACROS")

if(MINGW)
    find_program(dnc_lto_make mingw32-make REQUIRED)
    set(dnc_temp_env "${CMAKE_COMMAND}" -E env "TMP=${dnc_temp_dir}" "TEMP=${dnc_temp_dir}" "TMPDIR=${dnc_temp_dir}")
    set(CMAKE_C_COMPILER_LAUNCHER ${dnc_temp_env})
    set(CMAKE_CXX_LINKER_LAUNCHER ${dnc_temp_env} "MAKE=${dnc_lto_make}")

    # Resolve a bare windres from the preset even when only configure has the WinLibs PATH.
    cmake_path(GET CMAKE_C_COMPILER PARENT_PATH dnc_toolchain_dir)
    cmake_path(ABSOLUTE_PATH CMAKE_RC_COMPILER BASE_DIRECTORY "${dnc_toolchain_dir}")

    # Synthetic module targets do not inherit CXX_COMPILER_LAUNCHER.
    # Wrap the compile rule itself, along with Ninja's separate scan and RC rules.
    list(JOIN dnc_temp_env "\" \"" dnc_temp_command)
    # gcc-ar also creates temporary response files for large LTO archives.
    foreach(rule IN ITEMS CXX_COMPILE_OBJECT CXX_SCANDEP_SOURCE RC_COMPILE_OBJECT
            C_ARCHIVE_CREATE_IPO C_ARCHIVE_APPEND_IPO C_ARCHIVE_FINISH_IPO
            CXX_ARCHIVE_CREATE_IPO CXX_ARCHIVE_APPEND_IPO CXX_ARCHIVE_FINISH_IPO)
        string(PREPEND CMAKE_${rule} "\"${dnc_temp_command}\" ")
    endforeach()

    # Keep GCC's end files except the second RT_MANIFEST injected by WinLibs.
    execute_process(COMMAND "${CMAKE_CXX_COMPILER}" -dumpspecs OUTPUT_VARIABLE gcc_specs)
    string(REGEX MATCH "\\*endfile:\n[^\n]+" end_files "${gcc_specs}")
    string(REPLACE "%{!shared:%:if-exists(default-manifest.o%s)}" "" end_files "${end_files}")
    file(CONFIGURE OUTPUT dnc.specs CONTENT "@end_files@\n\n" @ONLY)
    set(dnc_runtime -l:libstdc++.a -l:libgcc.a -l:libgcc_eh.a -l:libwinpthread.a)
    set(dnc_test_runtime stdc++exp)
    set(dnc_quadmath -l:libquadmath.a)
    set(dnc_resource_specs "-specs=${CMAKE_CURRENT_BINARY_DIR}/dnc.specs")
    add_link_options(-static-libgcc -static-libstdc++)
endif()

function(dnc_configure_gui_app target description rc_file ico_file)
    set_target_properties(${target} PROPERTIES WIN32_EXECUTABLE TRUE)
    target_include_directories(${target} PRIVATE "$<$<COMPILE_LANGUAGE:RC>:${PROJECT_SOURCE_DIR}/app>")
    target_link_options(${target} PRIVATE ${dnc_resource_specs} -municode
        "$<$<CONFIG:Release>:-Wl,-Map=${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/${target}.map>")
    set_property(SOURCE "${rc_file}" APPEND PROPERTY OBJECT_DEPENDS
        "${PROJECT_SOURCE_DIR}/app/dnc.manifest" "${PROJECT_SOURCE_DIR}/app/${ico_file}")
    set(resource "${PROJECT_BINARY_DIR}/${target}_version.rc")
    configure_file(cmake/platform/version.rc.in "${resource}" @ONLY)
    target_sources(${target} PRIVATE "${rc_file}" "${resource}")
    foreach(game IN LISTS DNC_PLAYTEST_GAMES)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND "${CMAKE_COMMAND}" "-Dconfig=$<CONFIG>" "-Dsource=$<TARGET_FILE:${target}>"
                "-Dgame=${game}" "-Droot=${PROJECT_SOURCE_DIR}/playtest"
                -P "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/deploy.cmake" VERBATIM)
    endforeach()
endfunction()
