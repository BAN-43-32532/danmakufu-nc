module;
#ifdef _WIN32
#  include <version>
#  include <d3dcompiler.h>
#endif

module dnc.engine.graphics.shader;
import std;
import dnc.engine.core.callback;
import dnc.engine.core.directory;
import dnc.engine.graphics.spirv;
import dnc.engine.core.type;

namespace engine::shader {
namespace {
using Bytes                   = std::span<std::byte const>;
constexpr std::uint64_t magic = 0x3145484341434e44ull, version = 6, dxbc_sm5 = 1, spirv_13 = 2, builtin_sm5 = 3,
                        pipeline_blob = 4;
constexpr auto          limit         = 64uz << 20u;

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
    std::ranges::copy(data.first(sizeof word), std::as_writable_bytes(std::span(&word, 1)).begin());
    word *= multiplier;
    word ^= word >> 47u;
    h     = (h ^ (word * multiplier)) * multiplier;
    data  = data.subspan(sizeof word);
  }
  if (!data.empty()) {
    std::uint64_t tail{};
    std::ranges::copy(data, std::as_writable_bytes(std::span(&tail, 1)).begin());
    h = (h ^ tail) * multiplier;
  }
  h = (h ^ (h >> 47u)) * multiplier;
  return h ^ (h >> 47u);
}

constexpr auto compiler_fingerprint(std::uint64_t kind) noexcept -> std::uint64_t {
#ifdef D3D_COMPILER_VERSION
  constexpr std::uint64_t d3d_compiler_version = D3D_COMPILER_VERSION;
#else
  constexpr std::uint64_t d3d_compiler_version = 0;
#endif
  constexpr std::uint64_t compiler_tag =
    (d3d_compiler_version << 32u) ^ (std::uint64_t{spv::magic} << 16u) ^ spv::version;
  constexpr std::uint64_t schema_tag = (std::uint64_t{sizeof(Constant)} << 40u)
                                     ^ (std::uint64_t{sizeof(Sampler)} << 32u)
                                     ^ (std::uint64_t{sizeof(ResourceBinding)} << 16u)
                                     ^ sizeof(ShaderInterface);
  std::uint64_t h = 0x9e3779b97f4a7c15ull ^ (version * 0xbf58476d1ce4e5b9ull) ^ (kind * 0x94d049bb133111ebull);
  if (kind == dxbc_sm5) h ^= detail::effect_wrapper_revision;
  h ^= compiler_tag ^ (schema_tag * 0x9e3779b97f4a7c15ull) ^ DNC_SHADER_BUILD;
  h  = (h ^ (h >> 30u)) * 0xbf58476d1ce4e5b9ull;
  h  = (h ^ (h >> 27u)) * 0x94d049bb133111ebull;
  return h ^ (h >> 31u);
}

struct Header {
  std::uint64_t signature, revision, target, key, fingerprint, input_length, input_check, length, checksum, checksum2;
};

auto stale_name(std::string_view name) -> bool {
  if (name.ends_with(".bin")) name.remove_suffix(4);
  else return false;
  if (name.starts_with("dxbc-")) name.remove_prefix(5);
  else if (name.starts_with("spv-")) name.remove_prefix(4);
  else return false;
  return name.size() == 16 && name.find_first_not_of("0123456789abcdef") == name.npos;
}
}  // namespace

struct Cache::CleanupHistory {
  std::mutex            gate;
  std::set<std::string> visited;

  auto clean_stale(std::string const& directory) -> void;
};

Cache::CleanupHistory Cache::cleanup_{};

auto Cache::CleanupHistory::clean_stale(std::string const& folder) -> void {
  if (folder.empty()) return;
  std::error_code ec;
  auto const      path = std::filesystem::path(io::native_path(folder));
  if (!std::filesystem::is_directory(path, ec) || ec) return;
  {
    std::scoped_lock lock(gate);
    if (!visited.insert(folder).second) return;
  }
  for (std::filesystem::directory_iterator it(path, ec), end; !ec && it != end; it.increment(ec)) {
    auto const status = it->symlink_status(ec);
    if (ec) {
      ec.clear();
      continue;
    }
    if (!std::filesystem::is_regular_file(status)) continue;
    auto const name = io::utf8_path(it->path().filename().native());
    if (!stale_name(name)) continue;
    auto file = io::File::reader(it->path().native());
    if (!file) continue;
    Header     header{};
    auto const valid = file->read_exact(0, std::as_writable_bytes(std::span(&header, 1))).has_value();
    if (!file->close()) continue;
    if (!valid || header.signature != magic || (header.target != dxbc_sm5 && header.target != spirv_13)) continue;
    if (header.revision != version || header.fingerprint != compiler_fingerprint(header.target))
      std::filesystem::remove(it->path(), ec);
    ec.clear();
  }
}

