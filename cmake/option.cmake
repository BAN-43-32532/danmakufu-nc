option(DNC_ENABLE_ANALYZER "Run GCC's static analyzer on engine targets" OFF)
option(DNC_ENABLE_UBSAN "Run GCC trap-mode UBSan and stack protector on engine targets" OFF)
option(DNC_ENABLE_LTO "Enable GCC link-time optimization" ON)
set(DNC_PGO_MODE OFF CACHE STRING "GCC profile-guided optimization mode")
set_property(CACHE DNC_PGO_MODE PROPERTY STRINGS OFF GENERATE USE)

option(DNC_ENABLE_COVERAGE "Build with GCC coverage instrumentation" OFF)
set(DNC_LTO_JOBS 10 CACHE STRING "Parallel LTO workers")
set(DNC_PLAYTEST_GAMES "*" CACHE STRING "Playtest directories receiving runtime binaries ('*' syncs every directory containing th_dnh.def)")
set(DNC_UPDATE_PUBLIC_KEY "981efb027b07ddb36fc80ba3913f3308f16c6ac7d409a4d15cd6c18544df98026cf49fee4f5dda133518b912a71d3fc121f9bb29f743bcfb1f9c98ad2a9616ea" CACHE STRING "ECDSA P-256 public X and Y coordinates in hex")
set(DNC_COMPILE_JOBS 14 CACHE STRING "Maximum concurrent compilation jobs")
set(DNC_LTO_LINK_JOBS 1 CACHE STRING "Maximum concurrent LTO link jobs")
set(DNC_TEST_LINK_JOBS 6 CACHE STRING "Maximum concurrent test link jobs")
option(DNC_TEST_LTO "Link Release tests and the asset audit with LTO" OFF)
set_property(GLOBAL PROPERTY JOB_POOLS dnc_compile=${DNC_COMPILE_JOBS}
    dnc_link_lto=${DNC_LTO_LINK_JOBS} dnc_link_test=${DNC_TEST_LINK_JOBS})
set(CMAKE_JOB_POOL_COMPILE dnc_compile)

# Refuse new build and test runs below the project volume reserve.
set(space_guard "${PROJECT_SOURCE_DIR}/tool/check-space.py")
add_custom_target(dnc_space_check
    COMMAND python "${space_guard}" "${PROJECT_BINARY_DIR}"
    VERBATIM)
if(NOT DNC_PGO_MODE MATCHES "^(OFF|GENERATE|USE)$")
    message(FATAL_ERROR "DNC_PGO_MODE must be OFF, GENERATE or USE")
endif()
