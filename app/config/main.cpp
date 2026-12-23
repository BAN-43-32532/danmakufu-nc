#include <cstddef>
#include <SDL3/SDL_events.h>
#include <windows.h>

// Common controls use the Win32 types declared above.
#include <commctrl.h>

#include "resource.h"
import std;
import dnc.engine.core.types;
#include "CacheAction.hpp"
import dnc.engine.assets.unicode;
import dnc.engine.core.utility;
import dnc.engine.core.config;
import dnc.engine.core.log;
import dnc.engine.platform;
import dnc.engine.platform.config_controls;

namespace {
using engine::config::Configuration;
using engine::utility::PathProperty;
namespace visual                     = engine::presentation;
namespace platform                   = engine::platform;
constexpr UINT align_choices_message = WM_APP + 1;

class GraphicsPanel {
  using Preset = visual::VisualPreset;
  bool                              syncing_{false};
  static constexpr std::string_view sampling[]{"linear", "sharp", "point"};
  static constexpr int              first_backend = IDC_BACKEND_AUTO;
  static constexpr std::string_view gpus[]{"auto", "high_performance", "integrated"};
  static constexpr std::string_view
    filters[]{"sharp_bilinear", "integer_nearest", "easu", "bicubic_lanczos", "compat_bilinear"};

  struct Effect {
    int              check{}, slider{}, label{};
    std::string_view flag{}, strength{};
  };

  static constexpr Effect effects[]{
    {IDC_FXAA, IDC_FXAA_SLIDER, IDC_FXAA_VALUE, "fxaa", "fxaa_strength"},
    { IDC_CAS,  IDC_CAS_SLIDER,  IDC_CAS_VALUE,  "cas", "cas_sharpness"}
  };
  std::vector<engine::config::Choice> backends_ = engine::config::choices();

  void refresh(Effect const& effect) {
    bool const enabled = IsDlgButtonChecked(window_handle_, effect.check) == BST_CHECKED;
    auto const pos     = SendDlgItemMessageW(window_handle_, effect.slider, TBM_GETPOS, 0, 0);
    SetDlgItemTextW(window_handle_, effect.label, (std::to_wstring(pos) + L"%").c_str());
    for (int id: {effect.slider, effect.label}) EnableWindow(GetDlgItem(window_handle_, id), enabled);
  }

  void select(int id, auto const& items, std::string_view value) {
    SendDlgItemMessageW(window_handle_, id, CB_SETCURSEL, std::ranges::find(items, value) - items, 0);
  }

  auto selected(int id, auto const& items) const -> std::string_view {
    auto index = SendDlgItemMessageW(window_handle_, id, CB_GETCURSEL, 0, 0);
    return items[index < 0 || index >= std::ssize(items) ? 0 : index];
  }

  void show_quality(visual::Options const& options) {
    syncing_ = true;
    select(IDC_SPRITE_FILTER, sampling, options.at("sprite_filter"));
    select(IDC_FILTER, filters, options.at("filter"));
    for (auto const& effect: effects) {
      CheckDlgButton(window_handle_, effect.check, options.at(std::string(effect.flag)) == "1");
      auto pos = visual::parse_percent(options.at(std::string(effect.strength)));
      SendDlgItemMessageW(window_handle_, effect.slider, TBM_SETPOS, TRUE, pos.value_or(0));
      refresh(effect);
    }
    syncing_ = false;
  }

  void read_quality(visual::Options& options) const {
    options["sprite_filter"] = selected(IDC_SPRITE_FILTER, sampling);
    options["filter"]        = selected(IDC_FILTER, filters);
    for (auto const& effect: effects) {
      options[std::string(effect.flag)] = IsDlgButtonChecked(window_handle_, effect.check) ? "1" : "0";
      options[std::string(effect.strength)] =
        std::to_string(SendDlgItemMessageW(window_handle_, effect.slider, TBM_GETPOS, 0, 0));
    }
  }

  void sync_preset() {
    visual::Options options;
    read_quality(options);
    SendDlgItemMessageW(
      window_handle_, IDC_PRESET, CB_SETCURSEL, static_cast<int>(visual::match_visual_preset(options)), 0
    );
  }

 public:
  INT_PTR message(HWND window, UINT message, WPARAM wp, LPARAM lp) {
    if (!syncing_ && message == WM_COMMAND && HIWORD(wp) == CBN_SELCHANGE) {
      if (LOWORD(wp) == IDC_PRESET) {
        auto preset = static_cast<Preset>(SendDlgItemMessageW(window, IDC_PRESET, CB_GETCURSEL, 0, 0));
        if (preset < Preset::custom) {
          visual::Options options;
          visual::apply_visual_preset(options, preset);
          show_quality(options);
        }
      } else if (LOWORD(wp) == IDC_SPRITE_FILTER || LOWORD(wp) == IDC_FILTER) sync_preset();
    }
    if (!syncing_ && (message == WM_HSCROLL || (message == WM_COMMAND && HIWORD(wp) == BN_CLICKED)))
      for (auto const& effect: effects)
        if (
          message == WM_HSCROLL ? GetDlgItem(window, effect.slider) == reinterpret_cast<HWND>(lp)
                                : LOWORD(wp) == effect.check
        ) {
          refresh(effect);
          sync_preset();
        }
    return FALSE;
  }

