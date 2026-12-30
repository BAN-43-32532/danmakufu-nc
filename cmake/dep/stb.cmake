dnc_dependency(stb nothings/stb 21866938dc8288aec83f31bb02e655a0d3847cd7 DOWNLOAD_ONLY YES)
add_library(stb STATIC third_party/wrapper/stb.c)
target_include_directories(stb SYSTEM PUBLIC "${stb_SOURCE_DIR}")
