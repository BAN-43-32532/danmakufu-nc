# Build the stream TLS client only. Keep both TLS 1.2 and 1.3, the normal
# certificate verifier, SNI and client session tickets. libcurl owns socket I/O.
set(dnc_tls_profile "${CMAKE_CURRENT_BINARY_DIR}/wrapper/mbedtls_client.h")
file(CONFIGURE OUTPUT "${dnc_tls_profile}" CONTENT [=[
#undef MBEDTLS_SSL_SRV_C
#undef MBEDTLS_SSL_PROTO_DTLS
#undef MBEDTLS_SSL_DTLS_CONNECTION_ID
#undef MBEDTLS_SSL_DTLS_CONNECTION_ID_COMPAT
#undef MBEDTLS_SSL_DTLS_ANTI_REPLAY
#undef MBEDTLS_SSL_DTLS_HELLO_VERIFY
#undef MBEDTLS_SSL_DTLS_CLIENT_PORT_REUSE
#undef MBEDTLS_SSL_CONTEXT_SERIALIZATION
#undef MBEDTLS_SSL_COOKIE_C
#undef MBEDTLS_SSL_CACHE_C
#undef MBEDTLS_SSL_TICKET_C
#undef MBEDTLS_NET_C
#undef MBEDTLS_SELF_TEST
#undef MBEDTLS_X509_CRT_WRITE_C
#undef MBEDTLS_X509_CSR_WRITE_C
]=] NEWLINE_STYLE UNIX)

# Mbed TLS 3.6 LTS. The pinned framework gitlink provides upstream generated files.
dnc_dependency(dnc_mbedtls Mbed-TLS/mbedtls 82e69999f91126589a28b70dd75b69fbcabe2711
    GIT_SUBMODULES framework OPTIONS "MBEDTLS_USER_CONFIG_FILE ${dnc_tls_profile}"
    "ENABLE_PROGRAMS OFF" "ENABLE_TESTING OFF"
    "MBEDTLS_FATAL_WARNINGS OFF" "DISABLE_PACKAGE_CONFIG_AND_INSTALL ON"
    "USE_SHARED_MBEDTLS_LIBRARY OFF" "USE_STATIC_MBEDTLS_LIBRARY ON")
foreach(target IN ITEMS mbedtls mbedx509 mbedcrypto)
    target_compile_options(${target} PRIVATE -ffunction-sections -fdata-sections -Os)
endforeach()
