module dnc.engine.script.client;
import std;
import dnc.engine.core.callback;
import dnc.engine.script.bind;
import dnc.engine.core.directory;
import dnc.engine.core.type;
import dnc.engine.core.math;
import dnc.engine.asset.unicode;
import dnc.engine.core.utility;

namespace engine::runtime {
using utility::PathProperty;

namespace {
constexpr auto sx = std::to_underlying(script::Dialect::ph3sx);
constexpr auto zl = std::to_underlying(script::Dialect::zlabel);

enum class StandardConstant {
  INF[[= script::ScriptConst{.dialects = sx}]],
  NAN[[= script::ScriptConst{.dialects = sx}]],
  FLOAT_TYPE_SUBNORMAL[[= script::ScriptConst{.dialects = sx}]],
  FLOAT_TYPE_NORMAL[[= script::ScriptConst{.dialects = sx}]],
  FLOAT_TYPE_ZERO[[= script::ScriptConst{.dialects = sx}]],
  FLOAT_TYPE_INFINITY[[= script::ScriptConst{.dialects = sx}]],
  FLOAT_TYPE_NAN[[= script::ScriptConst{.dialects = sx}]],
  VAR_INT[[= script::ScriptConst{.dialects = sx}]],
  VAR_FLOAT[[= script::ScriptConst{.dialects = sx}]],
  VAR_CHAR[[= script::ScriptConst{.dialects = sx}]],
  VAR_BOOL[[= script::ScriptConst{.dialects = sx}]],
  VAR_ARRAY[[= script::ScriptConst{.dialects = sx}]],
  VAR_STRING[[= script::ScriptConst{.dialects = sx}]],
  LERP_LINEAR[[= script::ScriptConst{.dialects = sx}]],
  LERP_SMOOTH[[= script::ScriptConst{.dialects = sx}]],
  LERP_SMOOTHER[[= script::ScriptConst{.dialects = sx}]],
  LERP_ACCELERATE[[= script::ScriptConst{.dialects = sx}]],
  LERP_DECELERATE[[= script::ScriptConst{.dialects = sx}]],
  M_PI[[= script::ScriptConst{.dialects = sx}]],
  M_PI_2[[= script::ScriptConst{.dialects = sx}]],
  M_PI_4[[= script::ScriptConst{.dialects = sx}]],
  M_PI_X2[[= script::ScriptConst{.dialects = sx}]],
  M_PI_X4[[= script::ScriptConst{.dialects = sx}]],
  M_1_PI[[= script::ScriptConst{.dialects = sx}]],
  M_2_PI[[= script::ScriptConst{.dialects = sx}]],
  M_SQRTPI[[= script::ScriptConst{.dialects = sx}]],
  M_1_SQRTPI[[= script::ScriptConst{.dialects = sx}]],
  M_2_SQRTPI[[= script::ScriptConst{.dialects = sx}]],
  M_SQRT2[[= script::ScriptConst{.dialects = sx}]],
  M_SQRT2_2[[= script::ScriptConst{.dialects = sx}]],
  M_SQRT2_X2[[= script::ScriptConst{.dialects = sx}]],
  M_E[[= script::ScriptConst{.dialects = sx}]],
  M_LOG2E[[= script::ScriptConst{.dialects = sx}]],
  M_LOG10E[[= script::ScriptConst{.dialects = sx}]],
  M_LN2[[= script::ScriptConst{.dialects = sx}]],
  M_LN10[[= script::ScriptConst{.dialects = sx}]],
  M_PHI[[= script::ScriptConst{.dialects = sx}]],
  M_1_PHI[[= script::ScriptConst{.dialects = sx}]],
  STATUS_INVALID[[= script::ScriptConst{.dialects = sx}]],
  STATUS_LOADING[[= script::ScriptConst{.dialects = sx}]],
  STATUS_LOADED[[= script::ScriptConst{.dialects = sx}]],
  STATUS_RUNNING[[= script::ScriptConst{.dialects = sx}]],
  STATUS_PAUSED[[= script::ScriptConst{.dialects = sx}]],
  STATUS_CLOSING[[= script::ScriptConst{.dialects = sx}]],
};

// MSVC's UCRT exposes these category numbers to the two typed dialects.
// MinGW's fpclassify result is a bit mask and cannot be returned directly.
[[nodiscard]] constexpr auto script_class(double x) noexcept -> int {
  if (std::isnan(x)) return 2;
  if (std::isinf(x)) return 1;
  if (x == 0.) return 0;
  return std::isnormal(x) ? -1 : -2;
}

template<int I>
auto constant_value(script_machine* vm, int, value const*) -> value {
  [[maybe_unused]] constexpr double sqrtp = 1.772453850905516;
  constexpr auto                    key   = static_cast<StandardConstant>(I);
  if constexpr (key == StandardConstant::INF)
    return {vm->get_engine()->get_real_type(), std::numeric_limits<double>::infinity()};
  if constexpr (key == StandardConstant::NAN)
    return {vm->get_engine()->get_real_type(), std::numeric_limits<double>::quiet_NaN()};
  if constexpr (key == StandardConstant::FLOAT_TYPE_SUBNORMAL)
    return value::integer(script_class(std::numeric_limits<double>::denorm_min()));
  if constexpr (key == StandardConstant::FLOAT_TYPE_NORMAL) return value::integer(script_class(1.));
  if constexpr (key == StandardConstant::FLOAT_TYPE_ZERO) return value::integer(script_class(0.));
  if constexpr (key == StandardConstant::FLOAT_TYPE_INFINITY)
    return value::integer(script_class(std::numeric_limits<double>::infinity()));
  if constexpr (key == StandardConstant::FLOAT_TYPE_NAN)
    return value::integer(script_class(std::numeric_limits<double>::quiet_NaN()));
  if constexpr (key == StandardConstant::VAR_INT) return value::integer(1);
  if constexpr (key == StandardConstant::VAR_FLOAT) return value::integer(2);
  if constexpr (key == StandardConstant::VAR_CHAR) return value::integer(4);
  if constexpr (key == StandardConstant::VAR_BOOL) return value::integer(8);
  if constexpr (key == StandardConstant::VAR_ARRAY) return value::integer(16);
  if constexpr (key == StandardConstant::VAR_STRING) return value::integer(64);
  if constexpr (key == StandardConstant::LERP_LINEAR) return value::integer(0);
  if constexpr (key == StandardConstant::LERP_SMOOTH) return value::integer(1);
  if constexpr (key == StandardConstant::LERP_SMOOTHER) return value::integer(2);
  if constexpr (key == StandardConstant::LERP_ACCELERATE) return value::integer(3);
  if constexpr (key == StandardConstant::LERP_DECELERATE) return value::integer(4);
  if constexpr (key == StandardConstant::M_PI) return {vm->get_engine()->get_real_type(), std::numbers::pi};
  if constexpr (key == StandardConstant::M_PI_2) return {vm->get_engine()->get_real_type(), std::numbers::pi / 2};
  if constexpr (key == StandardConstant::M_PI_4) return {vm->get_engine()->get_real_type(), std::numbers::pi / 4};
  if constexpr (key == StandardConstant::M_PI_X2) return {vm->get_engine()->get_real_type(), 2 * std::numbers::pi};
  if constexpr (key == StandardConstant::M_PI_X4) return {vm->get_engine()->get_real_type(), 4 * std::numbers::pi};
  if constexpr (key == StandardConstant::M_1_PI) return {vm->get_engine()->get_real_type(), 1 / std::numbers::pi};
  if constexpr (key == StandardConstant::M_2_PI) return {vm->get_engine()->get_real_type(), 2 / std::numbers::pi};
  if constexpr (key == StandardConstant::M_SQRTPI) return {vm->get_engine()->get_real_type(), sqrtp};
  if constexpr (key == StandardConstant::M_1_SQRTPI) return {vm->get_engine()->get_real_type(), 1 / sqrtp};
  if constexpr (key == StandardConstant::M_2_SQRTPI) return {vm->get_engine()->get_real_type(), 2 / sqrtp};
  if constexpr (key == StandardConstant::M_SQRT2) return {vm->get_engine()->get_real_type(), std::numbers::sqrt2};
  if constexpr (key == StandardConstant::M_SQRT2_2) return {vm->get_engine()->get_real_type(), std::numbers::sqrt2 / 2};
  if constexpr (key == StandardConstant::M_SQRT2_X2)
    return {vm->get_engine()->get_real_type(), 2 * std::numbers::sqrt2};
  if constexpr (key == StandardConstant::M_E) return {vm->get_engine()->get_real_type(), std::numbers::e};
  if constexpr (key == StandardConstant::M_LOG2E) return {vm->get_engine()->get_real_type(), std::numbers::log2e};
  if constexpr (key == StandardConstant::M_LOG10E) return {vm->get_engine()->get_real_type(), std::numbers::log10e};
  if constexpr (key == StandardConstant::M_LN2) return {vm->get_engine()->get_real_type(), std::numbers::ln2};
  if constexpr (key == StandardConstant::M_LN10) return {vm->get_engine()->get_real_type(), std::numbers::ln10};
  if constexpr (key == StandardConstant::M_PHI) return {vm->get_engine()->get_real_type(), std::numbers::phi};
  if constexpr (key == StandardConstant::M_1_PHI) return {vm->get_engine()->get_real_type(), 1 / std::numbers::phi};
  if constexpr (key == StandardConstant::STATUS_INVALID) return value::integer(0);
  if constexpr (key == StandardConstant::STATUS_LOADING) return value::integer(1);
  if constexpr (key == StandardConstant::STATUS_LOADED) return value::integer(2);
  if constexpr (key == StandardConstant::STATUS_RUNNING) return value::integer(3);
  if constexpr (key == StandardConstant::STATUS_PAUSED) return value::integer(4);
  if constexpr (key == StandardConstant::STATUS_CLOSING) return value::integer(5);
}

constexpr auto standard_constants =
  script::collect_constants<StandardConstant, function, [](std::string_view name, auto id) {
  return function{name, constant_value<decltype(id)::value>, 0};
}>();
static_assert(standard_constants.size() == 44);

// Use the upstream C-locale classification independently of the host locale.
namespace ascii {
constexpr auto upper(char32_t c) -> bool { return c >= 'A' && c <= 'Z'; }

constexpr auto lower(char32_t c) -> bool { return c >= 'a' && c <= 'z'; }

constexpr auto alpha(char32_t c) -> bool { return upper(c) || lower(c); }

constexpr auto digit(char32_t c) -> bool { return c >= '0' && c <= '9'; }

constexpr auto alnum(char32_t c) -> bool { return alpha(c) || digit(c); }

constexpr auto space(char32_t c) -> bool { return c == ' ' || (c >= '\t' && c <= '\r'); }

constexpr auto to_lower(char32_t c) -> char32_t { return upper(c) ? c + ('a' - 'A') : c; }

constexpr auto to_upper(char32_t c) -> char32_t { return lower(c) ? c - ('a' - 'A') : c; }

constexpr auto hex(char32_t c) -> bool { return digit(c) || (to_lower(c) >= 'a' && to_lower(c) <= 'f'); }
}  // namespace ascii

// Script patterns cannot throw through the VM. Bound both recursion and search work.
class Pattern {
  using Text   = std::u32string_view;
  using Range  = std::pair<char32_t, char32_t>;
  using Groups = std::vector<Text>;

