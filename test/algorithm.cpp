#include <cstdint>
#include <cstdlib>
#include <cstring>
import std;
import dnc.engine.platform;
import dnc.engine.session.render_session;
import dnc.engine.core.job;
import dnc.engine.simd;

namespace chrono = std::chrono;
namespace ranges = std::ranges;

namespace {
using Id      = std::uint32_t;
using Clock   = chrono::steady_clock;
using Time    = Clock::time_point;
using Word    = std::uint64_t;
using Samples = std::vector<double>;
thread_local Word volatile allocations{};

void check(bool ok, std::source_location where = std::source_location::current()) {
  if (!ok) {
    std::print(std::cerr, "algorithm check failed at {:d}\n", where.line());
    std::terminate();
  }
}

double us(Time a, Time b) { return chrono::duration<double, std::micro>(b - a).count(); }

double percentile(Samples values, unsigned p = 50) {
  check(!values.empty());
  ranges::sort(values);
  return values[(p * values.size() - 1) / 100];
}

struct Random {
  std::mt19937 gen{0x4d5a};

  double unit() { return static_cast<double>(gen()) / 4294967296.; }
};

struct Point {
  double x, y;
};

struct Circle {
  Point  p;
  double r;
};

struct Segment {
  Point  a, b;
  double width;
};

struct Box {
  double l, t, r, b;
};

bool overlap(Box a, Box b) { return a.l <= b.r && a.r >= b.l && a.t <= b.b && a.b >= b.t; }

Box bounds(Circle c) { return {c.p.x - c.r, c.p.y - c.r, c.p.x + c.r, c.p.y + c.r}; }

Box bounds(Segment s) {
  return {
    ranges::min(s.a.x, s.b.x) - s.width,
    ranges::min(s.a.y, s.b.y) - s.width,
    ranges::max(s.a.x, s.b.x) + s.width,
    ranges::max(s.a.y, s.b.y) + s.width
  };
}

Point operator-(Point a, Point b) { return {a.x - b.x, a.y - b.y}; }

double dot(Point a, Point b) { return a.x * b.x + a.y * b.y; }

double sq(double x) { return x * x; }

bool hit(Circle a, Circle b) {
  auto d = a.p - b.p;
  return dot(d, d) <= sq(a.r + b.r);
}

// Woo checks endpoints against the circle alone, then uses strict distance for the body.
bool original(Segment s, Circle c) {
  auto v = s.b - s.a, u = s.a - s.b, p = c.p - s.a, q = c.p - s.b;
  if (c.r >= std::pow(dot(p, p), .5) || c.r >= std::pow(dot(q, q), .5)) return true;
  if (dot(v, p) < 0 || dot(u, q) < 0) return false;
  double length = std::pow(dot(v, v), .5);
  if (length <= 0) return false;
  Point  axis{v.x / length, v.y / length};
  double d = dot(p, axis);
  Point  residual{p.x - d * axis.x, p.y - d * axis.y};
  return std::pow(dot(residual, residual), .5) < s.width + c.r;
}

bool squared(Segment s, Circle c) {
  auto v = s.b - s.a, p = c.p - s.a, q = c.p - s.b;
  if (dot(p, p) <= sq(c.r) || dot(q, q) <= sq(c.r)) return true;
  if (dot(v, p) < 0 || dot(s.a - s.b, q) < 0) return false;
  return sq(v.x * p.y - v.y * p.x) < sq(s.width + c.r) * dot(v, v);
}

struct Body {
  Circle  c;
  Segment line;
  Box     box;
  bool    laser;
};

struct Scene {
  int                 w, h;
  bool                mixed;
  std::vector<Body>   bodies;
  std::vector<Circle> queries;

  Scene(int width, int height, unsigned n, int kind): w(width), h(height), mixed(kind == 3), bodies(n) {
    Random rng;
    queries.push_back({
      {.5 * w, .8 * h},
      3
    });
    for (int i = 0; i < 16; ++i)
      queries.push_back({
        {rng.unit() * w, rng.unit() * h},
        8. + i % 4
      });
    if (mixed)
      for (int i = 1; i <= 8; ++i) queries[i].r = 14;
    queries[1] = {
      {w * .5, h * .25},
      12
    };
    for (unsigned i = 0; i < n; ++i) {
      double x = rng.unit() * w, y = rng.unit() * h;
      if (kind == 1) {
        double angle = i * .123, radius = (i % 128) * 1.4;
        x = w * .5 + radius * std::cos(angle);
        y = h * .65 + radius * std::sin(angle);
      }
      if (kind == 2) {
        x = w * .5 + rng.unit() * 12 - 6;
        y = h * .25 + rng.unit() * 12 - 6;
      }
      bool   laser = kind == 3 && i % 16 == 0;
      Circle c{
        {x, y},
        2. + i % 5
      };
      Segment s{
        c.p, {x + 72 * rng.unit() - 36, y + 36 + rng.unit() * 60},
         3
      };
      bodies[i] = {c, s, laser ? bounds(s) : bounds(c), laser};
    }
  }

