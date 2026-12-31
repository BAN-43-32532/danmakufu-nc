# Use the exact in-tree targets instead of host TLS libraries during cross builds.
set(MBEDTLS_INCLUDE_DIR "${dnc_mbedtls_SOURCE_DIR}/include")
set(MBEDTLS_LIBRARY mbedtls)
set(MBEDX509_LIBRARY mbedx509)
set(MBEDCRYPTO_LIBRARY mbedcrypto)
set(HAVE_MBEDTLS_DES_CRYPT_ECB 0)
set(protocol_options)
foreach(feature IN ITEMS DICT FILE FTP GOPHER IMAP IPFS LDAP LDAPS MQTT POP3 RTSP SMTP TELNET TFTP WEBSOCKETS
        ALTSVC COOKIES DOH HSTS HTTP_AUTH MIME NETRC PROGRESS_METER)
    list(APPEND protocol_options "CURL_DISABLE_${feature} ON")
endforeach()
dnc_dependency(curl curl/curl e84766b621302deca6061aa5687a24e73bfaabbe
    GIT_SUBMODULES "" OPTIONS ${protocol_options}
    "BUILD_SHARED_LIBS OFF" "BUILD_STATIC_LIBS ON" "BUILD_CURL_EXE OFF" "BUILD_TESTING OFF"
    "BUILD_EXAMPLES OFF" "BUILD_LIBCURL_DOCS OFF" "BUILD_MISC_DOCS OFF" "CURL_DISABLE_INSTALL ON"
    "CURL_USE_MBEDTLS ON" "CURL_USE_OPENSSL OFF" "CURL_USE_SCHANNEL OFF"
    "CURL_USE_LIBPSL OFF" "CURL_USE_LIBSSH2 OFF" "USE_LIBIDN2 OFF" "USE_NGHTTP2 OFF"
    "CURL_ZLIB OFF" "CURL_BROTLI OFF" "CURL_ZSTD OFF")
list(APPEND dnc_vendor_modules third_party/wrapper/curl.cppm)
target_compile_options(libcurl_static PRIVATE -ffunction-sections -fdata-sections -Os)
set_property(SOURCE third_party/wrapper/curl.cppm APPEND PROPERTY COMPILE_DEFINITIONS CURL_STATICLIB)
set_property(SOURCE third_party/wrapper/curl.cppm APPEND PROPERTY INCLUDE_DIRECTORIES "${curl_SOURCE_DIR}/include")
list(APPEND dnc_engine_libraries "$<LINK_ONLY:CURL::libcurl>")
