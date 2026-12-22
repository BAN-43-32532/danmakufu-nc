module dnc.engine.core.record;
import std;
import dnc.engine.core.types;
import dnc.engine.assets.unicode;

namespace engine::record {
auto mount(
  content::Catalog&           catalog,
  vfs::FileSystem&            files,
  std::atomic<std::uint64_t>& epoch,
  std::wstring const&         path,
  std::wstring&               conflict,
  std::uint64_t*              confirmed
) -> result<bool> {
  result<bool> mounted = std::unexpected(error::invalid_handle);
  catalog.change([&] {
    mounted = files.mount(path, &conflict);
    if (mounted.value_or(false)) epoch.fetch_add(1, std::memory_order_release);
    if (mounted && confirmed) *confirmed = epoch.load(std::memory_order_acquire);
    return mounted.value_or(false);
  });
  return mounted;
}

namespace {
constexpr std::size_t bound = std::numeric_limits<int>::max();
static_assert(
  sizeof(int) == 4 && sizeof(bool) == 1 && sizeof(wchar_t) == 2 && std::endian::native == std::endian::little
);
using E = RecordEntry;

struct Reader {
  Bytes rest;

  bool take(void* target, std::size_t size) {
    if (size > rest.size()) return false;
    if (size) std::memcpy(target, rest.data(), size);
    rest = rest.subspan(size);
    return true;
  }

