#include "StgShot.hpp"
import std;
#include "StgIntersection.hpp"
#include "StgItem.hpp"
#include "StgSystem.hpp"
import dnc.engine.math;
import dnc.engine.simd;

/**********************************************************
//StgShotManager
**********************************************************/
StgShotManager::StgShotManager(StgStageController* stageController)
{
	stageController_ = stageController;

	listPlayerShotData_ = new StgShotDataList();
	listEnemyShotData_ = new StgShotDataList();
}
void StgShotManager::AddShot(ShotView obj){
    if(std::exchange(obj.data.rules[obj.row].registered,true))return;
    listObj_.push_back({obj.idObject_,obj.objects->RetainItem(obj.idObject_)});
}
void StgShotManager::Work(){
    auto& world=*stageController_->GetMainObjectManager();
    auto retain=[&](auto e){
        if(!world.Same(e.id,e.ticket))return false;
        auto row=world.Index(e.id);
        if(world.shots_.flags[row].active)return true;
        world.shots_.rules[row].registered=false;
        return false;
    };
    auto release=[&](auto e){world.DropItem(e.id,e.ticket);};
    engine::stg::compact_shots(listObj_,retain,release);
    world.SweepShots(world.Extras().retired);
}
void StgShotManager::Render(int targetPriority)
{
	DirectGraphics* graphics = DirectGraphics::GetBase();
	graphics->SetZBufferEnable(false);
	graphics->SetZWriteEnalbe(false);
	graphics->SetCullingMode(D3DCULL_NONE);
	graphics->SetLightingEnable(false);
	// graphics->SetTextureFilter(DirectGraphics::MODE_TEXTURE_FILTER_POINT);
	// 			MODE_TEXTURE_FILTER_POINT,//補間なし
	// 			MODE_TEXTURE_FILTER_LINEAR,//線形補間
	//フォグを解除する
	DWORD bEnableFog = FALSE;
  bEnableFog       = graphics->IsFogEnable();
  if (bEnableFog)
		graphics->SetFogEnable(false);

	DxCamera2D* camera = graphics->GetCamera2D().GetPointer();
	engine::math::Mat4 matCamera = woo::matrix(camera->GetMatrix());

	auto& world=*stageController_->GetMainObjectManager();
    for(std::size_t i=0;i<listObj_.size();++i){
        auto& entry=listObj_[i];
        if(!world.Same(entry.id,entry.ticket))continue;
        ShotView obj(world,entry.id);
		if (obj->IsDeleted())
			continue;
		if (!obj->IsActive())
			continue;
		if (obj->GetRenderPriorityI() != targetPriority)
			continue;
		obj->RenderOnShotManager(matCamera);
	}

	//描画
	int countBlendType = StgShotDataList::RENDER_TYPE_COUNT;
	int blendMode[] = {
		DirectGraphics::MODE_BLEND_ADD_ARGB,
		DirectGraphics::MODE_BLEND_ADD_RGB,
		DirectGraphics::MODE_BLEND_MULTIPLY,
		DirectGraphics::MODE_BLEND_SUBTRACT,
		DirectGraphics::MODE_BLEND_INV_DESTRGB,
		DirectGraphics::MODE_BLEND_ALPHA
	};
	int typeRender[] = {
		StgShotDataList::RENDER_ADD_ARGB,
		StgShotDataList::RENDER_ADD_RGB,
		StgShotDataList::RENDER_MULTIPLY,
		StgShotDataList::RENDER_SUBTRACT,
		StgShotDataList::RENDER_INV_DESTRGB,
		StgShotDataList::RENDER_ALPHA
	};
	for (int iBlend = 0; iBlend < countBlendType; iBlend++) {
		graphics->SetBlendMode(blendMode[iBlend]);
		std::vector<ref_count_ptr<StgShotRenderer>::unsync>* listPlayer = listPlayerShotData_->GetRendererList(typeRender[iBlend]);
		int iRender = 0;
		for (iRender = 0; iRender < listPlayer->size(); iRender++)
			(listPlayer->at(iRender))->Render();

		std::vector<ref_count_ptr<StgShotRenderer>::unsync>* listEnemy = listEnemyShotData_->GetRendererList(typeRender[iBlend]);
		for (iRender = 0; iRender < listEnemy->size(); iRender++)
			(listEnemy->at(iRender))->Render();
	}

	if (bEnableFog)
		graphics->SetFogEnable(true);
}
void StgShotManager::RegistIntersectionTarget()
{
	auto& world=*stageController_->GetMainObjectManager();
    for(std::size_t i=0;i<listObj_.size();++i){
        auto& entry=listObj_[i];
        if(!world.Same(entry.id,entry.ticket))continue;
        ShotView obj(world,entry.id);
		if (!obj->IsDeleted() && obj->IsActive()) {
			if(auto hit=world.Hit(entry.id,false);hit!=NULL)hit->ClearIntersectedIdList();
            else if(auto* record=world.Extras().records.find(entry.id))record->ClearIntersectedIdList();
			obj->RegistIntersectionTarget();
		}
	}
}

