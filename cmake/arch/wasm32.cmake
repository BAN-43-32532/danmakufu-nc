set(dnc_arch_flags -ffp-contract=off)
function(dnc_configure_simd target)
    # Keep all module consumers compatible with the baseline std PCM.
    foreach(codec IN ITEMS deflate stb)
        target_compile_options(${codec} PRIVATE -msimd128)
    endforeach()
    target_sources(${target} PRIVATE engine/simd/scalar_logic.cpp engine/simd/scalar_media.cpp)
endfunction()
