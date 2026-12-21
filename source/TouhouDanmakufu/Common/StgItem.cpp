#include "StgItem.hpp"
import std;
#include "StgPlayer.hpp"
#include "StgStageScript.hpp"
#include "StgSystem.hpp"
import dnc.engine.math;
import dnc.engine.simd;

/**********************************************************
//StgItemManager
**********************************************************/
StgItemManager::StgItemManager(StgStageController* stageController)
{
	stageController_ = stageController;
    objects_=stageController->GetMainObjectManager().GetPointer();
	listItemData_ = new StgItemDataList();

	std::wstring dir = EPathProperty::GetSystemImageDirectory();

	listSpriteItem_ = new SpriteList2D();
	std::wstring pathItem = dir + L"System_Stg_Item.png";
	ref_count_ptr<Texture> textureItem = new Texture();
	textureItem->CreateFromFile(pathItem);
	listSpriteItem_->SetTexture(textureItem);

	listSpriteDigit_ = new SpriteList2D();
    listSpriteItem_->item_quads=listSpriteDigit_->item_quads=true;
	std::wstring pathDigit = dir + L"System_Stg_Digit.png";
	ref_count_ptr<Texture> textureDigit = new Texture();
	textureDigit->CreateFromFile(pathDigit);
	listSpriteDigit_->SetTexture(textureDigit);

	bDefaultBonusItemEnable_ = true;
	collection_.all = false;
}
StgItemManager::~StgItemManager()
{
}
int StgItemManager::CreateItem(int type,_int64 owner,bool active){
    if((type<ITEM_1UP||type>ITEM_BONUS)&&type!=ITEM_USER)return DxScript::ID_INVALID;
    int id=Objects().AddItem(type,owner);
    if(active)AddItem(id);
    return id;
}
void StgItemManager::AddItem(int id){
    auto& objects=Objects();
    if(!objects.Item(id))return;
    listObj_.push_back({id,objects.RetainItem(id)});
    objects.ActivateObject(id,true);
}
void StgItemManager::Bonus(double x,double y){
    auto* move=Objects().Movement(CreateItem(ITEM_BONUS));
    move->SetPositionX(x);
    move->SetPositionY(y);
}
void StgItemManager::Work(){
    auto player=stageController_->GetPlayerObject();
    double px=player->GetX(),py=player->GetY(),radius=player->GetItemIntersectionRadius();
    int line=player->GetAutoItemCollectY();
    auto& objects=Objects();
    collection_.work(listObj_,{{px,py},radius,line},objects.items_,
        [&](auto entry)->std::optional<unsigned>{
            if(!objects.CurrentItem(entry.id,entry.ticket))return {};
            return objects.Index(entry.id);
        },[&](auto e){objects.DropItem(e.id,e.ticket);},[&](int id){return objects.Movement(id);},
        [&]{return player->GetState()==StgPlayerObject::STATE_NORMAL;},[&](int id){Collect(id);});
}
void StgItemManager::Render(int targetPriority)
{
	DirectGraphics* graphics = DirectGraphics::GetBase();
	graphics->SetZBufferEnable(false);
	graphics->SetZWriteEnalbe(false);
	graphics->SetCullingMode(D3DCULL_NONE);
	graphics->SetLightingEnable(false);

	//フォグを解除する
	DWORD bEnableFog = FALSE;
	bEnableFog=graphics->IsFogEnable();
	if (bEnableFog)
		graphics->SetFogEnable(false);

	//拡大率など計算
	DxCamera2D* camera = graphics->GetCamera2D().GetPointer();
	engine::math::Mat4 matCamera = woo::matrix(camera->GetMatrix());

    auto& objects=Objects();
    for(auto [id,ticket]:listObj_){
        if(!objects.CurrentItem(id,ticket))continue;
        auto row=objects.Index(id);
        int priority=int(objects.items_.priority[row]*(objects.GetRenderBucketCapacity()-1)+.5);
        if(priority==targetPriority)Draw(id,matCamera);
    }
	int countBlendType = StgItemDataList::RENDER_TYPE_COUNT;
	int blendMode[] = { DirectGraphics::MODE_BLEND_ADD_ARGB, DirectGraphics::MODE_BLEND_ADD_RGB, DirectGraphics::MODE_BLEND_ALPHA };
	int typeRender[] = { StgShotDataList::RENDER_ADD_ARGB, StgShotDataList::RENDER_ADD_RGB, StgShotDataList::RENDER_ALPHA };
	ref_count_ptr<SpriteList2D>::unsync listSprite[] = { listSpriteDigit_, listSpriteItem_ };
	for (int iBlend = 0; iBlend < countBlendType; iBlend++) {
		graphics->SetBlendMode(blendMode[iBlend]);
		if (blendMode[iBlend] == DirectGraphics::MODE_BLEND_ADD_ARGB) {
			listSpriteDigit_->Render();
			listSpriteDigit_->ClearVertexCount();
		} else if (blendMode[iBlend] == DirectGraphics::MODE_BLEND_ALPHA) {
			listSpriteItem_->Render();
			listSpriteItem_->ClearVertexCount();
		}

		std::vector<ref_count_ptr<StgItemRenderer>::unsync>* listRenderer = listItemData_->GetRendererList(typeRender[iBlend]);
		int iRender = 0;
		for (iRender = 0; iRender < listRenderer->size(); iRender++)
			(listRenderer->at(iRender))->Render();
	}

	if (bEnableFog)
		graphics->SetFogEnable(true);
}
std::vector<bool> StgItemManager::GetValidRenderPriorityList()
{
	std::vector<bool> res;
	ref_count_ptr<StgStageScriptObjectManager> objectManager = stageController_->GetMainObjectManager();
	res.resize(objectManager->GetRenderBucketCapacity());

    for(auto [id,ticket]:listObj_){
        if(!objectManager->CurrentItem(id,ticket))continue;
        int priority=int(objectManager->items_.priority[objectManager->Index(id)]*(res.size()-1)+.5);
        if(unsigned(priority)<res.size())res[priority]=true;
    }
	return res;
}

