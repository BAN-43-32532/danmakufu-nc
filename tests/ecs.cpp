#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <StgSystem.hpp>

import std;
import dnc.engine.session;
import dnc.engine.image;
import dnc.engine.preload;
import dnc.engine.ecs;
import dnc.engine.collision;
import dnc.engine.stg.game;
import dnc.engine.math;
#undef GetObject
namespace game=engine::stg::game;
namespace collision=engine::collision;
using DxSoundObject=engine::dx::Sound;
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
using Clock   = std::chrono::steady_clock;
using Target = std::shared_ptr<StgIntersectionTarget>;
using Targets = std::vector<Target>;
using enum collision::Channel;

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

  void place(double x, double y, double r) {
    game::DxCircle c(x, y, r);
    SetCircle(c);
  }
};

struct Beam: StgIntersectionTarget_Line {};

struct Observer: StgIntersectionObject {
  std::vector<int> seen;
  Ball*            change{};

  void Intersect(Target, Target other) override {
    seen.push_back(static_cast<Ball*>(other.get())->id);
    if (change) {
      change->place(10, 10, 1);
      change = nullptr;
    }
  }
};

void callbacks() {
  struct Silent:StgIntersectionObject{void Intersect(Target,Target)override{}};
  std::shared_ptr<Silent> silent=std::make_unique<Silent>();
  StgIntersectionManager manager(640,480);
  std::shared_ptr<Observer> observer=std::make_unique<Observer>();
  auto* q=new Ball(-1);
  q->SetObject(std::weak_ptr<Observer>(observer));
  q->SetTargetType(StgIntersectionTarget::TYPE_PLAYER);
  q->place(10,10,2);
  manager.AddTarget(Target(q));
  for(int i=0;i<300;++i){
    auto* ball=new Ball(i);
    ball->place(i%2?30:10,10,1);
    ball->SetTargetType(StgIntersectionTarget::TYPE_ENEMY_SHOT);
    if(i==1)observer->change=ball;
    ball->SetObject(std::weak_ptr<Silent>(silent));
    manager.AddTarget(Target(ball));
  }
  manager.Work();
  check(observer->seen.size()==151 && observer->seen[1]==1 && observer->seen.back()==298);
  auto* line=new Beam();
  game::DxWidthLine segment(0,10,20,10,1);
  line->SetLine(segment);
  line->SetObject(std::weak_ptr<Observer>(observer));
  line->SetTargetType(StgIntersectionTarget::TYPE_ENEMY_SHOT);
  manager.AddTarget(Target(line));
  observer->seen.clear();
  for(int i=0;i<300;++i){
    auto* ball=new Ball(i);
    ball->place(i%2&&i!=1?90:10,10,1);
    ball->SetTargetType(StgIntersectionTarget::TYPE_PLAYER);
    ball->SetObject(std::weak_ptr<Silent>(silent));
    manager.AddTarget(Target(ball));
  }
  manager.Work();
  check(observer->seen.size()==151 && observer->seen.front()==0 && observer->seen.back()==298);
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
  Targets left, right;
  std::size_t count{};
  struct Cell {Targets players, shots;};
  std::vector<Cell> cells{341};
  Targets parents_a, parents_b;

  void insert(Target const& t,bool player){
    auto& c=static_cast<Ball*>(t.get())->GetCircle();
    double x=-100.,y=-100.,size=840.;
    unsigned node=0;
    for(int level=0;level<4;++level){
      size*=.5;
      bool east=int(c.GetX()-c.GetR())>=x+size;
      bool south=int(c.GetY()-c.GetR())>=y+size;
      if(east!=(int(c.GetX()+c.GetR())>=x+size)||south!=(int(c.GetY()+c.GetR())>=y+size))break;
      node=node*4+1+unsigned(east)+2*unsigned(south);
      if(east)x+=size;
      if(south)y+=size;
    }
    (player?cells[node].players:cells[node].shots).push_back(t);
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
    if (first >= int(cells.size())) return;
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
    for(auto& cell:cells){cell.players.clear();cell.shots.clear();}
    for (std::size_t i = 0; i < count; ++i) {
      Target a = left[i], b = right[i];
      left[i]  = NULL;
      right[i] = NULL;
      auto const ca=static_cast<Ball*>(a.get())->GetCircle(),cb=static_cast<Ball*>(b.get())->GetCircle();
      if (!collision::intersect(collision::Circle{ca.x,ca.y,ca.radius},collision::Circle{cb.x,cb.y,cb.radius})) continue;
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
  collision::Frame frame{{640,480}};
  Targets                          shots, probes;
  std::shared_ptr<Observer>  observer = std::make_unique<Observer>();
  std::vector<Body>                state;
  std::vector<Id>                  priorities, draw;
  std::vector<std::list<Id>>       buckets{101};

  explicit Scene(Id n): state(n), priorities(n), draw(n) {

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
      b->SetObject(std::weak_ptr<Observer>(observer));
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
    for (auto& q:probes){
      if(old)space.insert(q,true);
      else{
        auto& c=static_cast<Ball*>(q.get())->GetCircle();
        check(frame.push_circle(player_enemy,collision::Side::a,{c.GetX(),c.GetY(),c.GetR()},{}).valid());
      }
    }
    for(Id i=0;i<shots.size();++i){
      if(old){
        static_cast<Ball*>(shots[i].get())->place(state[i].x,state[i].y,3.);
        space.insert(shots[i],false);
      }else{
        auto b=moves.result(*moves.slot(handles[i]));
        check(frame.push_circle(player_enemy,collision::Side::b,{b.x,b.y,3.},{i}).valid());
      }
    }
    if(old)space.original();
    else{
      frame.run(player_enemy,plan,[&](auto,auto shot){observer->seen.push_back(int(shot.id));},
          [](auto){return true;},[]{return 0;});
      frame.clear();
    }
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
      game::Services api; api.plan=plans[j]; api.jobs=&jobs; game::SessionScope scope(api);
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

void enemy_points() {
  struct Enemy final : StgEnemyObject {
    Enemy() : StgEnemyObject(nullptr) { idObject_ = 37; }
  };
  StgIntersectionManager manager(640, 480);
  std::shared_ptr<Enemy> enemy = std::make_unique<Enemy>();
  std::weak_ptr<Enemy> weak(enemy);
  auto* ball = new Ball(0);
  ball->place(13, 17, 3);
  ball->SetObject(weak);
  ball->SetTargetType(StgIntersectionTarget::TYPE_ENEMY);
  manager.AddTarget(Target(ball));
  manager.AddEnemyTargetToPlayer({24, 25, 2}, weak);
  manager.AddEnemyTargetToShot({31, 32, 2}, weak);
  manager.AddTarget(collision::Segment({6, 7}, {8, 9}, 1), weak,
                    StgIntersectionTarget::TYPE_ENEMY, collision::enemy_to_shot);
  auto const& points = *manager.GetAllEnemyTargetPoint();
  check(points.empty());
  manager.Work();
  auto& visible = *manager.GetAllEnemyTargetPoint();
  check(visible.size() == 2 && visible[0].GetObjectID() == 37 && visible[1].GetObjectID() == 37);
  check(visible[0].GetPoint().x == 13 && visible[1].GetPoint().y == 32);
  manager.AddEnemyTargetToPlayer({1, 1, 2}, weak);
  check(visible.size() == 2);
  manager.Work();
  check(visible.empty());
}

void retained_contact(engine::world::Beam form) {
  std::shared_ptr<ShotContact> retained;
  {
    StgStageScriptObjectManager world(nullptr);
    world.SetMaxObject(1);
    const int id = world.insert_shot(0, false, .5, form);
    const auto ticket = world.Ticket(id);
    StgIntersectionManager manager(640,480);
    manager.world=&world;
    manager.AddTarget(collision::Circle{10,20,1},{unsigned(id),ticket.generation,collision::OwnerKind::world_shot,collision::TargetType::enemy_shot});
    manager.Work();
    check(!world.Extras().contacts.find(id));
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
    gstd::ScriptClientBase client;
    client.SetSource(std::string("let a=0;"));
    client.Compile();
    auto payload=ShotContact::GrazePayload(client,std::array{retained});
    check(payload[0].as_real()==1 && payload[1].length_as_array()==1 && payload[2].length_as_array()==1);
    auto xy=payload[2].index_as_array(0);
    check(payload[1].index_as_array(0).as_real()==id && xy.index_as_array(0).as_real()==12.5 && xy.index_as_array(1).as_real()==31.);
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

template<class T>
struct RegistryProbe : T {
  RegistryProbe() : T(nullptr) {}
  auto functions(std::size_t count) const {
    check(this->func_.size() >= count);
    return std::ranges::count_if(std::span(this->func_).last(count), [](auto const& fn){return !fn.literal;});
  }
  void dump(char const* surface, unsigned count) const {
    check(this->func_.size() >= count);
    auto start = this->func_.size() - count;
    for (unsigned i=0; i<count; ++i) {
      auto const& fn=this->func_[start+i];
      std::printf("%s,%u,%.*s,%u,%d,%u,%d,%d,%d,%u,%u\n", surface, i, int(fn.name.size()), fn.name.data(),
        fn.arguments, int(fn.leaf), unsigned(fn.numeric), int(fn.direct != nullptr), int(fn.literal), fn.number,
        unsigned(fn.return_kind), unsigned(fn.dialects));
    }
  }
};

void stage_bindings() {
  gstd::FileManager files;
  check(files.Initialize());
  game::context().client=gstd::client_services();
  using namespace engine::script;
  struct Stage : StgStageScript {
    Stage() : StgStageScript(nullptr) {}
    auto const& entries() const { return func_; }
  } stage;
  constexpr auto managed = game::ManagedScript::bindings;
  static_assert(managed.size()==13);
  auto has_direct=[](auto const& entry){return entry.direct!=nullptr;};
  check(has_direct(managed[6]) && !has_direct(managed[7]) && managed[7].return_kind == engine::script::Kind::empty);
  check(!managed[0].leaf && !managed[11].leaf && !managed[12].leaf);
  check(RegistryProbe<StgControlScript>{}.functions(103)==50);
  check(RegistryProbe<StgPackageScript>{}.functions(16)==12);
  check(RegistryProbe<StgStageShotScript>{}.functions(4)==1);
  check(RegistryProbe<StgStagePlayerScript>{}.functions(16)==12);
  auto const& entries = stage.entries();
  auto const first = entries.size() - 267;
  check(entries[first].name == "SaveCommonDataAreaToReplayFile");
  check(entries[first + 185].name == "SCREEN_WIDTH" && entries[first + 185].number == 640);
  unsigned numeric = 0, patterns = 0;
  for (auto const& fn : std::span(entries).subspan(first, 185)) {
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
    if (fn.name == "ObjEnemy_SetIntersectionCircleToShot" || fn.name == "ObjShot_SetIntersectionCircleA1" ||
        fn.name == "ObjMove_SetPosition" || fn.name == "IsPermitPlayerShot") check(fn.direct);
  }
  check(numeric == 11 && patterns == 7);
  auto const path = std::filesystem::absolute("stage_bindings.dat");
  std::ofstream(path, std::ios::binary) << "ArchiveFile" << std::string(9, '\0');
  stage.SetSource(std::string("let a = 0;"));
  stage.Compile();
  auto key = stage.CreateStringValue(path.wstring());
  check(stage.Func_AddArchiveFile(key));
  auto version = files.MountEpoch();
  check(stage.Func_AddArchiveFile(key) && files.MountEpoch() == version);
  check(files.RemoveArchiveFile(path.wstring()) && !files.IsArchiveMounted(path.wstring()));
  check(stage.Func_AddArchiveFile(key) && files.IsArchiveMounted(path.wstring()));
  check(files.RemoveArchiveFile(path.wstring()) && std::filesystem::remove(path));
  check(!stage.Func_AddArchiveFile(key));
  std::shared_ptr<StgStageScriptObjectManager> world = std::make_unique<StgStageScriptObjectManager>(nullptr);
  world->SetMaxObject(4);
  stage.SetObjectManager(world);
  auto id = world->insert_shot(0, true, .5);
  stage.Func_ObjMove_SetPosition({id, 1.25, -4.5});
  check(stage.Func_ObjMove_GetX(id) == 1.25 && stage.Func_ObjMove_GetY(id) == -4.5);
  stage.Func_ObjShot_SetDamage({id, 2.75});
  check(ShotView(*world.get(), id).GetDamage() == 2.75);
}

void reservation_lifetime(){
  StgStageScriptObjectManager world(nullptr);
  world.SetMaxObject(3);
  auto parent=world.insert_shot(0,true,.5);
  auto child=world.insert_shot(0,false,.5);
  auto pin=world.RetainItem(parent);
  ShotView(world,parent).AddShot(5,child,0,0);
  world.DeleteObject(parent);
  check(world.Shot(child));
  world.DropItem(parent,pin);
  world.CompactBodies();
  check(world.Shot(child)); // active-list pin still owns the parent
  world.ClearObject();
  parent=world.insert_shot(0,false,.5);
  child=world.insert_shot(0,false,.5);
  pin=world.RetainItem(parent);
  ShotView(world,parent).AddShot(0,child,0,0);
  world.DeleteObject(parent);
  check(world.Shot(child));
  world.DropItem(parent,pin);
  world.CompactBodies();
  check(!world.Shot(child));
  world.ClearObject();
  parent=world.insert_shot(0,false,.5);
  child=world.insert_shot(0,false,.5);
  ShotView p(world,parent);
  p.AddShot(0,child,0,0);
  world.DeleteObject(child);
  auto skip=world.insert_shot(0,false,.5);
  world.DeleteObject(skip);
  check(world.insert_shot(0,false,.5)==child);
  p.SetAutoDelete(false);
  p.Work();
  check(!ShotView(world,child).IsActive());
  p.AddShot(2,child,0,0);
  world.DeleteObject(child);
  skip=world.insert_shot(0,false,.5);world.DeleteObject(skip);
  check(world.insert_shot(0,false,.5)==child);
  world.DeleteObject(parent);
  check(world.Shot(child));
}

struct LoadTest final:game::ManagedScript{
  LoadTest():game::ManagedScript(gstd::client_services()){typeScript_=0;}
  void enable_main_thread() { commonDataManager_ = std::make_unique<gstd::ScriptCommonDataManager>(GetCurrentThreadId()); }
  void extra(){add_function("TestRand",Func_Rand,2);}
  auto* vm(){return machine_;}
  bool starting() const{return starting_.load(std::memory_order_acquire);}
};
struct LoadManager final:game::ScriptManager{
  LoadManager(){make.emplace([this](int type){return Create(type);});}
  std::shared_ptr<game::ManagedScript> Create(int){
    auto child=std::make_unique<LoadTest>();
    child->SetScriptManager(this);
    return child;
  }
};
void loading_contract(){
  namespace fs=std::filesystem;
  auto root=fs::path(gstd::PathProperty::GetModuleDirectory())/("load-contract-"+std::to_string(GetCurrentProcessId()));
  check(fs::create_directory(root));
  gstd::FileManager files;
  check(files.Initialize());
  game::context().client=gstd::client_services();
  LoadManager manager;
  auto a=root/"a.dnh",b=root/"b.dnh",inc=root/"inc.txt";
  std::ofstream(b)<<"@Initialize {SetScriptResult(42);}\n";
  std::ofstream(a)<<"@Loading {SetCommonData(\"bg\",1);let id=LoadScriptInThread(\""<<b.generic_string()<<"\" );StartScript(id);SetScriptResult(GetScriptResult(id));}\n";
  auto first=manager.Create(0);
  check(!first->RequestEvent(1).has_data());
  static_cast<LoadTest*>(first.get())->enable_main_thread();
  auto* common = first->GetCommonDataManager();
  check(common->ExclusiveMainThread());
  {
    // The queued script cannot complete its SetCommonData while we hold this lock.
    std::scoped_lock guard(common->GetLock());
    manager.LoadScriptInThread(a.wstring(), first);
    check(!common->ExclusiveMainThread());
  }
  files.WaitForThreadLoadComplete();
  check(common->ExclusiveMainThread());
  check(common->GetData("")->GetValue("bg").as_real() == 1);
  if(manager.IsError())std::fwprintf(stderr,L"%ls\n",manager.LoadError().c_str());
  check(!manager.IsError()&&first->IsLoad()&&first->GetResultValue().as_real()==42);
  std::ofstream(b)<<"@Initialize {RaiseError(\"init failure\");}\n";
  auto failing=manager.Create(0);
  auto bad_id=manager.LoadScript(b.wstring(),failing);
  std::thread init([&]{ manager.StartScript(bad_id); });
  init.join();
  check(failing->IsError() && failing->GetErrorMessage().contains(L"init failure"));
  check(manager.IsError() && !static_cast<LoadTest*>(failing.get())->starting());
  for(int bad:{-1,INT_MAX}){
    check(!first->SetArgumentValue({}, bad));
  }
  auto data=common->GetData(common->GetDefaultAreaName());
  double pair[]{1.,2.};
  auto values=first->CreateRealArrayValue(pair);
  data->SetValue("key",values);
  pair[1]=9.;
  auto next=first->CreateRealArrayValue(pair);
  check(next.index_as_array(1).as_real()==9.&&values.index_as_array(1).as_real()==2.);
  auto* types=gstd::ScriptClientBase::GetDefaultScriptTypeManager();
  check(types->get_array_type(types->get_char_type())==types->get_string_type());
  for(auto* element:{types->get_real_type(),types->get_boolean_type(),types->get_string_type()}){
    auto* cached=types->get_array_type(element);
    check(cached&&types->get_array_type(element)==cached&&types->get_array_type(cached)!=cached);
  }
  std::thread reader([&]{for(int i=0;i<1000;++i){
    auto value=data->GetValue("key");
    check(value.index_as_array(1).as_real()==2.);
    value.unique();
  }});
  for(int i=0;i<1000;++i)data->SetValue("key",values);
  reader.join();
  auto worker=manager.Create(0);
  worker->SetSource(std::string("@Loading {SetScriptResult(rand(0,1));}"));
  worker->Compile();
  std::thread denied([&]{ check(!worker->Run("Loading") && worker->IsError()); });
  denied.join();
  check(!worker->GetResultValue().has_data()&&static_cast<LoadTest*>(worker.get())->vm()->get_error());
  auto write=[&](fs::path const& p,char16_t digit){
    std::u16string content=u"\ufefflet x=";
    content+=digit;content+=u";\n";
    std::ofstream(p,std::ios::binary).write(reinterpret_cast<char const*>(content.data()),content.size()*2);
  };
  write(inc,u'1');
  auto stamp=fs::last_write_time(inc);
  std::ofstream(a)<<"#include \"./inc.txt\"\n@Initialize {SetScriptResult(x);}\n";
  std::shared_ptr<gstd::ScriptEngineCache> cache=std::make_unique<gstd::ScriptEngineCache>();
  auto compile=[&](bool extra,double expected,bool hit=false){
    LoadTest script;
    if(extra)script.extra();
    script.SetScriptEngineCache(cache);
    script.SetSourceFromFile(a.wstring());
    check((script.GetEngine()->GetEngine()!=NULL)==hit);
    script.Compile();script.Run("Initialize");
    check(script.GetResultValue().as_real()==expected);
    return script.GetEngine();
  };
  auto old=compile(false,1.);
  check(compile(false,1.,true)==old);
  check(compile(true,1.)!=old);
  auto temp=root/"replacement";
  write(temp,u'2');fs::last_write_time(temp,stamp);
  auto length=unsigned(fs::file_size(inc));
  auto key=gstd::PathProperty::GetUnique(inc.wstring());
  engine::runtime::IncludeBatch inspect;
  check(files.host().cached(key,length,inspect).has_value());
  check(MoveFileExW(temp.c_str(),inc.c_str(),MOVEFILE_REPLACE_EXISTING));
  check(!files.host().cached(key,length,inspect));
  auto changed=compile(true,2.);
  check(compile(true,2.,true)==changed);
  auto original_time=fs::last_write_time(a);
  std::ofstream(temp)<<"#include \"./inc.txt\"\n@Initialize {SetScriptResult(3);}\n";
  fs::last_write_time(temp,original_time);
  check(fs::file_size(temp)==fs::file_size(a));
  check(MoveFileExW(temp.c_str(),a.c_str(),MOVEFILE_REPLACE_EXISTING));
  compile(true,3.);
  fs::remove_all(root);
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
    escaped.stage_Move();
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
    reused.stage_Move();
    check(reused.GetPositionX() == 9.);
    reused.stage_Move();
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
  game::Services api; api.plan=plan; api.jobs=&jobs; game::SessionScope scope(api);
  Scene             scene(4096);
  for (std::size_t i = 0; i < scene.shots.size(); ++i) {
    auto& b = scene.state[i];
    static_cast<Ball*>(scene.shots[i].get())->place(b.x, b.y, 3.);
  }
  for(unsigned rows:{1u,2u,8u,16u,32u,64u,128u}){
    std::vector<int> expected;
    for(auto pitch:{0.,21.,32.}){
      collision::Frame frame({640,480},pitch);
      for(unsigned i=0;i<rows;++i){
        auto& c=static_cast<Ball*>(scene.probes[i%scene.probes.size()].get())->GetCircle();
        check(frame.push_circle(player_enemy,collision::Side::a,{c.GetX(),c.GetY(),c.GetR()},{i}).valid());
      }
      for(Id i=0;i<scene.state.size();++i){
        auto const& b=scene.state[i];
        check(frame.push_circle(player_enemy,collision::Side::b,{b.x,b.y,3.},{i}).valid());
      }
      std::vector<double> times;
      for(int r=0;r<(bench?33:2);++r){
        auto& seen=scene.observer->seen;
        seen.clear();
        auto t=Clock::now();
        frame.run(player_enemy,plan,[&](auto,auto shot){seen.push_back(int(shot.id));},[](auto){return true;},[]{return 0;});
        if(r)times.push_back(std::chrono::duration<double,std::micro>(Clock::now()-t).count());
        if(expected.empty())expected=seen;
        check(!expected.empty()&&expected==seen);
      }
      std::ranges::sort(times);
      std::printf("query %u %.0f %.3f\n",rows,pitch,times[times.size()/2]);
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
struct TextureProbe final : directx::TextureManager {
  std::atomic<bool> canceled{};

  void CallFromLoadThread(gstd::ref_count_ptr<gstd::FileManager::LoadThreadEvent> event) override {
    TextureManager::CallFromLoadThread(event);
    auto source = gstd::ref_count_ptr<directx::Texture>::DownCast(event->GetSource());
    canceled = source->IsLoad() && !source->asset();
  }
};

void sound_bridge(gstd::FileManager& files, directx::TextureManager& textures) {
  using namespace directx;
  struct Manager final : DxScriptObjectManager {
    auto pending() const { return mapReservedSound_.size(); }
  };
  struct Script final : DxScript {
    Script():DxScript(gstd::client_services()) {}
    auto& vm() { return *machine_; }
    auto paths() const { return texturePaths_.size(); }
    auto raw() const { return texturePaths_.at(U"").raw; }
    auto clear() { clear_resources(); }
  };
  struct Log final : gstd::Logger {
    std::atomic<unsigned> roots{}, archive_errors{};
    void _Write(SYSTEMTIME&, std::wstring text) override {
      if (text.contains(L"[/]")) ++roots;
      if (text.contains(L"packed.wav") && text.contains(L"invalid_stream") && !text.contains(L":/")) ++archive_errors;
    }
  } log;
  gstd::Logger::SetTop(&log);
  DirectSoundManager audio;
  check(audio.Initialize(nullptr, true));
  game::Services device;
  device.services.sounds=audio.catalog();
  device.sound.emplace([&audio](auto const& path,bool create){return audio.GetPlayer(path,create);});
  device.services.textures=&textures.catalog;
  device.image.emplace([&textures](auto const& path,engine::dx::ImageRequest){return textures.AcquireCanonical(path);});
  auto const file = std::filesystem::path(__FILE__).parent_path() / "packed.wav";
  check(!files.AddArchiveFile(file.wstring()) && log.archive_errors==1);
  auto const copy = std::filesystem::temp_directory_path() / ("bridge_" + std::to_string(GetCurrentProcessId()) + ".wav");
  check(std::filesystem::copy_file(file, copy, std::filesystem::copy_options::overwrite_existing));
  auto const a = file.generic_wstring(), b = copy.generic_wstring();
  {
    DxSoundObject survivor; survivor.device=&device;
    {
      DxSoundObject first; first.device=&device;
      check(first.Load(a));
      check(first.play());
      check(survivor.Load(a) && first.GetPlayer() == survivor.GetPlayer() && survivor.GetPlayer()->IsPlaying());
    }
    auto old = survivor.GetPlayer();
    check(!old->IsPlaying() && !old->Play());
    auto fresh = audio.GetPlayer(a);
    check(fresh != NULL && fresh != old && fresh->Play());
    fresh->Delete();
  }
  {
    auto first = audio.GetPlayer(a), second = audio.GetPlayer(b);
    {
      DxSoundObject obj; obj.device=&device;
      check(obj.Load(a));
      check(obj.play());
      check(obj.Load(b) && first->IsPlaying());
      check(obj.play());
      check(second->IsPlaying());
    }
    check(first->IsPlaying() && !second->IsPlaying());
    DxSoundObject other; other.device=&device;
    check(other.Load(a) && !other.Load(L"") && other.GetPlayer() == NULL && first->IsPlaying());
    first->Delete();
  }
  std::shared_ptr<Manager> manager = std::make_unique<Manager>();
  Script script;
  manager->device=&device;
  script.connect(device);
  script.SetObjectManager(manager);
  check(script.SetSource(std::string("let a=0;")));
  check(script.Compile());
  auto& vm = script.vm();
  auto const id = script.Func_ObjSound_Create();
  check(script.Func_ObjSound_Load(vm, id, a).as_boolean());
  auto retained = script.GetObject(id);
  auto player = audio.GetPlayer(a);
  script.Func_ObjSound_Play(id);
  check(manager->pending() == 1);
  script.DeleteObject(id);
  check(!manager->pending());
  script.WorkObject();
  check(!player->IsPlaying() && !player->Play());
  for (int mode : {0, 1, 2}) {
    auto owner = std::make_unique<Script>();
    owner->connect(device);
    owner->SetObjectManager(manager);
    check(owner->Func_LoadSound(a));
    auto cached = audio.GetPlayer(a);
    owner->Func_PlayBGM({a, 0, 1});
    check(manager->pending() == 1);
    if (mode == 0) owner->Func_RemoveSound(a);
    else if (mode == 1) owner->clear();
    else owner.reset();
    check(!manager->pending());
    script.WorkObject();
    check(!cached->IsPlaying() && !cached->Play());
  }
  auto const live = script.Func_ObjSound_Create();
  check(script.Func_ObjSound_Load(vm, live, a).as_boolean());
  auto hold = script.GetObject(live);
  auto current = audio.GetPlayer(a);
  script.Func_ObjSound_Play(live);
  manager->DeleteReservedSound(NULL);
  manager->DeleteReservedSound(player);
  check(manager->pending() == 1);
  script.WorkObject();
  check(current->IsPlaying());
  auto independent = audio.GetPlayer(b);
  SoundPlayer::PlayStyle style;
  manager->ReserveSound(independent, style);
  script.ClearObject();
  check(!manager->pending() && !current->IsPlaying() && !current->Play());
  script.WorkObject();
  check(!independent->IsPlaying());
  auto const sprite = script.Func_ObjPrimitive_Create(DxScript::OBJ_SPRITE_2D);
  auto const prim = script.Func_ObjPrimitive_Create(DxScript::OBJ_PRIMITIVE_2D);
  auto const empty = script.CreateStringValue(L"");
  script.Func_ObjPrimitive_SetTexture(sprite, empty);
  script.Func_ObjPrimitive_SetTexture(prim, empty);
  check(manager->Row(sprite).GetTexture() == textures.catalog.missing);
  auto texture = script.GetObjectPointer(prim)->PrimPart()->GetTexture();
  check(texture != NULL && !texture->SharedData() && !script.paths());
  script.Func_ObjPrimitive_SetTexture(prim, script.CreateRealValue(0));
  check(script.paths() == 1 && script.raw() == script.CreateRealValue(0).as_string() && !script.raw().empty());
  script.Func_ObjPrimitive_SetTexture(sprite, empty);
  check(script.paths() == 1 && audio.GetPlayer(L"") == NULL);
  check(!script.Func_LoadTexture(L"") && !script.Func_LoadTextureInLoadThread(L""));
  check(!script.Func_LoadSound(L"") && !script.Func_InstallFont(L""));
  check(!script.Func_ObjSound_Load(vm, script.Func_ObjSound_Create(), L"").as_boolean());
  check(!script.Func_ObjMesh_Load(vm, script.Func_ObjMesh_Create(), L"").as_boolean());
  script.Func_PlayBGM({L"", 0, 1});
  script.Func_PlaySE(L"");
  script.Func_StopSound(L"");
  script.Func_RemoveSound(L"");
  check(!manager->pending() && !log.roots && gstd::PathProperty::GetUnique(L"").empty());
  script.ClearObject();
  independent->Delete();
  independent = NULL;
  audio.Update();
  check(std::filesystem::remove(copy));
}

void check_texture_bindings(TextureProbe& textures, gstd::FileManager& files) {
  struct Script final : game::DxScript {
    Script():game::DxScript(gstd::client_services()) {}
    auto vm() { return machine_; }
    auto paths() const { return texturePaths_.size(); }
  };
  game::Services device;
  Script script;
  device.services.textures=&textures.catalog;
  device.image.emplace([&textures](auto const& path,engine::dx::ImageRequest){return textures.AcquireCanonical(path);});
  script.connect(device);
  check(script.SetSource(std::string("let a=0;")));
  check(script.Compile());
  auto& objects = script.Objects();
  auto first = objects.AddSprite(1);
  auto second = objects.AddSprite(1);
  auto bind = [&](int id, gstd::value const& key) {
    std::array args{script.CreateRealValue(id), key};
    script.Func_ObjPrimitive_SetTexture(id, args[1]);
    return objects.Row(id).GetTexture();
  };

  auto path = std::filesystem::temp_directory_path() / ("texture_" + std::to_string(GetCurrentProcessId()) + ".bmp");
  auto bytes = engine::image::encode_bmp({4, 2, std::vector<std::uint8_t>(32, 255)});
  check(bool(bytes));
  std::ofstream(path, std::ios::binary).write(reinterpret_cast<char const*>(bytes->data()), bytes->size());
  auto name = path.generic_wstring();
  engine::session::Config config{};
  config.headless=true;
  engine::session::EngineCore core(config,{});
  auto& ctx=core.context;
  check(bool(ctx.jobs.start({3})));
  engine::preload::Queue queue;
  auto start=[&]{
    check(bool(queue.start({std::vector<std::wstring>(16,name),{}},ctx.jobs,core.content,ctx.files,L"")));
  };
  auto wait=[&]{
    for(int i=0;i<5000&&queue.pending();++i)std::this_thread::sleep_for(std::chrono::milliseconds(1));
    check(!queue.pending());
  };
  start();wait();
  auto ready=queue.take_ready(3);
  check(ready.size()==3&&ready[0].pixels.width==4&&ready[0].encoded==*bytes&&ready[0].keyed);
  core.content.change([]{return true;});
  check(queue.take_ready(16).empty());
  start();queue.cancel();
  check(queue.take_ready(16).empty());
  start();wait();
  core.content.close();
  check(queue.take_ready(16).empty());
  auto key = script.CreateStringValue(name);
  std::weak_ptr<directx::TextureData> weak = bind(first, key);
  check(bind(second, key) == weak.lock() && script.paths() == 1);
  check(bind(first, script.CreateStringValue(name)) == weak.lock() && script.paths() == 1);
  check(bind(first, key) == weak.lock());
  check(weak.lock()->GetWidth() == 4 && weak.lock()->GetHeight() == 2);
  check(script.Func_LoadTexture(key.as_string()));
  auto target = textures.CreateRenderTarget(L"override");
  textures.Add(name, target);
  check(bind(first, key) == weak.lock());
  script.Func_RemoveTexture(key.as_string());
  check(bind(first, key) == target->SharedData());
  textures.Release(name);
  check(bind(first, key) == weak.lock());
  auto version = textures.Version();
  objects.DeleteObject(first);
  check(textures.Version() == version && textures.IsDataExists(name));
  objects.DeleteObject(second);
  check(weak.expired() && textures.Version() > version && !textures.IsDataExists(name));

  auto id = objects.AddSprite(1);
  check(bind(id, key)->GetWidth() == 4);
  objects.Row(id).SetTextureData({});
  for (int i = 0; i < 260; ++i) {
    auto alias = L"alias_" + std::to_wstring(i);
    textures.Add(alias, target);
    check(bind(id, script.CreateStringValue(alias)) == target->SharedData() && script.paths() <= 256);
    textures.Release(alias);
  }

  // Hold the registry gate until the caller's wrapper has gone away.
  {
    gstd::Lock guard(textures.GetLock());
    auto pending = textures.CreateFromFileInLoadThread(name, true);
    check(pending->GetWidth() == 4 && !pending->IsLoad());
    textures.Clear();
  }
  files.WaitForThreadLoadComplete();
  check(textures.canceled && !textures.IsDataExists(name));
  {
    gstd::Lock guard(textures.GetLock());
    auto pending = textures.CreateFromFileInLoadThread(name);
    textures.Add(name,pending);
    textures.Release(name);
    auto revived=textures.CreateFromFileInLoadThread(name);
    check(revived->SharedData()==pending->SharedData());
    objects.Row(id).SetTexture(revived);
  }
  files.WaitForThreadLoadComplete();
  auto data = objects.Row(id).GetTexture();
  check(!textures.canceled && data->loaded() && data->asset() && data->GetHeight() == 2);
  objects.DeleteObject(id);
  data.reset();
  auto wrapper = textures.CreateFromFileInLoadThread(name);
  files.WaitForThreadLoadComplete();
  check(wrapper->IsLoad() && wrapper->asset() && wrapper->GetWidth() == 4);
  std::filesystem::remove(path);
}

void graphics_pipeline(directx::GraphicsSession& session) {
  namespace gfx=engine::graphics;
  std::array<directx::VERTEX_TLX,4> quad;
  for(unsigned i=0;i<4;++i){
    auto x=float(i%2),y=float(i/2);
    quad[i]={{x*32,y*32,0,1},0xffffffff,{x,y}};
  }
  session.cull=D3DCULL_NONE;
  session.fill=D3DFILL_SOLID;
  session.viewport={0,0,64,64};
  session.depth=false;
  auto draw=[&](directx::TextureData* data=nullptr){
    session.draw_data(D3DPT_TRIANGLESTRIP,2,quad.data(),{},data,0,false);
  };
  draw();draw();
  auto& rows=session.frame.passes.back().draws;
  check(rows.size()==1&&rows[0].instance_count==2);
  quad[0].diffuse_color=0xffff0000;
  draw();draw();
  check(rows.size()==2&&rows.back().scratch.size()==12);
  ++session.blend;
  draw();
  check(rows.size()==3);
  directx::TextureData first,second;
  draw(&first);draw(&second);
  check(rows.size()==5);
  session.binding.shader.generation=1;
  draw();draw();
  check(rows.size()==7);
  session.binding={};
  session.viewport.X=1;
  draw();
  check(session.frame.passes.size()==2);
  check(session.start());
  session.viewport={0,0,64,64};
  gfx::ScratchArena arena;
  std::span<gfx::Vertex2d const> large=arena.allocate<gfx::Vertex2d>(3000);
  check(!arena.join(large,arena.allocate<gfx::Vertex2d>(3)));
  std::vector<std::shared_ptr<directx::GpuImage>> images;
  for(int i=0;i<128;++i){
    auto item=std::make_unique<directx::GpuImage>();
    item->pixels={1,1,{1,2,3,255}};
    images.emplace_back(std::move(item));
  }
  check(session.preload(images));
  images.clear();
  session.scene(5);
  session.collect();
  check(session.images.size()==128);
  while(true){
    auto const before=session.retirement.resources;
    if(!session.drain_retired_step())break;
    check(session.retirement.resources-before<=1);
  }
  check(session.images.empty()&&session.retirement.steps>=128&&session.finish_retirements());
  check(!session.retirement.pending);

  auto a = first.asset(), b = second.asset();
  a->pixels = {1,1,{1,2,3,255}};
  b->pixels = {1,1,{4,5,6,255}};
  check(session.preload(std::array{a,b}));
  check(a->handle.generation && b->handle.generation && a->handle != b->handle);
  auto fan = [&](auto& tex) { session.draw_data(D3DPT_TRIANGLEFAN,2,quad.data(),{},&tex,0,false); };
  fan(first);
  auto& batch = session.frame.passes.back().draws;
  auto const used = a->stamp.use;
  check(batch.size()==1 && batch.back().texture==a->handle && batch.back().scratch.size()==6);
  fan(first);
  check(batch.size()==1 && batch.back().scratch.size()==12 && a->stamp.use>used);
  fan(second);
  check(batch.size()==2 && batch.back().texture==b->handle);
  ++session.blend;
  fan(second);
  check(batch.size()==3 && batch.back().scratch.size()==6);
}

void shader_file_cache() {
  struct Manager : directx::ShaderManager {
    auto programs() const -> auto const& { return programs_; }
  };
  struct Effect : directx::Shader {
    int passes() { return _Begin(); }
  };
  gstd::FileManager files;
  check(files.Initialize());
  game::context().client=gstd::client_services();
  directx::DirectGraphics graphics;
  check(graphics.Initialize(nullptr));
  Manager manager;
  check(manager.Initialize());
  auto const dir = std::filesystem::path("script_shader_test");
  check(std::filesystem::create_directory(dir));
  auto const path = dir / "cached.fx";
  auto const key = path.generic_wstring();
  std::ofstream(path) << R"(
    float4 shade() : COLOR0 { return float4(1,0,0,1); }
    technique red { pass p0 { PixelShader = compile ps_2_0 shade(); } }
  )";
  {
    Effect first;
    check(first.CreateFromFile(key));
    check(first.SetTechnique("red") && first.passes() == 1);
    check(manager.IsDataExists(key) && manager.programs().size() == 1);
  }
  check(!manager.IsDataExists(key));
  auto const original = manager.programs().at(key);
  check(std::filesystem::remove(path));
  {
    // No source remains to re-read. Exercise normalization and CPU-only reuse.
    Effect second;
    check(second.CreateFromFile(L"script_shader_test\\unused\\..\\cached.fx"));
    check(second.SetTechnique("red") && second.passes() == 1);
    check(manager.IsDataExists(key) && manager.programs().size() == 1);
    check(manager.programs().at(key) == original);
  }
  check(!manager.IsDataExists(key));
  manager.Clear();
  check(manager.programs().empty());
  check(manager.CreateFromFile(key) == nullptr);
  check(std::filesystem::remove(dir));
}

void check_async_and_render_object() {
  shader_file_cache();
  directx::Sprite2D sprite;
  sprite.SetTexture(static_cast<directx::Texture*>(nullptr), 1);
  sprite.SetTexture(static_cast<directx::Texture*>(nullptr), -1);
  sprite.SetTexture(gstd::ref_count_ptr<directx::Texture>{}, 1);
  sprite.SetTexture(gstd::ref_count_ptr<directx::Texture>{}, -1);

  gstd::FileManager files;
  check(files.Initialize());
  game::context().client=gstd::client_services();
  directx::DirectGraphics       graphics;
  directx::DirectGraphicsConfig config;
  config.SetScreenWidth(64);
  config.SetScreenHeight(64);
  graphics.session.device.prefer_warp = true;
  check(graphics.Initialize(nullptr, config));
  graphics_pipeline(graphics.session);
  std::shared_ptr<directx::TextureData> survivor;
  {
    TextureProbe textures;
    check(textures.Initialize());
    sound_bridge(files,textures);
    check_texture_bindings(textures, files);
    auto old = textures.CreateRenderTarget(L"reuse");
    auto image = old->asset();
    check(graphics.session.resolve(image).generation);
    textures.ReleaseDxResource();
    check(!image->handle.generation && !image->rt.generation);
    textures.RestoreDxResource();
    check(image->handle.generation && image->rt.generation);
    textures.Clear();
    check(!textures.IsDataExists(L"reuse"));
    survivor = textures.CreateRenderTarget(L"reuse")->SharedData();
    old = nullptr;
    check(survivor == textures.GetTextureData(L"reuse"));
  }
  check(survivor->GetWidth() == 128 && survivor->asset());
  survivor.reset();
  directx::TextureManager textures;
  check(textures.Initialize());
  auto missing = textures.CreateFromFileInLoadThread(L"__missing_async_texture__.png", false);
  check(missing != NULL);
  files.WaitForThreadLoadComplete();
  check(missing->IsLoad() && !missing->asset());
  auto missing_info = textures.CreateFromFileInLoadThread(L"__missing_async_info__.png", true);
  check(missing_info != NULL && missing_info->IsLoad() && !missing_info->asset());
  std::array<directx::VERTEX_TLX, 4> quad{};
  graphics.session.draw(D3DPT_TRIANGLESTRIP, 2, quad.data(), {}, missing.GetPointer(), 0, true);
  graphics.session.draw(D3DPT_TRIANGLESTRIP, 2, quad.data(), {}, missing_info.GetPointer(), 0, true);
  graphics.session.flush();
  graphics.session.collect();
  while (graphics.session.drain_retired_step()) {}
}

void session_test_script_and_fps() {
  engine::session::Config cfg{};
  cfg.headless = true;
  engine::session::EngineCore core(cfg, {});
  check(core.context.jobs.start({1}).has_value());
  gstd::script_engine::Installation install{core.runtime};
  gstd::FileManager files;
  check(files.Initialize());
  game::context().client=gstd::client_services();
  struct Gate {
    std::atomic<bool> entered{}, release{};
    bool              main_ran{}, final_ran{};
  };
  struct ProbeScript final : game::ManagedScript {
    Gate& gate;
    ProbeScript(Gate& g, int type) : game::ManagedScript(gstd::client_services()), gate(g) {
      typeScript_ = type;
      add_function("ProbeEnter", [](gstd::script_machine* m, int, gstd::value const*) {
        auto& target = static_cast<ProbeScript*>(m->data)->gate;
        target.entered.store(true, std::memory_order_release);
        target.entered.notify_all();
        target.release.wait(false, std::memory_order_acquire);
        return gstd::value{};
      }, 0);
      add_function("ProbeMain", [](gstd::script_machine* m, int, gstd::value const*) {
        static_cast<ProbeScript*>(m->data)->gate.main_ran = true;
        return gstd::value{};
      }, 0);
      add_function("ProbeFinal", [](gstd::script_machine* m, int, gstd::value const*) {
        static_cast<ProbeScript*>(m->data)->gate.final_ran = true;
        return gstd::value{};
      }, 0);
    }
  };
  struct ProbeMgr final : game::ScriptManager {
    std::shared_ptr<game::ManagedScript> Create(int) { return {}; }
  } mgr;
  auto path = std::filesystem::temp_directory_path() / (L"dnh_bg_close_" + std::to_wstring(GetCurrentProcessId()) + L".dnh");
  struct Cleanup {
    std::filesystem::path p;
    ~Cleanup() { std::error_code ec; std::filesystem::remove(p, ec); }
  } rm{path};
  auto run_case = [&](char const* src, int type, auto&& on_pause, double expected) {
    HANDLE h = ::CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    check(h != INVALID_HANDLE_VALUE);
    DWORD written = 0;
    std::string_view sv(src);
    check(::WriteFile(h, sv.data(), static_cast<DWORD>(sv.size()), &written, nullptr) != 0 && written == sv.size());
    ::CloseHandle(h);
    Gate gate;
    std::shared_ptr<ProbeScript> script = std::make_unique<ProbeScript>(gate, type);
    script->SetScriptManager(&mgr);
    auto id = mgr.LoadScript(path.wstring(), script);
    check(id >= 0 && !script->IsError());
    std::jthread worker([&] { mgr.StartScript(id); });
    gate.entered.wait(false, std::memory_order_acquire);
    check(on_pause(id, script));
    mgr.Work();
    gate.release.store(true, std::memory_order_release);
    gate.release.notify_all();
    worker.join();
    check(mgr.IsCloseScript(id) && mgr.GetScriptResult(id).as_real() == expected);
    mgr.Work();
    check(!gate.main_ran && gate.final_ran && mgr.GetScript(id) == NULL
          && mgr.IsCloseScript(id) && mgr.GetScriptResult(id).as_real() == expected);
  };
  run_case(
    "@Initialize{SetScriptResult(42);CloseScript(GetOwnScriptID());ProbeEnter();}"
    "@MainLoop{ProbeMain();SetScriptResult(99);yield;}@Finalize{ProbeFinal();}",
    7,
    [&](auto id, auto const& script) {
      return mgr.GetScript(id) == script && mgr.IsCloseScript(id) && mgr.GetScriptResult(id).as_real() == 42.0;
    },
    42.0
  );
  run_case(
    "@Initialize{SetScriptResult(77);ProbeEnter();}@MainLoop{ProbeMain();yield;}@Finalize{ProbeFinal();}",
    9,
    [&](auto id, auto const&) {
      mgr.CloseScriptOnType(9);
      return mgr.IsCloseScript(id) && mgr.GetScriptResult(id).as_real() == 77.0;
    },
    77.0
  );
  gstd::StaticFpsController fps;
  fps.SetSkipRate(-1);
  fps.SetFps(0);
  fps.BeginFrame();
  check(!fps.IsSkip());
  fps.EndFrame(0, false, false);
}
}  // namespace

int main(int argc, char** argv) {
  if (argc>1 && std::string_view(argv[1])=="--stg-registry") {
    std::puts("surface,index,name,arity,leaf,numeric,direct,literal,value,kind,dialects");
    RegistryProbe<StgControlScript>{}.dump("Control", 103);
    RegistryProbe<StgPackageScript>{}.dump("Package", 16);
    RegistryProbe<StgStageScript>{}.dump("Stage", 267);
    RegistryProbe<StgStageSystemScript>{}.dump("StageSystem", 1);
    RegistryProbe<StgStageItemScript>{}.dump("StageItem", 3);
    RegistryProbe<StgStageShotScript>{}.dump("StageShot", 4);
    RegistryProbe<StgStagePlayerScript>{}.dump("StagePlayer", 16);
    return 0;
  }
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
  stage_bindings();
  reservation_lifetime();
  loading_contract();
  lifetime();
  using enum engine::world::Beam;
  enemy_points();
  for(auto form:{normal, loose, straight, curve}) retained_contact(form);
  for(auto form:{loose, straight, curve}) laser_motion(form);
  engine::jobs::JobSystem jobs;
  check(bool(jobs.start()));
  {
    game::Services api; api.plan={}; api.jobs=&jobs; game::SessionScope scope(api);
    callbacks();
  }
  schedule(jobs);
  queries(jobs, argc > 1);
  for (Id n: {4096u, 16384u}) density(n, jobs, argc > 1 && std::string_view(argv[1]) == "--bench" ? 201 : 2);
  check_async_and_render_object();
  session_test_script_and_fps();
}