namespace {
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
  else if constexpr (std::same_as<E, address_mode>) return std::to_underlying(address_mode::mirror_once);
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
      std::ranges::copy(rest.first(n), static_cast<std::byte*>(data));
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

  template<class container_type>
  auto sequence(container_type& v) -> void {
    if (!valid || v.size() > limit) {
      valid = false;
      return;
    }
    auto count = static_cast<std::uint32_t>(v.size());
    field(count);
    using T            = typename container_type::value_type;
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
    fields(c.name, c.offset, c.size, c.rows, c.columns, c.elements, c.row_major, c.type, c.semantic);
  }

  auto field(Texture& t) -> void { fields(t.name, t.slot); }

  auto field(Pass& p) -> void {
    fields(p.name, p.vertex, p.pixel, p.defaults, p.cbuffer_size, p.constants, p.textures, p.skin);
  }

  auto field(Technique& t) -> void { fields(t.name, t.passes); }

  auto field(Program& p) -> void {
    for (auto& s: p.samplers) fields(s.u, s.v, s.min_linear, s.mag_linear, s.mip_linear, s.mip_enabled, s.anisotropic);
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
  std::set<std::uint32_t>                bindings;
  std::map<std::uint32_t, std::uint32_t> locations, builtins;
  std::set<std::uint32_t>                incoming;
  for (std::size_t pos{5}; pos < m.words.size(); pos += m.words[pos] >> 16u) {
    auto const  op   = static_cast<spv::Op>(m.words[pos] & 65535u);
    auto const* args = m.words.data() + pos + 1;
    if (op == spv::Op::entry_point && args[0] != (m.stage == ShaderStage::vertex ? 0u : 4u)) return false;
    if (op == spv::Op::variable && args[2] == std::to_underlying(spv::Storage::input)) incoming.insert(args[1]);
    if (op != spv::Op::decorate) continue;
    if (args[1] == 34 && args[2]) return false;
    if (args[1] == 33 && !bindings.insert(args[2]).second) return false;
    if (args[1] == 30) locations.emplace(args[0], args[2]);
    if (args[1] == 11 && args[2] != 1) builtins.emplace(args[0], args[2]);
  }
  for (auto const& field: m.interfaces) {
    bool const builtin = field.builtin != std::numeric_limits<std::uint32_t>::max();
    auto&      table   = builtin ? builtins : locations;
    if (
      field.semantic.empty()
      || field.semantic.size() > 255
      || !field.mask
      || field.mask > 15
      || field.reg >= (field.builtin == 22 ? 33u : 32u)
      || field.location >= 32
    )
      return false;
    auto const found = std::ranges::find_if(table, [&](auto const& item) {
      return item.second == (builtin ? field.builtin : field.location) && incoming.contains(item.first) == field.input;
    });
    if (found == table.end()) return false;
    table.erase(found);
  }
  if (!locations.empty() || !builtins.empty()) return false;
  for (auto const& b: m.bindings) {
    if (b.set || !bindings.erase(b.binding) || b.bytes > 65536u) return false;
    switch (b.kind) {
    case DescriptorKind::uniform_buffer:
      if (b.slot >= 2u || b.binding != b.slot || (b.bytes % 16u) != 0u) return false;
      break;
    case DescriptorKind::sampled_image:
      if (b.slot > 8u || b.binding != (b.slot == 8 ? 24u : 2 + b.slot)) return false;
      break;
    case DescriptorKind::sampler:
      if (b.slot >= 14u || b.binding != b.slot + 10) return false;
      break;
    }
  }
  return bindings.empty();
}

template<class value_type>
auto serialize_value(value_type& value) -> bytecode {
  bytecode data;
  Codec    encoder{&data};
  encoder.field(value);
  if (!encoder.valid) return {};
  return data;
}

template<class value_type>
auto deserialize_value(Bytes data, value_type& value) -> bool {
  Codec decoder{nullptr, data};
  decoder.field(value);
  return decoder.valid && decoder.rest.empty() && validate_cached(value);
}

auto deserialize_value(Bytes data, bytecode& value) -> bool {
  if (data.size() < 32 || std::string_view{reinterpret_cast<char const*>(data.data()), 4} != "DXBC") return false;
  std::uint32_t length{};
  std::ranges::copy(data.subspan(24, sizeof length), std::as_writable_bytes(std::span{&length, 1}).begin());
  if (length != data.size()) return false;
  value.assign(data.begin(), data.end());
  return true;
}

auto serialize_value(bytecode& data) noexcept -> Bytes { return data; }

auto serialize_value(Bytes data) noexcept -> Bytes { return data; }

struct Record {
  std::string   path;
  std::uint64_t target, fingerprint, input_length, key, input_check;

