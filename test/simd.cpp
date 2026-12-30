#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <quadmath.h>
import std;
import dnc.test.fixture;
import dnc.engine.platform;
import dnc.engine.simd;
import dnc.engine.core.job;
import dnc.engine.core.math;

extern "C" double cr_pow(double, double);

namespace {
using namespace engine::simd;
static_assert(media_tier(tier::avx2, {.sse2 = true, .sse41 = true, .avx2 = true}) == tier::sse41);
static_assert(media_tier(tier::avx512, {.sse2 = true, .avx2 = true, .avx512 = true}) == tier::sse2);
static_assert(media_tier(tier::avx2, {.avx2 = true, .fma = true}) == tier::avx2);
using Clock = std::chrono::steady_clock;
using Word  = std::uint64_t;

void check(bool ok, std::source_location loc = std::source_location::current()) {
  if (!ok) {
    std::print(stderr, "failed at {:d}\n", loc.line());
    std::terminate();
  }
}

auto bits(double x) { return std::bit_cast<Word>(x); }

auto same_columns(auto const& lhs, auto const& rhs) -> bool {
  auto as_bytes = [](auto const& value) { return std::as_bytes(std::span(&value, 1)); };
  return std::ranges::equal(as_bytes(lhs), as_bytes(rhs));
}

void power_bits() {
  using Limits        = std::numeric_limits<double>;
  unsigned mismatches = 0;
  auto     compare    = [&](double x) {
    for (double y: {0., -0., 1., -1., 2., 0.5}) {
      auto actual   = bits(engine::math::pow(x, y));
      auto expected = bits(cr_pow(x, y));
      if (actual != expected && ++mismatches <= 12)
        std::print(
          stderr,
          "pow(0x{:a}, 0x{:a}) got {:016x} expected {:016x}\n",
          x,
          y,
          static_cast<unsigned long long>(actual),
          static_cast<unsigned long long>(expected)
        );
    }
  };
  for (double x:
       {0.,
        Limits::infinity(),
        Limits::quiet_NaN(),
        Limits::denorm_min(),
        std::nextafter(Limits::min(), 0.),
        Limits::min(),
        Limits::max(),
        1.,
        2.,
        0.5,
        std::numbers::pi}) {
    compare(x);
    compare(-x);
  }
  std::mt19937_64 rng(0xb4b1);
  for (unsigned i = 0; i < 4096; ++i) compare(std::bit_cast<double>(rng()));
  check(!mismatches);
}

auto same(Pair a, Pair b) { return bits(a.sine) == bits(b.sine) && bits(a.cosine) == bits(b.cosine); }

auto plans() {
  std::vector<Plan> result;
  Plan              p;
  check(!p.select("unknown") && p.level() != tier::avx512);
  for (auto label: {"scalar", "sse2", "sse41", "avx2", "avx512"}) {
    if (p.select(label)) {
      check(name(p.level()) == label);
      result.push_back(p);
    } else std::print("unsupported {}\n", label);
  }
  return result;
}

auto golden(double x) -> Pair {
  if (!std::isfinite(x)) {
    auto nan = std::bit_cast<double>(std::isnan(x) ? bits(x) | 0x8000000000000ull : 0x7ff8000000000000ull);
    return {nan, nan};
  }
  return {static_cast<double>(sinq(x)), static_cast<double>(cosq(x))};
}

auto accuracy(std::vector<Plan> const& paths, bool full, std::string_view fixture) -> void {
  std::mt19937_64     rng(31);
  std::vector<double> input;
  constexpr auto      inf = std::numeric_limits<double>::infinity();
  for (double a: {0., -0., std::numbers::pi / 2, std::numbers::pi, 2 * std::numbers::pi, 0x1p-27, 0x1p24}) {
    for (double direction: {inf, -inf}) {
      double x = a;
      for (int i = 0; i <= 4; ++i) {
        input.push_back(x);
        input.push_back(-x);
        x = std::nextafter(x, direction);
      }
    }
  }
  for (auto x:
       {inf,
        -inf,
        std::numeric_limits<double>::max(),
        std::numeric_limits<double>::min(),
        std::bit_cast<double>(0xfff800000000abcdull),
        std::bit_cast<double>(0x7ff0000000001234ull)})
    input.push_back(x);
  for (int i = 0; i < 128; ++i) input.push_back(std::bit_cast<double>(rng()));
  auto const hard_start = input.size();
  auto const cases      = test_files::read(std::filesystem::path{fixture});
  for (auto line: cases | std::views::split('\n')) {
    std::string_view text{line};
    auto const       first = text.find_first_not_of(" \t\r\n");
    if (first == text.npos || text[first] == '#') continue;
    text.remove_prefix(first);
    auto const negative = text.front() == '-';
    if (negative || text.front() == '+') text.remove_prefix(1);
    check(text.starts_with("0x") || text.starts_with("0X"));
    text.remove_prefix(2);
    double     value{};
    auto const end    = text.data() + text.size();
    auto const parsed = std::from_chars(text.data(), end, value, std::chars_format::hex);
    check(parsed.ec == std::errc{} && std::isfinite(value));
    auto const rest = std::string_view(parsed.ptr, end).find_first_not_of(" \t\r\n");
    check(rest == text.npos || parsed.ptr[rest] == '#');
    input.push_back(negative ? -value : value);
  }
  check(input.size() == hard_start + 853);  // Every numeric row of the pinned CORE-MATH cases.wc.
  auto const special = input.size();
  unsigned   steps   = full ? 262144 : 16384;
  for (unsigned i = 0; i < steps; ++i) {
    input.push_back((2. * std::numbers::pi * i) / steps);
    double u = static_cast<double>(rng() >> 11) * 0x1p-53;
    input.push_back((u - .5) * 20.);
    input.push_back((i & 1 ? -1 : 1) * (1000. + u * 9999000.));
  }
  std::vector<Pair> expected;
  unsigned          legacy = 0, squares = 0, roots = 0;
  for (auto x: input) {
    auto g = reference(x);
    expected.push_back(g);
    if (std::isfinite(x)) {
      legacy  += !same(g, {std::sin(x), std::cos(x)});
      squares += bits(std::pow(x, 2)) != bits(x * x);
      roots   += bits(std::pow(std::abs(x), .5)) != bits(std::sqrt(std::abs(x)));
    }
    if (std::isfinite(x) && (expected.size() <= hard_start || expected.size() > special)) {
      auto r = golden(x);
      if (!same(r, g))
        std::print(stderr, "ref x=0x{:a} s=0x{:a}/0x{:a} c=0x{:a}/0x{:a}\n", x, r.sine, g.sine, r.cosine, g.cosine);
      check(same(r, g));
    }
  }
  std::print("oracle {:d} legacy={:d} pow2={:d} pow_half={:d}\n", input.size(), legacy, squares, roots);
  for (auto plan: paths) {
    Column a{};
    Waves  w{};
    // Tail lanes must not write past n, including when the final mask crosses a word.
    std::ranges::copy_n(input.data(), capacity, a.data());
    for (std::size_t n = 0; n <= capacity; ++n) {
      w.sine.fill(7.);
      w.cosine.fill(9.);
      plan.sincos(a, w, n);
      for (std::size_t j = 0; j < capacity; ++j)
        check(same({w.sine[j], w.cosine[j]}, j < n ? expected[j] : Pair{7., 9.}));
    }
    auto test = [&](std::size_t first, std::size_t last) {
      std::size_t fallback = 0;
      while (first < last) {
        auto n = std::ranges::min(last - first, capacity);
        std::ranges::copy(std::span{input}.subspan(first, n), a.data());
        fallback += plan.sincos(a, w, n).fallback;
        for (std::size_t j = 0; j < n; ++j) {
          auto g = expected[first + j];
          Pair got{w.sine[j], w.cosine[j]};
          if (!same(got, g))
            std::print(
              stderr, "x=0x{:a} s=0x{:a}/0x{:a} c=0x{:a}/0x{:a}\n", a[j], got.sine, g.sine, got.cosine, g.cosine
            );
          check(same(got, g));
        }
        first += n;
      }
      return fallback;
    };
    auto special_fallback = test(0, hard_start), hard = test(hard_start, special), normal = test(special, input.size());
    std::print(
      "trig {} special={:d}/{:d} hard={:d}/{:d} fallback={:d}/{:d}\n",
      name(plan.level()).data(),
      special_fallback,
      hard_start,
      hard,
      special - hard_start,
      normal,
      input.size() - special
    );
    check(normal * 200 < input.size() - special);
  }
}

void logic(Plan p, Plan scalar) {
  Linear          init{};
  Polar           polar{};
  Circles         circles{};
  std::mt19937_64 rng(11);
  for (unsigned i = 0; i < capacity; ++i) {
    init.x[i] = polar.x[i] = circles.x[i] = static_cast<double>(rng() % 420) - 10;
    init.y[i] = polar.y[i] = circles.y[i] = static_cast<double>(rng() % 480) - 10;
    init.vx[i] = polar.speed[i] = static_cast<double>(i % 8);
    init.vy[i]                  = -init.vx[i];
    init.ax[i] = polar.accel[i] = i % 3 == 0 ? 0. : i % 2 ? .6 : -.6;
    init.ay[i]                  = -init.ax[i];
    init.limit_x[i] = polar.limit[i] = 4.;
    init.limit_y[i]                  = -4.;
    polar.degrees[i]                 = static_cast<double>(i) * 3.7;
    polar.turn[i]                    = i % 2 ? .2 : 0.;
    circles.r[i]                     = static_cast<double>(i % 7);
  }
  init.vx[0] = -0.;
  init.x[0]  = 0.;
  init.y[0]  = 448;
  init.x[1]  = std::nextafter(384., 400.);
  init.vx[1] = init.ax[1] = 0.;
  init.vy[3]              = std::bit_cast<double>(0x7ff8000000000456ull);
  polar.degrees[3]        = std::numeric_limits<double>::infinity();
  polar.degrees[5]        = std::bit_cast<double>(0x7ff8000000000123ull);
  circles.x[4]            = 1e300;
  circles.r[4]            = 1e300;
  circles.x[5]            = init.vy[3];
  circles.y[6]            = 1e-300;
  for (unsigned i = 0; i < 3; ++i) {
    circles.x[i] = 5;
    circles.y[i] = i == 0 ? 7. : std::nextafter(7., i == 1 ? 0. : 8.);
    circles.r[i] = 4;
  }
  Bounds     r{0, 0, 384, 448};
  std::array lines{
    Segment{    {0, 0},    {10, 0}, 3},
    Segment{   {10, 0},   {20, 20}, 1},
    Segment{{100, 100}, {100, 100}, 5}
  };
  for (auto n: {0u, 1u, 2u, 3u, 4u, 5u, 7u, 8u, 9u, 15u, 16u, 17u, 63u, 64u, 65u, 255u, 256u}) {
    auto a = init, b = init;
    auto c = polar, d = polar;
    Mask ma{}, mb{};
    scalar.linear(a, r, ma, n);
    p.linear(b, r, mb, n);
    check(ma == mb && same_columns(a, b));
    scalar.polar(c, r, ma, n);
    p.polar(d, r, mb, n);
    check(ma == mb && same_columns(c, d));
    Mask hold{};
    for (unsigned j = 0; j < n; j += 3) hold[j / 64] |= std::uint64_t{1} << (j % 64);
    for (bool constant: {false, true})
      for (bool fixed: {false, true})
        for (bool masked: {false, true}) {
          auto l = init;
          auto v = polar;
          if (constant) {
            l.ax.fill(-0.);
            l.ay.fill(0.);
            v.accel.fill(-0.);
          }
          if (fixed) v.turn.fill(-0.);
          auto const* mask = masked ? &hold : nullptr;
          auto        l0   = l;
          auto        v0   = v;
          scalar.linear(l0, r, ma, n, {mask});
          p.linear(l, r, mb, n, {mask, constant});
          check(ma == mb && same_columns(l0, l));
          scalar.polar(v0, r, ma, n, {mask});
          p.polar(v, r, mb, n, {mask, constant, fixed});
          check(ma == mb && same_columns(v0, v));
        }
    auto frozen = polar;
    p.polar(frozen, r, mb, n, {&hold});
    auto held = init;
    p.linear(held, r, ma, n, {&hold});
    for (unsigned j = 0; j < n; ++j) {
      bool const  still  = j % 3 == 0;
      auto const& expect = still ? polar : c;
      auto const& xy     = still ? init : a;
      check(bits(expect.x[j]) == bits(frozen.x[j]));
      check(bits(expect.y[j]) == bits(frozen.y[j]));
      check(bits(expect.degrees[j]) == bits(frozen.degrees[j]));
      check(bits(expect.speed[j]) == bits(frozen.speed[j]));
      check(bits(xy.x[j]) == bits(held.x[j]) && bits(xy.vy[j]) == bits(held.vy[j]));
    }
    Hits h{}, g{};
    auto compare = [&] {
      check(g.count == h.count && std::ranges::equal(std::span(g.ids).first(g.count), std::span(h.ids).first(h.count)));
    };
    scalar.circles(circles, {5, 0, 3}, g, n);
    p.circles(circles, {5, 0, 3}, h, n);
    compare();
    if (n == 3) check(h.count == 2 && h.ids[0] == 0 && h.ids[1] == 1);
    for (unsigned k = 1; k <= 3; ++k) {
      auto seg = std::span(lines).first(k);
      scalar.chain(circles, seg, g, n);
      p.chain(circles, seg, h, n);
      compare();
      if (n == 3 && k == 1) check(h.count == 1 && h.ids[0] == 1);
    }
  }
}

struct Errors {
  double   absolute{}, relative{};
  unsigned ulp{};

