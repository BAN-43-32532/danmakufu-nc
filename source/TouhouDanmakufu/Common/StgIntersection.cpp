#include <climits>
#include "StgIntersection.hpp"
import std;
#include "../../GcLib/gstd/Order.hpp"
#include "StgEnemy.hpp"
#include "StgPlayer.hpp"
#include "StgShot.hpp"
#include "../../GcLib/gstd/BatchContext.hpp"

/**********************************************************
//StgIntersectionManager
**********************************************************/
StgIntersectionManager::StgIntersectionManager(int screenWidth,int screenHeight)
{
	DirectGraphics* graphics = DirectGraphics::GetBase();
	if(!screenWidth)screenWidth=graphics->GetScreenWidth();
	// Legacy Morton cells use a square based on width. Changing them changes
  // callback order. The independent grid covers the full logical viewport.
  if(!screenHeight)screenHeight=graphics->GetScreenHeight();
  constexpr int margin = 100; // Woo intersection registration margin

	_CreatePool(2);
	listSpace_.resize(3);
	for (int iSpace = 0; iSpace < listSpace_.size(); iSpace++) {
		StgIntersectionSpace* space = new StgIntersectionSpace();
		space->Initialize(4, -margin, -margin, screenWidth + margin, screenWidth + margin);
    space->SetGrid(-margin,-margin,screenWidth+margin,screenHeight+margin,StgIntersectionCheckList::defaultPitch);
		listSpace_[iSpace] = space;
	}
}
StgIntersectionManager::~StgIntersectionManager()
{
}
namespace {
using Target = StgIntersectionCheckList::Target;
using Shape  = StgIntersectionTarget;

auto circle_of(Target& t) -> DxCircle& {
  return static_cast<StgIntersectionTarget_Circle*>(t.GetPointer())->GetCircle();
}

auto line_of(Target& t) -> DxWidthLine& { return static_cast<StgIntersectionTarget_Line*>(t.GetPointer())->GetLine(); }

auto envelope(Target& t) -> engine::ecs::Box {
  // Use unclipped coordinates. Woo truncates and clamps only to select the Morton cell.
  if (t->GetShape() == Shape::SHAPE_CIRCLE) {
    auto&  c = circle_of(t);
    double r = std::abs(c.GetR()) + 1.;
    return {c.GetX() - r, c.GetY() - r, c.GetX() + r, c.GetY() + r};
  }
  auto&  l = line_of(t);
  double w = std::abs(l.GetWidth()) + 1.;
  return {
    std::min(l.GetX1(), l.GetX2()) - w,
    std::min(l.GetY1(), l.GetY2()) - w,
    std::max(l.GetX1(), l.GetX2()) + w,
    std::max(l.GetY1(), l.GetY2()) + w
  };
}

auto identity(Target const& t)->std::uint64_t{
    if(t->world)return (std::uint64_t(t->generation.generation)<<32)|unsigned(t->normal);
    auto obj=t->GetObject();
    if(auto* shell=dynamic_cast<DxScriptObjectBase*>(obj.GetPointer()))
        return (std::uint64_t(shell->trace_generation)<<32)|unsigned(shell->GetObjectID());
    return ~std::uint64_t{};
}
void deliver(Target targetA, Target targetB) {
  auto* tap=woo::Order::active();
  auto a=tap?identity(targetA):0,b=tap?identity(targetB):0;

  // Grazeの関係で、先に自機の当たり判定をする必要がある。
  auto* world=targetA->world;
  auto id=targetA->normal;
  if(world && targetA->GetTargetType()==StgIntersectionTarget::TYPE_PLAYER_SHOT &&
     targetB->GetTargetType()==StgIntersectionTarget::TYPE_ENEMY &&
     world->Same(id,targetA->generation) && world->Shot(id) && !world->Extras().contacts.find(id)){
    auto enemy=targetB->GetObject();
    int other=enemy!=NULL?enemy->GetDxScriptObjectID():-1;
    if(tap){tap->observe(woo::Order::hit,a,b);woo::Order::mark(woo::Order::hit,-1,other);}
    ShotView(*world,id).Intersect(targetA,targetB);
    auto& state=world->Extras().records.get(id);
    state.SetIntersected();
    if(enemy!=NULL){
      state.AddIntersectedId(other);
      if(tap){tap->observe(woo::Order::hit,b,a);woo::Order::mark(woo::Order::hit,other,-1);}
      enemy->Intersect(targetB,targetA);
      if(enemy!=NULL){enemy->SetIntersected();if(world->Same(id,targetA->generation))enemy->AddIntersectedId(-1);}
    }
    return;
  }
  ref_count_weak_ptr<StgIntersectionObject>::unsync objA = targetA->GetObject();
  ref_count_weak_ptr<StgIntersectionObject>::unsync objB = targetB->GetObject();
  if (objA != NULL) {
    if(tap){tap->observe(woo::Order::hit,a,b);woo::Order::mark(woo::Order::hit,objA->GetDxScriptObjectID(),objB!=NULL?objB->GetDxScriptObjectID():-1);}
    objA->Intersect(targetA, targetB);
    if(objA!=NULL)objA->SetIntersected();

    if (objA!=NULL && objB != NULL) {
      int idObject = objB->GetDxScriptObjectID();
      objA->AddIntersectedId(idObject);
    }
  }

  if (objB != NULL) {
    if(tap){tap->observe(woo::Order::hit,b,a);woo::Order::mark(woo::Order::hit,objB->GetDxScriptObjectID(),objA!=NULL?objA->GetDxScriptObjectID():-1);}
    objB->Intersect(targetB, targetA);
    if(objB!=NULL)objB->SetIntersected();
    if (objB!=NULL && objA != NULL) {
      int idObject = objA->GetDxScriptObjectID();
      objB->AddIntersectedId(idObject);
    }
  }
}
}  // namespace