bool StgShotManager::LoadPlayerShotData(std::wstring path, bool bReload)
{
	return listPlayerShotData_->AddShotDataList(path, bReload);
}
bool StgShotManager::LoadEnemyShotData(std::wstring path, bool bReload)
{
	return listEnemyShotData_->AddShotDataList(path, bReload);
}
RECT StgShotManager::GetShotAutoDeleteClipRect()
{
	ref_count_ptr<StgStageInformation> stageInfo = stageController_->GetStageInformation();
	RECT rcStgFrame = stageInfo->GetStgFrameRect();
	RECT rcClip = stageInfo->GetShotAutoDeleteClip();

	int width = rcStgFrame.right - rcStgFrame.left;
	int height = rcStgFrame.bottom - rcStgFrame.top;
	rcClip.right += width;
	rcClip.bottom += height;
	return rcClip;
}

namespace {
auto locations(StgStageScriptObjectManager& world){
    return [&world](auto e)->std::optional<engine::stg::ShotLocation>{
        if(!world.Same(e.id,e.ticket))return {};
        ShotView shot(world,e.id);
        if(shot.IsDeleted())return {};
        return engine::stg::ShotLocation{{shot.GetPositionX(),shot.GetPositionY()},shot.GetLife(),shot.GetOwnerType()};
    };
}
}
void StgShotManager::DeleteInCircle(int type,int action,int owner,int cx,int cy,double radius){
    auto manager=stageController_->GetMainObjectManager();
    auto& world=*manager;
    engine::stg::ShotArea{owner,{double(cx),double(cy)},radius,type==DEL_TYPE_SHOT}.visit(
        listObj_,locations(world),[&](int id){
            ShotView shot(world,id);
            using enum engine::stg::Removal;
            switch(engine::stg::removal_mode(action)){
            case immediate:shot.DeleteImmediate();break;
            case fade:shot.SetFadeDelete();break;
            case to_item:shot.ConvertToItem();break;
            default:break;
            }
        });
}
std::vector<int> StgShotManager::GetShotIdInCircle(int owner,int cx,int cy,int radius){
    std::vector<int> ids;
    engine::stg::ShotArea{owner,{double(cx),double(cy)},double(radius),false}.visit(
        listObj_,locations(*stageController_->GetMainObjectManager()),[&](int id){ids.push_back(id);});
    return ids;
}
int StgShotManager::GetShotCount(int typeOnwer)
{
	int res = 0;
	auto& world=*stageController_->GetMainObjectManager();
    for(std::size_t i=0;i<listObj_.size();++i){
        auto& entry=listObj_[i];
        if(!world.Same(entry.id,entry.ticket))continue;
        ShotView obj(world,entry.id);
		if (obj->IsDeleted())
			continue;

		if (typeOnwer != ShotView::OWNER_NULL && obj->GetOwnerType() != typeOnwer)
			continue;

		res++;
	}
	return res;
}
std::vector<bool> StgShotManager::GetValidRenderPriorityList()
{
	std::vector<bool> res(stageController_->GetMainObjectManager()->GetRenderBucketCapacity());

	auto& world=*stageController_->GetMainObjectManager();
    for(std::size_t i=0;i<listObj_.size();++i){
        auto& entry=listObj_[i];
        if(!world.Same(entry.id,entry.ticket))continue;
        ShotView obj(world,entry.id);
		if (obj->IsDeleted())
			continue;

        int pri=obj->GetRenderPriorityI();
        if(unsigned(pri)<res.size())res[pri]=true;
	}

	return res;
}
void StgShotManager::SetDeleteEventEnableByType(int type, bool bEnable)
{
	int bit = 0;
	switch (type) {
	case StgStageShotScript::EV_DELETE_SHOT_IMMEDIATE:
		bit = StgShotManager::BIT_EV_DELETE_IMMEDIATE;
		break;
	case StgStageShotScript::EV_DELETE_SHOT_TO_ITEM:
		bit = StgShotManager::BIT_EV_DELETE_TO_ITEM;
		break;
	case StgStageShotScript::EV_DELETE_SHOT_FADE:
		bit = StgShotManager::BIT_EV_DELETE_FADE;
		break;
	}

	if (bEnable) {
		listDeleteEventEnable_.set(bit);
	} else {
		listDeleteEventEnable_.reset(bit);
	}
}
bool StgShotManager::IsDeleteEventEnable(int bit)
{
	bool res = listDeleteEventEnable_[bit];
	return res;
}