  HWND window_handle_{};

  bool initialize() {
    for (int i = 0; i < std::ssize(backends_); ++i) {
      auto label = engine::utility::ascii_case(backends_[i].name, true);
      RECT rect{20 + 82 * i, 21, 93 + 82 * i, 34};
      MapDialogRect(window_handle_, &rect);
      auto const style  = WS_CHILD | WS_VISIBLE | BS_AUTORADIOBUTTON | (i ? 0 : WS_GROUP | WS_TABSTOP);
      auto       button = CreateWindowExW(
        0,
        L"BUTTON",
        i ? label.c_str() : L"Auto",
        style,
        rect.left,
        rect.top,
        rect.right - rect.left,
        rect.bottom - rect.top,
        window_handle_,
        reinterpret_cast<HMENU>(INT_PTR(first_backend + i)),
        GetModuleHandleW(nullptr),
        nullptr
      );
      if (!button) return false;
      SendMessageW(button, WM_SETFONT, SendMessageW(window_handle_, WM_GETFONT, 0, 0), FALSE);
      EnableWindow(button, backends_[i].available);
    }
    for (auto const& effect: effects) {
      SendDlgItemMessageW(window_handle_, effect.slider, TBM_SETRANGE, TRUE, MAKELPARAM(0, 100));
      SendDlgItemMessageW(window_handle_, effect.slider, TBM_SETTICFREQ, 10, 0);
    }
    return true;
  }

  void read_configuration(Configuration& config) {
    auto const& options = config.graphics;
    int         checked = first_backend;
    for (int i = 0; i < std::ssize(backends_); ++i)
      if (backends_[i].available && std::ranges::equal(backends_[i].name, options.at("backend"))) checked += i;
    CheckRadioButton(window_handle_, first_backend, first_backend + int(backends_.size()) - 1, checked);
    select(IDC_GPU, gpus, options.at("gpu"));
    CheckDlgButton(window_handle_, IDC_VSYNC, options.at("vsync") == "1");
    CheckDlgButton(window_handle_, IDC_GPU_BOOST, options.at("gpu_boost") == "1");
    show_quality(options);
    sync_preset();
  }