struct StgIntersectionCheckList::Scratch {
  engine::ecs::Grid                            grid;
  engine::simd::Circles                        batch;
  engine::simd::Hits                           hits;
  std::array<unsigned, engine::simd::capacity> indices;
  engine::ecs::Box                             field{};
  double                                       pitch{};
};

StgIntersectionCheckList::StgIntersectionCheckList(): scratch_(std::make_unique<Scratch>()) {}

StgIntersectionCheckList::~StgIntersectionCheckList() = default;

void StgIntersectionCheckList::Configure(double left, double top, double right, double bottom, double pitch) {
  scratch_->field = {left, top, right, bottom};
  scratch_->pitch = pitch;
}

void StgIntersectionCheckList::Run(Strategy strategy) {
  auto* ctx     = woo::BatchContext::active;
  auto* profile = woo::Profile::get();
  auto& s       = *scratch_;
  for (auto const& group: groups_) {
    auto                  rows      = std::span(targets_).subspan(group.first, group.rows);
    auto                  cols      = std::span(targets_).subspan(group.first + group.rows, group.cols);
    // A direct scan costs R*C. The grid clears H heads, inserts up to four
    // links per typical box, then scans four cells and ceil(C/64) mask words per row.
    // Reject layouts larger than the scan. Cap actual links as well for long beams.
    constexpr std::size_t neighbors = 2 * 2;
    constexpr auto        bits      = sizeof(std::uint64_t) * CHAR_BIT;
    auto const            pairs     = rows.size() * cols.size();
    auto const estimated  = neighbors * cols.size() + rows.size() * (neighbors + (cols.size() + bits - 1) / bits);
    // Keep head and link storage linear in input size, even on sparse huge fields.
    // One box worth of head IDs per column and one typical footprint per input.
    auto const headBudget = cols.size() * (sizeof(engine::ecs::Box) / sizeof(unsigned));
    auto const linkBudget = neighbors * (cols.size() + rows.size());
    bool const force      = strategy == Strategy::indexed;
    bool       useGrid    = ctx
                         && strategy != Strategy::direct
                         && (force || (rows.size() > 1 && estimated < pairs))
                         && s.grid.configure(s.pitch, s.field, force ? UINT_MAX : std::min(headBudget, pairs - estimated));
    bool       indexed    = false;
    for (auto& q: rows) {
      auto send = [&](Target& t) {
        if (group.reverse) deliver(t, q);
        else deliver(q, t);
      };
      auto scalar = [&](std::size_t from) {
        for (auto& t: cols.subspan(from)) {
          if (profile) ++profile->candidates;
          if (StgIntersectionManager::IsIntersected(q, t)) send(t);
        }
      };
      if (!ctx || cols.size() == 1) {
        scalar(0);
        continue;
      }
      if (useGrid && !indexed) {
        s.grid.reset();
        for (auto& t: cols) {
          if (!s.grid.append(envelope(t), force ? UINT_MAX : std::min(linkBudget, pairs))) {
            useGrid = false;
            break;
          }
        }
        indexed = useGrid;
      }
      auto       candidates = indexed ? s.grid.query(envelope(q)) : std::span<engine::ecs::Id const>{};
      auto const count      = indexed ? candidates.size() : cols.size();
      if (profile) profile->candidates += count;
      auto const  epoch = Shape::revision;
      std::size_t used  = 0;
      auto        hit   = [&](unsigned i) {
        send(cols[i]);
        // This includes geometries previously rejected by the grid.
        if (Shape::revision == epoch) return true;
        indexed = false;
        scalar(i + 1);
        return false;
      };
      auto flush = [&] {
        if (!used) return true;
        if (profile) ++profile->batches;
        if (q->GetShape() == Shape::SHAPE_CIRCLE) {
          auto& a = circle_of(q);
          ctx->plan.circles(s.batch, {a.GetX(), a.GetY(), a.GetR()}, s.hits, used);
        } else {
          auto&                 a = line_of(q);
          engine::simd::Segment segment({a.GetX1(), a.GetY1()}, {a.GetX2(), a.GetY2()}, a.GetWidth());
          ctx->plan.chain(s.batch, std::span(&segment, 1), s.hits, used);
        }
        used = 0;
        for (std::size_t i = 0; i < s.hits.count; ++i)
          if (!hit(s.indices[s.hits.ids[i]])) return false;
        return true;
      };
      for (std::size_t j = 0; j < count; ++j) {
        auto const i = indexed ? candidates[j] : static_cast<unsigned>(j);
        auto&      t = cols[i];
        if (t->GetShape() != Shape::SHAPE_CIRCLE) {
          if (!flush()) break;
          if (StgIntersectionManager::IsIntersected(q, t) && !hit(i)) break;
        } else {
          auto& a         = circle_of(t);
          s.indices[used] = i;
          s.batch.x[used] = a.GetX();
          s.batch.y[used] = a.GetY();
          s.batch.r[used] = a.GetR();
          if (++used == s.indices.size() && !flush()) break;
        }
      }
      if (Shape::revision == epoch) flush();
    }
  }
  Clear();
}