  void advance(int frame) {
    for (unsigned i = 0; i < bodies.size(); ++i) {
      auto&  b    = bodies[i];
      double dx   = ((i + static_cast<unsigned>(frame)) % 4 == 0) ? .25 : -.0625;
      b.c.p.x    += dx;
      b.line.a.x += dx;
      b.line.b.x += dx;
      b.box.l    += dx;
      b.box.r    += dx;
    }
  }
};

using Output = std::vector<Word>;

void test_pair(Scene const& scene, unsigned q, Id id, Output& out) {
  // Mixed scene: friendly shots target enemies, hostile shots target player or erase fields.
  if (scene.mixed && ((q >= 1 && q <= 8) != (id % 4 == 1))) return;
  auto const& a = scene.bodies[id];
  auto        b = scene.queries[q];
  if (a.laser ? original(a.line, b) : hit(a.c, b)) out.push_back((Word(q) << 32) | id);
}

void brute(Scene const& s, Output& out) {
  out.clear();
  for (unsigned q = 0; q < s.queries.size(); ++q)
    for (Id i = 0; i < s.bodies.size(); ++i) test_pair(s, q, i, out);
}

template<class T>
size_t bytes(std::vector<T> const& v) {
  return v.capacity() * sizeof(T);
}

struct Links {
  struct Link {
    Id  id;
    int next;
  };

  std::vector<int>  head;
  std::vector<Link> entries;

  explicit Links(unsigned count): head(count) {}

  void reset() {
    ranges::fill(head, -1);
    entries.clear();
  }

  void add(int cell, Id id) {
    entries.push_back({id, head[cell]});
    head[cell] = static_cast<int>(entries.size() - 1);
  }

  void visit(int cell, auto const& emit) const {
    for (auto i = head[cell]; i >= 0; i = entries[i].next) emit(entries[i].id);
  }

  size_t memory() const { return bytes(head) + bytes(entries); }
};

struct Grid {
  int   cols, rows;
  Links lists;

  explicit Grid(Scene const& s):
    cols((s.w + 31) / 32), rows((s.h + 31) / 32), lists(static_cast<unsigned>(cols * rows)) {}

  void cells(Box b, auto const& f) const {
    auto x = [&](double v) { return ranges::clamp(static_cast<int>(v / 32), 0, cols - 1); };
    auto y = [&](double v) { return ranges::clamp(static_cast<int>(v / 32), 0, rows - 1); };
    for (int j = y(b.t); j <= y(b.b); ++j)
      for (int i = x(b.l); i <= x(b.r); ++i) f(j * cols + i);
  }

  void build(Scene const& s) {
    lists.reset();
    for (Id i = 0; i < s.bodies.size(); ++i) cells(s.bodies[i].box, [&](int cell) { lists.add(cell, i); });
  }

  void query(Box box, auto const& emit) const {
    cells(box, [&](int cell) { lists.visit(cell, emit); });
  }

  size_t memory() const { return lists.memory(); }
};

struct Quad {
  // Five levels below the root. Split-straddling boxes stay at the parent.
  Links  lists{1365};
  double sx, sy;

  explicit Quad(Scene const& s): sx(32. / s.w), sy(32. / s.h) {}

  static int coord(double value) { return ranges::clamp(static_cast<int>(value), 0, 31); }

  void build(Scene const& s) {
    lists.reset();
    for (Id i = 0; i < s.bodies.size(); ++i) {
      auto box = s.bodies[i].box;
      int  x = coord(box.l * sx), y = coord(box.t * sy), diff = (x ^ coord(box.r * sx)) | (y ^ coord(box.b * sy)),
           cell = 0;
      for (int bit = 16; bit > diff; bit >>= 1)
        cell = 4 * cell
             + 1
             + static_cast<int>(static_cast<bool>(x & bit))
             + 2 * static_cast<int>(static_cast<bool>(y & bit));
      lists.add(cell, i);
    }
  }

  void query(Box b, auto const& emit) const {
    int  x = coord(b.l * sx), y = coord(b.t * sy), r = coord(b.r * sx), bottom = coord(b.b * sy);
    auto walk = [&](this auto const& self, int cell, int left, int top, int half) -> void {
      lists.visit(cell, emit);
      if (!half) return;
      for (int k = 0; k < 4; ++k) {
        int cx = left + (k & 1) * half, cy = top + (k >> 1) * half;
        if (cx <= r && cx + half > x && cy <= bottom && cy + half > y) self(cell * 4 + 1 + k, cx, cy, half / 2);
      }
    };
    walk(0, 0, 0, 16);
  }

  size_t memory() const { return lists.memory(); }
};

struct Sweep {
  struct Edge {
    double left;
    Id     id;
  };

  std::vector<Edge> sorted;
  double            width{};

  explicit Sweep(Scene const& s): sorted(s.bodies.size()) {}