/**********************************************************
//StgShotDataList
**********************************************************/
StgShotDataList::StgShotDataList()
{
	listRenderer_.resize(RENDER_TYPE_COUNT);
}
StgShotDataList::~StgShotDataList()
{
}
bool StgShotDataList::AddShotDataList(std::wstring path, bool bReload)
{
	if (!bReload && listReadPath_.find(path) != listReadPath_.end())
		return true;

	ref_count_ptr<FileReader> reader = FileManager::GetBase()->GetFileReader(path);
	if (reader == NULL || !reader->Open()) {
	    gstd::RuntimeFailure::report(ErrorUtility::GetFileNotFoundErrorMessage(path));
	    return false;
	}
	std::string source = reader->ReadAllString();

    auto loaded=engine::stg::parse_shot_data(source,path,table_,[&](std::wstring const& pathImage){
        ref_count_ptr<Texture> texture = new Texture();
        bool bTexture = texture->CreateFromFile(pathImage);
        if (!bTexture)
            return -1;

        int textureIndex = -1;
        for (int iTexture = 0; iTexture < listTexture_.size(); iTexture++) {
            ref_count_ptr<Texture> tSearch = listTexture_[iTexture];
            if (tSearch->GetName() == texture->GetName()) {
                textureIndex = iTexture;
                break;
            }
        }
        if (textureIndex < 0) {
            textureIndex = listTexture_.size();
            listTexture_.push_back(texture);
            for (int iRender = 0; iRender < listRenderer_.size(); iRender++) {
                ref_count_ptr<StgShotRenderer>::unsync render = new StgShotRenderer();
                render->SetTexture(texture);
                listRenderer_[iRender].push_back(render);
            }
        }
        return textureIndex;
    });
    if(!loaded){
        Logger::WriteError(StringUtility::Format(L"Failed to load shot data: %s\r\n\t[Line=%d] (%s)",
            PathProperty::ReduceModuleDirectory(path).c_str(),table_.error_line,loaded.error().c_str()));
        return false;
    }
    listData_.resize(table_.entries.size());
    for(auto id:table_.updated)listData_[id]=new StgShotData(this,table_.entries[id]);

	listReadPath_.insert(path);
	Logger::WriteTop(StringUtility::Format(L"Loaded shot data: %s", PathProperty::ReduceModuleDirectory(path).c_str()));
		return true;
}
ref_count_ptr<Texture> const& StgShotData::GetTexture()
{
	return listShotData_->GetTexture(entry_->texture_index);
}
StgShotRenderer* StgShotData::GetRenderer()
{
	StgShotRenderer* res = GetRendererFromGraphicsBlendType(entry_->render_blend);
	return res;
}
StgShotRenderer* StgShotData::GetRenderer(int type)
{
	return listShotData_->GetRenderer(entry_->texture_index, type).GetPointer();
}
StgShotRenderer* StgShotData::GetRendererFromGraphicsBlendType(int blendType)
{
	StgShotRenderer* res = NULL;
	if (blendType == DirectGraphics::MODE_BLEND_ALPHA)
		res = listShotData_->GetRenderer(entry_->texture_index, StgShotDataList::RENDER_ALPHA).GetPointer();
	else if (blendType == DirectGraphics::MODE_BLEND_ADD_RGB)
		res = listShotData_->GetRenderer(entry_->texture_index, StgShotDataList::RENDER_ADD_RGB).GetPointer();
	else if (blendType == DirectGraphics::MODE_BLEND_ADD_ARGB)
		res = listShotData_->GetRenderer(entry_->texture_index, StgShotDataList::RENDER_ADD_ARGB).GetPointer();
	else if (blendType == DirectGraphics::MODE_BLEND_MULTIPLY)
		res = listShotData_->GetRenderer(entry_->texture_index, StgShotDataList::RENDER_MULTIPLY).GetPointer();
	else if (blendType == DirectGraphics::MODE_BLEND_SUBTRACT)
		res = listShotData_->GetRenderer(entry_->texture_index, StgShotDataList::RENDER_SUBTRACT).GetPointer();
	else if (blendType == DirectGraphics::MODE_BLEND_INV_DESTRGB)
		res = listShotData_->GetRenderer(entry_->texture_index, StgShotDataList::RENDER_INV_DESTRGB).GetPointer();
	return res;
}
void StgShotRenderer::Render() {
    if(batch.vertices.empty())return;
    DirectGraphics::GetBase()->session.draw(typePrimitive_,_GetPrimitiveCount(),batch.vertices.data(),
        vertexIndices_,texture_[0].GetPointer(),0);
    batch.clear();
}

