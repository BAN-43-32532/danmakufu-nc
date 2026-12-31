# Third-Party Notices

This document lists the third-party libraries and components used by **Danmakufu: New Classic (`dnc`)**, their pinned upstream sources, licenses, and local modifications. Full upstream license texts are preserved in each dependency source checkout (listed in `build/dependency-paths.txt` after configure) and under `third_party/`.

## Summary

| Component | Upstream Repository / Revision | License | Notes |
| --- | --- | --- | --- |
| SDL3 | `libsdl-org/SDL` @ `4efb4a0d95e8187a77f2574d197e6843e483c5bf` | Zlib | Web build applies a local build-tree wrapper for `SDL_emscriptenmouse.c` shutdown listener cleanup. |
| xsimd | `xtensor-stack/xsimd` @ `e88a72831858123924f7118f345dfe5d70d95991` | BSD-3-Clause | SIMD abstraction layer. |
| libdeflate | `ebiggers/libdeflate` @ `d168ceba9e89e6db03f463dfb0b05e1cf5dd2cf3` | MIT | DEFLATE/CRC32 codec. |
| libogg | `xiph/ogg` @ `be05b13e98b048f0b5a0f5fa8ce514d56db5f822` | BSD-3-Clause | Ogg container support. |
| libvorbis | `xiph/vorbis` @ `0657aee69dec8508a0011f47f3b69d7538e9d262` | BSD-3-Clause | Vorbis audio decoder. |
| dr_libs | `mackron/dr_libs` @ `aec2dd20667f54acfdb66031217df6d240f56c52` | Unlicense OR MIT-0 | `dr_mp3.h` and `dr_flac.h` decoders. |
| libopus | `xiph/opus` @ `22244de5a79bd1d6d623c32e72bf1954b56235be` | BSD-3-Clause | Opus audio decoder. |
| opusfile | `xiph/opusfile` @ `a55c164e9891a9326188b7d4d216ec9a88373739` | BSD-3-Clause | Ogg Opus stream reader. |
| libwebp | `webmproject/libwebp` @ `4fa21912338357f89e4fd51cf2368325b59e9bd9` | BSD-3-Clause | WebP image decoder (`webpdecoder`). |
| cgltf | `jkuhlmann/cgltf` @ `360db1a95480fe102ae9c69b27c5d101167ff5ba` | MIT | glTF 2.0 loader. |
| spdlog | `gabime/spdlog` @ `79524ddd08a4ec981b7fea76afd08ee05f83755d` | MIT | Logging backend (local overlay under `third_party/overlay/spdlog/`). |
| Dear ImGui | `ocornut/imgui` @ `1ddd7ee13d12cf2663ca175141e38398fab39711` | MIT | Configuration, archiver, and overlay UI. |
| stb | `nothings/stb` @ `21866938dc8288aec83f31bb02e655a0d3847cd7` | Unlicense OR MIT | Image decoding on POSIX/Web builds. |
| CORE-MATH | `gitlab.inria.fr/core-math/core-math` @ `97a2730c0796f8f3a5869f23d922eaf7c748ad41` | MIT | Vendored binary64 elementary functions under `third_party/core-math/`; see `third_party/core-math/README.dnc.md` for local no-FMA ports. |
| SPIRV-Headers | `KhronosGroup/SPIRV-Headers` @ `fb1379425b16e58dcbdda7be0f8604a7f5cdce78` | MIT-style (Khronos) | Unified SPIR-V grammar headers. |
| SPIRV-Cross | `KhronosGroup/SPIRV-Cross` @ `9386697ee5848b5244ebd39009568822a9d915bb` | Apache-2.0 OR MIT | Used via C ABI; local bridge adds one checked setter keeping exceptions inside its library boundary. |
| Mbed TLS | `Mbed-TLS/mbedtls` @ `82e69999f91126589a28b70dd75b69fbcabe2711` | Apache-2.0 OR GPL-2.0-or-later | TLS backend used by libcurl on desktop builds (chosen under Apache-2.0). |
| curl (libcurl) | `curl/curl` @ `e84766b621302deca6061aa5687a24e73bfaabbe` | curl (MIT-like) | Static HTTPS client on desktop builds using Mbed TLS. |
| Wine vkd3d (`vkd3d-shader 1.19`) | `gitlab.winehq.org/wine/vkd3d` @ `5c355b5963ef7a51eb152a8f1544542bf5b25610` | LGPL-2.1-or-later | Static shader compiler and common utilities. See section below for modifications and compliance obligations. |
| FreeType | System / Emscripten port | FTL OR GPL-2.0-or-later | Font rasterization on Linux and Web builds. |
| Fontconfig | System library (Linux) | MIT-style (HPND-sell-variant) | Font discovery on Linux builds. |
| GCC runtime (`libstdc++`, `libgcc`) | GCC 16.2 (Linux x64 binary releases) | GPL-3.0-or-later WITH GCC-exception-3.1 | Statically linked into Linux x64 release binaries via `-static-libstdc++ -static-libgcc`. |

