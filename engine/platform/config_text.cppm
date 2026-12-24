export module dnc.engine.platform.config_text;
import std;

export namespace engine::config_text {
using Text = std::array<std::string_view, 3>;
inline constexpr std::string_view languages[]{"en", "zh-CN", "ja"};
inline constexpr std::string_view encodings[]{"auto", "cp932", "cp936"};

constexpr auto index(auto const& keys, std::string_view value) noexcept -> int {
  auto it = std::ranges::find(keys, value);
  return it == std::end(keys) ? 0 : static_cast<int>(it - keys);
}

inline constexpr Text title{"Danmakufu: New Classic Config", "弹幕风：新典 设置", "Danmakufu: New Classic 設定"};
inline constexpr Text tabs[]{
  {  "Device", "设备",       "デバイス"},
  {"Graphics", "图形", "グラフィックス"},
  {     "Key", "按键",       "キー設定"},
  {  "Option", "选项",     "オプション"}
};
inline constexpr Text main[]{
  {"Start Game", "开始游戏", "ゲーム開始"},
  {        "OK",     "确定",       "決定"},
  {    "Cancel",     "取消", "キャンセル"},
  {  "Language",     "语言",       "言語"}
};
inline constexpr Text device[]{
  {"Display Mode", "显示模式",       "画面モード"},
  {  "Fullscreen",     "全屏",   "フルスクリーン"},
  {      "Window",     "窗口",       "ウィンドウ"},
  { "Window Size", "窗口大小", "ウィンドウサイズ"},
  {  "Frame Rate", "帧率模式",   "フレームレート"},
  {    "Flexible",     "可变",             "可変"},
  {       "Audio",     "音频",       "オーディオ"},
  {        "Mute",     "静音",         "ミュート"}
};
inline constexpr Text automatic{"Auto", "自动", "自動"};
inline constexpr Text theme{"Theme", "主题", "テーマ"};
inline constexpr Text themes[]{
  automatic,
  {"Light", "浅色", "ライト"},
  { "Dark", "深色", "ダーク"}
};
inline constexpr std::string_view theme_values[]{"auto", "light", "dark"};
inline constexpr Text             graphics[]{
  {        "Backend & Device", "渲染后端与设备", "描画方式とデバイス"},
  {                "Renderer",       "渲染后端",         "レンダラー"},
  {                   "VSync",       "垂直同步",           "垂直同期"},
  {"Visual Quality & Scaling",     "画质与缩放",     "画質と拡大縮小"},
  {                  "Preset",       "画质预设",     "画質プリセット"},
  {         "Sprite Sampling",       "贴图采样",     "スプライト補間"},
  {          "Scaling Filter",       "画面缩放", "拡大縮小フィルター"},
  {             "CAS Sharpen",       "CAS 锐化",         "CAS 鮮鋭化"}
};
inline constexpr Text cpu_rendering{
  "Auto (GPU unavailable, using CPU rendering)",
  "自动（GPU 不可用，使用 CPU 渲染）",
  "自動（GPU が使用できないため CPU で描画）"
};
inline constexpr Text unavailable_fallback{
  "{} (unavailable, falling back to {})",
  "{}（不可用，回退为{}）",
  "{}（利用不可、{}にフォールバック）"
};
inline constexpr Text gpu[]{
  automatic,
  {"High Performance",   "高性能",   "高性能"},
  {      "Integrated", "集成显卡", "内蔵 GPU"}
};
inline constexpr Text presets[]{
  { "Balanced",     "平衡",       "バランス"},
  {    "Crisp", "清晰锐利",       "くっきり"},
  {"HD Smooth", "高清平滑", "高精細スムーズ"},
  {"Pixel Art", "像素风格",       "ドット絵"},
  {  "Classic", "原版兼容",     "クラシック"},
  {   "Custom",   "自定义",       "カスタム"}
};
inline constexpr Text hdr_title{"HDR Brightness", "HDR 亮度设置", "HDR の明るさ"};
inline constexpr Text hdr_style{"HDR Style", "HDR 风格", "HDR スタイル"};
inline constexpr Text hdr_modes[]{
  {"Off", "关闭", "オフ"},
  automatic,
  { "On", "开启", "オン"}
};
inline constexpr Text hdr_styles[]{
  {   "Reference", "标准还原",       "リファレンス"},
  {"Danmaku Glow", "弹幕辉光",         "弾幕グロー"},
  {"Vivid Arcade", "绚丽街机", "鮮やかなアーケード"},
  { "Soft Cinema", "柔和护眼",       "ソフトシネマ"}
};
inline constexpr Text light_labels[]{
  {"Game Brightness", "游戏画面亮度", "ゲーム画面の明るさ"},
  { "Max Brightness",     "最大亮度",           "最大輝度"},
  {"Highlight Boost", "弹幕发光强度",     "ハイライト強度"},
  {     "Saturation",   "色彩鲜艳度",               "彩度"},
  {  "UI Brightness",     "界面亮度",        "UI の明るさ"}
};
inline constexpr Text anchors{
  "Windows desktop {} nit    Display maximum {} nit",
  "Windows 桌面亮度 {} nit    屏幕最大亮度 {} nit",
  "デスクトップの明るさ {} nit    画面の最大輝度 {} nit"
};
inline constexpr Text clipping{
  "Above the display maximum of {} nit, bright details may disappear.",
  "设定值超过了屏幕报告的最大亮度（{} nit），亮处的细节可能会看不清。",
  "画面の最大輝度（{} nit）を超えると、明るい部分の細部が見えなくなることがあります。"
};
inline constexpr Text sdr_preview{
  "SDR preview. Enable HDR to calibrate.",
  "当前为 SDR 预览，请开启 HDR 后校准。",
  "SDR プレビューです。調整には HDR を有効にしてください。"
};
inline constexpr Text calibration_guide{
  "Left    Adjust Max Brightness until the logo just disappears.\n"
  "Center    Desktop on the left, game on the right. The logo shows UI brightness.\n"
  "Right    Look for three shades of gray in the logo against the black background.",
  "左图    调节“最大亮度”，直到白底上的标志刚好消失。\n"
  "中图    左半边是桌面亮度，右半边是游戏画面亮度，标志代表界面亮度。\n"
  "右图    看看能否分辨出标志上从暗到亮的三层灰色。",
  "左図    白い背景にロゴが溶け込むまで最大輝度を調整します。\n"
  "中央    左半分はデスクトップ、右半分はゲーム画面、ロゴは UI の明るさです。\n"
  "右図    黒い背景でロゴの 3 段階の濃淡が見分けられるか確認します。"
};
inline constexpr Text detect{"Detect Display", "读取显示器参数", "ディスプレイを検出"};
inline constexpr Text calibrate{"Calibrate Brightness...", "校准亮度…", "明るさを調整…"};
inline constexpr Text close_panel{"Close", "关闭", "閉じる"};
inline constexpr Text hdr_fallback{
  "On (display HDR off, using SDR)",
  "开启（显示器未启用 HDR，回退为 SDR）",
  "オン（ディスプレイの HDR が無効のため SDR を使用）"
};
inline constexpr Text cards[]{
  {"Max Brightness",   "屏幕最大亮度",   "画面の最大輝度"},
  {   "Game and UI", "画面和界面亮度",  "ゲーム画面と UI"},
  { "Shadow Detail",       "暗处细节", "暗い部分の見え方"}
};
inline constexpr Text sampling[]{
  { "Linear",   "线性",             "線形"},
  {  "Sharp",   "锐利",         "シャープ"},
  {  "Point", "最近邻",           "最近傍"},
  {"Bicubic", "双三次", "バイキュービック"}
};
inline constexpr Text filters[]{
  {      "Sharp Bilinear",         "锐利双线性",       "シャープバイリニア"},
  {     "Integer Nearest",       "整数倍最近邻",             "整数倍最近傍"},
  {"Edge-Adaptive (EASU)", "边缘自适应（EASU）",     "エッジ適応型（EASU）"},
  {     "Bicubic Lanczos",     "双三次 Lanczos", "バイキュービック Lanczos"},
  {     "Compat Bilinear",         "兼容双线性",           "互換バイリニア"}
};
inline constexpr Text columns[]{
  {  "Action", "操作",       "操作"},
  {"Keyboard", "键盘", "キーボード"},
  { "Gamepad", "手柄",     "パッド"}
};
inline constexpr Text actions[]{
  {     "Left",       "左",         "左"},
  {    "Right",       "右",         "右"},
  {       "Up",       "上",         "上"},
  {     "Down",       "下",         "下"},
  {  "Confirm",     "确认",       "決定"},
  {   "Cancel",     "取消", "キャンセル"},
  {     "Shot",     "射击",   "ショット"},
  {    "Spell",     "符卡",     "スペル"},
  {"Slow Move", "低速移动",   "低速移動"},
  {   "User 1", "自定义 1", "ユーザー 1"},
  {   "User 2", "自定义 2", "ユーザー 2"},
  {    "Pause",     "暂停",     "ポーズ"}
};
inline constexpr Text no_pad{"(none)", "（无）", "（なし）"};
inline constexpr Text options[]{
  {             "Show Log Window",       "显示日志窗口",            "ログウィンドウを表示"},
  {               "Save Log File",       "保存日志文件",              "ログファイルを保存"},
  {          "Hide Mouse Pointer",       "隐藏鼠标指针",            "マウスカーソルを隠す"},
  {"Check for Updates on Startup",     "启动时检查更新",              "起動時に更新を確認"},
  {  "Disable IME in Game Window", "屏蔽游戏窗口输入法", "ゲームウィンドウで IME を無効化"}
};
inline constexpr Text gpu_label{"GPU", "图形设备", "GPU"};
inline constexpr Text fxaa{"FXAA Anti-Aliasing", "FXAA 抗锯齿", "FXAA アンチエイリアス"};
inline constexpr Text rates[]{
  {"1/1 (Normal)", "1/1（正常）", "1/1（通常）"},
  {         "1/2",         "1/2",         "1/2"},
  {         "1/3",         "1/3",         "1/3"},
  device[5]
};
inline constexpr Text pages[]{
  automatic,
  {"Shift-JIS (CP932)", "Shift-JIS（CP932）", "Shift-JIS（CP932）"},
  {      "GBK (CP936)",       "GBK（CP936）",       "GBK（CP936）"}
};
inline constexpr Text display{"Display", "显示", "画面"};
inline constexpr Text general{"General", "常规", "一般"};
inline constexpr Text pad{"Gamepad", "手柄设备", "ゲームパッド"};
inline constexpr Text bind_hint{
  "Select a row, then press a key or gamepad button.",
  "选择一行后，按下键盘或手柄按键。",
  "行を選び、キーかゲームパッドのボタンを押してください。"
};
inline constexpr Text reset{"Defaults", "恢复默认", "初期設定"};
inline constexpr Text reset_tab{"Reset This Tab", "恢复本页默认", "このタブを初期化"};
inline constexpr Text reset_all{"Reset All", "恢复全部默认", "すべて初期化"};
inline constexpr Text maintenance[]{
  { "Script Encoding",   "脚本编码", "スクリプト文字コード"},
  {"Cache Management",   "缓存管理",       "キャッシュ管理"},
  {"Precompile Cache", "预编译缓存",       "事前コンパイル"},
  {     "Clear Cache",   "清除缓存",       "キャッシュ削除"},
  {        "Working…",    "处理中…",              "処理中…"}
};
inline constexpr Text downloads{"Downloads:", "下载：", "ダウンロード："};
inline constexpr Text github{"GitHub Releases", "GitHub 发布页", "GitHub リリース"};
inline constexpr Text save_error{
  "Could not save settings. Check write access to config.dat and dnc_config.dat.",
  "无法保存设置，请检查 config.dat 和 dnc_config.dat 的写入权限。",
  "設定を保存できません。config.dat と dnc_config.dat の書き込み権限を確認してください。"
};
inline constexpr Text start_error{"Could not start the game.", "无法启动游戏。", "ゲームを起動できません。"};
inline constexpr Text link_error{
  "Could not open the download page.",
  "无法打开下载页面。",
  "ダウンロードページを開けません。"
};
inline constexpr Text cache_error{
  "Cache operation failed. Check the executable and cache directories.",
  "缓存操作失败，请检查执行程序与缓存目录。",
  "キャッシュ処理に失敗しました。実行ファイルとキャッシュフォルダーを確認してください。"
};
// Keep stdout compatible with existing launchers even when window copy changes.
inline constexpr Text cli_cache_error{
  "Check the executable and cache directories.",
  "缓存操作失败，请检查执行器和缓存目录。",
  "実行ファイルとキャッシュフォルダーを確認してください。"
};
inline constexpr Text complete{"Precompile complete", "预编译完成", "事前コンパイル完了"};
inline constexpr Text partial{"Precompile partially failed", "预编译部分失败", "事前コンパイルが一部失敗"};
inline constexpr Text empty_cache{
  "No compilable scripts or shaders found.",
  "未找到可编译的脚本或着色器。",
  "コンパイル可能なスクリプトやシェーダーがありません。"
};

inline constexpr Text cli_empty_cache{
  empty_cache[0],
  "未找到可编译的脚本或着色器",
  "コンパイル可能なスクリプトやシェーダーがありません"
};
enum class Report : std::uint8_t { window, cli };

struct CacheResult {
  bool                       success{};
  std::array<std::string, 3> status;

