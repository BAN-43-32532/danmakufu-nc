dnc_dependency(ogg xiph/ogg be05b13e98b048f0b5a0f5fa8ce514d56db5f822
    DOWNLOAD_ONLY YES)
add_library(ogg STATIC ${ogg_SOURCE_DIR}/src/bitwise.c ${ogg_SOURCE_DIR}/src/framing.c)
target_include_directories(ogg PUBLIC ${ogg_SOURCE_DIR}/include)

set(INCLUDE_INTTYPES_H 0)
set(INCLUDE_STDINT_H 1)
set(INCLUDE_SYS_TYPES_H 0)
foreach(width IN ITEMS 16 32 64)
    set(SIZE${width} int${width}_t)
    set(USIZE${width} uint${width}_t)
endforeach()
configure_file("${ogg_SOURCE_DIR}/include/ogg/config_types.h.in" "ogg/config_types.h" @ONLY)
target_include_directories(ogg PUBLIC "$<$<NOT:$<PLATFORM_ID:Windows>>:${CMAKE_CURRENT_BINARY_DIR}>")
