# Danmakufu: New Classic

**弹幕风：新典** · **dnc**

Danmakufu: New Classic is a 64-bit Windows runtime for Touhou Danmakufu ph3 and Woo scripts. It supports Direct3D 12, Direct3D 11 and Vulkan, with scaling options for high-DPI displays.

弹幕风：新典（dnc）用于在 64 位 Windows 上运行东方弹幕风 ph3 和 Woo 脚本。将 `dnc.exe` 和 `dnc_config.exe` 放到游戏目录，保留原有脚本、资源和启动文件。运行 `dnc_config.exe` 可切换简体中文、英语或日语，设置画面、按键和启动更新检查。

## Run a game

1. Download `dnc.exe` and `dnc_config.exe` from the [latest release](https://github.com/BAN-43-32532/danmakufu-nc/releases/latest).
2. Put both files in the game folder alongside its scripts, assets and any existing `th_dnh.def`. Keep the original executable and back up your saves before switching runtimes.
3. Open `dnc_config.exe` to choose the graphics backend, scaling, controls, script encoding and interface language. Select **Start Game** or run `dnc.exe` directly.

Game scripts and assets are distributed separately. Compatibility varies by game. The configuration tool saves dnc settings in `dnc_config.dat` and shares the original runtime settings through `config.dat`.

## Updates

On startup, dnc checks [lenen.vip](https://lenen.vip/dnc/manifest.json) and GitHub Releases. It verifies the manifest with a built-in ECDSA P-256 public key and checks each download against the signed size and SHA-256 digest. You can install the update, skip a version, or decide later. If the configuration tool is missing, dnc can restore a verified copy for the same version.

Clear **Check for updates on startup** on the **Option** tab to disable checks, or pass `--no-update` for one launch. The `manifest.json` and `manifest.sig` release files are for the updater.

## Build on Windows

Use WinLibs GCC 16.2 (x86-64, UCRT, C++26 reflection and modules), CMake 4.3 or newer, Ninja, Git and Python 3. Put the WinLibs `bin` directory first on PATH. The first configure step downloads the matching CMake module-support metadata. Third-party source dependencies are included.

```powershell
git clone https://github.com/BAN-43-32532/danmakufu-nc.git
cd danmakufu-nc
cmake --preset release
cmake --build --preset release --target dnc dnc_config
```

Both executables are written to `build/bin/`. To reduce peak build memory, configure with `cmake --preset release -DDNC_COMPILE_JOBS=1`.

## License

See [LICENSE](LICENSE) for the original Everyone'sWare terms. Third-party components retain their respective licenses and notices under [third_party](third_party).
