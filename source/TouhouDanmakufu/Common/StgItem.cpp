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
	bAllItemToPlayer_ = false;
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
    auto& items=objects.items_;
    // A callback may append new registrations. Copy the ticket, not an iterator.
    std::size_t dst=0;
    for(std::size_t src=0;src<listObj_.size();++src){
        auto entry=listObj_[src];
        auto id=entry.id;
        if(!objects.CurrentItem(id,entry.ticket)){
            objects.DropItem(id,entry.ticket);
            continue;
        }
        listObj_[dst++]=entry;
        auto* mover=objects.Movement(id);
        auto x=mover->GetPositionX(),y=mover->GetPositionY();
        bool normal=player->GetState()==StgPlayerObject::STATE_NORMAL;
        if(normal && std::sqrt(gstd::Math::Square(px-x)+gstd::Math::Square(py-y))<=radius){
            Collect(id);
            if(!objects.CurrentItem(id,entry.ticket))continue;
            mover=objects.Movement(id);
        }
        auto row=objects.Index(id);
        auto& flags=items.flags[row];
        if(!normal||bCancelToPlayer_){
            if(flags.attract)mover->RefreshMotion();
            flags.attract=false;
        }else if(flags.permit){
            if(bAllItemToPlayer_||(line>=0&&py<=line)||listItemTypeToPlayer_.contains(items.type[row]))
                flags.attract=true;
            for(auto& circle:listCircleToPlayer_){
                auto d=std::sqrt(gstd::Math::Square(x-circle.GetX())+gstd::Math::Square(y-circle.GetY()));
                if(d<=circle.GetR()){flags.attract=true;break;}
            }
        }
    }
    listObj_.resize(dst);
    listItemTypeToPlayer_.clear();
    listCircleToPlayer_.clear();
    bAllItemToPlayer_=bCancelToPlayer_=false;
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
	bAllItemToPlayer_ = true;
}
void StgItemManager::CollectItemsByType(int type)
{
	listItemTypeToPlayer_.insert(type);
}
void StgItemManager::CollectItemsInCircle(DxCircle circle)
{
	listCircleToPlayer_.push_back(circle);
}
void StgItemManager::CancelCollectItems()
{
	bCancelToPlayer_ = true;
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

	Scanner scanner(source);
	auto fail = [&](std::wstring const& message) {
	    Logger::WriteError(StringUtility::Format(L"Failed to load item data: %s\r\n\t[Line=%d] (%s)", PathProperty::ReduceModuleDirectory(path).c_str(), scanner.GetCurrentLine(), message.c_str()));
	    return false;
	};
	std::vector<ref_count_ptr<StgItemData>::unsync> listData;
	std::wstring pathImage = L"";
	RECT rcDelay = { -1, -1, -1, -1 };
	while (scanner.HasNext()) {
		Token& tok = scanner.Next();
		if (tok.GetType() == Token::TK_EOF) //Eofの識別子が来たらファイルの調査終了
		{
			break;
		} else if (tok.GetType() == Token::TK_ID) {
			std::wstring element = tok.GetElement();
			if (element == L"ItemData") {
				_ScanItem(listData, scanner);
			} else if (element == L"item_image") {
				scanner.CheckType(scanner.Next(), Token::TK_EQUAL);
				pathImage = scanner.Next().GetString();
			}

			if (scanner.HasNext())
				tok = scanner.Next();
		}
	}

	//テクスチャ読み込み
	if (scanner.HasError()) return fail(scanner.GetErrorMessage());
	if (pathImage.empty())
		return fail(L"Item texture must be set.");
	std::wstring dir = PathProperty::GetFileDirectory(path);
	pathImage = StringUtility::Replace(pathImage, L"./", dir);

	ref_count_ptr<Texture> texture = new Texture();
	bool bTexture = texture->CreateFromFile(pathImage);
	if (!bTexture)
		return fail(L"Failed to load the specified item texture.");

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

	if (listData_.size() < listData.size())
		listData_.resize(listData.size());
	for (int iData = 0; iData < listData.size(); iData++) {
		ref_count_ptr<StgItemData>::unsync data = listData[iData];
		if (data == NULL)
			continue;
		data->indexTexture_ = textureIndex;
		listData_[iData] = data;
	}

	listReadPath_.insert(path);
	Logger::WriteTop(StringUtility::Format(L"Loaded item data: %s", PathProperty::ReduceModuleDirectory(path).c_str()));
		return true;
}
void StgItemDataList::_ScanItem(std::vector<ref_count_ptr<StgItemData>::unsync>& listData, Scanner& scanner)
{
	Token& tok = scanner.Next();
	if (tok.GetType() == Token::TK_NEWLINE)
		tok = scanner.Next();
	scanner.CheckType(tok, Token::TK_OPENC);

	ref_count_ptr<StgItemData>::unsync data = new StgItemData(this);
	int id = -1;
	int typeItem = -1;

	while (!scanner.HasError()) {
		tok = scanner.Next();
		if (tok.GetType() == Token::TK_CLOSEC) {
			break;
		} else if (tok.GetType() == Token::TK_ID) {
			std::wstring element = tok.GetElement();

			if (element == L"id") {
				scanner.CheckType(scanner.Next(), Token::TK_EQUAL);
				id = scanner.Next().GetInteger();
			} else if (element == L"type") {
				scanner.CheckType(scanner.Next(), Token::TK_EQUAL);
				typeItem = scanner.Next().GetInteger();
			} else if (element == L"rect") {
				std::vector<std::wstring> list = _GetArgumentList(scanner);
				if (list.size() < 4) { scanner.Fail(L"Invalid argument count"); break; }
				RECT rect;
				rect.left = StringUtility::ToInteger(list[0]);
				rect.top = StringUtility::ToInteger(list[1]);
				rect.right = StringUtility::ToInteger(list[2]);
				rect.bottom = StringUtility::ToInteger(list[3]);
				data->rcSrc_ = rect;
			} else if (element == L"out") {
				std::vector<std::wstring> list = _GetArgumentList(scanner);
				if (list.size() < 4) { scanner.Fail(L"Invalid argument count"); break; }
				RECT rect;
				rect.left = StringUtility::ToInteger(list[0]);
				rect.top = StringUtility::ToInteger(list[1]);
				rect.right = StringUtility::ToInteger(list[2]);
				rect.bottom = StringUtility::ToInteger(list[3]);
				data->rcOut_ = rect;
			} else if (element == L"render") {
				scanner.CheckType(scanner.Next(), Token::TK_EQUAL);
				std::wstring render = scanner.Next().GetElement();
				if (render == L"ADD" || render == L"ADD_RGB")
					data->typeRender_ = DirectGraphics::MODE_BLEND_ADD_RGB;
				else if (render == L"ADD_ARGB")
					data->typeRender_ = DirectGraphics::MODE_BLEND_ADD_ARGB;
			} else if (element == L"alpha") {
				scanner.CheckType(scanner.Next(), Token::TK_EQUAL);
				data->alpha_ = scanner.Next().GetInteger();
			} else if (element == L"AnimationData") {
				_ScanAnimation(data, scanner);
			}
		}
	}

	if (id >= 0) {
		if (listData.size() <= id)
			listData.resize(id + 1);

		if (typeItem < 0)
			typeItem = id;
		data->typeItem_ = typeItem;

		listData[id] = data;
	}
}
void StgItemDataList::_ScanAnimation(ref_count_ptr<StgItemData>::unsync itemData, Scanner& scanner)
{
	Token& tok = scanner.Next();
	if (tok.GetType() == Token::TK_NEWLINE)
		tok = scanner.Next();
	scanner.CheckType(tok, Token::TK_OPENC);

	while (!scanner.HasError()) {
		tok = scanner.Next();
		if (tok.GetType() == Token::TK_CLOSEC) {
			break;
		} else if (tok.GetType() == Token::TK_ID) {
			std::wstring element = tok.GetElement();

			if (element == L"animation_data") {
				std::vector<std::wstring> list = _GetArgumentList(scanner);
				if (list.size() == 5) {
					StgItemData::AnimationData anime;
					int frame = StringUtility::ToInteger(list[0]);
					RECT rcSrc = {
						StringUtility::ToInteger(list[1]),
						StringUtility::ToInteger(list[2]),
						StringUtility::ToInteger(list[3]),
						StringUtility::ToInteger(list[4]),
					};

					anime.frame_ = frame;
					anime.rcSrc_ = rcSrc;

					itemData->listAnime_.push_back(anime);
					itemData->totalAnimeFrame_ += frame;
				}
			}
		}
	}
}
std::vector<std::wstring> StgItemDataList::_GetArgumentList(Scanner& scanner)
{
	std::vector<std::wstring> res;
	scanner.CheckType(scanner.Next(), Token::TK_EQUAL);

	Token& tok = scanner.Next();

	if (tok.GetType() == Token::TK_OPENP) {
		while (!scanner.HasError()) {
			tok = scanner.Next();
			int type = tok.GetType();
			if (type == Token::TK_CLOSEP)
				break;
			else if (type != Token::TK_COMMA) {
				std::wstring str = tok.GetElement();
				res.push_back(str);
			}
		}
	} else {
		res.push_back(tok.GetElement());
	}
	return res;
}