void StgIntersectionManager::Work() {
  listEnemyTargetPoint_ = listEnemyTargetPointNext_;
  listEnemyTargetPointNext_.clear();
  for (auto& space: listSpace_) {
    space->CreateIntersectionCheckList()->Run();
    space->ClearTarget();
  }
  _ArrangePool();
}
void StgIntersectionManager::AddTarget(ref_count_ptr<StgIntersectionTarget>::unsync target)
{
	//SPACE_PLAYER_ENEMY = 0,//自機-敵、敵弾
	//SPACE_PLAYERSOHT_ENEMY,//自弾,スペル-敵
	//SPACE_PLAYERSHOT_ENEMYSHOT,//自弾,スペル-敵弾

	target->SetMortonNumber(-1);
	//target->ClearObjectIntersectedIdList();

	int type = target->GetTargetType();
	switch (type) {
	case StgIntersectionTarget::TYPE_PLAYER:
		listSpace_[SPACE_PLAYER_ENEMY]->RegistTargetA(target);
		break;

	case StgIntersectionTarget::TYPE_PLAYER_SHOT:
	case StgIntersectionTarget::TYPE_PLAYER_SPELL: {
		listSpace_[SPACE_PLAYERSOHT_ENEMY]->RegistTargetA(target);

		//弾消し能力付加なら
		bool bEraseShot = false;
		if (type == StgIntersectionTarget::TYPE_PLAYER_SHOT) {
			if(target->world){
                if(target->world->Same(target->normal,target->generation))
                    bEraseShot=target->world->shots_.rules[target->world->Index(target->normal)].erase;
            }
		} else if (type == StgIntersectionTarget::TYPE_PLAYER_SPELL) {
			StgPlayerSpellObject* spell = (StgPlayerSpellObject*)target->GetObject().GetPointer();
			if (spell != NULL)
				bEraseShot = spell->IsEraseShot();
		}
		if (bEraseShot)
			listSpace_[SPACE_PLAYERSHOT_ENEMYSHOT]->RegistTargetA(target);
		break;
	}
	case StgIntersectionTarget::TYPE_ENEMY: {
		listSpace_[SPACE_PLAYER_ENEMY]->RegistTargetB(target);
		listSpace_[SPACE_PLAYERSOHT_ENEMY]->RegistTargetB(target);

		ref_count_ptr<StgIntersectionTarget_Circle>::unsync circle = ref_count_ptr<StgIntersectionTarget_Circle>::unsync::DownCast(target);
		if (circle != NULL) {
			ref_count_weak_ptr<StgEnemyObject>::unsync objEnemy = ref_count_weak_ptr<StgEnemyObject>::unsync::DownCast(target->GetObject());
			if (objEnemy != NULL) {
				int idObject = objEnemy->GetObjectID();
				POINT pos = { (int)circle->GetCircle().GetX(), (int)circle->GetCircle().GetY() };
				StgIntersectionTargetPoint tp;
				tp.SetObjectID(idObject);
				tp.SetPoint(pos);
				listEnemyTargetPointNext_.push_back(tp);
			}
		}
		break;
	}

	case StgIntersectionTarget::TYPE_ENEMY_SHOT:
		listSpace_[SPACE_PLAYER_ENEMY]->RegistTargetB(target);
		listSpace_[SPACE_PLAYERSHOT_ENEMYSHOT]->RegistTargetB(target);
		break;

	}
}
void StgIntersectionManager::AddEnemyTargetToShot(ref_count_ptr<StgIntersectionTarget>::unsync target)
{
	target->SetMortonNumber(-1);
	//target->ClearObjectIntersectedIdList();

	int type = target->GetTargetType();
	switch (type) {
	case StgIntersectionTarget::TYPE_ENEMY: {
		listSpace_[SPACE_PLAYERSOHT_ENEMY]->RegistTargetB(target);

		ref_count_ptr<StgIntersectionTarget_Circle>::unsync circle = ref_count_ptr<StgIntersectionTarget_Circle>::unsync::DownCast(target);
		if (circle != NULL) {
			ref_count_weak_ptr<StgEnemyObject>::unsync objEnemy = ref_count_weak_ptr<StgEnemyObject>::unsync::DownCast(target->GetObject());
			if (objEnemy != NULL) {
				int idObject = objEnemy->GetObjectID();
				POINT pos = { (int)circle->GetCircle().GetX(), (int)circle->GetCircle().GetY() };
				StgIntersectionTargetPoint tp;
				tp.SetObjectID(idObject);
				tp.SetPoint(pos);
				listEnemyTargetPointNext_.push_back(tp);
			}
		}

		break;
	}
	}
}
void StgIntersectionManager::AddEnemyTargetToPlayer(ref_count_ptr<StgIntersectionTarget>::unsync target)
{
	target->SetMortonNumber(-1);
	//target->ClearObjectIntersectedIdList();

	int type = target->GetTargetType();
	switch (type) {
	case StgIntersectionTarget::TYPE_ENEMY: {
		listSpace_[SPACE_PLAYER_ENEMY]->RegistTargetB(target);
		break;
	}
	}
}