  struct Atom {
    char32_t                       kind{};
    bool                           negate{}, lazy{};
    unsigned                       capture{}, min{1}, max{1}, first_child{}, child_end{};
    std::vector<Range>             ranges;
    std::vector<std::vector<Atom>> alternatives;
  };

  Text        source_, input_;
  std::size_t cursor_{};
  unsigned    captures_{}, depth_{}, fuel_{2'000'000};
  bool        valid_{true};
  Atom        root_;

  auto peek() const -> char32_t { return cursor_ < source_.size() ? source_[cursor_] : 0; }

  auto next() -> char32_t {
    if (cursor_ == source_.size()) {
      valid_ = false;
      return 0;
    }
    return source_[cursor_++];
  }

  auto take(char32_t ch) -> bool {
    if (peek() != ch) return false;
    ++cursor_;
    return true;
  }

  auto count() -> unsigned {
    unsigned n{};
    if (!ascii::digit(peek())) valid_ = false;
    while (peek() >= U'0' && peek() <= U'9') {
      if (n > 100000) {
        valid_ = false;
        return 0;
      }
      n = n * 10 + next() - U'0';
    }
    return n;
  }

  auto character(Atom& atom) -> void {
    auto ch = next();
    if (ch == U'\\') {
      ch = next();
      if (Text{U"dDsSwW"}.contains(ch)) {
        bool invert = ascii::upper(ch);
        auto c      = ascii::to_lower(ch);
        auto test   = [&](char32_t v) {
          return (c == U'd'   ? v >= '0' && v <= '9'
                  : c == U'w' ? word(v)
                              : static_cast<bool>(ascii::space(v)))
              != invert;
        };
        constexpr unsigned limit = 128;
        for (unsigned i{}; i < limit;) {
          if (!test(static_cast<char32_t>(i))) {
            ++i;
            continue;
          }
          auto first = i++;
          while (i < limit && test(static_cast<char32_t>(i))) ++i;
          atom.ranges.emplace_back(first, i - 1);
        }
        if (invert) atom.ranges.emplace_back(limit, 0x10ffff);
        return;
      }
      if (ch == 'n') ch = '\n';
      else if (ch == 't') ch = '\t';
      else if (ch == 'r') ch = '\r';
      else if (ch == 'f') ch = '\f';
      else if (ch == 'v') ch = '\v';
      else if (ch == '0') ch = '\0';
      else if (ch == 'b') ch = '\b';
      else if (ch == 'c') {
        auto const letter = next();
        if (!ascii::alpha(letter)) valid_ = false;
        ch = letter & 31u;
      } else if (ch == 'u' || ch == 'x') {
        int digits = ch == 'u' ? 4 : 2;
        ch         = 0;
        while (digits--) {
          auto d = next();
          if (!ascii::hex(d)) {
            valid_ = false;
            return;
          }
          ch = static_cast<char32_t>(16 * ch + (d <= '9' ? d - '0' : ascii::to_lower(d) - 'a' + 10));
        }
      }
    }
    atom.ranges.emplace_back(ch, ch);
  }

  static auto word(char32_t c) -> bool { return c == '_' || (c < 128 && ascii::alnum(c)); }

  auto parse(Atom& group, unsigned depth) -> void {
    if (depth > 32) {
      valid_ = false;
      return;
    }
    do {
      auto& row = group.alternatives.emplace_back();
      while (valid_ && peek() && peek() != ')' && peek() != '|') {
        auto& atom = row.emplace_back();
        if (take('(')) {
          atom.kind = '(';
          if (take('?')) {
            if (!take(':')) {
              atom.kind = next();
              if (atom.kind != '=' && atom.kind != '!') valid_ = false;
            }
          } else atom.capture = ++captures_;
          atom.first_child = captures_ + 1;
          parse(atom, depth + 1);
          atom.child_end = captures_ + 1;
          if (!take(')')) valid_ = false;
        } else if (take('[')) {
          atom.negate = take('^');
          while (valid_ && peek() && peek() != ']') {
            character(atom);
            if (valid_ && peek() == '-' && source_.substr(cursor_, 2) != U"-]") {
              ++cursor_;
              auto first = atom.ranges.back().first;
              character(atom);
              if (atom.ranges.back().second < first) valid_ = false;
              atom.ranges.back().first = first;
            }
          }
          if (!take(']')) valid_ = false;
        } else if (Text{U"^$."}.contains(peek())) atom.kind = next();
        else if (Text{U"*+?{"}.contains(peek())) {
          valid_ = false;
          return;
        } else if (source_.substr(cursor_, 2) == U"\\b" || source_.substr(cursor_, 2) == U"\\B") {
          ++cursor_;
          atom.kind = next();
        } else if (
          peek() == U'\\' && cursor_ + 1 < source_.size() && source_[cursor_ + 1] >= '1' && source_[cursor_ + 1] <= '9'
        ) {
          ++cursor_;
          atom.kind    = 'R';
          atom.capture = count();
          if (!atom.capture || atom.capture > captures_) valid_ = false;
        } else character(atom);
        if (take('*')) {
          atom.min = 0;
          atom.max = 1u << 30;
        } else if (take('+')) atom.max = 1u << 30;
        else if (take('?')) atom.min = 0;
        else if (take('{')) {
          atom.min = count();
          atom.max = take(',') ? (peek() == '}' ? 1u << 30 : count()) : atom.min;
          if (!take('}') || atom.min > atom.max) valid_ = false;
        } else continue;
        atom.lazy = take('?');
      }
    } while (valid_ && take('|'));
  }

  using Done = engine::FunctionRef<bool(std::size_t)>;

  auto accepts(Atom const& atom, std::size_t pos) const -> bool {
    auto ch = input_[pos];
    if (atom.kind == '.') return ch != '\n' && ch != '\r' && ch != U'\u2028' && ch != U'\u2029';
    return atom.negate
        != std::ranges::any_of(atom.ranges, [&](auto range) { return ch >= range.first && ch <= range.second; });
  }

