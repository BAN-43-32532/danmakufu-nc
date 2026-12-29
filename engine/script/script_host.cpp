module;
#include <version>
#include <windows.h>
module dnc.engine.script.client;
import std;
import dnc.engine.core.directory;
import dnc.engine.core.type;
import dnc.engine.core.utility;

namespace engine::runtime {
auto client_thread_id() noexcept -> std::uint64_t { return GetCurrentThreadId(); }

auto local_datetime() -> std::wstring {
  SYSTEMTIME date{};
  GetLocalTime(&date);
  return std::format(
    L"{:04}{:02}{:02}{:02}{:02}{:02}", date.wYear, date.wMonth, date.wDay, date.wHour, date.wMinute, date.wSecond
  );
}

auto script_listing(std::wstring const& dir, bool directories) -> std::vector<std::wstring> {
  std::vector<std::wstring> result;
  WIN32_FIND_DATAW          data{};
  auto                      handle = FindFirstFileW(io::extended_path(dir + L"*.*").c_str(), &data);
  if (handle == INVALID_HANDLE_VALUE) return result;
  std::unique_ptr<void, decltype(&FindClose)> search{handle, FindClose};
  do {
    std::wstring_view name = data.cFileName;
    if (
      name == L"."
      || name == L".."
      || static_cast<bool>(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != directories
    )
      continue;
    result.emplace_back(dir + data.cFileName);
    if (directories) result.back() += L'\\';
  } while (FindNextFileW(search.get(), &data));
  if (GetLastError() != ERROR_NO_MORE_FILES || !FindClose(search.release())) return {};
  return result;
}

namespace {
auto disk_name(std::wstring path) -> std::wstring {
  if (script::CompiledScript::directory().empty() || path.empty() || path.find_first_of(L"*?") != path.npos)
    return path;
  WIN32_FIND_DATAW info{};
  auto             h = FindFirstFileW(io::extended_path(path).c_str(), &info);
  if (h == INVALID_HANDLE_VALUE) return path;
  if (!FindClose(h)) return path;
  auto const sep   = path.find_last_of(L"/\\");
  auto const start = sep == path.npos ? 0 : sep + 1;
  if (CompareStringOrdinal(path.c_str() + start, -1, info.cFileName, -1, TRUE) == CSTR_EQUAL)
    path.replace(start, path.npos, info.cFileName);
  return path;
}
}  // namespace

auto ScriptUnit::build(ScriptBuild request) -> bool {
  script::Cache cache;
  cache.times = request.times;
  if (!path_.empty() && !script::CompiledScript::directory().empty()) {
    cache.directory = script::CompiledScript::directory();
    cache.key       = request.digest;
    cache.manifest  = request.manifest;
  }
  auto program = std::make_unique<Code>(request.hooks);
  // Preserve a failed compilation for line diagnostics. Only a manifest miss requests source expansion.
  if (
    !program->compile(request.types, source_, request.functions, std::move(cache), request.dialect) && !program->error()
  )
    return false;
  program_ = std::move(program);
  return true;
}

ScriptHost::ScriptHost(VfsHost* files): files_(files), root_(utility::PathProperty::get_module_directory()) {}

auto ScriptHost::operator()(std::wstring const& path, std::optional<unsigned> size)
  -> std::expected<script::IncludeInput, script::ReadError> {
  using script::ReadError;
  if (!files_) return std::unexpected(ReadError::missing);
  if (size)
    if (auto hit = files_->cached(io::utf8_path(path), *size, batch_)) return script::IncludeInput{{}, *hit, *size};
  auto file = files_->include(io::utf8_path(path), size ? ReadMode::digest : ReadMode::normalized, batch_);
  if (!file) return std::unexpected(file.error() == error::invalid_stream ? ReadError::encoding : ReadError::missing);
  if (size && file->size != *size) return std::unexpected(ReadError::missing);
  return script::IncludeInput{
    .normalized = std::move(file->bytes), .digest = file->hash, .size = file->size, .utf16_source = file->utf16_source
  };
}

auto ScriptHost::callbacks() & -> script::IncludeCallbacks {
  static constexpr auto canonical = [](std::wstring path) {
    return utility::PathProperty::get_unique(std::move(path));
  };
  return {*this, canonical, disk_name, root_};
}

auto
ScriptHost::verify(script::Compilation const& compilation, script::SourceStamp const& stamp, std::wstring const& path)
  -> bool {
  if (!files_) return false;
  auto const ticket = files_->catalog().ticket();
  auto       digest = files_->cached(io::utf8_path(path), stamp.root_size, batch_);
  return digest && compilation.verify(stamp, callbacks(), *digest) && files_->catalog().valid(ticket);
}

auto ScriptHost::expand(
  script::SourceStamp&    stamp,
  script::Compilation&    compilation,
  script::LineMap&        lines,
  ExpansionRequest const& request
) -> std::expected<std::vector<char>, script::IncludeError> {
  auto result = script::IncludeExpander::expand(
    callbacks(),
    request.path,
    request.source,
    lines,
    request.cache,
    request.profile,
    compilation.force_text,
    stamp.converted_root,
    request.scope
  );
  if (!result) return std::unexpected(std::move(result.error()));
  stamp.used_fallback = result->used_fallback;
  compilation.hit     = result->manifest_hit;
  compilation.digest  = result->dependencies.digest;
  if (request.retain) {
    stamp.root_lines   = result->root_lines;
    stamp.seed         = result->seed;
    stamp.dependencies = std::move(result->dependencies);
  }
  return std::move(result->source);
}

auto source_error(script::LineMap const& lines, int line, std::wstring_view message, std::wstring_view source)
  -> std::wstring {
  auto entry    = lines.lookup(line);
  auto original = static_cast<std::int64_t>(entry.line_end_original) - entry.line_end + line;
  return std::format(
    L"{}\r\n{} \r\n{} line(行)={}\r\n\r\n↓\r\n{}\r\n～～～",
    message,
    entry.path,
    utility::PathProperty::get_file_name(entry.path),
    original,
    source
  );
}

auto read_common(record::RecordBuffer const& record, script::TypeRegistry& types, bool replay, bool typed)
  -> result<CommonFields> {
  CommonFields values;
  using Entry = record::RecordEntry;
  for (auto const& key: record.get_key_list()) {
    auto size_key = key + "_size";
    if (!typed && !record.is_exists(size_key)) {
      if (replay && (!key.ends_with("_size") || !record.is_exists(key.substr(0, key.size() - 5))))
        return std::unexpected{error::invalid_stream};
      continue;
    }
    auto* entry = record.get_entry(key);
    if (!entry || entry->type != Entry::TYPE_UNKNOWN) return std::unexpected{error::invalid_stream};
    if (!typed) {
      if (record.get_entry_size(size_key) != sizeof(int) || record.get_entry_type(size_key) != Entry::TYPE_INTEGER)
        return std::unexpected{error::invalid_stream};
      auto const size = record.get_record_as_integer(size_key);
      if (size < 0 || size != entry->buffer.get_size()) return std::unexpected{error::invalid_stream};
    }
    auto array_type = [&](script::Value const& cell) -> void* {
      return types.get_array_type(script::ScriptValue::from_cell(cell).get_type());
    };
    auto item = script::ScriptValue::from_cell(
      script::decode_record(std::as_bytes(entry->buffer.bytes()), {types.get_string_type(), array_type}, typed)
    );
    if (!item.has_data()) return std::unexpected{error::invalid_stream};
    item.publish();
    values[key] = std::move(item);
  }
  return values;
}
}  // namespace engine::runtime
