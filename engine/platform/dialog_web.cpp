module dnc.engine.platform;
import std;
import dnc.vendor.sdl;

namespace engine::platform {
auto show_script_dialog(ScriptDialog request) -> int {
  auto const title = std::string{request.title.empty() ? "dnc" : request.title};
  auto const body  = std::string{request.body};
  SDL_Log("%s: %s", title.c_str(), body.c_str());
  return 0;
}

auto show_error_dialog(ErrorDialogSpec const& spec) -> DialogAction {
  if (spec.headless) return DialogAction::suppressed;
  auto const report = format_error_clipboard(spec);
  SDL_Log("%s", report.c_str());
  return DialogAction::closed;
}
}  // namespace engine::platform