  void build(Scene const& s) {
    width = 0;
    for (Id i = 0; i < sorted.size(); ++i) {
      auto b    = s.bodies[i].box;
      width     = ranges::max(width, b.r - b.l);
      sorted[i] = {b.l, i};
    }
    ranges::sort(sorted, [](auto const& a, auto const& b) { return a.left < b.left; });
  }

  void query(Box b, auto const& emit) const {
    auto it = ranges::lower_bound(sorted, b.l - width, {}, &Edge::left);
    for (; it != sorted.end() && it->left <= b.r; ++it) emit(it->id);
  }

  size_t memory() const { return bytes(sorted); }
};

template<class Index>
void
spatial(char const* label, int w, int h, int kind, unsigned n, int rounds, engine::simd::Plan const* plan = nullptr) {
  Scene                 scene(w, h, n, kind);
  Index                 index(scene);
  std::vector<Word>     mask((n + 63) / 64);
  Output                reference, out;
  engine::simd::Circles batch;
  engine::simd::Hits    hits;
  std::array<Id, 256>   ids{};
  out.reserve(n * scene.queries.size());
  Samples builds, queries, totals;
  size_t  count = 0;
  for (int f = 0; f <= rounds; ++f) {
    scene.advance(f);
    brute(scene, reference);
    auto begin = Clock::now();
    index.build(scene);
    auto mid = Clock::now();
    out.clear();
    for (unsigned q = 0; q < scene.queries.size(); ++q) {
      auto box = bounds(scene.queries[q]);
      index.query(box, [&](Id i) {
        if (overlap(scene.bodies[i].box, box)) mask[i / 64] |= Word{1} << (i % 64);
      });
      std::size_t fill  = 0;
      auto        flush = [&] {
        if (!fill) return;
        auto target = scene.queries[q];
        plan->circles(batch, {target.p.x, target.p.y, target.r}, hits, fill);
        for (std::size_t k = 0; k < hits.count; ++k) out.push_back((Word(q) << 32) | ids[hits.ids[k]]);
        fill = 0;
      };
      for (Id j = 0; j < mask.size(); ++j) {
        auto bits = mask[j];
        mask[j]   = 0;
        while (bits) {
          auto        id = j * 64 + static_cast<Id>(std::countr_zero(bits));
          auto const& a  = scene.bodies[id];
          if (!plan || a.laser) {
            flush();
            test_pair(scene, q, id, out);
          } else if (!scene.mixed || ((q >= 1 && q <= 8) == (id % 4 == 1))) {
            ids[fill]       = id;
            batch.x[fill]   = a.c.p.x;
            batch.y[fill]   = a.c.p.y;
            batch.r[fill++] = a.c.r;
            if (fill == ids.size()) flush();
          }
          bits &= bits - 1;
        }
      }
      flush();
    }
    auto end = Clock::now();
    check(out == reference);
    if (f) {
      count += out.size();
      builds.push_back(us(begin, mid));
      queries.push_back(us(mid, end));
      totals.push_back(us(begin, end));
    }
  }
  std::print(
    "space {:d} {:d} {:d} {} {:.3f} {:.3f} {:.3f} {:.3f} {:d} {:d}\n",
    w,
    kind,
    n,
    label,
    percentile(builds),
    percentile(queries),
    percentile(totals),
    percentile(totals, 99),
    index.memory() + bytes(mask),
    count
  );
}

// Algebraic equivalence is not bit equivalence. Keep a separate compatibility check.
bool guarded(Segment s, Circle c) {
  auto   v = s.b - s.a, p = c.p - s.a, q = c.p - s.b;
  double d = dot(v, v), a = dot(p, p), b = dot(q, q), r = sq(c.r);
  auto   near = [](double x, double y) { return std::abs(x - y) <= 1e-10 * ranges::max({1., x, y}); };
  if (!(d > 1e-12 && d < 1e12 && a < 1e12 && b < 1e12 && c.r >= 0 && s.width >= 0) || near(a, r) || near(b, r))
    return original(s, c);
  if (a < r || b < r) return true;
  if (dot(v, p) < 0 || dot(s.a - s.b, q) < 0) return false;
  double left = sq(v.x * p.y - v.y * p.x), right = sq(s.width + c.r) * d;
  if (std::abs(left - right) <= 1e-10 * (a * d + right + 1)) return original(s, c);
  return left < right;
}

void narrow(int rounds) {
  Random              rng;
  std::vector<Circle> probes;
  for (unsigned i = 0; i < 8192; ++i)
    probes.push_back({
      {rng.unit() * 384, rng.unit() * 448},
      4
    });
  std::vector<Segment> chain;
  Point                start{65, 150};
  Box                  box = bounds(Circle{start, 3});
  for (int i = 1; i <= 32; ++i) {
    Point end{65. + 7 * i, 150. + 30 * std::sin(i * .35)};
    chain.push_back({start, end, 3});
    start  = end;
    auto b = bounds(chain.back());
    box    = {ranges::min(b.l, box.l), ranges::min(b.t, box.t), ranges::max(b.r, box.r), ranges::max(b.b, box.b)};
  }
  std::vector<Id> expected, result;
  result.reserve(probes.size());
  auto time = [&](char const* label, auto predicate) {
    Samples times;
    for (int f = 0; f <= rounds; ++f) {
      auto start_time = Clock::now();
      result.clear();
      for (Id i = 0; i < probes.size(); ++i)
        if (predicate(probes[i])) result.push_back(i);
      auto end = Clock::now();
      if (f) times.push_back(us(start_time, end));
      if (expected.empty()) expected = result;
      check(result == expected);
    }
    std::print("narrow {} {:.3f} {:.3f} {:d}\n", label, percentile(times), percentile(times, 99), result.size());
  };
  Segment beam{
    { 60,  40},
    {313, 363},
    4
  };
  time("legacy", [&](Circle c) { return original(beam, c); });
  time("square", [&](Circle c) { return squared(beam, c); });
  time("guarded", [&](Circle c) { return guarded(beam, c); });
  expected.clear();
  auto scan = [&](Circle c, auto predicate) {
    for (auto s: chain)
      if (predicate(s, c)) return true;
    return false;
  };
  time("chain", [&](Circle c) { return scan(c, [](Segment s, Circle x) { return original(s, x); }); });
  time("chain_box", [&](Circle c) {
    return overlap(box, bounds(c)) && scan(c, [](Segment s, Circle x) { return original(s, x); });
  });
  time("chain_square", [&](Circle c) {
    return overlap(box, bounds(c)) && scan(c, [](Segment s, Circle x) { return squared(s, x); });
  });
  time("chain_guarded", [&](Circle c) {
    return overlap(box, bounds(c)) && scan(c, [](Segment s, Circle x) { return guarded(s, x); });
  });
  unsigned tested = 0, disagree = 0;
  auto     compare = [&](Segment s, Circle c) {
    ++tested;
    bool ref  = original(s, c);
    disagree += ref != squared(s, c);
    check(guarded(s, c) == ref);
  };
  for (double scale: {1e-200, 1e-9, 1., 1e9, 1e160, std::numeric_limits<double>::quiet_NaN()}) {
    Segment s{
      {        0,         0},
      {3 * scale, 4 * scale},
      scale
    };
    for (double y: {.5, 1., std::nextafter(1., 2.), std::nextafter(1., 0.)})
      compare(
        s,
        {
          {-.1 * scale, 3.2 * scale * y},
          scale
      }
      );
    compare(
      {
        {0, 0},
        {0, 0},
        scale
    },
      {{scale, 0}, scale}
    );
  }
  for (int i = 0; i < 10000; ++i) {
    double dx = 10 + rng.unit() * 200, dy = rng.unit() * 200, len = std::sqrt(dx * dx + dy * dy);
    for (double distance: {7., std::nextafter(7., 0.), std::nextafter(7., 8.)})
      compare(
        {
          { 0,  0},
          {dx, dy},
          3
      },
        {{dx * .5 - distance * dy / len, dy * .5 + distance * dx / len}, 4}
      );
  }
  std::print("boundary {:d} {:d}\n", tested, disagree);
}

struct Item {
  unsigned priority, seq;
  bool     operator==(Item const&) const = default;
};

// Keep input construction on the preparation side of the allocation counters under LTO.
[[gnu::noipa]] auto copy_input(std::vector<Item> const& input) -> std::vector<Item> { return input; }

void sorting(unsigned n, int rounds) {
  Random            rng;
  std::vector<Item> input(n), scratch(n);
  for (unsigned i = 0; i < n; ++i) input[i] = {static_cast<unsigned>(rng.gen() % 101), i};
  auto less     = [](Item a, Item b) { return a.priority < b.priority; };
  auto expected = input;
  ranges::stable_sort(expected, less);
  auto run = [&](char const* label, auto prepare, auto operation) {
    Samples times;
    Word    alloc = 0, init = 0;
    for (int f = 0; f <= rounds; ++f) {
      auto prior  = allocations;
      auto items  = prepare();
      auto before = allocations;
      auto begin  = Clock::now();
      operation(items);
      auto end = Clock::now();
      alloc    = allocations - before;
      init     = before - prior;
      check(init == (std::string_view(label) == "list" ? n : 1u));
      check(ranges::equal(items, expected));
      if (f) times.push_back(us(begin, end));
    }
    std::print(
      "sort {:d} {} {:.3f} {:.3f} {:d} {:d}\n", n, label, percentile(times), percentile(times, 99), init, alloc
    );
  };
  auto vec = [&] { return copy_input(input); };
  run("list", [&] { return std::list<Item>(input.begin(), input.end()); }, [&](auto& a) { a.sort(less); });
  run("stable", vec, [&](auto& a) { ranges::stable_sort(a, less); });
  auto pass = [](auto const& a, auto& b, auto key, auto counts) {
    for (auto x: a) ++counts[key(x)];
    unsigned offset = 0;
    for (auto& size: counts) {
      auto old = size;
      size     = offset;
      offset  += old;
    }
    for (auto x: a) b[counts[key(x)]++] = x;
  };
  run("bucket", vec, [&](auto& a) {
    pass(a, scratch, [](Item x) { return x.priority; }, std::array<unsigned, 101>{});
    a.swap(scratch);
  });
  run("radix", vec, [&](auto& a) {
    pass(a, scratch, [](Item x) { return x.priority & 15u; }, std::array<unsigned, 16>{});
    pass(scratch, a, [](Item x) { return x.priority >> 4; }, std::array<unsigned, 8>{});
  });
}

struct Flat {
  struct Slot {
    std::string_view key;
    unsigned         id{};
  };