ShotView::ShotView(StgStageScriptObjectManager& manager,int id)
  :objects(&manager),stageController_(manager.Stage()),idObject_(id),
   row(manager.Shot(id)?manager.Index(id):~0u),data(manager.shots_){

}
bool ShotView::valid()const{return row!=~0u;}
bool ShotView::IsDeleted()const{return !objects->Shot(idObject_)||objects->Index(idObject_)!=row;}
bool ShotView::IsActive()const{return data.flags[row].active;}
MotionState* ShotView::motion(){return objects->Movement(idObject_);}
int ShotView::GetRenderPriorityI(){
    return int(data.priority[row]*(objects->GetRenderBucketCapacity()-1)+.5);
}
auto ShotView::RegisterTarget() -> collision::OwnerRef {
    using enum collision::TargetType;
    stageController_->GetIntersectionManager()->world=objects;
    return {unsigned(idObject_),objects->Ticket(idObject_).generation,collision::OwnerKind::world_shot,
        data.side[row]==OWNER_PLAYER?player_shot:enemy_shot,
        static_cast<unsigned char>(data.rules[row].erase?collision::erase_shot:0)};
}
// Materialize a weak callback endpoint only on a delivered contact. Player
// retains this endpoint for graze notification until the next script tick.
struct ColumnHit final:ShotContact {
    StgStageScriptObjectManager* world;
    int id;
    engine::world::Handle ticket;
    double x{},y{},damage{};
    bool spell{},erase{};
    ColumnHit(StgStageScriptObjectManager& owner,int key):world(&owner),id(key),ticket(owner.Ticket(key)){}
    bool live() const {return world && world->Same(id,ticket);}
    // Snapshot while the row and resident motion slot are still valid.
    void retire() override {
        if(live()){
            x=GetPositionX();
            y=GetPositionY();
            damage=GetDamage();
            spell=IsSpellFactor();
            erase=IsEraseShot();
        }
        world=nullptr;
    }
    int GetObjectID() override{return id;}
    bool IsValidGraze() override{return live()&&world->shots_.graze[world->Index(id)]<=0;}
    double GetPositionX() override{return live()?world->Movement(id)->GetPositionX():x;}
    double GetPositionY() override{return live()?world->Movement(id)->GetPositionY():y;}
    double GetDamage() override{return live()?world->shots_.damage[world->Index(id)]:damage;}
    bool IsSpellFactor() override{return live()?world->shots_.rules[world->Index(id)].spell:spell;}
    bool IsEraseShot() override{return live()?world->shots_.rules[world->Index(id)].erase:erase;}
    void Intersect(ref_count_ptr<StgIntersectionTarget>::unsync own,ref_count_ptr<StgIntersectionTarget>::unsync other) override {
        if(live())ShotView(*world,id).Intersect(own,other);
    }
};
auto StgStageScriptObjectManager::Hit(int id,bool create)->ref_count_weak_ptr<StgIntersectionObject>::unsync{
    if(!Shot(id))return {};
    auto& hits=Extras().contacts;
    auto* contact=hits.find(id);
    if(!contact){
        if(!create)return {};
        contact=&hits.get(id);
        *contact=new ColumnHit(*this,id);
        if(auto* record=Extras().records.find(id)){
            static_cast<IntersectionState&>(**contact)=std::move(*record);
            Extras().records.erase(id);
        }
    }
    ref_count_weak_ptr<ShotContact>::unsync weak=*contact;
    return weak;
}
void ShotView::AddShot(int frame,int id,int radius,int angle){
    if(!objects->Shot(id))return;
    objects->ActivateObject(id,false);
    auto& queue=objects->Extras().pending.get(idObject_);
    queue.add({unsigned(frame),unsigned(id),double(radius),double(angle),objects->Ticket(id)});
}
void ShotView::_AddReservedShotWork(){
    auto* q=objects->Extras().pending.find(idObject_);
    if(!q)return;
    q->step([&](auto const& entry){
        if(!objects->Same(entry.id,entry.ticket))return;
        ShotView child(*objects,entry.id);
        if(!child.valid()||child.IsDeleted())return;
        bool straight=form()==Beam::straight;
        auto angle=(straight?data.lasers.direction[slot()]:GetDirectionAngle())+entry.angle;
        auto direction=engine::simd::sincos(Math::DegreeToRadian(angle));
        auto x=GetPositionX()+child.GetPositionX()+entry.radius*direction.cosine;
        auto y=GetPositionY()+child.GetPositionY()+entry.radius*direction.sine;
        if(straight){
            auto* moving=child.motion();
            auto original=child.GetDirectionAngle();
            moving->SetPositionX(x);
            moving->SetPositionY(y);
            moving->SetDirectionAngle(angle+original);
        }else{
            child.SetX(x);
            child.SetY(y);
        }
        stageController_->GetShotManager()->AddShot(child);
        objects->ActivateObject(entry.id,true);
    });
}
void ShotView::check_end(bool clock){
    auto core=engine::stg::ShotCore{data,row};
    auto result=core.finish(clock,[&]{
        auto r=stageController_->GetShotManager()->GetShotAutoDeleteClipRect();
        return core.geometry(*motion(),form()==Beam::curve?&history():nullptr).outside(
            {int(r.left),int(r.top),int(r.right),int(r.bottom)});
    });
    using enum engine::stg::Removal;
    switch(result){
    case immediate: DeleteImmediate();break;
    case fade:SetFadeDelete();break;
    case faded:_SendDeleteEvent(StgShotManager::BIT_EV_DELETE_FADE);[[fallthrough]];
    case clip:objects->DeleteObject(idObject_);break;
    default:break;
    }
}
void ShotView::Work(){
    engine::stg::ShotCore{data,row}.advance(*motion(),form()==Beam::curve?&history():nullptr,{
        [&]{motion()->_Move();},[&](int id){SetShotDataID(id);},[&]{_AddReservedShotWork();},
        [&]{check_end(true);},[&]{return IsDeleted();}});
}
void ShotView::_SendDeleteEvent(int bit,std::optional<POINT> snapshot){
    if(!snapshot && data.side[row]!=OWNER_ENEMY)return;
    auto scriptShot=stageController_->GetScriptManagerP()->GetShotScript();
    if(scriptShot==NULL || !stageController_->GetShotManager()->IsDeleteEventEnable(bit))return;
    POINT point=snapshot?*snapshot:POINT{LONG(GetPositionX()),LONG(GetPositionY())};
    double const listPos[]{double(point.x),double(point.y)};
    int typeEvent=bit==StgShotManager::BIT_EV_DELETE_IMMEDIATE?StgStageShotScript::EV_DELETE_SHOT_IMMEDIATE:
        bit==StgShotManager::BIT_EV_DELETE_TO_ITEM?StgStageShotScript::EV_DELETE_SHOT_TO_ITEM:StgStageShotScript::EV_DELETE_SHOT_FADE;
	gstd::value const listScriptValue[]{scriptShot->CreateRealValue(idObject_),scriptShot->CreateRealArrayValue(listPos)};
	scriptShot->RequestEvent(typeEvent, listScriptValue);
}
StgShotData* ShotView::_GetShotData()
{
    auto* manager=stageController_->GetShotManager();
    auto* list=data.side[row]==OWNER_PLAYER?manager->GetPlayerShotDataList():manager->GetEnemyShotDataList();
    return list?list->GetData(data.image[row]).GetPointer():nullptr;
}
void ShotView::ConvertToItem(){
    if(IsDeleted())return;
    auto ticket=objects->Ticket(idObject_);
    if(data.rules[row].convert){
        bool enemy=data.side[row]==OWNER_ENEMY;
        int x=GetPositionX(),y=GetPositionY();
        convert_beam();
        if(enemy)_SendDeleteEvent(StgShotManager::BIT_EV_DELETE_TO_ITEM,POINT{x,y});
    }
    if(objects->Same(idObject_,ticket))objects->DeleteObject(idObject_);
}
void ShotView::DeleteImmediate(){
	if (IsDeleted())
		return;

	_SendDeleteEvent(StgShotManager::BIT_EV_DELETE_IMMEDIATE);

	ref_count_ptr<StgStageScriptObjectManager> objectManager = stageController_->GetMainObjectManager();
	objectManager->DeleteObject(idObject_);
}

