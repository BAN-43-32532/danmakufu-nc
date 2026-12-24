dnc_dependency(spdlog gabime/spdlog 79524ddd08a4ec981b7fea76afd08ee05f83755d
    DOWNLOAD_ONLY YES)
add_library(spdlog STATIC ${spdlog_SOURCE_DIR}/src/spdlog.cpp ${spdlog_SOURCE_DIR}/src/async.cpp)
target_include_directories(spdlog SYSTEM BEFORE PUBLIC third_party/overlays/spdlog/include)
target_include_directories(spdlog SYSTEM PUBLIC ${spdlog_SOURCE_DIR}/include)
target_compile_definitions(spdlog PUBLIC SPDLOG_COMPILED_LIB SPDLOG_USE_STD_FORMAT SPDLOG_DISABLE_DEFAULT_LOGGER)
target_compile_definitions(spdlog PRIVATE SPDLOG_NO_EXCEPTIONS)
set_target_properties(spdlog PROPERTIES CXX_SCAN_FOR_MODULES OFF)
set_source_files_properties(third_party/wrappers/spdlog_bridge.cpp PROPERTIES
    CXX_SCAN_FOR_MODULES ON COMPILE_DEFINITIONS SPDLOG_NO_EXCEPTIONS)
