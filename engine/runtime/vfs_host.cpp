module;
#include <cstdint>
#include <cstdlib>
#include <windows.h>
module dnc.engine.runtime.vfs_host;
import std;
import dnc.engine.file;
import dnc.engine.script;
import dnc.engine.script.host;

namespace engine::runtime {
namespace {
auto identity(std::wstring const& path) -> FileIdentity {
  auto h = CreateFileW(
    path.c_str(),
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
  jobs_  = &jobs;
  files_ = &files;
  if (catalog) catalog_ = catalog;
  ++epoch_;
}

auto VfsHost::mount(std::wstring const& path, std::wstring& conflict, std::uint64_t* confirmed) -> result<bool> {
  auto const before = epoch();
  if (mounted(path)) {
    if (confirmed) *confirmed = before;
    return false;
  }
  auto result = files_->mount(path, &conflict);
  if (result && *result) {
    catalog_->change([] { return true; });
    ++epoch_;
  }
  if (result && confirmed) *confirmed = epoch();
  return result;
}

void VfsHost::unmount(std::wstring const& path) {
  if (files_->unmount(path)) catalog_->change([] { return true; });
  ++epoch_;
}

void VfsHost::clear() {
  if (files_->clear()) catalog_->change([] { return true; });
  ++epoch_;
}

auto VfsHost::resolve(std::wstring const& path) const -> result<ResourceReader> {
  if (path.empty()) return std::unexpected(error::invalid_argument);
  std::uint64_t ticket{};
  auto          e = catalog_->resolve(*files_, path, root_, ticket);
  if (!e) return std::unexpected(e.error());
  if (!catalog_->valid(ticket)) return std::unexpected(error::invalid_handle);
  return ResourceReader(std::move(*e), ticket);
}

auto VfsHost::open(std::wstring const& path) const -> result<ByteSource> {
  if (path.empty()) return std::unexpected(error::invalid_argument);
  return files_->open(path, root_);
}

auto VfsHost::cached(std::wstring const& path, unsigned length, IncludeBatch& batch) const
  -> std::optional<std::uint64_t> {
  std::optional<std::uint64_t> hit;
  if (!catalog_->lookup(path, [&](auto const& old) {
    if (old.length != length || (old.archived && io::file_size(path))) return false;
    if (!matches(old, batch.inspect(old.backing, old.archived))) return false;
    hit = old.hash;
    return true;
  }))
    return {};
  return hit;
}

auto VfsHost::include(std::wstring const& path, ReadMode mode, IncludeBatch& batch) const -> result<IncludeFile> {
  auto reader = resolve(path);
  if (!reader || reader->size() < 0) return std::unexpected(error::read_failed);
  auto const  length = static_cast<unsigned>(reader->size());
  auto const  id     = batch.inspect(reader->backing(), reader->archived());
  IncludeFile out;
  out.size = length;
  if (mode != ReadMode::raw && catalog_->lookup(path, [&](auto const& old) {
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
    out.hash = old.hash;
    return true;
  }) && catalog_->valid(reader->ticket()))
    return out;
  if (!reader->open()) return std::unexpected(error::read_failed);
  std::vector<char> bytes(length);
  if (reader->read(std::as_writable_bytes(std::span(bytes))) != length) return std::unexpected(error::read_failed);
  out.hash = script::fingerprint(std::as_bytes(std::span(bytes)));
  if (mode == ReadMode::raw) out.bytes = std::move(bytes);
  else if (mode == ReadMode::normalized) {
    out.bytes = script::IncludeExpander::normalize(bytes);
    if (out.bytes.empty()) return std::unexpected(error::invalid_stream);
  }
  if (!catalog_->valid(reader->ticket())) return std::unexpected(error::invalid_handle);
  if (id.valid()) {
    if (id != identity(reader->backing())) return std::unexpected(error::read_failed);
    content::Fingerprint stamp{
      id.index, id.change, id.write, out.hash, id.volume, length, {}, reader->backing(), reader->archived()
    };
    if (mode == ReadMode::normalized) stamp.normalized = out.bytes;
    if (!catalog_->publish(reader->ticket(), path, std::move(stamp))) return std::unexpected(error::invalid_handle);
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
    self        = jobs_ && jobs_->is_loading_thread();
  }
  if (!self) token->running.wait(true);
}

auto VfsHost::post(void const* key, Callback<void()> action) -> bool {
  std::scoped_lock lock(gate_);
  if (closed_ && (!jobs_ || !jobs_->is_loading_thread())) return false;
  auto it = listeners_.find(key);
  if (it == listeners_.end()) return false;
  if (!jobs_) {
    auto pool = std::make_unique<jobs::JobSystem>();
    if (!pool->start({1})) return false;
    fallback_ = std::move(pool);
    jobs_     = fallback_.get();
  }
  return jobs_->post_loading([token = it->second, work = std::move(action)] {
    token->running = true;
    if (token->live) work();
    token->running = false;
    token->running.notify_all();
  });
}

auto VfsHost::idle() -> bool {
  std::scoped_lock lock(gate_);
  return !jobs_ || jobs_->is_loading_idle();
}

void VfsHost::wait() {
  jobs::JobSystem* pool{};
  {
    std::scoped_lock lock(gate_);
    pool = jobs_;
  }
  if (pool && !pool->is_loading_thread()) pool->wait_loading_idle();
}

void VfsHost::shutdown() {
  jobs::JobSystem* pool{};
  {
    std::scoped_lock lock(gate_);
    closed_ = true;
    pool    = jobs_;
  }
  if (!pool || pool->is_loading_thread()) return;
  pool->wait_loading_idle();
  if (pool == fallback_.get()) pool->stop();
}
}  // namespace engine::runtime