  auto match(std::span<Atom const> row, std::size_t pos, Groups& groups, Done done, unsigned n = 0) -> bool {
    if (!valid_ || !fuel_ || depth_ >= 256) return valid_ = false;

    // A continuation can re-enter from a nested branch; account for every
    // active invocation, including those reached through the outer callback.
    struct Level {
      unsigned& depth;

      ~Level() { --depth; }
    } const level{++depth_};

    --fuel_;
    if (row.empty()) return done(pos);
    auto const& atom = row.front();
    auto        rest = [&](std::size_t end) { return match(row.subspan(1), end, groups, done); };
    if (atom.kind == '^') return !pos && rest(pos);
    if (atom.kind == '$') return pos == input_.size() && rest(pos);
    if (atom.kind == 'b' || atom.kind == 'B') {
      bool boundary = (pos && word(input_[pos - 1])) != (pos < input_.size() && word(input_[pos]));
      return boundary == (atom.kind == 'b') && rest(pos);
    }
    if (atom.kind == '=' || atom.kind == '!') {
      auto saved = groups;
      for (auto const& branch: atom.alternatives) {
        if (match(branch, pos, groups, [](std::size_t) { return true; })) {
          if (atom.kind == '=' && rest(pos)) return true;
          groups = std::move(saved);
          return false;
        }
        groups = saved;
      }
      return atom.kind == '!' && rest(pos);
    }
    if (atom.kind == '(') {
      if (atom.lazy && n >= atom.min && rest(pos)) return true;
      if (n < atom.max) {
        auto saved  = groups;
        auto resume = [&](std::size_t end) {
          if (atom.capture) groups[atom.capture] = input_.substr(pos, end - pos);
          if (end == pos && n + 1 >= atom.min) return rest(end);
          return match(row, end, groups, done, n + 1);
        };
        for (auto const& branch: atom.alternatives) {
          for (auto i = atom.first_child; i < atom.child_end; ++i) groups[i] = {};
          if (match(branch, pos, groups, resume)) return true;
          groups = saved;
        }
      }
      return !atom.lazy && n >= atom.min && rest(pos);
    }
    auto reference = atom.kind == 'R' ? groups[atom.capture] : Text{};
    auto width     = atom.kind == 'R' ? reference.size() : 1;
    if (!width) return (reference.data() || !atom.min) && rest(pos);
    unsigned repeats{};
    auto     end = pos;
    while (repeats < atom.max && width <= input_.size() - end) {
      if (width > fuel_) return valid_ = false;
      fuel_ -= static_cast<unsigned>(width);
      if (atom.kind == 'R' ? input_.substr(end, width) != reference : !accepts(atom, end)) break;
      if (atom.lazy && repeats >= atom.min && rest(end)) return true;
      end += width;
      ++repeats;
    }
    if (repeats < atom.min) return false;
    if (atom.lazy) return rest(end);
    while (valid_) {
      if (rest(end)) return true;
      if (repeats == atom.min) break;
      --repeats;
      end -= width;
    }
    return false;
  }

 public:
  Pattern(Text pattern, Text input): source_(pattern), input_(input) {
    if (source_.size() > 4096) valid_ = false;
    parse(root_, 0);
    valid_ = valid_ && cursor_ == source_.size() && captures_ < 128;
  }

  auto search(std::size_t start, bool after_empty, auto&& found) -> bool {
    Groups groups(captures_ + 1);
    for (auto i = start; valid_ && i <= input_.size(); ++i) {
      for (auto const& row: root_.alternatives) {
        std::ranges::fill(groups, Text{});
        auto accept = [&](std::size_t end) {
          if (after_empty && i == start && end == start) return false;
          groups[0] = input_.substr(i, end - i);
          found(i, end, groups);
          return true;
        };
        if (match(row, i, groups, accept)) return true;
      }
    }
    return false;
  }

  auto valid() const -> bool { return valid_; }
};

auto normalized(double angle, double period) -> double {
  auto r = std::fmod(angle, period);
  return r < 0 ? r + period : r;
}

auto delta_angle(double start, double end, double period) -> double {
  auto delta = normalized(end - start, period);
  return delta > period / 2 ? delta - period : delta;
}

auto ease(double t, std::int64_t mode) -> double {
  switch (mode) {
  case 1 : return t * t * (3 - 2 * t);
  case 2 : return t * t * t * (t * (6 * t - 15) + 10);
  case 3 : return t * t;
  case 4 : return 1 - (1 - t) * (1 - t);
  default: return t;
  }
}
}  // namespace

struct ScriptApi {
  ScriptClientBase& client;

  static auto script_receiver(void* owner) -> ScriptApi { return {*static_cast<ScriptClientBase*>(owner)}; }

  using Domain = script::Domain;
  static constexpr script::Effects pure{}, alloc{.allocates = true}, state{Domain::state, Domain::state};
  static constexpr script::Effects read{Domain::state, Domain::none, true}, write{Domain::state, Domain::state, true};
  static constexpr script::Effects clock_read{Domain::state, Domain::none}, opaque = script::Effects::unknown();
  static constexpr double          pi = std::numbers::pi, tau = 2 * pi, rad = pi / 180;
  static constexpr std::int64_t    bound = 1 << 20;

  static auto bad(script_machine& vm) -> value {
    vm.raise_error(L"Invalid standard library argument");
    return {};
  }

  static auto real(double n) -> value { return value{&script::real_descriptor, n}; }

  static auto list(script_machine& vm, script::TypeData* type, auto const& cells) -> value {
    auto* descriptor = vm.get_engine()->get_array_type(type);
    auto  result     = value::from_cell(script::Value::sequence(descriptor));
    for (auto const& cell: cells) result.append(descriptor, cell);
    return result;
  }

  static auto pair(script_machine& vm, double x, double y) -> value {
    return list(vm, vm.get_engine()->get_real_type(), std::array{real(x), real(y)});
  }

  static auto blend(script_machine& vm, value const& l, value const& r, double f, unsigned depth = 64) -> value {
    if (!depth) return bad(vm);
    if (!l.owns_array() || !r.owns_array()) return real(l.as_real(true) + (r.as_real(true) - l.as_real(true)) * f);
    if (l.length_as_array() != r.length_as_array()) return bad(vm);
    std::vector<value> out;
    for (unsigned i{}; i < l.length_as_array(); ++i) {
      out.push_back(blend(vm, l.index_as_array(i), r.index_as_array(i), f, depth - 1));
      if (!out.back().has_data()) return {};
    }
    return list(vm, l.get_type()->get_element(), out);
  }

  static auto ellipse(
    script_machine& vm,
    double          x,
    double          y,
    std::int64_t    n,
    double          w,
    double          ry,
    double          start,
    double          tilt,
    bool            equidistant
  ) -> value {
    std::vector<value> points;
    n = std::ranges::max(std::int64_t{0}, n);
    if (n > bound) return bad(vm);
    if (n) {
      double angle = start * rad;
      double c = std::cos(tilt * rad), s = std::sin(tilt * rad);
      auto   point = [&](double theta) {
        auto u = w * std::cos(theta), v = ry * std::sin(theta);
        points.push_back(pair(vm, x + u * c - v * s, y + u * s + v * c));
      };
      if (equidistant) {
        constexpr double step    = 1. / 360;
        auto             arc     = [&](double d) { return std::hypot(w * std::sin(d), ry * std::cos(d)); };
        constexpr int    samples = static_cast<int>(tau / step + .5);
        double           length{}, run{};
        for (int i{}; i < samples; ++i) length += arc(angle += step);
        for (int i{}; i < samples && length > 0; ++i) {
          angle += step;
          if (
            std::floor(static_cast<double>(n) * run / length) >= static_cast<double>(points.size())
            && std::cmp_less(points.size(), n)
          )
            point(angle);
          run += arc(angle);
        }
        // Degenerate axes or more points than integration steps can undersupply the upstream list.
        while (std::cmp_less(points.size(), n)) point(angle);
      } else {
        for (std::int64_t i{}; i < n; ++i) point(angle + static_cast<double>(i) * (tau / static_cast<double>(n)));
      }
    }
    return list(vm, vm.get_engine()->get_array_type(vm.get_engine()->get_real_type()), points);
  }

  auto draw(bool local, double low, double high) -> double {
    ++(local ? client.counts().local : client.counts().shared);
    return (local ? client.private_random_ : *client.mt_).get_real(low, high);
  }

  auto draw_int(bool local, std::int64_t low, std::int64_t high) -> std::int64_t {
    double const sample = draw(local, static_cast<double>(low), static_cast<double>(high) + .9999999);
    return sample >= -0x1p63 && sample < 0x1p63 ? static_cast<std::int64_t>(sample)
                                                : std::numeric_limits<std::int64_t>::min();
  }

