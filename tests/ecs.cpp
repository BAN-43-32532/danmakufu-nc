#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <coroutine>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <expected>
#include <list>
#include <memory>
#include <numbers>
#include <random>
#include <source_location>
#include <span>
#include <StgIntersection.hpp>
#include <string_view>
#include <vector>

// Import the batch module after all Woo headers.
#include <gstd/BatchContext.hpp>

namespace {
using namespace engine::ecs;
using Clock   = std::chrono::steady_clock;
using Target  = StgIntersectionCheckList::Target;
using Targets = std::vector<Target>;

void check(bool ok, std::source_location loc = std::source_location::current()) {
  if (!ok) {
    std::fprintf(stderr, "ecs failed at %u\n", loc.line());
    std::exit(1);
  }
}

void storage() {
  Registry table;
  auto     a = table.assign(500, Kind::polar, 99);
  auto     b = table.assign(500, Kind::fade, 101);
  check(table.resolve(a)->location == 101 && a.generation == b.generation);
  check(table.erase(a) && !table.erase(b));
  auto c = table.assign(500, Kind::delay, 0);
  check(!table.resolve(a) && table.resolve(c)->kind() == Kind::delay);
  SparseSet<std::vector<int>> sparse;
  for (Id i: {90u, 0u, 45001u, 16u}) sparse.get(i).push_back(static_cast<int>(i));
  sparse.erase(0);
  sparse.erase(90);
  check(!sparse.find(0) && !sparse.find(90) && sparse.find(16)->front() == 16 && sparse.get(45001).front() == 45001);
  check(sparse.get(0).empty());
  StableOrder       sort;
  std::array<Id, 6> key{100, 0, 40, 100, 40, 0}, rank{4, 0, 2, 5, 3, 1};
  check(std::ranges::equal(sort.scatter(key, 101), rank));
  check(sort.scatter(key, 100).empty());
  MotionCost price{1000., 1., 10.};
  check(!price.profitable(1, 0, 4096) && !price.profitable(4, 1024, 0));
  check(price.profitable(4, 0, 1024) && price.profitable(4, 4096, 0));
  Grid grid;
  check(!grid.configure(32., {}, 100));
  check(!grid.configure(0., {0, 0, 1920, 1080}, 100));
  check(!grid.configure(1., {0, 0, 1.e200, 1.e200}, 100));
  check(grid.configure(32., {0, 0, 1920, 1080}, 2040) && grid.cell_count() == 60 * 34);
  grid.reset();
  check(grid.append({1890, 100, 1900, 200}, 20));
  check(grid.query({1800, 100, 1810, 200}).empty());
  check(grid.query({1890, 150, 1900, 151}).size() == 1);
  check(!grid.append({0, 0, 1920, 1080}, 20));
  check(grid.configure(21., {-500, -500, 1600, 1600}, 10000) && grid.cell_count() == 10000);
  grid.reset();
  std::mt19937     rng(567);
  std::vector<Box> boxes;
  auto             next = [&] {
    double x = int(rng() % 2000) - 500, y = int(rng() % 2000) - 500;
    return Box{x, y, x + double(rng() % 75), y + double(rng() % 90)};
  };
  for (int i = 0; i < 2000; ++i) {
    boxes.push_back(next());
    check(grid.append(boxes.back(), 100000));
  }
  for (int i = 0; i < 500; ++i) {
    auto            q = next();
    std::vector<Id> ids;
    for (Id j = 0; j < boxes.size(); ++j) {
      auto r = boxes[j];
      if (q.left <= r.right && r.left <= q.right && q.top <= r.bottom && r.top <= q.bottom) ids.push_back(j);
    }
    check(std::ranges::equal(grid.query(q), ids));
  }
  grid.reset();
  check(grid.query({}).empty());
}

struct Ball: StgIntersectionTarget_Circle {
  int id{};

  explicit Ball(int index): id(index) {}

  RECT GetIntersectionSapceRect() override {
    auto& c = GetCircle();
    auto  r = c.GetR();
    return {LONG(c.GetX() - r), LONG(c.GetY() - r), LONG(c.GetX() + r), LONG(c.GetY() + r)};
  }

