foreach(app IN ITEMS dnc config archiver)
    file(GLOB ${app}_modules CONFIGURE_DEPENDS "app/${app}/*.cppm")
    file(GLOB ${app}_sources CONFIGURE_DEPENDS "app/${app}/*.cpp")
    list(FILTER ${app}_sources EXCLUDE REGEX "/(main|lifecycle)[.]cpp$")
endforeach()
add_library(dnc_sdl_main OBJECT third_party/wrapper/sdl_main.cpp)
target_link_libraries(dnc_sdl_main PRIVATE dnc::sdl3_headers dnc_platform_defs)
set_property(TARGET dnc_sdl_main PROPERTY CXX_SCAN_FOR_MODULES OFF)

set(fingerprint "${PROJECT_BINARY_DIR}/dnc_version.h")
add_custom_target(dnc_version COMMAND python "${PROJECT_SOURCE_DIR}/tool/version.py" "${fingerprint}"
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}" BYPRODUCTS "${fingerprint}" VERBATIM)
set_property(SOURCE app/dnc/session.cpp APPEND PROPERTY COMPILE_OPTIONS "-include${fingerprint}")
set_property(SOURCE app/dnc/session.cpp APPEND PROPERTY COMPILE_DEFINITIONS
    "DNC_ENGINE_VERSION=\"${DNC_VERSION_TAG}\""
    "DNC_BUILD_CONFIG=\"$<IF:$<BOOL:${DNC_ENABLE_UBSAN}>,UBSan,$<CONFIG>> LTO=$<IF:${dnc_lto},ON,OFF> UBSan=${DNC_ENABLE_UBSAN}\"")
add_library(dnc_app STATIC ${dnc_sources})
add_dependencies(dnc_app dnc_version)
target_sources(dnc_app PUBLIC FILE_SET CXX_MODULES BASE_DIRS app/dnc FILES ${dnc_modules})
target_link_libraries(dnc_app PUBLIC dnc_engine PRIVATE dnc_log ${dnc_app_libraries})
target_compile_options(dnc_app PRIVATE -Werror)
dnc_enable_fat_lto(dnc_app)

add_executable(dnc app/dnc/main.cpp app/dnc/lifecycle.cpp)
target_link_libraries(dnc PRIVATE dnc_app)
list(APPEND config_sources ${dnc_config_bridge})
foreach(tool IN ITEMS config archiver)
    add_executable(dnc_${tool} app/${tool}/main.cpp ${${tool}_sources})
    target_sources(dnc_${tool} PRIVATE FILE_SET CXX_MODULES FILES ${${tool}_modules})
    target_link_libraries(dnc_${tool} PRIVATE dnc_engine imgui)
endforeach()
foreach(target IN ITEMS dnc dnc_config dnc_archiver)
    target_link_libraries(${target} PRIVATE dnc_sdl_main)
    target_compile_options(${target} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-Werror>")
    dnc_configure_executable_lto(${target} FALSE)
endforeach()
dnc_configure_gui_app(dnc "Danmakufu: New Classic" cmake/platform/dnc.rc dnc.ico)
dnc_configure_gui_app(dnc_config "Danmakufu: New Classic Config" app/config/dnc_config.rc dnc_config.ico)
dnc_configure_gui_app(dnc_archiver "Danmakufu: New Classic Archiver" app/archiver/dnc_archiver.rc dnc_archiver.ico)

if(WIN32)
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
endif()