  void write_configuration(Configuration& config) {
    auto& options = config.graphics;
    for (int i = 0; i < std::ssize(backends_); ++i)
      if (backends_[i].available && IsDlgButtonChecked(window_handle_, first_backend + i))
        options["backend"].assign_range(backends_[i].name);
    options["gpu"]       = selected(IDC_GPU, gpus);
    options["vsync"]     = IsDlgButtonChecked(window_handle_, IDC_VSYNC) ? "1" : "0";
    options["gpu_boost"] = IsDlgButtonChecked(window_handle_, IDC_GPU_BOOST) ? "1" : "0";
    read_quality(options);
  }
};

constexpr auto names = [] {
  std::array<wchar_t const*, 256> table{};
  struct KeyName {
    std::size_t    code{};
    wchar_t const* label{};
  };
  constexpr KeyName values[]{
    {0x01,             L"Esc"},
    {0x02,               L"1"},
    {0x03,               L"2"},
    {0x04,               L"3"},
    {0x05,               L"4"},
    {0x06,               L"5"},
    {0x07,               L"6"},
    {0x08,               L"7"},
    {0x09,               L"8"},
    {0x0A,               L"9"},
    {0x0B,               L"0"},
    {0x0C,               L"-"},
    {0x0D,               L"="},
    {0x0E,     L"Back Space "},
    {0x0F,             L"Tab"},
    {0x10,               L"Q"},
    {0x11,               L"W"},
    {0x12,               L"E"},
    {0x13,               L"R"},
    {0x14,               L"T"},
    {0x15,               L"Y"},
    {0x16,               L"U"},
    {0x17,               L"I"},
    {0x18,               L"O"},
    {0x19,               L"P"},
    {0x1A,               L"["},
    {0x1B,               L"]"},
    {0x1C,           L"Enter"},
    {0x1D,     L"Ctrl (Left)"},
    {0x1E,               L"A"},
    {0x1F,               L"S"},
    {0x20,               L"D"},
    {0x21,               L"F"},
    {0x22,               L"G"},
    {0x23,               L"H"},
    {0x24,               L"J"},
    {0x25,               L"K"},
    {0x26,               L"L"},
    {0x27,               L";"},
    {0x28,               L"'"},
    {0x29,               L"`"},
    {0x2A,    L"Shift (Left)"},
    {0x2B,              L"\\"},
    {0x2C,               L"Z"},
    {0x2D,               L"X"},
    {0x2E,               L"C"},
    {0x2F,               L"V"},
    {0x30,               L"B"},
    {0x31,               L"N"},
    {0x32,               L"M"},
    {0x33,               L","},
    {0x34,               L"."},
    {0x35,               L"/"},
    {0x36,   L"Shift (Right)"},
    {0x37,      L"* (Numpad)"},
    {0x38,      L"Alt (Left)"},
    {0x39,           L"Space"},
    {0x3A,       L"Caps Lock"},
    {0x3B,              L"F1"},
    {0x3C,              L"F2"},
    {0x3D,              L"F3"},
    {0x3E,              L"F4"},
    {0x3F,              L"F5"},
    {0x40,              L"F6"},
    {0x41,              L"F7"},
    {0x42,              L"F8"},
    {0x43,              L"F9"},
    {0x44,             L"F10"},
    {0x45,        L"Num Lock"},
    {0x46,     L"Scroll Lock"},
    {0x47,      L"7 (Numpad)"},
    {0x48,      L"8 (Numpad)"},
    {0x49,      L"9 (Numpad)"},
    {0x4A,      L"- (Numpad)"},
    {0x4B,      L"4 (Numpad)"},
    {0x4C,      L"5 (Numpad)"},
    {0x4D,      L"6 (Numpad)"},
    {0x4E,      L"+ (Numpad)"},
    {0x4F,      L"1 (Numpad)"},
    {0x50,      L"2 (Numpad)"},
    {0x51,      L"3 (Numpad)"},
    {0x52,      L"0 (Numpad)"},
    {0x53,      L". (Numpad)"},
    {0x57,             L"F11"},
    {0x58,             L"F12"},
    {0x64,             L"F13"},
    {0x65,             L"F14"},
    {0x66,             L"F15"},
    {0x70,            L"カナ"},
    {0x79,            L"変換"},
    {0x7B,          L"無変換"},
    {0x7D,              L"\\"},
    {0x8D,        L"(Numpad)"},
    {0x90,               L"^"},
    {0x91,               L"@"},
    {0x92,               L":"},
    {0x93,               L"_"},
    {0x94,            L"漢字"},
    {0x95,            L"Stop"},
    {0x96,      L"(Japan AX)"},
    {0x97,         L"(J3100)"},
    {0x9C,  L"Enter (Numpad)"},
    {0x9D,    L"Ctrl (Right)"},
    {0xB3,      L", (Numpad)"},
    {0xB5,      L"/ (Numpad)"},
    {0xB7,          L"Sys Rq"},
    {0xB8,     L"Alt (Right)"},
    {0xC5,           L"Pause"},
    {0xC7,            L"Home"},
    {0xC8,               L"↑"},
    {0xC9,         L"Page Up"},
    {0xCB,               L"←"},
    {0xCD,               L"→"},
    {0xCF,             L"End"},
    {0xD0,               L"↓"},
    {0xD1,       L"Page Down"},
    {0xD2,          L"Insert"},
    {0xD3,          L"Delete"},
    {0xDB,  L"Windows (Left)"},
    {0xDC, L"Windows (Right)"},
    {0xDD,            L"Menu"},
    {0xDE,           L"Power"},
    {0xDF,           L"Sleep"},
  };
  for (auto const& entry: values) table[entry.code] = entry.label;
  return table;
}();
static_assert(std::size(ui::actions) == engine::input::defaults.size());

bool populate(HWND list, int rows, std::span<int const> widths) {
  for (auto [id, width]: widths | std::views::enumerate) {
    LVCOLUMNW col{};
    col.mask = LVCF_WIDTH;
    col.cx   = width;
    if (ListView_InsertColumn(list, static_cast<int>(id), &col) < 0) return false;
  }
  for (int row = 0; row < rows; ++row) {
    LVITEMW item{};
    item.iItem = row;
    item.mask  = LVIF_PARAM;
    if (ListView_InsertItem(list, &item) < 0) return false;
  }
  return true;
}

struct Dialog {
  Configuration&        config;
  engine::log::FileLog& log;
  HWND                  main{}, tab{}, device{}, keys{}, options{}, bindings{}, pad{}, checks{};
  GraphicsPanel         graphics;
  CacheJob              cache;
  ui::CacheResult       result{};
  int                   language{};
  platform::InputState  input;
  platform::GamepadHub  pads;

  Dialog(Configuration& cfg, engine::log::FileLog& logger): config(cfg), log(logger) {}

  [[nodiscard]] int page() const {
    auto n = SendDlgItemMessageW(options, IDC_CODEPAGE, CB_GETCURSEL, 0, 0);
    return n >= 0 && n < std::ssize(ui::encodings) ? static_cast<int>(n) : 0;
  }

  void display() { SetDlgItemTextW(options, IDC_CACHE_STATUS, result.status[language].c_str()); }

