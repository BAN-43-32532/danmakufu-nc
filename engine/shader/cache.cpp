module;
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>
#include <windows.h>
module dnh.engine.shader;

namespace engine::shader {
namespace {
using Bytes                   = std::span<std::byte const>;
constexpr std::uint64_t magic = 0x3145484341434e44ull, version = 1, dxbc_sm5 = 1, spirv_13 = 2;
constexpr auto          limit = 64uz << 20u;

auto hash(Bytes data, std::uint64_t seed = 14695981039346656037ull) noexcept -> std::uint64_t {
  for (auto b: data) {
    seed ^= std::to_integer<std::uint8_t>(b);
    seed *= 1099511628211ull;
  }
  return seed;
}

struct Header {
  std::uint64_t signature, revision, target, key, length, checksum;
};

static_assert(sizeof(Header) == 48);

// Canonical little-endian fields, without ABI padding, pointer values or
// unbounded counts. Both directions visit exactly the same schema.
struct Codec {
  bytecode* output{};
  Bytes     rest{};
  bool      valid{true};

  auto transfer(void* data, std::size_t n) -> void {
    if (!valid || !n) return;
    if (output) {
      if (n > limit - output->size()) {
        valid = false;
        return;
      }
      auto const* p = static_cast<std::byte const*>(data);
      output->insert(output->end(), p, p + n);
    } else {
      if (n > rest.size()) {
        valid = false;
        return;
      }
      std::memcpy(data, rest.data(), n);
      rest = rest.subspan(n);
    }
  }

  auto field(std::uint32_t& v) -> void { transfer(&v, 4); }

  auto field(bool& b) -> void {
    std::uint8_t n = b ? 1 : 0;
    transfer(&n, 1);
    if (n > 1) valid = false;
    b = n != 0;
  }

  template<class E>
  requires std::is_enum_v<E> auto field(E& e) -> void {
    static_assert(sizeof(E) == 1);
    transfer(&e, 1);
  }

  template<class Container>
  auto sequence(Container& v) -> void {
    if (!valid || v.size() > limit) {
      valid = false;
      return;
    }
    auto count = static_cast<std::uint32_t>(v.size());
    field(count);
    using T            = typename Container::value_type;
    constexpr bool raw = std::is_same_v<T, std::byte> || std::is_same_v<T, char> || std::is_same_v<T, std::uint32_t>;
    if (
      !valid
      || count > limit / sizeof(T)
      || (!output && count > rest.size() / (raw ? sizeof(T) : 1))
      || (!raw && count > 65536)
    ) {
      valid = false;
      return;
    }
    if (!output) v.resize(count);
    if constexpr (raw) transfer(v.data(), v.size() * sizeof(T));
    else
      for (auto& x: v) {
        if (!valid) break;
        field(x);
      }
  }

  auto field(std::string& s) -> void { sequence(s); }

  template<class T>
  auto field(std::vector<T>& v) -> void {
    sequence(v);
  }

  auto fields(auto&... v) -> void { (field(v), ...); }

  auto field(Constant& c) -> void {
    fields(c.name, c.offset, c.size, c.rows, c.columns, c.elements, c.row_major, c.type);
  }

  auto field(Texture& t) -> void { fields(t.name, t.slot); }

  auto field(Pass& p) -> void {
    fields(p.name, p.vertex, p.pixel, p.defaults, p.cbuffer_size, p.constants, p.textures);
  }

  auto field(Technique& t) -> void { fields(t.name, t.passes); }

  auto field(Program& p) -> void {
    for (auto& s: p.samplers) fields(s.u, s.v, s.min_linear, s.mag_linear, s.mip_linear, s.mip_enabled);
    field(p.techniques);
  }

  auto field(ResourceBinding& b) -> void { fields(b.kind, b.slot, b.set, b.binding, b.bytes); }