  void add(float value, double ref) {
    check(std::isfinite(value) && std::isfinite(ref));
    auto diff    = std::abs(static_cast<double>(value) - ref);
    absolute     = std::ranges::max(absolute, diff);
    relative     = std::ranges::max(relative, diff / std::ranges::max(std::abs(ref), 1e-4));
    auto ordered = [](float x) {
      auto b = std::bit_cast<unsigned>(x);
      return b >> 31 ? 0x80000000u - (b & 0x7fffffffu) : 0x80000000u + b;
    };
    auto a = ordered(value), b = ordered(static_cast<float>(ref));
    ulp = std::ranges::max(ulp, std::ranges::max(a, b) - std::ranges::min(a, b));
  }
};

void media(Plan p) {
  // A subspan can start one float past a cache line on every tier.
  alignas(64) std::array<float, 34> source{}, gains{}, output{};
  source.fill(2.F);
  gains.fill(.25F);
  check(p.mix({std::span(source).subspan(1, 32), std::span(gains).subspan(1, 32), std::span(output).subspan(1, 32)}));
  check(output.front() == 0.F && output.back() == 0.F);
  check(std::ranges::all_of(std::span(output).subspan(1, 32), [](float x) { return x == .5F; }));
  Errors             audio, visual;
  std::vector<float> invalid_rates(33, std::numeric_limits<float>::quiet_NaN());
  p.gain(invalid_rates);
  check(std::ranges::all_of(invalid_rates, [](float rate) { return rate == 0; }));
  std::mt19937 rng(13);
  for (unsigned n = 1; n <= 259; ++n) {
    std::vector<float>  x(n), y(n), z(n), u(n), v(n), w(n), gain(n), out(n);
    std::vector<double> expected(n);
    auto                unit = [&] { return static_cast<float>(rng() % 65536) / 65536.F; };
    for (unsigned i = 0; i < n; ++i) {
      x[i]    = unit();
      y[i]    = unit();
      z[i]    = unit();
      gain[i] = static_cast<float>(i) / static_cast<float>(n);
    }
    p.gain(gain);
    for (unsigned i = 0; i < n; ++i)
      audio.add(gain[i], std::pow(static_cast<double>(static_cast<float>(i) / static_cast<float>(n)), 1.66));
    for (int j = 0; j < 8; ++j) {
      for (unsigned i = 0; i < n; ++i) x[i] = (unit() - .5F) * .125F;
      check(p.mix({x, gain, out}));
      for (unsigned i = 0; i < n; ++i) expected[i] += static_cast<double>(x[i]) * gain[i];
    }
    for (unsigned i = 0; i < n; ++i) audio.add(out[i], expected[i]);
    Visual points{
      x, y, z, u, v, w, {1, .23F, .57F, .125F, .71F, 1, .5F, .25F, .5F, .25F, 1, .5F}
    };
    check(p.transform(points));
    for (unsigned i = 0; i < n; ++i) {
      double a = x[i], b = y[i], c = z[i];
      visual.add(u[i], a + static_cast<double>(.23F) * b + static_cast<double>(.57F) * c + .125);
      visual.add(v[i], static_cast<double>(.71F) * a + b + .5 * c + .25);
      visual.add(w[i], .5 * a + .25 * b + c + .5);
    }
    check(p.interpolate(x, y, .375F, u));
    for (unsigned i = 0; i < n; ++i)
      visual.add(u[i], static_cast<double>(x[i]) * .625 + static_cast<double>(y[i]) * .375);
  }
  for (auto const& e: {&audio, &visual}) {
    std::print(
      "fp32 {} {} abs={:.9g} relative={:.9g} ulp={:d}\n",
      name(p.level()).data(),
      e == &audio ? "audio" : "visual",
      e->absolute,
      e->relative,
      e->ulp
    );
    check(e->absolute < 1e-6 && e->relative < .001);
  }
}

auto throughput(std::vector<Plan> const& paths) -> void {
  std::mt19937_64     rng(11);
  std::vector<Column> inputs(32);
  for (auto& a: inputs)
    for (auto& x: a) x = static_cast<double>(rng() >> 11) * 0x1p-53 * 6.28;
  std::vector<Waves> outputs(inputs.size());
  auto               measure = [&](char const* label, auto fn) {
    std::vector<double> times;
    Word                checksum{};
    for (unsigned r = 0; r < 102; ++r) {
      auto start = Clock::now();
      for (std::size_t i = 0; i < inputs.size(); ++i) fn(inputs[i], outputs[i]);
      auto stop = Clock::now();
      if (r) times.push_back(std::chrono::duration<double, std::nano>(stop - start).count() / 8192.);
      for (auto const& w: outputs)
        for (unsigned i = 0; i < capacity; ++i) checksum = checksum * 31 + bits(w.sine[i]) + bits(w.cosine[i]);
    }
    std::ranges::sort(times);
    std::print("speed {} ns={:.3f} p99={:.3f} checksum={:d}\n", label, times[50], times[99], checksum);
  };
  measure("ucrt", [](Column const& a, Waves& w) {
    for (unsigned j = 0; j < capacity; ++j) {
      w.sine[j]   = std::sin(a[j]);
      w.cosine[j] = std::cos(a[j]);
    }
  });
  for (auto p: paths) measure(name(p.level()).data(), [&](Column const& a, Waves& w) { p.sincos(a, w); });
}
}  // namespace

auto main(int argc, char** argv) -> int {
  auto const                              arguments = engine::platform::normalize_arguments(argc, argv);
  std::span<std::string_view const> const options{arguments};
  power_bits();
  bool full  = options.size() >= 2 && options[1] == "--bench";
  auto paths = plans();
  check(!paths.empty());
  accuracy(paths, full, options.size() > 2 ? options[2] : "cases.wc");
  for (auto p: paths) {
    logic(p, paths.front());
    media(p);
  }
  if (full) throughput(paths);
  std::println("verified");
}
