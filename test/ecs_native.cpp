#include <climits>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cwchar>

import std;
import dnc.engine.core.directory;
import dnc.engine.platform;
import dnc.engine.asset.unicode;
import dnc.test.fixture;
import dnc.engine.core.callback;
import dnc.engine.session;
import dnc.engine.asset.image;
import dnc.engine.session.preload;
import dnc.engine.sim.ecs;
import dnc.engine.stg.game;
import dnc.engine.core.math;
import dnc.engine.sim.world;
import dnc.engine.core.job;
import dnc.engine.simd;
import dnc.engine.core.type;
import dnc.engine.core.utility;
import dnc.engine.script.client;
import dnc.engine.session.vfs_host;
import dnc.engine.script;
import dnc.engine.script.vm;

namespace chrono = std::chrono;
namespace fs     = std::filesystem;
namespace ranges = std::ranges;

namespace game      = engine::stg::game;
namespace collision = engine::collision;
using game::DxScript;
using game::DxScriptObjectManager;
using game::MotionDomain;
using game::ShotContact;
using game::ShotView;
using game::StgComponent;
using game::StgControlScript;
using game::StgEnemyObject;
using game::StgHitboxes;
using game::StgIntersectionManager;
using game::StgIntersectionObject;
using game::StgIntersectionTarget;
using game::StgIntersectionTarget_Circle;
using game::StgIntersectionTarget_Line;
using game::StgMoveObject;
using game::StgMovePattern;
using game::StgPackageScript;
using game::StgStageItemScript;
using game::StgStagePlayerScript;
using game::StgStageScript;
using game::StgStageScriptObjectManager;
using game::StgStageShotScript;
using game::StgStageSystemScript;

namespace {
using namespace engine::ecs;
using Clock   = chrono::steady_clock;
using Target  = std::shared_ptr<StgIntersectionTarget>;
using Targets = std::vector<Target>;
using enum collision::Channel;

void check(bool ok, std::source_location loc = std::source_location::current()) {
  if (!ok) {
    std::print(std::cerr, "ecs failed at {:d}\n", loc.line());
    std::terminate();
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
  check(ranges::equal(sort.scatter(key, 101), rank));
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
    double x = static_cast<int>(rng() % 2000) - 500, y = static_cast<int>(rng() % 2000) - 500;
    return Box{x, y, x + static_cast<double>(rng() % 75), y + static_cast<double>(rng() % 90)};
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
    check(ranges::equal(grid.query(q), ids));
  }
  grid.reset();
  check(grid.query({}).empty());
}

struct Ball: StgIntersectionTarget_Circle {
  int id{};

  explicit Ball(int index): id(index) {}

  void place(double x, double y, double r) {
    game::DxCircle c(x, y, r);
    set_circle(c);
  }
};

struct Beam: StgIntersectionTarget_Line {};

struct Observer: game::ContactObserver {
  Observer():
    game::ContactObserver(engine::Callback<void(Target, Target)>{[this](Target own, Target other) {
      observe(own, other);
    }}) {}

  std::vector<int> seen;
  Ball*            change{};