  Record(std::string const& dir, std::uint64_t kind, Bytes data):
    path(dir),
    target(kind),
    fingerprint(compiler_fingerprint(kind)),
    input_length(data.size()),
    key(compute_key(kind, fingerprint, data)),
    input_check(murmur64(data, fingerprint ^ (input_length * 0x9e3779b97f4a7c15ull) ^ kind)) {
    path += kind == pipeline_blob ? "/pso-" : kind == builtin_sm5 ? "/builtin-" : kind == dxbc_sm5 ? "/dxbc-" : "/spv-";
    for (unsigned i = 0; i < 16; ++i) path += "0123456789abcdef"[(key >> (60u - 4u * i)) & 15u];
    path += ".bin";
  }

  auto load(auto& value) const -> bool {
    auto file = io::File::reader(io::native_path(path));
    if (!file) return false;
    auto const size = file->size();
    if (!size || *size < sizeof(Header)) return false;
    Header   h{};
    auto     ok = file->read_exact(0, std::as_writable_bytes(std::span(&h, 1)))
               && h.signature == magic
               && h.revision == version
               && h.target == target
               && h.key == key
               && h.fingerprint == fingerprint
               && h.input_length == input_length
               && h.input_check == input_check
               && h.length <= limit
               && h.length + sizeof h == *size;
    bytecode data;
    if (ok) {
      data.resize(static_cast<std::size_t>(h.length));
      ok = file->read_exact(sizeof h, data).has_value();
    }
    if (!file->close()) return false;
    if (!ok) return false;
    auto const check = payload_hashes(h, data);
    if (check.first != h.checksum || check.second != h.checksum2) return false;
    if constexpr (std::same_as<decltype(value), bytecode&>) {
      if (target == pipeline_blob) {
        value = std::move(data);
        return true;
      }
    }
    return deserialize_value(data, value);
  }

  auto save(auto& value) const -> void {
    auto const data = serialize_value(value);
    if (data.empty()) return;
    Header     h{magic, version, target, key, fingerprint, input_length, input_check, data.size(), 0, 0};
    auto const check = payload_hashes(h, data);
    h.checksum       = check.first;
    h.checksum2      = check.second;
    if (!io::atomic_write(io::native_path(path), data, false, std::as_bytes(std::span(&h, 1)))) return;
  }
};

auto cached(std::string const& directory, std::uint64_t target, Bytes input, bool* hit, auto build) {
  if (hit) *hit = false;
  if (directory.empty()) return build();
  Record const                           record(directory, target, input);
  typename decltype(build())::value_type value;
  if (record.load(value)) {
    if (hit) *hit = true;
    return decltype(build()){std::move(value)};
  }
  auto result = build();
  if (result && io::directories(io::native_path(directory))) record.save(*result);
  return result;
}
}  // namespace

auto PipelineStore::hash(Bytes data) noexcept -> std::uint64_t {
  return murmur64(data, detail::effect_wrapper_revision);
}

auto PipelineStore::load() const -> bytecode {
  bytecode data;
  if (!directory.empty()) {
    Record const record{directory, pipeline_blob, std::as_bytes(std::span{identity})};
    if (!record.load(data)) data.clear();
  }
  return data;
}

auto PipelineStore::save(bytecode const& data) const -> void {
  if (directory.empty() || data.empty() || data.size() > limit || !io::directories(io::native_path(directory))) return;
  Record const record{directory, pipeline_blob, std::as_bytes(std::span{identity})};
  auto const   view = Bytes{data};
  record.save(view);
}

auto Cache::builtin(Bytes key, bytecode& code, engine::FunctionRef<long()> build) const -> long {
  if (directory.empty() || key.empty()) return build();
  Record const record{directory, builtin_sm5, key};
  if (record.load(code)) return 0;
  auto const result{build()};
  if (result >= 0 && io::directories(io::native_path(directory))) record.save(code);
  return result;
}

auto Cache::compile(std::string_view source, bool* hit) const -> std::expected<Program, std::string> {
  cleanup_.clean_stale(directory);
  return cached(directory, dxbc_sm5, std::as_bytes(std::span(source)), hit, [&] { return shader::compile(source); });
}

auto Cache::translate_dxbc(std::span<std::byte const> bytes, bool* hit) const
  -> std::expected<SpirvModule, ShaderError> {
  cleanup_.clean_stale(directory);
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