bool StgIntersectionManager::IsIntersected(ref_count_ptr<StgIntersectionTarget>::unsync& target1, ref_count_ptr<StgIntersectionTarget>::unsync& target2)
{
	// The shape constructors set the tag. Both owners stay alive for the entire check.
	auto* const a = target1.GetPointer();
	auto* const b = target2.GetPointer();
	auto const circle = [](StgIntersectionTarget* target) -> DxCircle& {
		return static_cast<StgIntersectionTarget_Circle*>(target)->GetCircle();
	};
	auto const line = [](StgIntersectionTarget* target) -> DxWidthLine& {
		return static_cast<StgIntersectionTarget_Line*>(target)->GetLine();
	};
	if (a->GetShape() == StgIntersectionTarget::SHAPE_CIRCLE) {
		if (b->GetShape() == StgIntersectionTarget::SHAPE_CIRCLE)
			return DxMath::IsIntersected(circle(a), circle(b));
		if (b->GetShape() == StgIntersectionTarget::SHAPE_LINE)
			return IsIntersected(circle(a), line(b));
	} else if (a->GetShape() == StgIntersectionTarget::SHAPE_LINE) {
		if (b->GetShape() == StgIntersectionTarget::SHAPE_CIRCLE)
			return IsIntersected(circle(b), line(a));
		if (b->GetShape() == StgIntersectionTarget::SHAPE_LINE)
			return IsIntersected(line(a), line(b));
	}
	return false;
}
bool StgIntersectionManager::IsIntersected(DxCircle& circle, DxWidthLine& line)
{
	//先端もしくは終端が円内にあるかを調べる
	{
		double radius = circle.GetR();
		double dist1 = std::sqrt(gstd::Math::Square(circle.GetX() - line.GetX1()) + gstd::Math::Square(circle.GetY() - line.GetY1()));
		double dist2 = std::sqrt(gstd::Math::Square(circle.GetX() - line.GetX2()) + gstd::Math::Square(circle.GetY() - line.GetY2()));
		if (radius >= dist1 || radius >= dist2)
			return true;
	}

	//線分内に円があるかを調べる
	{
		double lx1 = line.GetX2() - line.GetX1();
		double ly1 = line.GetY2() - line.GetY1();
		double cx1 = circle.GetX() - line.GetX1();
		double cy1 = circle.GetY() - line.GetY1();
		double inner1 = lx1 * cx1 + ly1 * cy1;

		double lx2 = line.GetX1() - line.GetX2();
		double ly2 = line.GetY1() - line.GetY2();
		double cx2 = circle.GetX() - line.GetX2();
		double cy2 = circle.GetY() - line.GetY2();
		double inner2 = lx2 * cx2 + ly2 * cy2;

		if (inner1 < 0 || inner2 < 0)
			return false;
	}

	if (false) { //tr1:レーザーの長さ、tr2:レーザーの先から判定先までの長さ
		double radius = circle.GetR(); //pow(pow(line.GetX2()-line.GetX1(),2) + pow(line.GetY2()-line.GetY1(),2), 0.5);
		double dist1 = std::sqrt(gstd::Math::Square(circle.GetX() - line.GetX1()) + gstd::Math::Square(circle.GetY() - line.GetY1()));
		double dist2 = std::sqrt(gstd::Math::Square(circle.GetX() - line.GetX2()) + gstd::Math::Square(circle.GetY() - line.GetY2()));
		//tr1 -= 18;//端を判定しないための補正
		//if(tr1 < 18)tr1 = 18;
		if (radius < dist1 && radius < dist2)
			return false;
	}

	double lx = line.GetX2() - line.GetX1();
	double ly = line.GetY2() - line.GetY1();
	double px = circle.GetX() - line.GetX1();
	double py = circle.GetY() - line.GetY1();
	double u = std::sqrt(gstd::Math::Square(lx) + gstd::Math::Square(ly)); //直線の距離
	if (u <= 0)
		return false;

	double ux = lx / u; //直線の単位ベクトルx
	double uy = ly / u; //直線の単位ベクトルz
	double d = px * ux + py * uy; //直線の単位ベクトルと始点から点までベクトルの内積
	double qx = d * ux;
	double qy = d * uy;
	double rx = px - qx; //点から直線までの最短距離ベクトルx
	double ry = py - qy; //点から直線までの最短距離ベクトルz
	double e = std::sqrt(gstd::Math::Square(rx) + gstd::Math::Square(ry)); //直線のと点の距離
	double r = line.GetWidth() + circle.GetR();
	bool res = e < r;
	return res;
}
bool StgIntersectionManager::IsIntersected(DxWidthLine& line1, DxWidthLine& line2)
{
	return false;
}
void StgIntersectionManager::_ResetPoolObject(gstd::ref_count_ptr<StgIntersectionTarget>::unsync& obj)
{
	obj->SetObject({});
}
gstd::ref_count_ptr<StgIntersectionTarget>::unsync StgIntersectionManager::_CreatePoolObject(int type)
{
	gstd::ref_count_ptr<StgIntersectionTarget>::unsync res = NULL;
	switch (type) {
	case StgIntersectionTarget::SHAPE_CIRCLE:
		res = new StgIntersectionTarget_Circle();
		break;
	case StgIntersectionTarget::SHAPE_LINE:
		res = new StgIntersectionTarget_Line();
		break;
	}
	return res;
}
void StgIntersectionManager::CheckDeletedObject(std::string funcName)
{
	int countType = listUsedPool_.size();
	for (int iType = 0; iType < countType; iType++) {
		std::list<gstd::ref_count_ptr<StgIntersectionTarget, false>>* listUsed = &listUsedPool_[iType];
		std::vector<gstd::ref_count_ptr<StgIntersectionTarget, false>>* listCache = &listCachePool_[iType];

		std::list<gstd::ref_count_ptr<StgIntersectionTarget, false>>::iterator itr = listUsed->begin();
		for (; itr != listUsed->end(); itr++) {
			gstd::ref_count_ptr<StgIntersectionTarget, false> target = (*itr);
			ref_count_weak_ptr<DxScriptObjectBase>::unsync dxObj = ref_count_weak_ptr<DxScriptObjectBase>::unsync::DownCast(target->GetObject());
			if (dxObj != NULL && dxObj->IsDeleted()) {
				ELogger::WriteTop(StringUtility::Format(L"%s(deleted):%s", funcName.c_str(), target->GetInfoAsString().c_str()));
			}
		}
	}
}