  INT_PTR cache_event(HWND window_handle, UINT message_id, WPARAM word_param, LPARAM long_param) {
    constexpr UINT_PTR cache_timer = IDC_CACHE_STATUS;
    auto               status      = [&](ui::Text text) {
      result = CacheResult::message(text);
      display();
    };
    auto enable = [&](BOOL on) {
      for (int id: {IDC_PRECOMPILE, IDC_CLEAR_CACHE}) EnableWindow(GetDlgItem(window_handle, id), on);
    };
    if (message_id == WM_COMMAND && (LOWORD(word_param) == IDC_PRECOMPILE || LOWORD(word_param) == IDC_CLEAR_CACHE)) {
      if (cache.busy()) return TRUE;
      bool compile = LOWORD(word_param) == IDC_PRECOMPILE;
      // Human-visible status polling only. Compilation and disk I/O run off the GUI thread.
      if (!SetTimer(window_handle, cache_timer, 100, nullptr)) {
        status({L"Could not start the timer.", L"无法创建状态计时器。", L"タイマーを開始できません。"});
        return TRUE;
      }
      if (!cache.start(compile, page())) {
        KillTimer(window_handle, cache_timer);
        status({L"Could not start the cache task.", L"无法启动缓存任务。", L"処理を開始できません。"});
        return TRUE;
      }
      enable(FALSE);
      status(
        compile ? ui::Text{L"Precompiling…", L"正在预编译…", L"事前コンパイル中…"}
                : ui::Text{L"Clearing cache…", L"正在清除缓存…", L"キャッシュ削除中…"}
      );
      return TRUE;
    }
    if (message_id == WM_TIMER && word_param == cache_timer) {
      if (!cache.poll(result)) return TRUE;
      KillTimer(window_handle, cache_timer);
      enable(TRUE);
      display();
      return TRUE;
    }
    auto* nm = message_id == WM_NOTIFY ? reinterpret_cast<NMHDR*>(long_param) : nullptr;
    if (nm && nm->idFrom == IDC_DOWNLOAD_LINKS && (nm->code == NM_CLICK || nm->code == NM_RETURN))
      return ui::open_download_link(window_handle, long_param) ? 0 : 1;

    return FALSE;
  }

  void update(int row) {
    auto key = config.key(row);
    if (!key) return;
    auto         code = key->get_key_code();
    auto         name = code >= 0 && code < std::ssize(names) ? names[static_cast<unsigned>(code)] : nullptr;
    std::wstring label(name ? name : L"");
    auto         number = std::to_wstring(key->get_pad_button());
    if (number.size() == 1) number.insert(0, 1, L'0');
    ListView_SetItemText(bindings, row, 1, label.data());
    ListView_SetItemText(bindings, row, 2, number.data());
  }