  void observe(Target, Target other) {
    seen.push_back(static_cast<Ball*>(other)->id);
    if (change) {
      change->place(10, 10, 1);
      change = nullptr;
    }
  }
};

void callbacks() {
  using Silent                     = StgIntersectionObject;
  std::shared_ptr<Silent>   silent = std::make_unique<Silent>();
  StgIntersectionManager    manager(640, 480);
  std::shared_ptr<Observer> observer = std::make_unique<Observer>();
  auto                      q        = std::make_unique<Ball>(-1);
  q->set_object(std::weak_ptr<Observer>(observer));
  q->set_target_type(StgIntersectionTarget::TYPE_PLAYER);
  q->place(10, 10, 2);
  manager.add_target(std::move(q));
  for (int i = 0; i < 300; ++i) {
    auto ball = std::make_unique<Ball>(i);
    ball->place(i % 2 ? 30 : 10, 10, 1);
    ball->set_target_type(StgIntersectionTarget::TYPE_ENEMY_SHOT);
    if (i == 1) observer->change = ball.get();
    ball->set_object(std::weak_ptr<Silent>(silent));
    manager.add_target(std::move(ball));
  }
  manager.run_frame_step();
  check(observer->seen.size() == 151 && observer->seen[1] == 1 && observer->seen.back() == 298);
  auto              line = std::make_unique<Beam>();
  game::DxWidthLine segment(0, 10, 20, 10, 1);
  line->set_line(segment);
  line->set_object(std::weak_ptr<Observer>(observer));
  line->set_target_type(StgIntersectionTarget::TYPE_ENEMY_SHOT);
  manager.add_target(std::move(line));
  observer->seen.clear();
  for (int i = 0; i < 300; ++i) {
    auto ball = std::make_unique<Ball>(i);
    ball->place(i % 2 && i != 1 ? 90 : 10, 10, 1);
    ball->set_target_type(StgIntersectionTarget::TYPE_PLAYER);
    ball->set_object(std::weak_ptr<Silent>(silent));
    manager.add_target(std::move(ball));
  }
  manager.run_frame_step();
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
struct ComparisonSpace {
  Targets     left, right;
  std::size_t count{};

  struct Cell {
    Targets players, shots;
  };

  std::vector<Cell> cells{341};
  Targets           parents_a, parents_b;

  void insert(Target const& t, bool player) {
    auto&    c = static_cast<Ball*>(t.get())->get_circle();
    double   x = -100., y = -100., size = 840.;
    unsigned node = 0;
    for (int level = 0; level < 4; ++level) {
      size      *= .5;
      bool east  = static_cast<int>(c.x_value() - c.get_r()) >= x + size;
      bool south = static_cast<int>(c.y_value() - c.get_r()) >= y + size;
      if (
        east != (static_cast<int>(c.x_value() + c.get_r()) >= x + size)
        || south != (static_cast<int>(c.y_value() + c.get_r()) >= y + size)
      )
        break;
      node = node * 4 + 1 + static_cast<unsigned>(east) + 2 * static_cast<unsigned>(south);
      if (east) x += size;
      if (south) y += size;
    }
    (player ? cells[node].players : cells[node].shots).push_back(t);
  }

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
    auto& a  = cells[cell].players;
    auto& b  = cells[cell].shots;
    auto& pa = parents_a;
    auto& pb = parents_b;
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
    if (first >= static_cast<int>(cells.size())) return;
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
    for (auto& cell: cells) {
      cell.players.clear();
      cell.shots.clear();
    }
    for (std::size_t i = 0; i < count; ++i) {
      Target a = left[i], b = right[i];
      left[i]       = NULL;
      right[i]      = NULL;
      auto const ca = static_cast<Ball*>(a.get())->get_circle(), cb = static_cast<Ball*>(b.get())->get_circle();
      if (!collision::intersect(collision::Circle{ca.x, ca.y, ca.radius}, collision::Circle{cb.x, cb.y, cb.radius}))
        continue;
      auto x = a->get_object(), y = b->get_object();
      if (x != NULL) {
        x->dispatch_hit(a.get(), b.get());
        x->set_intersected();
        if (y != NULL) x->add_intersected_id(y->get_dx_script_object_id());
      }
      if (y != NULL) {
        y->dispatch_hit(b.get(), a.get());
        y->set_intersected();
        if (x != NULL) y->add_intersected_id(x->get_dx_script_object_id());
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
  collision::Frame                 frame{
    {640, 480}
  };
  Targets                    shots, probes;
  std::shared_ptr<Observer>  observer = std::make_unique<Observer>();
  std::vector<Body>          state;
  std::vector<Id>            priorities, draw;
  std::vector<std::list<Id>> buckets{101};

  explicit Scene(Id n): state(n), priorities(n), draw(n) {
    std::mt19937 rng(737);
    for (Id i = 0; i < n; ++i) {
      state[i] = {
        32. + static_cast<double>(rng() % 320),
        32. + static_cast<double>(rng() % 384),
        .025,
        static_cast<double>(rng() % 360)
      };
      priorities[i] = static_cast<Id>(rng() % 101);
      auto& b       = state[i];
      handles.push_back(moves.append(
        i, i % 2 ? Kind::polar : Kind::linear, {b.x, b.y, b.speed, i % 2 ? b.angle : .01, 0., i % 2 ? .125 : 0., 2., 2.}
      ));
      shots.emplace_back(std::make_unique<Ball>(static_cast<int>(i)));
    }
    for (int i = 0; i < 17; ++i) {
      auto b = std::make_unique<Ball>(-1);
      b->place(32 + 20 * i, 224, 18);
      b->set_object(std::weak_ptr<Observer>(observer));
      probes.emplace_back(std::move(b));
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
    for (auto& q: probes) {
      if (old) space.insert(q, true);
      else {
        auto& c = static_cast<Ball*>(q.get())->get_circle();
        check(frame.push_circle(player_enemy, collision::Side::a, {c.x_value(), c.y_value(), c.get_r()}, {}).valid());
      }
    }
    for (Id i = 0; i < shots.size(); ++i) {
      if (old) {
        static_cast<Ball*>(shots[i].get())->place(state[i].x, state[i].y, 3.);
        space.insert(shots[i], false);
      } else {
        auto b = moves.result(*moves.slot(handles[i]));
        check(frame.push_circle(player_enemy, collision::Side::b, {b.x, b.y, 3.}, {i}).valid());
      }
    }
    if (old) space.original();
    else {
      frame.run(player_enemy, plan, [&](auto, auto shot) {
        observer->seen.push_back(static_cast<int>(shot.id));
      }, [](auto) { return true; }, [] { return 0; });
      frame.clear();
    }
    auto t2 = Clock::now();
    if (old) {
      for (Id i = 0; i < priorities.size(); ++i) buckets[priorities[i]].push_back(i);
      auto it = draw.begin();
      for (auto& b: buckets) {
        it = ranges::copy(b, it).out;
        b.clear();
      }
    } else {
      for (Id i = 0; i < priorities.size(); ++i) bins[priorities[i]].push_back(i);
      auto it = draw.begin();
      for (auto& bucket: bins) {
        it = ranges::copy(bucket, it).out;
        bucket.clear();
      }
    }
    auto t3 = Clock::now();
    auto ms = [](auto a, auto b) { return chrono::duration<double, std::milli>(b - a).count(); };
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
      auto           j = (k + static_cast<unsigned>(f)) % plans.size();
      game::Services api;
      api.plan = plans[j];
      api.jobs = &jobs;
      game::SessionScope scope(api);
      auto               t = scenes[j]->step(plans[j], jobs, j == 0, labels[j] == "ordered");
      if (f >= 4) stats[j].push_back(t);
    }
    for (std::size_t j = 1; j < plans.size(); ++j) {
      auto& a = *scenes[0];
      auto& b = *scenes[j];
      for (Id k = 0; k < n; ++k) {
        auto r = b.moves.result(*b.moves.slot(b.handles[k]));
        Body actual{r.x, r.y, r.a, k % 2 ? r.b : b.state[k].angle};
        check(ranges::equal(std::as_bytes(std::span{&a.state[k], 1}), std::as_bytes(std::span{&actual, 1})));
      }
      check(a.observer->seen == b.observer->seen && !a.observer->seen.empty());
      check(a.draw == b.draw);
    }
  }
  for (std::size_t i = 0; i < stats.size(); ++i) {
    auto& s = stats[i];
    ranges::sort(s, [](auto a, auto b) { return a.total < b.total; });
    auto t = s[s.size() / 2];
    std::print(
      "density {:d} {} {:.6f} {:.6f} {:.6f} {:.6f} {:.6f}\n",
      n,
      labels[i].data(),
      t.movement,
      t.collision,
      t.sort,
      t.total,
      s[(s.size() * 95 - 1) / 100].total
    );
    std::print("parallel {:d} {} {:d}\n", n, labels[i].data(), scenes[i]->dispatches);
    ranges::sort(s, [](auto a, auto b) { return a.movement < b.movement; });
    std::print(
      "motion {:d} {} {:.6f} {:.6f}\n",
      n,
      labels[i].data(),
      s[s.size() / 2].movement,
      s[(s.size() * 95 - 1) / 100].movement
    );
  }
}

void resident() {
  for (auto name: {"scalar", "sse2", "sse41", "avx2", "avx512"}) {
    engine::simd::Plan plan;
    if (!plan.select(name)) continue;
    Motion              m;
    std::vector<Handle> h;
    for (Id i = 0; i < 517; ++i)
      h.push_back(m.append(i, Kind::linear, {static_cast<double>(i), 0., 1., 0., 1., 0., 10., 1.}));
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
      Lane v{0., 0., static_cast<double>(i % 9), i % 3 ? -0. : 10., 0., i % 2 ? 0. : .125, 12., 0.};
      ref.push_back(v);
      h.push_back(pool.append(i, Kind::polar, v));
    }
    auto equal = [](double a, double b) { return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b); };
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
  world.set_max_object(1);
  ShotView beam(world, world.insert_shot(0, false, .5, form));
  beam.set_automatic_deletion(false);
  beam.set_x_value(4.);
  beam.set_y_value(7.);
  beam.set_delay(2);
  beam.motion()->set_speed_value(1.);
  beam.motion()->set_direction_angle(0.);
  auto& columns = beam.data.lasers;
  columns.set_length(beam.slot(), 2);
  beam.run_frame_step();
  check(beam.get_position_x() == (form == curve ? 5. : 4.));
  beam.run_frame_step();
  beam.run_frame_step();
  check(beam.get_position_x() == (form == curve ? 7. : 5.) && beam.get_position_y() == 7.);
  if (form == curve) check(beam.history().size() == 2 && beam.history()[1].x == 6.);
  if (form == straight) {
    check(columns.growth[beam.slot()] == .05 + .1 + .1);
    beam.set_auto_delete_frame(0);
    beam.run_frame_step();
    check(beam.data.fade[beam.row] == ShotView::FRAME_FADEDELETE);
  }
  if (form == loose) {
    check(columns.tail_x[beam.slot()] == 4.);
    beam.run_frame_step();
    beam.run_frame_step();
    check(columns.tail_x[beam.slot()] == 5.);
    world.body_axis_ref(beam.object_id, false, 100.);
    check(columns.tail_x[beam.slot()] == 100.);
  }
}

void enemy_points() {
  for (int capacity: {-1, 0, 1, 101, 102, 512}) {
    game::RenderPriorities layers(capacity);
    for (int i: {-1, 0, 100, 101, 511, 512}) {
      check(!layers.contains(i));
      layers.mark(i);
      check(layers.contains(i) == (i >= 0 && i < capacity));
    }
  }

  struct Enemy final: StgEnemyObject {
    Enemy(): StgEnemyObject(nullptr) { id_object_ = 37; }
  };

  StgIntersectionManager manager(640, 480);
  std::shared_ptr<Enemy> enemy = std::make_unique<Enemy>();
  std::weak_ptr<Enemy>   weak(enemy);
  auto                   ball = std::make_unique<Ball>(0);
  ball->place(13, 17, 3);
  ball->set_object(weak);
  ball->set_target_type(StgIntersectionTarget::TYPE_ENEMY);
  manager.add_target(std::move(ball));
  manager.add_enemy_target_to_player({24, 25, 2}, weak);
  manager.add_enemy_target_to_shot({31, 32, 2}, weak);
  manager.add_target(
    collision::Segment({6, 7}, {8, 9}, 1), weak, StgIntersectionTarget::TYPE_ENEMY, collision::enemy_to_shot
  );
  auto const& points = *manager.get_all_enemy_target_point();
  check(points.empty());
  manager.run_frame_step();
  auto const key = engine::ecs::PoseKey{
    .object = {37, enemy->trace_generation}
  };
  auto const pose = enemy->preview_enemy(key, manager.collision_tick());
  check(pose.lethal && pose.radius == std::hypot(24., 25.) + 2.);
  auto& visible = *manager.get_all_enemy_target_point();
  check(visible.size() == 2 && visible[0].get_object_id() == 37 && visible[1].get_object_id() == 37);
  check(visible[0].get_point().x == 13 && visible[1].get_point().y == 32);
  manager.add_enemy_target_to_player({1, 1, 2}, weak);
  check(visible.size() == 2);
  manager.run_frame_step();
  check(visible.empty());

  manager.add_enemy_target_to_shot({0, 0, 10}, weak);
  manager.run_frame_step();
  auto const harmless = enemy->preview_enemy(key, manager.collision_tick());
  check(!harmless.lethal && harmless.radius == 0.);
  // thDLW closes the enemy after registering its last absolute circle.
  StgStageScriptObjectManager world(nullptr);
  world.set_max_object(1);
  int const id = world.insert_shot(0, true, .5, engine::world::Beam::normal);
  check(id >= 0);
  ShotView player_shot(world, id);
  player_shot.set_automatic_deletion(false);
  player_shot.data.life[player_shot.row] = 1;
  manager.world                          = &world;
  manager.add_target(
    collision::Circle{10, 20, 1},
    {static_cast<unsigned>(id),
     world.slot_ticket(id).generation,
     collision::OwnerKind::world_shot,
     collision::TargetType::player_shot}
  );
  manager.add_enemy_target_to_shot({10, 20, 2}, weak);
  enemy->b_deleted_ = true;
  world.work_stage_objects(manager);
  manager.run_frame_step();
  check(player_shot.data.life[player_shot.row] == 0);
}

auto relative_targets() -> void {
  struct Boxes final: StgIntersectionObject {
    auto origins() -> StgHitboxes& { return boxes_.require_state(); }
  };

  std::shared_ptr<Boxes>                        boxes{std::make_unique<Boxes>()};
  std::shared_ptr<StgIntersectionTarget_Circle> circle{std::make_unique<StgIntersectionTarget_Circle>()};
  std::shared_ptr<StgIntersectionTarget_Line>   line{std::make_unique<StgIntersectionTarget_Line>()};
  game::DxWidthLine                             segment{1, 2, 3, 4, 5};
  line->set_line(segment);
  for (int offset: {1, 17}) {
    game::DxCircle shape{static_cast<float>(offset), 4, 3};
    circle->set_circle(shape);
    circle->set_object(boxes);
    line->set_object(boxes);
    boxes->add_intersection_relative_target(circle);
    boxes->add_intersection_relative_target(line);
    boxes->update_intersection_relative_target(100, 200, 0);
    check(circle->get_circle().x_value() == 100 + offset && circle->get_circle().y_value() == 204);
    boxes->clear_intersection_relative_target();
    check(!circle->get_object() && !line->get_object());
    check(boxes->get_intersection_relative_target_count() == 0);
    check(boxes->origins().circles.empty() && boxes->origins().lines.empty());
  }
}

auto erase_targets() -> void {
  game::StgStageController stage{nullptr};
  stage.initialize_combat(std::make_unique<game::StgStageInformation>());
  auto& world{*stage.get_main_object_manager()};
  world.set_max_object(16);
  StgIntersectionManager hits{640, 480};
  hits.world = &world;
  ShotView shot{world, world.insert_shot(0, true, .5)};
  shot.set_owner_type(ShotView::OWNER_PLAYER);
  shot.set_life(10.);
  std::shared_ptr<game::StgPlayerSpellObject> spell{std::make_unique<game::StgPlayerSpellObject>(&stage)};
  for (bool erase: {false, true}) {
    shot.set_erase_shot(erase);
    spell->set_erase_shot(erase);
    for (auto type: {StgIntersectionTarget::TYPE_PLAYER_SHOT, StgIntersectionTarget::TYPE_PLAYER_SPELL}) {
      std::shared_ptr<StgIntersectionTarget_Circle> target{std::make_unique<StgIntersectionTarget_Circle>()};
      target->set_target_type(type);
      if (type == StgIntersectionTarget::TYPE_PLAYER_SHOT) target->set_object(world.hit_target(shot.object_id, true));
      else target->set_object(spell);
      game::DxCircle shape{10, 20, 2};
      target->set_circle(shape);
      hits.add_target(target);
      int const id{world.insert_shot(0, true, .5)};
      ShotView  bullet{world, id};
      bullet.set_owner_type(ShotView::OWNER_ENEMY);
      bullet.set_item_change_enable(false);
      hits.add_target(collision::Circle{10, 20, 2}, bullet.register_target());
      hits.run_frame_step();
      check(world.is_shot_slot(id) == !erase);
    }
  }
}

void retirement_frame() {
  game::StgStageController stage{nullptr};
  stage.initialize_combat(std::make_unique<game::StgStageInformation>());
  auto& world = *stage.get_main_object_manager();
  world.set_max_object(1);
  StgIntersectionManager hits{640, 480};
  hits.world                            = &world;
  std::shared_ptr<StgEnemyObject> enemy = std::make_unique<StgEnemyObject>(&stage);
  enemy->set_life(10.);
  collision::Circle const circle{10, 20, 2};
  auto                    target = [&] { hits.add_enemy_target_to_shot(circle, enemy); };
  auto                    spawn  = [&] {
    int const id = world.insert_shot(0, true, .5, engine::world::Beam::normal);
    ShotView  shot{world, id};
    shot.set_owner_type(ShotView::OWNER_PLAYER);
    shot.set_automatic_deletion(false);
    shot.set_life(1.);
    shot.set_damage(2.);
    return shot;
  };
  auto       first = spawn();
  auto const owner = first.register_target();
  hits.add_target(circle, owner);
  target();
  world.work_stage_objects(hits);
  hits.run_frame_step();
  check(first.get_life() == 0. && enemy->get_life() == 8.);
  first.set_damage(.5);
  hits.add_target(
    collision::Segment{
      { 9, 20},
      {11, 20},
      2
  },
    owner
  );
  target();
  world.work_stage_objects(hits);
  check(!world.is_shot_slot(owner.id));
  world.compact_motion_bodies();
  auto next = spawn();
  // Growth cannot hand a new shot a tombstone pinned by the active list.
  check(next.object_id != static_cast<int>(owner.id));
  check(!world.matches_generation(owner.id, {owner.generation}));
  hits.run_frame_step();
  check(next.get_life() == 1. && enemy->get_life() == 7.5 && enemy->get_intersected_player_shot_count() == 2);
  hits.add_target(circle, owner);
  hits.add_target(circle, next.register_target());
  target();
  world.delete_object(next.object_id);
  world.work_stage_objects(hits);
  hits.run_frame_step();
  check(enemy->get_life() == 7.5);
  for (bool script: {true, false}) {
    std::shared_ptr<game::StgPlayerSpellObject> spell = std::make_unique<game::StgPlayerSpellObject>(&stage);
    spell->set_life(0.);
    spell->set_damage(3.);
    int const     id = world.add_object(spell);
    std::weak_ptr weak{spell};
    hits.add_target(circle, weak, StgIntersectionTarget::TYPE_PLAYER_SPELL, 0);
    target();
    if (script) world.delete_object(id);
    spell.reset();
    world.work_stage_objects(hits);
    check(!world.get_object(id));
    check(weak.expired() == script);
    hits.run_frame_step();
    check(enemy->get_life() == (script ? 7.5 : 4.5));
    // The active list owns one pin until compact. The intersection manager must drop its own.
    check(weak.use_count() == (script ? 0 : 1));
    world.work_stage_objects(hits);
    check(weak.expired());
    hits.run_frame_step();
    check(enemy->get_life() == (script ? 7.5 : 4.5));
  }
  auto bullet = spawn();
  bullet.set_owner_type(ShotView::OWNER_ENEMY);
  bullet.set_life(0.);
  bullet.set_x_value(10.);
  bullet.set_y_value(20.);
  hits.add_target(circle, bullet.register_target());

  struct Player final: game::StgPlayerObject {
    using StgPlayerObject::StgPlayerObject;

    auto hit_id() const -> int { return core_.hit_id; }

    auto grazed() const -> auto const& { return list_grazed_shot_; }
  };

  std::shared_ptr<Player> player = std::make_unique<Player>(&stage);
  for (bool graze: {true, false}) {
    auto           target_player = std::make_unique<game::StgIntersectionTarget_Player>(graze);
    game::DxCircle shape{10, 20, 2};
    target_player->set_circle(shape);
    target_player->set_object(player);
    hits.add_target(std::move(target_player));
  }
  int const retired_id = bullet.object_id;
  world.work_stage_objects(hits);
  check(!world.is_shot_slot(retired_id));
  hits.run_frame_step();
  check(player->hit_id() == retired_id);
  check(stage.get_stage_information()->get_graze() == 1 && player->grazed().size() == 1);
  auto const& contact = player->grazed().front();
  check(contact->get_object_id() == retired_id && contact->get_position_x() == 10. && contact->get_position_y() == 20.);
  world.work_stage_objects(hits);
  hits.run_frame_step();
  check(stage.get_stage_information()->get_graze() == 1);
}

void retained_contact(engine::world::Beam form) {
  std::shared_ptr<ShotContact> retained;
  {
    StgStageScriptObjectManager world(nullptr);
    world.set_max_object(1);
    int const              id     = world.insert_shot(0, false, .5, form);
    auto const             ticket = world.slot_ticket(id);
    StgIntersectionManager manager(640, 480);
    manager.world = &world;
    manager.add_target(
      collision::Circle{10, 20, 1},
      {static_cast<unsigned>(id),
       ticket.generation,
       collision::OwnerKind::world_shot,
       collision::TargetType::enemy_shot}
    );
    manager.run_frame_step();
    check(!world.shot_extras().contacts.find(id));
    world.hit_target(id, true);
    retained = *world.shot_extras().contacts.find(id);
    ShotView old(world, id);
    old.set_x_value(12.5);
    old.set_y_value(31.);
    old.set_damage(7.);
    old.set_spell_factor(true);
    old.set_erase_shot(true);
    check(retained->is_valid_graze() && retained->get_position_x() == 12.5);
    world.delete_object(id);
    world.compact_motion_bodies();
    check(world.insert_shot(0, false, .5, form) == id && !world.matches_generation(id, ticket));
    ShotView current(world, id);
    current.set_x_value(-1.);
    current.set_y_value(-2.);
    current.set_damage(9.);
    current.set_spell_factor(false);
    current.set_erase_shot(false);
    engine::runtime::ScriptClientBase client(engine::runtime::ClientServices{});
    client.set_source(std::string("let a=0;"));
    client.compile_source_unit();
    check(!client.is_error());
    auto payload = ShotContact::graze_payload(client, std::array{retained});
    check(payload[0].as_real() == 1 && payload[1].length_as_array() == 1 && payload[2].length_as_array() == 1);
    auto xy = payload[2].index_as_array(0);
    check(
      payload[1].index_as_array(0).as_real() == id
      && xy.index_as_array(0).as_real() == 12.5
      && xy.index_as_array(1).as_real() == 31.
    );
    retained->handle_intersection({}, {});
    check(!retained->is_valid_graze() && retained->get_damage() == 7.);
    check(retained->get_position_x() == 12.5 && retained->get_position_y() == 31.);
    check(retained->is_spell_factor() && retained->is_erase_shot());
    check(current.get_damage() == 9.);
    world.hit_target(id, true);
    retained = *world.shot_extras().contacts.find(id);
  }
  check(!retained->is_valid_graze() && retained->get_damage() == 9.);
}

template<class T>
struct RegistryProbe: T {
  RegistryProbe(): T(nullptr) {}

  auto functions(std::size_t count) const {
    check(this->func_.size() >= count);
    return ranges::count_if(std::span(this->func_).last(count), [](auto const& fn) { return !fn.literal; });
  }

  void dump(char const* surface, unsigned count) const {
    check(this->func_.size() >= count);
    auto start = this->func_.size() - count;
    for (unsigned i = 0; i < count; ++i) {
      auto const& fn = this->func_[start + i];
      std::print(
        "{},{:d},{},{:d},{:d},{:d},{:d},{:d},{:d},{:d},{:d}\n",
        surface,
        i,
        std::string_view(fn.name),
        fn.arguments,
        static_cast<int>(fn.leaf),
        static_cast<unsigned>(fn.numeric),
        static_cast<int>(fn.direct != nullptr),
        static_cast<int>(fn.literal),
        fn.number,
        static_cast<unsigned>(fn.return_kind),
        static_cast<unsigned>(fn.dialects)
      );
    }
  }
};

void stage_bindings() {
  engine::runtime::VfsHost files(
    engine::utility::PathProperty::get_unique(engine::utility::PathProperty::module_directory())
  );
  check(!files.closed() && files.idle());
  game::Services device;
  device.client.files             = &files;
  device.client.hooks.object_leaf = game::object_leaf;
  device.client.error.emplace([](std::wstring const& text) {
    std::print(std::cerr, "{}\n", engine::text::to_utf8(text).value_or("<invalid UTF-16>"));
  });
  game::SessionScope scope(device);
  using namespace engine::script;

  struct Stage: StgStageScript {
    Stage(): StgStageScript(nullptr) {}

    auto const& entries() const { return func_; }
  } stage;

  constexpr auto managed = game::ManagedScript::bindings;
  static_assert(managed.size() == 13);
  auto has_direct = [](auto const& entry) { return entry.direct != nullptr; };
  check(has_direct(managed[6]) && !has_direct(managed[7]) && managed[7].return_kind == engine::script::Kind::empty);
  check(!managed[0].leaf && !managed[11].leaf && !managed[12].leaf);
  check(RegistryProbe<StgControlScript>{}.functions(103) == 50);
  check(RegistryProbe<StgPackageScript>{}.functions(16) == 12);
  check(RegistryProbe<StgStageShotScript>{}.functions(4) == 1);
  check(RegistryProbe<StgStagePlayerScript>{}.functions(16) == 12);
  auto const& entries   = stage.entries();
  auto const  first     = entries.size() - 269;
  auto const  stage_fns = std::span(entries).subspan(first, 187);
  check(
    ranges::is_sorted(stage_fns, {}, &engine::script::NativeFunction::name)
    && ranges::any_of(stage_fns, [](auto const& fn) { return fn.name == "SaveCommonDataAreaToReplayFile"; })
  );
  check(entries[first + 187].name == "SCREEN_WIDTH" && entries[first + 187].number == 640);
  unsigned numeric = 0, patterns = 0;
  for (auto const& fn: std::span(entries).subspan(first, 187)) {
    if (fn.numeric != NumericBinding::none) {
      ++numeric;
      check(fn.leaf && !fn.direct);
    }
    if (fn.name.starts_with("ObjMove_AddPattern")) {
      ++patterns;
      check(fn.leaf && fn.direct);
    }
    if (fn.name == "ObjEnemyBossScene_GetInfo" || fn.name == "ObjCol_IsIntersected")
      check(fn.leaf && !fn.direct && fn.return_kind == engine::script::Kind::empty);
    if (
      fn.name == "ObjEnemy_SetIntersectionCircleToShot"
      || fn.name == "ObjShot_SetIntersectionCircleA1"
      || fn.name == "ObjMove_SetPosition"
      || fn.name == "IsPermitPlayerShot"
    )
      check(fn.direct);
  }
  check(numeric == 11 && patterns == 7);
  auto const path = fs::absolute("stage_bindings.dat");
  test_files::write(path, "ArchiveFile" + std::string(9, '\0'));
  stage.set_source(std::string("let a = 0;"));
  stage.compile_source_unit();
  check(!stage.is_error());
  auto key = stage.create_string_value(path.wstring());
  check(stage.Func_AddArchiveFile(key));
  auto version = files.epoch();
  check(stage.Func_AddArchiveFile(key) && files.epoch() == version);
  files.unmount(engine::io::utf8_path(path.wstring()));
  check(!files.mounted(engine::io::utf8_path(path.wstring())));
  check(stage.Func_AddArchiveFile(key) && files.mounted(engine::io::utf8_path(path.wstring())));
  files.unmount(engine::io::utf8_path(path.wstring()));
  check(!files.mounted(engine::io::utf8_path(path.wstring())) && fs::remove(path));
  check(!stage.Func_AddArchiveFile(key));
  std::shared_ptr<StgStageScriptObjectManager> world = std::make_unique<StgStageScriptObjectManager>(nullptr);
  world->set_max_object(4);
  stage.set_object_manager(world);
  auto id = world->insert_shot(0, true, .5);
  stage.Func_ObjMove_SetPosition({id, 1.25, -4.5});
  check(stage.Func_ObjMove_GetX(id) == 1.25 && stage.Func_ObjMove_GetY(id) == -4.5);
  stage.Func_ObjShot_SetDamage({id, 2.75});
  check(ShotView(*world.get(), id).get_damage() == 2.75);
  check(stage.ObjShot_GetDamageReductionRate(id) == 0.);
  stage.ObjShot_SetDamageReductionRate(id, 1.);
  check(stage.ObjShot_GetDamageReductionRate(id) == 1.);
  stage.ObjShot_SetDamageReductionRate(id, 0.5);
  check(stage.ObjShot_GetDamageReductionRate(id) == 0.5);
  check(stage.ObjShot_GetDamageReductionRate(-1) == 0.);
  {
    auto contact = std::static_pointer_cast<game::ShotContact>(world->hit_target(id, true));
    check(contact != nullptr && contact->get_damage_reduction_rate() == 0.5);
    contact->retire();
    check(contact->get_damage_reduction_rate() == 0.5);
  }
  {
    engine::stg::EnemyCore core{};
    core.life             = 100.;
    core.rate_damage_shot = 100.;
    core.apply_hit(engine::stg::EnemyCore::Hit::shot, {.amount = 10., .shot_data_id = -1, .reduction_rate = 1.});
    core.apply_hit(engine::stg::EnemyCore::Hit::shot, {.amount = 10., .shot_data_id = -1, .reduction_rate = 1.});
    core.apply_hit(engine::stg::EnemyCore::Hit::shot, {.amount = 10., .shot_data_id = -1, .reduction_rate = 1.});
    check(core.intersected_player_shot_count == 3);
    check(std::abs(core.life - (100. - 10. - 5. - 10. / 3.)) < 1e-9);
    core.begin_frame();
    check(core.intersected_player_shot_count == 0);
    core.apply_hit(engine::stg::EnemyCore::Hit::shot, {.amount = 10., .shot_data_id = -1, .reduction_rate = 1.});
    check(std::abs(core.life - (100. - 10. - 5. - 10. / 3. - 10.)) < 1e-9);

    engine::stg::EnemyCore base{};
    base.life             = 100.;
    base.rate_damage_shot = 100.;
    base.apply_hit(engine::stg::EnemyCore::Hit::shot, {.amount = 10., .shot_data_id = -1, .reduction_rate = 0.});
    base.apply_hit(engine::stg::EnemyCore::Hit::shot, {.amount = 10., .shot_data_id = -1, .reduction_rate = 0.});
    base.apply_hit(engine::stg::EnemyCore::Hit::shot, {.amount = 10., .shot_data_id = -1, .reduction_rate = 0.});
    check(base.life == 70.);
  }
  {
    auto saved_dialect    = device.client.dialect;
    device.client.dialect = engine::script::DialectProfile::ph3sx_default();
    Stage sx_stage;
    sx_stage.set_object_manager(world);
    auto sx_id = world->insert_shot(0, true, .5);
    sx_stage.set_source(
      std::string(
        "let r = 0.0; @Initialize { ObjShot_SetDamageReductionRate("
        + std::to_string(sx_id)
        + ", 0.75); r = ObjShot_GetDamageReductionRate("
        + std::to_string(sx_id)
        + "); SetScriptResult(r); }"
      )
    );
    check(sx_stage.compile_source_unit() && !sx_stage.is_error());
    check(sx_stage.run_script("Initialize") && sx_stage.get_result_value().as_real() == 0.75);
    device.client.dialect = saved_dialect;
  }
  {
    auto saved_dialect    = device.client.dialect;
    device.client.dialect = engine::script::DialectProfile::ph3_woo_default();
    Stage woo_stage;
    woo_stage.set_object_manager(world);
    auto woo_id = world->insert_shot(0, true, .5);
    woo_stage.set_source(
      std::string(
        "let r = 0; @Initialize { ObjShot_SetDamageReductionRate("
        + std::to_string(woo_id)
        + ", 0.25); r = ObjShot_GetDamageReductionRate("
        + std::to_string(woo_id)
        + "); SetScriptResult(r); }"
      )
    );
    check(woo_stage.compile_source_unit() && !woo_stage.is_error());
    check(woo_stage.run_script("Initialize") && woo_stage.get_result_value().as_real() == 0.25);
    device.client.dialect = saved_dialect;
  }
  {
    auto const saved_dialect = device.client.dialect;
    using engine::script::DialectProfile;
    for (auto profile:
         {DialectProfile::ph3_woo_default(), DialectProfile::ph3sx_default(), DialectProfile::zlabel_default()}) {
      device.client.dialect = profile;
      Stage shadow;
      shadow.set_object_manager(world);
      shadow.set_source(
        std::string{"@Initialize { SetScriptResult(ObjShot_GetDamageReductionRate(3)); } "
                    "function ObjShot_GetDamageReductionRate(x) { return x + 7; }"}
      );
      check(shadow.compile_source_unit() && shadow.run_script("Initialize"));
      check(shadow.get_result_value().as_real() == 10);
      Stage duplicate;
      duplicate.set_object_manager(world);
      duplicate.set_source(std::string{"function Obj_IsDeleted(x) { return false; }"});
      check(!duplicate.compile_source_unit());
    }
    device.client.dialect = saved_dialect;
  }
}

void reservation_lifetime() {
  StgStageScriptObjectManager world(nullptr);
  world.set_max_object(3);
  auto parent = world.insert_shot(0, true, .5);
  auto child  = world.insert_shot(0, false, .5);
  auto pin    = world.retain_item(parent);
  ShotView(world, parent).add_shot(5, child, 0, 0);
  world.delete_object(parent);
  check(world.is_shot_slot(child));
  world.drop_item(parent, pin);
  world.compact_motion_bodies();
  check(world.is_shot_slot(child));  // active-list pin still owns the parent
  world.clear_object();
  parent = world.insert_shot(0, false, .5);
  child  = world.insert_shot(0, false, .5);
  pin    = world.retain_item(parent);
  ShotView(world, parent).add_shot(0, child, 0, 0);
  world.delete_object(parent);
  check(world.is_shot_slot(child));
  world.drop_item(parent, pin);
  world.compact_motion_bodies();
  check(!world.is_shot_slot(child));
  world.clear_object();
  parent = world.insert_shot(0, false, .5);
  child  = world.insert_shot(0, false, .5);
  ShotView p(world, parent);
  p.add_shot(0, child, 0, 0);
  world.delete_object(child);
  auto skip = world.insert_shot(0, false, .5);
  world.delete_object(skip);
  check(world.insert_shot(0, false, .5) == child);
  p.set_automatic_deletion(false);
  p.run_frame_step();
  check(!ShotView(world, child).is_active());
  p.add_shot(2, child, 0, 0);
  world.delete_object(child);
  skip = world.insert_shot(0, false, .5);
  world.delete_object(skip);
  check(world.insert_shot(0, false, .5) == child);
  world.delete_object(parent);
  check(world.is_shot_slot(child));
}

struct LoadTest final: game::ManagedScript {
  explicit LoadTest(engine::runtime::ClientServices api = game::context().client): game::ManagedScript(api) {
    type_script_ = 0;
  }

  void enable_main_thread() {
    common_data_manager_ =
      std::make_unique<engine::runtime::ScriptCommonDataManager>(engine::runtime::client_thread_id());
  }

  void extra() { add_function("TestRand", Func_Rand, 2); }

  auto* vm() { return machine_; }

  bool starting() const { return starting_.load(std::memory_order_acquire); }
};

struct LoadManager final: game::ScriptManager {
  engine::runtime::ClientServices api = game::context().client;

  LoadManager() {
    make.emplace([this](int type) { return make_script(type); });
  }

  std::shared_ptr<game::ManagedScript> make_script(int) {
    auto child = std::make_unique<LoadTest>(api);
    child->set_script_manager(this);
    return child;
  }
};

void loading_contract() {
  auto root = fs::path(engine::utility::PathProperty::get_module_directory())
            / ("load-contract-" + std::to_string(Clock::now().time_since_epoch().count()));
  check(fs::create_directory(root));
  engine::runtime::VfsHost files(
    engine::utility::PathProperty::get_unique(engine::utility::PathProperty::module_directory())
  );
  check(!files.closed() && files.idle());
  game::Services device;
  device.client.files             = &files;
  device.client.hooks.object_leaf = game::object_leaf;
  device.client.error.emplace([](std::wstring const& text) {
    std::print(std::cerr, "{}\n", engine::text::to_utf8(text).value_or("<invalid UTF-16>"));
  });
  game::SessionScope scope(device);
  LoadManager        manager;
  auto               a = root / "a.dnh", b = root / "b.dnh", inc = root / "inc.txt";
  test_files::write(b, "@Initialize {SetScriptResult(42);}\n");
  test_files::write(
    a,
    "@Loading {SetCommonData(\"bg\",1);let id=LoadScriptInThread(\""
      + b.generic_string()
      + "\" );StartScript(id);SetScriptResult(GetScriptResult(id));}\n"
  );
  auto first = manager.make_script(0);
  check(!first->request_event(1).has_data());
  static_cast<LoadTest*>(first.get())->enable_main_thread();
  auto* common = first->get_common_data_manager();
  check(common->exclusive_main_thread());
  {
    // The queued script cannot complete its SetCommonData while we hold this lock.
    std::scoped_lock guard(common->get_lock());
    manager.load_script_in_thread(a.wstring(), first);
    check(!common->exclusive_main_thread());
  }
  files.wait();
  check(common->exclusive_main_thread());
  if (manager.is_error())
    std::print(std::cerr, "{}\n", engine::text::to_utf8(manager.load_error()).value_or("<invalid UTF-16>"));
  check(common->get_data("")->get_value("bg").as_real() == 1);
  check(!manager.is_error() && first->is_load() && first->get_result_value().as_real() == 42);
  test_files::write(b, "@Initialize {RaiseError(\"init failure\");}\n");
  auto        failing = manager.make_script(0);
  auto        bad_id  = manager.load_script_file(b.wstring(), failing);
  std::thread init([&] { manager.start_loaded_script(bad_id); });
  init.join();
  check(failing->is_error() && failing->error_message_text().contains(L"init failure"));
  check(manager.is_error() && !static_cast<LoadTest*>(failing.get())->starting());
  for (int bad: {-1, INT_MAX}) { check(!first->set_argument_value({}, bad)); }
  auto       data = common->get_data(common->get_default_area_name());
  std::array pair{1., 2.};
  auto       values = first->create_real_array_value(pair);
  data->set_value("key", values);
  pair[1]   = 9.;
  auto next = first->create_real_array_value(pair);
  check(next.index_as_array(1).as_real() == 9. && values.index_as_array(1).as_real() == 2.);
  auto* types = engine::runtime::ScriptClientBase::get_default_script_type_manager();
  check(types->get_array_type(types->get_char_type()) == types->get_string_type());
  for (auto* element: {types->get_real_type(), types->get_boolean_type(), types->get_string_type()}) {
    auto* cached = types->get_array_type(element);
    check(cached && types->get_array_type(element) == cached && types->get_array_type(cached) != cached);
  }
  std::thread reader([&] {
    for (int i = 0; i < 1000; ++i) {
      auto value = data->get_value("key");
      check(value.index_as_array(1).as_real() == 2.);
      value.unique();
    }
  });
  for (int i = 0; i < 1000; ++i) data->set_value("key", values);
  reader.join();
  auto worker = manager.make_script(0);
  worker->set_source(std::string("@Loading {SetScriptResult(rand(0,1));}"));
  worker->compile_source_unit();
  std::thread denied([&] { check(!worker->run_script("Loading") && worker->is_error()); });
  denied.join();
  check(!worker->get_result_value().has_data() && static_cast<LoadTest*>(worker.get())->vm()->get_error());
  auto write = [&](fs::path const& p, char16_t digit) {
    std::u16string content = u"\ufefflet x=";
    content               += digit;
    content               += u";\n";
    test_files::write(p, std::as_bytes(std::span(content)));
  };
  write(inc, u'1');
  auto stamp = fs::last_write_time(inc);
  test_files::write(a, "#include \"./inc.txt\"\n@Initialize {SetScriptResult(x);}\n");
  std::shared_ptr<engine::runtime::ScriptEngineCache> cache   = std::make_unique<engine::runtime::ScriptEngineCache>();
  auto                                                compile = [&](bool extra, double expected, bool hit = false) {
    LoadTest script;
    if (extra) script.extra();
    script.set_script_engine_cache(cache);
    script.set_source_from_file(a.wstring());
    check((script.compiled_engine()->compiled_engine() != NULL) == hit);
    script.compile_source_unit();
    script.run_script("Initialize");
    check(script.get_result_value().as_real() == expected);
    return script.compiled_engine();
  };
  auto old = compile(false, 1.);
  check(compile(false, 1., true) == old);
  check(compile(true, 1.) != old);
  auto temp = root / "replacement";
  write(temp, u'2');
  fs::last_write_time(temp, stamp);
  auto                          length = static_cast<unsigned>(fs::file_size(inc));
  auto                          key    = engine::utility::PathProperty::get_unique(engine::io::utf8_path(inc.native()));
  engine::runtime::IncludeBatch inspect;
  check(files.cached(key, length, inspect).has_value());
  check(engine::io::replace(temp.native(), inc.native()).has_value());
  check(!files.cached(key, length, inspect));
  auto changed = compile(true, 2.);
  check(compile(true, 2., true) == changed);
  auto original_time = fs::last_write_time(a);
  test_files::write(temp, "#include \"./inc.txt\"\n@Initialize {SetScriptResult(3);}\n");
  fs::last_write_time(temp, original_time);
  check(fs::file_size(temp) == fs::file_size(a));
  check(engine::io::replace(temp.native(), a.native()).has_value());
  compile(true, 3.);
  files.shutdown();
  fs::remove_all(root);
}

void lifetime() {
  StgMoveObject escaped(nullptr);
  escaped.set_position_x(15.);
  escaped.set_speed_value(3.);
  StgComponent<StgHitboxes> extra;
  {
    StgComponent<StgHitboxes>::Store table;
    extra.bind_store(table, 37);
    extra.require_state().circles.resize(1);
    MotionDomain domain;
    escaped.bind_motion(domain, 3, true);
    check(escaped.is_bound_to_slot());
    escaped.set_direction_angle(0.);
    escaped.get_pattern()->apply_movement();
    check(escaped.get_position_x() == 18.);
    StgMovePattern xy(&escaped, StgMovePattern::TYPE_XY);
    xy.set_speed_x(2.);
    xy.set_speed_y(1.);
    escaped.queue_pattern(0, xy);
    escaped.get_pattern()->set_acceleration_x(1.);
    escaped.stage_move();
    check(escaped.get_position_x() == 21. && escaped.get_position_y() == 1. && escaped.speed_value() == std::sqrt(10.));
    {
      StgMoveObject short_lived(nullptr);
      short_lived.bind_motion(domain, 6, true);
      short_lived.set_speed_value(17.);
      check(short_lived.speed_value() == 17.);
      short_lived.queue_pattern(4, xy);
      check(domain.plans.pending(6));
      short_lived.set_speed_value(19.);
      check(short_lived.speed_value() == 19.);
    }
    check(!domain.plans.pending(6));
    StgMoveObject reused(nullptr);
    reused.bind_motion(domain, 6, true);
    reused.set_speed_value(9.);
    check(reused.speed_value() == 9.);
    StgMoveObject replacement(nullptr);
    replacement.bind_motion(domain, 6, true);
    check(!reused.is_bound_to_slot() && reused.speed_value() == 9.);
    reused.bind_motion(domain, 7, true);
    reused.bind_motion(domain, 8, true);
    check(reused.is_bound_to_slot() && reused.speed_value() == 9.);
    StgMovePattern polar(&reused, StgMovePattern::TYPE_ANGLE);
    polar.set_speed_value(1.);
    reused.queue_pattern(1, polar);
    reused.queue_pattern(1, xy);
    reused.stage_move();
    check(reused.get_position_x() == 9.);
    reused.stage_move();
    check(reused.get_position_x() == 11. && reused.get_position_y() == 1. && !domain.plans.pending(8));
  }
  check(!escaped.is_bound_to_slot() && escaped.get_position_x() == 21. && extra.require_state().circles.size() == 1);
  escaped.get_pattern()->apply_movement();
  check(escaped.get_position_x() == 25.);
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
  game::Services api;
  api.plan = plan;
  api.jobs = &jobs;
  game::SessionScope scope(api);
  Scene              scene(4096);
  for (std::size_t i = 0; i < scene.shots.size(); ++i) {
    auto& b = scene.state[i];
    static_cast<Ball*>(scene.shots[i].get())->place(b.x, b.y, 3.);
  }
  for (unsigned rows: {1u, 2u, 8u, 16u, 32u, 64u, 128u}) {
    std::vector<int> expected;
    for (auto pitch: {0., 21., 32.}) {
      collision::Frame frame({640, 480}, pitch);
      for (unsigned i = 0; i < rows; ++i) {
        auto& c = static_cast<Ball*>(scene.probes[i % scene.probes.size()].get())->get_circle();
        check(frame.push_circle(player_enemy, collision::Side::a, {c.x_value(), c.y_value(), c.get_r()}, {i}).valid());
      }
      for (Id i = 0; i < scene.state.size(); ++i) {
        auto const& b = scene.state[i];
        check(frame.push_circle(player_enemy, collision::Side::b, {b.x, b.y, 3.}, {i}).valid());
      }
      std::vector<double> times;
      for (int r = 0; r < (bench ? 33 : 2); ++r) {
        auto& seen = scene.observer->seen;
        seen.clear();
        auto t = Clock::now();
        frame.run(player_enemy, plan, [&](auto, auto shot) { seen.push_back(static_cast<int>(shot.id)); }, [](auto) {
          return true;
        }, [] { return 0; });
        if (r) times.push_back(chrono::duration<double, std::micro>(Clock::now() - t).count());
        if (expected.empty()) expected = seen;
        check(!expected.empty() && expected == seen);
      }
      ranges::sort(times);
      std::print("query {:d} {:.0f} {:.3f}\n", rows, pitch, times[times.size() / 2]);
    }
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
      l.x[j] = p.x[j] = static_cast<double>(rng() % 384);
      l.y[j] = p.y[j] = static_cast<double>(rng() % 448);
      l.vx[j] = p.speed[j] = .125;
      l.vy[j]              = -.125;
      l.ax[j] = p.accel[j] = i % 2 ? .125 : -.125;
      l.ay[j]              = -l.ax[j];
      l.limit_x[j] = p.limit[j] = i % 2 ? .25 : -.25;
      l.limit_y[j]              = -l.limit_x[j];
      p.degrees[j]              = static_cast<double>(rng()) * 0x1p-32 * 360.;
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
        t.times[0].push_back(chrono::duration<double, std::micro>(split - start).count());
        t.times[1].push_back(chrono::duration<double, std::micro>(end - split).count());
      }
    }
    auto const& ref = trials.front();
    for (auto const& t: trials) {
      check(ranges::equal(std::as_bytes(std::span{ref.xy}), std::as_bytes(std::span{t.xy})));
      check(ranges::equal(std::as_bytes(std::span{ref.polar}), std::as_bytes(std::span{t.polar})));
      check(ref.a == t.a && ref.b == t.b);
    }
  }
  for (auto& t: trials) {
    std::print("semantic_us {:d} {}", n, engine::simd::name(t.plan.level()).data());
    for (auto& times: t.times) {
      ranges::sort(times);
      std::print(" {:.3f}", times[samples / 2]);
    }
    std::println();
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
      auto const   x = 32. + static_cast<double>(rng() % 320), y = 32. + static_cast<double>(rng() % 384);
      auto const   bits  = rng();
      double const angle = shared ? static_cast<double>(bits % 360) : static_cast<double>(bits) * 0x1p-32 * 360.;
      [[maybe_unused]] auto const priority = rng();  // priority in density()
      auto const                  k = i / 2 / capacity, j = i / 2 % capacity;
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
          t.samples[i].push_back(chrono::duration<double, std::micro>(stamps[i + 1] - stamps[i]).count());
      check(ranges::equal(std::as_bytes(std::span{t.direct}), std::as_bytes(std::span{t.constant})));
    }
    auto const& ref = *trials.front();
    for (auto& t: trials) {
      check(ranges::equal(std::as_bytes(std::span{ref.direct}), std::as_bytes(std::span{t->direct})));
      check(ranges::equal(std::as_bytes(std::span{ref.xy}), std::as_bytes(std::span{t->xy})));
      for (auto h: t->order) {
        auto const k = h.id / 2 / capacity, j = h.id / 2 % capacity;
        auto const lane = t->pool.result(*t->pool.slot(h));
        check(lane.x == (h.id % 2 ? ref.direct[k].x[j] : ref.xy[k].x[j]));
        check(lane.y == (h.id % 2 ? ref.direct[k].y[j] : ref.xy[k].y[j]));
      }
    }
  }
  for (auto& t: trials) {
    std::print(
      "kernels_us {:d} {} {}", n, shared ? "shared" : "continuous", engine::simd::name(t->plan.level()).data()
    );
    for (auto& series: t->samples) {
      ranges::sort(series);
      std::print(" {:.3f}", series[series.size() / 2]);
    }
    std::println();
  }
}
}  // namespace

