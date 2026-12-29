# Danmakufu: New Classic (dnc)

**弹幕风：新典**

Danmakufu: New Classic is a 64-bit Windows runtime for Touhou Danmakufu ph3 and Woo scripts. It supports Direct3D 12, Direct3D 11 and Vulkan, with scaling options for high-DPI displays.

弹幕风：新典（dnc）用于在 64 位 Windows 上运行东方弹幕风 ph3 和 Woo 脚本。将 `dnc.exe` 和 `dnc_config.exe` 放到游戏目录，保留原有脚本、资源和启动文件。运行 `dnc_config.exe` 可切换简体中文、英语或日语，设置画面、按键和启动更新检查。

## Run a game

1. Download `dnc_vX.Y.Z.zip` from [lenen.vip/dnc](https://lenen.vip/dnc) or the [latest GitHub release](https://github.com/BAN-43-32532/danmakufu-nc/releases/latest) and extract `dnc.exe` and `dnc_config.exe`.
2. Put both files in the game folder alongside its scripts, assets and any existing `th_dnh.def`. Keep the original executable and back up your saves before switching runtimes.
3. Open `dnc_config.exe` to choose the graphics backend, scaling, controls, script encoding and interface language. Select **Start Game** or run `dnc.exe` directly.

## Build on Windows

Use WinLibs GCC 16.2 (x86-64 UCRT with C++26 reflection and standard library modules), CMake 4.5 or newer, Ninja, Git and Python 3. Set `DNC_WINLIBS_BIN` to the WinLibs `bin` directory. Check `cmake --version` if another CMake installation is on PATH.

```powershell
git clone https://github.com/BAN-43-32532/danmakufu-nc.git
cd danmakufu-nc
cmake --preset release
cmake --build --preset release-tests
ctest --preset release -j 8 --output-on-failure
```

Use `cmake --build --preset release` to build just the applications. The runtime and both tools (`dnc_config.exe` and `dnc_archiver.exe`) are written to `build/bin/`. Configure with `-DDNC_COMPILE_JOBS=1` to reduce peak memory, or `-DDNC_PLAYTEST_GAMES=` to disable local deployment.

### Dependencies and offline builds

The repository includes CPM.cmake v0.43.2 and pins each dependency by commit in [cmake/dep](cmake/dep). The first configure needs network access. Set the `CPM_SOURCE_CACHE` environment variable to share checkouts across projects. The default cache is `.cpm-cache/` beside the build tree. Keep it when removing `build/` and use `cmake --preset release -DCPM_OFFLINE=ON` to rebuild offline. Set `-DCPM_OFFLINE=OFF` to populate missing dependencies.

CPM checks out only the required nested dependencies of LLFIO, quickcpplib and Outcome. Configure verifies the revisions and required files. Local adapters, header overlays and the modified core-math routines remain under `third_party/`.

MinGW builds use the upstream option to exclude LLFIO mapped files. The archive reader keeps its Win32 read-only mapping. LLFIO headers are private to the static library and its bridge.

The engine uses named modules without project headers. Third-party adapters live in `third_party/wrapper/`. The xsimd adapters generate a separate module for each instruction set and kernel type. This keeps the floating-point options of gameplay and media code independent.

## License

See [LICENSE](LICENSE) for the original Everyone'sWare terms. Third-party components retain their respective licenses and notices in their source directories listed in `build/dependency-paths.txt` and [third_party](third_party).
