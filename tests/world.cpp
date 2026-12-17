import std;
import dnh.engine.world;

namespace {
void require(bool ok) {
  if (!ok) std::abort();
}
}  // namespace

int main() {
  using namespace engine::world;
  CompactingSoA rows;
  for (Id i = 0; i < 100; ++i) require(rows.append(i) == i);
  std::array<Id, 100> relocated{};
  for (Id i = 0; i < 10; ++i) rows.erase(i);
  auto pack = [&] {
    return rows.compact([](Id from, Id to) { require(from > to); }, [&](Id i, Id row) { relocated[i] = row; });
  };
  require(!pack() && rows.deleted() == 10);
  rows.erase(64);
  rows.erase(64);
  require(!rows.alive(64) && pack() && rows.count() == 89 && relocated[65] == 54);
  Id n{};
  rows.each([&](Id i, Id row) { require(row == n++ && i == row + (row < 54 ? 10U : 11U)); });
  require(n == 89 && rows.append(100) == 89);
  CompactingSoA large;
  for (Id i = 0; i < 22000; ++i) large.append(i);
  for (Id i = 0; i < 2000; ++i) large.erase(i);
  auto sweep = [&] { return large.compact([](Id, Id) {}, [](Id, Id) {}); };
  require(!sweep());
  large.erase(2000);
  require(sweep() && large.count() == 19999);

  ObjPropStore<std::shared_ptr<int>> props;
  Id                                 handle{};
  auto                               k = props.intern(U"🌟");
  require(!props.locate(handle, k, false) && !handle);
  for (char32_t i = 1; i <= 65536; ++i)
    if (i < 0xd800 || i >= 0xe000) props.intern({&i, 1});
  for (char32_t i = 0x10001; i < 0x11000; ++i) props.intern({&i, 1});
  auto high = props.intern(U"new");
  require(high > 65535 && props.intern(U"🌟") == k);
  for (Id i = 1; i <= 12; ++i) *props.locate(handle, i, true) = std::make_shared<int>(i);
  auto value                        = std::make_shared<int>(7);
  *props.locate(handle, high, true) = value;
  auto peak = props.block_count();
  for (Id turn = 0; turn < 128; ++turn) {
    for (Id i = 5; i <= 8; ++i) props.erase({handle, i});
    require(**props.locate(handle, 12, false) == 12);
    Id other{};
    props.locate(other, k, true);
    require(props.block_count() == peak);
    props.release(other);
    for (Id i = 5; i <= 8; ++i) props.locate(handle, i, true);
    require(props.block_count() == peak);
  }
  props.erase({handle, 3});
  require(!props.locate(handle, 3, false) && **props.locate(handle, 12, false) == 12);
  props.release(handle);
  require(value.use_count() == 1 && !handle);
  props.locate(handle, k, true);
  require(!props.locate(handle, high, false));
  SlotTable first, second_world;
  first.grow(4);
  second_world.grow(4);

  struct Point {
    float x, y, z;
  };

  SpriteColumns<Point, int, std::shared_ptr<int>, int> sprites;
  auto                                                 add = [&] {
    auto entity = first.insert(Kind::sprite);
    first.relocate(entity, sprites.append({entity, 1, 1, 1, 42}));
    first.activate(entity, false);
    return entity;
  };
  auto dead   = add();
  auto other  = second_world.insert();
  auto middle = first.insert();
  first.activate(middle, true);
  auto live                         = add();
  sprites.priority[first.row(live)] = .125;
  auto image                        = std::make_shared<int>(9);
  sprites.texture[first.row(dead)]  = image;
  sprites.erase(first.row(dead));
  require(!first.erase(dead) && first.kind(dead) == Kind::vacant && image.use_count() == 1);
  require(first.unused() == 1 && other == dead && second_world.kind(other) == Kind::legacy);
  first.compact([&](Id slot) { first.recycle(slot); });
  sprites.compact(first);
  require(first.ordered(0) == middle && first.ordered(1) == live && first.row(live) == 0);
  require(sprites.priority.front() == .125 && sprites.vertices(0)[3] == 42);
  require(first.insert() == 3 && first.insert() == dead);
  SlotTable w;
  w.grow(128);
  for (int i = 0; i < 128; ++i) {
    auto h = w.insert();
    require(h == unsigned(i));
    w.activate(h, i % 2 == 0);
  }
  auto old = w.current(64);
  for (Id i: {0U, 63U, 64U, 127U}) w.erase(i);
  require(!w.valid(64, old) && w.unused() == 0);
  w.compact([](Id) {});
  require(w.size() == 124 && w.count(false) == 62);
  for (std::size_t i = 1; i < w.size(); ++i) require(w.ordered(i) > w.ordered(i - 1));
  for (Id i: {0U, 63U, 64U, 127U}) w.recycle(i);
  require(w.assign(63));
  require(w.insert() == 0);
  auto reused = w.insert();
  auto h      = w.current(reused);
  require(reused == 64 && !w.valid(64, old) && w.valid(64, h));
  w.suspend(1);
  w.compact([](Id) {});
  require(w.ordered(0) == 2);
  w.clear();
  require(!w.valid(64, h) && w.unused() == 128);
  auto retained = w.insert();
  w.activate(retained, true);
  w.erase(retained);
  w.grow(256);
  w.recycle(retained);
  require(w.unused() == 256);
  require(w.insert() == retained);
  w.activate(retained, false);
  w.compact([](Id) {});
  require(w.size() == 1 && w.count(false) == 0 && w.ordered(0) == retained);
  Names      names;
  Slots<int> slots;
  auto       key           = names.intern(U"a", 0, [] { return "a"; });
  *slots.locate(key, true) = 4;
  require(*slots.find("a") == 4);
  slots.erase("a");
  require(!slots.locate(key, false));
  slots["a"] = 7;
  require(*slots.locate(key, false) == 7);

  struct Token {
    unsigned id{};

    auto shares(Token const& other) const -> bool { return id == other.id; }
  };

  CallSites<Token> sites;
  unsigned         slow{};
  auto             access = [&](unsigned id) -> Key const& {
    return sites.at(800)[0].resolve(Token{id}, names.identity(), [&]() -> Key const& {
      ++slow;
      return names.intern(id == 1 ? U"a" : U"b", 0, [&] { return id == 1 ? "a" : "b"; });
    });
  };
  require(access(1).name == "a" && access(1).name == "a" && slow == 1);
  require(access(2).name == "b" && slow == 2);
  names.clear();
  require(access(2).slot == 0 && slow == 3);
  auto second = names.intern(U"b", 0, [] { return "b"; });
  require(!slots.locate(second, false));
  ObjPropStore<Token> keys, other_keys;
  unsigned misses{};
  auto lookup = [&](auto& store, unsigned identity) {
    return sites.at(19)[1].property(Token{identity}, store.epoch, [&] {
      ++misses;
      return store.intern(identity == 1 ? U"first" : U"second");
    });
  };
  require(lookup(keys, 1)==1 && lookup(keys, 1)==1 && misses==1);
  require(lookup(keys, 2)==2 && lookup(other_keys, 2)==1 && misses==3);
  other_keys = {};
  require(lookup(other_keys, 2)==1 && misses==4);

  MovePatternStore<int> schedule;
  for (int cycle=0;cycle<64;++cycle) {
    schedule.schedule(12,90,1);
    schedule.schedule(12,20,2);
    schedule.schedule(12,40,3);
    schedule.schedule(12,40,4);
    schedule.schedule(15,30,5);
    schedule.schedule(12,20,6);
    require(schedule.size()==2 && schedule.blocks()==2 && !schedule.take(12,19));
    require(schedule.take(12,20)==6 && schedule.take(12,40)==4 && schedule.take(12,90)==1);
    require(!schedule.pending(12) && schedule.due(15,30));
    schedule.schedule(15,60,7);
    schedule.erase(15);
    require(!schedule.size() && !schedule.take(15,30));
  }
  ItemColumns<std::array<float,3>,std::shared_ptr<int>> items;
  SlotTable ids;
  ids.grow(2);
  auto a=ids.insert(Kind::item), b=ids.insert(Kind::item);
  ids.relocate(a,items.append({a,2,0,1,.2,true}));
  ids.relocate(b,items.append({b,2,1,1,.7,false}));
  items.score[1]=123456;
  items.flags[1].attract=true;
  ids.activate(a,true);
  auto pin=ids.retain(a);
  items.erase(0);
  require(!ids.erase(a) && !ids.valid(a,pin));
  ids.compact([&](Id id){ids.recycle(id);});
  require(ids.unused()==0);
  ids.drop(a,pin);
  require(ids.unused()==1);
  std::vector<int> motion{41,42};
  items.compact(ids,motion);
  require(ids.row(b)==0 && motion[0]==42);
  require(items.score[0]==123456 && items.flags[0].attract && items.priority[0]==.7);
  struct Rotation {float x,y,z;};
  ShotColumns<Rotation,std::shared_ptr<int>> shots;
  ShotReservations reservations;
  reservations.add({2,7,0,0});
  reservations.add({0,3,0,0});
  reservations.add({2,1,0,0});
  std::vector<Id> spawned;
  auto emit=[&](auto const& child){ spawned.push_back(child.id); };
  reservations.step(emit);
  reservations.add({1,4,0,0});
  reservations.step(emit);
  require(spawned==std::vector<Id>{3});
  reservations.step(emit);
  require(spawned==std::vector<Id>{3,7,1,4} && reservations.entries.empty());
  SlotTable arena;
  arena.grow(4);
  std::vector<int> lanes;
  for(int i=0;i<4;++i){
    auto shot_id=arena.insert(Kind::shot);
    arena.relocate(shot_id,shots.append({shot_id,i,1,-1,.5,false}));
    lanes.push_back(i);
  }
  auto previous_ticket=arena.current(1);
  shots.delay[2]=2;
  shots.fade[2]=2;
  shots.interval[2]=8;
  shots.spin[2]=.5;
  shots.graze[2]=2;
  shots.expiry[2]=0;
  require(!shots.terminal(2));
  shots.advance(2);
  require(shots.delay[2]==1 && shots.fade[2]==1 && shots.graze[2]==1 && shots.terminal(2));
  shots.erase(1);
  require(arena.erase(1));
  arena.recycle(1);
  shots.compact(arena,lanes);
  require(arena.row(2)==1 && lanes[1]==2 && lanes.size()==3 && shots.interval[1]==8);
  shots.advance(1);
  require(shots.delay[1]==0 && shots.fade[1]==0 && shots.graze[1]==0 && shots.angle[1].z==1.);
  require(arena.insert(Kind::shot)==1 && !arena.valid(1,previous_ticket));
  CurveHistory path;
  path.push({1.,0.},-1);
  require(path.size()==0);
  path.push({1.,0.},0);
  require(path.size()==0);
  for(int i=0;i<13;++i)path.push({double(i),double(-i)},3);
  require(path.size()==3 && path[0].x==12. && path[2].y==-10.);
  path.push({13.,0.},1);
  require(path.size()==3 && path[2].x==11.);
  for(int i=14;i<19;++i)path.push({double(i),0.},6);
  require(path.size()==6 && path[0].x==18. && path[5].x==13.);
  SlotTable beam_ids;
  beam_ids.grow(4);
  ShotColumns<Rotation,std::shared_ptr<int>> beams;
  std::vector<int> movements;
  for(auto kind:{Beam::normal,Beam::loose,Beam::straight,Beam::curve}){
    auto id=beam_ids.insert(Kind::shot);
    beam_ids.relocate(id,beams.append({id,0,1,-1,.5,false},kind));
    movements.push_back(int(id));
    require(beams.form(beam_ids.row(id))==kind);
  }
  auto& extra=beams.lasers;
  extra.set_length(1,100);
  extra.set_length(1,80);
  extra.set_width(1,16);
  require(extra.trim_start[1]==10 && extra.trim_end[1]==10 && extra.hit_width[1]==4);
  extra.tip[2]=.25;
  for(auto id:{0u,1u}){
    beams.erase(beam_ids.row(id));
    require(beam_ids.erase(id));
    beam_ids.recycle(id);
  }
  beams.compact(beam_ids,movements);
  require(movements.size()==2 && movements[0]==2 && beam_ids.row(3)==1);
  require(beams.form(0)==Beam::straight && beams.form(1)==Beam::curve);
  require(extra.length[beams.laser_row[0]]==80 && extra.tip[beams.laser_row[1]]==.25);
  Events<int> events;
  int         result = 3;
  std::array  args{11};
  auto        out = events.send(1, args, result, [&] {
    result = 8;
    require(events.send(2, {}, result, [&] {
      require(events.type == 2 && events.args.empty());
      result = 9;
    }) == 9);
    require(events.type == 1 && events.args[0] == 11 && result == 8);
  });
  require(out == 8 && result == 3 && events.args.empty());
}
