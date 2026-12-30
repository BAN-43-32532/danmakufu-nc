# Clang PCMs require identical target features across all importing units.
set(dnc_deflate_cpu x86/cpu_features.c)
set(dnc_arch_flags -m64 -march=x86-64 -mno-fma)
function(dnc_configure_simd target)
    target_sources(${target} PRIVATE engine/simd/scalar_logic.cpp engine/simd/scalar_media.cpp)
    set_source_files_properties(engine/simd/dispatch.cpp PROPERTIES COMPILE_DEFINITIONS DNC_SCALAR_ONLY)
endfunction()
