module dnc.engine.asset.elfreina;
import std;
import dnc.engine.core.type;
import dnc.engine.core.math;
import dnc.engine.asset.unicode;
import dnc.engine.session.render_type;

namespace engine::mesh {
using math::Mat4;
using math::Vec3;
using math::Vec4;

namespace {
constexpr auto bone_limit    = 256u;
constexpr auto integer_limit = std::numeric_limits<int>::max();

struct Parser {
  std::string_view rest, token{};
  int              line{1};
  ParseError       error{};
  Elfreina         model{};
  std::set<int>    mentioned{};

  auto fail(std::wstring_view message = L"Invalid mesh count or index") -> void {
    if (!error.line) error = {line, std::wstring(message)};
    token = {};
    rest  = {};
  }

  auto next() -> void {
    token = {};
    while (!rest.empty()) {
      char c = rest.front();
      if (c == '\n' || c == '\r' || c == ' ' || c == '\t') {
        if (c == '\n' || (c == '\r' && !rest.starts_with("\r\n"))) ++line;
        rest.remove_prefix(1);
        continue;
      }
      if (rest.starts_with("//")) {
        rest.remove_prefix(std::ranges::min(rest.size(), rest.find_first_of("\n\r")));
        continue;
      }
      if (rest.starts_with("/*")) {
        auto end = rest.find("*/", 2);
        if (end == rest.npos) return fail(L"Unclosed comment");
        line += static_cast<int>(std::ranges::count(rest.substr(0, end), '\n'));
        rest.remove_prefix(end + 2);
        continue;
      }
      std::size_t n = 1;
      if (c == '"') {
        auto end = rest.find('"', 1);
        if (end == rest.npos || rest.find_first_of("\r\n") < end) return fail(L"Unclosed string");
        n = end + 1;
      } else if (auto end = rest.find_first_of(" \t\r\n{}=,:;\"/"); end != 0) n = std::ranges::min(end, rest.size());
      token = rest.substr(0, n);
      rest.remove_prefix(n);
      return;
    }
  }

  auto take() -> std::string_view {
    auto v = token;
    if (v.empty()) fail(L"Unexpected end of file");
    else next();
    return v;
  }

  auto accept(std::string_view s) -> bool {
    if (token != s) return false;
    next();
    return true;
  }

  auto expect(std::string_view s) -> void {
    if (!accept(s)) fail(token.empty() ? L"Unexpected end of file" : L"Unexpected mesh token");
  }

  auto more() -> bool {
    if (error.line) return false;
    if (token.empty()) fail(L"Unexpected end of file");
    return !error.line && !accept("}");
  }

  auto skip() -> void {
    if (accept("=")) {
      if (!token.empty() && token != "{" && token != "}") {
        next();
        return;
      }
    }
    if (!accept("{")) return;
    int depth = 1;
    while (depth && !error.line) {
      auto v = take();
      if (v == "{") ++depth;
      else if (v == "}") --depth;
    }
  }

  template<class T>
  auto number() -> T {
    auto s = token;
    if (s.starts_with('+')) s.remove_prefix(1);
    T v{};
    if (s.empty()) {
      fail(L"Missing number");
      return {};
    }
    auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
    if (ec != std::errc{} || end != s.data() + s.size() || !std::isfinite(v)) {
      fail(L"Invalid number");
      return {};
    }
    next();
    return v;
  }

  auto real() -> float { return number<float>(); }

  auto count() -> std::size_t {
    expect("=");
    return number<unsigned>();
  }

  auto quoted_name() -> std::wstring {
    if (!token.starts_with('"')) {
      fail(L"Expected quoted name");
      return {};
    }
    auto v     = take();
    auto inner = v.substr(1, v.size() - 2);
    if (auto utf8 = text::from_utf8(inner)) return std::move(*utf8);
    auto decoded = text::decode_text(std::as_bytes(std::span(inner)), text::script_codepage());
    if (!decoded) {
      fail(L"Invalid text encoding");
      return {};
    }
    return std::move(decoded->text);
  }

  auto name() -> std::wstring {
    expect("=");
    return quoted_name();
  }

  auto vec() -> Vec3 {
    float x = real();
    expect(":");
    float y = real();
    expect(":");
    return {x, y, real()};
  }

  auto matrix(bool flexible = false) -> Mat4 {
    Mat4 m{};
    bool first = true;
    for (auto& row: m.m)
      for (auto& value: row) {
        if (flexible) {
          while (token == ":" || token == "," || token == ";") next();
        } else if (!first) expect(":");
        value = real();
        first = false;
      }
    return m;
  }