/**********************************************************
//StgIntersectionSpace
**********************************************************/
StgIntersectionSpace::StgIntersectionSpace()
{
	spaceLeft_ = 0;
	spaceTop_ = 0;
	spaceWidth_ = 0;
	spaceHeight_ = 0;
	unitWidth_ = 0;
	unitHeight_ = 0;
	countCell_ = 0;
	unitLevel_ = 0;

	// 各レベルでの空間数を算出
	listCountLevel_[0] = 1;
	for (int iLevel = 1; iLevel < MAX_LEVEL + 1; iLevel++)
		listCountLevel_[iLevel] = listCountLevel_[iLevel - 1] * 4;

	listCheck_ = new StgIntersectionCheckList();
}
StgIntersectionSpace::~StgIntersectionSpace()
{
}
bool StgIntersectionSpace::Initialize(int level, int left, int top, int right, int bottom)
{
	// 設定最高レベル以上の空間は作れない
	if (level >= MAX_LEVEL)
		return false;

	countCell_ = (listCountLevel_[level + 1] - 1) / 3;
	listCell_.resize(countCell_);
	for (int iCell = 0; iCell < listCell_.size(); iCell++) {
		listCell_[iCell].resize(2);
	}

	spaceLeft_ = left;
	spaceTop_ = top;
	spaceWidth_ = right - left;
	spaceHeight_ = bottom - top;

	unitWidth_ = spaceWidth_ / (1 << level);
	unitHeight_ = spaceHeight_ / (1 << level);
  listCheck_->Configure(spaceLeft_,spaceTop_,spaceLeft_+spaceWidth_,spaceTop_+spaceHeight_);
	unitLevel_ = level;

	return true;
}
void StgIntersectionSpace::SetGrid(double left,double top,double right,double bottom,double pitch)
{
  listCheck_->Configure(left,top,right,bottom,pitch);
}
bool StgIntersectionSpace::RegistTarget(int type, ref_count_ptr<StgIntersectionTarget>::unsync& target)
{
	RECT rect = target->GetIntersectionSapceRect();
	if (rect.right < spaceLeft_ || rect.bottom < spaceTop_ || rect.left > (spaceLeft_ + spaceWidth_) || rect.top > (spaceTop_ + spaceHeight_))
		return false;

	// オブジェクトの境界範囲から登録モートン番号を算出
	bool res = false;
	int index = target->GetMortonNumber();
	if (index < 0) {
		index = _GetMortonNumber(rect.left, rect.top, rect.right, rect.bottom);
		target->SetMortonNumber(index);
	}

	if (index >= 0 && index < countCell_) {
		listCell_[index][type].push_back(target);
		res = true;
	}

	return res;
}