  void capture(int code) {
    int  row = ListView_GetNextItem(bindings, -1, LVNI_SELECTED);
    auto key = config.key(row);
    if (!key) return;
    if (code >= 0) {
      if (code >= std::ssize(names) || !names[static_cast<unsigned>(code)]) return;
      key->set_key_code(code);
    } else {
      auto index = SendMessageW(pad, CB_GETCURSEL, 0, 0);
      if (index < 0 || index >= engine::input::max_pads) return;
      int i = 0;
      while (i < 20
             && input.pad_button(static_cast<std::size_t>(index), static_cast<std::size_t>(i))
                  != platform::key_state::push)
        ++i;
      if (i == 20) return;
      key->set_pad_index(static_cast<int>(index));
      key->set_pad_button(i);
    }
    update(row);
    int next = (row + 1) % static_cast<int>(std::size(ui::actions));
    ListView_SetItemState(bindings, next, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    ListView_EnsureVisible(bindings, next, FALSE);
  }

  static LRESULT CALLBACK key_message(HWND wnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR context) {
    if (msg == WM_GETDLGCODE) return DLGC_WANTALLKEYS;
    if ((msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) && !(msg == WM_SYSKEYDOWN && wp == VK_F4)) {
      auto flags = static_cast<ULONG_PTR>(lp);
      if (!(flags & (1U << 30U))) {
        int code = static_cast<int>((flags >> 16U) & 127U);
        if (flags & (1U << 24U)) code |= 128;
        if (wp == VK_PAUSE) code = 0xc5;
        if (wp == VK_NUMLOCK) code = 0x45;
        reinterpret_cast<Dialog*>(context)->capture(code);
      }
      return 0;
    }
    return DefSubclassProc(wnd, msg, wp, lp);
  }

  void localize() {
    auto          window_handle = main;
    auto          dev = device, gfx = graphics.window_handle_, key = keys, opt = options;
    ui::Localizer local{language};
    local.menu(window_handle, ID_MENUITEM_MAIN_EXIT);
    local.tab_titles(tab);
    local.captions(window_handle, ui::main, {ID_BUTTON_EXECUTE, IDOK, IDCANCEL, IDC_LANGUAGE_LABEL});
    local.captions(
      dev,
      ui::device,
      {IDC_STYLE_LABEL,
       IDC_RADIO_FULLSCREEN,
       IDC_RADIO_WINDOW,
       IDC_SIZE_LABEL,
       IDC_RATE_LABEL,
       IDC_RADIO_FPS_AUTO,
       IDC_AUDIO_LABEL,
       IDC_MUTE}
    );
    local.captions(
      gfx,
      ui::graphics,
      {IDC_BACKEND_LABEL,
       IDC_BACKEND_AUTO,
       IDC_VSYNC,
       IDC_GPU_BOOST,
       IDC_QUALITY_LABEL,
       IDC_PRESET_LABEL,
       IDC_SAMPLING_LABEL,
       IDC_SCALING_LABEL,
       IDC_CAS}
    );
    local.combo(gfx, IDC_GPU, ui::gpu);
    local.combo(gfx, IDC_PRESET, ui::presets);
    local.combo(gfx, IDC_SPRITE_FILTER, ui::sampling);
    local.combo(gfx, IDC_FILTER, ui::filters);
    SetDlgItemTextW(key, IDC_PAD_LABEL, ui::columns[2][language].data());
    if (!IsWindowEnabled(GetDlgItem(key, IDC_COMBO_PADINDEX))) local.combo(key, IDC_COMBO_PADINDEX, {&ui::no_pad, 1});
    local.list(GetDlgItem(key, IDC_LIST_KEY), ui::columns, ui::actions);
    local.list(GetDlgItem(opt, IDC_LIST_OPTION), {&ui::tabs[3], 1}, ui::options);
    local.captions(
      opt, ui::maintenance, {IDC_CODEPAGE_LABEL, IDC_CACHE_LABEL, IDC_PRECOMPILE, IDC_CLEAR_CACHE, IDC_DOWNLOAD_LINKS}
    );
    local.combo(opt, IDC_CODEPAGE, ui::pages);
    display();
    if (::IsWindowVisible(window_handle))
      RedrawWindow(
        window_handle, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW
      );
  }

  void align() {
    auto window_handle = main, gfx = graphics.window_handle_, opt = options;
    ui::center_choice(GetDlgItem(window_handle, IDC_LANGUAGE), GetDlgItem(window_handle, IDOK));
    ui::center_choice(GetDlgItem(opt, IDC_CODEPAGE), GetDlgItem(opt, IDC_CODEPAGE_LABEL));
    for (auto [box, row]: {
           std::pair{          IDC_GPU,      IDC_GPU_LABEL},
           {       IDC_PRESET,   IDC_PRESET_LABEL},
           {IDC_SPRITE_FILTER, IDC_SAMPLING_LABEL},
           {       IDC_FILTER,  IDC_SCALING_LABEL}
    })
      ui::center_choice(GetDlgItem(gfx, box), GetDlgItem(gfx, row));
  }

  void load() {
    auto window_handle_ = device;
    for (auto size: {L"640x480", L"800x600", L"960x720", L"1280x960", L"1600x1200", L"1920x1440"})
      SendDlgItemMessageW(device, IDC_COMBO_WINDOWSIZE, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(size));
    CheckRadioButton(
      window_handle_,
      IDC_RADIO_FULLSCREEN,
      IDC_RADIO_WINDOW,
      config.get_screen_mode() == 0 ? IDC_RADIO_FULLSCREEN : IDC_RADIO_WINDOW
    );
    CheckRadioButton(window_handle_, IDC_RADIO_FPS_1, IDC_RADIO_FPS_AUTO, IDC_RADIO_FPS_1 + config.get_fps_type());
    SendDlgItemMessageW(device, IDC_COMBO_WINDOWSIZE, CB_SETCURSEL, config.get_window_size(), 0);
    CheckDlgButton(window_handle_, IDC_MUTE, config.graphics.at("mute") == "1");

    graphics.read_configuration(config);
    for (int i = 0; i < std::ssize(ui::actions); ++i) update(i);
    window_handle_ = options;
    auto list      = checks;
    SendDlgItemMessageW(
      window_handle_, IDC_CODEPAGE, CB_SETCURSEL, ui::index(ui::encodings, config.graphics.at("script_codepage")), 0
    );
    ListView_SetCheckState(list, 0, config.is_log_window());
    ListView_SetCheckState(list, 1, config.is_log_file());
    ListView_SetCheckState(list, 2, !config.is_mouse_visible());
    ListView_SetCheckState(list, 3, config.graphics.at("auto_update") == "1");
    ListView_SetCheckState(list, 4, config.graphics.at("disable_ime") == "1");
  }

  bool save() {
    auto window_handle_ = device;
    config.set_screen_mode(IsDlgButtonChecked(window_handle_, IDC_RADIO_FULLSCREEN) ? 0 : 1);
    if (int size = static_cast<int>(SendDlgItemMessageW(device, IDC_COMBO_WINDOWSIZE, CB_GETCURSEL, 0, 0)); size >= 0)
      config.set_window_size(size);
    for (int id = IDC_RADIO_FPS_1; id <= IDC_RADIO_FPS_AUTO; ++id)
      if (IsDlgButtonChecked(window_handle_, id)) config.set_fps_type(id - IDC_RADIO_FPS_1);
    config.graphics["mute"] = IsDlgButtonChecked(window_handle_, IDC_MUTE) ? "1" : "0";

    auto idx = SendMessageW(pad, CB_GETCURSEL, 0, 0);
    if (IsWindowEnabled(pad) && idx >= 0 && idx < engine::input::max_pads) config.set_pad_index(static_cast<int>(idx));
    config.graphics["ui_language"] = ui::languages[language];
    graphics.write_configuration(config);
    auto list                          = checks;
    config.graphics["script_codepage"] = ui::encodings[page()];
    config.set_log_window(ListView_GetCheckState(list, 0));
    config.set_log_file(ListView_GetCheckState(list, 1));
    config.set_mouse_visible(!ListView_GetCheckState(list, 2));
    config.graphics["auto_update"] = ListView_GetCheckState(list, 3) ? "1" : "0";
    config.graphics["disable_ime"] = ListView_GetCheckState(list, 4) ? "1" : "0";

    if (config.save_config_file()) return true;
    constexpr std::array heading{"Could not save settings", "无法保存设置", "設定を保存できません"};
    constexpr std::array message{
      "Check write access to config.dat and dnc_config.dat.",
      "请检查 config.dat 和 dnc_config.dat 的写入权限。",
      "config.dat と dnc_config.dat の書き込み権限を確認してください。"
    };
    constexpr std::array copy{"Copy Error", "复制错误", "エラーをコピー"};
    constexpr std::array close{"Close", "关闭", "閉じる"};
    engine::platform::show_error_dialog(
      {.title       = engine::text::to_utf8(ui::title[language]).value_or(""),
       .heading     = heading[language],
       .summary     = message[language],
       .owner_hwnd  = main,
       .copy_label  = copy[language],
       .close_label = close[language]}
    );
    return false;
  }

  void launch() {
    PROCESS_INFORMATION info_process{};
    STARTUPINFO         si{};
    si.cb                = sizeof(si);
    auto const directory = PathProperty::get_module_directory();
    auto       path      = directory + L"dnc.exe";
    if (GetFileAttributesW(engine::io::extended_path(path).c_str()) == INVALID_FILE_ATTRIBUTES) path = directory + L"th_dnh.exe";
    auto const res =
      CreateProcessW(engine::io::extended_path(path).c_str(), nullptr, nullptr, nullptr, FALSE, 0, nullptr, directory.c_str(), &si, &info_process);
    if (res == 0) {
      log.write("Execution failed.", engine::log::Level::error);
      return;
    }

    ::CloseHandle(info_process.hProcess);
    ::CloseHandle(info_process.hThread);
  }

  static INT_PTR CALLBACK route(HWND wnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto self = reinterpret_cast<Dialog*>(GetWindowLongPtrW(wnd, DWLP_USER));
    if (msg == WM_INITDIALOG) {
      self = reinterpret_cast<Dialog*>(lp);
      if (!self) return FALSE;
      SetWindowLongPtrW(wnd, DWLP_USER, lp);
      if (!self->main) {
        self->main = wnd;
        if (!self->initialize()) {
          EndDialog(wnd, 1);
          return FALSE;
        }
      }
      return TRUE;
    }
    if (!self) return FALSE;
    if (wnd == self->graphics.window_handle_) return self->graphics.message(wnd, msg, wp, lp);
    if (wnd == self->options) return self->cache_event(wnd, msg, wp, lp);
    return wnd == self->main ? self->event(msg, wp, lp) : FALSE;
  }

  void show_page() {
    auto page_id = TabCtrl_GetCurSel(tab);
    int  index   = 0;
    for (auto panel: {device, graphics.window_handle_, keys, options})
      ShowWindow(panel, page_id == index++ ? SW_SHOW : SW_HIDE);
  }

  bool initialize() {
    tab = GetDlgItem(main, IDC_TAB_MAIN);
    if (!tab) return false;
    auto instance  = GetModuleHandleW(nullptr);
    auto load_icon = [&](int cx, int cy) {
      return static_cast<HICON>(
        LoadImageW(instance, MAKEINTRESOURCEW(IDI_ICON), IMAGE_ICON, cx, cy, LR_DEFAULTCOLOR | LR_SHARED)
      );
    };
    if (auto big = load_icon(GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON)))
      SendMessageW(main, WM_SETICON, ICON_BIG, std::bit_cast<LPARAM>(big));
    if (auto small = load_icon(GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON)))
      SendMessageW(main, WM_SETICON, ICON_SMALL, std::bit_cast<LPARAM>(small));
    constexpr std::array ids{IDD_PANEL_DEVICE, IDD_PANEL_GRAPHICS, IDD_PANEL_KEY, IDD_PANEL_OPTION};
    std::array           fields{&device, &graphics.window_handle_, &keys, &options};
    for (int i = 0; i < std::ssize(ids); ++i) {
      TCITEMW item{};
      item.mask = TCIF_TEXT;
      std::wstring name(ui::tabs[i][0]);
      item.pszText = name.data();
      if (TabCtrl_InsertItem(tab, i, &item) < 0) return false;
      auto panel = CreateDialogParamW(
        GetModuleHandleW(nullptr), MAKEINTRESOURCEW(ids[i]), tab, route, reinterpret_cast<LPARAM>(this)
      );
      if (!panel) return false;
      *fields[i] = panel;
    }
    RECT bounds{};
    if (!GetClientRect(tab, &bounds)) return false;
    TabCtrl_AdjustRect(tab, FALSE, &bounds);
    for (auto field: fields)
      if (!MoveWindow(*field, bounds.left, bounds.top, bounds.right - bounds.left, bounds.bottom - bounds.top, FALSE))
        return false;
    if (!graphics.initialize()) return false;
    bindings = GetDlgItem(keys, IDC_LIST_KEY);
    pad      = GetDlgItem(keys, IDC_COMBO_PADINDEX);
    checks   = GetDlgItem(options, IDC_LIST_OPTION);
    ListView_SetExtendedListViewStyle(bindings, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
    ListView_SetExtendedListViewStyle(checks, LVS_EX_FULLROWSELECT | LVS_EX_CHECKBOXES);
    if (!GetClientRect(bindings, &bounds)) return false;
    int width = bounds.right, action = static_cast<int>(width * 36LL / 100),
        keyboard = static_cast<int>(width * 34LL / 100);
    if (
      !populate(bindings, std::size(ui::actions), std::array{action, keyboard, width - action - keyboard})
      || !SetWindowSubclass(bindings, key_message, 1, reinterpret_cast<DWORD_PTR>(this))
      || !GetClientRect(checks, &bounds)
      || !populate(checks, std::size(ui::options), std::array<int, 1>{bounds.right})
    )
      return false;
    if (!pads.initialize()) log.write("SDL gamepad initialization failed", engine::log::Level::warn);
    for (auto name: {L"English", L"简体中文", L"日本語"})
      if (SendDlgItemMessageW(main, IDC_LANGUAGE, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name)) < 0) return false;
    language = ui::index(ui::languages, config.graphics.at("ui_language"));
    SendDlgItemMessageW(main, IDC_LANGUAGE, CB_SETCURSEL, language, 0);
    int count = static_cast<int>(std::min<std::size_t>(pads.count(), engine::input::max_pads));
    for (int i = 0; i < count; ++i) {
      auto label = std::to_wstring(i + 1) + L" : " + engine::text::from_utf8(pads.name(i)).value_or(L"?");
      if (SendMessageW(pad, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str())) < 0) return false;
    }
    if (!count) EnableWindow(pad, FALSE);
    localize();
    SendMessageW(pad, CB_SETCURSEL, std::clamp(config.get_pad_index(), 0, std::max(0, count - 1)), 0);
    load();
    show_page();
    align();
    if (GetWindowRect(main, &bounds)) {
      auto x = (GetSystemMetrics(SM_CXSCREEN) - (bounds.right - bounds.left)) / 2;
      auto y = (GetSystemMetrics(SM_CYSCREEN) - (bounds.bottom - bounds.top)) / 2;
      SetWindowPos(main, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
    }
    log.write("Application initialized.");
    return SetTimer(main, 1, 10, nullptr) != 0;
  }

