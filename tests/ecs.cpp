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
#include <StgSystem.hpp>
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
  Motion                           moves;
  int                              dispatches{};
  std::vector<Handle>              handles;
  std::array<std::vector<Id>, 101> bins;
  ComparisonSpace                  space;
  Targets                          shots, probes;
  ref_count_ptr<Observer>::unsync  observer = new Observer();
  std::vector<Body>                state;
  std::vector<Id>                  priorities, draw;
  std::vector<std::list<Id>>       buckets{101};

  explicit Scene(Id n): state(n), priorities(n), draw(n) {
    check(space.Initialize(4, -100, -100, 740, 740));
    std::mt19937 rng(737);
    for (Id i = 0; i < n; ++i) {
      state[i]      = {32. + double(rng() % 320), 32. + double(rng() % 384), .025, double(rng() % 360)};
      priorities[i] = static_cast<Id>(rng() % 101);
      auto& b       = state[i];
      handles.push_back(moves.append(
        i, i % 2 ? Kind::polar : Kind::linear, {b.x, b.y, b.speed, i % 2 ? b.angle : .01, 0., i % 2 ? .125 : 0., 2., 2.}
      ));
      shots.emplace_back(new Ball(int(i)));
    }
    for (int i = 0; i < 17; ++i) {
      auto* b = new Ball(-1);
      b->place(32 + 20 * i, 224, 18);
      b->SetObject(ref_count_weak_ptr<Observer>::unsync(observer));
      probes.emplace_back(b);
    }
  }

  auto step(engine::simd::Plan const& plan, engine::jobs::JobSystem& jobs, bool old, bool ordered) -> Time {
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
      if (ordered)
        for (auto h: handles) check(moves.select(h, h.id));
      auto parallel =
        ordered ? moves.run_selected(plan, {0., 0., 384., 448.}, &jobs) : moves.run(plan, {0., 0., 384., 448.}, &jobs);
      if (parallel) ++dispatches;
      check(moves.exceptions().empty());
    }
    auto t1 = Clock::now();
    observer->seen.clear();
    for (auto& q: probes) space.RegistTargetA(q);
    for (Id i = 0; i < shots.size(); ++i) {
      if (old) static_cast<Ball*>(shots[i].GetPointer())->place(state[i].x, state[i].y, 3.);
      else {
        auto b = moves.result(*moves.slot(handles[i]));
        static_cast<Ball*>(shots[i].GetPointer())->place(b.x, b.y, 3.);
      }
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
      for (Id i = 0; i < priorities.size(); ++i) bins[priorities[i]].push_back(i);
      auto it = draw.begin();
      for (auto& bucket: bins) {
        it = std::copy(bucket.begin(), bucket.end(), it);
        bucket.clear();
      }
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
  for (auto name: {"old", "scalar", "sse2", "avx2", "ordered"}) {
    engine::simd::Plan plan;
    if (!plan.select(std::string_view(name) == "old" ? "scalar" : std::string_view(name) == "ordered" ? "avx2" : name))
      continue;
    scenes.push_back(std::make_unique<Scene>(n));
    plans.push_back(plan);
    labels.push_back(name);
  }
  std::vector<std::vector<Time>> stats(plans.size());
  for (int f = 0; f < rounds + 4; ++f) {
    for (std::size_t k = 0; k < plans.size(); ++k) {
      auto              j = (k + static_cast<unsigned>(f)) % plans.size();
      woo::BatchContext ctx(plans[j], jobs);
      auto              t = scenes[j]->step(plans[j], jobs, j == 0, labels[j] == "ordered");
      if (f >= 4) stats[j].push_back(t);
    }
    for (std::size_t j = 1; j < plans.size(); ++j) {
      auto& a = *scenes[0];
      auto& b = *scenes[j];
      for (Id k = 0; k < n; ++k) {
        auto r = b.moves.result(*b.moves.slot(b.handles[k]));
        Body actual{r.x, r.y, r.a, k % 2 ? r.b : b.state[k].angle};
        check(!std::memcmp(&a.state[k], &actual, sizeof(Body)));
      }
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
    std::sort(s.begin(), s.end(), [](auto a, auto b) { return a.movement < b.movement; });
    std::printf(
      "motion %u %s %.6f %.6f\n", n, labels[i].data(), s[s.size() / 2].movement, s[(s.size() * 95 - 1) / 100].movement
    );
  }
}

void resident() {
  for (auto name: {"scalar", "sse2", "sse41", "avx2", "avx512"}) {
    engine::simd::Plan plan;
    if (!plan.select(name)) continue;
    Motion              m;
    std::vector<Handle> h;
    for (Id i = 0; i < 517; ++i) h.push_back(m.append(i, Kind::linear, {double(i), 0., 1., 0., 1., 0., 10., 1.}));
    check(m.erase(h[1]) && !m.erase(h[1]) && m.slot(h.back())->location == 1);
    auto polar = m.append(1, Kind::polar, {0., 0., 2., 90., 0., 0., 10., 0.});
    check(!m.slot(h[1]) && m.slot(polar));
    check(m.select(h[0], 9) && !m.select(h[0], 10));
    check(m.select(polar, 4) && m.select(h.back(), 3));
    check(!m.run_selected(plan, {-1., -1., 1., 1.}, nullptr));
    auto events = m.exceptions();
    check(events.size() == 3 && events[0].handle.id == 516 && events[1].handle.id == 1 && events[2].handle.id == 0);
    check(m.result(*m.slot(h[2])).x == 2. && m.result(*m.slot(h.back())).x == 518.);
    check(!m.selected() && m.size() == 517);
    check(m.select(h[0], 1, {true, true}) && m.select(h[2], 0, {false, false}));
    check(!m.run_selected(plan, {-100., -100., 100., 100.}, nullptr));
    check(m.exceptions().size() == 1 && m.exceptions().front().notified);
    check(m.result(*m.slot(h[0])).x == 2. && m.result(*m.slot(h[2])).x == 4.);
    auto replacement = m.append(1, Kind::linear, {1., 0., 0., 0., 0., 0., 0., 0.});
    check(!m.slot(polar) && m.slot(replacement) && m.size() == 517);
    for (auto i: {516u, 0u, 258u, 256u, 255u}) check(m.erase(h[i]));
    check(m.size() == 512 && m.slot(replacement));
    Motion coast;
    auto   u = coast.append(7, Kind::linear, {0., 0., 1., 0., 0., 0., 10., 1.});
    auto   v = coast.append(8, Kind::linear, {5., 0., 1., 0., 0., 0., 10., 1.});
    check(!coast.run(plan, {}, nullptr));
    coast.field(*coast.slot(u), Field::accel) = 2.;
    check(coast.select(u, 0) && coast.select(v, 1, {true, false}));
    check(!coast.run_selected(plan, {}, nullptr));
    check(coast.result(*coast.slot(u)).x == 4. && coast.result(*coast.slot(v)).x == 6.);
    check(coast.erase(v) && !coast.run(plan, {}, nullptr));
    check(coast.result(*coast.slot(u)).x == 9.);
    Motion seq;
    auto   a = seq.append(5, Kind::linear, {0., 0., 1., 0., 0., 0., 0., 0.});
    auto   b = seq.append(6, Kind::linear, {0., 0., 1., 0., 0., 0., 0., 0.});
    for (int frame = 0; frame < 2; ++frame) {
      check(seq.select(b, 2) && seq.select(a, 4) && seq.selected() == 2);
      check(!seq.run_selected(plan, {}, nullptr));
      check(seq.exceptions().size() == 2 && seq.exceptions()[0].handle == b);
    }
    check(seq.select(b, 2) && !seq.run_selected(plan, {}, nullptr));
    check(seq.result(*seq.slot(b)).x == 3. && seq.result(*seq.slot(a)).x == 2.);
    check(seq.select(b, 2) && seq.select(a, 4) && !seq.run_selected(plan, {}, nullptr));
    check(seq.select(b, 2) && seq.select(a, 4, {true, true}) && !seq.run_selected(plan, {}, nullptr));
    check(seq.result(*seq.slot(b)).x == 5. && seq.result(*seq.slot(a)).x == 3.);
  }
}

void directions() {
  // Compare a stable dense layout against independent per-slot evolution.
  for (auto name: {"scalar", "sse2", "sse41", "avx2", "avx512"}) {
    engine::simd::Plan plan;
    if (!plan.select(name)) continue;
    Motion              pool;
    std::vector<Handle> h;
    std::vector<Lane>   ref;
    for (Id i = 0; i < 2 * engine::simd::capacity + 1; ++i) {
      Lane v{0., 0., double(i % 9), i % 3 ? -0. : 10., 0., i % 2 ? 0. : .125, 12., 0.};
      ref.push_back(v);
      h.push_back(pool.append(i, Kind::polar, v));
    }
    auto equal = [](double a, double b) { return !std::memcmp(&a, &b, sizeof(a)); };
    for (unsigned frame = 0; frame < 36; ++frame) {
      if (frame == 6) pool.field(*pool.slot(h[1]), Field::angle) = ref[1].b = 20.;
      if (frame == 12) pool.field(*pool.slot(h[2]), Field::turn) = ref[2].d = -1.;
      if (frame == 24) check(pool.erase(h[3]));
      if (frame == 30) pool.field(*pool.slot(h[4]), Field::accel) = ref[4].c = .25;
      for (auto key: h) {
        if (!pool.slot(key) || (frame == 19 && key.id == 5)) continue;
        bool const frozen = frame == 18 && key.id == 6;
        check(pool.select(key, key.id, {frozen, false}));
        if (frozen) continue;
        auto& v = ref[key.id];
        v.a    += v.c;
        if (v.d != 0.) v.b += v.d;
        auto w = engine::simd::reference(v.b * std::numbers::pi / 180.);
        v.x   += v.a * w.cosine;
        v.y   += v.a * w.sine;
      }
      check(!pool.run_selected(plan, {-12., -12., 12., 12.}, nullptr));
      for (auto key: h) {
        auto const* s = pool.slot(key);
        if (!s) continue;
        auto const& v = ref[key.id];
        auto        a = pool.result(*s);
        check(equal(a.x, v.x) && equal(a.y, v.y) && equal(a.a, v.a) && equal(a.b, v.b));
        if (frame != 19 || key.id != 5) check(a.outside == (std::abs(v.x) > 12. || std::abs(v.y) > 12.));
      }
    }
  }
}

void laser_motion(engine::world::Beam form) {
  using enum engine::world::Beam;
  StgStageScriptObjectManager world(nullptr);
  world.SetMaxObject(1);
  ShotView beam(world,world.insert_shot(0,false,.5,form));
  beam.SetAutoDelete(false);
  beam.SetX(4.);
  beam.SetY(7.);
  beam.SetDelay(2);
  beam.motion()->SetSpeed(1.);
  beam.motion()->SetDirectionAngle(0.);
  auto& columns=beam.data.lasers;
  columns.set_length(beam.slot(),2);
  beam.Work();
  check(beam.GetPositionX()==(form==curve?5.:4.));
  beam.Work();
  beam.Work();
  check(beam.GetPositionX()==(form==curve?7.:5.) && beam.GetPositionY()==7.);
  if(form==curve)check(beam.history().size()==2 && beam.history()[1].x==6.);
  if(form==straight){
    check(columns.growth[beam.slot()]==.05+.1+.1);
    beam.SetAutoDeleteFrame(0);
    beam.Work();
    check(beam.data.fade[beam.row]==ShotView::FRAME_FADEDELETE);
  }
  if(form==loose){
    check(columns.tail_x[beam.slot()]==4.);
    beam.Work();
    beam.Work();
    check(columns.tail_x[beam.slot()]==5.);
    world.BodyAxis(beam.idObject_,false,100.);
    check(columns.tail_x[beam.slot()]==100.);
  }
}

void retained_contact(engine::world::Beam form) {
  gstd::ref_count_ptr<ShotContact>::unsync retained;
  {
    StgStageScriptObjectManager world(nullptr);
    world.SetMaxObject(1);
    const int id = world.insert_shot(0, false, .5, form);
    const auto ticket = world.Ticket(id);
    world.Hit(id, true);
    retained = *world.Extras().contacts.find(id);
    ShotView old(world, id);
    old.SetX(12.5);
    old.SetY(31.);
    old.SetDamage(7.);
    old.SetSpellFactor(true);
    old.SetEraseShot(true);
    check(retained->IsValidGraze() && retained->GetPositionX() == 12.5);
    world.DeleteObject(id);
    world.CompactBodies();
    check(world.insert_shot(0, false, .5, form) == id && !world.Same(id, ticket));
    ShotView current(world, id);
    current.SetX(-1.);
    current.SetY(-2.);
    current.SetDamage(9.);
    current.SetSpellFactor(false);
    current.SetEraseShot(false);
    retained->Intersect({}, {});
    check(!retained->IsValidGraze() && retained->GetDamage() == 7.);
    check(retained->GetPositionX() == 12.5 && retained->GetPositionY() == 31.);
    check(retained->IsSpellFactor() && retained->IsEraseShot());
    check(current.GetDamage() == 9.);
    world.Hit(id, true);
    retained = *world.Extras().contacts.find(id);
  }
  check(!retained->IsValidGraze() && retained->GetDamage() == 9.);
}

void lifetime() {
  StgMoveObject escaped(nullptr);
  escaped.SetPositionX(15.);
  escaped.SetSpeed(3.);
  StgComponent<StgHitboxes> extra;
  {
    StgComponent<StgHitboxes>::Store table;
    extra.Bind(table, 37);
    extra.Get().circles.resize(1);
    MotionDomain domain;
    escaped.BindMotion(domain, 3, true);
    check(escaped.Bound());
    escaped.SetDirectionAngle(0.);
    escaped.GetPattern()->Move();
    check(escaped.GetPositionX() == 18.);
    StgMovePattern xy(&escaped, StgMovePattern::TYPE_XY);
    xy.SetSpeedX(2.);
    xy.SetSpeedY(1.);
    escaped.AddPattern(0, xy);
    escaped.GetPattern()->SetAccelerationX(1.);
    escaped._Move();
    check(escaped.GetPositionX() == 21. && escaped.GetPositionY() == 1. && escaped.GetSpeed() == std::sqrt(10.));
    {
      StgMoveObject short_lived(nullptr);
      short_lived.BindMotion(domain, 6, true);
      short_lived.SetSpeed(17.);
      check(short_lived.GetSpeed() == 17.);
      short_lived.AddPattern(4, xy);
      check(domain.plans.pending(6));
      short_lived.SetSpeed(19.);
      check(short_lived.GetSpeed() == 19.);
    }
    check(!domain.plans.pending(6));
    StgMoveObject reused(nullptr);
    reused.BindMotion(domain, 6, true);
    reused.SetSpeed(9.);
    check(reused.GetSpeed() == 9.);
    StgMoveObject replacement(nullptr);
    replacement.BindMotion(domain, 6, true);
    check(!reused.Bound() && reused.GetSpeed() == 9.);
    reused.BindMotion(domain, 7, true);
    reused.BindMotion(domain, 8, true);
    check(reused.Bound() && reused.GetSpeed() == 9.);
    StgMovePattern polar(&reused, StgMovePattern::TYPE_ANGLE);
    polar.SetSpeed(1.);
    reused.AddPattern(1, polar);
    reused.AddPattern(1, xy);
    reused._Move();
    check(reused.GetPositionX() == 9.);
    reused._Move();
    check(reused.GetPositionX() == 11. && reused.GetPositionY() == 1. && !domain.plans.pending(8));
  }
  check(!escaped.Bound() && escaped.GetPositionX() == 21. && extra.Get().circles.size() == 1);
  escaped.GetPattern()->Move();
  check(escaped.GetPositionX() == 25.);
}

void feedback() {
  MotionFeedback f;
  constexpr Id   n = 16 * engine::simd::capacity;
  for (unsigned i = 0; i < 3; ++i) {
    check(!f.probe({4, n, 0}));
    f.serial({n, 0, 1000., 0.});
  }
  check(!f.probe({1, n, 0}));
  for (double t: {400., 5000., 420.}) {
    check(f.probe({4, n, 0}));
    f.parallel({4, n, 0}, t);
  }
  check(f.probe({4, n, 0}));
  f.parallel({4, n, 0}, 1200.);
  check(!f.probe({4, n, 0}));
  for (int i = 0; i < 3; ++i) {
    f.serial({n, 0, 3000., 0.});
    check(!f.probe({4, n, 0}));
  }
  for (int i = 0; i < 3; ++i) f.serial({n, 0, 1000., 0.});
  check(f.probe({4, 2 * n, 0}));
  for (double t: {2200., 2500., 2150.}) {
    f.parallel({4, 2 * n, 0}, t);
    if (t != 2150.) check(f.probe({4, 2 * n, 0}));
  }
  check(!f.probe({4, 2 * n, 0}));
  unsigned probes = 0;
  for (unsigned i = 0; i < 180; ++i) {
    if (f.probe({4, 2 * n, 0})) {
      f.parallel({4, 2 * n, 0}, 600.);
      ++probes;
    } else f.serial({2 * n, 0, 2000., 0.});
  }
  check(probes > 3);
}

void schedule(engine::jobs::JobSystem& jobs) {
  feedback();
  Motion             m;
  engine::simd::Plan plan;
  auto const         workers = jobs.compute_workers();
  for (Id i = 0; i < (workers + 1) * engine::simd::capacity; ++i)
    m.append(i, Kind::linear, {0., 0., 1., 2., 0., 0., 3., 3.});
  MotionCost free_dispatch{0., 1., 1.}, expensive{1.e12, 1., 1.};
  check(m.run(plan, {}, &jobs, &free_dispatch) == (workers >= 2));
  check(!m.run(plan, {}, &jobs, &expensive));
  for (Id id = 0; id < m.size(); ++id) check(m.result(*m.slot({id, 0})).x == 2.);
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

// Isolate arithmetic from activity selection, rate summaries and pool scheduling.
// Each column measures n active objects of ONE type. Unlike density's
// historical XY reference, every tier includes acceleration, limits and clip.
void semantic(Id n, unsigned samples) {
  using namespace engine::simd;

  struct Trial {
    Plan                               plan;
    std::vector<Linear>                xy;
    std::vector<Polar>                 polar;
    std::vector<Mask>                  a, b;
    std::array<std::vector<double>, 2> times;
  };

  auto const         blocks = n / capacity;
  std::vector<Trial> trials;
  for (auto name: {"scalar", "sse2", "sse41", "avx2", "avx512"}) {
    Trial t;
    if (!t.plan.select(name)) continue;
    t.xy.resize(blocks);
    t.polar.resize(blocks);
    t.a.resize(blocks);
    t.b.resize(blocks);
    std::mt19937 rng(737);
    for (Id i = 0; i < n; ++i) {
      auto const k = i / capacity, j = i % capacity;
      auto&      l = t.xy[k];
      auto&      p = t.polar[k];
      l.x[j] = p.x[j] = double(rng() % 384);
      l.y[j] = p.y[j] = double(rng() % 448);
      l.vx[j] = p.speed[j] = .125;
      l.vy[j]              = -.125;
      l.ax[j] = p.accel[j] = i % 2 ? .125 : -.125;
      l.ay[j]              = -l.ax[j];
      l.limit_x[j] = p.limit[j] = i % 2 ? .25 : -.25;
      l.limit_y[j]              = -l.limit_x[j];
      p.degrees[j]              = double(rng()) * 0x1p-32 * 360.;
      p.turn[j]                 = i % 3 ? -.125 : .125;
    }
    trials.push_back(std::move(t));
  }
  Bounds bounds{0., 0., 384., 448.};
  for (unsigned frame = 0; frame < samples + 4; ++frame) {
    for (std::size_t j = 0; j < trials.size(); ++j) {
      auto&      t     = trials[(j + frame) % trials.size()];
      auto const start = Clock::now();
      for (std::size_t k = 0; k < blocks; ++k) t.plan.linear(t.xy[k], bounds, t.a[k]);
      auto const split = Clock::now();
      for (std::size_t k = 0; k < blocks; ++k) t.plan.polar(t.polar[k], bounds, t.b[k]);
      auto const end = Clock::now();
      if (frame >= 4) {
        t.times[0].push_back(std::chrono::duration<double, std::micro>(split - start).count());
        t.times[1].push_back(std::chrono::duration<double, std::micro>(end - split).count());
      }
    }
    auto const& ref = trials.front();
    for (auto const& t: trials) {
      check(!std::memcmp(ref.xy.data(), t.xy.data(), blocks * sizeof(Linear)));
      check(!std::memcmp(ref.polar.data(), t.polar.data(), blocks * sizeof(Polar)));
      check(ref.a == t.a && ref.b == t.b);
    }
  }
  for (auto& t: trials) {
    std::printf("semantic_us %u %s", n, engine::simd::name(t.plan.level()).data());
    for (auto& times: t.times) {
      std::sort(times.begin(), times.end());
      std::printf(" %.3f", times[samples / 2]);
    }
    std::puts("");
  }
}

// One thread, the same mixed population as density(), plus continuous random angles.
void kernels(Id n, bool shared) {
  using namespace engine::simd;

  struct Trial {
    Plan                               plan;
    std::vector<Linear>                xy;
    std::vector<Polar>                 direct, constant;
    Motion                             pool;
    std::vector<Handle>                order;
    std::array<std::vector<double>, 5> samples;
  };

  auto const                          blocks = n / (2 * capacity);
  std::vector<std::unique_ptr<Trial>> trials;
  for (auto name: {"scalar", "sse2", "sse41", "avx2"}) {
    auto test = std::make_unique<Trial>();
    if (!test->plan.select(name)) continue;
    test->xy.resize(blocks);
    test->direct.resize(blocks);
    std::mt19937 rng(737);
    for (Id i = 0; i < n; ++i) {
      auto const   x = 32. + double(rng() % 320), y = 32. + double(rng() % 384);
      auto const   bits  = rng();
      double const angle = shared ? double(bits % 360) : double(bits) * 0x1p-32 * 360.;
      (void) rng();  // priority in density()
      auto const k = i / 2 / capacity, j = i / 2 % capacity;
      if (i % 2) {
        auto& b      = test->direct[k];
        b.x[j]       = x;
        b.y[j]       = y;
        b.speed[j]   = .025;
        b.degrees[j] = angle;
        b.turn[j]    = .125;
        b.limit[j]   = 2.;
      } else {
        auto& b      = test->xy[k];
        b.x[j]       = x;
        b.y[j]       = y;
        b.vx[j]      = .025;
        b.vy[j]      = .01;
        b.limit_x[j] = b.limit_y[j] = 2.;
      }
      test->order.push_back(test->pool.append(
        i, i % 2 ? Kind::polar : Kind::linear, {x, y, .025, i % 2 ? angle : .01, 0., i % 2 ? .125 : 0., 2., 2.}
      ));
    }
    test->constant = test->direct;
    trials.push_back(std::move(test));
  }
  Bounds bounds{0., 0., 384., 448.};
  for (unsigned frame = 0; frame < 205; ++frame) {
    for (std::size_t j = 0; j < trials.size(); ++j) {
      auto&      t = *trials[(frame + j) % trials.size()];
      Mask       mask{};
      auto const start = Clock::now();
      for (auto& b: t.xy) t.plan.linear(b, bounds, mask, capacity, {nullptr, true});
      auto const line = Clock::now();
      for (auto& b: t.direct) t.plan.polar(b, bounds, mask);
      auto const polar = Clock::now();
      for (auto& b: t.constant) t.plan.polar(b, bounds, mask, capacity, {nullptr, true});
      auto const cache = Clock::now();
      for (auto h: t.order) check(t.pool.select(h, h.id));
      auto const selected = Clock::now();
      check(!t.pool.run_selected(t.plan, bounds, nullptr));
      auto const end = Clock::now();
      std::array stamps{start, line, polar, cache, selected, end};
      if (frame >= 4)
        for (std::size_t i = 0; i < t.samples.size(); ++i)
          t.samples[i].push_back(std::chrono::duration<double, std::micro>(stamps[i + 1] - stamps[i]).count());
      check(!std::memcmp(t.direct.data(), t.constant.data(), blocks * sizeof(Polar)));
    }
    auto const& ref = *trials.front();
    for (auto& t: trials) {
      check(!std::memcmp(ref.direct.data(), t->direct.data(), blocks * sizeof(Polar)));
      check(!std::memcmp(ref.xy.data(), t->xy.data(), blocks * sizeof(Linear)));
      for (auto h: t->order) {
        auto const k = h.id / 2 / capacity, j = h.id / 2 % capacity;
        auto const lane = t->pool.result(*t->pool.slot(h));
        check(lane.x == (h.id % 2 ? ref.direct[k].x[j] : ref.xy[k].x[j]));
        check(lane.y == (h.id % 2 ? ref.direct[k].y[j] : ref.xy[k].y[j]));
      }
    }
  }
  for (auto& t: trials) {
    std::printf("kernels_us %u %s %s", n, shared ? "shared" : "continuous", engine::simd::name(t->plan.level()).data());
    for (auto& series: t->samples) {
      std::sort(series.begin(), series.end());
      std::printf(" %.3f", series[series.size() / 2]);
    }
    std::puts("");
  }
}
}  // namespace

int main(int argc, char** argv) {
  if (argc > 1 && std::string_view(argv[1]) == "--kernels") {
    (void) engine::jobs::apply_performance_qos();
    std::puts("kernels_us count angles tier coast polar constant_speed select run_selected");
    for (Id n: {4096u, 16384u})
      for (bool shared: {true, false}) kernels(n, shared);
    std::puts("semantic_us count_per_kind tier linear polar");
    for (Id n: {4096u, 16384u}) semantic(n, 201);
    return 0;
  }
  semantic(512, 2);
  storage();
  resident();
  directions();
  lifetime();
  using enum engine::world::Beam;
  for(auto form:{normal, loose, straight, curve}) retained_contact(form);
  for(auto form:{loose, straight, curve}) laser_motion(form);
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
