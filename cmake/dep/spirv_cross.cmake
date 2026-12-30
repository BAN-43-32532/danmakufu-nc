dnc_dependency(spirv_cross KhronosGroup/SPIRV-Cross 9386697ee5848b5244ebd39009568822a9d915bb DOWNLOAD_ONLY YES)
set(SPIRV_CROSS_EXCEPTIONS_TO_ASSERTIONS OFF)
add_library(spirv-cross-core STATIC)
foreach(unit IN ITEMS spirv_cross spirv_parser spirv_cross_parsed_ir spirv_cfg)
    target_sources(spirv-cross-core PRIVATE "${spirv_cross_SOURCE_DIR}/${unit}.cpp")
endforeach()
add_library(spirv-cross-glsl STATIC "${spirv_cross_SOURCE_DIR}/spirv_glsl.cpp")
# The upstream void setter lacks the exception barrier used by spvc_compiler_compile.
file(READ "${spirv_cross_SOURCE_DIR}/spirv_cross_c.cpp" cross_api)
string(APPEND cross_api [=[
extern "C" spvc_result spvc_resource_name(spvc_compiler c, SpvId id, const char *value) noexcept {
    SPVC_BEGIN_SAFE_SCOPE { spvc_compiler_set_name(c, id, value); }
    SPVC_END_SAFE_SCOPE(c->context, SPVC_ERROR_INVALID_ARGUMENT)
    return SPVC_SUCCESS;
}
]=])
file(CONFIGURE OUTPUT wrapper/spirv_cross_c.cpp CONTENT "${cross_api}" @ONLY)
add_library(spirv-cross-c STATIC "${CMAKE_CURRENT_BINARY_DIR}/wrapper/spirv_cross_c.cpp")
target_include_directories(spirv-cross-c PRIVATE "${spirv_cross_SOURCE_DIR}")
list(APPEND dnc_vendor_modules third_party/wrapper/spirv_cross.cppm)
list(APPEND dnc_platform_sources third_party/wrapper/spirv_cross_bridge.cpp)
target_compile_definitions(spirv-cross-c PRIVATE SPIRV_CROSS_C_API_GLSL=1)
set_property(SOURCE third_party/wrapper/spirv_cross_bridge.cpp APPEND PROPERTY INCLUDE_DIRECTORIES "${spirv_cross_SOURCE_DIR}")
target_link_libraries(spirv-cross-glsl PRIVATE spirv-cross-core)
target_link_libraries(spirv-cross-c PRIVATE spirv-cross-glsl ${dnc_cross_extra_backends})
foreach(lib IN ITEMS spirv-cross-core spirv-cross-glsl spirv-cross-c)
    set_target_properties(${lib} PROPERTIES CXX_STANDARD 17 CXX_SCAN_FOR_MODULES OFF CXX_MODULE_STD OFF)
    target_compile_options(${lib} PRIVATE -fexceptions ${dnc_cross_eh} -ffunction-sections -fdata-sections)
endforeach()
target_link_options(spirv-cross-c INTERFACE ${dnc_cross_eh})
list(APPEND dnc_engine_libraries spirv-cross-c)
