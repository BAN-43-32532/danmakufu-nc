set(dnc_vkd3d_revision 5c355b5963ef7a51eb152a8f1544542bf5b25610)
dnc_dependency(vkd3d https://gitlab.winehq.org/wine/vkd3d.git ${dnc_vkd3d_revision} DOWNLOAD_ONLY YES)
dnc_dependency(spirv_headers KhronosGroup/SPIRV-Headers fb1379425b16e58dcbdda7be0f8604a7f5cdce78 DOWNLOAD_ONLY YES)

set(grammar "${PROJECT_SOURCE_DIR}/third_party/overlay/vkd3d-1.19.tar.xz")
set(generated "${PROJECT_BINARY_DIR}/wrapper/vkd3d")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${grammar}")
file(ARCHIVE_EXTRACT INPUT "${grammar}" DESTINATION "${generated}")
file(CONFIGURE OUTPUT "${generated}/config.h" CONTENT [=[
#define PACKAGE_VERSION "1.19"
#define HAVE_BUILTIN_POPCOUNT 1
#define HAVE_BUILTIN_CLZ 1
#define HAVE_BUILTIN_CTZ 1
#define HAVE_BUILTIN_ADD_OVERFLOW 1
#define HAVE_SYNC_ADD_AND_FETCH 1
#define HAVE_SYNC_BOOL_COMPARE_AND_SWAP 1
#define HAVE_ATOMIC_EXCHANGE_N 1
#define HAVE_SPIRV_UNIFIED1_GLSL_STD_450_H 1
#define HAVE_SPIRV_UNIFIED1_SPIRV_H 1
]=])
file(CONFIGURE OUTPUT "${generated}/vkd3d_version.h" CONTENT [=[
#define VKD3D_VCS_ID " (git @dnc_vkd3d_revision@)"
]=])
# Apply a versioned IR fix to the generated grammar, leaving the CPM checkout unchanged.
set(power_patch "${PROJECT_SOURCE_DIR}/third_party/overlay/integer_power.c.in")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${power_patch}")
file(READ "${power_patch}" power)
file(READ "${generated}/hlsl.tab.c" parser)
string(FIND "${parser}" "static bool intrinsic_pow(" offset)
string(SUBSTRING "${parser}" ${offset} -1 intrinsic)
string(FIND "${intrinsic}" "    struct hlsl_ir_node *log, *mul;" declaration)
string(FIND "${intrinsic}" "log = add_unary_arithmetic_expr" logarithm)
string(SUBSTRING "${intrinsic}" 0 ${logarithm} prefix)
string(FIND "${prefix}" "\n" end REVERSE)
math(EXPR begin "${offset} + ${declaration}")
math(EXPR end "${offset} + ${end}")
string(SUBSTRING "${parser}" 0 ${begin} before)
string(SUBSTRING "${parser}" ${end} -1 after)
string(CONCAT parser "${before}" "    struct hlsl_ir_node *log, *mul;\n" "${power}" "${after}")
file(CONFIGURE OUTPUT "${generated}/hlsl.c" CONTENT "${parser}" @ONLY)
set(shader_dir "${vkd3d_SOURCE_DIR}/libs/vkd3d-shader")
file(GLOB compiler_sources CONFIGURE_DEPENDS "${shader_dir}/*.c")
add_library(dnc_vkd3d_shader STATIC ${compiler_sources}
    "${generated}/hlsl.c" "${generated}/hlsl.yy.c"
    "${generated}/preproc.tab.c" "${generated}/preproc.yy.c")
foreach(unit IN ITEMS debug error memory utf8)
    target_sources(dnc_vkd3d_shader PRIVATE "${vkd3d_SOURCE_DIR}/libs/vkd3d-common/${unit}.c")
endforeach()
# The public SDK assumes DLL linkage on Windows. Keep the upstream checkout pristine.
file(READ "${vkd3d_SOURCE_DIR}/include/vkd3d_types.h" types)
string(REPLACE "__declspec(dllimport)" "" types "${types}")
file(CONFIGURE OUTPUT "${generated}/vkd3d_types.h" CONTENT "${types}" @ONLY)
set(dnc_vkd3d_include "${generated}" "${vkd3d_SOURCE_DIR}/include")
set_property(SOURCE third_party/wrapper/vkd3d_shader_bridge.cpp APPEND PROPERTY INCLUDE_DIRECTORIES ${dnc_vkd3d_include})
target_include_directories(dnc_vkd3d_shader SYSTEM PRIVATE ${dnc_vkd3d_include}
    PRIVATE "${vkd3d_SOURCE_DIR}/include/private" "${shader_dir}" "${generated}" "${spirv_headers_SOURCE_DIR}/include")
target_compile_definitions(dnc_vkd3d_shader PRIVATE "$<$<NOT:$<PLATFORM_ID:Windows>>:COM_NO_WINDOWS_H>" _GNU_SOURCE)
target_compile_options(dnc_vkd3d_shader PRIVATE -ffunction-sections -fdata-sections)