  INT_PTR event(UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_DPICHANGED) PostMessageW(main, align_choices_message, 0, 0);
    if (msg == align_choices_message) {
      align();
      return TRUE;
    }
    if (msg == WM_TIMER && wp == 1) {
      if (GetForegroundWindow() == main) {
        SDL_Event ev{};
        while (SDL_PollEvent(&ev)) input.consume(ev, pads);
        pads.poll(input);
        input.commit_frame();
        if (IsWindowVisible(keys)) capture(-1);
      }
      return TRUE;
    }
    if (msg == WM_NOTIFY && lp && reinterpret_cast<NMHDR*>(lp)->code == TCN_SELCHANGE) {
      show_page();
      return TRUE;
    }
    if (msg == WM_COMMAND && LOWORD(wp) == IDC_LANGUAGE && HIWORD(wp) == CBN_SELCHANGE) {
      auto index = SendDlgItemMessageW(main, IDC_LANGUAGE, CB_GETCURSEL, 0, 0);
      if (index >= 0 && index < std::ssize(ui::languages)) {
        language = static_cast<int>(index);
        localize();
      }
      return TRUE;
    }
    if (msg != WM_CLOSE && msg != WM_COMMAND) return FALSE;
    if (cache.busy()) return TRUE;
    switch (msg == WM_CLOSE ? IDCANCEL : LOWORD(wp)) {
    case IDOK:
    case ID_BUTTON_EXECUTE:
      if (!save()) return TRUE;
      if (LOWORD(wp) == ID_BUTTON_EXECUTE) launch();
      [[fallthrough]];
    case ID_MENUITEM_MAIN_EXIT:
    case IDCANCEL             : EndDialog(main, 0); return TRUE;
    default                   : return FALSE;
    }
  }
};

