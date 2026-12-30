module;
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
module dnc.engine.core.archive;
import std;

namespace engine::archive {
namespace {
auto own(int fd) -> file_owner {
  if (fd < 0) return {};
  return file_owner{new int{fd}};
}
}  // namespace

auto Close::operator()(void* handle) const noexcept -> void {
  auto const fd = static_cast<int*>(handle);
  ::close(*fd);
  delete fd;
}

auto Unmap::operator()(void* view) const noexcept -> void { ::munmap(view, size); }

auto kind(io::Path const& path) -> Kind {
  namespace fs = std::filesystem;
  std::error_code ec;
  auto const      status = fs::symlink_status(path, ec);
  if (status.type() == fs::file_type::not_found) return Kind::missing;
  if (ec) return Kind::failed;
  if (fs::is_symlink(status)) return Kind::link;
  if (fs::is_directory(status)) return Kind::directory;
  return fs::is_regular_file(status) ? Kind::file : Kind::failed;
}

auto folded(std::string const& input) -> std::string {
  auto key = input;
  for (auto& c: key)
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
  return key;
}

auto pin_directory(io::Path const& path) -> file_owner {
  return own(::open(path.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
}

auto publish(io::Path const& temp, io::Path const& to, bool overwrite, bool durable) -> bool {
  if (overwrite) return io::replace(temp, to, durable).has_value();
  if (::link(temp.c_str(), to.c_str()) != 0 || ::unlink(temp.c_str()) != 0) return false;
  if (!durable) return true;
  auto const dir = pin_directory(std::filesystem::path{to}.parent_path().native());
  return dir && ::fsync(*static_cast<int*>(dir.get())) == 0;
}

auto map_input(io::Path const& path, std::uint64_t expected) -> Mapping {
  if (!std::in_range<std::size_t>(expected)) return {};
  auto const  fd   = ::open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
  auto        file = own(fd);
  struct stat info{};
  if (!file || ::fstat(fd, &info) != 0 || !S_ISREG(info.st_mode) || !std::cmp_equal(info.st_size, expected)) return {};
  if (!expected) return {.owner = std::move(file), .view = {}, .data = {}};
  auto const size = static_cast<std::size_t>(expected);
  auto*      view = ::mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
  if (view == MAP_FAILED) return {};
  return {
    .owner = std::move(file),
    .view  = std::unique_ptr<void, Unmap>{                               view, Unmap{size}},
    .data  = {static_cast<std::byte const*>(view),        size}
  };
}
}  // namespace engine::archive