void StgIntersectionSpace::ClearTarget()
{
	for (int iCell = 0; iCell < listCell_.size(); iCell++) {
		for (int iType = 0; iType < listCell_[iCell].size(); iType++) {
			listCell_[iCell][iType].clear();
		}
	}
}
ref_count_ptr<StgIntersectionCheckList>::unsync StgIntersectionSpace::CreateIntersectionCheckList()
{
	ref_count_ptr<StgIntersectionCheckList>::unsync res = listCheck_;
	res->Clear();
	_WriteIntersectionCheckList(0, res, ancestors_);
	return res;
}
void StgIntersectionSpace::_WriteIntersectionCheckList(int indexSpace, ref_count_ptr<StgIntersectionCheckList>::unsync& listCheck, std::vector<std::vector<ref_count_ptr<StgIntersectionTarget>::unsync>>& listStack)
{
	// Initialize creates two lists per cell. Preserve Woo's pair and callback order:
	// local pairs, ancestor A with local B, then ancestor B with local A.
	auto& a = listCell_[indexSpace][0];
	auto& b = listCell_[indexSpace][1];
	auto& stackA = listStack[0];
	auto& stackB = listStack[1];
	listCheck->Add(a,b);
 listCheck->Add(stackA,b);
 listCheck->Add(stackB,a,true);

	int const firstChild = indexSpace * 4 + 1;
	if (firstChild >= countCell_) return;

	auto const sizeA = stackA.size();
	auto const sizeB = stackB.size();
	for (auto const& target : a) stackA.push_back(target);
	for (auto const& target : b) stackB.push_back(target);
	for (int child = firstChild; child < firstChild + 4; ++child)
		_WriteIntersectionCheckList(child, listCheck, listStack);
	stackA.resize(sizeA);
	stackB.resize(sizeB);
}
unsigned int StgIntersectionSpace::_GetMortonNumber(float left, float top, float right, float bottom)
{
	// 座標から空間番号を算出
	// 最小レベルにおける各軸位置を算出
	unsigned int LT = _GetPointElem(left, top);
	unsigned int RB = _GetPointElem(right, bottom);

	// 空間番号の排他的論理和から
	// 所属レベルを算出
	unsigned int def = RB ^ LT;
	unsigned int hiLevel = 0;
	for (int iLevel = 0; iLevel < unitLevel_; iLevel++) {
		DWORD Check = (def >> (iLevel * 2)) & 0x3;
		if (Check != 0)
			hiLevel = iLevel + 1;
	}
	DWORD spaceIndex = RB >> (hiLevel * 2);
	DWORD addIndex = (listCountLevel_[unitLevel_ - hiLevel] - 1) / 3;
	spaceIndex += addIndex;

	if (spaceIndex > countCell_)
		return 0xffffffff;

	return spaceIndex;
}
unsigned int StgIntersectionSpace::_BitSeparate32(unsigned int n)
{
	// ビット分割関数
	n = (n | (n << 8)) & 0x00ff00ff;
	n = (n | (n << 4)) & 0x0f0f0f0f;
	n = (n | (n << 2)) & 0x33333333;
	return (n | (n << 1)) & 0x55555555;
}
unsigned short StgIntersectionSpace::_Get2DMortonNumber(unsigned short x, unsigned short y)
{
	// 2Dモートン空間番号算出関数
	return (unsigned short)(_BitSeparate32(x) | (_BitSeparate32(y) << 1));
}
unsigned int StgIntersectionSpace::_GetPointElem(float pos_x, float pos_y)
{
	// 座標→線形4分木要素番号変換関数
	float val1 = max(pos_x - spaceLeft_, 0);
	float val2 = max(pos_y - spaceTop_, 0);
	return _Get2DMortonNumber(
		(unsigned short)(val1 / unitWidth_), (unsigned short)(val2 / unitHeight_));
}

