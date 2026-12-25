module;
#ifdef _WIN32
#  include <version>  // Initialize libstdc++ outside the Windows SDK extern C block.
#  include <windows.h>
#endif

module dnc.engine.core.log;
import std;

namespace engine::log {
auto sanitize_path(WideLogPath target) -> std::wstring {
  auto const [path, root] = target;
  // Only lexical reduction is needed. Do not consult the process working directory
  // or pull the filesystem and locale backends into the configuration utility.
  auto normalize          = [](std::wstring_view input) {
    std::wstring text(input);
    std::ranges::replace(text, L'\\', L'/');
    std::wstring_view rest(text);
    bool const        unc = rest.starts_with(L"//");
    std::wstring      result;
    if (unc) result = L"//";
    else if (rest.size() > 1 && rest[1] == L':') {
      result = rest.substr(0, 2);
      rest.remove_prefix(2);
      if (rest.starts_with(L'/')) result += L'/';
    } else if (rest.starts_with(L'/')) result = L"/";
    auto const                     boundary = result.size();
    std::vector<std::wstring_view> parts;
    for (auto part: rest | std::views::split(L'/')) {
      std::wstring_view name(part);
      if (name.empty() || name == L".") continue;
      if (name == L"..") {
        if (parts.size() > (unc ? 2u : 0u) && parts.back() != L"..") parts.pop_back();
        else if (!boundary) parts.push_back(name);
      } else parts.push_back(name);
    }
    for (auto part: parts) {
      if (result.size() > boundary) result += L'/';
      result.append(part);
    }
    if (!result.empty() && rest.ends_with(L'/') && !result.ends_with(L'/')) result += L'/';
    return result;
  };
  auto value = normalize(path);
  auto base  = normalize(root);
  while (base.size() > 1 && base.ends_with(L'/')) base.pop_back();
  auto matches = [&] {
    if (base.empty() || base.size() > value.size()) return false;
#ifdef _WIN32
    if (base.size() > std::size_t(std::numeric_limits<int>::max())) return false;
    return CompareStringOrdinal(value.data(), int(base.size()), base.data(), int(base.size()), TRUE) == CSTR_EQUAL;
#else
    return value.starts_with(base);
#endif
  };
  if (matches()) {
    if (value.size() == base.size()) return L".";
    if (value[base.size()] == L'/') return value.substr(base.size() + 1);
  }
  if (
    value.starts_with(L'/') || (value.size() > 1 && value[1] == L':') || value.starts_with(L"../") || value == L".."
  ) {
    if (
      (path.starts_with(L"//") || path.starts_with(L"\\\\"))
      && std::ranges::count(value, L'/') < (value.starts_with(L"//") ? 4 : 3)
    )
      return L"<external>";
    auto file = value.substr(value.find_last_of(L"/:") + 1);
    if (file.empty() || file == L"..") return L"<external>";
    return L"<external>/" + file;
  }
  return value;
}

// Legacy diagnostics can embed paths in brackets, quotes or nested compiler messages.
auto sanitize_message(std::wstring_view message, std::wstring_view root) -> std::wstring {
  std::wstring result;
  std::size_t  start{};
  for (std::size_t i = 0; i + 2 < message.size(); ++i) {
    auto slash = [](wchar_t c) { return c == L'/' || c == L'\\'; };
    if (
      !(message[i + 1] == L':' && slash(message[i + 2]))
      && !(slash(message[i]) && slash(message[i + 1]) && (!i || message[i - 1] != L':'))
    )
      continue;
    auto end = message.find_first_of(L"\r\n]\"'<>|", i);
    if (end == std::wstring_view::npos) end = message.size();
    result.append(message.substr(start, i - start))
      .append(sanitize_path(WideLogPath{.path = message.substr(i, end - i), .root = root}));
    start = end;
    i     = end - 1;
  }
  result.append(message.substr(start));
  return result;
}
}  // namespace engine::log
