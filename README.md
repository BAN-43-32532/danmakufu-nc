<div align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="asset/readme/header-dark.svg">
    <source media="(prefers-color-scheme: light)" srcset="asset/readme/header-light.svg">
    <img alt="dnc" src="asset/readme/header-light.svg" height="72">
  </picture>
  <p><strong>Danmakufu: New Classic</strong> / 弹幕风新典 / 弾幕風新典</p>
  <p>
    <a href="https://github.com/BAN-43-32532/danmakufu-nc/releases/latest"><img alt="Release" src="https://img.shields.io/github/v/release/BAN-43-32532/danmakufu-nc?style=flat-square&color=0969da"></a>
    <a href="LICENSE"><img alt="License: MIT" src="https://img.shields.io/badge/license-MIT-1a7f37?style=flat-square"></a>
    <img alt="C++26" src="https://img.shields.io/badge/C%2B%2B-26-57606a?style=flat-square">
    <img alt="Platforms" src="https://img.shields.io/badge/platform-Windows%20%7C%20Linux%20%7C%20Web-6e40c9?style=flat-square">
  </p>
  <p>
    <a href="#quick-start">Quick Start</a> |
    <a href="#features">Features</a> |
    <a href="#web-edition">Web Edition</a> |
    <a href="#build-from-source">Build</a> |
    <a href="#documentation">Documentation</a> |
    <a href="#contribution">Contribution</a>
  </p>
</div>

<hr>

## Quick Start

Download from [lenen.vip/dnc](https://lenen.vip/dnc/) or [GitHub Releases](https://github.com/BAN-43-32532/danmakufu-nc/releases/latest). Extract `dnc` and `dnc_config` into the game folder containing `th_dnh.def`. Run `dnc_config` to configure settings, then launch `dnc`. Or open the [Web Edition](https://lenen.vip/dnc/web/) directly in your browser.

从 [lenen.vip/dnc](https://lenen.vip/dnc/) 或 [GitHub Releases](https://github.com/BAN-43-32532/danmakufu-nc/releases/latest) 下载。将 `dnc` 和 `dnc_config` 解压到含 `th_dnh.def` 的游戏目录。运行 `dnc_config` 设置后启动 `dnc`。也可直接在浏览器中打开[网页版](https://lenen.vip/dnc/web/)。

[lenen.vip/dnc](https://lenen.vip/dnc/) または [GitHub Releases](https://github.com/BAN-43-32532/danmakufu-nc/releases/latest) からダウンロードします。`dnc` と `dnc_config` を `th_dnh.def` のあるゲームフォルダに展開します。`dnc_config` で設定を行ってから `dnc` を起動します。ブラウザで [Web 版](https://lenen.vip/dnc/web/) を直接開くこともできます。

## Features

- **Broad compatibility and replay fidelity**: Automatically detects and runs Touhou Danmakufu `ph3`, `Woo`, `ph3sx` and `ph3sx-zlabel` games with automatic script encoding (`Shift-JIS`, `GBK`, `UTF-8`) and deterministic replay compatibility.
- **Cross-platform 64-bit runtime**: Runs on Windows, Linux and the Web with Direct3D 12, Direct3D 11, Vulkan, OpenGL and WebGL 2 graphics support, including custom HLSL shaders.
- **High-DPI display quality and HDR**: Native-resolution text rendering, scaling presets (Balanced, Crisp, HD Smooth, Pixel Art, Classic), optional CAS sharpening and FXAA, plus HDR output with a built-in brightness calibration wizard.
- **Smooth high-refresh and low-latency controls**: High-refresh-rate smooth rendering without added input delay, late input sampling, sub-frame tap preservation, SOCD handling, game speed adjustment, and fast-forward / pause-on-blur options.
- **Faster loading and higher headroom**: Native 64-bit performance with faster script loading, disk caching, and higher memory headroom for large scripts and assets.
- **Extended asset formats**: Supports `DDS`, `WebP`, `FLAC`, `Opus` and `glTF 2.0` alongside traditional Danmakufu formats.
- **Companion tools**: Includes a multilingual GUI configurator (`dnc config` in English, Simplified Chinese and Japanese with light/dark themes), archive tool (`dnc archiver`), and built-in automatic updates.

## Web Edition

A pure-canvas WebAssembly + WebGL 2 build runs directly at [lenen.vip/dnc/web/](https://lenen.vip/dnc/web/). Open the page, pick a local game directory containing `th_dnh.def`, and `dnc` fills the viewport with aspect-ratio scaling and browser fullscreen (<kbd>F11</kbd>). Game files stay local and are never uploaded.

To self-host the offline archive (`dnc_vX.Y.Z_web.zip`), serve `dnc.html`, `dnc.js` and `dnc.wasm` over HTTP/HTTPS (for example `python -m http.server`); browsers block loading `.wasm` directly from `file://`.

## Build from Source

Common requirements: **CMake 4.5+**, **Ninja**, **Git** and **Python 3**.

<details>
<summary><strong>Windows x64 (WinLibs GCC 16.2)</strong></summary>

Set `DNC_WINLIBS_BIN` to your WinLibs `bin` directory and ensure CMake 4.5+ precedes any older `cmake.exe` on `PATH`.

```powershell
git clone https://github.com/BAN-43-32532/danmakufu-nc.git
cd danmakufu-nc
cmake --preset release
cmake --build --preset release-tests
ctest --preset release -j 8 --output-on-failure
```

Use `cmake --build --preset release` to build only `dnc.exe`, `dnc_config.exe` and `dnc_archiver.exe` under `build/bin/`.

</details>

<details>
<summary><strong>Linux x64 (GCC 16.2 / Clang P2996)</strong></summary>

Set `DNC_GCC_ROOT` to your GCC 16.2 installation for the `linux-gcc` preset (release binaries link `libstdc++` and `libgcc` statically).

```bash
cmake --preset linux-gcc
cmake --build --preset linux-gcc
ctest --test-dir ~/dnc-build-linux-gcc --output-on-failure
```

</details>

<details>
<summary><strong>WebAssembly (Emscripten + Clang P2996)</strong></summary>

Requires Emscripten and a Clang P2996 toolchain with standard library modules (`EMSCRIPTEN` and `CLANG_P2996_WASM_MODULES` set).

```bash
cmake --preset web-wasm
cmake --build --preset web-wasm
ctest --test-dir ~/dnc-build-wasm --output-on-failure
```

</details>

<details>
<summary><strong>Dependencies and Offline Builds</strong></summary>

Dependencies are pinned by commit in [`cmake/dep`](cmake/dep) and fetched via CPM.cmake v0.43.2 into `.cpm-cache/` (or `CPM_SOURCE_CACHE`). Keep the cache directory and pass `-DCPM_OFFLINE=ON` to rebuild offline. Local adapters and overlays live under [`third_party`](third_party).

</details>

## Documentation

- Third-party licenses, modifications and relinking notices: [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md)
- Multilingual user guides (`doc/`) and the Technical Report are planned for upcoming updates.

## Contribution

This is a personal project authored and maintained by `BAN_43_32532`.

- Built for compatibility with Touhou Danmakufu `ph3` by mkm and its community lineages (`Woo`, `ph3sx` and `ph3sx-zlabel`).
- Thanks to community testers and script authors whose feedback helped uncover compatibility and rendering edge cases.
- Third-party libraries and licenses are credited in [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).

## License

`dnc` is licensed under the [MIT License](LICENSE) (`Copyright (c) 2026 BAN_43_32532`).

Third-party components retain their own licenses. All targets link `vkd3d-shader 1.19` (`LGPL-2.1-or-later`); see [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) for source and relinking details.