bool StgItemManager::LoadItemData(std::wstring path, bool bReload)
{
	return listItemData_->AddItemDataList(path, bReload);
}
void StgItemManager::CollectItemsAll()
{
	collection_.all = true;
}
void StgItemManager::CollectItemsByType(int type)
{
	collection_.types.insert(type);
}
void StgItemManager::CollectItemsInCircle(DxCircle circle)
{
	collection_.circles.push_back({{circle.GetX(),circle.GetY()},circle.GetR()});
}
void StgItemManager::CancelCollectItems()
{
	collection_.cancel = true;
}

/**********************************************************
//StgItemDataList
**********************************************************/
StgItemDataList::StgItemDataList()
{
	listRenderer_.resize(RENDER_TYPE_COUNT);
}
StgItemDataList::~StgItemDataList()
{
}
bool StgItemDataList::AddItemDataList(std::wstring path, bool bReload)
{
	if (!bReload && listReadPath_.find(path) != listReadPath_.end())
		return true;

	ref_count_ptr<FileReader> reader = FileManager::GetBase()->GetFileReader(path);
	if (reader == NULL || !reader->Open()) {
	    gstd::RuntimeFailure::report(ErrorUtility::GetFileNotFoundErrorMessage(path));
	    return false;
	}
	std::string source = reader->ReadAllString();

    auto loaded=engine::stg::parse_item_data(source,path,table_,[&](std::wstring const& pathImage){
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
                ref_count_ptr<StgItemRenderer>::unsync render = new StgItemRenderer();
                render->SetTexture(texture);
                listRenderer_[iRender].push_back(render);
            }
        }
        return textureIndex;
    });
    if(!loaded){
        Logger::WriteError(StringUtility::Format(L"Failed to load item data: %s\r\n\t[Line=%d] (%s)",
            PathProperty::ReduceModuleDirectory(path).c_str(),table_.error_line,loaded.error().c_str()));
        return false;
    }
    listData_.resize(table_.entries.size());
    for(auto id:table_.updated)listData_[id]=new StgItemData(this,table_.entries[id]);

	listReadPath_.insert(path);
	Logger::WriteTop(StringUtility::Format(L"Loaded item data: %s", PathProperty::ReduceModuleDirectory(path).c_str()));
		return true;
}
ref_count_ptr<Texture> const& StgItemData::GetTexture()
{
	return listItemData_->GetTexture(entry_->texture_index);
}
StgItemRenderer* StgItemData::GetRenderer()
{
	StgItemRenderer* res = NULL;
	if (entry_->render_blend == DirectGraphics::MODE_BLEND_ALPHA)
		res = listItemData_->GetRenderer(entry_->texture_index, StgItemDataList::RENDER_ALPHA).GetPointer();
	else if (entry_->render_blend == DirectGraphics::MODE_BLEND_ADD_RGB)
		res = listItemData_->GetRenderer(entry_->texture_index, StgItemDataList::RENDER_ADD_RGB).GetPointer();
	else if (entry_->render_blend == DirectGraphics::MODE_BLEND_ADD_ARGB)
		res = listItemData_->GetRenderer(entry_->texture_index, StgItemDataList::RENDER_ADD_ARGB).GetPointer();
	return res;
}
StgItemRenderer* StgItemData::GetRenderer(int type)
{
	return listItemData_->GetRenderer(entry_->texture_index, type).GetPointer();
}

