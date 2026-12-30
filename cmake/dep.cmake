cmake_path(SET default_cache NORMALIZE "${CMAKE_BINARY_DIR}/../.cpm-cache")
set(cache_paths "${CPM_SOURCE_CACHE}" "$ENV{CPM_SOURCE_CACHE}" "${default_cache}")
list(FILTER cache_paths EXCLUDE REGEX "^$")
list(GET cache_paths 0 cache_path)
file(TO_CMAKE_PATH "${cache_path}" normalized_cache)
set(CPM_SOURCE_CACHE "${normalized_cache}" CACHE PATH "Persistent CPM checkouts")
set(CPM_SOURCE_CACHE "${normalized_cache}")
option(CPM_OFFLINE "Require existing locked CPM checkouts" OFF)
set(FETCHCONTENT_FULLY_DISCONNECTED "${CPM_OFFLINE}")
find_package(Git REQUIRED)
include(${CMAKE_CURRENT_LIST_DIR}/CPM.cmake)

function(dnc_checkout path revision)
    execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${path}" rev-parse HEAD
        OUTPUT_VARIABLE actual OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
    string(COMPARE EQUAL "${actual}" "${revision}" matches)
    set(level_0 FATAL_ERROR)
    set(level_1 STATUS)
    message(${level_${matches}} "Checkout ${path} at ${actual} (required ${revision})")
endfunction()

# FetchContent's fully disconnected mode prohibits all downloads. Verify HEAD
# even when a cached or user-supplied checkout bypasses the fetch step.
macro(dnc_dependency name repo revision)
    string(REGEX REPLACE "^([^/:]+)/([^/]+)$" "https://github.com/\\1/\\2.git" repository "${repo}")
    CPMAddPackage(NAME ${name} GIT_REPOSITORY "${repository}" GIT_TAG ${revision}
        CUSTOM_CACHE_KEY ${revision} GIT_SHALLOW FALSE ${ARGN})
    dnc_checkout("${${name}_SOURCE_DIR}" "${revision}")
endmacro()

foreach(dep IN ITEMS sdl3 ${dnc_vector_dependency} libdeflate ogg vorbis dr_libs spdlog imgui ${dnc_image_library} ${dnc_io_libraries} core_math vkd3d_shader ${dnc_shader_dependencies})
    include(${CMAKE_CURRENT_LIST_DIR}/dep/${dep}.cmake)
endforeach()

# Standalone diagnostic tools consume the same resolved checkouts.
file(WRITE "${CMAKE_BINARY_DIR}/dependency-paths.txt" "")
foreach(dep IN ITEMS SDL3 xsimd libdeflate ogg vorbis dr_libs imgui llfio quickcpplib outcome spdlog)
    file(APPEND "${CMAKE_BINARY_DIR}/dependency-paths.txt" "${dep}=${${dep}_SOURCE_DIR}\n")
endforeach()