  auto material() -> void {
    expect("{");
    auto& m = model.materials.emplace_back();
    while (more()) {
      auto key = take();
      if (key == "Name") m.name = name();
      else if (key == "TextureFilename") m.texture = name();
      else if (key == "SpecularSharpness") {
        expect("=");
        m.sharpness = real();
      } else if (key == "Diffuse" || key == "Ambient" || key == "Emissive" || key == "Specular") {
        expect("=");
        auto alpha = real();
        expect(":");
        auto  rgb   = vec();
        auto& color = key == "Diffuse"  ? m.diffuse
                    : key == "Ambient"  ? m.ambient
                    : key == "Emissive" ? m.emissive
                                        : m.specular;
        color       = {rgb.x, rgb.y, rgb.z, alpha};
      } else skip();
    }
  }

  using Weights = std::vector<std::vector<Influence>>;

  auto blends(Weights& weights) -> void {
    expect("{");
    while (more()) {
      if (take() != "BlendPart") {
        skip();
        continue;
      }
      expect("{");
      expect("BoneName");
      auto bone = name();
      expect("TransformIndex");
      auto index = count();
      if (index >= model.bones.size()) return fail();
      model.bones[index].name = std::move(bone);
      expect("VertexBlend");
      expect("{");
      while (more()) {
        auto vertex = number<unsigned>();
        expect(",");
        float weight = real();
        if (vertex >= weights.size() || weight < 0) return fail();
        weights[vertex].push_back({static_cast<std::uint8_t>(index), weight});
      }
      expect("}");
    }
  }

  auto reduce(Part& part, Weights& weights) -> void {
    std::vector<double> total(model.bones.size());
    for (std::size_t i = 0; i < weights.size(); ++i) {
      auto& values = weights[i];
      if (values.empty()) continue;
      auto& dest = part.vertices[i].weights;
      if (values.size() > dest.size()) {
        std::ranges::stable_sort(values, std::greater{}, &Influence::weight);
        values.resize(dest.size());
      }
      double sum{};
      for (auto v: values) sum += v.weight;
      for (std::size_t j = 0; j < values.size(); ++j) {
        auto v = values[j];
        if (sum > 1.) v.weight = static_cast<float>(v.weight / sum);
        dest[j]        = v;
        total[v.bone] += v.weight;
      }
    }
    for (std::size_t i = 0; i < total.size(); ++i)
      if (total[i] >= total[part.depth_bone]) part.depth_bone = i;
  }

  auto mesh() -> void {
    expect("{");
    auto&                      part = model.parts.emplace_back();
    Weights                    weights;
    std::size_t                vertices{}, faces{};
    std::set<std::string_view> seen;
    while (more()) {
      auto key = take();
      if (!seen.insert(key).second) return fail(L"Duplicate mesh field");
      if (key == "Name") part.name = name();
      else if (key == "VertexCount") {
        vertices = count();
        if (vertices > 65536 || vertices > rest.size() + token.size()) return fail();
        part.vertices.resize(vertices);
        weights.resize(vertices);
      } else if (key == "FaceCount") {
        faces = count();
        if (faces > integer_limit / 3) return fail();
      } else if (key == "Positions" || key == "Normals" || key == "TextureUV") {
        expect("{");
        for (auto& v: part.vertices) {
          if (error.line) return;
          if (key == "Positions") v.position = vec();
          else if (key == "Normals") v.normal = vec();
          else {
            float u = real();
            expect(":");
            v.uv = {u, real()};
          }
        }
        expect("}");
      } else if (key == "BlendList") blends(weights);
      else if (key == "VertexIndices") {
        expect("{");
        for (std::size_t i = 0; i < faces && !error.line; ++i) {
          if (number<int>() != 3) return fail(L"A face does not have three vertices.");
          for (int j = 0; j < 3; ++j) {
            expect(j ? ":" : ",");
            auto v = number<unsigned>();
            if (v >= vertices) return fail();
            part.indices.push_back(static_cast<std::uint16_t>(v));
          }
        }
        expect("}");
      } else if (key == "Attributes") {
        expect("{");
        for (std::size_t i = 0; i < faces && !error.line; ++i) {
          auto v = number<unsigned>();
          if (v >= model.materials.size()) return fail(L"Invalid mesh material");
          if (i && part.material != v) return fail(L"Multiple materials per object are not supported.");
          part.material = v;
        }
        expect("}");
      } else skip();
    }
    if (
      !vertices
      || !seen.contains("Positions")
      || !faces
      || part.indices.size() != 3 * faces
      || part.material >= model.materials.size()
    )
      return fail();
    reduce(part, weights);
  }