//StgItemData
StgItemData::StgItemData(StgItemDataList* listItemData)
{
	listItemData_ = listItemData;
	typeRender_ = DirectGraphics::MODE_BLEND_ALPHA;
	SetRect(&rcSrc_, 0, 0, 0, 0);
	SetRect(&rcOut_, 0, 0, 0, 0);
	alpha_ = 255;
	totalAnimeFrame_ = 0;
}
StgItemData::~StgItemData()
{
}
RECT StgItemData::GetRect(int frame)
{
	if (totalAnimeFrame_ == 0)
		return rcSrc_;

	RECT res;
	frame = frame % totalAnimeFrame_;
	int total = 0;
	std::vector<AnimationData>::iterator itr = listAnime_.begin();
	for (; itr != listAnime_.end(); itr++) {
		// AnimationData* anime = itr;
		total += itr->frame_;
		if (total >= frame) {
			res = itr->rcSrc_;
			break;
		}
	}

	return res;
}
ref_count_ptr<Texture> const& StgItemData::GetTexture()
{
	return listItemData_->GetTexture(indexTexture_);
}
StgItemRenderer* StgItemData::GetRenderer()
{
	StgItemRenderer* res = NULL;
	if (typeRender_ == DirectGraphics::MODE_BLEND_ALPHA)
		res = listItemData_->GetRenderer(indexTexture_, StgItemDataList::RENDER_ALPHA).GetPointer();
	else if (typeRender_ == DirectGraphics::MODE_BLEND_ADD_RGB)
		res = listItemData_->GetRenderer(indexTexture_, StgItemDataList::RENDER_ADD_RGB).GetPointer();
	else if (typeRender_ == DirectGraphics::MODE_BLEND_ADD_ARGB)
		res = listItemData_->GetRenderer(indexTexture_, StgItemDataList::RENDER_ADD_ARGB).GetPointer();
	return res;
}
StgItemRenderer* StgItemData::GetRenderer(int type)
{
	return listItemData_->GetRenderer(indexTexture_, type).GetPointer();
}

