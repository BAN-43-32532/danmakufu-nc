set(dnc_profile
    "$<$<STREQUAL:${DNC_PGO_MODE},GENERATE>:-fprofile-generate=${CMAKE_BINARY_DIR}/pgo>"
    "$<$<STREQUAL:${DNC_PGO_MODE},USE>:-fprofile-use=${CMAKE_BINARY_DIR}/pgo>"
    "$<$<BOOL:${DNC_ENABLE_COVERAGE}>:--coverage>")

function(dnc_configure_compiler target)
    target_compile_options(${target} PRIVATE
        "$<$<COMPILE_LANGUAGE:C,CXX>:${dnc_arch_flags}>"
        "$<$<COMPILE_LANGUAGE:CXX>:$<$<CXX_COMPILER_ID:GNU>:-freflection>;$<$<CXX_COMPILER_ID:Clang>:-freflection-latest;-fconstexpr-steps=16777216>;-fno-exceptions>"
        "$<$<AND:$<CONFIG:Debug>,$<COMPILE_LANGUAGE:CXX>>:-D_GLIBCXX_ASSERTIONS>"
        "$<$<AND:$<CONFIG:Debug>,$<COMPILE_LANGUAGE:C,CXX>>:-Og>"
        "$<$<COMPILE_LANGUAGE:C,CXX>:-ffunction-sections;-fdata-sections;-ffp-contract=off;${dnc_profile}>")
endfunction()

add_library(dnc_checks INTERFACE)
target_compile_options(dnc_checks INTERFACE
    "$<$<AND:$<COMPILE_LANGUAGE:CXX>,$<CXX_COMPILER_ID:Clang>>:-fconstexpr-steps=16777216>"
    "$<$<COMPILE_LANGUAGE:C,CXX>:-Wall;-Wextra;-Wshadow;-Wconversion;-Werror>"
    "$<$<AND:$<COMPILE_LANGUAGE:C,CXX>,$<CXX_COMPILER_ID:GNU>,$<BOOL:${DNC_ENABLE_ANALYZER}>>:-fanalyzer>"
    "$<$<AND:$<COMPILE_LANGUAGE:C,CXX>,$<BOOL:${DNC_ENABLE_UBSAN}>>:-fsanitize=undefined;-fsanitize-undefined-trap-on-error;-fstack-protector-strong>")

set(dnc_lto "$<AND:$<BOOL:${DNC_ENABLE_LTO}>,$<CONFIG:Release,RelWithDebInfo>>")
function(dnc_enable_fat_lto target)
    dnc_configure_compiler(${target})
    set_target_properties(${target} PROPERTIES INTERPROCEDURAL_OPTIMIZATION_RELEASE "${DNC_ENABLE_LTO}"
        INTERPROCEDURAL_OPTIMIZATION_RELWITHDEBINFO "${DNC_ENABLE_LTO}")
    target_compile_options(${target} PRIVATE "$<$<AND:$<CXX_COMPILER_ID:GNU>,${dnc_lto},$<COMPILE_LANGUAGE:C,CXX>>:-ffat-lto-objects>")
endfunction()

function(dnc_configure_executable_lto target pool enable)
    dnc_configure_compiler(${target})
    set_target_properties(${target} PROPERTIES JOB_POOL_LINK ${pool})
    set(mode "$<IF:${enable},${dnc_lto_flag},-fno-lto>")
    target_compile_options(${target} PRIVATE "$<$<COMPILE_LANGUAGE:C,CXX>:${mode}>")
    target_link_options(${target} PRIVATE "${mode}" ${dnc_profile} -Wl,--gc-sections "$<$<CONFIG:Release>:-s>")
endfunction()
