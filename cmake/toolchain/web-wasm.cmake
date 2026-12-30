set(EMSCRIPTEN_SYSTEM_PROCESSOR wasm32)
include("$ENV{EMSCRIPTEN}/cmake/Modules/Platform/Emscripten.cmake")
set(CMAKE_CXX_FLAGS_INIT "-freflection-latest")
set(modules "$ENV{CLANG_P2996_WASM_MODULES}")
set(CMAKE_CXX_STDLIB_MODULES_JSON "${CMAKE_BINARY_DIR}/libc++.modules.json")
file(CONFIGURE OUTPUT "${CMAKE_CXX_STDLIB_MODULES_JSON}" CONTENT [=[
{
  "version": 1, "revision": 1,
  "modules": [{
    "logical-name": "std",
    "source-path": "@modules@/std.cppm",
    "is-std-library": true,
    "local-arguments": {"system-include-directories": ["@modules@"]}
  }]
}
]=] @ONLY)