/**********************************************************
//StgItemRenderer
**********************************************************/
StgItemRenderer::StgItemRenderer()
{
	countRenderVertex_ = 0;
}
int StgItemRenderer::GetVertexCount()
{
	return countRenderVertex_;
}
void StgItemRenderer::Render()
{
	if (!countRenderVertex_) return;
	DirectGraphics* graphics = DirectGraphics::GetBase();
	graphics->session.draw(typePrimitive_,_GetPrimitiveCount(),vertex_.GetPointer(),vertexIndices_,texture_[0].GetPointer(),0,true);

	//描画対象をクリアする
	countRenderVertex_ = 0;
}
void StgItemRenderer::AddVertex(VERTEX_TLX& vertex)
{
  // Woo caps this stream at 256 * 256 vertices. Start with one quad
  // and double on demand. ByteBuffer preserves previously appended vertices.
  // A texture/blend pair never submitted needs no backing pages.
  constexpr int limit = 256 * 256;
  if (countRenderVertex_ >= limit) return;
  if (countRenderVertex_ * strideVertexStreamZero_ == vertex_.GetSize()) {
    auto const capacity = countRenderVertex_ ? (std::min)(limit, 2 * countRenderVertex_) : 6;
    vertex_.SetSize(capacity * strideVertexStreamZero_);
  }
	SetVertex(countRenderVertex_, vertex);
	countRenderVertex_++;
}
void StgItemRenderer::AddSquareVertex(VERTEX_TLX* listVertex)
{
	AddVertex(listVertex[0]);
	AddVertex(listVertex[2]);
	AddVertex(listVertex[1]);
	AddVertex(listVertex[1]);
	AddVertex(listVertex[2]);
	AddVertex(listVertex[3]);
}