  std::vector<Slot> slots;

  explicit Flat(unsigned n): slots(2 * n) {}

  unsigned intern(std::string_view key, unsigned next) {
    Word hash = 14695981039346656037ull;
    for (char c: key) hash = (hash ^ static_cast<unsigned char>(c)) * 1099511628211ull;
    auto i = hash & (slots.size() - 1);
    while (!slots[i].key.empty() && slots[i].key != key) i = (i + 1) & (slots.size() - 1);
    if (slots[i].key.empty()) slots[i] = {key, next};
    return slots[i].id;
  }
};

void hot(int rounds) {
  constexpr unsigned       keys = 4096, ops = 16384;
  Random                   rng;
  std::vector<std::string> names;
  names.reserve(keys);
  std::map<std::string, unsigned> tree;
  std::map<unsigned, unsigned>    events;
  Flat                            flat(keys);
  std::vector<unsigned>           values(keys), handlers(keys), requests(ops), ids(ops);
  for (unsigned i = 0; i < keys; ++i) {
    names.emplace_back("common.area.value." + std::to_string(i));
    tree.emplace(names.back(), 0);
    check(flat.intern(names.back(), i) == i);
    events.emplace(i, i * 13);
    handlers[i] = i * 13;
  }
  for (unsigned i = 0; i < ops; ++i) {
    requests[i] = static_cast<unsigned>(rng.gen() % keys);
    ids[i]      = flat.intern(names[requests[i]], keys);
  }
  auto run = [&](char const* name, auto operation) {
    Word    checksum = 0;
    Samples times;
    for (int f = 0; f <= rounds; ++f) {
      auto start = Clock::now();
      checksum  += operation(f);
      auto end   = Clock::now();
      if (f) times.push_back(us(start, end));
    }
    std::print("hot {} {:.3f} {:.3f} {:d}\n", name, percentile(times), percentile(times, 99), checksum);
    return checksum;
  };
  auto access = [&](int frame, auto lookup) {
    Word sum = 0;
    for (unsigned i = 0; i < ops; ++i) {
      auto& v = lookup(i);
      if (i % 4 == 0) v += i + static_cast<unsigned>(frame);
      sum += v;
    }
    return sum;
  };
  auto ref = run("string_map", [&](int f) {
    return access(f, [&](unsigned i) -> unsigned& { return tree.at(names[requests[i]]); });
  });
  check(run("intern_flat", [&](int f) {
    return access(f, [&](unsigned i) -> unsigned& { return values[flat.intern(names[requests[i]], keys)]; });
  }) == ref);
  ranges::fill(values, 0);
  check(run("cached_id", [&](int f) {
    return access(f, [&](unsigned i) -> unsigned& { return values[ids[i]]; });
  }) == ref);
  auto dispatch = [&](int f, auto const& table) {
    Word sum = 0;
    for (auto i: requests) sum += table.at((i + static_cast<unsigned>(f)) % keys);
    return sum;
  };
  auto expected = run("event_map", [&](int f) { return dispatch(f, events); });
  check(run("event_flat", [&](int f) { return dispatch(f, handlers); }) == expected);
}

void churn(unsigned n, int rounds) {
  std::vector<Id>   dense(n), sparse(n), removed(n / 4), checkset(n);
  std::vector<Word> dead((n + 63) / 64);
  Random            rng;
  std::vector<Id>   input(n);
  for (Id i = 0; i < n; ++i) input[i] = i;
  ranges::shuffle(input, rng.gen);
  for (int mode = 0; mode < 3; ++mode) {
    Samples times;
    for (int f = 0; f <= rounds; ++f) {
      dense = input;
      for (Id i = 0; i < n; ++i) sparse[input[i]] = i;
      unsigned start = static_cast<unsigned>(f) % 4;
      for (Id k = 0; k < n / 4; ++k) removed[k] = input[4 * k + start];
      auto begin = Clock::now();
      Id   size  = n;
      if (mode == 2) {
        ranges::fill(dead, 0);
        for (auto id: removed) dead[id / 64] |= Word{1} << (id % 64);
        size = 0;
        for (auto id: dense)
          if (!(dead[id / 64] & (Word{1} << (id % 64)))) dense[size++] = id;
      } else
        for (unsigned k = n / 4; k-- > 0;) {
          // Direct removal knows the dense slot. Sparse lookup starts with an object ID.
          Id index     = mode == 0 ? k * 4 + start : sparse[removed[k]];
          dense[index] = dense[--size];
          if (mode == 1) sparse[dense[index]] = index;
        }
      for (auto id: removed) {
        if (mode == 1) sparse[id] = size;
        dense[size++] = id;
      }
      auto end = Clock::now();
      check(size == n);
      ranges::fill(checkset, 0);
      for (Id i = 0; i < n; ++i) {
        check(dense[i] < n && ++checkset[dense[i]] == 1);
        if (mode == 1) check(sparse[dense[i]] == i);
      }
      if (mode == 2) {
        Id j = 0;
        for (Id i = 0; i < n; ++i)
          if (i % 4 != start) check(dense[j++] == input[i]);
      }
      if (f) times.push_back(us(begin, end));
    }
    std::print("churn {:d} {:d} {:.3f} {:.3f}\n", n, mode, percentile(times), percentile(times, 99));
  }
}

constexpr unsigned lanes = 256;

struct alignas(64) Chunk {
  std::array<double, lanes> x{}, y{}, angle{}, turn{}, speed{}, accel{}, vx{}, vy{};
};

static_assert(sizeof(Chunk) == 16384);

struct alignas(64) Slice {
  std::array<Word, lanes / 64> outside{};
  unsigned                     count{};
  std::array<Id, lanes>        ids{};
};

template<class Block>
void step(Block& c, Slice& result, engine::simd::Plan const* plan) {
  if constexpr (std::is_same_v<Block, engine::simd::Polar>) plan->polar(c, {0, 0, 384, 448}, result.outside);
  else {
    result.outside.fill(0);
    for (unsigned i = 0; i < lanes; ++i) {
      c.angle[i] += c.turn[i];
      c.speed[i] += c.accel[i];
      c.vx[i]     = c.speed[i] * std::cos(c.angle[i]);
      c.vy[i]     = c.speed[i] * std::sin(c.angle[i]);
      c.x[i]     += c.vx[i];
      c.y[i]     += c.vy[i];
      if (c.x[i] < 0 || c.y[i] < 0 || c.x[i] > 384 || c.y[i] > 448) result.outside[i / 64] |= Word{1} << (i % 64);
    }
  }
  result.count = 0;
  for (Id j = 0; j < result.outside.size(); ++j) {
    auto bits = result.outside[j];
    while (bits) {
      result.ids[result.count++] = j * 64 + static_cast<Id>(std::countr_zero(bits));
      bits                      &= bits - 1;
    }
  }
}

template<class Block>
struct State {
  std::vector<Block> chunks;
  std::vector<Slice> slices;
  std::vector<Id>    commands;

