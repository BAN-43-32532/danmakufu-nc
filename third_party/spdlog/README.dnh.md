# spdlog 1.17.0

Source [gabime/spdlog v1.17.0](https://github.com/gabime/spdlog/releases/tag/v1.17.0).
The build uses the compiled async and core sources, the standard library format
backend and the upstream MIT license. Bundled fmt is omitted.

Local change in `include/spdlog/details/fmt_helper.h` uses the existing decimal
integer writer for the out-of-range branch of `pad2`. Negative integers and
values above 99 already have at least two characters. This lets GCC discard
the format parser for this fixed-width field.
