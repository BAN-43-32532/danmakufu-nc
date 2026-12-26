if(DEFINED CPM_SOURCE_CACHE AND NOT CPM_SOURCE_CACHE STREQUAL "")
    file(TO_CMAKE_PATH "${CPM_SOURCE_CACHE}" CPM_SOURCE_CACHE)
elseif(NOT "$ENV{CPM_SOURCE_CACHE}" STREQUAL "")
    file(TO_CMAKE_PATH "$ENV{CPM_SOURCE_CACHE}" CPM_SOURCE_CACHE)
else()
    cmake_path(SET CPM_SOURCE_CACHE NORMALIZE "${CMAKE_BINARY_DIR}/../.cpm-cache")
endif()
set(CPM_SOURCE_CACHE "${CPM_SOURCE_CACHE}" CACHE PATH "Persistent CPM checkouts" FORCE)
option(CPM_OFFLINE "Require existing locked CPM checkouts" OFF)
set(FETCHCONTENT_FULLY_DISCONNECTED "${CPM_OFFLINE}")
find_package(Git REQUIRED)
include(${CMAKE_CURRENT_LIST_DIR}/CPM.cmake)

function(dnc_checkout path revision)
    execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${path}" rev-parse HEAD
        OUTPUT_VARIABLE actual OUTPUT_STRIP_TRAILING_WHITESPACE RESULT_VARIABLE status ERROR_QUIET)
    if(NOT status EQUAL 0 OR NOT actual STREQUAL revision)
        message(FATAL_ERROR "Missing or incorrect checkout: ${path} (expected ${revision}, found ${actual}). Configure online with CPM_OFFLINE=OFF.")
    endif()
    message(STATUS "Verified ${path} @ ${actual}")
endfunction()

# Stable, explicit keys let offline configurations fail before FetchContent attempts any network access.
macro(dnc_dependency name repo revision)
    string(TOLOWER "${name}" _id)
    set(_dir "${CPM_SOURCE_CACHE}/${_id}/${revision}")
    if(CPM_OFFLINE)
        dnc_checkout("${_dir}" "${revision}")
    endif()
    CPMAddPackage(NAME ${name} GITHUB_REPOSITORY ${repo} GIT_TAG ${revision}
        CUSTOM_CACHE_KEY ${revision} GIT_SHALLOW FALSE ${ARGN})
    dnc_checkout("${${name}_SOURCE_DIR}" "${revision}")
endmacro()

foreach(dep IN ITEMS sdl3 xsimd libdeflate ogg vorbis dr_libs spdlog imgui llfio core_math)
    include(${CMAKE_CURRENT_LIST_DIR}/dep/${dep}.cmake)
endforeach()

# Standalone diagnostic tools consume the same resolved checkouts.
file(WRITE "${CMAKE_BINARY_DIR}/dependency-paths.txt" "")
foreach(dep IN ITEMS SDL3 xsimd libdeflate ogg vorbis dr_libs imgui llfio quickcpplib outcome spdlog)
    file(APPEND "${CMAKE_BINARY_DIR}/dependency-paths.txt" "${dep}=${${dep}_SOURCE_DIR}\n")
endforeach()
