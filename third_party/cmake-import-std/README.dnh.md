Source: https://github.com/BAN-43-32532/cmake-import-std
Revision: 3543098268ee031ddcd6ce5df91294dac715be3e

The upstream file is import_std.cmake.
The script fetches Kitware's cmExperimental.cxx matching the running
CMake release. Remove the cached file in the build directory when changing
CMake versions, or supply the matching file for an offline configure.
