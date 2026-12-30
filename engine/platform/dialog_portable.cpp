module dnc.engine.platform;
import std;
import dnc.vendor.sdl;

namespace engine::platform {
namespace { constexpr std::string_view default_title{"dnc"}; }  // namespace

auto format_error_clipboard(ErrorDialogSpec const& spec) -> std::string {
  std::string result(spec.title.empty() ? default_title : spec.title);
  for (auto part: {spec.heading, spec.summary, spec.details})
    if (!part.empty()) result.append("\r\n\r\n").append(part);
  if (!spec.log_path.empty()) result.append("\r\n\r\nLog: ").append(spec.log_path);
  return result;
}

auto show_script_dialog(ScriptDialog request) -> int {
  auto const title = std::string{request.title.empty() ? default_title : request.title};
  auto const body  = std::string{request.body};
#ifdef __EMSCRIPTEN__
  SDL_Log("%s: %s", title.c_str(), body.c_str());
  return 0;
#else
  auto const                              type = request.flags & 15u;
  std::array<SDL_MessageBoxButtonData, 3> buttons{};
  int                                     count{};
  auto const                              append = [&](int id, char const* label) {
    auto const flags =
      ((request.flags >> 8u) & 3u) == static_cast<unsigned>(count) ? sdl::messagebox_button_returnkey_default : 0u;
    buttons[static_cast<std::size_t>(count++)] = {flags, id, label};
  };
  if (type == 3 || type == 4) {
    append(6, "Yes");
    append(7, "No");
  } else if (type == 2) {
    append(3, "Abort");
    append(4, "Retry");
    append(5, "Ignore");
  } else if (type == 5) append(4, "Retry");
  else append(1, "OK");
  if (type == 1 || type == 3 || type == 5) append(2, "Cancel");
  int                      selected{};
  SDL_MessageBoxData const box{0, nullptr, title.c_str(), body.c_str(), count, buttons.data(), nullptr};
  return SDL_ShowMessageBox(&box, &selected) ? selected : 0;
#endif
}

auto show_error_dialog(ErrorDialogSpec const& spec) -> DialogAction {
  if (spec.headless) return DialogAction::suppressed;
  auto const report = format_error_clipboard(spec);
#ifdef __EMSCRIPTEN__
  SDL_Log("%s", report.c_str());
#else
  auto const               title   = std::string{spec.title.empty() ? default_title : spec.title};
  auto const               copy    = std::string{spec.copy_label.empty() ? "Copy Error" : spec.copy_label};
  auto const               close   = std::string{spec.close_label.empty() ? "Close" : spec.close_label};
  auto const               buttons = std::to_array<SDL_MessageBoxButtonData>({
    {                                                                                  0, 1,  copy.c_str()},
    {sdl::messagebox_button_returnkey_default | sdl::messagebox_button_escapekey_default, 2, close.c_str()}
  });
  int                      selected{};
  SDL_MessageBoxData const box{
    sdl::messagebox_error, spec.owner, title.c_str(), report.c_str(), 2, buttons.data(), nullptr
  };
  if (SDL_ShowMessageBox(&box, &selected) && selected == 1) SDL_SetClipboardText(report.c_str());
#endif
  return DialogAction::closed;
}
}  // namespace engine::platform