int cli(Configuration& config, std::span<std::wstring const> tokens) {
  auto& options = config.graphics;
  if (tokens.size() == 1) {
    auto const& token = tokens.front();
    if (token == L"--precompile-cache" || token == L"--clear-cache") {
      CacheJob        job;
      ui::CacheResult result{};
      if (!job.start(token == L"--precompile-cache", ui::index(ui::encodings, options.at("script_codepage")))) return 1;
      while (!job.poll(result)) Sleep(10);
      auto detail = engine::text::to_utf8(result.status[ui::index(ui::languages, options.at("ui_language"))])
                      .value_or("Cache operation failed");
      return emit_line(STD_OUTPUT_HANDLE, std::string(result.success ? "cache ok=1\n" : "cache ok=0\n") + detail + "\n")
              && result.success
             ? 0
             : 1;
    }
    if (token == L"--list-backends") {
      for (auto const& choice: engine::config::choices()) {
        auto name = engine::text::to_utf8(choice.name);
        if (!name || !emit_line(STD_OUTPUT_HANDLE, *name + (choice.available ? "=1\n" : "=0\n"))) return 1;
      }
      return 0;
    }
    auto print = [&](std::initializer_list<char const*> fields) {
      std::string line;
      for (auto field: fields) {
        if (!line.empty()) line += ' ';
        line += field;
        line += '=';
        line += options.at(field);
      }
      auto const emit = token == L"--get-options" || token == L"--get-ime" ? emit_bytes : emit_line;
      return emit(STD_OUTPUT_HANDLE, line + "\n") ? 0 : 1;
    };
    if (token == L"--get-options") return print({"ui_language", "script_codepage"});
    if (token == L"--get-ime") return print({"disable_ime"});
    if (token == L"--get-mute") return print({"mute"});
    if (token == L"--get-display") return print({"vsync", "gpu"});
    if (token == L"--get-graphics")
      return print({"sprite_filter", "filter", "cas", "cas_sharpness", "fxaa", "fxaa_strength", "gpu_boost"});
    if (token == L"--get-backend") return print({"backend"});
  }
  for (std::wstring_view arg: tokens) {
    auto pos = arg.find(L'=');
    if (
      !arg.starts_with(L"--")
      || pos == arg.npos
      || pos < 3
      || arg.find_first_not_of(L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.=") != arg.npos
    )
      return 2;
    std::string key(std::from_range, arg.substr(2, pos - 2)), setting(std::from_range, arg.substr(pos + 1));
    if (key == "disable-ime") key = "disable_ime";
    if (!options.contains(key) || !engine::config::valid(key, setting)) return 2;
    if (key == "backend" && !std::ranges::any_of(engine::config::choices(), [&](auto const& choice) {
      return choice.available && choice.name == arg.substr(pos + 1);
    }))
      return 2;
    options.at(key) = setting;
  }
  return config.save_config_file(true) ? 0 : 1;
}
}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, LPWSTR args, int) {
  auto tokens = engine::text::split_command_line(args ? args : L"");
  if (!tokens) return 2;
  auto root = PathProperty::get_module_directory();
  if (root.empty()) return 1;
  Configuration config(root);
  if (!tokens->empty()) return cli(config, *tokens);
  INITCOMMONCONTROLSEX controls{
    sizeof(controls), ICC_STANDARD_CLASSES | ICC_TAB_CLASSES | ICC_LISTVIEW_CLASSES | ICC_BAR_CLASSES | ICC_LINK_CLASS
  };
  if (!InitCommonControlsEx(&controls)) return 1;
  engine::log::FileLog log;
  if (config.is_log_file() && !log.open(root + PathProperty::get_module_name() + L".log"))
    OutputDebugStringW(L"Config log unavailable");
  log.write("Initializing application.");
  Dialog dialog(config, log);
  auto   code = DialogBoxParamW(
    instance, MAKEINTRESOURCEW(IDD_DIALOG_MAIN), nullptr, Dialog::route, reinterpret_cast<LPARAM>(&dialog)
  );
  if (code != 0) log.write("Config dialog creation failed", engine::log::Level::error);
  log.write("Finalizing application.");
  log.write("Application finalized.");
  return code == 0 ? 0 : 1;
}