  auto container() -> void {
    expect("{");
    std::size_t parts{}, materials{};
    bool        offsets{}, declared{};
    while (more()) {
      auto key = take();
      if (key == "BoneCount") {
        if (declared) return fail();
        declared = true;
        auto n   = count();
        if (n > bone_limit) return fail();
        model.bones.resize(n);
      } else if (key == "MeshCount") parts = count();
      else if (key == "BoneNames") {
        expect("{");
        for (auto& bone: model.bones) {
          bone.name = quoted_name();
          if (token == ",") next();
        }
        expect("}");
      } else if (key == "OffsetMatrices") {
        expect("{");
        if (offsets) return fail();
        offsets = true;
        for (auto& bone: model.bones) bone.offset = matrix(true);
        if (token == "," || token == ";") next();
        expect("}");
      } else if (key == "Materials") {
        expect("{");
        while (more()) {
          auto field = take();
          if (field == "MaterialCount") materials = count();
          else if (field == "Material") material();
          else skip();
        }
        if (materials != model.materials.size()) return fail();
      } else if (key == "Mesh") mesh();
      else skip();
    }
    if (parts != model.parts.size() || (!offsets && !model.bones.empty())) fail();
  }

  auto bone_index() -> int {
    auto id = name();
    auto it = std::ranges::find(model.bones, id, &Bone::name);
    if (it == model.bones.end()) {
      fail(L"Unknown bone");
      return -1;
    }
    return static_cast<int>(it - model.bones.begin());
  }

  auto node(int parent) -> void {
    expect("{");
    int index = -1;
    while (more()) {
      auto key = take();
      if (key == "NodeName") {
        if (index != -1) return fail();
        index = bone_index();
        if (index < 0 || !mentioned.insert(index).second) return fail(L"Invalid bone hierarchy");
        model.bones[static_cast<std::size_t>(index)].parent = parent;
      } else if (key == "InitPostureMatrix") {
        if (index < 0) return fail(L"Missing bone name");
        expect("=");
        model.bones[static_cast<std::size_t>(index)].rest = matrix();
      } else if (key == "Node") {
        if (index < 0) return fail();
        node(index);
      } else skip();
    }
    if (index < 0) fail();
  }

  auto track(Animation& a) -> void {
    expect("{");
    Track t;
    int   index = -1;
    while (more()) {
      auto k = take();
      if (k == "NodeName") index = bone_index();
      else if (k == "TimeKeys" || k == "TransKeys" || k == "ScaleKeys" || k == "RotateKeys") {
        expect("{");
        while (more()) {
          if (k == "TimeKeys") {
            t.times.push_back(real());
            if (token == ",") next();
          } else if (k == "TransKeys") t.translation.push_back(vec());
          else if (k == "ScaleKeys") t.scale.push_back(vec());
          else {
            auto v = vec();
            expect(":");
            t.rotation.push_back({v.x, v.y, v.z, real()});
          }
        }
      } else skip();
    }
    if (index < 0 || std::cmp_greater_equal(index, a.tracks.size()) || !t.valid())
      return fail(L"Invalid animation keys");
    a.tracks[static_cast<std::size_t>(index)] = std::move(t);
  }

  auto animation() -> void {
    expect("{");
    Animation a;
    a.tracks.resize(model.bones.size());
    std::wstring id;
    while (more()) {
      auto k = take();
      if (k == "AnimationName") id = name();
      else if (k == "AnimationTime") {
        expect("=");
        a.duration = number<int>();
      } else if (k == "FrameParSecond") {
        expect("=");
        a.fps = number<int>();
      } else if (k == "Loop") {
        expect("=");
        a.loop = take() == "True";
      } else if (k == "BoneAnimation") {
        expect("{");
        while (more()) {
          if (take() == "AnimationPart") track(a);
          else skip();
        }
      } else skip();
    }
    if (!model.animations.try_emplace(std::move(id), std::move(a)).second) fail();
  }

