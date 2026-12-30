dnc_dependency(cgltf jkuhlmann/cgltf 360db1a95480fe102ae9c69b27c5d101167ff5ba DOWNLOAD_ONLY YES)
add_library(cgltf STATIC third_party/wrapper/cgltf.c)
target_include_directories(cgltf PUBLIC "${cgltf_SOURCE_DIR}")
target_compile_options(cgltf PRIVATE -ffunction-sections -fdata-sections)
