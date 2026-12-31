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
set(loop_patch "${PROJECT_SOURCE_DIR}/third_party/overlay/loop_budget.c.in")
set(codegen_source "${shader_dir}/hlsl_codegen.c")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${loop_patch}" "${codegen_source}")
file(READ "${loop_patch}" loop_budget)
file(READ "${codegen_source}" codegen)
set(unroll_fn "static bool loop_unrolling_unroll_loop(")
string(FIND "${codegen}" "${unroll_fn}" unroll_pos)
string(SUBSTRING "${codegen}" 0 ${unroll_pos} cg_before)
string(SUBSTRING "${codegen}" ${unroll_pos} -1 cg_rest)
set(simplify_call "        loop_unrolling_simplify(ctx, &target_if->then_block, &state, &index);\n")
string(FIND "${cg_rest}" "${simplify_call}" simplify_pos)
string(LENGTH "${simplify_call}" simplify_len)
math(EXPR cg_after_pos "${simplify_pos} + ${simplify_len}")
string(SUBSTRING "${cg_rest}" 0 ${cg_after_pos} cg_mid)
string(SUBSTRING "${cg_rest}" ${cg_after_pos} -1 cg_after)
set(budget_check "        if (hlsl_version_ge(ctx, 4, 0) && loop->unroll_type == HLSL_LOOP_UNROLL && !unroll_limit && count_block_instrs(&draft, 512) >= 512)\n            goto fail;\n")
string(CONCAT codegen "${cg_before}" "${loop_budget}\n" "${cg_mid}" "${budget_check}" "${cg_after}")
file(WRITE "${generated}/hlsl_codegen.c" "${codegen}")
file(GLOB compiler_sources CONFIGURE_DEPENDS "${shader_dir}/*.c")
list(FILTER compiler_sources EXCLUDE REGEX "/hlsl_codegen[.]c$")
add_library(dnc_vkd3d_shader STATIC ${compiler_sources}
    "${generated}/hlsl.c" "${generated}/hlsl_codegen.c" "${generated}/hlsl.yy.c"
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
target_compile_options(dnc_vkd3d_shader PRIVATE -ffunction-sections -fdata-sections -Os)