  explicit State(unsigned n): chunks(n / lanes), slices(n / lanes) { commands.reserve(n); }

  // Each chunk owns a command slice. Only this merge publishes in work_order.
  void merge() {
    commands.clear();
    for (Id j = 0; j < slices.size(); ++j) {
      auto const& s = slices[j];
      for (unsigned k = 0; k < s.count; ++k) commands.push_back(j * lanes + s.ids[k]);
    }
  }
};

template<class Block>
void motion(engine::jobs::JobSystem& jobs, unsigned n, int rounds, engine::simd::Plan const* plan) {
  Random       rng;
  State<Block> serial(n), pool(n);
  auto         init = serial.chunks;
  for (auto& c: init)
    for (unsigned i = 0; i < lanes; ++i) {
      c.x[i]     = 384 * rng.unit();
      c.y[i]     = 448 * rng.unit();
      auto angle = 6.283185307179586 * rng.unit();
      if constexpr (std::is_same_v<Block, Chunk>) c.angle[i] = angle;
      else c.degrees[i] = angle * 180. / std::numbers::pi;
      c.turn[i]  = .1 * rng.unit() - .05;
      c.speed[i] = 1 + 4 * rng.unit();
      c.accel[i] = .01 * rng.unit();
      if constexpr (std::is_same_v<Block, engine::simd::Polar>) {
        c.turn[i] *= 180. / std::numbers::pi;
        c.limit[i] = 100.;
      }
    }
  auto run = [&](State<Block>& state, bool parallel) {
    auto begin   = Clock::now();
    auto process = [&](std::size_t i) { step(state.chunks[i], state.slices[i], plan); };
    if (parallel) jobs.parallel_for(state.chunks.size(), 1, process);
    else
      for (std::size_t i = 0; i < state.chunks.size(); ++i) process(i);
    state.merge();
    return us(begin, Clock::now());
  };
  Samples solo, team;
  auto    before = jobs.telemetry().compute_completed;
  for (int f = 0; f < rounds + 10; ++f) {
    if (f % 32 == 0) {
      serial.chunks = init;
      pool.chunks   = init;
    }
    double a, b;
    if (f % 2) {
      a = run(serial, false);
      b = run(pool, true);
    } else {
      b = run(pool, true);
      a = run(serial, false);
    }
    check(ranges::equal(std::as_bytes(std::span{serial.chunks}), std::as_bytes(std::span{pool.chunks})));
    check(serial.commands == pool.commands);
    std::size_t k = 0;
    for (unsigned j = 0; j < init.size(); ++j) {
      check(serial.slices[j].outside == pool.slices[j].outside);
      auto const& c = serial.chunks[j];
      for (unsigned i = 0; i < lanes; ++i)
        if (c.x[i] < 0 || c.y[i] < 0 || c.x[i] > 384 || c.y[i] > 448)
          check(k < serial.commands.size() && serial.commands[k++] == j * lanes + i);
    }
    check(k == serial.commands.size());
    if (f >= 10) {
      solo.push_back(a);
      team.push_back(b);
    }
  }
  std::print(
    "motion {:d} {:.3f} {:.3f} {:.3f} {:.3f} {:d}\n",
    n,
    percentile(solo),
    percentile(solo, 99),
    percentile(team),
    percentile(team, 99),
    jobs.telemetry().compute_completed - before
  );
}
}  // namespace