void ShotView::_AddIntersectionRelativeTarget(){
    auto* manager=stageController_->GetIntersectionManager();
    auto& shapes=manager->scratch;
    GetIntersectionTargetList(shapes);
    if(shapes.circles.empty()&&shapes.lines.empty())return;
    if(form()==Beam::normal && data.side[row]!=OWNER_PLAYER){
        // Woo discards the entire shot only if every clipped circle collapses.
        bool invalid=true;
        for(auto c:shapes.circles)if(manager->visible(c)){invalid=false;break;}
        if(invalid){
            auto player=stageController_->GetPlayerObject();
            if(player==NULL)return;
            auto clip=player->GetClip();
            if(clip.left>=0 && clip.top>=0)return;
        }
    }
    auto owner=RegisterTarget();
    for(auto c:shapes.circles)manager->AddTarget(c,owner);
    for(auto const& l:shapes.lines)manager->AddTarget(l,owner);
}
void ShotView::GetIntersectionTargetList(StgShapes& out){
    out.clear();
    if(data.delay[row]>0||data.fade[row]>=0||IsDeleted()||data.rules[row].custom||!data.rules[row].collision)return;
    auto* shotData=_GetShotData();
    if(!shotData)return;
    engine::stg::ShotCore{data,row}.geometry(*motion(),form()==Beam::curve?&history():nullptr)
        .targets(out,shotData->entry(),data.angle[row].z,GetOwnerType()==OWNER_PLAYER);
}
void ShotView::RenderOnShotManager(engine::math::Mat4& camera){
    if(!data.flags[row].visible)return;
    auto* shot=_GetShotData();
    if(!shot)return;
    auto const& texture=shot->GetTexture();
    engine::stg::ShotDraw draw{{GetPositionX(),GetPositionY()},GetDirectionAngle(),data.z[row],
        data.angle[row],data.scale[row],data.color[row],data.age[row],data.delay[row],data.fade[row],
        data.blend[row],data.source_blend[row],stageController_->GetShotManager()->delay_blend,
        form(),data.lasers,slot(),form()==Beam::curve?&history():nullptr};
    draw.render(shot->entry(),{float(texture->GetWidth()),float(texture->GetHeight())},camera,[&](int mode){
        auto* renderer=shot->GetRendererFromGraphicsBlendType(mode);
        return renderer?&renderer->batch:nullptr;
    });
}
void ShotView::Intersect(ref_count_ptr<StgIntersectionTarget>::unsync,ref_count_ptr<StgIntersectionTarget>::unsync other){
    auto type=static_cast<collision::TargetType>(other->GetTargetType());
    bool erase=false;
    if(type==collision::TargetType::player_shot){
        if(auto* shot=static_cast<ShotContact*>(other->GetObject().GetPointer()))erase=shot->IsEraseShot();
    }else if(type==collision::TargetType::player_spell){
        if(auto* spell=static_cast<StgPlayerSpellObject*>(other->GetObject().GetPointer()))erase=spell->IsEraseShot();
    }
    engine::stg::ShotCore{data,row}.hit(type,erase,[&]{ConvertToItem();},[&]{return IsDeleted();});
}
void ShotView::RegistIntersectionTarget(){
    if(data.rules[row].custom||data.delay[row]>0||data.fade[row]>=0)return;
    if(auto hit=objects->Hit(idObject_,false);hit!=NULL)hit->ClearIntersected();
    else if(auto* record=objects->Extras().records.find(idObject_))record->ClearIntersected();
    _AddIntersectionRelativeTarget();
}
void ShotView::SetShotDataID(int id){
    engine::stg::ShotCore{data,row}.set_image(id,[&]{
        auto* shot=_GetShotData();
        return shot?&shot->entry():nullptr;
    },[&](double low,double high){
        return stageController_->GetStageInformation()->GetMersenneTwister()->GetReal(low,high);
    });
}

engine::world::CurveHistory& ShotView::history(){
    return objects->Extras().curves.get(idObject_);
}
void ShotView::convert_beam(){
    auto* items=stageController_->GetItemManager();
    auto script=stageController_->GetScriptManagerP()->GetItemScript();
    bool ready=!data.delay[row];
    auto emit=[&](double x,double y){
        if(script==NULL)return;
        double const pos[]{x,y};
        gstd::value const args[]{script->CreateRealValue(idObject_),script->CreateRealArrayValue(pos)};
        script->RequestEvent(StgStageScript::EV_DELETE_SHOT_TO_ITEM,args);
    };
    auto reward=[&](double x,double y){if(items->IsDefaultBonusItemEnable())items->Bonus(x,y);};
    engine::stg::ShotCore{data,row}.geometry(*motion(),form()==Beam::curve?&history():nullptr)
        .convert(ready,emit,reward);
}
