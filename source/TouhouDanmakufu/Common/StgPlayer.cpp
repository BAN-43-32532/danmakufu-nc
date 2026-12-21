#include "StgPlayer.hpp"
import std;
#include "StgSystem.hpp"

/**********************************************************
//StgPlayerObject
**********************************************************/
StgPlayerObject::StgPlayerObject(StgStageController* stageController)
	: DxScriptPrimitiveObject2D(Shape::sprite), StgMoveObject(stageController)
{
	move_part_=this;
	stageController_ = stageController;
	typeObject_ = StgStageScript::OBJ_PLAYER;

	infoPlayer_ = new StgPlayerInformation();
	RECT rcStgFrame = stageController_->GetStageInformation()->GetStgFrameRect();
	int stgWidth = rcStgFrame.right - rcStgFrame.left;
	int stgHeight = rcStgFrame.bottom - rcStgFrame.top;

	SetRenderPriority(0.30);
    core_.clip={0,0,stgWidth,stgHeight};
	_InitializeRebirth();
}
StgPlayerObject::~StgPlayerObject()
{
}
void StgPlayerObject::_InitializeRebirth()
{
	RECT rcStgFrame = stageController_->GetStageInformation()->GetStgFrameRect();
	int stgWidth = rcStgFrame.right - rcStgFrame.left;
	int stgHeight = rcStgFrame.bottom - rcStgFrame.top;

	SetX(stgWidth / 2);
	SetY(rcStgFrame.bottom - 48);
}
void StgPlayerObject::Work(){
    auto* input=EDirectInput::GetInstance();
    auto* scripts=stageController_->GetScriptManagerP();
    ClearIntersected();
    core_.tick(*infoPlayer_,{
        [&](int id){
            gstd::value const args[]{script_->CreateRealValue(id)};
            script_->RequestEvent(StgStagePlayerScript::EV_HIT,args);
        },
        [&]{
            if(listGrazedShot_.empty())return;
            auto payload=ShotContact::GrazePayload(*script_,listGrazedShot_);
            script_->RequestEvent(StgStagePlayerScript::EV_GRAZE,payload);
            auto item=stageController_->GetScriptManagerR()->GetItemScript();
            if(item!=NULL)item->RequestEvent(StgStagePlayerScript::EV_GRAZE,payload);
        },
        [&]{return input->GetVirtualKeyState(EDirectInput::KEY_BOMB)==KEY_PUSH;},
        [&]{CallSpell();},[&]{_AddIntersection();},
        [&]{
            auto boss=stageController_->GetEnemyManager()->GetBossSceneObject();
            if(boss==NULL)return false;
            boss->AddPlayerShootDownCount();
            return boss->GetActiveData()->IsLastSpell();
        },
        [&]{scripts->RequestEventAll(StgStagePlayerScript::EV_PLAYER_SHOOTDOWN);},
        [&](bool visible){bVisible_=visible;},[&]{_InitializeRebirth();},
        [&]{scripts->RequestEventAll(StgStageScript::EV_PLAYER_REBIRTH);}
    });
    listGrazedShot_.clear();
}
void StgPlayerObject::Move(){if(core_.movable())_Move();}
void StgPlayerObject::_Move(){
    auto* input=EDirectInput::GetInstance();
    auto key=[&](int id){
        auto state=input->GetVirtualKeyState(id);
        return state==KEY_PUSH||state==KEY_HOLD;
    };
    auto pos=core_.move({posX_,posY_},{key(EDirectInput::KEY_LEFT),key(EDirectInput::KEY_RIGHT),
        key(EDirectInput::KEY_UP),key(EDirectInput::KEY_DOWN),key(EDirectInput::KEY_SLOWMOVE)});
    SetX(pos.x);SetY(pos.y);
}
void StgPlayerObject::_AddIntersection()
{
	StgIntersectionManager* intersectionManager = stageController_->GetIntersectionManager();

	UpdateIntersectionRelativeTarget(posX_, posY_, 0);
	RegistIntersectionRelativeTarget(intersectionManager);
}
bool StgPlayerObject::_IsValidSpell(){
    return core_.can_cast()&&(objSpell_==NULL||objSpell_->IsDeleted());
}
void StgPlayerObject::CallSpell()
{
	if (!_IsValidSpell())
		return;
	if (!IsPermitSpell())
		return;

	ref_count_ptr<StgStageScriptObjectManager> objectManager = stageController_->GetMainObjectManager();
	objSpell_ = new StgPlayerSpellManageObject();
	int idSpell = objectManager->AddObject(objSpell_);

	gstd::value vUse = script_->RequestEvent(StgStagePlayerScript::EV_REQUEST_SPELL);
	if (!script_->IsBooleanValue(vUse))
		return stageController_->GetSystemInformation()->SetError(L"@Event(EV_REQUEST_SPELL) must return a boolean value.");
	bool bUse = vUse.as_boolean();
	if (!bUse) {
		objSpell_ = NULL;
		objectManager->DeleteObject(idSpell);
		return;
	}

    core_.accept_spell(*infoPlayer_);
	StgEnemyManager* enemyManager = stageController_->GetEnemyManager();
	ref_count_ptr<StgEnemyBossSceneObject>::unsync objBossScene = enemyManager->GetBossSceneObject();
	if (objBossScene != NULL) {
		objBossScene->AddPlayerSpellCount();
	}

	StgStageScriptManager* scriptManager = stageController_->GetScriptManagerP();
	scriptManager->RequestEventAll(StgStageScript::EV_PLAYER_SPELL);
}

