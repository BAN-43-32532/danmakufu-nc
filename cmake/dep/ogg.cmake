dnc_dependency(ogg xiph/ogg be05b13e98b048f0b5a0f5fa8ce514d56db5f822
    DOWNLOAD_ONLY YES)
add_library(ogg STATIC ${ogg_SOURCE_DIR}/src/bitwise.c ${ogg_SOURCE_DIR}/src/framing.c)
target_include_directories(ogg PUBLIC ${ogg_SOURCE_DIR}/include)