  template<class T>
  auto draws(script_machine& vm, bool local, std::int64_t n, T low, T high) -> value {
    if (!client.check_run_in_main_thread()) return {};
    if (n < 0 || n > bound) return bad(vm);
    std::vector<value> result;
    result.reserve(static_cast<std::size_t>(n));
    while (n--) {
      if constexpr (std::integral<T>) result.push_back(value::integer(draw_int(local, low, high)));
      else result.push_back(real(draw(local, low, high)));
    }
    auto* engine = vm.get_engine();
    return list(vm, std::integral<T> ? engine->get_int_type() : engine->get_real_type(), result);
  }

  auto sample(script_machine& vm, value const& input, bool local, bool shuffle_all) -> value {
    if (!local && !client.check_run_in_main_thread()) return {};
    if (!input.owns_array()) return bad(vm);
    auto n    = input.length_as_array();
    auto pick = [&](unsigned size) {
      auto const limit =
        shuffle_all ? static_cast<double>(n) - .0000001 - (n - size) : static_cast<double>(size - 1) + .9999999;
      return std::ranges::min(size - 1, static_cast<unsigned>(draw(local, 0, limit)));
    };
    if (!shuffle_all) return n ? input.index_as_array(pick(n)) : bad(vm);
    auto*                 type   = input.get_type();
    auto                  result = value::from_cell(script::Value::sequence(type));
    // In a one-based Fenwick tree each node counts the live indices in its
    // low-bit interval. Selection by rank after a deletion preserves the
    // original erase order, including the last element without a random draw.
    auto const            count  = static_cast<std::size_t>(n);
    auto const            width  = [](std::size_t i) { return i & (0uz - i); };
    std::vector<unsigned> live(count + 1);
    for (std::size_t i = 1; i <= count; ++i) live[i] = static_cast<unsigned>(width(i));
    auto const top = std::bit_floor(count);
    for (auto remaining = n; remaining; --remaining) {
      auto        rank = remaining == 1 ? 0u : pick(remaining);
      std::size_t pos{};
      for (auto step = top; step; step >>= 1u) {
        auto const next = pos + step;
        if (next <= count && live[next] <= rank) {
          rank -= live[next];
          pos   = next;
        }
      }
      result.append(type, input.index_as_array(static_cast<unsigned>(pos)));
      for (auto i = pos + 1; i <= count; i += width(i)) --live[i];
    }
    return result;
  }

  static auto magnitude(std::int64_t input) -> std::uint64_t {
    auto n = static_cast<std::uint64_t>(input);
    return input < 0 ? 0ULL - n : n;
  }

  static auto digits(script_machine& vm, std::uint64_t n, std::optional<std::int64_t> width) -> value {
    std::vector<value> items;
    while (width ? std::cmp_less(items.size(), *width) : n != 0) {
      items.push_back(value::integer(static_cast<std::int64_t>(n % 10)));
      n /= 10;
    }
    std::ranges::reverse(items);
    return list(vm, vm.get_engine()->get_int_type(), items);
  }

