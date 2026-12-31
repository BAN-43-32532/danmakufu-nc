# Xiph Opus 1.6.1 with its architecture dispatch, and opusfile 0.12 without HTTP/TLS.
dnc_dependency(opus xiph/opus 22244de5a79bd1d6d623c32e72bf1954b56235be DOWNLOAD_ONLY YES)
function(dnc_opus_decoder)
    set(BUILD_TESTING OFF)
    set(BUILD_SHARED_LIBS OFF)
    foreach(feature IN ITEMS BUILD_SHARED_LIBRARY BUILD_TESTING BUILD_PROGRAMS CUSTOM_MODES
            FIXED_POINT DISABLE_INTRINSICS INSTALL_PKG_CONFIG_MODULE INSTALL_CMAKE_CONFIG_MODULE DRED OSCE
            STACK_PROTECTOR FORTIFY_SOURCE)
        set(OPUS_${feature} OFF CACHE BOOL "" FORCE)
    endforeach()
    add_subdirectory("${opus_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/vendor/opus" EXCLUDE_FROM_ALL)
    # Keep upstream per-file SIMD flags and dispatch. The pinned version shares
    # its range coder and entropy tables between CELT encoding and decoding.
    get_target_property(units opus SOURCES)
    set(silk_decoder CNG LPC_analysis_filter LPC_fit LPC_inv_pred_gain NLSF2A NLSF_decode NLSF_stabilize
        NLSF_unpack PLC bwexpander bwexpander_32 code_signs dec_API decode_core decode_frame decode_indices
        decode_parameters decode_pitch decode_pulses decoder_set_fs gain_quant init_decoder lin2log log2lin
        pitch_est_tables resampler resampler_private_AR2 resampler_private_IIR_FIR resampler_private_down_FIR
        resampler_private_up2_HQ resampler_rom shell_coder sort stereo_MS_to_LR stereo_decode_pred sum_sqr_shift
        table_LSF_cos tables_LTP tables_NLSF_CB_NB_MB tables_NLSF_CB_WB tables_gain tables_other
        tables_pitch_lag tables_pulses_per_block)
    set(opus_decoder opus opus_decoder opus_multistream opus_multistream_decoder extensions)
    list(JOIN silk_decoder "|" silk)
    list(JOIN opus_decoder "|" core)
    list(FILTER units INCLUDE REGEX "(^|/)(src/(${core})|silk/(${silk})|celt/.*)[.]c$")
    list(FILTER units EXCLUDE REGEX "/celt_encoder[.]c$")
    set_property(TARGET opus PROPERTY SOURCES "${units}")
    # Upstream dec_API.c constrains nb_subfr to 2 or 4 on every valid path;
    # GNU LTO IPA value-range analysis still warns in silk/decode_indices.c at link time.
    target_compile_options(opus PRIVATE -ffunction-sections -fdata-sections)
    set_property(SOURCE "${opus_SOURCE_DIR}/silk/decode_indices.c" TARGET_DIRECTORY opus APPEND PROPERTY
        COMPILE_OPTIONS "$<$<C_COMPILER_ID:GNU>:-fno-lto;-Wno-stringop-overflow>")
endfunction()
dnc_opus_decoder()
dnc_dependency(opusfile xiph/opusfile a55c164e9891a9326188b7d4d216ec9a88373739 DOWNLOAD_ONLY YES)
add_library(opusfile STATIC ${opusfile_SOURCE_DIR}/src/info.c ${opusfile_SOURCE_DIR}/src/internal.c
    ${opusfile_SOURCE_DIR}/src/stream.c ${opusfile_SOURCE_DIR}/src/opusfile.c)
target_include_directories(opusfile PUBLIC "${opusfile_SOURCE_DIR}/include" "${opus_SOURCE_DIR}/include")
target_compile_options(opusfile PRIVATE -ffunction-sections -fdata-sections)
target_link_libraries(opusfile PUBLIC ogg opus)