  auto field(ShaderInterface& i) -> void {
    fields(i.semantic, i.index, i.reg, i.mask, i.location, i.builtin, i.type, i.input);
  }

  auto field(SpirvModule& m) -> void { fields(m.stage, m.words, m.opcodes, m.bindings, m.interfaces); }
};

struct Record {
  std::wstring  path;
  std::uint64_t target, key;

  Record(std::wstring const& dir, std::uint64_t kind, Bytes data):
    path(dir), target(kind), key(hash(data, hash(std::as_bytes(std::span(&kind, 1)), version))) {
    path += kind == dxbc_sm5 ? L"/dxbc-" : L"/spv-";
    for (unsigned i = 0; i < 16; ++i) path += L"0123456789abcdef"[(key >> (60u - 4u * i)) & 15u];
    path += L".bin";
  }

  auto load(auto& value) const -> bool {
    auto const file = CreateFileW(
      path.c_str(),
      GENERIC_READ,
      FILE_SHARE_READ | FILE_SHARE_DELETE,
      nullptr,
      OPEN_EXISTING,
      FILE_ATTRIBUTE_NORMAL,
      nullptr
    );
    if (file == INVALID_HANDLE_VALUE) return false;
    Header        h{};
    LARGE_INTEGER size{};
    DWORD         n{};
    bool          ok = GetFileSizeEx(file, &size)
                    && ReadFile(file, &h, sizeof h, &n, nullptr)
                    && n == sizeof h
                    && h.signature == magic
                    && h.revision == version
                    && h.target == target
                    && h.key == key
                    && h.length <= limit
                    && h.length + sizeof h == static_cast<std::uint64_t>(size.QuadPart);
    bytecode      data;
    if (ok) {
      data.resize(h.length);
      ok = ReadFile(file, data.data(), static_cast<DWORD>(data.size()), &n, nullptr) && n == data.size();
    }
    CloseHandle(file);
    if (!ok || hash(data) != h.checksum) return false;
    Codec decoder{nullptr, data};
    decoder.field(value);
    return decoder.valid && decoder.rest.empty();
  }

  auto save(auto& value) const -> void {
    bytecode data;
    Codec    encoder{&data};
    encoder.field(value);
    if (!encoder.valid) return;
    Header const h{magic, version, target, key, data.size(), hash(data)};
    auto const   temp =
      path + L"." + std::to_wstring(GetCurrentProcessId()) + L"." + std::to_wstring(GetCurrentThreadId()) + L".tmp";
    auto const file =
      CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    DWORD      n{};
    bool const ok = WriteFile(file, &h, sizeof h, &n, nullptr)
                 && n == sizeof h
                 && WriteFile(file, data.data(), static_cast<DWORD>(data.size()), &n, nullptr)
                 && n == data.size();
    if (!CloseHandle(file) || !ok || !MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING))
      DeleteFileW(temp.c_str());
  }
};

auto cached(std::wstring const& directory, std::uint64_t target, Bytes input, bool* hit, auto build) {
  if (hit) *hit = false;
  if (directory.empty()) return build();
  Record const                           record(directory, target, input);
  typename decltype(build())::value_type value;
  if (record.load(value)) {
    if (hit) *hit = true;
    return decltype(build()){std::move(value)};
  }
  auto result = build();
  if (result) {
    CreateDirectoryW(directory.c_str(), nullptr);
    record.save(*result);
  }
  return result;
}
}  // namespace

auto Cache::compile(std::string_view source, bool* hit) const -> std::expected<Program, std::string> {
  return cached(directory, dxbc_sm5, std::as_bytes(std::span(source)), hit, [&] { return shader::compile(source); });
}

auto Cache::translate_dxbc(std::span<std::byte const> bytes, bool* hit) const
  -> std::expected<SpirvModule, ShaderError> {
  return cached(directory, spirv_13, bytes, hit, [&] { return shader::translate_dxbc(bytes); });
}
}  // namespace engine::shader
