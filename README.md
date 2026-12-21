# Danmakufu: New Classic (dnc)

**弹幕风：新典**

Danmakufu: New Classic is a 64-bit Windows runtime for Touhou Danmakufu ph3 and Woo scripts. It supports Direct3D 12, Direct3D 11 and Vulkan, with scaling options for high-DPI displays.

弹幕风：新典（dnc）用于在 64 位 Windows 上运行东方弹幕风 ph3 和 Woo 脚本。将 `dnc.exe` 和 `dnc_config.exe` 放到游戏目录，保留原有脚本、资源和启动文件。运行 `dnc_config.exe` 可切换简体中文、英语或日语，设置画面、按键和启动更新检查。

## Run a game

1. Download `dnc_vX.Y.Z.zip` from [lenen.vip/dnc](https://lenen.vip/dnc) or the [latest GitHub release](https://github.com/BAN-43-32532/danmakufu-nc/releases/latest) and extract `dnc.exe` and `dnc_config.exe`.
2. Put both files in the game folder alongside its scripts, assets and any existing `th_dnh.def`. Keep the original executable and back up your saves before switching runtimes.
3. Open `dnc_config.exe` to choose the graphics backend, scaling, controls, script encoding and interface language. Select **Start Game** or run `dnc.exe` directly.

## Build on Windows

Use WinLibs GCC 16.2 (x86-64, UCRT, C++26 reflection and modules), CMake 4.3 or newer, Ninja, Git and Python 3. Put the WinLibs `bin` directory first on PATH. The first configure step downloads the matching CMake module-support metadata. Upstream third-party libraries are tracked as Git submodules under `third_party/` (with local CMake glue, wrappers, and header overlays kept outside the submodules under `third_party/wrappers/` and `third_party/overlays/`; `third_party/core-math/` remains vendored because of local `-mno-fma` rounding changes).

```powershell
git clone --recurse-submodules https://github.com/BAN-43-32532/danmakufu-nc.git
cd danmakufu-nc
cmake --preset release
cmake --build --preset release --target dnc dnc_config
```

Both executables are written to `build/bin/`. To reduce peak build memory, configure with `cmake --preset release -DDNC_COMPILE_JOBS=1`.

### Native file I/O

The static LLFIO library uses the pinned quickcpplib and Outcome submodules. To populate just the required headers after a non-recursive checkout, run these commands from the repository root.

```powershell
git submodule update --init
git -C third_party/llfio submodule update --init -- include
git -C third_party/outcome submodule update --init -- include
git -C third_party/quickcpplib submodule update --init -- include
```

MinGW builds use the upstream option to exclude LLFIO mapped files. The archive reader keeps its Win32 read-only mapping. LLFIO headers are private to the static library and its bridge.

The engine uses named modules without project headers. Third-party adapters live in `third_party/wrappers/`. The xsimd adapters generate a separate module for each instruction set and kernel type. This keeps the floating-point options of gameplay and media code independent.

## License

See [LICENSE](LICENSE) for the original Everyone'sWare terms. Third-party components retain their respective licenses and notices under [third_party](third_party).