  void place(double x, double y, double r) {
    DxCircle c(x, y, r);
    SetCircle(c);
    SetMortonNumber(-1);
  }
};

struct Beam: StgIntersectionTarget_Line {};

struct Observer: StgIntersectionObject {
  std::vector<int> seen;
  Ball*            change{};

  void Intersect(Target, Target other) override {
    seen.push_back(static_cast<Ball*>(other.GetPointer())->id);
    if (change) {
      change->place(10, 10, 1);
      change = nullptr;
    }
  }
};

using Strategy = StgIntersectionCheckList::Strategy;

void callbacks(Strategy mode) {
  Targets a, b;
  auto*   q = new Ball(-1);
  q->place(10, 10, 2);
  a.emplace_back(q);
  ref_count_ptr<Observer>::unsync observer = new Observer();
  q->SetObject(ref_count_weak_ptr<Observer>::unsync(observer));
  for (int i = 0; i < 300; ++i) {
    auto* ball = new Ball(i);
    ball->place(i % 2 ? 90 : 10, 10, 1);
    if (i == 1) observer->change = ball;
    b.emplace_back(ball);
  }
  StgIntersectionCheckList checks;
  checks.Configure(-100, -100, 100, 100);
  checks.Add(a, b);
  checks.Run(mode);
  check(observer->seen.size() == 151 && observer->seen[1] == 1 && observer->seen.back() == 298);
  observer->seen.clear();
  auto*       line = new Beam();
  DxWidthLine segment(0, 10, 20, 10, 1);
  line->SetLine(segment);
  line->SetObject(ref_count_weak_ptr<Observer>::unsync(observer));
  a.clear();
  a.emplace_back(line);
  checks.Add(a, b, true);
  checks.Run(mode);
  check(observer->seen.size() == 151 && observer->seen.front() == 0 && observer->seen.back() == 298);
}

struct Body {
  double x, y, speed, angle;
};

struct Time {
  double movement, collision, sort, total;
};

// Independent 248a50a pair enumeration. Keep the two reusable reference arrays
// and clear each consumed pair before delivering its callbacks.
struct ComparisonSpace: StgIntersectionSpace {
  Targets     left, right;
  std::size_t count{};

  void pair(Target& a, Target& b) {
    if (count == left.size()) {
      left.push_back(a);
      right.push_back(b);
    } else {
      left[count]  = a;
      right[count] = b;
    }
    ++count;
  }

  void walk(int cell) {
    auto& a  = listCell_[cell][0];
    auto& b  = listCell_[cell][1];
    auto& pa = ancestors_[0];
    auto& pb = ancestors_[1];
    if (!b.empty()) {
      for (auto& x: a)
        for (auto& y: b) pair(x, y);
      for (auto& x: pa)
        for (auto& y: b) pair(x, y);
    }
    if (!a.empty()) {
      for (auto& y: pb)
        for (auto& x: a) pair(x, y);
    }
    int first = cell * 4 + 1;
    if (first >= countCell_) return;
    auto na = pa.size(), nb = pb.size();
    for (auto& v: a) pa.push_back(v);
    for (auto& v: b) pb.push_back(v);
    for (int k = first; k < first + 4; ++k) walk(k);
    pa.resize(na);
    pb.resize(nb);
  }

  void original() {
    count = 0;
    walk(0);
    for (std::size_t i = 0; i < count; ++i) {
      Target a = left[i], b = right[i];
      left[i]  = NULL;
      right[i] = NULL;
      if (!StgIntersectionManager::IsIntersected(a, b)) continue;
      auto x = a->GetObject(), y = b->GetObject();
      if (x != NULL) {
        x->Intersect(a, b);
        x->SetIntersected();
        if (y != NULL) x->AddIntersectedId(y->GetDxScriptObjectID());
      }
      if (y != NULL) {
        y->Intersect(b, a);
        y->SetIntersected();
        if (x != NULL) y->AddIntersectedId(x->GetDxScriptObjectID());
      }
    }
  }
};

struct Scene {
  Motion                          moves;
  int                             dispatches{};
  StableOrder                     order;
  ComparisonSpace                 space;
  Targets                         shots, probes;
  ref_count_ptr<Observer>::unsync observer = new Observer();
  std::vector<Body>               state;
  std::vector<Id>                 priorities, draw;
  std::vector<std::list<Id>>      buckets{101};