void StgPlayerObject::Intersect(ref_count_ptr<StgIntersectionTarget>::unsync ownTarget, ref_count_ptr<StgIntersectionTarget>::unsync otherTarget)
{
    auto* own=static_cast<StgIntersectionTarget_Player*>(ownTarget.GetPointer());
    auto object_id=[&]<class T>()->std::optional<int>{
        auto obj=ref_count_weak_ptr<T>::unsync::DownCast(otherTarget->GetObject());
        if(obj==NULL)return {};
        return obj->GetObjectID();
    };
    core_.contact(static_cast<collision::TargetType>(otherTarget->GetTargetType()),own->IsGraze(),
        [&]{return object_id.operator()<StgShotObject>();},[&]{return object_id.operator()<StgEnemyObject>();},
        [&]{
            auto* shot=static_cast<StgShotObject*>(otherTarget->GetObject().GetPointer());
            auto* world=otherTarget->world;
            if(!shot||!shot->IsValidGraze()||!world||!world->Same(otherTarget->normal,otherTarget->generation))return;
            listGrazedShot_.push_back(*world->Extras().contacts.find(otherTarget->normal));
            stageController_->GetStageInformation()->AddGraze(1);
        });
}
ref_count_ptr<StgPlayerObject>::unsync StgPlayerObject::GetOwnObject()
{
	return ref_count_ptr<StgPlayerObject>::unsync::DownCast(stageController_->GetMainRenderObject(idObject_));
}
bool StgPlayerObject::IsPermitShot()
{
	//以下のとき不可
	//・会話中
	return !core_.forbid_shot;
}
bool StgPlayerObject::IsPermitSpell()
{
	//以下のとき不可
	//・会話中
	//・ラストスペル中
	StgEnemyManager* enemyManager = stageController_->GetEnemyManager();
	bool bEnemyLastSpell = false;
	ref_count_ptr<StgEnemyBossSceneObject>::unsync objBossScene = enemyManager->GetBossSceneObject();
	if (objBossScene != NULL) {
		ref_count_ptr<StgEnemyBossSceneData>::unsync data = objBossScene->GetActiveData();
		if (data != NULL && data->IsLastSpell())
			bEnemyLastSpell = true;
	}

	return !bEnemyLastSpell && !core_.forbid_spell;
}
bool StgPlayerObject::IsWaitLastSpell()
{
	bool res = IsPermitSpell() && GetState() == STATE_HIT;
	return res;
}

/**********************************************************
//StgPlayerSpellObject
**********************************************************/
StgPlayerSpellObject::StgPlayerSpellObject(StgStageController* stageController)
{
	stageController_ = stageController;
	damage_ = 0;
	bEraseShot_ = true;
	life_ = 256 * 256 * 256;
}
void StgPlayerSpellObject::Work()
{
	if (IsDeleted())
		return;
	if (life_ <= 0) {
		ref_count_ptr<StgStageScriptObjectManager> objectManager = stageController_->GetMainObjectManager();
		objectManager->DeleteObject(idObject_);
	}
}
void StgPlayerSpellObject::Intersect(ref_count_ptr<StgIntersectionTarget>::unsync ownTarget, ref_count_ptr<StgIntersectionTarget>::unsync otherTarget)
{
	double damage = 0;
	int otherType = otherTarget->GetTargetType();
	switch (otherType) {
	case StgIntersectionTarget::TYPE_ENEMY:
	case StgIntersectionTarget::TYPE_ENEMY_SHOT:
		damage = 1;
		break;
	}
	life_ -= damage;
	life_ = max(life_, 0);
}