//StgIntersectionObject
void StgIntersectionObject::ClearIntersectionRelativeTarget()
{
	auto* data=boxes_.Find();
	if(!data)return;
	for (int iTarget = 0; iTarget < data->targets.size(); iTarget++) {
		ref_count_weak_ptr<StgIntersectionTarget>::unsync target = data->targets[iTarget];
		target->SetObject({});
	}
	data->targets.clear();
}
void StgIntersectionObject::AddIntersectionRelativeTarget(ref_count_ptr<StgIntersectionTarget>::unsync target)
{
	auto* data=&boxes_.Get();
	data->targets.push_back(target);
	int shape = target->GetShape();
	if (shape == StgIntersectionTarget::SHAPE_CIRCLE) {
		StgIntersectionTarget_Circle* tTarget = (StgIntersectionTarget_Circle*)target.GetPointer();
		data->circles.push_back(tTarget->GetCircle());
	} else if (shape == StgIntersectionTarget::SHAPE_LINE) {
		StgIntersectionTarget_Line* tTarget = (StgIntersectionTarget_Line*)target.GetPointer();
		data->lines.push_back(tTarget->GetLine());
	}
}
void StgIntersectionObject::UpdateIntersectionRelativeTarget(int posX, int posY, double angle)
{
	int iCircle = 0;
	int iLine = 0;
	auto* data=boxes_.Find();
	if(!data)return;
	for (int iTarget = 0; iTarget < data->targets.size(); iTarget++) {
		ref_count_ptr<StgIntersectionTarget>::unsync target = data->targets[iTarget];
		int shape = target->GetShape();
		if (shape == StgIntersectionTarget::SHAPE_CIRCLE) {
			StgIntersectionTarget_Circle* tTarget = (StgIntersectionTarget_Circle*)target.GetPointer();
			DxCircle org = data->circles[iCircle];
			int px = org.GetX() + posX;
			int py = org.GetY() + posY;

			DxCircle circle = tTarget->GetCircle();
			circle.SetX(px);
			circle.SetY(py);
			tTarget->SetCircle(circle);
			iCircle++;
		} else if (shape == StgIntersectionTarget::SHAPE_LINE) {
			StgIntersectionTarget_Line* tTarget = (StgIntersectionTarget_Line*)target.GetPointer();
			iLine++;
		}
	}
}
void StgIntersectionObject::RegistIntersectionRelativeTarget(StgIntersectionManager* manager)
{
	auto* data=boxes_.Find();
	if(!data)return;
	for (int iTarget = 0; iTarget < data->targets.size(); iTarget++) {
		ref_count_ptr<StgIntersectionTarget>::unsync target = data->targets[iTarget];
		manager->AddTarget(target);
	}
}
int StgIntersectionObject::GetDxScriptObjectID()
{
	int res = DxScript::ID_INVALID;
	StgEnemyObject* objEnemy = dynamic_cast<StgEnemyObject*>(this);
	if (objEnemy != NULL) {
		res = objEnemy->GetObjectID();
	}

	return res;
}