## LGPL-2.1-or-later Notice (`vkd3d-shader 1.19`)

`dnc` statically links the shader compiler and common utility sources of **Wine vkd3d 1.19** (`5c355b5963ef7a51eb152a8f1544542bf5b25610`), which is licensed under the GNU Lesser General Public License, version 2.1 or later (`LGPL-2.1-or-later`).

### Local Modifications

The unmodified parser/grammar generator output is archived at `third_party/overlay/vkd3d-1.19.tar.xz` (SHA-256 `31bb408c7df1b0c688e2e7155eae5344fcf6bd6a0cde6367c98df0de633597ca`). During CMake configuration/build, two targeted source overlays are applied to the generated/build-tree copies without altering the upstream checkout:

1. `third_party/overlay/integer_power.c.in`: replaces `intrinsic_pow` for positive scalar literal integer exponents `2..128` with exponentiation by squaring so signed bases are preserved.
2. `third_party/overlay/loop_budget.c.in`: stops implicit SM 4+ loop unrolling in `hlsl_codegen.c` once the expanded IR draft reaches 512 instructions (explicit `[unroll]` and SM < 4 keep upstream behavior).

See `third_party/overlay/vkd3d.md` for reproduction instructions.

### Source & Relinking Availability

Under `LGPL-2.1-or-later`, recipients of binary distributions containing statically linked `vkd3d-shader` may obtain the corresponding source code of `vkd3d`, the applied overlays, build scripts, and instructions to rebuild or relink `dnc` with a modified `vkd3d-shader` from the project repository (`https://github.com/BAN-43-32532/danmakufu-nc`) and the pinned upstream repository (`https://gitlab.winehq.org/wine/vkd3d/-/tree/5c355b5963ef7a51eb152a8f1544542bf5b25610`).

## Fonts Used in Branding Assets

The README header SVGs under `asset/readme/` embed outlined paths derived from **Uncial Antiqua** (SIL Open Font License 1.1) combined with the project's own yin-yang emblem (`app/dnc.svg`).

## Copyright Notices (Selected)

- SDL3: Copyright (C) 1997-2026 Sam Lantinga
- curl: Copyright (c) 1996-2026 Daniel Stenberg and contributors
- Mbed TLS: Copyright The Mbed TLS Contributors
- libdeflate: Copyright 2016 Eric Biggers; Copyright 2024 Google LLC
- Dear ImGui: Copyright (c) 2014-2026 Omar Cornut
- spdlog: Copyright (c) 2016-present Gabi Melman and spdlog contributors
- cgltf: Copyright (c) 2018-2021 Johannes Kuhlmann
- libwebp: Copyright (c) 2010 Google Inc.
- libogg / libvorbis / opusfile: Copyright (c) Xiph.Org Foundation and contributors
- libopus: Copyright 2001-2023 Xiph.Org, Skype Limited, Octasic, and contributors
- xsimd: Copyright (c) 2016 Johan Mabille, Sylvain Corlay, Wolf Vollprecht, Martin Renou, QuantStack; Copyright (c) 2018 Serge Guelton
- SPIRV-Headers: Copyright (c) 2015-2024 The Khronos Group Inc.
- Wine vkd3d: Copyright 2016-2026 the vkd3d project authors