  auto parse() -> void {
    if (rest.size() >= integer_limit) return fail();
    if (rest.starts_with("\xef\xbb\xbf")) rest.remove_prefix(3);
    next();
    bool found{};
    while (!token.empty()) {
      auto key = take();
      if (key == "MeshContainer") {
        if (found) return fail();
        found = true;
        container();
      } else if (key == "HierarchyList") {
        expect("{");
        while (more()) {
          if (take() == "Node") node(-1);
          else skip();
        }
      } else if (key == "AnimationList") {
        std::optional<std::size_t> n;
        expect("{");
        while (more()) {
          auto k = take();
          if (k == "AnimationCount") n = count();
          else if (k == "AnimationData") animation();
          else skip();
        }
        if (n && *n != model.animations.size()) return fail();
      } else if (key == "}") return fail();
      else skip();
    }
    if (!found) fail(L"Missing MeshContainer");
  }
};

auto compose(Vec3 p, Vec3 scale, Vec4 orientation) -> Mat4 {
  auto const [x, y, z, w] = orientation;
  Mat4 rotation{
    {{{1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w), 0},
      {2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w), 0},
      {2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y), 0},
      {0, 0, 0, 1}}}
  };
  return math::mul(math::mul(math::scale(scale.x, scale.y, scale.z), rotation), math::translation(p.x, p.y, p.z));
}

auto unit(Vec4 q) noexcept -> Vec4 {
  auto const length = math::dot(q, q);
  return length > 0 && std::isfinite(length) ? q * (1.f / std::sqrt(length)) : Vec4{0, 0, 0, 1};
}

auto evaluate(Curve const& curve, float time, Vec4 fallback, bool rotate = false) -> Vec4 {
  auto const& times = curve.times;
  if (times.empty()) return fallback;
  auto const  cubic = curve.interpolation == Interpolation::cubic;
  auto const& v     = curve.values;
  auto const  key   = [&](std::size_t i) { return v[cubic ? 3 * i + 1 : i]; };
  if (time <= times.front()) return key(0);
  if (time >= times.back()) return key(times.size() - 1);
  auto const b = static_cast<std::size_t>(std::ranges::upper_bound(times, time) - times.begin());
  auto const a = b - 1;
  auto const x = key(a), y = key(b);
  if (curve.interpolation == Interpolation::step) return x;
  auto const span = times[b] - times[a], t = (time - times[a]) / span;
  if (cubic) {
    // glTF Appendix C stores in-tangent, value, out-tangent per key in seconds.
    auto const t2 = t * t, t3 = t2 * t;
    return x * (2 * t3 - 3 * t2 + 1)
         + v[3 * a + 2] * (span * (t3 - 2 * t2 + t))
         + y * (3 * t2 - 2 * t3)
         + v[3 * b] * (span * (t3 - t2));
  }
  if (!rotate) return x * (1 - t) + y * t;
  auto const cosine = math::dot(x, y);
  auto const end    = cosine < 0 ? y * -1.f : y;
  auto const angle  = std::acos(std::ranges::min(1.f, std::abs(cosine)));
  // As for ELEM, use normalized lerp within one milliradian.
  if (angle < 0.001f) return x * (1 - t) + end * t;
  return (x * std::sin((1 - t) * angle) + end * std::sin(t * angle)) * (1.f / std::sin(angle));
}

auto local_matrix(NodeTrack const& track, double frame, int fps) -> Mat4 {
  auto const seconds = std::isfinite(frame) && fps > 0 ? static_cast<float>(frame / fps) : 0.f;
  auto const p       = evaluate(track.translation, seconds, track.position);
  auto const s       = evaluate(track.scale, seconds, track.size);
  return compose({p.x, p.y, p.z}, {s.x, s.y, s.z}, unit(evaluate(track.rotation, seconds, track.orientation, true)));
}

struct SampleTime {
  int    duration{};
  double value{};
};

auto sample(Track const& track, SampleTime tick) -> Mat4 {
  auto [duration, time] = tick;
  if (track.times.empty()) return math::identity();
  auto const& times = track.times;
  std::size_t next{};
  float       length = static_cast<float>(duration);
  while (next + 1 < times.size() && std::trunc(length * times[next]) < time) ++next;
  auto  prev = next ? next - 1 : 0;
  float span = length * times[next] - length * times[prev];
  float t    = span != 0 ? static_cast<float>(time - length * times[prev]) / span : 0;
  if (!std::isfinite(t)) t = 0;
  auto interpolate = [&](auto const& keys) { return keys[prev] + (keys[next] - keys[prev]) * t; };
  auto p           = interpolate(track.translation);
  auto scale       = interpolate(track.scale);
  auto safe        = [](Vec4 q) noexcept {
    auto n = math::dot(q, q);
    if (!(n > 0) || !std::isfinite(n)) return Vec4{0, 0, 0, 1};
    return q * (1.f / std::sqrt(n));
  };
  auto  a = safe(track.rotation[prev]), b = safe(track.rotation[next]);
  float d = math::dot(a, b), angle = std::acos(std::ranges::min(1.f, std::abs(d)));
  float s = 1 - t, u = t;
  if (angle > 0.001f) {
    s = std::sin((1 - t) * angle) / std::sin(angle);
    u = std::sin(t * angle) / std::sin(angle);
  }
  auto [x, y, z, w] = safe(a * s + b * (d < 0 ? -u : u));
  return compose(p, scale, {x, y, z, w});
}
}  // namespace

