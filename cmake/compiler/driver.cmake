set(dnc_profile
    "$<$<STREQUAL:${DNC_PGO_MODE},GENERATE>:-fprofile-generate=${CMAKE_BINARY_DIR}/pgo>"
    "$<$<STREQUAL:${DNC_PGO_MODE},USE>:-fprofile-use=${CMAKE_BINARY_DIR}/pgo>"
    "$<$<BOOL:${DNC_ENABLE_COVERAGE}>:--coverage>")

set(dnc_lto "$<AND:$<BOOL:${DNC_ENABLE_LTO}>,$<CONFIG:Release,RelWithDebInfo>>")
set(dnc_test_lto "$<AND:${dnc_lto},$<BOOL:${DNC_TEST_LTO}>>")

function(dnc_configure_compiler target)
    target_compile_options(${target} PRIVATE
        "$<$<COMPILE_LANGUAGE:C,CXX>:${dnc_arch_flags}>"
        "$<$<COMPILE_LANGUAGE:CXX>:$<$<CXX_COMPILER_ID:GNU>:-freflection>;$<$<CXX_COMPILER_ID:Clang>:-freflection-latest;-fconstexpr-steps=16777216>;-fno-exceptions>"
        "$<$<AND:$<CONFIG:Debug>,$<COMPILE_LANGUAGE:CXX>>:-D_GLIBCXX_ASSERTIONS>"
        "$<$<AND:$<CONFIG:Debug>,$<COMPILE_LANGUAGE:C,CXX>>:-Og>"
        "$<$<COMPILE_LANGUAGE:C,CXX>:-ffunction-sections;-fdata-sections;-ffp-contract=off;${dnc_profile}>")
    # Keep module producers and consumers on one compile signature. GNU fat
    # objects support both native test links and whole-program release links.
    set_target_properties(${target} PROPERTIES INTERPROCEDURAL_OPTIMIZATION_RELEASE "${DNC_ENABLE_LTO}"
        INTERPROCEDURAL_OPTIMIZATION_RELWITHDEBINFO "${DNC_ENABLE_LTO}")
    target_compile_options(${target} PRIVATE "$<$<AND:$<CXX_COMPILER_ID:GNU>,${dnc_lto},$<COMPILE_LANGUAGE:C,CXX>>:-ffat-lto-objects>")
endfunction()

add_library(dnc_checks INTERFACE)
target_compile_options(dnc_checks INTERFACE
    "$<$<AND:$<COMPILE_LANGUAGE:CXX>,$<CXX_COMPILER_ID:Clang>>:-fconstexpr-steps=16777216>"
    "$<$<COMPILE_LANGUAGE:C,CXX>:-Wall;-Wextra;-Wshadow;-Wconversion;-Werror>"
    "$<$<AND:$<COMPILE_LANGUAGE:C,CXX>,$<CXX_COMPILER_ID:GNU>,$<BOOL:${DNC_ENABLE_ANALYZER}>>:-fanalyzer>"
    "$<$<AND:$<COMPILE_LANGUAGE:C,CXX>,$<BOOL:${DNC_ENABLE_UBSAN}>>:-fsanitize=undefined;-fsanitize-undefined-trap-on-error;-fstack-protector-strong>")

function(dnc_configure_executable_lto target pool enable)
    dnc_configure_compiler(${target})
    set_target_properties(${target} PROPERTIES JOB_POOL_LINK ${pool})
    # Clang IPO emits bitcode only, so its consumers must use the same link mode.
    set(link_lto "$<IF:$<CXX_COMPILER_ID:GNU>,${enable},${dnc_lto}>")
    set(mode "$<IF:${link_lto},${dnc_lto_flag},-fno-lto>")
    target_link_options(${target} PRIVATE "${mode}" ${dnc_profile} -Wl,--gc-sections "$<$<CONFIG:Release>:-s>")
endfunction()
