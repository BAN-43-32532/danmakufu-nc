module dnc.engine.asset.mesh;
import std;
import dnc.engine.core.parse;
import dnc.engine.asset.unicode;

namespace ranges = std::ranges;

namespace engine::mesh {
namespace {
using View = std::string_view;

struct Tokens: parse::Cursor {
  explicit Tokens(View input) noexcept: Cursor{input} {}

  auto trim() noexcept -> void { Cursor::trim(" \t\r"); }

  auto take(char c) noexcept -> bool {
    trim();
    return Cursor::take(c);
  }

  auto word() -> View {
    trim();
    auto const n    = ranges::min(rest.size(), rest.find_first_of(" \t\r(){}"));
    auto const name = rest.substr(0, n);
    rest.remove_prefix(n);
    return name;
  }

  auto quoted(std::wstring& dest) -> bool {
    if (!take('"')) return false;
    auto const n = rest.find('"');
    if (n == View::npos) return false;
    auto name = text::decode_text(std::as_bytes(std::span(rest).first(n)), text::script_codepage());
    if (!name) return false;
    dest = std::move(name->text);
    rest.remove_prefix(n + 1);
    return true;
  }

  template<class T>
  auto number() -> T {
    trim();
    take('+');
    T v{};

    if (!Cursor::number(v)) return {};
    return v;
  }

  auto real() -> float { return static_cast<float>(number<double>()); }

  auto integer() -> std::int32_t { return number<std::int32_t>(); }

  auto next() -> View {
    while (!rest.empty()) {
      auto const n = rest.find_first_of("\r\n");
      Tokens     line{rest.substr(0, n)};
      rest = n == View::npos ? View{} : rest.substr(n + 1);
      line.trim();
      if (!line.rest.empty()) return line.rest;
    }
    return {};
  }