  explicit Scene(Id n): state(n), priorities(n), draw(n) {
    check(space.Initialize(4, -100, -100, 740, 740));
    std::mt19937 rng(737);
    for (Id i = 0; i < n; ++i) {
      state[i]      = {32. + double(rng() % 320), 32. + double(rng() % 384), .025, double(rng() % 360)};
      priorities[i] = static_cast<Id>(rng() % 101);
      shots.emplace_back(new Ball(int(i)));
    }
    for (int i = 0; i < 17; ++i) {
      auto* b = new Ball(-1);
      b->place(32 + 20 * i, 224, 18);
      b->SetObject(ref_count_weak_ptr<Observer>::unsync(observer));
      probes.emplace_back(b);
    }
  }

  auto step(engine::simd::Plan const& plan, engine::jobs::JobSystem& jobs, bool old) -> Time {
    auto t0 = Clock::now();
    if (old) {
      for (Id i = 0; i < state.size(); ++i) {
        auto& b = state[i];
        if (i % 2) {
          b.angle += .125;
          auto d   = engine::simd::reference(b.angle * std::numbers::pi / 180.);
          b.x     += d.cosine * b.speed;
          b.y     += d.sine * b.speed;
        } else {
          b.x += b.speed;
          b.y += .01;
        }
      }
    } else {
      for (Id i = 0; i < state.size(); ++i) {
        auto& b = state[i];
        moves.append(
          i,
          i % 2 ? Kind::polar : Kind::linear,
          {b.x, b.y, b.speed, i % 2 ? b.angle : .01, 0., i % 2 ? .125 : 0., 2., 2.}
        );
      }
      auto parallel = moves.run(plan, {0., 0., 384., 448.}, &jobs);
      if (parallel) ++dispatches;
      for (auto h: moves.order()) {
        auto  r = moves.result(*moves.slot(h));
        auto& b = state[h.id];
        b.x     = r.x;
        b.y     = r.y;
        if (h.id % 2) b.angle = r.b;
        check(!r.outside);
      }
      moves.clear();
    }
    auto t1 = Clock::now();
    observer->seen.clear();
    for (auto& q: probes) space.RegistTargetA(q);
    for (Id i = 0; i < shots.size(); ++i) {
      auto& b = state[i];
      static_cast<Ball*>(shots[i].GetPointer())->place(b.x, b.y, 3.);
      space.RegistTargetB(shots[i]);
    }
    if (old) space.original();
    else space.CreateIntersectionCheckList()->Run();
    space.ClearTarget();
    auto t2 = Clock::now();
    if (old) {
      for (Id i = 0; i < priorities.size(); ++i) buckets[priorities[i]].push_back(i);
      auto it = draw.begin();
      for (auto& b: buckets) {
        it = std::copy(b.begin(), b.end(), it);
        b.clear();
      }
    } else {
      auto ranks = order.scatter(priorities, 101);
      for (Id i = 0; i < ranks.size(); ++i) draw[ranks[i]] = i;
    }
    auto t3 = Clock::now();
    auto ms = [](auto a, auto b) { return std::chrono::duration<double, std::milli>(b - a).count(); };
    return {ms(t0, t1), ms(t1, t2), ms(t2, t3), ms(t0, t3)};
  }
};

void density(Id n, engine::jobs::JobSystem& jobs, int rounds) {
  std::vector<std::unique_ptr<Scene>> scenes;
  std::vector<engine::simd::Plan>     plans;
  std::vector<std::string_view>       labels;
  for (auto name: {"old", "scalar", "sse2", "avx2"}) {
    engine::simd::Plan plan;
    if (!plan.select(std::string_view(name) == "old" ? "scalar" : name)) continue;
    scenes.push_back(std::make_unique<Scene>(n));
    plans.push_back(plan);
    labels.push_back(name);
  }
  std::vector<std::vector<Time>> stats(plans.size());
  for (int f = 0; f < rounds + 4; ++f) {
    for (std::size_t k = 0; k < plans.size(); ++k) {
      auto              j = (k + static_cast<unsigned>(f)) % plans.size();
      woo::BatchContext ctx(plans[j], jobs);
      auto              t = scenes[j]->step(plans[j], jobs, j == 0);
      if (f >= 4) stats[j].push_back(t);
    }
    for (std::size_t j = 1; j < plans.size(); ++j) {
      auto& a = *scenes[0];
      auto& b = *scenes[j];
      check(!std::memcmp(a.state.data(), b.state.data(), n * sizeof(Body)));
      check(a.observer->seen == b.observer->seen && !a.observer->seen.empty());
      check(a.draw == b.draw);
    }
  }
  for (std::size_t i = 0; i < stats.size(); ++i) {
    auto& s = stats[i];
    std::sort(s.begin(), s.end(), [](auto a, auto b) { return a.total < b.total; });
    auto t = s[s.size() / 2];
    std::printf(
      "density %u %s %.6f %.6f %.6f %.6f %.6f\n",
      n,
      labels[i].data(),
      t.movement,
      t.collision,
      t.sort,
      t.total,
      s[(s.size() * 95 - 1) / 100].total
    );
    std::printf("parallel %u %s %d\n", n, labels[i].data(), scenes[i]->dispatches);
  }
}

void schedule(engine::jobs::JobSystem& jobs) {
  Motion             m;
  engine::simd::Plan plan;
  auto const         workers = jobs.compute_workers();
  for (Id i = 0; i < (workers + 1) * engine::simd::capacity; ++i)
    m.append(i, Kind::linear, {0., 0., 1., 2., 0., 0., 3., 3.});
  MotionCost free_dispatch{0., 1., 1.}, expensive{1.e12, 1., 1.};
  check(m.run(plan, {}, &jobs, &free_dispatch) == (workers >= 2));
  check(!m.run(plan, {}, &jobs, &expensive));
  for (auto h: m.order()) check(m.result(*m.slot(h)).x == 2.);
}

void queries(engine::jobs::JobSystem& jobs, bool bench) {
  engine::simd::Plan plan;
  check(plan.select("auto"));
  woo::BatchContext ctx(plan, jobs);
  Scene             scene(4096);
  for (std::size_t i = 0; i < scene.shots.size(); ++i) {
    auto& b = scene.state[i];
    static_cast<Ball*>(scene.shots[i].GetPointer())->place(b.x, b.y, 3.);
  }
  StgIntersectionCheckList list;
  list.Configure(0, 0, 384, 448);
  for (unsigned rows: {1u, 2u, 8u, 16u, 32u, 64u, 128u}) {
    Targets a;
    for (unsigned i = 0; i < rows; ++i) a.push_back(scene.probes[i % scene.probes.size()]);
    std::vector<int>                   expected;
    std::array<std::vector<double>, 3> times;
    constexpr Strategy                 routes[]{Strategy::direct, Strategy::indexed, Strategy::automatic};
    for (int r = 0; r < (bench ? 33 : 2); ++r)
      for (unsigned j = 0; j < 3; ++j) {
        auto i = (j + static_cast<unsigned>(r)) % 3;
        list.Add(a, scene.shots);
        scene.observer->seen.clear();
        auto t = Clock::now();
        list.Run(routes[i]);
        if (r) times[i].push_back(std::chrono::duration<double, std::micro>(Clock::now() - t).count());
        if (!r && !j) expected = scene.observer->seen;
        check(!expected.empty() && expected == scene.observer->seen);
      }
    std::printf("query %u", rows);
    for (auto& v: times) {
      std::sort(v.begin(), v.end());
      std::printf(" %.3f", v[v.size() / 2]);
    }
    std::puts("");
  }
}
}  // namespace

int main(int argc, char** argv) {
  storage();
  engine::jobs::JobSystem jobs;
  check(bool(jobs.start()));
  {
    woo::BatchContext ctx({}, jobs);
    callbacks(Strategy::direct);
    callbacks(Strategy::indexed);
  }
  schedule(jobs);
  queries(jobs, argc > 1);
  for (Id n: {4096u, 16384u}) density(n, jobs, argc > 1 && std::string_view(argv[1]) == "--bench" ? 201 : 2);
}
