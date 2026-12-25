module;
#include <version>
#include <windows.h>
module dnc.engine.session.vfs_host;
import std;
import dnc.engine.core.type;
import dnc.engine.script;
import dnc.engine.script.host;

namespace engine::runtime {
namespace {
auto identity(std::wstring const& path) -> FileIdentity {
  auto h = CreateFileW(
    io::extended_path(path).c_str(),
    FILE_READ_ATTRIBUTES,
    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
    nullptr,
    OPEN_EXISTING,
    0,
    nullptr
  );
  if (h == INVALID_HANDLE_VALUE) return {};
  FILE_BASIC_INFO            basic{};
  BY_HANDLE_FILE_INFORMATION file{};
  bool const                 ok =
    GetFileInformationByHandle(h, &file) && GetFileInformationByHandleEx(h, FileBasicInfo, &basic, sizeof basic);
  if (!CloseHandle(h) || !ok) return {};
  return {
    (std::uint64_t{file.nFileIndexHigh} << 32u) | file.nFileIndexLow,
    static_cast<std::uint64_t>(basic.ChangeTime.QuadPart),
    static_cast<std::uint64_t>(basic.LastWriteTime.QuadPart),
    (std::uint64_t{file.nFileSizeHigh} << 32u) | file.nFileSizeLow,
    file.dwVolumeSerialNumber
  };
}

auto matches(content::Fingerprint const& old, FileIdentity const& now) -> bool {
  return now.valid()
      && old.volume == now.volume
      && old.index == now.index
      && old.change == now.change
      && old.write == now.write
      && (old.archived || old.length == now.length);
}
}  // namespace

auto IncludeBatch::inspect(std::wstring const& path, bool archived) -> FileIdentity {
  if (!archived) return identity(path);
  auto [it, added] = archives.try_emplace(path);
  if (added) it->second = identity(path);
  return it->second;
}

auto ResourceReader::open() -> bool {
  close();
  if (entry_.size > std::numeric_limits<int>::max()) return false;
  auto data = entry_.open();
  if (!data) return false;
  bytes_ = std::move(*data);
  return true;
}

auto ResourceReader::size() const noexcept -> int {
  if (entry_.size > std::numeric_limits<int>::max()) return -1;
  return static_cast<int>(entry_.size);
}

void VfsHost::bind(jobs::JobSystem& jobs, vfs::FileSystem& files, content::Catalog* catalog) {
  std::shared_ptr<jobs::JobSystem> previous;
  {
    std::scoped_lock lock(gate_);
    if (closed_ || switching_ || (fallback_ && fallback_->is_loading_thread())) return;
    if (!fallback_) {
      jobs_    = &jobs;
      files_   = &files;
      catalog_ = catalog ? catalog : &local_;
      ++epoch_;
      return;
    }
    switching_ = true;
    previous   = std::move(fallback_);
    draining_  = previous.get();
    if (previous) jobs_ = nullptr;
  }
  if (previous) {
    previous->wait_loading_idle();
    previous->stop();
  }
  {
    std::scoped_lock lock(gate_);
    draining_  = nullptr;
    switching_ = false;
    switching_.notify_all();
    if (closed_) return;
    jobs_    = &jobs;
    files_   = &files;
    catalog_ = catalog ? catalog : &local_;
    ++epoch_;
  }
}

auto VfsHost::mount(std::wstring const& path, std::wstring& conflict, std::uint64_t* confirmed) -> result<bool> {
  auto const before = epoch();
  auto       target = mounts();
  if (target.files.is_mounted(io::utf8_path(path))) {
    if (confirmed) *confirmed = before;
    return false;
  }
  std::string duplicate;
  auto result = target.files.mount(io::utf8_path(path), &duplicate);
  conflict = io::native_path(duplicate);
  if (result && *result) {
    target.catalog.change([] { return true; });
    ++epoch_;
  }
  if (result && confirmed) *confirmed = epoch();
  return result;
}

void VfsHost::unmount(std::wstring const& path) {
  auto target = mounts();
  if (target.files.unmount(io::utf8_path(path))) target.catalog.change([] { return true; });
  ++epoch_;
}

void VfsHost::clear() {
  auto target = mounts();
  if (target.files.clear()) target.catalog.change([] { return true; });
  ++epoch_;
}

auto VfsHost::resolve(std::wstring const& path) const -> result<ResourceReader> { return resolve(mounts(), path); }

auto VfsHost::resolve(Mounts target, std::wstring const& path) const -> result<ResourceReader> {
  if (path.empty()) return std::unexpected(error::invalid_argument);

  std::uint64_t ticket{};
  auto          e = target.catalog.resolve(target.files, path, root_, ticket);
  if (!e) return std::unexpected(e.error());
  if (!target.catalog.valid(ticket)) return std::unexpected(error::invalid_handle);
  return ResourceReader(std::move(*e), ticket);
}

auto VfsHost::open(std::wstring const& path) const -> result<ByteSource> {
  if (path.empty()) return std::unexpected(error::invalid_argument);
  return mounts().files.open(io::utf8_path(path), io::utf8_path(root_));
}

auto VfsHost::cached(std::wstring const& path, unsigned length, IncludeBatch& batch) const
  -> std::optional<std::uint64_t> {
  auto                         target = mounts();
  std::optional<std::uint64_t> hit;
  if (!target.catalog.lookup(path, [&](auto const& old) {
    if (old.length != length || (old.archived && io::file_size(path))) return false;
    if (!matches(old, batch.inspect(old.backing, old.archived))) return false;
    hit = old.hash;
    return true;
  }))
    return {};
  return hit;
}

auto VfsHost::include(std::wstring const& path, ReadMode mode, IncludeBatch& batch) const -> result<IncludeFile> {
  auto target = mounts();
  auto reader = resolve(target, path);
  if (!reader || reader->size() < 0) return std::unexpected(error::read_failed);
  auto const  length = static_cast<unsigned>(reader->size());
  auto const  id     = batch.inspect(reader->backing(), reader->archived());
  IncludeFile out;
  out.size = length;
  if (mode != ReadMode::raw && target.catalog.lookup(path, [&](auto const& old) {
    if (
      old.length != length
      || old.backing != reader->backing()
      || old.archived != reader->archived()
      || !matches(old, id)
    )
      return false;
    if (mode == ReadMode::normalized) {
      if (old.normalized.empty()) return false;
      out.bytes = old.normalized;
    }
    out.utf16_source = old.utf16_source;
    out.hash = old.hash;
    return true;
  }) && target.catalog.valid(reader->ticket()))
    return out;
  if (!reader->open()) return std::unexpected(error::read_failed);
  std::vector<char> bytes(length);
  if (reader->read(std::as_writable_bytes(std::span(bytes))) != length) return std::unexpected(error::read_failed);
  out.utf16_source = std::string_view(bytes.data(), bytes.size()).starts_with("\xff\xfe");
  out.hash = script::fingerprint(std::as_bytes(std::span(bytes)));
  if (mode == ReadMode::raw) out.bytes = std::move(bytes);
  else if (mode == ReadMode::normalized) {
    out.bytes = script::IncludeExpander::normalize(bytes);
    if (out.bytes.empty()) return std::unexpected(error::invalid_stream);
  }
  if (!target.catalog.valid(reader->ticket())) return std::unexpected(error::invalid_handle);
  if (id.valid()) {
    if (id != identity(reader->backing())) return std::unexpected(error::read_failed);
    content::Fingerprint stamp{
      id.index, id.change, id.write, out.hash, id.volume, length, {}, reader->backing(), reader->archived()
    };
    stamp.utf16_source = out.utf16_source;
    if (mode == ReadMode::normalized) stamp.normalized = out.bytes;
    if (!target.catalog.publish(reader->ticket(), path, std::move(stamp)))
      return std::unexpected(error::invalid_handle);
  }
  return out;
}

void VfsHost::subscribe(void const* key) {
  std::scoped_lock lock(gate_);
  if (key && !closed_ && !listeners_.contains(key)) listeners_.emplace(key, std::make_unique<Registration>());
}

void VfsHost::unsubscribe(void const* key) {
  std::shared_ptr<Registration> token;
  bool                          self{};
  {
    std::scoped_lock lock(gate_);
    auto             node = listeners_.extract(key);
    if (node.empty()) return;
    token       = std::move(node.mapped());
    token->live = false;
    self        = (jobs_ && jobs_->is_loading_thread()) || (draining_ && draining_->is_loading_thread());
  }
  if (!self) {
    for (auto n = token->running.load(); n; n = token->running.load()) token->running.wait(n);
  }
}

auto VfsHost::post(void const* key, Callback<void()> const& action) -> bool {
  std::scoped_lock lock(gate_);
  if (closed_ || switching_) return false;
  auto it = listeners_.find(key);
  if (it == listeners_.end()) return false;
  if (!jobs_) {
    auto pool = std::make_unique<jobs::JobSystem>();
    if (!pool->start({1})) return false;
    fallback_ = std::move(pool);
    jobs_     = fallback_.get();
  }
  // A rejected job is destroyed synchronously. Keep the final owner outside
  // gate_ so a cancellation handler can safely re-enter the host.
  return jobs_->post_loading([token = it->second, work = action] {
    token->running.fetch_add(1);
    if (token->live) work();
    if (token->running.fetch_sub(1) == 1) token->running.notify_all();
  });
}

auto VfsHost::idle() -> bool {
  std::scoped_lock lock(gate_);
  return !switching_ && (!jobs_ || jobs_->is_loading_idle());
}

void VfsHost::wait() {
  jobs::JobSystem*                 pool{};
  std::shared_ptr<jobs::JobSystem> keep;
  for (;;) {
    {
      std::scoped_lock lock(gate_);
      if (!switching_) {
        keep = fallback_;
        pool = jobs_;
        break;
      }
      if (draining_ && draining_->is_loading_thread()) return;
    }
    switching_.wait(true);
  }
  if (pool && !pool->is_loading_thread()) pool->wait_loading_idle();
}

void VfsHost::shutdown() {
  jobs::JobSystem*                 pool{};
  std::shared_ptr<jobs::JobSystem> keep;
  {
    std::scoped_lock lock(gate_);
    closed_ = true;
    for (auto const& listener: listeners_) listener.second->live = false;
    if (draining_ && draining_->is_loading_thread()) return;
    if (!switching_) {
      pool = jobs_;
      if (!pool || pool->is_loading_thread()) return;
      switching_ = true;
      draining_  = pool;
      keep       = std::move(fallback_);
      jobs_      = nullptr;
    }
  }
  if (!pool) {
    switching_.wait(true);
    return;
  }
  pool->wait_loading_idle();
  if (keep) keep->stop();
  {
    std::scoped_lock lock(gate_);
    draining_  = nullptr;
    switching_ = false;
    switching_.notify_all();
  }
}
}  // namespace engine::runtime