/**********************************************************
//StgItemRenderer
**********************************************************/
void StgItemRenderer::Render() {
    if(batch.vertices.empty())return;
    DirectGraphics::GetBase()->session.draw(typePrimitive_,_GetPrimitiveCount(),batch.vertices.data(),
        vertexIndices_,texture_[0].GetPointer(),0,true);
    batch.clear();
}

void StgItemManager::Clip(int id){
    auto* m=Objects().Movement(id);
    auto* g=DirectGraphics::GetBase();
    if(engine::stg::ItemFrame{{m->GetPositionX(),m->GetPositionY()}}.outside(
        {float(g->GetScreenWidth()),float(g->GetScreenHeight())}))Objects().DeleteObject(id);
}
void StgItemManager::Tick(int id){
    auto& objects=Objects();
    auto* m=objects.Movement(id);
    engine::stg::tick_item(objects.items_,objects.Index(id),*m,[&]{
        auto p=stageController_->GetPlayerObject();
        return engine::stg::Position{p->GetX(),p->GetY()};
    },[&]{m->_Move();},[&]{return stageController_->GetPlayerObject()->GetState()==StgPlayerObject::STATE_NORMAL;},
    [&]{Collect(id);},[&]{objects.DeleteObject(id);},[&]{Clip(id);});
}
void StgItemManager::SetImage(int id,int image){
    auto& objects=Objects();
    auto row=objects.Index(id);
    if(!objects.items_.flags[row].user)return;
    objects.items_.image[row]=image;
    auto data=listItemData_->GetData(image);
    if(data!=NULL)objects.items_.type[row]=data->GetItemType();
}
void StgItemManager::Collect(int id){
    auto& objects=Objects();
    auto& items=objects.items_;
    auto row=objects.Index(id);
    auto flags=items.flags[row];
    engine::stg::Pickup{items.type[row],flags.user,flags.show_score,items.score[row]}.collect({
        [&](auto value){
            auto* source=objects.Movement(id);
            auto x=source->GetPositionX(),y=source->GetPositionY();
            auto popup=CreateItem(ITEM_SCORE);
            auto* m=objects.Movement(popup);
            m->SetPositionX(x);m->SetPositionY(y);
            items.score[objects.Index(popup)]=value;
        },
        [&](auto value){stageController_->GetStageInformation()->AddScore(value);},
        [&](int type,bool user){
            gstd::value const args[]{gstd::value(&gstd::real_descriptor,double(type)),gstd::value(&gstd::real_descriptor,double(id))};
            if(!user)_NotifyEventToPlayerScript(args);
            _NotifyEventToItemScript(args);
        },
        [&]{objects.DeleteObject(id);}
    });
}
void StgItemManager::_NotifyEventToPlayerScript(std::span<gstd::value const> args)
{
	//自機スクリプトへ通知
	ref_count_ptr<StgPlayerObject>::unsync player = stageController_->GetPlayerObject();
	StgStagePlayerScript* scriptPlayer = player->GetPlayerScript();
	scriptPlayer->RequestEvent(StgStageItemScript::EV_GET_ITEM, args);
}
void StgItemManager::_NotifyEventToItemScript(std::span<gstd::value const> args)
{
	//アイテムスクリプトへ通知
	StgStageScriptManager* stageScriptManager = stageController_->GetScriptManagerP();
	_int64 idItemScript = stageScriptManager->GetItemScriptID();
	if (idItemScript != StgControlScriptManager::ID_INVALID) {
		ref_count_ptr<ManagedScript> scriptItem = stageScriptManager->GetScript(idItemScript);
		if (scriptItem != NULL) {
			scriptItem->RequestEvent(StgStageItemScript::EV_GET_ITEM, args);
		}
	}
}
void StgItemManager::Draw(int id,engine::math::Mat4 mat){
    auto& objects=Objects();
    auto& items=objects.items_;
    auto row=objects.Index(id);
    if(items.flags[row].user){DrawUser(id,mat);return;}
    auto* m=objects.Movement(id);
    engine::stg::Position pos{m->GetPositionX(),m->GetPositionY()};
    if(items.type[row]!=ITEM_SCORE){
        auto icon=engine::stg::item_icon(items.type[row],pos);
        auto* renderer=GetItemRenderer();
        auto r=icon.src;
        RECT_D src{double(r.left),double(r.top),double(r.right),double(r.bottom)};
        renderer->SetColor(icon.color);
        renderer->SetPosition(pos.x,icon.y,0);
        renderer->SetScaleXYZ(icon.scale,icon.scale,icon.scale);
        renderer->SetSourceRect(src);
        renderer->SetDestinationCenter();
        renderer->AddVertex();
        return;
    }
    auto* renderer=GetDigitRenderer();
    renderer->SetScaleXYZ(1,1,1);
    renderer->SetColor(items.color[row]);
    renderer->SetPosition(0,0,0);
    auto emit=[&](auto digit){
        RECT_D src{double(digit.src.left),0.,double(digit.src.right),31.};
        RECT_D dest{digit.left,digit.top,digit.right,digit.bottom};
        renderer->SetSourceRect(src);
        renderer->SetDestinationRect(dest);
        renderer->AddVertex();
    };
    engine::stg::digits(items.score[row],pos,emit);
}
void StgItemManager::DrawUser(int id,engine::math::Mat4 mat){
    auto& items=Objects().items_;
    auto r=Objects().Index(id);
    if(!items.flags[r].visible)return;
    auto def=listItemData_->GetData(items.image[r]);
    if(def==NULL)return;
    auto* renderer=def->GetRenderer();
    if(!renderer)return;
    auto* m=Objects().Movement(id);
    auto const& texture=def->GetTexture();
    engine::stg::ItemDraw{{m->GetPositionX(),m->GetPositionY()},items.angle[r],items.scale[r],
        items.z[r],items.color[r],items.age[r],items.blend[r]}.render(def->entry(),
        {float(texture->GetWidth()),float(texture->GetHeight())},mat,renderer->batch);
}
