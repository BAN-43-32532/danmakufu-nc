find_program(dnc_lto_make mingw32-make REQUIRED)
set(dnc_temp_env "${CMAKE_COMMAND}" -E env "TMP=${dnc_temp_dir}" "TEMP=${dnc_temp_dir}" "TMPDIR=${dnc_temp_dir}")
set(CMAKE_C_COMPILER_LAUNCHER ${dnc_temp_env})
set(CMAKE_CXX_LINKER_LAUNCHER ${dnc_temp_env} "MAKE=${dnc_lto_make}")

# Resolve a bare windres from the preset even when only configure has the WinLibs PATH.
cmake_path(GET CMAKE_C_COMPILER PARENT_PATH dnc_toolchain_dir)
cmake_path(ABSOLUTE_PATH CMAKE_RC_COMPILER BASE_DIRECTORY "${dnc_toolchain_dir}")

# Synthetic module targets do not inherit CXX_COMPILER_LAUNCHER.
# Wrap the compile rule itself, along with Ninja's separate scan and RC rules.
list(JOIN dnc_temp_env "\" \"" dnc_temp_command)
# gcc-ar also creates temporary response files for large LTO archives.
foreach(rule IN ITEMS CXX_COMPILE_OBJECT CXX_SCANDEP_SOURCE RC_COMPILE_OBJECT
        C_ARCHIVE_CREATE_IPO C_ARCHIVE_APPEND_IPO C_ARCHIVE_FINISH_IPO
        CXX_ARCHIVE_CREATE_IPO CXX_ARCHIVE_APPEND_IPO CXX_ARCHIVE_FINISH_IPO)
    string(PREPEND CMAKE_${rule} "\"${dnc_temp_command}\" ")
endforeach()

# Keep GCC's end files except the second RT_MANIFEST injected by WinLibs.
execute_process(COMMAND "${CMAKE_CXX_COMPILER}" -dumpspecs OUTPUT_VARIABLE gcc_specs COMMAND_ERROR_IS_FATAL ANY)
string(REGEX MATCH "\\*endfile:\n[^\n]+" end_files "${gcc_specs}")
string(REPLACE "%{!shared:%:if-exists(default-manifest.o%s)}" "" end_files "${end_files}")
file(CONFIGURE OUTPUT dnc.specs CONTENT "@end_files@\n\n" @ONLY)
set(dnc_runtime -l:libstdc++.a -l:libgcc.a -l:libgcc_eh.a -l:libwinpthread.a)
set(dnc_test_runtime stdc++exp)
set(dnc_quadmath -l:libquadmath.a)
set(dnc_resource_specs "-specs=${CMAKE_CURRENT_BINARY_DIR}/dnc.specs")
target_link_options(dnc_platform_defs INTERFACE -static-libgcc -static-libstdc++)
