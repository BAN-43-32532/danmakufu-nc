module;
#include <cstdlib>
#include <d3dcompiler.h>
#include <windows.h>

#include "spirv.hpp"
module dnc.engine.shader;
import std;

namespace engine::shader {
namespace {
using Bytes                   = std::span<std::byte const>;
constexpr std::uint64_t magic = 0x3145484341434e44ull, version = 2, dxbc_sm5 = 1, spirv_13 = 2;
constexpr auto          limit = 64uz << 20u;

auto fnv1a(Bytes data, std::uint64_t seed = 14695981039346656037ull) noexcept -> std::uint64_t {
  for (auto b: data) {
    seed ^= std::to_integer<std::uint8_t>(b);
    seed *= 1099511628211ull;
  }
  return seed;
}

auto fnv1a_u64(std::uint64_t value, std::uint64_t seed) noexcept -> std::uint64_t {
  for (unsigned i = 0; i < 8; ++i) {
    seed ^= static_cast<std::uint8_t>((value >> (i * 8u)) & 0xffu);
    seed *= 1099511628211ull;
  }
  return seed;
}

auto compute_key(std::uint64_t kind, std::uint64_t fp, Bytes data) noexcept -> std::uint64_t {
  std::uint64_t seed = 14695981039346656037ull;
  seed               = fnv1a_u64(version, seed);
  seed               = fnv1a_u64(kind, seed);
  seed               = fnv1a_u64(fp, seed);
  seed               = fnv1a_u64(data.size(), seed);
  return fnv1a(data, seed);
}

auto murmur64(Bytes data, std::uint64_t seed) noexcept -> std::uint64_t {
  constexpr auto multiplier = 0xc6a4a7935bd1e995ull;
  auto           h          = seed ^ (data.size() * multiplier);
  while (data.size() >= sizeof h) {
    std::uint64_t word{};
    std::memcpy(&word, data.data(), sizeof word);
    word *= multiplier;
    word ^= word >> 47u;
    h     = (h ^ (word * multiplier)) * multiplier;
    data  = data.subspan(sizeof word);
  }
  if (!data.empty()) {
    std::uint64_t tail{};
    std::memcpy(&tail, data.data(), data.size());
    h = (h ^ tail) * multiplier;
  }
  h = (h ^ (h >> 47u)) * multiplier;
  return h ^ (h >> 47u);
}

constexpr auto compiler_fingerprint(std::uint64_t kind) noexcept -> std::uint64_t {
  constexpr std::uint64_t compiler_tag =
    (std::uint64_t{D3D_COMPILER_VERSION} << 32u) ^ (std::uint64_t{spv::magic} << 16u) ^ spv::version;
  constexpr std::uint64_t schema_tag = (std::uint64_t{sizeof(Constant)} << 40u)
                                     ^ (std::uint64_t{sizeof(Sampler)} << 32u)
                                     ^ (std::uint64_t{sizeof(ResourceBinding)} << 16u)
                                     ^ sizeof(ShaderInterface);
  std::uint64_t h = 0x9e3779b97f4a7c15ull ^ (version * 0xbf58476d1ce4e5b9ull) ^ (kind * 0x94d049bb133111ebull);
  h              ^= compiler_tag ^ (schema_tag * 0x9e3779b97f4a7c15ull);
  h               = (h ^ (h >> 30u)) * 0xbf58476d1ce4e5b9ull;
  h               = (h ^ (h >> 27u)) * 0x94d049bb133111ebull;
  return h ^ (h >> 31u);
}

struct Header {
  std::uint64_t signature, revision, target, key, fingerprint, input_length, input_check, length, checksum, checksum2;
};

static_assert(sizeof(Header) == 80);

struct Checksums {
  std::uint64_t first, second;
};

auto payload_hashes(Header const& h, Bytes data) noexcept -> Checksums {
  auto seed = fnv1a_u64(h.target, h.revision);
  seed      = fnv1a_u64(h.key, seed);
  seed      = fnv1a_u64(h.fingerprint, seed);
  seed      = fnv1a_u64(h.input_length, seed);
  seed      = fnv1a_u64(h.input_check, seed);
  seed      = fnv1a_u64(h.length, seed);
  return {fnv1a(data, seed), murmur64(data, h.key ^ h.fingerprint ^ h.length ^ h.input_check)};
}

template<class E>
constexpr auto max_enum_value() noexcept -> std::uint8_t {
  if constexpr (std::same_as<E, scalar_type>) return std::to_underlying(scalar_type::bool_type);
  else if constexpr (std::same_as<E, ShaderStage>) return std::to_underlying(ShaderStage::pixel);
  else if constexpr (std::same_as<E, DescriptorKind>) return std::to_underlying(DescriptorKind::sampler);
  else if constexpr (std::same_as<E, address_mode>) return std::to_underlying(address_mode::clamp);
  else static_assert(false, "Unhandled enum in shader cache Codec");
}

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
    auto raw = static_cast<std::uint8_t>(std::to_underlying(e));
    transfer(&raw, 1);
    if (raw > max_enum_value<E>()) valid = false;
    else if (!output) e = static_cast<E>(raw);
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

auto validate_cached(Program const& p) -> bool {
  if (p.techniques.empty()) return false;
  for (auto const& t: p.techniques) {
    if (t.passes.empty()) return false;
    for (auto const& pass: t.passes) {
      if (pass.vertex.empty() && pass.pixel.empty()) return false;
      if (pass.cbuffer_size > 65536u || (pass.cbuffer_size % 16u) != 0u) return false;
      if (pass.defaults.size() != pass.cbuffer_size) return false;
      for (auto const& tex: pass.textures)
        if (tex.slot >= 8u) return false;
      for (auto const& c: pass.constants)
        if (c.offset > pass.cbuffer_size || c.size > pass.cbuffer_size - c.offset) return false;
    }
  }
  return true;
}

auto validate_cached(SpirvModule const& m) -> bool {
  if (!validate_spirv(m.words)) return false;
  for (auto const& b: m.bindings) {
    if (b.bytes > 65536u) return false;
    switch (b.kind) {
    case DescriptorKind::uniform_buffer:
      if (b.slot >= 2u || (b.bytes % 16u) != 0u) return false;
      break;
    case DescriptorKind::sampled_image:
      if (b.slot >= 8u) return false;
      break;
    case DescriptorKind::sampler:
      if (b.slot >= 13u) return false;
      break;
    }
  }
  return true;
}

auto ensure_directory(std::wstring_view dir) -> bool {
  if (dir.empty()) return false;
  while (dir.size() > 1 && (dir.back() == L'\\' || dir.back() == L'/')) {
    if (dir.size() == 3 && dir[1] == L':') break;
    dir.remove_suffix(1);
  }
  if (dir.size() == 2 && dir[1] == L':') {
    std::wstring root(dir);
    root.push_back(L'\\');
    auto const attrs = GetFileAttributesW(root.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
  }
  std::wstring path(dir);
  auto const   attrs = GetFileAttributesW(path.c_str());
  if (attrs != INVALID_FILE_ATTRIBUTES) return (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
  if (auto const slash = dir.find_last_of(L"\\/"); slash != std::wstring_view::npos && slash > 0) {
    auto parent = dir.substr(0, slash);
    if (parent.size() == 2 && parent[1] == L':') parent = dir.substr(0, slash + 1);
    if (parent != L"\\\\" && parent != L"//" && !ensure_directory(parent)) return false;
  }
  if (CreateDirectoryW(path.c_str(), nullptr)) return true;
  auto const a = GetLastError() == ERROR_ALREADY_EXISTS ? GetFileAttributesW(path.c_str()) : INVALID_FILE_ATTRIBUTES;
  return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

template<class Value>
auto serialize_value(Value& value) -> bytecode {
  bytecode data;
  Codec    encoder{&data};
  encoder.field(value);
  if (!encoder.valid) return {};
  return data;
}

template<class Value>
auto deserialize_value(Bytes data, Value& value) -> bool {
  Codec decoder{nullptr, data};
  decoder.field(value);
  return decoder.valid && decoder.rest.empty() && validate_cached(value);
}

struct Record {
  std::wstring  path;
  std::uint64_t target, fingerprint, input_length, key, input_check;

  Record(std::wstring const& dir, std::uint64_t kind, Bytes data):
    path(dir),
    target(kind),
    fingerprint(compiler_fingerprint(kind)),
    input_length(data.size()),
    key(compute_key(kind, fingerprint, data)),
    input_check(murmur64(data, fingerprint ^ (input_length * 0x9e3779b97f4a7c15ull) ^ kind)) {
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
                    && h.fingerprint == fingerprint
                    && h.input_length == input_length
                    && h.input_check == input_check
                    && h.length <= limit
                    && h.length + sizeof h == static_cast<std::uint64_t>(size.QuadPart);
    bytecode      data;
    if (ok) {
      data.resize(h.length);
      ok = ReadFile(file, data.data(), static_cast<DWORD>(data.size()), &n, nullptr) && n == data.size();
    }
    CloseHandle(file);
    if (!ok) return false;
    auto const check = payload_hashes(h, data);
    if (check.first != h.checksum || check.second != h.checksum2) return false;
    return deserialize_value(data, value);
  }

  auto save(auto& value) const -> void {
    auto const data = serialize_value(value);
    if (data.empty()) return;
    Header     h{magic, version, target, key, fingerprint, input_length, input_check, data.size(), 0, 0};
    auto const check = payload_hashes(h, data);
    h.checksum       = check.first;
    h.checksum2      = check.second;
    auto const temp =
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
  if (result && ensure_directory(directory)) record.save(*result);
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

namespace detail {
auto encode_program(Program value) -> bytecode { return serialize_value(value); }

auto decode_program(std::span<std::byte const> bytes) -> std::optional<Program> {
  Program value;
  if (!deserialize_value(bytes, value)) return std::nullopt;
  return value;
}

auto encode_spirv(SpirvModule value) -> bytecode { return serialize_value(value); }

auto decode_spirv(std::span<std::byte const> bytes) -> std::optional<SpirvModule> {
  SpirvModule value;
  if (!deserialize_value(bytes, value)) return std::nullopt;
  return value;
}
}  // namespace detail
}  // namespace engine::shader