void StgItemManager::Clip(int id){
    auto& objects=Objects();
    auto* move=objects.Movement(id);
    auto* graphics=DirectGraphics::GetBase();
    if(move->GetPositionX() < -64 || move->GetPositionX()>graphics->GetScreenWidth()+64 ||
       move->GetPositionY()>graphics->GetScreenHeight()+64)objects.DeleteObject(id);
}
bool StgItemManager::Fade(int id){
    auto& objects=Objects();
    auto row=objects.Index(id);
    auto& ticks=objects.items_.fade[row];
    int alpha=255-ticks*8;
    objects.items_.color[row]=D3DCOLOR_ARGB(alpha,alpha,alpha,alpha);
    return ticks++>30;
}
void StgItemManager::Tick(int id){
    auto& objects=Objects();
    auto& items=objects.items_;
    auto row=objects.Index(id);
    auto* mover=objects.Movement(id);
    if(mover->GetPattern()->GetType()!=StgMovePattern::TYPE_OTHER && items.flags[row].attract){
        auto player=stageController_->GetPlayerObject();
        auto angle=::engine::math::atan2(player->GetY()-mover->GetPositionY(),player->GetX()-mover->GetPositionX());
        mover->SetSpeed(8);
        mover->SetDirectionAngle(Math::RadianToDegree(angle));
    }
    mover->_Move();
    if(items.flags[row].user)++items.age[row];
    else if(items.type[row]==ITEM_BONUS && stageController_->GetPlayerObject()->GetState()!=StgPlayerObject::STATE_NORMAL){
        Collect(id);
        return;
    }else if(items.type[row]==ITEM_SCORE && Fade(id)){
        objects.DeleteObject(id);
        return;
    }
    Clip(id);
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
    auto type=items.type[row];
    if(!flags.user && type==ITEM_SCORE)return;
    auto bonus=!flags.user && type==ITEM_BONUS;
    if(flags.user || (type>=ITEM_POWER && type<=ITEM_POINT_S) || bonus){
        auto score=items.score[row];
        if(flags.show_score||bonus){
            auto* source=objects.Movement(id);
            auto x=source->GetPositionX(),y=source->GetPositionY();
            auto popup=CreateItem(ITEM_SCORE);
            auto* motion=objects.Movement(popup);
            motion->SetPositionX(x);
            motion->SetPositionY(y);
            items.score[objects.Index(popup)]=score;
        }
        stageController_->GetStageInformation()->AddScore(score);
    }
    if(!bonus){
        gstd::value const args[]{gstd::value(&gstd::real_descriptor,double(type)),gstd::value(&gstd::real_descriptor,double(id))};
        if(!flags.user)_NotifyEventToPlayerScript(args);
        _NotifyEventToItemScript(args);
    }
    objects.DeleteObject(id);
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
    auto typeItem_=items.type[row];
    auto* motion=objects.Movement(id);
    auto score_=items.score[row];
    auto color_=items.color[row];
	SpriteList2D* renderer = typeItem_ == ITEM_SCORE ? GetDigitRenderer() : GetItemRenderer();

	if (typeItem_ != ITEM_SCORE) {
		double scale = 1.0;
		switch (typeItem_) {
		case ITEM_1UP:
		case ITEM_SPELL:
		case ITEM_POWER:
		case ITEM_POINT:
			scale = 1.0;
			break;

		case ITEM_1UP_S:
		case ITEM_SPELL_S:
		case ITEM_POWER_S:
		case ITEM_POINT_S:
		case ITEM_BONUS:
			scale = 0.75;
			break;
		}

		RECT rcSrc;
		switch (typeItem_) {
		case ITEM_1UP:
		case ITEM_1UP_S:
			SetRect(&rcSrc, 1, 1, 16, 16);
			break;
		case ITEM_SPELL:
		case ITEM_SPELL_S:
			SetRect(&rcSrc, 20, 1, 35, 16);
			break;
		case ITEM_POWER:
		case ITEM_POWER_S:
			SetRect(&rcSrc, 40, 1, 55, 16);
			break;
		case ITEM_POINT:
		case ITEM_POINT_S:
			SetRect(&rcSrc, 1, 20, 16, 35);
			break;
		case ITEM_BONUS:
			SetRect(&rcSrc, 20, 20, 35, 35);
			break;
		}

		//上にはみ出している
		double posY = motion->GetPositionY();
		D3DCOLOR color = D3DCOLOR_ARGB(255, 255, 255, 255);
		if (motion->GetPositionY() <= 0) {
			D3DCOLOR colorOver = D3DCOLOR_ARGB(255, 255, 255, 255);
			switch (typeItem_) {
			case ITEM_1UP:
			case ITEM_1UP_S:
				colorOver = D3DCOLOR_ARGB(255, 236, 0, 236);
				break;
			case ITEM_SPELL:
			case ITEM_SPELL_S:
				colorOver = D3DCOLOR_ARGB(255, 0, 160, 0);
				break;
			case ITEM_POWER:
			case ITEM_POWER_S:
				colorOver = D3DCOLOR_ARGB(255, 209, 0, 0);
				break;
			case ITEM_POINT:
			case ITEM_POINT_S:
				colorOver = D3DCOLOR_ARGB(255, 0, 0, 160);
				break;
			}
			if (color != colorOver) {
				SetRect(&rcSrc, 113, 1, 126, 10);
				posY = 6;
			}
			color = colorOver;
		}

		RECT_D rcSrcD = GetRectD(rcSrc);
		renderer->SetColor(color);
		renderer->SetPosition(motion->GetPositionX(), posY, 0);
		renderer->SetScaleXYZ(scale, scale, scale);
		renderer->SetSourceRect(rcSrcD);
		renderer->SetDestinationCenter();
		renderer->AddVertex();
	} else {
		renderer->SetScaleXYZ(1.0, 1.0, 1.0);
		renderer->SetColor(color_);
		renderer->SetPosition(0, 0, 0);

		int fontSize = 14;
		_int64 score = score_;
		std::vector<int> listNum;
		while (true) {
			int tnum = score % 10;
			score /= 10;
			listNum.push_back(tnum);
			if (score == 0)
				break;
		}
		for (int iNum = listNum.size() - 1; iNum >= 0; iNum--) {
			RECT_D rcSrc = { (double)(listNum[iNum] * 36), 0.,
				(double)((listNum[iNum] + 1) * 36 - 1), 31. };
			RECT_D rcDest = { (double)(motion->GetPositionX() + (listNum.size() - 1 - iNum) * fontSize / 2), (double)motion->GetPositionY(),
				(double)(motion->GetPositionX() + (listNum.size() - iNum) * fontSize / 2), (double)(motion->GetPositionY() + fontSize) };
			renderer->SetSourceRect(rcSrc);
			renderer->SetDestinationRect(rcDest);
			renderer->AddVertex();
		}
	}
}
void StgItemManager::DrawUser(int id,engine::math::Mat4 mat){
    auto& objects=Objects();
    auto& items=objects.items_;
    auto row=objects.Index(id);
    if(!items.flags[row].visible)return;
    auto* motion=objects.Movement(id);
    auto itemData=listItemData_->GetData(items.image[row]);
    if(itemData==NULL)return;
    auto objBlendType=items.blend[row];
    auto const& angle_=items.angle[row];
    auto const& scale_=items.scale[row];
    auto color_=items.color[row];
    auto frameWork_=items.age[row];
	StgItemRenderer* renderer = itemData->GetRenderer();
	if (renderer == NULL)
		return;

	engine::math::Mat4 matScale;
	engine::math::Mat4 matRot;
	engine::math::Mat4 matTrans;
	RECT rcSrc;
	D3DCOLOR color;
	{
		//上にはみ出している
		bool bOutY = false;
		rcSrc = itemData->GetRect(frameWork_);
		if (static_cast<float>(motion->GetPositionY()) + (rcSrc.bottom - rcSrc.top) / 2 <= 0) {
			bOutY = true;
			rcSrc = itemData->GetOut();
		}

		double angleZ = angle_.z;
		if (!bOutY) {
			matScale = engine::math::scale(scale_.x, scale_.y, scale_.z);
			matRot = woo::rotation(woo::radians(angle_.y), woo::radians(angle_.x), woo::radians(angleZ));
			matTrans = engine::math::translation(static_cast<float>(motion->GetPositionX()), static_cast<float>(motion->GetPositionY()), items.z[row]);
		} else {
			matScale = engine::math::identity();
			matRot = engine::math::identity();
			matTrans = engine::math::translation(static_cast<float>(motion->GetPositionX()), (rcSrc.bottom - rcSrc.top) / 2, items.z[row]);
		}

		mat = engine::math::mul(engine::math::mul(engine::math::mul(matScale, matRot), matTrans), mat);

		bool bBlendAddRGB = (objBlendType == DirectGraphics::MODE_BLEND_ADD_RGB);

		color = color_;
		double alpha = itemData->GetAlpha() / 255.0;
		if (bBlendAddRGB)
			color = ColorAccess::ApplyAlpha(color, alpha);
		else {
			int colorA = ColorAccess::GetColorA(color);
			color = ColorAccess::SetColorA(color, alpha * colorA);
		}
	}

	int width = rcSrc.right - rcSrc.left;
	int height = rcSrc.bottom - rcSrc.top;
	RECT rcDest = { -width / 2, -height / 2, width / 2, height / 2 };
	if (width % 2 == 1)
		rcDest.right += 1;
	if (height % 2 == 1)
		rcDest.bottom += 1;

	//if(bIntersected_)color = D3DCOLOR_ARGB(255, 255, 0, 0);//接触テスト

	VERTEX_TLX verts[4];
	int srcX[] = { rcSrc.left, rcSrc.right, rcSrc.left, rcSrc.right };
	int srcY[] = { rcSrc.top, rcSrc.top, rcSrc.bottom, rcSrc.bottom };
	int destX[] = { rcDest.left, rcDest.right, rcDest.left, rcDest.right };
	int destY[] = { rcDest.top, rcDest.top, rcDest.bottom, rcDest.bottom };
    auto const& texture=itemData->GetTexture();
    for(int i=0;i<4;++i){
        auto& v=verts[i];
        v.texcoord.x=float(srcX[i])/texture->GetWidth();
        v.texcoord.y=float(srcY[i])/texture->GetHeight();
        v.position=woo::transform(woo::Vec4(destX[i]-.5f,destY[i]-.5f,1.f,1.f),mat);
        v.diffuse_color=color;
    }
    renderer->AddSquareVertex(verts);
}

