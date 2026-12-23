export module dnc.engine.platform.config_text;
import std;

export namespace engine::config_text {
using Text = std::array<std::wstring_view, 3>;
inline constexpr std::string_view languages[]{"en", "zh-CN", "ja"};
inline constexpr std::string_view encodings[]{"auto", "cp932", "cp936"};

constexpr auto index(auto const& keys, std::string_view value) noexcept -> int {
  auto it = std::ranges::find(keys, value);
  return it == std::end(keys) ? 0 : static_cast<int>(it - keys);
}

inline constexpr Text title{L"Danmakufu: New Classic Config", L"弹幕风：新典 设置", L"Danmakufu: New Classic 設定"};
inline constexpr Text tabs[]{
  {  L"Device", L"设备",       L"デバイス"},
  {L"Graphics", L"图形", L"グラフィックス"},
  {     L"Key", L"按键",       L"キー設定"},
  {  L"Option", L"选项",     L"オプション"}
};
inline constexpr Text main[]{
  {L"Start Game", L"开始游戏", L"ゲーム開始"},
  {        L"OK",     L"确定",       L"決定"},
  {    L"Cancel",     L"取消", L"キャンセル"},
  {  L"Language",     L"语言",       L"言語"}
};
inline constexpr Text device[]{
  {L"Window Style", L"显示模式",         L"画面モード"},
  {  L"Fullscreen",     L"全屏",     L"フルスクリーン"},
  {      L"Window",     L"窗口",         L"ウィンドウ"},
  { L"Window Size", L"窗口大小",   L"ウィンドウサイズ"},
  {L"Refresh Rate",   L"刷新率", L"リフレッシュレート"},
  {    L"Flexible",     L"可变",               L"可変"},
  {       L"Audio",     L"音频",         L"オーディオ"},
  {        L"Mute",     L"静音",           L"ミュート"}
};
inline constexpr Text automatic{L"Auto", L"自动", L"自動"};
inline constexpr Text graphics[]{
  {        L"Backend && Device", L"渲染后端与设备", L"描画方式とデバイス"},
  automatic,
  {                    L"VSync",       L"垂直同步",           L"垂直同期"},
  {                L"GPU Boost",       L"GPU 加速",       L"GPU ブースト"},
  {L"Visual Quality && Scaling",     L"画质与缩放",     L"画質と拡大縮小"},
  {                   L"Preset",       L"画质预设",     L"画質プリセット"},
  {          L"Sprite Sampling",       L"贴图采样",     L"スプライト補間"},
  {           L"Scaling Filter",       L"画面缩放", L"拡大縮小フィルター"},
  {              L"CAS Sharpen",       L"CAS 锐化",         L"CAS 鮮鋭化"}
};
inline constexpr Text gpu[]{
  automatic,
  {L"High performance",   L"高性能",   L"高性能"},
  {      L"Integrated", L"集成显卡", L"内蔵 GPU"}
};
inline constexpr Text presets[]{
  { L"Balanced",     L"平衡",       L"バランス"},
  {    L"Crisp", L"清晰锐利",       L"くっきり"},
  {L"HD Smooth", L"高清平滑", L"高精細スムーズ"},
  {L"Pixel Art", L"像素风格",       L"ドット絵"},
  {  L"Classic", L"原版兼容",     L"クラシック"},
  {   L"Custom",   L"自定义",       L"カスタム"}
};
inline constexpr Text sampling[]{
  {L"Linear",   L"线性",     L"線形"},
  { L"Sharp",   L"锐利", L"シャープ"},
  { L"Point", L"最近邻",   L"最近傍"}
};
inline constexpr Text filters[]{
  {      L"Sharp Bilinear",        L"锐利双线性",       L"シャープバイリニア"},
  {     L"Integer Nearest",      L"整数倍最近邻",             L"整数倍最近傍"},
  {L"Edge-Adaptive (EASU)", L"边缘自适应 (EASU)",      L"エッジ適応型 (EASU)"},
  {     L"Bicubic Lanczos",    L"双三次 Lanczos", L"バイキュービック Lanczos"},
  {     L"Compat Bilinear",        L"兼容双线性",           L"互換バイリニア"}
};
inline constexpr Text columns[]{
  {  L"Action", L"操作",       L"操作"},
  {L"Keyboard", L"键盘", L"キーボード"},
  { L"Gamepad", L"手柄",     L"パッド"}
};
inline constexpr Text actions[]{
  {     L"Left",       L"左",         L"左"},
  {    L"Right",       L"右",         L"右"},
  {       L"Up",       L"上",         L"上"},
  {     L"Down",       L"下",         L"下"},
  {  L"Confirm",     L"确认",       L"決定"},
  {   L"Cancel",     L"取消", L"キャンセル"},
  {     L"Shot",     L"射击",   L"ショット"},
  {    L"Spell",     L"符卡",     L"スペル"},
  {L"Slow Move", L"低速移动",   L"低速移動"},
  {   L"User 1", L"自定义 1", L"ユーザー 1"},
  {   L"User 2", L"自定义 2", L"ユーザー 2"},
  {    L"Pause",     L"暂停",     L"ポーズ"}
};
inline constexpr Text no_pad{L"(none)", L"（无）", L"（なし）"};
inline constexpr Text options[]{
  {             L"Show Log Window",       L"显示日志窗口",            L"ログウィンドウを表示"},
  {               L"Save Log File",       L"保存日志文件",              L"ログファイルを保存"},
  {           L"Hide Mouse Cursor",       L"隐藏鼠标指针",            L"マウスカーソルを隠す"},
  {L"Check for updates on startup",     L"启动时检查更新",              L"起動時に更新を確認"},
  {  L"Disable IME in Game Window", L"屏蔽游戏窗口输入法", L"ゲームウィンドウで IME を無効化"}
};
inline constexpr Text maintenance[]{
  {                                                                                L"Script Encoding",                                                                                       L"脚本编码",                                                                           L"スクリプト文字コード"},
  {                                                                              L"Cache Maintenance",                                                                                       L"缓存管理",                                                                                 L"キャッシュ管理"},
  {                                                                               L"Precompile Cache",                                                                                     L"预编译缓存",                                                                                 L"事前コンパイル"},
  {                                                                                    L"Clear Cache",                                                                                       L"清除缓存",                                                                                 L"キャッシュ削除"},
  {L"Downloads: <a href=\"https://lenen.vip/dnc\">lenen.vip/dnc</a>  |  "
L"<a href=\"https://github.com/BAN-43-32532/danmakufu-nc/releases/latest\">GitHub Releases</a>", L"下载：<a href=\"https://lenen.vip/dnc\">lenen.vip/dnc</a>  |  "
 L"<a href=\"https://github.com/BAN-43-32532/danmakufu-nc/releases/latest\">GitHub Releases</a>", L"ダウンロード：<a href=\"https://lenen.vip/dnc\">lenen.vip/dnc</a>  |  "
 L"<a href=\"https://github.com/BAN-43-32532/danmakufu-nc/releases/latest\">GitHub Releases</a>"       }
};
inline constexpr Text pages[]{
  automatic,
  {L"Shift-JIS (CP932)", L"Shift-JIS (CP932)", L"Shift-JIS (CP932)"},
  {      L"GBK (CP936)",       L"GBK (CP936)",       L"GBK (CP936)"}
};

struct CacheResult {
  bool                        success{};
  std::array<std::wstring, 3> status;