  static auto parse_integer(std::string_view digits, std::int64_t radix) -> std::int64_t {
    while (!digits.empty() && ascii::space(static_cast<unsigned char>(digits.front()))) digits.remove_prefix(1);
    bool negative = digits.starts_with('-');
    if (negative || digits.starts_with('+')) digits.remove_prefix(1);
    if ((radix == 0 || radix == 16) && (digits.starts_with("0x") || digits.starts_with("0X"))) {
      radix = 16;
      digits.remove_prefix(2);
    } else if (!radix) radix = digits.starts_with('0') ? 8 : 10;
    // Native atoi accepts a numeric prefix and saturates on signed overflow.
    std::uint64_t magnitude{};
    auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), magnitude, static_cast<int>(radix));
    constexpr auto limit = std::numeric_limits<std::int64_t>::max();
    if (parsed.ec == std::errc::result_out_of_range || magnitude > static_cast<std::uint64_t>(limit))
      return negative ? -limit - 1 : limit;
    auto n = static_cast<std::int64_t>(magnitude);
    return negative ? -n : n;
  }

  static auto codepoints(value const& v) -> std::u32string {
    if (!v.points().empty()) return std::u32string{v.points()};
    if (v.owns_array() && !v.length_as_array()) return std::u32string{};
    auto formatted = value{ScriptClientBase::get_default_script_type_manager()->get_string_type(), v.utf8()};
    return std::u32string{formatted.points()};
  }

  static auto all_chars(value const& input, auto predicate) -> bool {
    if (!input.owns_array()) return predicate(input.as_char());
    if (!input.points().empty()) return std::ranges::all_of(input.points(), predicate);
    return std::ranges::all_of(codepoints(input), predicate);
  }

  static auto change_case(script_machine& vm, value const& input, auto convert) -> value {
    if (!input.owns_array()) return value{vm.get_engine()->get_char_type(), convert(input.as_char())};
    auto text = codepoints(input);
    for (auto& ch: text) ch = convert(ch);
    return point_string(*vm.get_engine(), text);
  }

  static auto
  regex(script_machine& vm, value const& source, value const& expression, value const* substitute, bool repeated)
    -> value {
    auto*              engine = vm.get_engine();
    auto               input = codepoints(source), pattern = codepoints(expression);
    auto               replacement = substitute ? codepoints(*substitute) : std::u32string{};
    Pattern            regex{pattern, input};
    std::vector<value> result;
    std::u32string     output;
    std::size_t        head{}, captured{};
    bool               after_empty{};
    auto               consume = [&](std::size_t begin, std::size_t end, auto const& groups) {
      if (substitute) {
        output.append(input, head, begin - head);
        for (std::size_t i{}; i < replacement.size() && output.size() < bound; ++i) {
          if (replacement[i] != '$' || i + 1 == replacement.size()) {
            output += replacement[i];
            continue;
          }
          auto ch = replacement[++i];
          if (ch == '$') output += '$';
          else if (ch == '&') output += groups[0];
          else if (ch == 96) output.append(input, head, begin - head);
          else if (ch == 39) output.append(input, end);
          else if (ch >= '0' && ch <= '9') {
            unsigned index = ch - '0';
            if (i + 1 < replacement.size() && ascii::digit(replacement[i + 1]))
              index = index * 10 + replacement[++i] - '0';
            if (index < groups.size()) output += groups[index];
          } else {
            output += '$';
            output += ch;
          }
        }
      } else {
        std::vector<value> row;
        for (auto part: groups) {
          captured += 1 + part.size();
          if (captured > bound) return;
          row.push_back(point_string(*engine, part));
        }
        if (!repeated && !substitute) result = std::move(row);
        else result.push_back(list(vm, engine->get_string_type(), row));
      }
      head        = end;
      after_empty = begin == end;
    };
    // Following an empty match, try a nonempty match at the same offset
    // before advancing. The prefix starts at the end of the preceding match.
    while (regex.search(head, after_empty, consume)) {
      if (captured > bound) return bad(vm);
      if (!repeated && !substitute) break;
      if (output.size() >= bound || result.size() >= bound) return bad(vm);
    }
    if (!regex.valid()) return bad(vm);
    if (substitute) {
      if (input.size() - head > bound - output.size()) return bad(vm);
      return point_string(*engine, output.append(input, head));
    }
    if (repeated && result.empty()) return list(vm, nullptr, result);
    return list(vm, repeated ? engine->get_array_type(engine->get_string_type()) : engine->get_string_type(), result);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto Float_GetSign(double x) -> double {
    return std::signbit(x) ? -1. : 1.;
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto Float_CopySign(double x, double y) -> double {
    return std::copysign(x, y);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto clamp(double x, double y, double z) -> double {
    return std::ranges::min(std::ranges::max(x, y), z);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto logn(double x, double y) -> double {
    return std::log(x) / std::log(y);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto nroot(double x, double y) -> double {
    return y == 0 ? 1. : std::pow(x, 1. / y);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto gamma(double x) -> double {
    return std::tgamma(x);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto ToDegrees(double x) -> double {
    return x * 180. / pi;
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto ToRadians(double x) -> double {
    return x * pi / 180.;
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto triangular(double x) -> double {
    return x * (x + 1.) / 2.;
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto tetrahedral(double x) -> double {
    return x * (x + 1.) * (x + 2.) / 6.;
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto hypot(double x, double y) -> double {
    return std::hypot(x, y);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto cas(double x) -> double {
    return std::cos(x * rad) + std::sin(x * rad);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto rcas(double x) -> double {
    return std::cos(x) + std::sin(x);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto ratan2(double x, double y) -> double {
    return std::atan2(x, y);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto sqrt(double x) -> double {
    return std::sqrt(x);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto cbrt(double x) -> double {
    return std::cbrt(x);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto log2(double x) -> double {
    return std::log2(x);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto exp(double x) -> double { return std::exp(x); }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto erf(double x) -> double { return std::erf(x); }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto sinh(double x) -> double {
    return std::sinh(x);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto cosh(double x) -> double {
    return std::cosh(x);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto tanh(double x) -> double {
    return std::tanh(x);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto asinh(double x) -> double {
    return std::asinh(x);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto acosh(double x) -> double {
    return std::acosh(x);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto atanh(double x) -> double {
    return std::atanh(x);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto rcos(double x) -> double { return std::cos(x); }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto racos(double x) -> double {
    return std::acos(x);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto sec(double x) -> double {
    return 1. / std::cos(x * rad);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto asec(double x) -> double {
    return std::acos(1. / x) / rad;
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto rsec(double x) -> double {
    return 1. / std::cos(x);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto rasec(double x) -> double {
    return std::acos(1. / x);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto sech(double x) -> double {
    return 1. / std::cosh(x);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto asech(double x) -> double {
    return std::acosh(1. / x);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto rsin(double x) -> double { return std::sin(x); }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto rasin(double x) -> double {
    return std::asin(x);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto csc(double x) -> double {
    return 1. / std::sin(x * rad);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto acsc(double x) -> double {
    return std::asin(1. / x) / rad;
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto rcsc(double x) -> double {
    return 1. / std::sin(x);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto racsc(double x) -> double {
    return std::asin(1. / x);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto csch(double x) -> double {
    return 1. / std::sinh(x);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto acsch(double x) -> double {
    return std::asinh(1. / x);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto rtan(double x) -> double { return std::tan(x); }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto ratan(double x) -> double {
    return std::atan(x);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto cot(double x) -> double {
    return 1. / std::tan(x * rad);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto acot(double x) -> double {
    return std::atan(1. / x) / rad;
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto rcot(double x) -> double {
    return 1. / std::tan(x);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto racot(double x) -> double {
    return std::atan(1. / x);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto coth(double x) -> double {
    return 1. / std::tanh(x);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto acoth(double x) -> double {
    return std::atanh(1. / x);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto Kinematic_U_VAD(double x, double y, double z)
    -> double {
    return std::sqrt(x * x - 2 * y * z);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto Kinematic_U_VAT(double x, double y, double z)
    -> double {
    return x - y * z;
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto Kinematic_U_VDT(double x, double y, double z)
    -> double {
    return 2 * y / z - x;
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto Kinematic_U_ADT(double x, double y, double z)
    -> double {
    return y / z - x * z / 2;
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto Kinematic_V_UAD(double x, double y, double z)
    -> double {
    return std::sqrt(x * x + 2 * y * z);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto Kinematic_V_UAT(double x, double y, double z)
    -> double {
    return x + y * z;
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto Kinematic_V_UDT(double x, double y, double z)
    -> double {
    return 2 * y / z - x;
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto Kinematic_V_ADT(double x, double y, double z)
    -> double {
    return y / z + x * z / 2;
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto Kinematic_A_UVD(double x, double y, double z)
    -> double {
    return (y * y - x * x) / (2 * z);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto Kinematic_A_UVT(double x, double y, double z)
    -> double {
    return (y - x) / z;
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto Kinematic_A_UDT(double x, double y, double z)
    -> double {
    return 2 * (y - x * z) / (z * z);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto Kinematic_A_VDT(double x, double y, double z)
    -> double {
    return 2 * (x * z - y) / (z * z);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto Kinematic_D_UVA(double x, double y, double z)
    -> double {
    return (y * y - x * x) / (2 * z);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto Kinematic_D_UVT(double x, double y, double z)
    -> double {
    return z / 2 * (x + y);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto Kinematic_D_UAT(double x, double y, double z)
    -> double {
    return x * z + y * z * z / 2;
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto Kinematic_D_VAT(double x, double y, double z)
    -> double {
    return x * z - y * z * z / 2;
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto Kinematic_T_UVA(double x, double y, double z)
    -> double {
    return (y - x) / z;
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto Kinematic_T_UVD(double x, double y, double z)
    -> double {
    return 2 * z / (x + y);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto Kinematic_T_UAD(double x, double y, double z)
    -> double {
    return (-x + std::sqrt(x * x + 2 * y * z)) / y;
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto Kinematic_T_VAD(double x, double y, double z)
    -> double {
    return (x - std::sqrt(x * x - 2 * y * z)) / y;
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto distance(double x, double y, double z, double w)
    -> double {
    return std::hypot(z - x, w - y);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto
    distancesq(double x, double y, double z, double w) -> double {
    return (z - x) * (z - x) + (w - y) * (w - y);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto Float_IsNan(double x) -> bool {
    return std::isnan(x);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto Float_IsInf(double x) -> bool {
    return std::isinf(x);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto Float_Classify(double x) -> int {
    return script_class(x);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto
    nsimplex(script_machine& vm, double x, std::int64_t size) -> double {
    size = std::ranges::max(std::int64_t{0}, size);
    if (size > bound) {
      bad(vm);
      return 0;
    }
    double product = 1;
    for (std::int64_t i{}; i < size; ++i) product *= x + static_cast<double>(i);
    return product / std::tgamma(static_cast<double>(size) + 1);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto NormalizeAngle(double x) -> double {
    return normalized(x, 360.);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto ReflectAngle(double x, double y) -> double {
    return normalized(2 * y - x, 360.);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto AngularDistance(double x, double y) -> double {
    return delta_angle(x, y, 360.);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto dottheta(double x, double y, double z, double w)
    -> double {
    return std::atan2(w - y, z - x) / rad;
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = alloc}]] auto sincos(script_machine& vm, double x) -> value {
    auto d = x * rad;
    return pair(vm, std::sin(d), std::cos(d));
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = alloc}]] auto cossin(script_machine& vm, double x) -> value {
    auto d = x * rad;
    return pair(vm, std::cos(d), std::sin(d));
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = alloc}]] auto
    PolarToCartesian(script_machine& vm, double x, double y) -> value {
    auto d = y * rad;
    return pair(vm, x * std::cos(d), x * std::sin(d));
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = alloc}]] auto
    CartesianToPolar(script_machine& vm, double x, double y) -> value {
    return pair(vm, std::hypot(x, y), std::atan2(y, x) / rad);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto NormalizeAngleR(double x) -> double {
    return normalized(x, tau);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto ReflectAngleR(double x, double y) -> double {
    return normalized(2 * y - x, tau);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto AngularDistanceR(double x, double y) -> double {
    return delta_angle(x, y, tau);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto
    rdottheta(double x, double y, double z, double w) -> double {
    return std::atan2(w - y, z - x) / 1.;
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = alloc}]] auto rsincos(script_machine& vm, double x)
    -> value {
    auto d = x * 1.;
    return pair(vm, std::sin(d), std::cos(d));
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = alloc}]] auto rcossin(script_machine& vm, double x)
    -> value {
    auto d = x * 1.;
    return pair(vm, std::cos(d), std::sin(d));
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = alloc}]] auto
    PolarToCartesianR(script_machine& vm, double x, double y) -> value {
    auto d = y * 1.;
    return pair(vm, x * std::cos(d), x * std::sin(d));
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = alloc}]] auto
    CartesianToPolarR(script_machine& vm, double x, double y) -> value {
    return pair(vm, std::hypot(x, y), std::atan2(y, x) / 1.);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = alloc}]] auto
    Rotate2D(script_machine& vm, double x, double y, double z) -> value {
    return Rotate2D(vm, x, y, z, 0., 0.);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = alloc}]] auto
    Rotate2D(script_machine& vm, double x, double y, double z, double w, double oy) -> value {
    double c = std::cos(z * rad), s = std::sin(z * rad);
    return pair(vm, w + (x - w) * c - (y - oy) * s, oy + (x - w) * s + (y - oy) * c);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = alloc}]] auto
    Rotate3D(script_machine& vm, double x, double y, double z, double w, double u, double v) -> value {
    return Rotate3D(vm, x, y, z, w, u, v, 0., 0., 0.);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = alloc}]] auto Rotate3D(
    script_machine& vm,
    double          x,
    double          y,
    double          z,
    double          w,
    double          u,
    double          v,
    double          ox,
    double          oy,
    double          oz
  ) -> value {
    double cx = std::cos(-w * rad), ax = std::sin(-w * rad);
    double cy = std::cos(-u * rad), ay = std::sin(-u * rad);
    double cz = std::cos(-v * rad), az = std::sin(-v * rad);

    x -= ox;
    y -= oy;
    z -= oz;
    return list(
      vm,
      vm.get_engine()->get_real_type(),
      std::array{
        real(ox + x * (cy * cz - ax * ay * az) + y * (cy * az + ax * ay * cz) - z * cx * ay),
        real(oy - x * cx * az + y * cx * cz + z * ax),
        real(oz + x * (ay * cz + ax * cy * az) + y * (ay * az - ax * cy * cz) + z * cx * cy)
      }
    );
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto
    Interpolate_Modulate(double x, double y, double z, double w) -> double {
    return x + (w + std::sin(tau * w) * z / tau) * (y - x);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto
    Interpolate_Overshoot(double x, double y, double z, double w) -> double {
    return x + (w + std::sin(pi * w) * z / pi) * (y - x);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto
    Interpolate_QuadraticBezier(double x, double y, double z, double w) -> double {
    return x * (1 - w) * (1 - w) + w * (y * w + 2 * z * (1 - w));
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto
    Interpolate_CubicBezier(double x, double y, double z, double w, double t) -> double {
    // Both upstream branches square the first control here.
    auto u = 1 - t;
    return x * u * u * u + t * (y * t * t + z * z * w * 3 * u * u);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = alloc}]] auto Interpolate_Hermite(
    script_machine& vm,
    double          x,
    double          y,
    double          z,
    double          w,
    double          l1,
    double          d1,
    double          l2,
    double          d2,
    double          t
  ) -> value {
    auto   u = t - 1;
    double p = (1 + 2 * t) * u * u, q = t * t * (3 - 2 * t);
    auto   m = l1 * t * u * u, n = l2 * t * t * u;
    auto   b = d1 * rad, e = d2 * rad;
    return pair(
      vm, x * p + z * q + std::cos(b) * m + std::cos(e) * n, y * p + w * q + std::sin(b) * m + std::sin(e) * n
    );
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto
    Interpolate_X_Angle(double x, double y, double z, std::int64_t mode) -> double {
    return normalized(x + delta_angle(x, y, 360.) * ease(z, mode), 360.);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto
    Interpolate_X_AngleR(double x, double y, double z, std::int64_t mode) -> double {
    return normalized(x + delta_angle(x, y, tau) * ease(z, mode), tau);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto
    Interpolate_X_PackedInt(std::int64_t x, std::int64_t y, double z, std::int64_t mode) -> std::int64_t {
    auto          f = ease(z, mode);
    std::uint64_t result{};
    for (unsigned bit{}; bit < 64; bit += 8) {
      double u = static_cast<double>((x >> bit) & 255), v = static_cast<double>((y >> bit) & 255);
      result |= (static_cast<std::uint64_t>(real(u + (v - u) * f).as_int()) & 255) << bit;
    }
    return std::bit_cast<std::int64_t>(result);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = alloc}]] auto
    Interpolate_Linear(script_machine& vm, value const& x, value const& y, double t) -> value {
    return blend(vm, x, y, ease(t, 0));
  }

  [[= script::ScriptScalarFn{}]] auto Interpolate_Linear(double x, double y, double t) -> double {
    return x + (y - x) * ease(t, 0);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = alloc}]] auto
    Interpolate_Smooth(script_machine& vm, value const& x, value const& y, double t) -> value {
    return blend(vm, x, y, ease(t, 1));
  }

  [[= script::ScriptScalarFn{}]] auto Interpolate_Smooth(double x, double y, double t) -> double {
    return x + (y - x) * ease(t, 1);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = alloc}]] auto
    Interpolate_Smoother(script_machine& vm, value const& x, value const& y, double t) -> value {
    return blend(vm, x, y, ease(t, 2));
  }

  [[= script::ScriptScalarFn{}]] auto Interpolate_Smoother(double x, double y, double t) -> double {
    return x + (y - x) * ease(t, 2);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = alloc}]] auto
    Interpolate_Accelerate(script_machine& vm, value const& x, value const& y, double t) -> value {
    return blend(vm, x, y, ease(t, 3));
  }

  [[= script::ScriptScalarFn{}]] auto Interpolate_Accelerate(double x, double y, double t) -> double {
    return x + (y - x) * ease(t, 3);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = alloc}]] auto
    Interpolate_Decelerate(script_machine& vm, value const& x, value const& y, double t) -> value {
    return blend(vm, x, y, ease(t, 4));
  }

  [[= script::ScriptScalarFn{}]] auto Interpolate_Decelerate(double x, double y, double t) -> double {
    return x + (y - x) * ease(t, 4);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = alloc}]] auto
    Interpolate_X(script_machine& vm, value const& x, value const& y, double t, std::int64_t mode) -> value {
    return blend(vm, x, y, ease(t, mode));
  }

  [[= script::ScriptScalarFn{}]] auto Interpolate_X(double x, double y, double t, std::int64_t mode) -> double {
    return x + (y - x) * ease(t, mode);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = alloc}]] auto
    Interpolate_X_Array(script_machine& vm, value const& input, double y, std::int64_t mode) -> value {
    if (!input.owns_array() || !input.length_as_array() || !std::isfinite(y)) return bad(vm);
    auto n   = input.length_as_array();
    auto pos = std::fmod(normalized(y, n), n);
    auto i   = static_cast<unsigned>(pos);
    return blend(vm, input.index_as_array(i), input.index_as_array((i + 1) % n), ease(pos - i, mode));
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = alloc}]] auto
    GetPoints_Line(script_machine& vm, double x, double y, double z, double w, std::int64_t n) -> value {
    std::vector<value> points;
    n = std::ranges::max(std::int64_t{0}, n);
    if (n > bound) return bad(vm);
    for (std::int64_t i{}; i < n + 2; ++i) {
      double t = static_cast<double>(i) / static_cast<double>(n + 1);
      points.push_back(pair(vm, x + (z - x) * t, y + (w - y) * t));
    }
    return list(vm, vm.get_engine()->get_array_type(vm.get_engine()->get_real_type()), points);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = alloc}]] auto GetPoints_RegularPolygon(
    script_machine& vm,
    double          x,
    double          y,
    std::int64_t    n,
    std::int64_t    skip,
    std::int64_t    mid,
    double          radius,
    double          angle
  ) -> value {
    std::vector<value> points;
    n = std::ranges::max(std::int64_t{0}, n);
    if (n > bound) return bad(vm);
    if (n) {
      skip = std::ranges::max(std::int64_t{0}, skip);
      mid  = std::ranges::max(std::int64_t{0}, mid);
      if (mid >= bound || (mid + 1) * n > bound) return bad(vm);
      auto at = [&](std::int64_t i) {
        auto d = angle * rad + static_cast<double>(i) * (tau / static_cast<double>(n) * static_cast<double>(skip));
        return std::array{x + radius * std::cos(d), y + radius * std::sin(d)};
      };
      for (std::int64_t i{}; i < n; ++i) {
        auto [u, v] = at(i);
        auto [p, q] = at((i + skip % n) % n);
        for (std::int64_t j{}; j <= mid; ++j) {
          auto t = static_cast<double>(j) / static_cast<double>(mid + 1);
          points.push_back(pair(vm, u + (p - u) * t, v + (q - v) * t));
        }
      }
    }
    return list(vm, vm.get_engine()->get_array_type(vm.get_engine()->get_real_type()), points);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = alloc}]] auto
    GetPoints_Circle(script_machine& vm, double x, double y, std::int64_t n, double w, double start) -> value {
    return ellipse(vm, x, y, n, w, w, start, 0., false);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = alloc}]] auto GetPoints_Ellipse(
    script_machine& vm,
    double          x,
    double          y,
    std::int64_t    n,
    double          w,
    double          ry,
    double          start,
    double          tilt
  ) -> value {
    return ellipse(vm, x, y, n, w, ry, start, tilt, false);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = alloc}]] auto GetPoints_EquidistantEllipse(
    script_machine& vm,
    double          x,
    double          y,
    std::int64_t    n,
    double          w,
    double          ry,
    double          start,
    double          tilt
  ) -> value {
    return ellipse(vm, x, y, n, w, ry, start, tilt, true);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = state}]] auto count_rand() -> std::int64_t {
    return static_cast<std::int64_t>(client.counts().shared);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = state}]] auto reset_count_rand() -> void {
    client.counts().shared = 0;
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = state}]] auto rand_int(std::int64_t low, std::int64_t high)
    -> std::int64_t {
    if (!client.check_run_in_main_thread()) return {};
    return draw_int(false, low, high);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = write}]] auto
    rand_array(script_machine& vm, std::int64_t n, double low, double high) -> value {
    return draws(vm, false, n, low, high);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = write}]] auto
    rand_int_array(script_machine& vm, std::int64_t n, std::int64_t low, std::int64_t high) -> value {
    return draws(vm, false, n, low, high);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = write}]] auto choose(script_machine& vm, value const& input)
    -> value {
    return sample(vm, input, false, false);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = write}]] auto shuffle(script_machine& vm, value const& input)
    -> value {
    return sample(vm, input, false, true);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = state}]] auto count_prand() -> std::int64_t {
    return static_cast<std::int64_t>(client.counts().local);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = state}]] auto reset_count_prand() -> void {
    client.counts().local = 0;
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = state}]] auto prand_int(std::int64_t low, std::int64_t high)
    -> std::int64_t {
    return draw_int(true, low, high);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = write}]] auto
    prand_array(script_machine& vm, std::int64_t n, double low, double high) -> value {
    return draws(vm, true, n, low, high);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = write}]] auto
    prand_int_array(script_machine& vm, std::int64_t n, std::int64_t low, std::int64_t high) -> value {
    return draws(vm, true, n, low, high);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = write}]] auto pchoose(script_machine& vm, value const& input)
    -> value {
    return sample(vm, input, true, false);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = write}]] auto
    pshuffle(script_machine& vm, value const& input) -> value {
    return sample(vm, input, true, true);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = state}]] auto prand(double low, double high) -> double {
    return draw(true, low, high);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = state}]] auto psrand(std::int64_t input) -> void {
    auto seed = static_cast<std::uint64_t>(input);
    client.private_random_.initialize_state(static_cast<std::uint32_t>(seed ^ (seed >> 32)));
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = alloc}]] auto IntToString(std::int64_t n) -> std::string {
    return std::to_string(n);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = alloc}]] auto itoa(std::int64_t n) -> std::string {
    return std::to_string(n);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto(atoi)(std::string_view digits) -> std::int64_t {
    return parse_integer(digits, 10);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = pure}]] auto(atoi)(
    script_machine&  vm,
    std::string_view digits,
    std::int64_t     radix
  ) -> std::int64_t {
    if (radix != 0 && (radix < 2 || radix > 36)) {
      bad(vm);
      return 0;
    }
    return parse_integer(digits, radix);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto CountDigits(std::int64_t input)
    -> std::int64_t {
    // The original rounds to binary64 before log10, including around powers of ten.
    if (input == std::numeric_limits<std::int64_t>::min()) return 1;
    auto const n = std::ranges::max(magnitude(input), std::uint64_t{1});
    return 1 + static_cast<std::int64_t>(std::log10(static_cast<double>(n)));
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = alloc}]] auto
    DigitToArray(script_machine& vm, std::int64_t input) -> value {
    return digits(vm, magnitude(input), {});
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = alloc}]] auto
    DigitToArray(script_machine& vm, std::int64_t input, std::int64_t width) -> value {
    if (width < 0 || width > bound) return bad(vm);
    return digits(vm, magnitude(input), width);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto IsAlpha(value const& input) -> bool {
    return all_chars(input, ascii::alpha);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto IsAlnum(value const& input) -> bool {
    return all_chars(input, ascii::alnum);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto IsUpper(value const& input) -> bool {
    return all_chars(input, ascii::upper);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto IsLower(value const& input) -> bool {
    return all_chars(input, ascii::lower);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = pure}]] auto IsAscii(value const& input) -> bool {
    return all_chars(input, [](char32_t c) { return c < 128; });
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = alloc}]] auto ToLower(script_machine& vm, value const& input)
    -> value {
    return change_case(vm, input, ascii::to_lower);
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = alloc}]] auto ToUpper(script_machine& vm, value const& input)
    -> value {
    return change_case(vm, input, ascii::to_upper);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = alloc}]] auto
    SplitString2(script_machine& vm, std::string_view input, std::string_view delimiter) -> value {
    auto* engine = vm.get_engine();
    if (delimiter.empty()) return bad(vm);
    std::vector<value> fields;
    std::size_t        start{};
    for (;;) {
      auto end = input.find(delimiter, start);
      fields.push_back(value(engine->get_string_type(), input.substr(start, end - start)));
      if (end == input.npos) break;
      start = end + delimiter.size();
    }
    return list(vm, engine->get_string_type(), fields);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = alloc}]] auto
    RegexMatch(script_machine& vm, value const& input, value const& pattern) -> value {
    return regex(vm, input, pattern, nullptr, false);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = alloc}]] auto
    RegexMatchRepeated(script_machine& vm, value const& input, value const& pattern) -> value {
    return regex(vm, input, pattern, nullptr, true);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = alloc}]] auto
    RegexReplace(script_machine& vm, value const& input, value const& pattern, value const& replacement) -> value {
    return regex(vm, input, pattern, &replacement, false);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = alloc}]] auto StringFormat(
    script_machine&        vm,
    value const&           source,
    std::string_view       types,
    value const&           first,
    std::span<value const> tail
  ) -> value {
    auto* engine = vm.get_engine();
    auto  string = [&](std::string_view v) { return value{engine->get_string_type(), v}; };
    // Interpret the upstream type string without manufacturing a platform va_list.
    auto  format = codepoints(source);
    if (types.size() != tail.size() + 1) return string("[invalid argc]");
    std::u32string out;
    std::size_t    arg{};
    auto           invalid = [&] { return string("[invalid format]"); };
    for (std::size_t i{}; i < format.size(); ++i) {
      if (format[i] != '%') {
        out += format[i];
        continue;
      }
      if (++i == format.size()) return invalid();
      if (format[i] == '%') {
        out += '%';
        continue;
      }
      if (arg >= types.size()) return string("[invalid argc]");
      auto flags = i;
      while (i < format.size() && std::u32string_view{U"+-0# "}.contains(format[i])) ++i;
      auto options      = std::u32string_view{format}.substr(flags, i - flags);
      auto number_field = [&] {
        if (i < format.size() && format[i] == '*') {
          ++i;
          if (arg >= types.size() || (types[arg] != 'd' && types[arg] != 'l')) return 4097;
          auto const field = (arg ? tail[arg - 1] : first).as_int();
          ++arg;
          return field < -4096 || field > 4096 ? 4097 : static_cast<int>(field);
        }
        int n{};
        while (i < format.size() && format[i] >= '0' && format[i] <= '9') {
          n = n * 10 + static_cast<int>(format[i++]) - '0';
          if (n > 4096) break;
        }
        return n;
      };
      auto       width = number_field();
      bool const left  = width < 0 || options.contains('-');
      if (width < 0) width = -width;
      int precision = -1;
      if (i < format.size() && format[i] == '.') {
        ++i;
        precision = number_field();
      }
      if (width > 4096 || precision > 4096) return invalid();
      if (arg >= types.size()) return string("[invalid argc]");
      while (i < format.size() && std::u32string_view{U"hlI64"}.contains(format[i])) ++i;
      if (i == format.size()) return invalid();
      auto           code = format[i];
      auto const&    item = arg ? tail[arg - 1] : first;
      auto           kind = types[arg++];
      std::u32string prefix, part;
      auto           sign = [&](bool negative) {
        if (negative) prefix = U"-";
        else if (options.contains('+')) prefix = U"+";
        else if (options.contains(' ')) prefix = U" ";
      };
      bool numeric = false;
      if (kind == 's' && code == 's') {
        part = codepoints(item);
        if (precision >= 0 && std::cmp_less(precision, part.size())) part.resize(static_cast<std::size_t>(precision));
      } else if (kind == 'f' && std::u32string_view{U"fFeEgGaA"}.contains(code)) {
        double v = item.as_real(true);
        numeric  = std::isfinite(v);
        sign(std::signbit(v));
        bool const hex = code == 'a' || code == 'A';
        if (precision < 0) precision = hex ? 13 : 6;
        if (hex && numeric) prefix += code == 'a' ? U"0x" : U"0X";
        auto        style = hex                        ? std::chars_format::hex
                          : code == 'e' || code == 'E' ? std::chars_format::scientific
                          : code == 'g' || code == 'G' ? std::chars_format::general
                                                       : std::chars_format::fixed;
        std::string text;
        text.resize(static_cast<std::size_t>(precision) + 320);
        auto [last, ec] = std::to_chars(text.data(), text.data() + text.size(), std::abs(v), style, precision);
        if (ec != std::errc{}) return invalid();
        part.assign(text.data(), last);
        if (ascii::upper(code))
          for (auto& ch: part) ch = ascii::to_upper(ch);
        if (options.contains('#') && numeric) {
          auto exponent = part.find_first_of(hex ? U"pP" : U"eE");
          if (exponent == std::u32string::npos) exponent = part.size();
          if (!part.contains('.')) part.insert(exponent++, 1, '.');
          if (style == std::chars_format::general) {
            int digits{};
            for (char32_t c: std::u32string_view{part}.substr(0, exponent)) {
              if (c != '.' && (digits || c != '0')) ++digits;
            }
            auto const zeros = precision - std::ranges::max(1, digits);
            if (zeros > 0) part.insert(exponent, static_cast<std::size_t>(zeros), '0');
          }
        }
      } else if (kind == 'd' || kind == 'l') {
        auto v = item.as_int();
        if (code == 'c') {
          if (v < 0 || v > 0x10ffff || !text::scalar(static_cast<char32_t>(v))) return invalid();
          part += static_cast<char32_t>(v);
        } else {
          if (kind == 'd') v = static_cast<std::int32_t>(v);
          if (!std::u32string_view{U"diuoxX"}.contains(code)) return invalid();
          bool decimal = code == 'i' || code == 'd';
          numeric      = precision < 0;
          if (decimal) sign(v < 0);
          auto magnitude = static_cast<std::uint64_t>(v);
          if (decimal && v < 0) magnitude = 0 - magnitude;
          if (!decimal && kind == 'd') magnitude = static_cast<std::uint32_t>(magnitude);
          int         base = code == 'o' ? 8 : code == 'x' || code == 'X' ? 16 : 10;
          std::string text;
          text.resize(std::numeric_limits<std::uint64_t>::digits);
          auto result = std::to_chars(text.data(), text.data() + text.size(), magnitude, base);
          if (precision || magnitude) part.assign(text.data(), result.ptr);
          if (code == 'X')
            for (auto& ch: part) ch = ascii::to_upper(ch);
          if (std::cmp_greater(precision, part.size()))
            part.insert(0, static_cast<std::size_t>(precision) - part.size(), '0');
          if (options.contains('#') && base == 16 && magnitude) prefix = code == 'x' ? U"0x" : U"0X";
          if (options.contains('#') && base == 8 && !part.starts_with('0')) prefix = U"0";
        }
      } else return invalid();
      auto size = prefix.size() + part.size();
      if (std::cmp_greater(width, size)) {
        if (left) part.append(static_cast<std::size_t>(width) - size, ' ');
        else if (numeric && options.contains('0')) part.insert(0, static_cast<std::size_t>(width) - size, '0');
        else out.append(static_cast<std::size_t>(width) - size, ' ');
      }
      out += prefix;
      out += part;
      if (out.size() > bound) return bad(vm);
    }
    if (out.size() > bound) return bad(vm);
    return point_string(*engine, out);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = read}]] auto GetParentScriptDirectory() -> std::string {
    auto const& dir = client.services_.parent_directory;
    return dir.empty() ? PathProperty::get_file_directory(io::utf8_path(client.engine_->get_path())) : dir;
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = read}]] auto GetCurrentScriptPath(script_machine& vm)
    -> std::string {
    auto& unit = *client.engine_;
    return io::utf8_path(unit.lines ? unit.lines->lookup(vm.get_current_line()).path : unit.get_path());
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = read}]] auto GetWorkingDirectory(script_machine& vm)
    -> std::string {
    std::error_code ec;
    auto            path = std::filesystem::current_path(ec);
    if (ec) {
      bad(vm);
      return {};
    }
    return io::utf8_path(path.native());
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = read}]] auto GetModuleName() -> std::string {
    return PathProperty::module_name();
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = read}]] auto GetFileName(std::string_view path)
    -> std::string {
    return PathProperty::get_file_name(path);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = read}]] auto GetFileNameWithoutExtension(
    std::string_view path
  ) -> std::string {
    return PathProperty::get_file_name_without_extension(path);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = read}]] auto GetFileTopDirectory(std::string_view path)
    -> std::string {
    return PathProperty::get_directory_name(path);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = read}]] auto GetFileExtension(std::string_view path)
    -> std::string {
    return PathProperty::get_file_extension(path);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = read}]] auto GetFileDirectoryFromModule(
    std::string_view path
  ) -> std::string {
    return PathProperty::get_directory_without_module_directory(path);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = read}]] auto IsFileExists(std::string_view path) -> bool {
    if (path.empty() || path.contains('\0')) return false;
    std::error_code ec;
    auto&           ports = client.services_;
    return std::filesystem::is_regular_file(io::native_path(path), ec)
        || (ports.files && ports.files->resolve(std::string(path)));
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = read}]] auto IsDirectoryExists(std::string_view path)
    -> bool {
    if (path.empty() || path.contains('\0')) return false;
    std::error_code ec;
    auto&           ports = client.services_;
    return std::filesystem::is_directory(io::resolved(io::native_path(path), true), ec)
        || (ports.files && ports.files->has_directory(path));
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = clock_read}]] auto GetSystemTimeMilliS() -> std::int64_t {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
      .count();
  }

  [[= script::ScriptFn{.dialects = zl, .leaf = true, .fx = clock_read}]] auto GetSystemTimeMicroS() -> std::int64_t {
    return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::system_clock::now().time_since_epoch())
      .count();
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = clock_read}]] auto GetSystemTimeNanoS() -> std::int64_t {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::system_clock::now().time_since_epoch())
      .count();
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = state}]] auto
    WriteLog(value const& first, std::span<value const> tail) -> void {
    auto message = first.utf8();
    for (auto const& item: tail) {
      message += ',';
      message += item.utf8();
    }
    client.Func_WriteLog(script::to_script_text(message));
  }

  auto message_window(value const& title, value const& body, std::uint32_t flags) -> std::int64_t {
    auto const& show = client.client_ports().message;
    if (show) return show(title.utf8(), body.utf8(), flags);
    client.Func_WriteLog(script::to_script_text(title.utf8() + ',' + body.utf8()));
    return 1;
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = false, .fx = opaque}]] auto
    RaiseMessageWindow(value const& title, value const& body) -> std::int64_t {
    return message_window(title, body, 0);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = false, .fx = opaque}]] auto
    RaiseMessageWindow(value const& title, value const& body, value const& flags) -> std::int64_t {
    return message_window(title, body, static_cast<std::uint32_t>(flags.as_int()));
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = read}]] auto
    GetCommonData(script_machine& vm, value const& key) -> value {
    return client.Func_GetCommonData(vm, key, {});
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = read}]] auto
    GetAreaCommonData(script_machine& vm, value const& area, value const& key) -> value {
    return client.api_get_area_common_data(vm, area, key, {});
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = write}]] auto DeleteWholeAreaCommonData(
    std::string_view area
  ) -> void {
    client.common_data_manager_->erase(area_key(area));
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = write}]] auto
    LoadAreaCommonDataValuePointer(std::string_view area, std::string_view key, value const& initial) -> std::int64_t {
    auto& manager = *client.common_data_manager_;
    return manager.load_handle(area_key(area), area_key(key), &initial);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = write}]] auto
    LoadAreaCommonDataValuePointer(std::string_view area, std::string_view key) -> std::int64_t {
    auto& manager = *client.common_data_manager_;
    return manager.load_handle(area_key(area), area_key(key), nullptr);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = write}]] auto
    LoadCommonDataValuePointer(std::string_view key, value const& initial) -> std::int64_t {
    auto& manager = *client.common_data_manager_;
    return manager.load_handle(manager.get_default_area_name(), area_key(key), &initial);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = write}]] auto LoadCommonDataValuePointer(
    std::string_view key
  ) -> std::int64_t {
    auto& manager = *client.common_data_manager_;
    return manager.load_handle(manager.get_default_area_name(), area_key(key), nullptr);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = read}]] auto IsValidCommonDataValuePointer(std::int64_t id)
    -> bool {
    return client.common_data_manager_->access_handle(id, nullptr, nullptr);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = write}]] auto
    SetCommonDataPtr(std::int64_t id, value const& input) -> void {
    client.common_data_manager_->access_handle(id, nullptr, &input);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = read}]] auto GetCommonDataPtr(std::int64_t id) -> value {
    return GetCommonDataPtr(id, {});
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = true, .fx = read}]] auto
    GetCommonDataPtr(std::int64_t id, value const& fallback) -> value {
    auto result = fallback;
    client.fence_stage();
    client.common_data_manager_->access_handle(id, &result, nullptr);
    return result;
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = false, .fx = write}]] auto
    SaveCommonDataAreaA2(std::string_view area, std::string_view path) -> bool {
    return client.common_file(area, path, true);
  }

  [[= script::ScriptFn{.dialects = sx, .leaf = false, .fx = write}]] auto
    LoadCommonDataAreaA2(std::string_view area, std::string_view path) -> bool {
    return client.common_file(area, path, false);
  }
};

namespace {
constexpr auto standard_function = script::collect_bindings<ScriptApi, script::DxAdapter>(sx | zl);
static_assert(standard_function.size() == 180);
}  // namespace

auto ScriptClientBase::register_standard() -> void {
  // Called by ScriptClientBase after allocating the two independent streams.
  auto const seed = static_cast<std::uint32_t>(mt_->get_seed());
  mt_->initialize_state(seed ^ 0xc3c3c3c3u);
  private_random_.initialize_state(((seed ^ 0xf27ea021u) << 11) ^ ((seed ^ 0x8b56c1b5u) >> 11));
  add_function<standard_function>();
  add_function<standard_constants>();
}
}  // namespace engine::runtime
