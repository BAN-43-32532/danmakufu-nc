module dnc.engine.graphics.effect;
import std;
import dnc.engine.graphics.shader;

namespace ranges = std::ranges;

namespace engine::shader::effect {
namespace {
using Bytes = std::span<std::byte const>;

struct Block {
  Bytes data;

  auto fits(std::size_t offset, std::size_t count, std::size_t stride = 1) const noexcept -> bool {
    return offset <= data.size() && count <= (data.size() - offset) / stride;
  }

  auto word(std::size_t offset) const noexcept -> std::uint32_t {
    std::uint32_t value{};
    for (auto i = 0u; i < 4; ++i) value |= std::to_integer<std::uint32_t>(data[offset + i]) << (8 * i);
    return value;
  }

  auto name(std::size_t offset) const noexcept -> std::string_view {
    if (offset >= data.size()) return {};
    auto const remaining = data.subspan(offset);
    auto const text      = std::string_view{reinterpret_cast<char const*>(remaining.data()), remaining.size()};
    auto const n         = text.find('\0');
    return n == text.npos ? std::string_view{} : text.substr(0, n);
  }

  auto layout(Pass& pass) const -> bool {
    if (data.size() < 28) return false;
    auto const count = word(0), base = word(4), bindings = word(8), resources = word(12);
    auto const version = word(16) & 0xffffu;
    auto const stride  = version >= 0x501 ? 40uz : 32uz;
    if (!fits(base, count, 24) || !fits(resources, bindings, stride)) return false;
    bool user{};
    for (auto i = 0u; i < bindings; ++i) {
      auto const entry = resources + i * stride;
      auto const id    = name(word(entry));
      auto const type = word(entry + 4), slot = word(entry + 20);
      if (id.empty()) return false;
      if (type == 2) {
        if (slot == 8 && id == "dnc_backdrop") continue;
        if (slot >= 8 || word(entry + 24) != 1) return false;
        if (ranges::find(pass.textures, slot, &Texture::slot) == pass.textures.end())
          pass.textures.push_back({std::string{id}, slot});
      } else if (type == 0) {
        if (slot == 0 && id == "DncScene") continue;
        if (slot != 1 || id != "UserParams") return false;
        user = true;
      }
    }
    if (!user) return true;
    for (auto i = 0u; i < count; ++i) {
      auto const entry = base + 24uz * i;
      if (name(word(entry)) != "UserParams") continue;
      auto const vars = word(entry + 4), offset = word(entry + 8), size = word(entry + 12);
      auto const step = version >= 0x500 ? 40uz : 24uz;
      if (!size || size > 65536 || !fits(offset, vars, step) || vars > size / 4) return false;
      if (pass.cbuffer_size && pass.cbuffer_size != size) return false;
      std::vector<Constant> constants;
      bytecode              defaults(size);
      for (auto j = 0u; j < vars; ++j) {
        auto const v     = offset + j * step;
        auto const id    = name(word(v));
        auto const start = word(v + 4), length = word(v + 8), t = word(v + 16), initial = word(v + 20);
        if (id.empty() || start > size || length > size - start || !fits(t, 16)) return false;
        auto const cls = word(t) & 65535u, kind = word(t) >> 16, rows = word(t + 4) & 65535u, cols = word(t + 4) >> 16,
                   elements = word(t + 8) & 65535u;
        if (initial) {
          if (!fits(initial, length)) return false;
          ranges::copy(data.subspan(initial, length), defaults.data() + start);
        }
        constants.push_back(
          {std::string{id},
           start,
           length,
           rows,
           cols,
           elements,
           cls == 2,
           kind == 2    ? scalar_type::int_type
           : kind == 19 ? scalar_type::uint_type
           : kind == 1  ? scalar_type::bool_type
                        : scalar_type::float_type,
           {}}
        );
      }
      if (pass.cbuffer_size) return constants == pass.constants && defaults == pass.defaults;
      pass.cbuffer_size = size;
      pass.constants    = std::move(constants);
      pass.defaults     = std::move(defaults);
      return true;
    }
    return false;
  }
};
}  // namespace

auto reflect(Bytes bytes, Pass& pass, bool vertex) -> std::expected<void, std::string> {
  Block file{bytes};
  if (
    bytes.size() < 32 || file.word(0) != 0x43425844 || file.word(24) != bytes.size() || !file.fits(32, file.word(28), 4)
  )
    return std::unexpected("Invalid DXBC header");
  bool found{};
  for (auto i = 0u; i < file.word(28); ++i) {
    auto const offset = static_cast<std::size_t>(file.word(32 + 4uz * i));
    if (!file.fits(offset, 8) || !file.fits(offset + 8, file.word(offset + 4)))
      return std::unexpected("Truncated DXBC chunk");
    Block      b{bytes.subspan(offset + 8, file.word(offset + 4))};
    auto const tag = file.word(offset);
    if (tag == 0x46454452) {
      if (found || !b.layout(pass)) return std::unexpected("Invalid RDEF constant or resource layout");
      found = true;
    } else if (vertex && (tag == 0x4e475349 || tag == 0x31475349)) {
      auto const stride = tag == 0x4e475349 ? 24uz : 32uz;
      if (!b.fits(0, 8) || !b.fits(b.word(4), b.word(0), stride)) return std::unexpected("Invalid vertex signature");
      for (auto j = 0u; j < b.word(0); ++j) {
        auto const id = b.name(b.word(b.word(4) + j * stride + (stride == 24 ? 0 : 4)));
        if (id.empty()) return std::unexpected("Invalid semantic name");
        if (ranges::equal(id, std::string_view{"BLENDWEIGHT"}, {}, [](char c) {
          return c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c;
        }))
          pass.skin = true;
      }
    }
  }
  if (!found) return std::unexpected("Missing DXBC RDEF");
  return {};
}
}  // namespace engine::shader::effect
