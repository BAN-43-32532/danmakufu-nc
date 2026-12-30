set(dnc_arch_flags -ffp-contract=off)
function(dnc_configure_simd target)
    target_sources(${target} PRIVATE engine/simd/scalar_logic.cpp engine/simd/scalar_media.cpp)
endfunction()
