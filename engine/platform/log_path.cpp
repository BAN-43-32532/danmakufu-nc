module dnc.engine.core.log;
import std;

namespace ranges = std::ranges;
namespace views = std::views;

namespace engine::log {
auto path_prefix_matches(std::string_view value, std::string_view base) -> bool;

auto sanitize_path(LogPath target) -> std::string {
  auto const [path, root] = target;
  // Only lexical reduction is needed. Do not consult the process working directory
  // or pull the filesystem and locale backends into the configuration utility.
  auto normalize          = [](std::string_view input) {
    std::string text(input);
    ranges::replace(text, '\\', '/');
    std::string_view rest(text);
    bool const       unc = rest.starts_with("//");
    std::string      result;
    if (unc) result = "//";
    else if (rest.size() > 1 && rest[1] == ':') {
      result = rest.substr(0, 2);
      rest.remove_prefix(2);
      if (rest.starts_with('/')) result += '/';
    } else if (rest.starts_with('/')) result = "/";
    auto const                    boundary = result.size();
    std::vector<std::string_view> parts;
    for (auto part: rest | views::split('/')) {
      std::string_view name(part);
      if (name.empty() || name == ".") continue;
      if (name == "..") {
        if (parts.size() > (unc ? 2u : 0u) && parts.back() != "..") parts.pop_back();
        else if (!boundary) parts.push_back(name);
      } else parts.push_back(name);
    }
    for (auto part: parts) {
      if (result.size() > boundary) result += '/';
      result.append(part);
    }
    if (!result.empty() && rest.ends_with('/') && !result.ends_with('/')) result += '/';
    return result;
  };
  auto value = normalize(path);
  auto base  = normalize(root);
  while (base.size() > 1 && base.ends_with('/')) base.pop_back();
  auto matches = [&] {
    if (base.empty() || base.size() > value.size()) return false;
    return path_prefix_matches(value, base);
  };
  if (matches()) {
    if (value.size() == base.size()) return ".";
    if (value[base.size()] == '/') return value.substr(base.size() + 1);
  }
  if (value.starts_with('/') || (value.size() > 1 && value[1] == ':') || value.starts_with("../") || value == "..") {
    if (
      (path.starts_with("//") || path.starts_with("\\\\"))
      && ranges::count(value, '/') < (value.starts_with("//") ? 4 : 3)
    )
      return "<external>";
    auto file = value.substr(value.find_last_of("/:") + 1);
    if (file.empty() || file == "..") return "<external>";
    return "<external>/" + file;
  }
  return value;
}

// Legacy diagnostics can embed paths in brackets, quotes or nested compiler messages.
auto sanitize_message(std::string_view message, std::string_view root) -> std::string {
  std::string result;
  std::size_t start{};
  for (std::size_t i = 0; i + 2 < message.size(); ++i) {
    auto       slash  = [](char c) { return c == '/' || c == '\\'; };
    auto const letter = [](char ch) { return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z'); };
    auto const drive  = letter(message[i])
                     && message[i + 1] == ':'
                     && slash(message[i + 2])
                     && (!i || (!letter(message[i - 1]) && !(message[i - 1] >= '0' && message[i - 1] <= '9')))
                     && message.substr(i + 1, 3) != "://";
    if (!drive && !(slash(message[i]) && slash(message[i + 1]) && (!i || message[i - 1] != ':'))) continue;
    auto end = message.find_first_of("\r\n]\"'<>|", i);
    if (end == std::string_view::npos) end = message.size();
    result.append(message.substr(start, i - start))
      .append(sanitize_path(LogPath{.path = message.substr(i, end - i), .root = root}));
    start = end;
    i     = end - 1;
  }
  result.append(message.substr(start));
  return result;
}
}  // namespace engine::log
