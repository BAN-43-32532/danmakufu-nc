export module dnc.engine.platform.config_ui;
import std;
import dnc.engine.core.config;

namespace ranges = std::ranges;

export namespace engine::config_ui {
enum class Language : std::uint8_t { en, zh_cn, ja };
enum class ConfigTab : std::uint8_t { device, graphics, key, option };
enum class ThemeMode : std::uint8_t { light, dark, high_contrast };

// Opaque RGB, independent of the renderer's byte order.
struct ThemePalette {
  std::uint32_t window_bg{}, panel_bg{}, control_bg{}, control_hover{}, control_active{}, border{}, text{},
    muted_text{}, accent{}, accent_text{};
};

inline constexpr int system_dark = 2;  // Checked against SDL_SYSTEM_THEME_DARK at the platform boundary.

[[nodiscard]] constexpr auto
resolve_theme(int sdl_system_theme, bool high_contrast, std::string_view override_mode = {}) noexcept -> ThemeMode {
  if (high_contrast) return ThemeMode::high_contrast;
  if (override_mode == "dark") return ThemeMode::dark;
  if (override_mode == "light") return ThemeMode::light;
  return sdl_system_theme == system_dark ? ThemeMode::dark : ThemeMode::light;
}

[[nodiscard]] constexpr auto palette_for(ThemeMode mode) noexcept -> ThemePalette {
  if (mode == ThemeMode::high_contrast) return {0, 0, 0, 0x303030, 0x484848, 0xffffff, 0xffffff, 0xffffff, 0xffff00, 0};
  if (mode == ThemeMode::dark)
    return {0x111214, 0x191a1d, 0x24262a, 0x303338, 0x3c4047, 0x32353b, 0xf2f3f5, 0x9a9ea6, 0xeaecef, 0x111214};
  return {0xf2f3f4, 0xffffff, 0xe9ebee, 0xdcdfe4, 0xced2d9, 0xd2d5db, 0x141517, 0x5f636b, 0x18191c, 0xffffff};
}

[[nodiscard]] auto localized_key_name(int dik_code, Language language) noexcept -> std::string_view {
  using Names                 = std::array<std::string_view, 3>;
  static constexpr auto names = [] {
    std::array<Names, 256> table{};
    auto                   same = [](std::string_view value) { return Names{value, value, value}; };
    table[0x01]                 = same("Esc");
    table[0x02]                 = same("1");
    table[0x03]                 = same("2");
    table[0x04]                 = same("3");
    table[0x05]                 = same("4");
    table[0x06]                 = same("5");
    table[0x07]                 = same("6");
    table[0x08]                 = same("7");
    table[0x09]                 = same("8");
    table[0x0a]                 = same("9");
    table[0x0b]                 = same("0");
    table[0x0c]                 = same("-");
    table[0x0d]                 = same("=");
    table[0x0e]                 = {"Backspace", "退格", "Backspace"};
    table[0x0f]                 = same("Tab");
    table[0x10]                 = same("Q");
    table[0x11]                 = same("W");
    table[0x12]                 = same("E");
    table[0x13]                 = same("R");
    table[0x14]                 = same("T");
    table[0x15]                 = same("Y");
    table[0x16]                 = same("U");
    table[0x17]                 = same("I");
    table[0x18]                 = same("O");
    table[0x19]                 = same("P");
    table[0x1a]                 = same("[");
    table[0x1b]                 = same("]");
    table[0x1c]                 = same("Enter");
    table[0x1d]                 = {"Left Ctrl", "左 Ctrl", "左 Ctrl"};
    table[0x1e]                 = same("A");
    table[0x1f]                 = same("S");
    table[0x20]                 = same("D");
    table[0x21]                 = same("F");
    table[0x22]                 = same("G");
    table[0x23]                 = same("H");
    table[0x24]                 = same("J");
    table[0x25]                 = same("K");
    table[0x26]                 = same("L");
    table[0x27]                 = same(";");
    table[0x28]                 = same("'");
    table[0x29]                 = same("`");
    table[0x2a]                 = {"Left Shift", "左 Shift", "左 Shift"};
    table[0x2b]                 = same("\\");
    table[0x2c]                 = same("Z");
    table[0x2d]                 = same("X");
    table[0x2e]                 = same("C");
    table[0x2f]                 = same("V");
    table[0x30]                 = same("B");
    table[0x31]                 = same("N");
    table[0x32]                 = same("M");
    table[0x33]                 = same(",");
    table[0x34]                 = same(".");
    table[0x35]                 = same("/");
    table[0x36]                 = {"Right Shift", "右 Shift", "右 Shift"};
    table[0x37]                 = {"Numpad *", "小键盘 *", "テンキー *"};
    table[0x38]                 = {"Left Alt", "左 Alt", "左 Alt"};
    table[0x39]                 = {"Space", "空格", "スペース"};
    table[0x3a]                 = {"Caps Lock", "大写锁定", "Caps Lock"};
    table[0x3b]                 = same("F1");
    table[0x3c]                 = same("F2");
    table[0x3d]                 = same("F3");
    table[0x3e]                 = same("F4");
    table[0x3f]                 = same("F5");
    table[0x40]                 = same("F6");
    table[0x41]                 = same("F7");
    table[0x42]                 = same("F8");
    table[0x43]                 = same("F9");
    table[0x44]                 = same("F10");
    table[0x45]                 = {"Num Lock", "数字锁定", "Num Lock"};
    table[0x46]                 = {"Scroll Lock", "滚动锁定", "Scroll Lock"};
    table[0x47]                 = {"Numpad 7", "小键盘 7", "テンキー 7"};
    table[0x48]                 = {"Numpad 8", "小键盘 8", "テンキー 8"};
    table[0x49]                 = {"Numpad 9", "小键盘 9", "テンキー 9"};
    table[0x4a]                 = {"Numpad -", "小键盘 -", "テンキー -"};
    table[0x4b]                 = {"Numpad 4", "小键盘 4", "テンキー 4"};
    table[0x4c]                 = {"Numpad 5", "小键盘 5", "テンキー 5"};
    table[0x4d]                 = {"Numpad 6", "小键盘 6", "テンキー 6"};
    table[0x4e]                 = {"Numpad +", "小键盘 +", "テンキー +"};
    table[0x4f]                 = {"Numpad 1", "小键盘 1", "テンキー 1"};
    table[0x50]                 = {"Numpad 2", "小键盘 2", "テンキー 2"};
    table[0x51]                 = {"Numpad 3", "小键盘 3", "テンキー 3"};
    table[0x52]                 = {"Numpad 0", "小键盘 0", "テンキー 0"};
    table[0x53]                 = {"Numpad .", "小键盘 .", "テンキー ."};
    table[0x56]                 = same("<>");
    table[0x57]                 = same("F11");
    table[0x58]                 = same("F12");
    table[0x64]                 = same("F13");
    table[0x65]                 = same("F14");
    table[0x66]                 = same("F15");
    table[0x67]                 = same("F16");
    table[0x68]                 = same("F17");
    table[0x69]                 = same("F18");
    table[0x6a]                 = same("F19");
    table[0x6b]                 = same("F20");
    table[0x6c]                 = same("F21");
    table[0x6d]                 = same("F22");
    table[0x6e]                 = same("F23");
    table[0x70]                 = {"Kana", "假名", "カナ"};
    table[0x73]                 = same("_");
    table[0x76]                 = same("F24");
    table[0x79]                 = {"Convert", "转换", "変換"};
    table[0x7b]                 = {"Non-Convert", "无转换", "無変換"};
    table[0x7d]                 = same("\\");
    table[0x7e]                 = {"Numpad ,", "小键盘 ,", "テンキー ,"};
    table[0x8d]                 = {"Numpad =", "小键盘 =", "テンキー ="};
    table[0x90]                 = {"Previous Track", "上一曲", "前の曲"};
    table[0x91]                 = same("@");
    table[0x92]                 = same(":");
    table[0x93]                 = same("_");
    table[0x94]                 = {"Kanji", "半角/全角", "半角/全角"};
    table[0x95]                 = {"Stop", "停止", "停止"};
    table[0x96]                 = same("AX");
    table[0x97]                 = same("J3100");
    table[0x99]                 = {"Next Track", "下一曲", "次の曲"};
    table[0x9c]                 = {"Numpad Enter", "小键盘 Enter", "テンキー Enter"};
    table[0x9d]                 = {"Right Ctrl", "右 Ctrl", "右 Ctrl"};
    table[0xa0]                 = {"Mute", "静音", "ミュート"};
    table[0xa1]                 = {"Calculator", "计算器", "電卓"};
    table[0xa2]                 = {"Play/Pause", "播放/暂停", "再生/一時停止"};
    table[0xa4]                 = {"Stop", "停止", "停止"};
    table[0xae]                 = {"Volume Down", "降低音量", "音量を下げる"};
    table[0xb0]                 = {"Volume Up", "提高音量", "音量を上げる"};
    table[0xb2]                 = {"Browser Home", "浏览器主页", "ホームページ"};
    table[0xb3]                 = {"Numpad ,", "小键盘 ,", "テンキー ,"};
    table[0xb5]                 = {"Numpad /", "小键盘 /", "テンキー /"};
    table[0xb7]                 = {"Print Screen", "打印屏幕", "プリントスクリーン"};
    table[0xb8]                 = {"Right Alt", "右 Alt", "右 Alt"};
    table[0xc5]                 = {"Pause", "暂停", "一時停止"};
    table[0xc7]                 = {"Home", "行首", "行頭"};
    table[0xc8]                 = same("↑");
    table[0xc9]                 = {"Page Up", "上一页", "前のページ"};
    table[0xcb]                 = same("←");
    table[0xcd]                 = same("→");
    table[0xcf]                 = {"End", "行尾", "行末"};
    table[0xd0]                 = same("↓");
    table[0xd1]                 = {"Page Down", "下一页", "次のページ"};
    table[0xd2]                 = {"Insert", "插入", "挿入"};
    table[0xd3]                 = {"Delete", "删除", "削除"};
    table[0xdb]                 = {"Left Win", "左 Win", "左 Win"};
    table[0xdc]                 = {"Right Win", "右 Win", "右 Win"};
    table[0xdd]                 = {"Menu", "菜单", "メニュー"};
    table[0xde]                 = {"Power", "电源", "電源"};
    table[0xdf]                 = {"Sleep", "睡眠", "スリープ"};
    table[0xe3]                 = {"Wake", "唤醒", "復帰"};
    table[0xe5]                 = {"Search", "搜索", "検索"};
    table[0xe6]                 = {"Favorites", "收藏夹", "お気に入り"};
    table[0xe7]                 = {"Refresh", "刷新", "更新"};
    table[0xe8]                 = {"Browser Stop", "停止加载", "読み込み中止"};
    table[0xe9]                 = {"Forward", "前进", "進む"};
    table[0xea]                 = {"Back", "后退", "戻る"};
    table[0xeb]                 = {"My Computer", "此电脑", "コンピューター"};
    table[0xec]                 = {"Mail", "邮件", "メール"};
    table[0xed]                 = {"Media", "媒体", "メディア"};
    return table;
  }();
  auto index = std::to_underlying(language);
  if (dik_code < 0 || std::cmp_greater_equal(dik_code, names.size()) || index >= 3) return {};
  return names[static_cast<unsigned>(dik_code)][index];
}

// Work relative to the centre of the 512-unit icon, reflecting the lower tip onto the upper one.
[[nodiscard]] inline auto build_taiji_calibration_mask(unsigned size = 256) -> std::vector<std::uint8_t> {
  constexpr double radius = 250, r = 125, rho = 2 * radius / 256, eye = 39 * radius / 256;
  constexpr double yf = -(radius - 3 * rho);
  double const     xf = -std::sqrt(4 * rho * (radius - 2 * rho));
  double const     ox = xf * radius / (radius - rho), oy = yf * radius / (radius - rho);
  double const     ix = xf * r / (r + rho), iy = -r + (yf + r) * r / (r + rho);
  auto             square = [](double v) { return v * v; };
  auto             gap    = [&](double x, double y) {
    return y < -r && (x - ox) * (iy - oy) > (y - oy) * (ix - ox) && square(x - xf) + square(y - yf) > rho * rho;
  };
  if (!size || size > 16384) return {};
  std::vector<std::uint8_t> mask(static_cast<std::size_t>(size) * size * 4);
  double const              step = 512. / (8 * size);
  for (unsigned row = 0; row < size; ++row)
    for (unsigned col = 0; col < size; ++col) {
      unsigned white{}, black{};
      for (unsigned j = 0; j < 8; ++j)
        for (unsigned i = 0; i < 8; ++i) {
          double x = (col * 8 + i + .5) * step - 256, y = (row * 8 + j + .5) * step - 256;
          if (square(x) + square(y) > radius * radius) continue;
          double upper = square(x) + square(y + r), lower = square(x) + square(y - r);
          bool   light = lower <= r * r || (upper > r * r && x < 0);
          if (light ? gap(x, y) : gap(-x, -y)) continue;
          if (upper <= eye * eye) light = true;
          if (lower <= eye * eye) light = false;
          if (light) ++white;
          else ++black;
        }
      auto index      = 4 * (row * size + col);
      mask[index]     = static_cast<std::uint8_t>((white * 255 + 32) / 64);
      mask[index + 1] = static_cast<std::uint8_t>((black * 255 + 31) / 64);
      mask[index + 3] = 255;
    }
  return mask;
}

struct ConfigModel {
  int                                                   mode_screen{1}, size_window{}, fps_type{}, pad_index{};
  bool                                                  log_window{}, log_file{true}, mouse_visible{true};
  std::array<input::VirtualKey, input::defaults.size()> keys     = input::defaults;
  config::Options                                       graphics = config::defaults();