// Test executable only. Count ordinary allocations on the sorting thread.
// Calling a C++ allocator here would re-enter the replacement operator new.
// The matching C allocation and both forms of delete are checked by check-policy.ps1.
[[gnu::noipa]] void* operator new(std::size_t n) {
  allocations = allocations + 1;
  if (auto* p = std::malloc(n ? n : 1)) return p;
  std::terminate();
}

[[gnu::noipa]] void operator delete(void* p) noexcept { std::free(p); }

[[gnu::noipa]] void operator delete(void* p, std::size_t) noexcept { std::free(p); }

auto main(int argc, char** argv) -> int {
  auto const                              arguments = engine::platform::normalize_arguments(argc, argv);
  std::span<std::string_view const> const options{arguments};
  if (options.size() == 2 && options[1].starts_with("--preview-backend=")) {
    using namespace engine;
    auto const            name = options[1].substr(std::string_view{"--preview-backend="}.size());
    presentation::Output  owner;
    runtime::GraphicsHost display{{}};
    display.bind(owner);
    display.request.name   = name;
    display.request.strict = display.request.offscreen = true;
    display.device.prefer_warp                         = name.starts_with("d3d");
    display.device.prewarm                             = false;
    display.present.filter                             = graphics::present_filter::compat_bilinear;
    check(display.open(nullptr, {640, 480}, {640, 480}));
    display.reset_state(math::identity());
    auto& snapshot = display.preview;
    snapshot.begin(1, 2);
    display.pass().clear = {
      {0, 0, 0, 1},
      true
    };
    // 100 by 100 non-overlapping four-pixel quads in a logical 640 by 480 canvas.
    constexpr auto count = 10'000u;
    for (auto i = 0u; i < count; ++i) {
      auto const x = static_cast<float>(i % 100) * 6, y = static_cast<float>(i / 100) * 4;
      auto const vertices = std::array{
        session::TransformedVertex{        {x, y, 0, 1}, 0xffffffff, {0, 0}},
        session::TransformedVertex{    {x + 4, y, 0, 1}, 0xffffffff, {1, 0}},
        session::TransformedVertex{    {x, y + 4, 0, 1}, 0xffffffff, {0, 1}},
        session::TransformedVertex{{x + 4, y + 4, 0, 1}, 0xffffffff, {1, 1}}
      };
      ecs::MotionSnapshot const pose{
        .key = {.epoch = 2, .object = {i, 1}},
          .from = {         x,                y},
          .to = {     x + 6,            y + 3}
      };
      snapshot.pending = std::span{&pose, 1};
      display.submit_vertices({session::Primitive::triangle_strip, 2, vertices.data(), {}, 0, true, false}, {});
    }
    snapshot.pending = {};
    check(display.finish(true) && snapshot.valid && snapshot.tracks.size() == count);
    auto drain = [&] { check(owner.visit([](auto& gpu) { return static_cast<bool>(gpu.wait_idle()); })); };
    drain();
    auto submit = [&] { return display.try_present_extra(1, 2, .5, chrono::seconds{5}, {}); };
    // Two rotations of the largest timer ring before measuring application allocations.
    for (auto i = 0; i < 12; ++i) {
      check(submit());
      drain();
    }
    Word                    total{};
    std::array<double, 100> samples{};
    for (auto& sample: samples) {
      auto const before = allocations;
      auto const start  = Clock::now();
      auto const ok     = submit();
      sample            = chrono::duration<double, std::micro>(Clock::now() - start).count();
      total            += allocations - before;
      check(ok);
      drain();
    }
    ranges::sort(samples);
    std::println(
      "extra backend={} quads={} samples={} allocations={} cpu_us p50={} p95={} p99={} gpu_p99_ns={} frames={}",
      name,
      count,
      samples.size(),
      total,
      samples[49],
      samples[94],
      samples[98],
      snapshot.gpu.p99.count(),
      display.frames
    );
    check(total == 0 && display.frames == 1);
    // Replay the same workload in adjacent Extra/Base pairs without an intervening drain.
    // Report the actual next submission duration, including any driver-side back pressure.
    auto base           = snapshot.scene;
    base.samples        = nullptr;
    base.tag            = {};
    auto       admitted = 0uz;
    auto const adapter  = owner.visit([](auto& gpu) { return gpu.telemetry().adapter_name; });
    for (auto& sample: samples) {
      if (submit()) ++admitted;
      auto const start = Clock::now();
      check(owner.visit([&](auto& gpu) { return static_cast<bool>(gpu.submit(base)); }));
      sample = chrono::duration<double, std::micro>(Clock::now() - start).count();
    }
    drain();
    ranges::sort(samples);
    std::println(
      "paired backend={} adapter={} extra={} pairs={} next_submit_us p50={} p99={} max={}",
      name,
      adapter,
      admitted,
      samples.size(),
      samples[49],
      samples[98],
      samples.back()
    );
    return 0;
  }
  if (options.size() == 2 && options[1] == "--preview") {
    engine::session::DrawSnapshot snapshot;
    constexpr auto                count = 10'000uz;
    snapshot.begin(1, 2);
    snapshot.original.resize(count);
    for (auto i = 0uz; i < count; ++i) {
      snapshot.original[i].mode = engine::graphics::sprite_mode::transformed_quad;
      snapshot.mark(
        i,
        {
          .key = {.epoch = 2},
            .from = {0, 0},
            .to = {6, 3}
      }
      );
    }
    snapshot.projected = snapshot.original;
    check(snapshot.project(0.));
    // A thousand samples gives ten observations in the upper percentile.
    std::array<double, 1000> samples{};
    auto const               before = allocations;
    for (auto& sample: samples) {
      auto start = Clock::now();
      check(snapshot.project(.5));
      sample = chrono::duration<double, std::micro>(Clock::now() - start).count();
      check(snapshot.projected.back().x == 3);
    }
    auto const used = allocations - before;
    ranges::sort(samples);
    std::println(
      "preview quads={} samples={} allocations={} us p50={} p95={} p99={}",
      count,
      samples.size(),
      used,
      samples[499],
      samples[949],
      samples[989]
    );
    check(!used);
    return 0;
  }
  bool bench      = options.size() == 2 && options[1] == "--bench";
  bool refine     = options.size() == 3 && options[2] == "--refine";
  bool vector_run = (options.size() == 2 || refine) && options[1].starts_with("--simd=");
  check(options.size() == 1 || bench || vector_run);
  engine::simd::Plan plan;
  if (vector_run) check(plan.select(options[1].substr(7)));
  auto selected = vector_run ? &plan : nullptr;
  bench        |= vector_run;
  int  rounds   = bench ? 101 : 2;
  auto policy   = engine::jobs::apply_performance_qos();
  for (int w: {384, 640}) {
    if (refine) break;
    int h = w == 384 ? 448 : 480;
    for (int kind = 0; kind < 4; ++kind)
      for (unsigned n: {512u, 2048u, 4096u, 8192u, 16384u}) {
        spatial<Grid>("grid", w, h, kind, n, rounds, selected);
        spatial<Quad>("quad", w, h, kind, n, rounds, selected);
        if (!vector_run) spatial<Sweep>("sap", w, h, kind, n, rounds, selected);
      }
  }
  if (!vector_run) {
    narrow(rounds);
    for (unsigned n: {1000u, 4000u, 16000u}) {
      sorting(n, rounds);
      churn(n, rounds);
    }
    hot(rounds);
  }
  engine::jobs::JobSystem jobs;
  check(static_cast<bool>(jobs.start()));
  auto t = jobs.telemetry();
  std::print(
    "cpu {:d} {:d} {:d} {:d} {:d} {:d} {:d} {:d}\n",
    t.logical_cores,
    t.performance_cores,
    t.efficiency_classes,
    t.compute_workers,
    t.qos_applied,
    t.pcore_bias_applied,
    policy.qos_applied,
    policy.pcore_bias_applied
  );
  for (int trial = 0; trial < (bench ? 3 : 1); ++trial) {
    if (refine) {
      // Fill the gaps between the original 4K, 8K and 16K samples.
      for (unsigned n = 4352; n < 16384; n += 256)
        if (n != 8192) motion<engine::simd::Polar>(jobs, n, 501, selected);
      continue;
    }
    for (unsigned n = 512; n <= 32768; n += n < 4096 ? 256 : n) {
      if (vector_run) motion<engine::simd::Polar>(jobs, n, 501, selected);
      else motion<Chunk>(jobs, n, bench ? 501 : 2, nullptr);
    }
  }
  jobs.stop();
  std::println("verified");
}