/**********************************************************
//StgIntersectionTarget
**********************************************************/
ref_count_weak_ptr<StgIntersectionObject>::unsync StgIntersectionTarget::GetObject(){
    if(!world)return obj_;
    if(!world->Same(normal,generation))return {};
    return world->Hit(normal,true);
}
void StgIntersectionTarget::ClearObjectIntersectedIdList()
{
	if (obj_ != NULL) {
		obj_->ClearIntersectedIdList();
	}
}
std::wstring StgIntersectionTarget::GetInfoAsString()
{
	std::wstring res;
	res += L"type[";
	switch (typeTarget_) {
	case TYPE_PLAYER:
		res += L"PLAYER";
		break;
	case TYPE_PLAYER_SHOT:
		res += L"PLAYER_SHOT";
		break;
	case TYPE_PLAYER_SPELL:
		res += L"PLAYER_SPELL";
		break;
	case TYPE_ENEMY:
		res += L"ENEMY";
		break;
	case TYPE_ENEMY_SHOT:
		res += L"ENEMY_SHOT";
		break;
	}
	res += L"] ";

	res += L"shape[";
	switch (shape_) {
	case SHAPE_CIRCLE:
		res += L"CIRCLE";
		break;
	case SHAPE_LINE:
		res += L"LINE";
		break;
	}
	res += L"] ";

	res += StringUtility::Format(L"address[%p] ", static_cast<void*>(this));

	res += L"obj[";
	if (obj_ == NULL) {
		res += L"NULL";
	} else {
		ref_count_weak_ptr<DxScriptObjectBase>::unsync dxObj = ref_count_weak_ptr<DxScriptObjectBase>::unsync::DownCast(obj_);
		if (dxObj == NULL)
			res += L"UNKNOWN";
		else {
			void* address = dxObj.GetPointer();
			char* className = (char*)typeid(*this).name();
			res += StringUtility::Format(L"ref=%d, delete=%s, active=%s, class=%s[%p]",
				dxObj.GetReferenceCount(),
				dxObj->IsDeleted() ? L"true" : L"false",
				dxObj->IsActive() ? L"true" : L"false",
				className, address);
		}
	}
	res += L"] ";

	return res;
}