  static auto message(Text const& values) -> CacheResult {
    return {
      false, {std::wstring(values[0]), std::wstring(values[1]), std::wstring(values[2])}
    };
  }

  static auto cleared(unsigned files, unsigned long long bytes, unsigned failures) -> CacheResult {
    return {
      !failures,
      {L"Removed "
         + std::to_wstring(files)
         + L" files, freed "
         + std::to_wstring(bytes)
         + L" bytes, "
         + std::to_wstring(failures)
         + L" failed.",
                L"清除 "
         + std::to_wstring(files)
         + L" 个缓存文件，释放 "
         + std::to_wstring(bytes)
         + L" 字节，失败 "
         + std::to_wstring(failures),
                L""
         + std::to_wstring(files)
         + L" ファイルを削除、"
         + std::to_wstring(bytes)
         + L" バイト解放、失敗 "
         + std::to_wstring(failures)
         + L" 件"}
    };
  }

  static auto compiled(bool ok, auto const& s, std::wstring_view first) -> CacheResult {
    auto const images = s.compiled + s.loaded;
    auto       result = message(
      ok ? Text{L"Precompile complete", L"预编译完成", L"事前コンパイル完了"}
         : Text{L"Precompile partially failed", L"预编译部分失败", L"事前コンパイルが一部失敗"}
    );
    result.success     = ok;
    auto& [en, zh, ja] = result.status;
    if (ok && s.warnings) {
      en += L" (warnings: " + std::to_wstring(s.warnings) + L")";
      zh += L"（含 " + std::to_wstring(s.warnings) + L" 条告警）";
      ja += L"（警告 " + std::to_wstring(s.warnings) + L" 件）";
    }
    en += L"  Scripts "
        + std::to_wstring(s.scripts)
        + L"  Shaders "
        + std::to_wstring(s.shaders)
        + L"  Native images "
        + std::to_wstring(images);
    zh += L"  脚本 "
        + std::to_wstring(s.scripts)
        + L"  着色器 "
        + std::to_wstring(s.shaders)
        + L"  原生映像 "
        + std::to_wstring(images);
    ja += L"  スクリプト "
        + std::to_wstring(s.scripts)
        + L"  シェーダー "
        + std::to_wstring(s.shaders)
        + L"  ネイティブイメージ "
        + std::to_wstring(images);
    if (ok) {
      en += L"  Skipped fragments " + std::to_wstring(s.fragments);
      zh += L"  跳过片段 " + std::to_wstring(s.fragments);
      ja += L"  スキップした断片 " + std::to_wstring(s.fragments);
    } else {
      en += L"  Failures " + std::to_wstring(s.errors);
      zh += L"  失败 " + std::to_wstring(s.errors);
      ja += L"  失敗 " + std::to_wstring(s.errors);
      if (!first.empty()) {
        en.append(L"  First: ").append(first);
        zh.append(L"  首项：").append(first);
        ja.append(L"  最初のエラー：").append(first);
      } else if (!s.scripts && !s.shaders) {
        en += L"  No compilable scripts or shaders found.";
        zh += L"  未找到可编译的脚本或着色器";
        ja += L"  コンパイル可能なスクリプトやシェーダーがありません";
      }
    }
    return result;
  }
};
}  // namespace engine::config_text
