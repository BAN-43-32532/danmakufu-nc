module dnc.engine.platform;
import std;

namespace engine::platform {
auto default_error_title() noexcept -> std::string_view { return "dnc " DNC_ENGINE_VERSION; }

auto format_error_clipboard(ErrorDialogSpec const& spec) -> std::string {
  std::string result{spec.title.empty() ? default_error_title() : spec.title};
  for (auto part: {spec.heading, spec.summary, spec.details})
    if (!part.empty()) result.append("\r\n\r\n").append(part);
  if (!spec.log_path.empty()) result.append("\r\n\r\nLog: ").append(spec.log_path);
  result.append("\r\n\r\ndnc " DNC_ENGINE_VERSION " (" DNC_GIT_COMMIT ", " DNC_BUILD_CONFIG ")");
  return result;
}
}  // namespace engine::platform
