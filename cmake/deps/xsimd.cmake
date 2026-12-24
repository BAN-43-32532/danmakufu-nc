dnc_dependency(xsimd xtensor-stack/xsimd e88a72831858123924f7118f345dfe5d70d95991
    DOWNLOAD_ONLY YES)
add_library(dnc_xsimd INTERFACE)
add_library(dnc::xsimd ALIAS dnc_xsimd)
target_include_directories(dnc_xsimd SYSTEM INTERFACE "${xsimd_SOURCE_DIR}/include")
