string(TOLOWER "${CMAKE_SYSTEM_NAME}" platform)
string(REPLACE "darwin" "macos" platform "${platform}")
string(REPLACE "emscripten" "web" platform "${platform}")
include("${CMAKE_CURRENT_LIST_DIR}/platform/${platform}.cmake")

string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" architecture)
string(REGEX REPLACE "^(amd64|x86_64|x64|i[3-6]86|x86)$" "x86" architecture "${architecture}")
set(dnc_isa_linux_x86_Clang "-scalar")
include("${CMAKE_CURRENT_LIST_DIR}/arch/${architecture}${dnc_isa_${platform}_${architecture}_${CMAKE_CXX_COMPILER_ID}}.cmake")
