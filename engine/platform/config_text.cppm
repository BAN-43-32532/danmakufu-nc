export module dnc.engine.platform.config_text;
import std;

namespace ranges = std::ranges;

export namespace engine::config_text {
using Text                      = std::array<std::string_view, 3>;
inline constexpr auto languages = std::to_array<std::string_view>({"en", "zh-CN", "ja"});
inline constexpr auto encodings = std::to_array<std::string_view>({"auto", "utf8", "cp932", "cp936"});

constexpr auto index(auto const& keys, std::string_view value) noexcept -> int {
  auto it = ranges::find(keys, value);
  return it == std::end(keys) ? 0 : static_cast<int>(it - std::begin(keys));
}

inline constexpr Text title{"dnc config", "dnc 设置", "dnc 設定"};
inline constexpr auto tabs   = std::to_array<Text>({
  {   "Basic", "基本",           "基本"},
  {"Graphics", "图形", "グラフィックス"},
  {     "Key", "按键",       "キー設定"},
  {  "Option", "其他",     "オプション"}
});
inline constexpr auto main   = std::to_array<Text>({
  {"Start Game", "开始游戏", "ゲーム開始"},
  {        "OK",     "确定",       "決定"},
  {    "Cancel",     "取消", "キャンセル"},
  {  "Language",     "语言",       "言語"}
});
inline constexpr auto device = std::to_array<Text>({
  {   "Display Mode", "显示模式",           "画面モード"},
  {     "Fullscreen",     "全屏",       "フルスクリーン"},
  {         "Window",     "窗口",           "ウィンドウ"},
  {    "Window Size", "窗口大小",     "ウィンドウサイズ"},
  {     "Frame Rate", "帧率模式",       "フレームレート"},
  {"Auto Frame Skip", "自动跳帧", "自動フレームスキップ"},
  {          "Audio",     "音频",           "オーディオ"},
  {           "Mute",     "静音",             "ミュート"}
});
inline constexpr Text automatic{"Auto", "自动", "自動"};
inline constexpr Text game_section{"Game", "游戏", "ゲーム"};
inline constexpr Text game_mode_label{"Game Mode", "游戏模式", "ゲームモード"};
inline constexpr Text socd_last_input{"SOCD", "SOCD", "SOCD"};
inline constexpr Text auto_detected_format{"Auto ({})", "自动（{}）", "自動（{}）"};
inline constexpr Text auto_skip_tip{
  "Skips some rendered frames when performance drops to keep game speed steady.",
  "性能不足时跳过部分画面渲染，优先保持游戏运行速度。",
  "処理が追いつかないときに一部フレームの描画を省き、ゲーム速度を保ちます。"
};
inline constexpr Text high_refresh_tip{
  "Interpolates output frames on high-refresh displays without changing game speed or adding extra latency.",
  "在高刷新率屏幕上插值输出平滑画面，不改变游戏逻辑速度，不会引入额外延迟。",
  "高リフレッシュレート画面で描画を補間し、ゲーム速度を変えず追加の遅延も生じさせずに滑らかにします。"
};
inline constexpr Text socd_tip{
  "When opposite directions are pressed simultaneously, prioritizes the latest input (cancels out when off).",
  "开启后，同时按下相反方向键时优先响应最后按下的输入；关闭则相互抵消。",
  "有効時、相反する方向キーが同時押しされた場合に最後の入力を優先します（無効時は相殺）。"
};
inline constexpr Text audio_speed_tip{
  "Only applies when Game Speed is not 60 fps.",
  "仅在游戏速度不为 60 fps 时生效。",
  "ゲーム速度が 60 fps 以外のときのみ有効です。"
};
inline constexpr Text separate_text_tip{
  "Renders text at native window resolution so it stays sharp when the game scales up.",
  "按窗口实际分辨率单独绘制文字，避免随游戏画面一起放大变糊。",
  "ウィンドウ解像度で文字を個別に描画し、拡大時のぼやけを防ぎます。"
};
inline constexpr Text fxaa_tip{
  "Smooths jagged edges. Higher values soften edges more and slightly blur fine detail.",
  "平滑画面边缘锯齿。强度越高边缘越柔和，同时细节略微变糊。",
  "輪郭のギザつきを滑らかにします。値を上げるほど柔らかくなり、細部もわずかにぼやけます。"
};
inline constexpr Text cas_tip{
  "Sharpens edges after scaling. High values can introduce halos or grain.",
  "增强缩放后画面的边缘清晰度。强度过高容易出现白边或噪点。",
  "拡大後の輪郭をくっきりさせます。値を上げすぎると縁取りやノイズが出やすくなります。"
};
inline constexpr Text skip_key{
  "Enable Skip Key (Fast-Forward)",
  "启用快进键（Skip）",
  "スキップキー（早送り）を有効化"
};
inline constexpr auto game_modes = std::to_array<Text>({
  automatic,
  {         "ph3",          "ph3",          "ph3"},
  {     "ph3 woo",      "ph3 woo",      "ph3 woo"},
  { "ph3sx v1.30",  "ph3sx v1.30",  "ph3sx v1.30"},
  {"ph3sx v1.33a", "ph3sx v1.33a", "ph3sx v1.33a"},
  {"ph3sx-zlabel", "ph3sx-zlabel", "ph3sx-zlabel"}
});
inline constexpr Text theme{"Theme", "主题", "テーマ"};
inline constexpr auto themes       = std::to_array<Text>({
  automatic,
  {"Light", "浅色", "ライト"},
  { "Dark", "深色", "ダーク"}
});
inline constexpr auto theme_values = std::to_array<std::string_view>({"auto", "light", "dark"});
inline constexpr auto graphics     = std::to_array<Text>({
  {        "Backend & Device", "渲染后端与设备", "描画方式とデバイス"},
  {                "Renderer",       "渲染后端",         "レンダラー"},
  {                   "VSync",       "垂直同步",           "垂直同期"},
  {"Visual Quality & Scaling",     "画质与缩放",     "画質と拡大縮小"},
  {                  "Preset",       "画质预设",     "画質プリセット"},
  {         "Sprite Sampling",       "贴图采样",     "スプライト補間"},
  {          "Scaling Filter",       "画面缩放", "拡大縮小フィルター"},
  {             "CAS Sharpen",       "CAS 锐化",         "CAS 鮮鋭化"}
});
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
inline constexpr auto gpu     = std::to_array<Text>({
  automatic,
  {"High Performance",   "高性能",   "高性能"},
  {      "Integrated", "集成显卡", "内蔵 GPU"}
});
inline constexpr auto presets = std::to_array<Text>({
  { "Balanced",     "平衡",       "バランス"},
  {    "Crisp", "清晰锐利",       "くっきり"},
  {"HD Smooth", "高清平滑", "高精細スムーズ"},
  {"Pixel Art", "像素风格",       "ドット絵"},
  {  "Classic", "原版兼容",     "クラシック"},
  {   "Custom",   "自定义",       "カスタム"}
});
inline constexpr Text hdr_title{"HDR Display", "HDR 显示", "HDR 表示"};
inline constexpr Text hdr_mode_label{"HDR Mode", "HDR 模式", "HDR モード"};
inline constexpr auto hdr_modes = std::to_array<Text>({
  {"Off", "关闭", "オフ"},
  automatic,
  { "On", "开启", "オン"}
});
inline constexpr Text hdr_style{"HDR Style", "HDR 风格", "HDR スタイル"};
inline constexpr auto hdr_styles = std::to_array<Text>({
  {       "Standard",     "标准",           "標準"},
  {"Highlight Boost", "高光增强", "ハイライト強調"},
  {          "Vivid",     "鲜明",         "鮮やか"},
  {           "Soft",     "柔和",         "ソフト"}
});
inline constexpr Text hdr_boost_label{"Highlight Intensity", "高光增强强度", "ハイライト強調強度"};
inline constexpr Text hdr_saturation_label{"Color Vibrance", "色彩鲜艳度", "色の鮮やかさ"};
inline constexpr Text hdr_calibration_label{"Brightness Calibration", "屏幕亮度校准", "輝度キャリブレーション"};
inline constexpr Text hdr_calibrate_btn{"Calibration Wizard…", "校准亮度向导…", "輝度調整ウィザード…"};
inline constexpr Text hdr_reset_auto_btn{"Follow Display", "恢复自动", "自動に戻す"};
inline constexpr Text hdr_status_auto{
  "Auto (Black {:.2f} / Peak {} / Game {} / UI {} nit)",
  "自动跟随屏幕（黑位 {:.2f} / 峰值 {} / 画面 {} / 界面 {} nit）",
  "自動追従（黒 {:.2f} / 最大 {} / 画面 {} / UI {} nit）"
};
inline constexpr Text hdr_status_custom{
  "Calibrated (Black {:.2f} / Peak {} / Game {} / UI {} nit)",
  "已手动校准（黑位 {:.2f} / 峰值 {} / 画面 {} / 界面 {} nit）",
  "調整済み（黒 {:.2f} / 最大 {} / 画面 {} / UI {} nit）"
};
inline constexpr Text hdr_status_switched{
  "Display changed; following new display (Peak {} / Game {} nit). Previous calibration is preserved.",
  "已切换显示器，当前自动跟随新屏幕（峰值 {} / 画面 {} nit），原设备校准已保留。",
  "ディスプレイが変更されたため新しい画面に自動追従しています（最大 {} / 画面 {} nit）。元の調整値は保持されます。"
};
inline constexpr Text hdr_status_sdr{
  "HDR is not enabled on the current display (outputting SDR).",
  "当前显示器未启用 HDR（以 SDR 模式输出）。",
  "現在のディスプレイでは HDR が無効です（SDR で出力中）。"
};
inline constexpr Text wizard_title{"HDR Brightness Calibration", "HDR 亮度校准", "HDR 輝度キャリブレーション"};
inline constexpr auto wizard_steps = std::to_array<Text>({
  {         "1. Black Floor",       "1. 暗部黑位",   "1. 暗部（黒レベル）"},
  {     "2. Peak Brightness",   "2. 屏幕最大亮度",           "2. 最大輝度"},
  {"3. Game & UI Brightness", "3. 画面与界面亮度", "3. 画面と UI の明るさ"}
});
inline constexpr Text wizard_sdr_notice{
  "HDR is disabled on this display. Enable HDR in Windows Display Settings or move this window to an HDR display to "
  "calibrate.",
  "当前显示器未启用 HDR，无法校准。请在系统显示设置中开启 HDR，或将窗口移至 HDR 显示器。",
  "現在のディスプレイでは HDR が無効のため調整できません。システム設定で HDR を有効にするか、HDR "
  "対応ディスプレイへ移動してください。"
};
inline constexpr Text wizard_step1_guide{
  "Lower the value until the black half of the orb blends into the pure black background. Use Left/Right keys or "
  "scroll wheel for fine steps.",
  "调低数值，直到阴阳玉的黑色部分刚好融入纯黑背景。支持方向键与滚轮微调。",
  "陰陽玉の黒い部分が真っ黒な背景に溶け込むまで下げてください。左右キーやホイールで微調整できます。"
};
inline constexpr Text wizard_step2_guide{
  "Raise the value until the white half of the orb blends into the pure white card. Use Left/Right keys or scroll "
  "wheel for fine steps.",
  "调高数值，直到阴阳玉的白色部分刚好融入纯白背景。支持方向键与滚轮微调。",
  "陰陽玉の白い部分が真っ白な背景に溶け込むまで上げてください。左右キーやホイールで微調整できます。"
};
inline constexpr Text wizard_step3_guide{
  "Compare the game area on the right against the Windows desktop reference on the left, then set comfortable game and "
  "UI brightness.",
  "以左侧 Windows 桌面亮度为参照，调节右侧游戏画面亮度与界面亮度至舒适观感。",
  "左側のデスクトップ輝度を基準に、右側のゲーム画面と UI の明るさを見やすい値に調整してください。"
};
inline constexpr Text wizard_step3_left{
  "Windows Desktop ({} nit)",
  "Windows 桌面参考（{} nit）",
  "デスクトップ基準（{} nit）"
};
inline constexpr Text wizard_step3_right{
  "Game ({} nit) / UI ({} nit)",
  "游戏画面（{} nit）/ 界面（{} nit）",
  "ゲーム画面（{} nit）/ UI（{} nit）"
};
inline constexpr Text wizard_black_label{"Black Floor", "暗部黑位", "暗部（黒レベル）"};
inline constexpr Text wizard_peak_label{"Peak Brightness", "屏幕最大亮度", "最大輝度"};
inline constexpr Text wizard_paper_label{"Game Brightness", "游戏画面亮度", "ゲーム画面の明るさ"};
inline constexpr Text wizard_ui_label{"UI Brightness", "界面亮度", "UI の明るさ"};
inline constexpr Text wizard_ui_follow{"Match Game Brightness", "跟随游戏画面亮度", "ゲーム画面の明るさに合わせる"};
inline constexpr Text wizard_use_display_peak{
  "Use Display Value ({} nit)",
  "使用屏幕报告值（{} nit）",
  "画面の報告値を使用（{} nit）"
};
inline constexpr Text wizard_use_display_black{
  "Use Display Value ({:.2f} nit)",
  "使用屏幕报告值（{:.2f} nit）",
  "画面の報告値を使用（{:.2f} nit）"
};
inline constexpr Text wizard_match_desktop{
  "Match Desktop ({} nit)",
  "跟随桌面（{} nit）",
  "デスクトップに合わせる（{} nit）"
};
inline constexpr Text wizard_expand_range{
  "Extended Range (up to 10000 nit)",
  "扩展量程（至 10000 nit）",
  "拡張範囲（最大 10000 nit）"
};
inline constexpr Text wizard_hardware_info{
  "Display report: Black {:.2f} / Peak {} / Desktop {} nit",
  "屏幕报告：黑位 {:.2f} / 峰值 {} / 桌面 {} nit",
  "画面報告値：黒 {:.2f} / 最大 {} / デスクトップ {} nit"
};
inline constexpr Text wizard_prev{"Previous", "上一步", "戻る"};
inline constexpr Text wizard_next{"Next", "下一步", "次へ"};
inline constexpr Text wizard_apply{"Apply", "完成并应用", "適用"};
inline constexpr auto sampling = std::to_array<Text>({
  { "Linear",   "线性",             "線形"},
  {  "Sharp",   "锐利",         "シャープ"},
  {  "Point", "最近邻",           "最近傍"},
  {"Bicubic", "双三次", "バイキュービック"}
});
inline constexpr auto filters  = std::to_array<Text>({
  {      "Sharp Bilinear",         "锐利双线性",       "シャープバイリニア"},
  {     "Integer Nearest",       "整数倍最近邻",             "整数倍最近傍"},
  {"Edge-Adaptive (EASU)", "边缘自适应（EASU）",     "エッジ適応型（EASU）"},
  {     "Bicubic Lanczos",     "双三次 Lanczos", "バイキュービック Lanczos"},
  {     "Compat Bilinear",         "兼容双线性",           "互換バイリニア"}
});
inline constexpr auto columns  = std::to_array<Text>({
  {  "Action", "操作",       "操作"},
  {"Keyboard", "键盘", "キーボード"},
  { "Gamepad", "手柄",     "パッド"}
});
inline constexpr auto actions  = std::to_array<Text>({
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
});
inline constexpr Text no_pad{"(none)", "（无）", "（なし）"};
inline constexpr auto options = std::to_array<Text>({
  { "Show Log Overlay on Startup (F3)", "启动时显示日志浮层（F3）",    "起動時にログオーバーレイを表示 (F3)"},
  {                    "Save Log File",             "保存日志文件",                     "ログファイルを保存"},
  {               "Hide Mouse Pointer",             "隐藏鼠标指针",                   "マウスカーソルを隠す"},
  {     "Check for Updates on Startup",           "启动时检查更新",                     "起動時に更新を確認"},
  {       "Disable IME in Game Window",       "屏蔽游戏窗口输入法",        "ゲームウィンドウで IME を無効化"},
  {"Pause Game & Audio When Unfocused",     "失焦时暂停游戏与音频", "非フォーカス時にゲームと音声を一時停止"},
  {   "Enable Skip Key (Fast-Forward)",       "启用快进键（Skip）",         "スキップキー（早送り）を有効化"}
});
inline constexpr Text gpu_label{"GPU", "图形设备", "GPU"};
inline constexpr Text separate_text{"High-Res Text Rendering", "高清文字渲染", "高解像度テキスト描画"};
inline constexpr Text subpixel{"Subpixel Positioning", "亚像素优化", "サブピクセル描画"};
inline constexpr Text fxaa{"FXAA Anti-Aliasing", "FXAA 抗锯齿", "FXAA アンチエイリアス"};
inline constexpr Text dynamic_delay{"Late input sampling", "延后采样输入", "入力を遅く取得"};
inline constexpr Text dynamic_delay_tip{
  "Delays input sampling until close to frame submission. Theoretically reduces input latency by about 0.5-1 frame.",
  "将输入采样推迟到临近画面提交前，理论减少 0.5-1 帧延迟。",
  "入力取得を描画提出の直前まで遅らせ、理論上 0.5-1 フレーム分の遅延を減らします。"
};
inline constexpr Text experience{"Predict motion", "尝试预测运动", "動きを予測"};
inline constexpr Text prediction_tip{
  "May overshoot on abrupt changes.",
  "急停或转向时，预测位置可能有偏差。",
  "急な方向転換で位置がずれる場合があります。"
};
inline constexpr Text high_refresh{"High Refresh Rate Rendering", "高刷屏平滑渲染", "高リフレッシュレート描画"};
inline constexpr Text logic_fps{"Logic Frame Rate", "逻辑帧率", "ロジックフレームレート"};
inline constexpr Text game_speed{"Game Speed", "游戏速度", "ゲーム速度"};
inline constexpr Text sample_rate{"Output Sample Rate", "输出采样率", "出力サンプルレート"};
inline constexpr Text audio_speed{"Audio Speed", "音频速度", "音声速度"};
inline constexpr auto speed_modes = std::to_array<Text>({
  {      "Original Speed and Pitch",           "保持原速原调",             "元の速度と音程を維持"},
  {"Follow Game Speed (Keep Pitch)", "跟随游戏速度，保持音调", "ゲーム速度に合わせる（音程維持）"}
});
inline constexpr auto pages       = std::to_array<Text>({
  automatic,
  {            "UTF-8",              "UTF-8",              "UTF-8"},
  {"Shift-JIS (CP932)", "Shift-JIS（CP932）", "Shift-JIS（CP932）"},
  {      "GBK (CP936)",       "GBK（CP936）",       "GBK（CP936）"}
});
inline constexpr auto page_names  = std::to_array<Text>({
  automatic,
  {    "UTF-8",     "UTF-8",     "UTF-8"},
  {"Shift-JIS", "Shift-JIS", "Shift-JIS"},
  {      "GBK",       "GBK",       "GBK"}
});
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
inline constexpr auto maintenance = std::to_array<Text>({
  {               "Script Encoding",            "脚本编码",                 "スクリプト文字コード"},
  {              "Cache Management",            "缓存管理",                       "キャッシュ管理"},
  {              "Precompile Cache",          "预编译缓存",                       "事前コンパイル"},
  {                   "Clear Cache",            "清除缓存",                       "キャッシュ削除"},
  {                      "Working…",             "处理中…",                              "処理中…"},
  {"Scanning scripts and archives…", "正在扫描脚本与归档…",  "スクリプトとアーカイブをスキャン中…"},
  {                        "Cancel",                "取消",                           "キャンセル"},
  {         "Precompile cancelled.",      "已取消预编译。", "事前コンパイルをキャンセルしました。"}
});
inline constexpr Text update_section{"Update", "更新", "アップデート"};
inline constexpr Text check_updates{"Check for Updates", "检查更新", "更新を確認"};
inline constexpr Text checking_updates{"Checking for updates…", "正在检查更新…", "更新を確認中…"};
inline constexpr Text up_to_date{
  "You are up to date (v{}).",
  "当前已是最新版本（v{}）。",
  "最新バージョンです（v{}）。"
};
inline constexpr Text update_check_failed{
  "Could not check for updates. Retry later or use the download links below.",
  "检查更新失败，请稍后重试或前往下方下载页面。",
  "更新を確認できませんでした。後で再試行するか下のダウンロードリンクをご利用ください。"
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
        for (std::size_t i{}; i < result.status.size(); ++i)
          result.status[i].append(line).append((cli ? cli_empty_cache : empty_cache)[i]);
      }
    }
    return result;
  }
};
}  // namespace engine::config_text
