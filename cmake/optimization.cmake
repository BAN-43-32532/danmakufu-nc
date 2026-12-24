foreach(lang IN ITEMS C CXX)
    set(CMAKE_${lang}_FLAGS_RELEASE "-O3 -DNDEBUG")
    set(CMAKE_${lang}_FLAGS_RELWITHDEBINFO "-O2 -g -DNDEBUG")
    set(CMAKE_${lang}_FLAGS_DEBUG "-Og -g")
    set(CMAKE_${lang}_FLAGS_MINSIZEREL "-O3 -DNDEBUG")
    foreach(config IN ITEMS RELEASE RELWITHDEBINFO DEBUG MINSIZEREL)
        set(flag CMAKE_${lang}_FLAGS_${config})
        set(${flag} "${${flag}}" CACHE STRING "DNC ${lang} flags for ${config}" FORCE)
    endforeach()
endforeach()
add_compile_options("$<$<AND:$<CONFIG:Debug>,$<COMPILE_LANGUAGE:CXX>>:-D_GLIBCXX_ASSERTIONS>")
set(dnc_profile
    "$<$<STREQUAL:${DNC_PGO_MODE},GENERATE>:-fprofile-generate=${CMAKE_BINARY_DIR}/pgo>"
    "$<$<STREQUAL:${DNC_PGO_MODE},USE>:-fprofile-use=${CMAKE_BINARY_DIR}/pgo>"
    "$<$<BOOL:${DNC_ENABLE_COVERAGE}>:--coverage>")
add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:-freflection;-fno-exceptions>"
    "$<$<COMPILE_LANGUAGE:C,CXX>:-ffunction-sections;-fdata-sections;-ffp-contract=off;${dnc_profile}>")
add_link_options(${dnc_profile} -Wl,--gc-sections "$<$<CONFIG:Release>:-s>")

add_library(dnc_checks INTERFACE)
target_compile_options(dnc_checks INTERFACE
    "$<$<COMPILE_LANGUAGE:C,CXX>:-Wall;-Wextra;-Wshadow;-Wconversion>"
    "$<$<AND:$<COMPILE_LANGUAGE:C,CXX>,$<BOOL:${DNC_ENABLE_ANALYZER}>>:-fanalyzer>"
    "$<$<AND:$<COMPILE_LANGUAGE:C,CXX>,$<BOOL:${DNC_ENABLE_UBSAN}>>:-fsanitize=undefined;-fsanitize-undefined-trap-on-error;-fstack-protector-strong>")

set(dnc_lto "$<AND:$<BOOL:${DNC_ENABLE_LTO}>,$<CONFIG:Release,RelWithDebInfo>>")
function(dnc_enable_fat_lto target)
    set_target_properties(${target} PROPERTIES INTERPROCEDURAL_OPTIMIZATION_RELEASE "${DNC_ENABLE_LTO}"
        INTERPROCEDURAL_OPTIMIZATION_RELWITHDEBINFO "${DNC_ENABLE_LTO}")
    target_compile_options(${target} PRIVATE "$<$<AND:${dnc_lto},$<COMPILE_LANGUAGE:C,CXX>>:-ffat-lto-objects>")
endfunction()

function(dnc_configure_executable_lto target is_test)
    set(enable "${dnc_lto}")
    if(is_test)
        set_target_properties(${target} PROPERTIES JOB_POOL_LINK dnc_link_test)
        target_link_libraries(${target} PRIVATE ${dnc_test_runtime})
        set(enable "$<AND:${dnc_lto},$<BOOL:${DNC_TEST_LTO}>>")
    else()
        set_target_properties(${target} PROPERTIES JOB_POOL_LINK dnc_link_lto)
    endif()
    set(mode "$<IF:${enable},-flto=${DNC_LTO_JOBS},-fno-lto>")
    target_compile_options(${target} PRIVATE "$<$<COMPILE_LANGUAGE:C,CXX>:${mode}>")
    target_link_options(${target} PRIVATE "${mode}")
endfunction()
