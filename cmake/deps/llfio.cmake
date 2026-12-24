dnc_dependency(quickcpplib ned14/quickcpplib 11190d4ee2d8c1f13fe4a60cfbfb9350e121b4ec
    DOWNLOAD_ONLY YES
    GIT_SUBMODULES include/quickcpplib/span-lite GIT_SUBMODULES_RECURSE FALSE)
dnc_checkout("${quickcpplib_SOURCE_DIR}/include/quickcpplib/span-lite" dbb484f6c2060b41afa55653dec99b228013a813)

dnc_dependency(outcome ned14/outcome 3449c008e53393da9bf7ac58987aa1e6cfb21a57
    DOWNLOAD_ONLY YES
    GIT_SUBMODULES include/outcome/experimental/status-code include/outcome/experimental/wg14_result GIT_SUBMODULES_RECURSE FALSE)
dnc_checkout("${outcome_SOURCE_DIR}/include/outcome/experimental/status-code" 514f9e835224f61cc9588c5e5331d42c99f5fc5d)
dnc_checkout("${outcome_SOURCE_DIR}/include/outcome/experimental/wg14_result" db8deab91db7af3653f3712134449a89d6a60461)

dnc_dependency(llfio ned14/llfio 61a9728319027eca931bc323ab446966f9a08140
    DOWNLOAD_ONLY YES
    GIT_SUBMODULES include/llfio/ntkernel-error-category include/llfio/wg14_signals GIT_SUBMODULES_RECURSE FALSE)
dnc_checkout("${llfio_SOURCE_DIR}/include/llfio/ntkernel-error-category" bb4cc52da2a2f9db176de188a9d44ec254b7dc5c)
dnc_checkout("${llfio_SOURCE_DIR}/include/llfio/wg14_signals" 72106c578aec2298131cbefb4ac4a29292a765ef)

set(ntkernel "${llfio_SOURCE_DIR}/include/llfio/ntkernel-error-category")
set(io_headers
    "${llfio_SOURCE_DIR}/include/llfio/llfio.hpp"
    "${llfio_SOURCE_DIR}/include/llfio/wg14_signals/include/wg14_signals/thrd_signal_handle.h"
    "${outcome_SOURCE_DIR}/include/outcome/outcome.hpp"
    "${outcome_SOURCE_DIR}/include/outcome/experimental/status-code/include/status-code/status_code.hpp"
    "${outcome_SOURCE_DIR}/include/outcome/experimental/wg14_result/include/wg14_result/result.h"
    "${quickcpplib_SOURCE_DIR}/include/quickcpplib/config.hpp"
    "${quickcpplib_SOURCE_DIR}/include/quickcpplib/span-lite/include/nonstd/span.hpp")
if(WIN32)
    list(APPEND io_headers "${ntkernel}/include/ntkernel-error-category/ntkernel_category.hpp"
        "${ntkernel}/src/ntkernel_category.cpp")
endif()
foreach(file IN LISTS io_headers)
    if(NOT EXISTS "${file}")
        message(FATAL_ERROR "Incomplete LLFIO checkout, missing ${file}. Check the CPM submodule whitelist.")
    endif()
endforeach()
add_library(llfio STATIC "${llfio_SOURCE_DIR}/src/llfio.cpp")
target_include_directories(llfio SYSTEM PUBLIC "${llfio_SOURCE_DIR}/include"
    "${quickcpplib_SOURCE_DIR}/include" "${outcome_SOURCE_DIR}/include")
target_compile_definitions(llfio PRIVATE LLFIO_SOURCE=1 INTERFACE LLFIO_HEADERS_ONLY=0
    PUBLIC LLFIO_STATIC_LINK=1 LLFIO_EXCLUDE_MAPPED_FILE_HANDLE=1 LLFIO_LOGGING_LEVEL=0)
set_property(TARGET llfio PROPERTY CXX_SCAN_FOR_MODULES OFF)
if(WIN32)
    target_sources(llfio PRIVATE "${ntkernel}/src/ntkernel_category.cpp")
    target_include_directories(llfio SYSTEM PUBLIC "${ntkernel}/include")
    target_compile_definitions(llfio PUBLIC NTKERNEL_ERROR_CATEGORY_STATIC=1 NTKERNEL_ERROR_CATEGORY_INLINE=0)
    target_link_libraries(llfio PRIVATE dnc_platform_defs ${dnc_llfio_libraries})
endif()