  // Return a view into the original line, including quoted paths containing parentheses.
  auto argument() -> Tokens {
    auto invalid = [] {
      Tokens result{View{}};
      result.reject(parse::Error::delimiter);
      return result;
    };
    auto selected = branch();
    selected.trim(" \t\r");
    if (!selected.take('(')) return invalid();

    bool       quoted{};
    auto const input = selected.rest;
    while (!selected.rest.empty()) {
      if (selected.take('"')) quoted = !quoted;
      else if (!quoted && selected.take(')')) {
        if (!commit(selected)) return invalid();
        return Tokens{input.substr(0, input.size() - rest.size() - 1)};
      } else selected.rest.remove_prefix(1);
    }
    return invalid();
  }
};

enum class Property : std::uint8_t { other, color, texture, power, diffuse, ambient, specular, emissive };

struct MaterialSchema {
  Property col{Property::color}, tex{Property::texture}, power{Property::power};
  Property dif{Property::diffuse}, amb{Property::ambient}, spc{Property::specular}, emi{Property::emissive};
};

auto material(Tokens line, Material& m) -> bool {
  if (!line.quoted(m.name)) return false;
  Color base;
  while (true) {
    auto const key = line.word();
    if (key.empty()) return true;
    auto args = line.argument();
    if (!args.valid()) return false;
    auto& s = m.surface;

    MaterialSchema schema{};
    auto           property = Property::other;
    if (!parse::field(schema, key, [&](Property value, std::size_t) { property = value; })) {
      // Unknown quoted attributes still replace the material name in Woo.
      args.trim();
      if (args.rest.starts_with('"') && !args.quoted(m.name)) return false;
      continue;
    }
    if (property == Property::color) base = {args.real(), args.real(), args.real(), args.real()};
    else if (property == Property::texture) {
      if (!args.quoted(m.texture)) return false;
    } else if (property == Property::power) s.power = args.real();
    else {
      auto const f     = args.real();
      auto&      color = property == Property::diffuse  ? s.diffuse
                       : property == Property::ambient  ? s.ambient
                       : property == Property::specular ? s.specular
                                                        : s.emissive;
      color            = {base.r * f, base.g * f, base.b * f, base.a};
    }
    if (!args.valid()) return false;
  }
}

struct Group {
  Batch       batch;
  std::size_t unused{};
};

auto face(
  Tokens                         line,
  std::span<math::Vec3 const>    points,
  std::map<std::int32_t, Group>& groups,
  std::size_t                    materials,
  MqoMode                        mode
) -> bool {
  auto const count = line.number<std::size_t>();
  if (!line.valid() || !count || count > line.rest.size() / 2) return false;
  auto                  id       = std::int32_t{-1};
  bool const            extended = mode == MqoMode::extended;
  std::array<Vertex, 4> corners{};
  std::vector<Vertex>   polygon;
  std::span<Vertex>     v;
  if (count == 3 || count == 4) v = std::span{corners}.first(count);
  else if (extended && count > 4) {
    polygon.resize(count);
    v = polygon;
  }
  bool indexed = false;
  while (true) {
    auto const key = line.word();
    if (key.empty()) break;
    auto args = line.argument();
    if (!args.valid()) return false;
    if (key == "V") {
      for (std::size_t i = 0; i < count; ++i) {
        auto const j = args.number<std::size_t>();
        if (j >= points.size()) return false;
        if (!v.empty()) v[i].position = points[j];
      }
      indexed = true;
    } else if (key == "M") {
      id = args.integer();
      if (id < -1 || (id >= 0 && static_cast<std::size_t>(id) >= materials)) return false;
    } else if (key == "UV")
      for (std::size_t i = 0; i < count; ++i) {
        auto const uv = math::Vec2{args.real(), args.real()};
        if (!v.empty()) v[i].uv = uv;
      }
    if (!args.valid()) return false;
  }
  if (!indexed) return false;
  // Woo reserves six zero vertices at the end of this material for each unsupported polygon.
  if (v.empty()) {
    if (extended) return true;
    groups[id].unused        += 6;
    groups[id].batch.material = id;
    return true;
  }
  auto& group         = groups[id].batch;
  group.material      = id;
  auto const triangle = [&](Vertex a, Vertex b, Vertex c) {
    a.normal = b.normal = c.normal = math::normalize(math::cross(b.position - a.position, c.position - a.position));
    group.vertices.push_back(a);
    group.vertices.push_back(b);
    group.vertices.push_back(c);
  };
  if (extended && count == 4) {
    triangle(v[0], v[1], v[3]);
    triangle(v[1], v[2], v[3]);
  } else if (count == 4) {
    triangle(v[0], v[1], v[2]);
    triangle(v[2], v[3], v[0]);
  } else {
    for (std::size_t i = 1; i + 1 < count; ++i) triangle(v[0], v[i], v[i + 1]);
  }
  return true;
}

auto skip_block(Tokens& input, View first_line) -> bool {
  std::size_t depth = 0;
  auto        scan  = [&](View line) {
    bool quoted = false;
    for (char c: line) {
      if (c == '"') quoted = !quoted;
      else if (!quoted) {
        if (c == '{') ++depth;
        else if (c == '}') {
          if (!depth) return false;
          --depth;
        }
      }
    }
    return true;
  };
  if (!scan(first_line)) return false;
  while (depth) {
    auto const line = input.next();
    if (line.empty() || !scan(line)) return false;
  }
  return true;
}

struct Tint {
  std::size_t batch;
  Color       color;
};

auto object(Tokens& input, Model& model, MqoMode mode, std::vector<Tint>& tints) -> bool {
  Color                         tint{1, 1, 1, 1};
  bool                          tinted{};
  bool                          visible = true;
  std::vector<math::Vec3>       points;
  std::map<std::int32_t, Group> groups;
  while (true) {
    Tokens line{input.next()};
    if (line.rest.empty()) return false;
    if (line.take('}')) break;
    auto const key = line.word();
    if (key == "visible") {
      visible = line.integer() == 15;
      if (!line.valid()) return false;
    } else if (mode == MqoMode::extended && key == "color") {
      tint = {line.real(), line.real(), line.real(), 1};
      if (!line.valid()) return false;
    } else if (mode == MqoMode::extended && key == "color_type") {
      tinted = line.integer() == 1;
      if (!line.valid()) return false;
    } else if (key == "vertex" || key == "face") {
      auto const n = line.number<std::size_t>();
      if (!line.valid() || !line.take('{') || n > input.rest.size()) return false;
      if (key == "vertex") points.reserve(n);
      for (std::size_t i = 0; i < n; ++i) {
        Tokens row{input.next()};
        if (key == "vertex") {
          points.push_back({row.real(), row.real(), -row.real()});
          if (!row.valid()) return false;
        } else if (!face(row, points, groups, model.materials.size(), mode)) return false;
      }
      if (!input.next().starts_with('}')) return false;
    } else if (!skip_block(input, line.rest)) return false;
  }
  if (visible)
    for (auto& item: groups) {
      auto& b = item.second.batch;
      b.vertices.resize(b.vertices.size() + item.second.unused);
      if (tinted) tints.push_back({model.batches.size(), tint});
      model.batches.push_back(std::move(b));
    }
  return true;
}
}  // namespace

auto parse_mqo(std::span<std::byte const> bytes, MqoMode mode) -> result<Model> {
  constexpr auto invalid = std::unexpected(error::invalid_stream);
  if (bytes.empty()) return invalid;
  View        source(reinterpret_cast<char const*>(bytes.data()), bytes.size());
  std::string converted;
  // Numeric syntax is ASCII in UTF-8 and CP932. Transcode only persisted
  // names on these paths. UTF-16 needs a single normalized backing store.
  if (source.starts_with("\xff\xfe") || source.starts_with("\xfe\xff") || source.contains('\0')) {
    auto const decoded = text::decode_text(bytes, text::script_codepage());
    if (!decoded) return invalid;
    auto encoded = text::to_utf8(decoded->text);
    if (!encoded) return invalid;
    converted = std::move(*encoded);
    source    = converted;
  } else if (source.starts_with("\xef\xbb\xbf")) source.remove_prefix(3);
  Tokens            input{source};
  Model             model;
  std::vector<Tint> tints;
  bool              found = false;
  while (!input.rest.empty()) {
    Tokens     line{input.next()};
    auto const key = line.word();
    if (key == "Material") {
      auto const n = line.number<std::size_t>();
      if (!line.valid() || !line.take('{') || n > input.rest.size()) return invalid;
      for (std::size_t i = 0; i < n; ++i)
        if (!material(Tokens{input.next()}, model.materials.emplace_back())) return invalid;
      if (!input.next().starts_with('}')) return invalid;
    } else if (key == "Object") {
      if (!line.rest.contains('{') || !object(input, model, mode, tints)) return invalid;
      found = true;
    } else if (!skip_block(input, line.rest)) return invalid;
  }
  if (!found) return invalid;
  // Keep generated materials out of the index space while reading the file.
  for (auto const& [index, tint]: tints) {
    auto&    b = model.batches[index];
    Material copy{};
    if (b.material >= 0) copy = model.materials[static_cast<std::size_t>(b.material)];
    else copy.surface.diffuse = copy.surface.ambient = Color{1, 1, 1, 1};
    auto& surface = copy.surface;
    for (auto* color: {&surface.diffuse, &surface.ambient, &surface.emissive, &surface.specular}) {
      color->r *= tint.r;
      color->g *= tint.g;
      color->b *= tint.b;
    }
    if (!std::in_range<std::int32_t>(model.materials.size())) return invalid;
    b.material = static_cast<std::int32_t>(model.materials.size());
    model.materials.push_back(std::move(copy));
  }
  return model;
}
}  // namespace engine::mesh