auto parse_elfreina(std::span<std::byte const> source) -> std::expected<Elfreina, ParseError> {
  if (source.empty()) return parse_elfreina(std::string_view{});
  std::string chars;
  chars.resize_and_overwrite(source.size(), [&](char* out, std::size_t) {
    std::ranges::transform(source, out, [](std::byte byte) { return std::bit_cast<char>(byte); });
    return source.size();
  });
  return parse_elfreina(std::string_view(chars));
}

auto parse_elfreina(std::string_view source) -> std::expected<Elfreina, ParseError> {
  Parser parser{source};
  parser.parse();
  if (parser.error.line) return std::unexpected(std::move(parser.error));
  return std::move(parser.model);
}

auto Track::valid() const noexcept -> bool {
  return times.size() == translation.size()
      && times.size() == rotation.size()
      && times.size() == scale.size()
      && std::ranges::all_of(times, [](float t) { return t >= 0 && t <= 1; })
      && std::ranges::is_sorted(times);
}

auto Animation::time(double frame) const noexcept -> int {
  if (fps <= 0 || duration <= 0 || !std::isfinite(frame) || frame <= 0) return 0;
  double t = std::trunc(1000.0 / fps * frame);
  if (!std::isfinite(t)) return 0;
  if (loop) t = std::fmod(t, duration);
  else t = std::ranges::min(t, static_cast<double>(duration));
  return std::isfinite(t) && t >= 0 && t <= integer_limit ? static_cast<int>(t) : 0;
}

auto Elfreina::matrices(Pose pose) const -> result<std::vector<Mat4>> {
  auto it = animations.find(pose.animation);
  if (it == animations.end() || bones.size() > bone_limit) return std::unexpected{error::invalid_argument};
  auto const& a      = it->second;
  auto const  modern = !a.nodes.empty();
  if ((modern ? a.nodes.size() : a.tracks.size()) != bones.size()) return std::unexpected{error::invalid_argument};
  auto                       time = a.time(pose.frame);
  std::vector<Mat4>          world(bones.size()), result(bones.size());
  std::vector<unsigned char> state(bones.size());
  auto                       visit = [&](this auto const& self, std::size_t i) -> bool {
    if (i >= bones.size() || state[i] == 1) return false;
    if (state[i] == 2) return true;
    state[i]         = 1;
    auto const& bone = bones[i];
    if (bone.parent < -1 || (!modern && !a.tracks[i].valid())) return false;
    auto m = math::mul(
      modern ? local_matrix(a.nodes[i], pose.frame, a.fps)
             : sample(a.tracks[i], {a.duration, static_cast<double>(time)}),
      bone.rest
    );
    if (bone.parent >= 0) {
      if (!self(static_cast<std::size_t>(bone.parent))) return false;
      m = math::mul(m, world[static_cast<std::size_t>(bone.parent)]);
    }
    world[i]  = m;
    result[i] = math::mul(bone.offset, m);
    state[i]  = 2;
    return true;
  };
  for (std::size_t i = 0; i < bones.size(); ++i)
    if (!visit(i)) return std::unexpected{error::invalid_argument};
  return result;
}

auto Elfreina::bone_matrix(Pose pose, std::wstring_view name, Placement transform) const -> std::optional<Mat4> {
  auto bone = std::ranges::find(bones, name, &Bone::name);
  if (bone == bones.end()) return {};
  auto values = matrices(pose);
  if (!values) return {};
  Mat4 inverse{};
  if (!session::inverse(&inverse, nullptr, &bone->offset)) return {};
  auto m         = math::mul(inverse, (*values)[static_cast<std::size_t>(bone - bones.begin())]);
  auto [s, a, p] = transform;
  auto rad       = [](double deg) { return static_cast<float>(deg * (std::numbers::pi_v<float> / 180.f)); };
  auto rot = math::mul(math::mul(math::rotation_z(rad(a.z)), math::rotation_x(rad(a.x))), math::rotation_y(rad(a.y)));
  return math::mul(math::mul(math::mul(m, math::scale(s.x, s.y, s.z)), rot), math::translation(p.x, p.y, p.z));
}
}  // namespace engine::mesh