void StgMovePattern::SetItemMoveType(int type){
    if(type==itemMode_)return;
    itemMode_=type;
    if(target_ && target_->GetPattern()==this)target_->RefreshMotion();
}
void StgMovePattern::MoveItem(bool integrate){
    auto& velocity=Parameter(Column::speed,speed_);
    auto& directionDegrees=Parameter(Column::angle,angDirection_);
    auto* stageController=target_->stageController_;
    auto& objects=stageController->GetItemManager()->Objects();
    bool attract=objects.items_.flags[objects.Index(target_->motionId_)].attract;
	double px = target_->GetPositionX();
	double py = target_->GetPositionY();
	if (itemMode_ == MOVE_TOPLAYER || attract) {
		velocity = 8;
		ref_count_ptr<StgPlayerObject>::unsync objPlayer = stageController->GetPlayerObject();
		double angle = ::engine::math::atan2(objPlayer->GetY() - py, objPlayer->GetX() - px);
		directionDegrees = Math::RadianToDegree(angle);
	} else if (itemMode_ == MOVE_TOPOSITION_A) {
		double tarX = px;
		double tarY = py;

		double toX = posTo_.x;
		double toY = posTo_.y;
		velocity = std::sqrt(gstd::Math::Square(toX - tarX) + gstd::Math::Square(toY - tarY)) / 16;

		double angle = ::engine::math::atan2(toY - tarY, toX - tarX);
		directionDegrees = Math::RadianToDegree(angle);
		if (frame_ == 60) {
			velocity = 0;
			directionDegrees = 90;
			itemMode_ = MOVE_DOWN;
		}
	} else if (itemMode_ == MOVE_DOWN) {
		velocity += 3.0f / 60.0f;
		if (velocity > 2.5f)
			velocity = 2.5f;
		directionDegrees = 90;
	} else if (itemMode_ == MOVE_SCORE) {
		velocity = 1;
		directionDegrees = 270;
	}

    if(!integrate)return;
	if (itemMode_ != MOVE_NONE) {
		auto const direction = engine::simd::sincos(Math::DegreeToRadian(directionDegrees));
		double sx = velocity * direction.cosine;
		double sy = velocity * direction.sine;
		auto px = target_->GetPositionX() + sx;
		auto py = target_->GetPositionY() + sy;
		target_->SetPositionX(px);
		target_->SetPositionY(py);
	}

	frame_++;
  if (itemMode_==MOVE_DOWN && !target_->Bound()) target_->RefreshMotion();
}