  [[nodiscard]] static auto from_configuration(config::Configuration const& cfg) -> ConfigModel {
    ConfigModel model{
      cfg.get_screen_mode(),
      cfg.get_window_size(),
      cfg.get_fps_type(),
      cfg.get_pad_index(),
      cfg.is_log_window(),
      cfg.is_log_file(),
      cfg.is_mouse_visible(),
      cfg.keys(),
      cfg.graphics
    };
    model.set_pad_index(model.pad_index);
    return model;
  }

  auto set_pad_index(int index) noexcept -> void {
    pad_index = ranges::max(0, index);
    for (auto& key: keys) key.set_pad_index(pad_index);
  }

  auto apply_to(config::Configuration& cfg) const -> void {
    cfg.set_screen_mode(mode_screen);
    cfg.set_window_size(size_window);
    cfg.set_fps_type(fps_type);
    cfg.set_log_window(log_window);
    cfg.set_log_file(log_file);
    cfg.set_mouse_visible(mouse_visible);
    for (std::size_t id{}; id < keys.size(); ++id) *cfg.key(static_cast<int>(id)) = keys[id];
    cfg.set_pad_index(pad_index);
    cfg.graphics = graphics;
  }

  auto reset_tab(ConfigTab tab) -> void {
    switch (tab) {
    case ConfigTab::device:
      mode_screen = 1;
      size_window = 0;
      graphics["window_size"].clear();
      fps_type                        = 0;
      graphics["dynamic_frame_delay"] = "1";
      graphics["high_refresh_mode"]   = "strict";
      graphics["high_refresh"]        = "1";
      graphics["logic_fps"]           = "auto";
      graphics["game_fps"]            = "60";
      graphics["audio_sample_rate"]   = "auto";
      graphics["audio_speed"]         = "original";
      graphics["mute"]                = "0";
      graphics["game_mode"]           = "auto";
      graphics["script_codepage"]     = "auto";
      graphics["socd_last_input"]     = "0";
      break;
    case ConfigTab::graphics:
      graphics["backend"] = "auto";
      graphics["gpu"]     = "auto";
      graphics["vsync"]   = "1";
      presentation::reset_hdr(graphics);
      presentation::apply_visual_preset(graphics, presentation::VisualPreset::hd_smooth);
      break;
    case ConfigTab::key:
      keys      = input::defaults;
      pad_index = 0;
      break;
    case ConfigTab::option:
      log_window                = false;
      log_file                  = true;
      graphics["pause_on_blur"] = "1";
      graphics["skip_key"]      = "1";
      mouse_visible             = true;
      graphics["auto_update"]   = "1";
      graphics["disable_ime"]   = "1";
      break;
    }
  }

  auto reset_all() -> void {
    for (auto tab: {ConfigTab::device, ConfigTab::graphics, ConfigTab::key, ConfigTab::option}) reset_tab(tab);
    graphics["ui_theme"] = "auto";
  }

  [[nodiscard]] auto capture_key(std::size_t row, int dik_code) noexcept -> bool {
    if (row >= keys.size() || localized_key_name(dik_code, Language::en).empty()) return false;
    keys[row].set_key_code(dik_code);
    return true;
  }

  [[nodiscard]] auto capture_pad(std::size_t row, int pad, int button) noexcept -> bool {
    if (row >= keys.size() || pad < 0 || pad >= input::max_pads || button < 0 || button >= 20) return false;
    set_pad_index(pad);
    keys[row].set_pad_button(button);
    return true;
  }
};
}  // namespace engine::config_ui
