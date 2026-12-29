string(TOLOWER "${CMAKE_CXX_COMPILER_ID}" compiler)
include("${CMAKE_CURRENT_LIST_DIR}/compiler/${compiler}.cmake")