auto main(int argc, char** argv) -> int {
  auto const                              arguments = engine::platform::normalize_arguments(argc, argv);
  std::span<std::string_view const> const options{arguments};
  if (options.size() > 1 && options[1] == "--stg-registry") {
    std::println("surface,index,name,arity,leaf,numeric,direct,literal,value,kind,dialects");
    RegistryProbe<StgControlScript>{}.dump("Control", 103);
    RegistryProbe<StgPackageScript>{}.dump("Package", 16);
    RegistryProbe<StgStageScript>{}.dump("Stage", 269);
    RegistryProbe<StgStageSystemScript>{}.dump("StageSystem", 1);
    RegistryProbe<StgStageItemScript>{}.dump("StageItem", 3);
    RegistryProbe<StgStageShotScript>{}.dump("StageShot", 4);
    RegistryProbe<StgStagePlayerScript>{}.dump("StagePlayer", 16);
    return 0;
  }
  if (options.size() > 1 && options[1] == "--kernels") {
    [[maybe_unused]] auto const policy = engine::jobs::apply_performance_qos();
    std::println("kernels_us count angles tier coast polar constant_speed select run_selected");
    for (Id n: {4096u, 16384u})
      for (bool shared: {true, false}) kernels(n, shared);
    std::println("semantic_us count_per_kind tier linear polar");
    for (Id n: {4096u, 16384u}) semantic(n, 201);
    return 0;
  }
  semantic(512, 2);
  storage();
  resident();
  directions();
  stage_bindings();
  reservation_lifetime();
  loading_contract();
  lifetime();
  using enum engine::world::Beam;
  enemy_points();
  relative_targets();
  erase_targets();
  retirement_frame();
  for (auto form: {normal, loose, straight, curve}) retained_contact(form);
  for (auto form: {loose, straight, curve}) laser_motion(form);
  engine::jobs::JobSystem jobs;
  check(static_cast<bool>(jobs.start()));
  {
    game::Services api;
    api.plan = {};
    api.jobs = &jobs;
    game::SessionScope scope(api);
    callbacks();
  }
  schedule(jobs);
  queries(jobs, options.size() > 1);
  for (Id n: {4096u, 16384u}) density(n, jobs, options.size() > 1 && options[1] == "--bench" ? 201 : 2);
}