  bool block(Bytes& value) {
    int n{};
    if (!take(&n, sizeof(n)) || n < 0 || std::cmp_greater(n, rest.size())) return false;
    value = rest.first(n);
    rest  = rest.subspan(n);
    return true;
  }
};

bool valid(int type, Bytes bytes, unsigned depth) {
  switch (type) {
  case E::TYPE_BOOLEAN : return bytes.size() == 1 && static_cast<unsigned char>(bytes.front()) <= 1;
  case E::TYPE_INTEGER :
  case E::TYPE_FLOAT   : return bytes.size() == 4;
  case E::TYPE_DOUBLE  : return bytes.size() == 8;
  case E::TYPE_STRING_W: return bytes.size() % 2 == 0;
  case E::TYPE_RECORD  : break;
  case E::TYPE_STRING_A:
  case E::TYPE_UNKNOWN : return true;
  default              : return false;
  }
  if (depth >= 64) return false;
  Reader input{bytes};
  int    count{};
  if (!input.take(&count, 4) || count < 0 || std::cmp_greater(count, input.rest.size() / 9)) return false;
  std::set<std::string_view> keys;
  for (int i = 0; i < count; ++i) {
    signed char tag{};
    Bytes       key, value;
    if (
      !input.take(&tag, 1)
      || !input.block(key)
      || !input.block(value)
      || !keys.emplace(key.data(), key.size()).second
      || !valid(tag, value, depth + 1)
    )
      return false;
  }
  return input.rest.empty();
}

auto read_file(std::wstring const& path) -> std::optional<std::vector<char>> {
  auto file = io::File::reader(path);
  if (!file) return {};
  auto length = file->size();
  if (!length || *length > bound) return {};
  std::vector<char> raw(*length);
  if (!file->read_exact(0, std::as_writable_bytes(std::span(raw))) || !file->close()) return {};
  return raw;
}
}  // namespace

ByteBuffer& ByteBuffer::operator=(ByteBuffer&& other) noexcept {
  if (this != &other) {
    owned_  = std::move(other.owned_);
    local_  = std::exchange(other.local_, {});
    size_   = std::exchange(other.size_, 0);
    cursor_ = std::exchange(other.cursor_, 0);
  }
  return *this;
}

void ByteBuffer::Copy(ByteBuffer const& other) {
  if (this == &other) return;
  owned_.assign_range(other.bytes());
  size_   = other.size_;
  cursor_ = other.cursor_;
}

void ByteBuffer::Clear() noexcept {
  owned_.clear();
  cursor_ = size_ = 0;
}

void ByteBuffer::Attach(char* buffer, int count) noexcept {
  Clear();
  local_ = buffer && count > 0 ? std::span(buffer, static_cast<std::size_t>(count)) : std::span<char>{};
}

void ByteBuffer::Seek(int offset) noexcept { cursor_ = static_cast<std::size_t>(std::clamp(offset, 0, GetSize())); }

bool ByteBuffer::SetSize(int size) {
  if (size < 0) return false;
  auto n = static_cast<std::size_t>(size);
  if (n <= local_.size()) {
    if (!owned_.empty() && n) std::memcpy(local_.data(), owned_.data(), std::min(size_, n));
    owned_.clear();
    if (n > size_) std::ranges::fill(local_.subspan(size_, n - size_), char{});
  } else {
    if (owned_.empty() && size_) owned_.assign_range(local_.first(size_));
    owned_.resize(n);
  }
  size_   = n;
  cursor_ = std::min(cursor_, n);
  return true;
}

char* ByteBuffer::GetPointer(int offset) noexcept {
  if (offset < 0 || offset > GetSize()) return nullptr;
  return (size_ == 0 ? &empty_ : owned_.empty() ? local_.data() : owned_.data()) + offset;
}

Bytes ByteBuffer::bytes() const noexcept {
  return {size_ == 0 ? &empty_ : owned_.empty() ? local_.data() : owned_.data(), size_};
}

std::size_t ByteBuffer::Write(void const* data, std::size_t length) {
  if (!length || !data || length > bound - cursor_) return 0;
  auto end      = cursor_ + length;
  auto first    = reinterpret_cast<std::uintptr_t>(GetPointer());
  auto source   = reinterpret_cast<std::uintptr_t>(data);
  bool internal = source >= first && source - first < size_;
  if (internal && length > size_ - (source - first)) return 0;
  if (end > size_ && !SetSize(static_cast<int>(end))) return 0;
  if (internal) data = GetPointer() + (source - first);
  std::memmove(GetPointer() + cursor_, data, length);
  cursor_ = end;
  return length;
}

std::size_t ByteBuffer::Read(void* data, std::size_t length) noexcept {
  if (!data) return 0;
  auto n = std::min(length, size_ - cursor_);
  if (n) std::memmove(data, GetPointer() + cursor_, n);
  cursor_ += n;
  return n;
}

auto RecordBuffer::GetKeyList() const -> std::vector<std::string> {
  return entries_ | std::views::keys | std::ranges::to<std::vector>();
}

RecordEntry* RecordBuffer::GetEntry(std::string_view key) {
  auto it = entries_.find(key);
  return it == entries_.end() ? nullptr : &it->second;
}

RecordEntry const* RecordBuffer::GetEntry(std::string_view key) const {
  auto it = entries_.find(key);
  return it == entries_.end() ? nullptr : &it->second;
}

int RecordBuffer::GetEntryType(std::string_view key) const {
  auto* e = GetEntry(key);
  return e ? e->type : E::TYPE_NOENTRY;
}

int RecordBuffer::GetEntrySize(std::string_view key) const {
  auto* e = GetEntry(key);
  return e ? e->buffer.GetSize() : 0;
}

bool RecordBuffer::GetRecord(std::string_view key, void* output, std::size_t size) const {
  auto* e = GetEntry(key);
  if (!e || size > e->buffer.bytes().size() || (size && !output)) return false;
  if (e->type == E::TYPE_BOOLEAN && size && static_cast<unsigned char>(e->buffer.bytes().front()) > 1) return false;
  if (size) std::memmove(output, e->buffer.bytes().data(), size);
  return true;
}

bool RecordBuffer::SetRecord(int type, std::string key, void const* data, std::size_t size) {
  if (size > bound || key.size() > bound || (!data && size)) return false;
  RecordEntry e{type, {}};
  if (size && e.buffer.Write(data, size) != size) return false;
  entries_.insert_or_assign(std::move(key), std::move(e));
  return true;
}

std::string RecordBuffer::GetRecordAsStringA(std::string_view key) const {
  if (GetEntryType(key) == E::TYPE_STRING_W) return text::to_codepage(GetRecordAsStringW(key), 932);
  auto* e = GetEntry(key);
  if (!e || e->type != E::TYPE_STRING_A) return {};
  return std::string(std::from_range, e->buffer.bytes());
}

std::wstring RecordBuffer::GetRecordAsStringW(std::string_view key) const {
  if (GetEntryType(key) == E::TYPE_STRING_A) return text::from_codepage(GetRecordAsStringA(key), 932);
  auto* e = GetEntry(key);
  if (!e || e->type != E::TYPE_STRING_W || e->buffer.GetSize() % 2) return {};
  std::wstring value(e->buffer.bytes().size() / 2, L'\0');
  if (!GetRecord(key, value.data(), value.size() * 2)) return {};
  return value;
}

bool RecordBuffer::SetRecordAsRecordBuffer(std::string key, RecordBuffer const& value) {
  auto raw = value.encode();
  return raw && SetRecord(E::TYPE_RECORD, std::move(key), raw->data(), raw->size());
}

bool RecordBuffer::GetRecordAsRecordBuffer(std::string_view key, RecordBuffer& value) const {
  auto* e = GetEntry(key);
  return e && e->type == E::TYPE_RECORD && value.decode(e->buffer.bytes());
}

auto RecordBuffer::encode(std::string_view prefix) const -> std::optional<std::vector<char>> {
  if (prefix.size() > bound - 4 || entries_.size() > bound) return {};
  std::vector<char> raw(std::from_range, prefix);
  auto              integer = [&](int n) { raw.append_range(std::bit_cast<std::array<char, 4>>(n)); };
  integer(GetEntryCount());
  for (auto const& [key, e]: entries_) {
    auto bytes = e.buffer.bytes();
    if (9 + key.size() + bytes.size() > bound - raw.size() || !valid(e.type, bytes, 1)) return {};
    raw.push_back(static_cast<char>(e.type));
    integer(static_cast<int>(key.size()));
    raw.append_range(key);
    integer(e.buffer.GetSize());
    raw.append_range(bytes);
  }
  return raw;
}

bool RecordBuffer::decode(Bytes bytes, std::string_view prefix) {
  if (bytes.size() > bound || !std::ranges::starts_with(bytes, prefix)) return false;
  Reader input{bytes.subspan(prefix.size())};
  int    count{};
  if (!input.take(&count, 4) || count < 0 || std::cmp_greater(count, input.rest.size() / 9)) return false;
  RecordBuffer next;
  for (int i = 0; i < count; ++i) {
    signed char type{};
    Bytes       name, data;
    if (!input.take(&type, 1) || !input.block(name) || !input.block(data) || !valid(type, data, 1)) return false;
    std::string key(std::from_range, name);
    if (next.IsExists(key) || !next.SetRecord(type, std::move(key), data.data(), data.size())) return false;
  }
  if (!input.rest.empty()) return false;
  entries_.swap(next.entries_);
  return true;
}

bool RecordBuffer::ReadFromFile(std::wstring const& path, std::string_view prefix) {
  auto bytes = read_file(path);
  if (bytes && decode(*bytes, prefix)) return true;
  Clear();
  return false;
}

bool RecordBuffer::WriteToFile(
  std::wstring const&   path,
  std::string_view      prefix,
  bool                  durable,
  std::optional<Verify> verify
) const {
  auto bytes = encode(prefix);
  if (!bytes) return false;
  auto check = [&](std::wstring const& temp) {
    auto         actual = read_file(temp);
    RecordBuffer restored;
    return actual && *actual == *bytes && restored.decode(*actual, prefix) && (!verify || (*verify)(restored));
  };
  return io::atomic_write(
           path, std::as_bytes(std::span(*bytes)), durable, {}, std::function_ref<bool(std::wstring const&)>(check)
  )
    .has_value();
}
}  // namespace engine::record