  static auto message(Text const& values) -> CacheResult {
    return {
      false, {std::string(values[0]), std::string(values[1]), std::string(values[2])}
    };
  }

  static auto cleared(unsigned files, unsigned long long bytes, unsigned failures, Report report = Report::window)
    -> CacheResult {
    auto zh = std::format(
      "清除 {} 个缓存文件，释放 {} 字节，失败 {}{}", files, bytes, failures, report == Report::cli ? "" : " 项。"
    );
    return {
      !failures,
      {std::format("Removed {} files, freed {} bytes, {} failed.", files, bytes, failures),
                std::move(zh),
                std::format("{} ファイルを削除、{} バイト解放、失敗 {} 件", files, bytes, failures)}
    };
  }

  static auto compiled(bool ok, auto const& s, std::string_view first, Report report = Report::window) -> CacheResult {
    auto result        = message(ok ? complete : partial);
    result.success     = ok;
    auto& [en, zh, ja] = result.status;
    if (ok && s.warnings) {
      en += std::format(" (warnings: {})", s.warnings);
      zh += std::format("（含 {} 条告警）", s.warnings);
      ja += std::format("（警告 {} 件）", s.warnings);
    }
    // Offline tools consume the historical two-space field separators.
    bool const cli    = report == Report::cli;
    auto const line   = cli ? "  " : "\n";
    auto const sep    = cli ? "  " : " / ";
    auto const images = s.compiled + s.loaded;
    en += std::format("{}Scripts {}{}Shaders {}{}Native images {}", line, s.scripts, sep, s.shaders, sep, images);
    zh += std::format("{}脚本 {}{}着色器 {}{}原生映像 {}", line, s.scripts, sep, s.shaders, sep, images);
    ja += std::format(
      "{}スクリプト {}{}シェーダー {}{}ネイティブイメージ {}", line, s.scripts, sep, s.shaders, sep, images
    );
    if (ok) {
      en += std::format("{}Skipped fragments {}", sep, s.fragments);
      zh += std::format("{}跳过片段 {}", sep, s.fragments);
      ja += std::format("{}スキップした断片 {}", sep, s.fragments);
    } else {
      en += std::format("{}Failures {}", sep, s.errors);
      zh += std::format("{}失败 {}", sep, s.errors);
      ja += std::format("{}失敗 {}", sep, s.errors);
      if (!first.empty()) {
        en += std::format("{}First: {}", line, first);
        zh += std::format("{}首项：{}", line, first);
        ja += std::format("{}最初のエラー：{}", line, first);
      } else if (!s.scripts && !s.shaders) {
        for (auto [i, msg]: result.status | std::views::enumerate)
          msg.append(line).append((cli ? cli_empty_cache : empty_cache)[static_cast<std::size_t>(i)]);
      }
    }
    return result;
  }
};
}  // namespace engine::config_text
