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
    std::size_t dst=0;
    for(std::size_t i=0;i<listObj_.size();++i){
        auto& e=listObj_[i];
        if(!world.Same(e.id,e.ticket)||!world.shots_.flags[world.Index(e.id)].active){
            if(world.Same(e.id,e.ticket))world.shots_.rules[world.Index(e.id)].registered=false;
            world.DropItem(e.id,e.ticket);
            continue;
        }
        if(dst!=i)listObj_[dst]=e;
        ++dst;
    }
    listObj_.resize(dst);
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

void StgShotManager::DeleteInCircle(int typeDelete, int typeTo, int typeOnwer, int cx, int cy, double radius)
{
	ref_count_ptr<StgStageScriptObjectManager> objectManager = stageController_->GetMainObjectManager();

	auto& world=*stageController_->GetMainObjectManager();
    for(std::size_t i=0;i<listObj_.size();++i){
        auto& entry=listObj_[i];
        if(!world.Same(entry.id,entry.ticket))continue;
        ShotView obj(world,entry.id);
		if (obj->IsDeleted())
			continue;

		if (typeOnwer != ShotView::OWNER_NULL && obj->GetOwnerType() != typeOnwer)
			continue;

		if (typeDelete == DEL_TYPE_SHOT && obj->GetLife() == static_cast<double>(ShotView::LIFE_SPELL_REGIST))
			continue;

		double sx = obj->GetPositionX();
		double sy = obj->GetPositionY();

		double tr = std::sqrt(gstd::Math::Square(cx - sx) + gstd::Math::Square(cy - sy));
		if (tr <= radius) {
			if (typeTo == TO_TYPE_IMMEDIATE)
				obj->DeleteImmediate();
			else if (typeTo == TO_TYPE_FADE)
				obj->SetFadeDelete();
			else if (typeTo == TO_TYPE_ITEM)
				obj->ConvertToItem();
		}
	}
}

std::vector<int> StgShotManager::GetShotIdInCircle(int typeOnwer, int cx, int cy, int radius)
{
	std::vector<int> res;
	ref_count_ptr<StgStageScriptObjectManager> objectManager = stageController_->GetMainObjectManager();

	auto& world=*stageController_->GetMainObjectManager();
    for(std::size_t i=0;i<listObj_.size();++i){
        auto& entry=listObj_[i];
        if(!world.Same(entry.id,entry.ticket))continue;
        ShotView obj(world,entry.id);
		if (obj->IsDeleted())
			continue;

		if (typeOnwer != ShotView::OWNER_NULL && obj->GetOwnerType() != typeOnwer)
			continue;

		double sx = obj->GetPositionX();
		double sy = obj->GetPositionY();

		double tr = std::sqrt(gstd::Math::Square(cx - sx) + gstd::Math::Square(cy - sy));
		if (tr <= radius) {
			int id = obj->GetObjectID();
			res.push_back(id);
		}
	}
	return res;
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
	defaultDelayColor_ = D3DCOLOR_ARGB(255, 128, 128, 128);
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

	Scanner scanner(source);
	auto fail = [&](std::wstring const& message) {
	    Logger::WriteTop(StringUtility::Format(L"弾データ読み込み失敗:%d行目(%s)", scanner.GetCurrentLine(), message.c_str()));
	    return false;
	};
	std::vector<ref_count_ptr<StgShotData>::unsync> listData;
	std::wstring pathImage = L"";
	RECT rcDelay = { -1, -1, -1, -1 };
	while (scanner.HasNext()) {
		Token& tok = scanner.Next();
		if (tok.GetType() == Token::TK_EOF) //Eofの識別子が来たらファイルの調査終了
			break;
		else if (tok.GetType() == Token::TK_ID) {
			std::wstring element = tok.GetElement();
			if (element == L"ShotData") {
				_ScanShot(listData, scanner);
			} else if (element == L"shot_image") {
				scanner.CheckType(scanner.Next(), Token::TK_EQUAL);
				pathImage = scanner.Next().GetString();
			} else if (element == L"delay_color") {
				std::vector<std::wstring> list = _GetArgumentList(scanner);
				if (list.size() < 3) { scanner.Fail(L"Invalid argument count"); break; }
				defaultDelayColor_ = D3DCOLOR_ARGB(255,
					StringUtility::ToInteger(list[0]),
					StringUtility::ToInteger(list[1]),
					StringUtility::ToInteger(list[2]));
			} else if (element == L"delay_rect") {
				std::vector<std::wstring> list = _GetArgumentList(scanner);
				if (list.size() < 4) { scanner.Fail(L"Invalid argument count"); break; }
				RECT rect;
				rect.left = StringUtility::ToInteger(list[0]);
				rect.top = StringUtility::ToInteger(list[1]);
				rect.right = StringUtility::ToInteger(list[2]);
				rect.bottom = StringUtility::ToInteger(list[3]);
				rcDelay = rect;
			}
			if (scanner.HasNext())
				tok = scanner.Next();
		}
	}

	//テクスチャ読み込み
	if (scanner.HasError()) return fail(scanner.GetErrorMessage());
	if (pathImage.empty())
		return fail(L"画像ファイルが設定されていません。");
	std::wstring dir = PathProperty::GetFileDirectory(path);
	pathImage = StringUtility::Replace(pathImage, L"./", dir);

	ref_count_ptr<Texture> texture = new Texture();
	bool bTexture = texture->CreateFromFile(pathImage);
	if (!bTexture)
		return fail(L"画像ファイルが見つかりませんでした。");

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

	if (listData_.size() < listData.size())
		listData_.resize(listData.size());
	for (int iData = 0; iData < listData.size(); iData++) {
		ref_count_ptr<StgShotData>::unsync data = listData[iData];
		if (data == NULL)
			continue;
		data->indexTexture_ = textureIndex;
		if (data->rcDelay_.left < 0)
			data->rcDelay_ = rcDelay;
		listData_[iData] = data;
	}

	listReadPath_.insert(path);
	Logger::WriteTop(StringUtility::Format(L"弾データを読み込みました:%s", path.c_str()));
		return true;
}
void StgShotDataList::_ScanShot(std::vector<ref_count_ptr<StgShotData>::unsync>& listData, Scanner& scanner)
{
	Token& tok = scanner.Next();
	if (tok.GetType() == Token::TK_NEWLINE)
		tok = scanner.Next();
	scanner.CheckType(tok, Token::TK_OPENC);

	ref_count_ptr<StgShotData>::unsync data = new StgShotData(this);
	data->colorDelay_ = defaultDelayColor_;
	int id = -1;

	while (!scanner.HasError()) {
		tok = scanner.Next();
		if (tok.GetType() == Token::TK_CLOSEC) {
			break;
		} else if (tok.GetType() == Token::TK_ID) {
			std::wstring element = tok.GetElement();

			if (element == L"id") {
				scanner.CheckType(scanner.Next(), Token::TK_EQUAL);
				id = scanner.Next().GetInteger();
			} else if (element == L"rect") {
				std::vector<std::wstring> list = _GetArgumentList(scanner);
				if (list.size() < 4) { scanner.Fail(L"Invalid argument count"); break; }
				RECT rect;
				rect.left = StringUtility::ToInteger(list[0]);
				rect.top = StringUtility::ToInteger(list[1]);
				rect.right = StringUtility::ToInteger(list[2]);
				rect.bottom = StringUtility::ToInteger(list[3]);
				data->rcSrc_ = rect;
			} else if (element == L"delay_color") {
				std::vector<std::wstring> list = _GetArgumentList(scanner);
				if (list.size() < 3) { scanner.Fail(L"Invalid argument count"); break; }
				data->colorDelay_ = D3DCOLOR_ARGB(255,
					StringUtility::ToInteger(list[0]),
					StringUtility::ToInteger(list[1]),
					StringUtility::ToInteger(list[2]));
			} else if (element == L"delay_rect") {
				std::vector<std::wstring> list = _GetArgumentList(scanner);
				if (list.size() < 4) { scanner.Fail(L"Invalid argument count"); break; }
				RECT rect;
				rect.left = StringUtility::ToInteger(list[0]);
				rect.top = StringUtility::ToInteger(list[1]);
				rect.right = StringUtility::ToInteger(list[2]);
				rect.bottom = StringUtility::ToInteger(list[3]);
				data->rcDelay_ = rect;
			} else if (element == L"collision") {
				DxCircle circle;
				std::vector<std::wstring> list = _GetArgumentList(scanner);
				if (list.size() == 1) {
					circle.SetR(StringUtility::ToInteger(list[0]));
				} else if (list.size() == 3) {
					circle.SetR(StringUtility::ToInteger(list[0]));
					circle.SetX(StringUtility::ToInteger(list[1]));
					circle.SetY(StringUtility::ToInteger(list[2]));
				}

				data->listCol_.push_back(circle);
			} else if (element == L"render" || element == L"delay_render") {
				scanner.CheckType(scanner.Next(), Token::TK_EQUAL);
				std::wstring strRender = scanner.Next().GetElement();
				int typeRender = DirectGraphics::MODE_BLEND_ALPHA;

				if (strRender == L"ADD" || strRender == L"ADD_RGB")
					typeRender = DirectGraphics::MODE_BLEND_ADD_RGB;
				else if (strRender == L"ADD_ARGB")
					typeRender = DirectGraphics::MODE_BLEND_ADD_ARGB;
				else if (strRender == L"MULTIPLY")
					typeRender = DirectGraphics::MODE_BLEND_MULTIPLY;
				else if (strRender == L"SUBTRACT")
					typeRender = DirectGraphics::MODE_BLEND_SUBTRACT;
				else if (strRender == L"INV_DESTRGB")
					typeRender = DirectGraphics::MODE_BLEND_INV_DESTRGB;

				if (element == L"render")
					data->typeRender_ = typeRender;
				else if (element == L"delay_render")
					data->typeDelayRender_ = typeRender;
			} else if (element == L"alpha") {
				scanner.CheckType(scanner.Next(), Token::TK_EQUAL);
				data->alpha_ = scanner.Next().GetInteger();
			} else if (element == L"angular_velocity") {
				scanner.CheckType(scanner.Next(), Token::TK_EQUAL);
				tok = scanner.Next();
				if (tok.GetElement() == L"rand") {
					scanner.CheckType(scanner.Next(), Token::TK_OPENP);
					data->angularVelocityMin_ = scanner.Next().GetReal();
					scanner.CheckType(scanner.Next(), Token::TK_COMMA);
					data->angularVelocityMax_ = scanner.Next().GetReal();
					scanner.CheckType(scanner.Next(), Token::TK_CLOSEP);
				} else {
					data->angularVelocityMin_ = tok.GetReal();
					data->angularVelocityMax_ = data->angularVelocityMin_;
				}
			} else if (element == L"fixed_angle") {
				scanner.CheckType(scanner.Next(), Token::TK_EQUAL);
				tok = scanner.Next();
				data->bFixedAngle_ = tok.GetElement() == L"true";
			} else if (element == L"AnimationData") {
				_ScanAnimation(data, scanner);
			}
		}
	}

	if (id >= 0) {
		if (data->listCol_.size() == 0) {
			RECT rect = data->rcSrc_;
			int rx = abs(rect.right - rect.left);
			int ry = abs(rect.bottom - rect.top);
			int r = min(rx, ry);
			r = r / 3 - 3;
			if (r <= 3)
				r = 3;
			DxCircle circle(0, 0, r);
			data->listCol_.push_back(circle);
		}
		if (listData.size() <= id)
			listData.resize(id + 1);

		listData[id] = data;
	}
}
void StgShotDataList::_ScanAnimation(ref_count_ptr<StgShotData>::unsync shotData, Scanner& scanner)
{
	Token& tok = scanner.Next();
	if (tok.GetType() == Token::TK_NEWLINE)
		tok = scanner.Next();
	scanner.CheckType(tok, Token::TK_OPENC);

	while (!scanner.HasError()) {
		tok = scanner.Next();
		if (tok.GetType() == Token::TK_CLOSEC)
			break;
		else if (tok.GetType() == Token::TK_ID) {
			std::wstring element = tok.GetElement();

			if (element == L"animation_data") {
				std::vector<std::wstring> list = _GetArgumentList(scanner);
				if (list.size() == 5) {
					StgShotData::AnimationData anime;
					int frame = StringUtility::ToInteger(list[0]);
					RECT rcSrc = {
						StringUtility::ToInteger(list[1]),
						StringUtility::ToInteger(list[2]),
						StringUtility::ToInteger(list[3]),
						StringUtility::ToInteger(list[4]),
					};

					anime.frame_ = frame;
					anime.rcSrc_ = rcSrc;

					shotData->listAnime_.push_back(anime);
					shotData->totalAnimeFrame_ += frame;
				}
			}
		}
	}
}
std::vector<std::wstring> StgShotDataList::_GetArgumentList(Scanner& scanner)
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

//StgShotData
StgShotData::StgShotData(StgShotDataList* listShotData)
{
	listShotData_ = listShotData;
	typeRender_ = DirectGraphics::MODE_BLEND_ALPHA;
	typeDelayRender_ = DirectGraphics::MODE_BLEND_ADD_ARGB;
	colorDelay_ = D3DCOLOR_ARGB(255, 255, 255, 255);
	SetRect(&rcSrc_, 0, 0, 0, 0);
	SetRect(&rcDelay_, -1, -1, -1, -1);
	alpha_ = 255;
	totalAnimeFrame_ = 0;
	angularVelocityMin_ = 0;
	angularVelocityMax_ = 0;
	bFixedAngle_ = false;
}
StgShotData::~StgShotData()
{
}
RECT StgShotData::GetRect(int frame)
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
ref_count_ptr<Texture> const& StgShotData::GetTexture()
{
	return listShotData_->GetTexture(indexTexture_);
}
StgShotRenderer* StgShotData::GetRenderer()
{
	StgShotRenderer* res = GetRendererFromGraphicsBlendType(typeRender_);
	return res;
}
StgShotRenderer* StgShotData::GetRenderer(int type)
{
	return listShotData_->GetRenderer(indexTexture_, type).GetPointer();
}
StgShotRenderer* StgShotData::GetRendererFromGraphicsBlendType(int blendType)
{
	StgShotRenderer* res = NULL;
	if (blendType == DirectGraphics::MODE_BLEND_ALPHA)
		res = listShotData_->GetRenderer(indexTexture_, StgShotDataList::RENDER_ALPHA).GetPointer();
	else if (blendType == DirectGraphics::MODE_BLEND_ADD_RGB)
		res = listShotData_->GetRenderer(indexTexture_, StgShotDataList::RENDER_ADD_RGB).GetPointer();
	else if (blendType == DirectGraphics::MODE_BLEND_ADD_ARGB)
		res = listShotData_->GetRenderer(indexTexture_, StgShotDataList::RENDER_ADD_ARGB).GetPointer();
	else if (blendType == DirectGraphics::MODE_BLEND_MULTIPLY)
		res = listShotData_->GetRenderer(indexTexture_, StgShotDataList::RENDER_MULTIPLY).GetPointer();
	else if (blendType == DirectGraphics::MODE_BLEND_SUBTRACT)
		res = listShotData_->GetRenderer(indexTexture_, StgShotDataList::RENDER_SUBTRACT).GetPointer();
	else if (blendType == DirectGraphics::MODE_BLEND_INV_DESTRGB)
		res = listShotData_->GetRenderer(indexTexture_, StgShotDataList::RENDER_INV_DESTRGB).GetPointer();
	return res;
}
bool StgShotData::IsAlphaBlendValidType(int blendType)
{
	bool bValidAlpha = false;
	if (blendType == DirectGraphics::MODE_BLEND_ALPHA || blendType == DirectGraphics::MODE_BLEND_ADD_ARGB || blendType == DirectGraphics::MODE_BLEND_SUBTRACT) {
		bValidAlpha = true;
	}
	return bValidAlpha;
}

/**********************************************************
//StgShotRenderer
**********************************************************/
StgShotRenderer::StgShotRenderer()
{
	countRenderVertex_ = 0;
}
int StgShotRenderer::GetVertexCount()
{
	return countRenderVertex_;
}
void StgShotRenderer::Render()
{
	if (!countRenderVertex_) return;
	DirectGraphics* graphics = DirectGraphics::GetBase();
  graphics->session.draw(
    typePrimitive_, _GetPrimitiveCount(), vertex_.GetPointer(), vertexIndices_, texture_[0].GetPointer(), 0
  );

  //描画対象をクリアする
	countRenderVertex_ = 0;
}
void StgShotRenderer::AddVertex(VERTEX_TLX& vertex)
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
void StgShotRenderer::AddSquareVertex(VERTEX_TLX* listVertex)
{
	AddVertex(listVertex[0]);
	AddVertex(listVertex[2]);
	AddVertex(listVertex[1]);
	AddVertex(listVertex[1]);
	AddVertex(listVertex[2]);
	AddVertex(listVertex[3]);
}

void ShotView::_SetVertexPosition(VERTEX_TLX& vertex, float x, float y, float z, float w)
{
	float bias = -0.5f;
	vertex.position.x = x + bias;
	vertex.position.y = y + bias;
	vertex.position.z = z;
	vertex.position.w = w;
}
void ShotView::_SetVertexUV(VERTEX_TLX& vertex, float u, float v)
{
	StgShotData* shotData = _GetShotData();
	if (shotData == NULL)
		return;

	auto const& texture = shotData->GetTexture();
	int width = texture->GetWidth();
	int height = texture->GetHeight();
	vertex.texcoord.x = u / width;
	vertex.texcoord.y = v / height;
}
void ShotView::_SetVertexColorARGB(VERTEX_TLX& vertex, D3DCOLOR color)
{
	vertex.diffuse_color = color;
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
void ShotView::RegisterTarget(StgIntersectionTarget* target){
    target->SetObject({});
    target->world=objects;
    target->normal=idObject_;
    target->generation=objects->Ticket(idObject_);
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
    if(data.rules[row].clip&&outside()){objects->DeleteObject(idObject_);return;}
    if(data.life[row]<=0){DeleteImmediate();return;}
    if(data.fade[row]==0){
        _SendDeleteEvent(StgShotManager::BIT_EV_DELETE_FADE);
        objects->DeleteObject(idObject_);
        return;
    }
    if(clock&&!data.delay[row]){
        if(data.expiry[row]<=0){
            if(form()==Beam::straight)SetFadeDelete();
            else DeleteImmediate();
        }
        else --data.expiry[row];
    }
}
void ShotView::Work(){
    if(form()!=Beam::normal){move_beam();return;}
    auto* move=motion();
    if(!data.delay[row])move->_Move();
    if(auto* p=move->GetPattern();p&&p->GetShotDataID()!=StgMovePattern::NO_CHANGE && p->GetShotDataID()!=data.image[row])SetShotDataID(p->GetShotDataID());
    if(!data.delay[row])_AddReservedShotWork();
    data.advance(row);
    check_end(true);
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
        if(form()==Beam::normal)_ConvertToItemAndSendEvent();else convert_beam();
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

void ShotView::_AddIntersectionRelativeTarget()
{
	if (data.delay[row] > 0)
		return;
	if (data.fade[row] >= 0)
		return;
	if(auto hit=objects->Hit(idObject_,false);hit!=NULL)hit->ClearIntersected();
    else if(auto* record=objects->Extras().records.find(idObject_))record->ClearIntersected();
	if (IsDeleted())
		return;
	if (data.rules[row].custom)
		return; //ユーザ定義あたり判定モード
	if (!data.rules[row].collision)
		return;

	StgShotData* shotData = _GetShotData();
	if (shotData == NULL)
		return;

	StgIntersectionManager* intersectionManager = stageController_->GetIntersectionManager();
	std::vector<DxCircle>* listCircle = shotData->GetIntersectionCircleList();
	auto& boxes=objects->Extras().boxes.get(idObject_);
    if(boxes.size()!=listCircle->size()){
        for(auto& box:boxes)box->SetObject({});
        boxes.clear();
        for (int iTarget = 0; iTarget < listCircle->size(); iTarget++) {
			ref_count_ptr<StgIntersectionTarget_Circle>::unsync target = ref_count_ptr<StgIntersectionTarget_Circle>::unsync::DownCast(intersectionManager->GetPoolObject(StgIntersectionTarget::SHAPE_CIRCLE));
			if (data.side[row] == ShotView::OWNER_PLAYER)
				target->SetTargetType(StgIntersectionTarget::TYPE_PLAYER_SHOT);
			else
				target->SetTargetType(StgIntersectionTarget::TYPE_ENEMY_SHOT);
			RegisterTarget(target.GetPointer());
			boxes.push_back(target);
		}
	}

	bool bInvalid = true;
	for (int iCircle = 0; iCircle < listCircle->size(); iCircle++) {
		ref_count_ptr<StgIntersectionTarget>::unsync target = boxes[iCircle];
		StgIntersectionTarget_Circle* cTarget = (StgIntersectionTarget_Circle*)target.GetPointer();

		DxCircle circle = listCircle->at(iCircle);
		if (circle.GetX() != 0 || circle.GetY() != 0) {
			double angleZ = 0;
			if (!shotData->IsFixedAngle())
				angleZ = GetDirectionAngle() + 90 + data.angle[row].z;
			else
				angleZ = data.angle[row].z;

			auto const direction = engine::simd::sincos(woo::radians(angleZ));
			double px = circle.GetX() * direction.cosine - (-circle.GetY()) * direction.sine;
			double py = circle.GetX() * direction.sine + (-circle.GetY()) * direction.cosine;
			circle.SetX(px + GetPositionX());
			circle.SetY(py + GetPositionY());
		} else {
			circle.SetX(circle.GetX() + GetPositionX());
			circle.SetY(circle.GetY() + GetPositionY());
		}
		cTarget->SetCircle(circle);

		RECT rect = cTarget->GetIntersectionSapceRect();
		if (rect.left != rect.right && rect.top != rect.bottom)
			bInvalid = false;
	}

	if (data.side[row] == ShotView::OWNER_PLAYER) {
		//自弾の場合は登録
		bInvalid = false;
	} else {
		//自機の移動範囲が負の値が可能であれば敵弾でも登録
		ref_count_ptr<StgPlayerObject>::unsync player = stageController_->GetPlayerObject();
		if (player != NULL) {
			RECT rcClip = player->GetClip();
			if (rcClip.left < 0 || rcClip.top < 0)
				bInvalid = false;
		}
	}

	if (!bInvalid)
		for(auto& target:boxes)intersectionManager->AddTarget(target);
}
std::vector<ref_count_ptr<StgIntersectionTarget>::unsync> ShotView::GetIntersectionTargetList()
{
	std::vector<ref_count_ptr<StgIntersectionTarget>::unsync> res;


    if (data.delay[row] > 0) return res;
	if (data.fade[row] >= 0)
		return res;
	if (IsDeleted())
		return res;
	if (data.rules[row].custom)
		return res; //ユーザ定義あたり判定モード
	if (!data.rules[row].collision)
		return res;

	StgShotData* shotData = _GetShotData();
	if (shotData == NULL)
		return res;

    if(form()!=Beam::normal){beam_targets(res);return res;}
	std::vector<DxCircle>* listCircle = shotData->GetIntersectionCircleList();
	StgIntersectionManager* intersectionManager = stageController_->GetIntersectionManager();

	for (int iCircle = 0; iCircle < listCircle->size(); iCircle++) {
		ref_count_ptr<StgIntersectionTarget_Circle>::unsync target = ref_count_ptr<StgIntersectionTarget_Circle>::unsync::DownCast(intersectionManager->GetPoolObject(StgIntersectionTarget::SHAPE_CIRCLE));
		StgIntersectionTarget_Circle* cTarget = (StgIntersectionTarget_Circle*)target.GetPointer();

		DxCircle circle = listCircle->at(iCircle);
		if (circle.GetX() != 0 || circle.GetY() != 0) {
			double angleZ = 0;
			if (!shotData->IsFixedAngle())
				angleZ = GetDirectionAngle() + 90 + data.angle[row].z;
			else
				angleZ = data.angle[row].z;

			auto const direction = engine::simd::sincos(woo::radians(angleZ));
			double px = circle.GetX() * direction.cosine - (-circle.GetY()) * direction.sine;
			double py = circle.GetX() * direction.sine + (-circle.GetY()) * direction.cosine;
			circle.SetX(px + GetPositionX());
			circle.SetY(py + GetPositionY());
		} else {
			circle.SetX(circle.GetX() + GetPositionX());
			circle.SetY(circle.GetY() + GetPositionY());
		}
		cTarget->SetCircle(circle);

		res.push_back(target);
	}

	return res;
}

void ShotView::RenderOnShotManager(engine::math::Mat4& matO)
{
	switch(form()){
    case Beam::loose:return draw_loose(matO);
    case Beam::straight:return draw_straight(matO);
    case Beam::curve:return draw_curve(matO);
    case Beam::normal:break;
    }
    if (!data.flags[row].visible)
		return;
	engine::math::Mat4 mat = matO;

	StgShotData* shotData = _GetShotData();
	if (shotData == NULL)
		return;

	StgShotRenderer* renderer = NULL;

	int shotBlendType = DirectGraphics::MODE_BLEND_ALPHA;
	if (data.delay[row] > 0) {
    // 遅延時間
    shotBlendType = stageController_->GetShotManager()->delay_blend;
    if (shotBlendType != DirectGraphics::MODE_BLEND_NONE) {
      renderer = shotData->GetRendererFromGraphicsBlendType(shotBlendType);
    } else {
      shotBlendType         = DirectGraphics::MODE_BLEND_ALPHA;
      int objDelayBlendType = data.source_blend[row];
      if (objDelayBlendType == DirectGraphics::MODE_BLEND_NONE) {
        shotBlendType = shotData->GetDelayRenderType();
        renderer      = shotData->GetRendererFromGraphicsBlendType(shotBlendType);
      } else {
        renderer = shotData->GetRendererFromGraphicsBlendType(objDelayBlendType);
      }
    }
  } else {
    int objBlendType = data.blend[row];
    if (objBlendType == DirectGraphics::MODE_BLEND_NONE) {
			renderer = shotData->GetRenderer();
			shotBlendType = shotData->GetRenderType();
		} else {
			renderer = shotData->GetRendererFromGraphicsBlendType(objBlendType);
		}
  }

  if (renderer == NULL)
		return;

	engine::math::Mat4 matScale;
	engine::math::Mat4 matRot;
	engine::math::Mat4 matTrans;
	RECT rcSrc;
	D3DCOLOR color;
	if (data.delay[row] > 0) {
		//遅延時間
		double expa = 0.5f + (double)data.delay[row] / 30.0f * 2;
		if (expa > 2)
			expa = 2;

		double angleZ = 0;
		if (!shotData->IsFixedAngle())
			angleZ = GetDirectionAngle() + 90 + data.angle[row].z;
		else
			angleZ = data.angle[row].z;

		matScale = engine::math::scale(expa, expa, 1.0f);
		matRot = woo::rotation(woo::radians(data.angle[row].y), woo::radians(data.angle[row].x), woo::radians(angleZ));
		matTrans = engine::math::translation(static_cast<float>(GetPositionX()), static_cast<float>(GetPositionY()), data.z[row]);
		mat = engine::math::mul(engine::math::mul(engine::math::mul(matScale, matRot), matTrans), mat);

		rcSrc = shotData->GetDelayRect();
		color = shotData->GetDelayColor();
	} else {
		double angleZ = 0;
		if (!shotData->IsFixedAngle())
			angleZ = GetDirectionAngle() + 90 + data.angle[row].z;
		else
			angleZ = data.angle[row].z;

		matScale = engine::math::scale(data.scale[row].x, data.scale[row].y, data.scale[row].z);
		matRot = woo::rotation(woo::radians(data.angle[row].y), woo::radians(data.angle[row].x), woo::radians(angleZ));
		matTrans = engine::math::translation(static_cast<float>(GetPositionX()), static_cast<float>(GetPositionY()), data.z[row]);
		mat = engine::math::mul(engine::math::mul(engine::math::mul(matScale, matRot), matTrans), mat);

		rcSrc = shotData->GetRect(data.age[row]);
		color = data.color[row];
		double alpha = shotData->GetAlpha() / 255.0;
		if (data.fade[row] >= 0)
			alpha = (double)data.fade[row] / (double)ShotView::FRAME_FADEDELETE;

		bool bValidAlpha = StgShotData::IsAlphaBlendValidType(shotBlendType);
		if (bValidAlpha) {
			//α有効
			int colorA = ColorAccess::GetColorA(color);
			color = ColorAccess::SetColorA(color, alpha * colorA);
		} else {
			//α無効
			color = ColorAccess::ApplyAlpha(color, alpha);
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

	auto const& texture=shotData->GetTexture();
    VERTEX_TLX verts[4];
	int srcX[] = { rcSrc.left, rcSrc.right, rcSrc.left, rcSrc.right };
	int srcY[] = { rcSrc.top, rcSrc.top, rcSrc.bottom, rcSrc.bottom };
	int destX[] = { rcDest.left, rcDest.right, rcDest.left, rcDest.right };
	int destY[] = { rcDest.top, rcDest.top, rcDest.bottom, rcDest.bottom };
	for (int iVert = 0; iVert < 4; iVert++) {
		verts[iVert].texcoord={float(srcX[iVert])/texture->GetWidth(),float(srcY[iVert])/texture->GetHeight()};
        verts[iVert].position={destX[iVert]-.5f,destY[iVert]-.5f,1.f,1.f};
        verts[iVert].diffuse_color=color;
        verts[iVert].position = woo::transform(verts[iVert].position, mat);
	}

	renderer->AddVertex(verts[0]);
	renderer->AddVertex(verts[2]);
	renderer->AddVertex(verts[1]);
	renderer->AddVertex(verts[1]);
	renderer->AddVertex(verts[2]);
	renderer->AddVertex(verts[3]);
}

void ShotView::Intersect(ref_count_ptr<StgIntersectionTarget>::unsync ownTarget, ref_count_ptr<StgIntersectionTarget>::unsync otherTarget)
{
	double damage = 0;
	int otherType = otherTarget->GetTargetType();
	switch (otherType) {
	case StgIntersectionTarget::TYPE_PLAYER: {
		//自機
		if (data.graze[row]<=0) data.graze[row] = data.interval[row];
		break;
	}
	case StgIntersectionTarget::TYPE_PLAYER_SHOT: {
		//自機弾
		ShotContact* shot = (ShotContact*)otherTarget->GetObject().GetPointer();
		if (shot != NULL) {
			bool bEraseShot = shot->IsEraseShot();
			if (bEraseShot && data.life[row] != static_cast<double>(ShotView::LIFE_SPELL_REGIST))
				ConvertToItem();
		}
		break;
	}
	case StgIntersectionTarget::TYPE_PLAYER_SPELL: {
		//自機スペル
		StgPlayerSpellObject* spell = (StgPlayerSpellObject*)otherTarget->GetObject().GetPointer();
		if (spell != NULL) {
			bool bEraseShot = spell->IsEraseShot();
			if (bEraseShot && data.life[row] != static_cast<double>(ShotView::LIFE_SPELL_REGIST))
				ConvertToItem();
		}
		break;
	}
	case StgIntersectionTarget::TYPE_ENEMY:
	case StgIntersectionTarget::TYPE_ENEMY_SHOT: {
		if(form()==Beam::normal)damage = 1;
		break;
	}
	}

	if (!IsDeleted() && data.life[row] != static_cast<double>(ShotView::LIFE_SPELL_REGIST))
		data.life[row] = max(data.life[row] - damage, 0);
}
void ShotView::_ConvertToItemAndSendEvent()
{
	StgItemManager* itemManager = stageController_->GetItemManager();
	StgStageScriptManager* stageScriptManager = stageController_->GetScriptManagerP();
	ref_count_ptr<ManagedScript> scriptItem = stageScriptManager->GetItemScript();

	int posX = GetPositionX();
	int posY = GetPositionY();
	if (scriptItem != NULL) {
		double const listPos[]{double(posX),double(posY)};

		gstd::value const listScriptValue[]{scriptItem->CreateRealValue(idObject_),scriptItem->CreateRealArrayValue(listPos)};
		scriptItem->RequestEvent(StgStageScript::EV_DELETE_SHOT_TO_ITEM, listScriptValue);
	}

	if (itemManager->IsDefaultBonusItemEnable()) {
		itemManager->Bonus(posX,posY);
	}
}
void ShotView::RegistIntersectionTarget()
{
	if(data.rules[row].custom)return;
    if(form()==Beam::normal){_AddIntersectionRelativeTarget();return;}
    if(data.delay[row]>0 || data.fade[row]>=0)return;
    if(auto hit=objects->Hit(idObject_,false);hit!=NULL)hit->ClearIntersected();
    else if(auto* record=objects->Extras().records.find(idObject_))record->ClearIntersected();
    auto* manager=stageController_->GetIntersectionManager();
    for(auto& target:GetIntersectionTargetList())manager->AddTarget(target);
}
void ShotView::SetShotDataID(int id)
{
	if(form()!=Beam::normal){data.image[row]=id;return;}
    StgShotData* oldData = _GetShotData();
	data.image[row]=id;

	//角速度更新
	StgShotData* shotData = _GetShotData();
	if (shotData != NULL && oldData != shotData) {
		if (data.spin[row] != 0) {
			data.spin[row] = 0;
			data.angle[row].z = 0;
		}

		double avMin = shotData->GetAngularVelocityMin();
		double avMax = shotData->GetAngularVelocityMax();
		if (avMin != 0 || avMax != 0) {
			ref_count_ptr<StgStageInformation> stageInfo = stageController_->GetStageInformation();
			ref_count_ptr<MersenneTwister> rand = stageInfo->GetMersenneTwister();
			data.spin[row] = rand->GetReal(avMin, avMax);
		}
	}
}



engine::world::CurveHistory& ShotView::history(){
    return objects->Extras().curves.get(idObject_);
}
void ShotView::move_beam(){
    auto& beams=data.lasers;
    const auto i=slot();
    auto* moving=motion();
    if(form()==Beam::loose && !data.age[row]){
        beams.tail_x[i]=GetPositionX();
        beams.tail_y[i]=GetPositionY();
    }
    // A curve records one point even during its delay. Loose and fixed
    // beams wait; only fixed beams inherit a pattern's image override.
    if(!data.delay[row]||form()==Beam::curve)moving->_Move();
    if(form()==Beam::curve){
        history().push({GetPositionX(),GetPositionY()},beams.length[i]);
    }else if(form()==Beam::straight){
        auto* p=moving->GetPattern();
        if(p&&p->GetShotDataID()!=StgMovePattern::NO_CHANGE && p->GetShotDataID()!=data.image[row])SetShotDataID(p->GetShotDataID());
    }else if(data.delay[row]<=0){
        auto& x=beams.tail_x[i];
        auto& y=beams.tail_y[i];
        double distance=std::sqrt(Math::Square(x-GetPositionX())+Math::Square(y-GetPositionY()));
        if(distance>beams.length[i]){
            auto direction=engine::simd::sincos(Math::DegreeToRadian(GetDirectionAngle()));
            auto speed=moving->GetSpeed();
            x+=speed*direction.cosine;
            y+=speed*direction.sine;
        }
    }
    if(!data.delay[row])_AddReservedShotWork();
    data.delay[row]=data.delay[row]>0?data.delay[row]-1:0;
    if(form()==Beam::straight && !data.delay[row])beams.growth[i]=std::min(1.,beams.growth[i]+.1);
    ++data.age[row];
    if(data.fade[row]>=0)--data.fade[row];
    check_end(true);
    if(!IsDeleted() && data.graze[row]>0)--data.graze[row];
}
bool ShotView::outside(){
    auto rect=stageController_->GetShotManager()->GetShotAutoDeleteClipRect();
    auto out=[&](double x,double y){return x<rect.left||x>rect.right||y<rect.top||y>rect.bottom;};
    const auto x=GetPositionX(),y=GetPositionY();
    if(form()==Beam::normal)return out(x,y);
    if(form()==Beam::curve){
        auto const& points=history();
        for(std::size_t n=0;n<points.size();++n)
            if(!out(points[n].x,points[n].y))return false;
        return points.size()!=0;
    }
    auto const& beams=data.lasers;
    auto i=slot();
    double ex=beams.tail_x[i],ey=beams.tail_y[i];
    if(form()==Beam::straight){
        auto dir=engine::simd::sincos(Math::DegreeToRadian(beams.direction[i]));
        ex=int(x+int(beams.length[i]*dir.cosine));
        ey=int(y+int(beams.length[i]*dir.sine));
    }
    return (x<rect.left&&ex<rect.left)||(x>rect.right&&ex>rect.right)||
           (y<rect.top&&ey<rect.top)||(y>rect.bottom&&ey>rect.bottom);
}
void ShotView::beam_targets(std::vector<ref_count_ptr<StgIntersectionTarget>::unsync>& out){
    auto const& beams=data.lasers;
    auto i=slot();
    auto* manager=stageController_->GetIntersectionManager();
    auto line=[&](double x,double y,double ex,double ey){
        auto target=ref_count_ptr<StgIntersectionTarget_Line>::unsync::DownCast(
            manager->GetPoolObject(StgIntersectionTarget::SHAPE_LINE));
        target->SetTargetType(GetOwnerType()==OWNER_PLAYER?StgIntersectionTarget::TYPE_PLAYER_SHOT:StgIntersectionTarget::TYPE_ENEMY_SHOT);
        RegisterTarget(target.GetPointer());
        DxWidthLine segment(x,y,ex,ey,beams.hit_width[i]);
        target->SetLine(segment);
        out.push_back(target);
    };
    auto x=GetPositionX(),y=GetPositionY();
    if(form()==Beam::curve){
        auto const& points=history();
        for(std::size_t n=1;n<points.size();++n)
            line(points[n-1].x,points[n-1].y,points[n].x,points[n].y);
    }else if(form()==Beam::straight){
        if(beams.growth[i]<1. && GetOwnerType()!=OWNER_PLAYER)return;
        auto d=engine::simd::sincos(Math::DegreeToRadian(beams.direction[i]));
        int length=std::max(beams.length[i]-beams.trim_end[i],0);
        line(int(x+beams.trim_start[i]*d.cosine),int(y+beams.trim_start[i]*d.sine),
             int(x+int(length*d.cosine)),int(y+int(length*d.sine)));
    }else{
        auto ex=beams.tail_x[i],ey=beams.tail_y[i];
        int length=int(std::sqrt(Math::Square(ex-x)+Math::Square(ey-y)));
        int start=std::min(length,beams.trim_start[i]),end=std::min(length,beams.trim_end[i]);
        auto d=engine::simd::sincos(Math::DegreeToRadian(GetDirectionAngle()));
        line(int(x-start*d.cosine),int(y-start*d.sine),int(ex+end*d.cosine),int(ey+end*d.sine));
    }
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
    if(form()==Beam::curve){
        auto points=history();
        for(std::size_t n=0;n<points.size();++n){
            auto p=points[n];emit(p.x,p.y);if(ready)reward(p.x,p.y);
        }
        return;
    }
    auto const& beams=data.lasers;
    auto i=slot();
    auto x=GetPositionX(),y=GetPositionY();
    bool loose=form()==Beam::loose;
    double distance=loose?int(std::sqrt(Math::Square(beams.tail_x[i]-x)+Math::Square(beams.tail_y[i]-y))):beams.length[i];
    auto d=engine::simd::sincos(Math::DegreeToRadian(loose?GetDirectionAngle():beams.direction[i]));
    engine::world::BeamConversion{int(x),int(y),distance,double(beams.item_spacing[i]),
        loose?-d.cosine:d.cosine,loose?-d.sine:d.sine,ready}.run(emit,reward);
}

void ShotView::draw_loose(engine::math::Mat4& matO)
{
	if (!data.flags[row].visible)
		return;
	engine::math::Mat4 mat = matO;

	StgShotData* shotData = _GetShotData();
	if (shotData == NULL)
		return;

	int shotBlendType = StgShotDataList::RENDER_ADD_ARGB;
	StgShotRenderer* renderer = NULL;
	if (data.delay[row] > 0) {
		//遅延時間
		int objDelayBlendType = GetSourceBlendType();
		if (objDelayBlendType == DirectGraphics::MODE_BLEND_NONE) {
			renderer = shotData->GetRenderer(StgShotDataList::RENDER_ADD_ARGB);
			shotBlendType = DirectGraphics::MODE_BLEND_ADD_ARGB;
		} else {
			renderer = shotData->GetRendererFromGraphicsBlendType(objDelayBlendType);
		}
	} else {
		int objBlendType = data.blend[row];
		int shotBlendType = objBlendType;
		if (objBlendType == DirectGraphics::MODE_BLEND_NONE) {
			renderer = shotData->GetRenderer(StgShotDataList::RENDER_ADD_ARGB);
			shotBlendType = DirectGraphics::MODE_BLEND_ADD_ARGB;
		} else {
			renderer = shotData->GetRendererFromGraphicsBlendType(objBlendType);
		}
	}

	if (renderer == NULL)
		return;

	engine::math::Mat4 matScale;
	engine::math::Mat4 matRot;
	engine::math::Mat4 matTrans;
	RECT rcSrc;
	RECT rcDest;
	D3DCOLOR color;
	if (data.delay[row] > 0) {
		//遅延時間
		double expa = 0.5f + (double)data.delay[row] / 30.0f * 2;
		if (expa > 3.5)
			expa = 3.5;

		matScale = engine::math::scale(expa, expa, 1.0f);
		matRot = woo::rotation(0, 0, woo::radians(GetDirectionAngle() + 90));
		matTrans = engine::math::translation(float(GetPositionX()), float(GetPositionY()), data.z[row]);
		mat = engine::math::mul(engine::math::mul(engine::math::mul(matScale, matRot), matTrans), mat);

		rcSrc = shotData->GetDelayRect();
		color = shotData->GetDelayColor();

		int width = rcSrc.right - rcSrc.left;
		int height = rcSrc.bottom - rcSrc.top;
		SetRect(&rcDest, -width / 2, -height / 2, width / 2, height / 2);
		if (width % 2 == 1)
			rcDest.right += 1;
		if (height % 2 == 1)
			rcDest.bottom += 1;
	} else {
		matScale = engine::math::scale(1.0f, 1.0f, 1.0f);
		matRot = woo::rotation(0, 0, woo::radians(GetDirectionAngle() + 90));
		matTrans = engine::math::translation(float(GetPositionX()), float(GetPositionY()), data.z[row]);
		mat = engine::math::mul(engine::math::mul(engine::math::mul(matScale, matRot), matTrans), mat);

		double radius = std::sqrt(gstd::Math::Square(data.lasers.tail_x[slot()] - GetPositionX()) + gstd::Math::Square(data.lasers.tail_y[slot()] - GetPositionY()));
		rcSrc = shotData->GetRect(data.age[row]);
		color = data.color[row];
		double alpha = shotData->GetAlpha() / 255.0;
		if (data.fade[row] >= 0)
			alpha = (double)data.fade[row] / (double)FRAME_FADEDELETE;

		bool bValidAlpha = StgShotData::IsAlphaBlendValidType(shotBlendType);
		if (bValidAlpha) {
			//α有効
			int colorA = ColorAccess::GetColorA(color);
			color = ColorAccess::SetColorA(color, alpha * colorA);
		} else {
			//α無効
			color = ColorAccess::ApplyAlpha(color, alpha);
		}

		color = ColorAccess::ApplyAlpha(color, alpha);
		SetRect(&rcDest, -data.lasers.width[slot()] / 2, 0, data.lasers.width[slot()] / 2, radius);
	}

	VERTEX_TLX verts[4];
	int srcX[] = { rcSrc.left, rcSrc.right, rcSrc.left, rcSrc.right };
	int srcY[] = { rcSrc.top, rcSrc.top, rcSrc.bottom, rcSrc.bottom };
	int destX[] = { rcDest.left, rcDest.right, rcDest.left, rcDest.right };
	int destY[] = { rcDest.top, rcDest.top, rcDest.bottom, rcDest.bottom };
	for (int iVert = 0; iVert < 4; iVert++) {
		_SetVertexUV(verts[iVert], srcX[iVert], srcY[iVert]);
		_SetVertexPosition(verts[iVert], destX[iVert], destY[iVert]);
		_SetVertexColorARGB(verts[iVert], color);
		verts[iVert].position = woo::transform(verts[iVert].position, mat);
	}

	renderer->AddVertex(verts[0]);
	renderer->AddVertex(verts[2]);
	renderer->AddVertex(verts[1]);
	renderer->AddVertex(verts[1]);
	renderer->AddVertex(verts[2]);
	renderer->AddVertex(verts[3]);
}

void ShotView::draw_straight(engine::math::Mat4& matO)
{
	if (!data.flags[row].visible)
		return;
	engine::math::Mat4 mat = matO;
	StgShotData* shotData = _GetShotData();
	if (shotData == NULL)
		return;

	int objBlendType = data.blend[row];
	int shotBlendType = objBlendType;
	{
		StgShotRenderer* renderer = NULL;
		if (objBlendType == DirectGraphics::MODE_BLEND_NONE) {
			renderer = shotData->GetRenderer(StgShotDataList::RENDER_ADD_ARGB);
			shotBlendType = DirectGraphics::MODE_BLEND_ADD_ARGB;
		} else {
			renderer = shotData->GetRendererFromGraphicsBlendType(objBlendType);
		}
		if (renderer == NULL)
			return;

		//レーザー
		engine::math::Mat4 matScale;
		engine::math::Mat4 matRot;
		engine::math::Mat4 matTrans;
		RECT rcSrc;
		RECT rcDest;
		D3DCOLOR color;
		matScale = engine::math::scale(data.lasers.growth[slot()], 1.0f, 1.0f);
		matRot = woo::rotation(0, 0, woo::radians(data.lasers.direction[slot()] + 270));
		matTrans = engine::math::translation(float(GetPositionX()), float(GetPositionY()), data.z[row]);
		engine::math::Mat4 matLaser = engine::math::mul(engine::math::mul(engine::math::mul(matScale, matRot), matTrans), mat);

		rcSrc = shotData->GetRect(data.age[row]);
		color = data.color[row];
		double alpha = shotData->GetAlpha() / 255.0;
		if (data.fade[row] >= 0)
			alpha = (double)data.fade[row] / (double)FRAME_FADEDELETE;

		bool bValidAlpha = StgShotData::IsAlphaBlendValidType(shotBlendType);
		if (bValidAlpha) {
			//α有効
			int colorA = ColorAccess::GetColorA(color);
			color = ColorAccess::SetColorA(color, alpha * colorA);
		} else {
			//α無効
			color = ColorAccess::ApplyAlpha(color, alpha);
		}

		// if(data.delay[row] > 0)
		// 	SetRect(&rcDest, -16, data.lasers.length[slot()], 16, 0);
		// else
		SetRect(&rcDest, -data.lasers.width[slot()] / 2, data.lasers.length[slot()], data.lasers.width[slot()] / 2, 0);

		VERTEX_TLX verts[4];
		int srcX[] = { rcSrc.left, rcSrc.right, rcSrc.left, rcSrc.right };
		int srcY[] = { rcSrc.top, rcSrc.top, rcSrc.bottom, rcSrc.bottom };
		int destX[] = { rcDest.left, rcDest.right, rcDest.left, rcDest.right };
		int destY[] = { rcDest.top, rcDest.top, rcDest.bottom, rcDest.bottom };
		for (int iVert = 0; iVert < 4; iVert++) {
			_SetVertexUV(verts[iVert], srcX[iVert], srcY[iVert]);
			_SetVertexPosition(verts[iVert], destX[iVert], destY[iVert]);
			_SetVertexColorARGB(verts[iVert], color);
			verts[iVert].position = woo::transform(verts[iVert].position, matLaser);
		}

		renderer->AddVertex(verts[0]);
		renderer->AddVertex(verts[2]);
		renderer->AddVertex(verts[1]);
		renderer->AddVertex(verts[1]);
		renderer->AddVertex(verts[2]);
		renderer->AddVertex(verts[3]);
	}

	if (data.lasers.source[slot()] && data.fade[row] < 0) {
		StgShotRenderer* renderer = NULL;
		int objSourceBlendType = GetSourceBlendType();
		int sourceBlendType = shotBlendType;
		if (objSourceBlendType == DirectGraphics::MODE_BLEND_NONE) {
			//未設定の場合は、レーザー描画種別を引き継ぐ
			renderer = shotData->GetRendererFromGraphicsBlendType(sourceBlendType);
		} else {
			renderer = shotData->GetRendererFromGraphicsBlendType(objSourceBlendType);
			sourceBlendType = objSourceBlendType;
		}
		if (renderer == NULL)
			return;

		//光源
		engine::math::Mat4 matScale;
		engine::math::Mat4 matRot;
		engine::math::Mat4 matTrans;
		RECT rcSrc;
		RECT rcDest;
		D3DCOLOR color;
		matScale = engine::math::scale(1.0f, 1.0f, 1.0f);
		matRot = woo::rotation(0, 0, woo::radians(data.lasers.direction[slot()] + 270));
		matTrans = engine::math::translation(float(GetPositionX()), float(GetPositionY()), data.z[row]);
		engine::math::Mat4 matSource = engine::math::mul(engine::math::mul(engine::math::mul(matScale, matRot), matTrans), mat);

		rcSrc = shotData->GetDelayRect();
		color = shotData->GetDelayColor();

		int sourceWidth = data.lasers.width[slot()] * 2 / 3;
		SetRect(&rcDest, -sourceWidth, -sourceWidth, sourceWidth, sourceWidth);

		VERTEX_TLX verts[4];
		int srcX[] = { rcSrc.left, rcSrc.right, rcSrc.left, rcSrc.right };
		int srcY[] = { rcSrc.top, rcSrc.top, rcSrc.bottom, rcSrc.bottom };
		int destX[] = { rcDest.left, rcDest.right, rcDest.left, rcDest.right };
		int destY[] = { rcDest.top, rcDest.top, rcDest.bottom, rcDest.bottom };
		for (int iVert = 0; iVert < 4; iVert++) {
			_SetVertexUV(verts[iVert], srcX[iVert], srcY[iVert]);
			_SetVertexPosition(verts[iVert], destX[iVert], destY[iVert]);
			_SetVertexColorARGB(verts[iVert], color);
			verts[iVert].position = woo::transform(verts[iVert].position, matSource);
		}

		renderer->AddVertex(verts[0]);
		renderer->AddVertex(verts[2]);
		renderer->AddVertex(verts[1]);
		renderer->AddVertex(verts[1]);
		renderer->AddVertex(verts[2]);
		renderer->AddVertex(verts[3]);
	}
}

void ShotView::draw_curve(engine::math::Mat4& mat)
{ //original: (engine::math::Mat4 mat)
	if (!data.flags[row].visible)
		return;

	StgShotData* shotData = _GetShotData();
	if (shotData == nullptr)
		return;

	int shotBlendType = StgShotDataList::RENDER_ADD_ARGB;
	StgShotRenderer* renderer = nullptr;
	if (data.delay[row] > 0) {
		int objDelayBlendType = GetSourceBlendType();
		if (objDelayBlendType == DirectGraphics::MODE_BLEND_NONE) {
			renderer = shotData->GetRenderer(StgShotDataList::RENDER_ADD_ARGB);
			shotBlendType = DirectGraphics::MODE_BLEND_ADD_ARGB;
		} else {
			renderer = shotData->GetRendererFromGraphicsBlendType(objDelayBlendType);
		}
	} else {
		int objBlendType = data.blend[row];
		int shotBlendType = objBlendType;
		if (objBlendType == DirectGraphics::MODE_BLEND_NONE) {
			renderer = shotData->GetRenderer(StgShotDataList::RENDER_ADD_ARGB);
			shotBlendType = DirectGraphics::MODE_BLEND_ADD_ARGB;
		} else {
			renderer = shotData->GetRendererFromGraphicsBlendType(objBlendType);
		}
	}
	if (renderer == nullptr)
		return;

	D3DCOLOR color;

	if (data.delay[row] > 0) {
		RECT rcSrc = shotData->GetDelayRect();
		RECT rcDest;

		double expa = 0.5f + (double)data.delay[row] / 30.0f * 2;
		if (expa > 3.5)
			expa = 3.5;

		double ang = GetDirectionAngle() + woo::radians(270); //woo::radians(GetDirectionAngle() + 270)
		auto const [s, c] = engine::simd::sincos(ang);

		color = shotData->GetDelayColor();

		int width = rcSrc.right - rcSrc.left;
		int height = rcSrc.bottom - rcSrc.top;
		SetRect(&rcDest, -width / 2, -height / 2, width / 2, height / 2);
		if (width % 2 == 1)
			rcDest.right += 1;
		if (height % 2 == 1)
			rcDest.bottom += 1;

		VERTEX_TLX verts[4];
		int srcX[] = { rcSrc.left, rcSrc.right, rcSrc.left, rcSrc.right };
		int srcY[] = { rcSrc.top, rcSrc.top, rcSrc.bottom, rcSrc.bottom };
		int destX[] = { rcDest.left, rcDest.right, rcDest.left, rcDest.right };
		int destY[] = { rcDest.top, rcDest.top, rcDest.bottom, rcDest.bottom };
		for (int iVert = 0; iVert < 4; iVert++) {
			VERTEX_TLX vt;

			_SetVertexUV(vt, srcX[iVert], srcY[iVert]);
			_SetVertexPosition(vt, destX[iVert], destY[iVert]);
			_SetVertexColorARGB(vt, color);

			double px = vt.position.x * expa;
			double py = vt.position.y * expa;
			vt.position.x = (px * c - py * s) + float(GetPositionX());
			vt.position.y = (px * s + py * c) + float(GetPositionY());
			vt.position.z = data.z[row];

			vt.position = woo::transform(vt.position, mat);
			verts[iVert] = vt;
		}

		renderer->AddSquareVertex(verts);
	} else {
		auto const& points=history();
        int countPos = points.size();
		RECT rcSrcOrg = shotData->GetRect(data.age[row]);
		double rate = (double)(rcSrcOrg.bottom - rcSrcOrg.top) / (double)max(countPos, 1);

		color = data.color[row];
		double alpha = shotData->GetAlpha() / 255.0;
		if (data.fade[row] >= 0)
			alpha = (double)data.fade[row] / (double)FRAME_FADEDELETE;

		bool bValidAlpha = StgShotData::IsAlphaBlendValidType(shotBlendType);
		if (bValidAlpha) {
			//α有効
			int colorA = ColorAccess::GetColorA(color);
			color = ColorAccess::SetColorA(color, alpha * colorA);
		} else {
			//α無効
			color = ColorAccess::ApplyAlpha(color, alpha);
		}

		RECT_D rcSrcD = GetRectD(rcSrcOrg);
		rcSrcD.bottom = rcSrcD.top;
		double posSrc = 0;

		int countRect = countPos - 1;

		double tAlpha = ColorAccess::GetColorA(color);
		double dAlpha = tAlpha / (double)countRect * 2.0 * data.lasers.tip[slot()];

		VERTEX_TLX oldVerts[4];

        for(std::size_t iPos=0;iPos+1<points.size();++iPos){
			double posXS = points[iPos].x;
			double posYS = points[iPos].y;
			double posXE = points[iPos+1].x;
			double posYE = points[iPos+1].y;

			double dx = posXE - posXS;
			double dy = posYE - posYS;
			double radius = sqrt(dx * dx + dy * dy);

			double c = dx / radius;
			double s = dy / radius;

			RECT_D rcDestD;
			rcSrcD.top = rcSrcOrg.top + posSrc;
			double bottom = rcSrcD.top + rate;
			if (rcSrcD.top == bottom)
				bottom++;
			rcSrcD.bottom = bottom;
			posSrc += rate;

			SetRectD(&rcDestD, -data.lasers.width[slot()] / 2, 0, data.lasers.width[slot()] / 2, radius);

			if (iPos > countRect / 2)
				tAlpha -= dAlpha;
			else if (iPos < countRect / 2)
				tAlpha = iPos * 256 / (countRect / 2) + (255 - data.lasers.tip[slot()] * 255.);
			tAlpha = max(0, tAlpha);

			D3DCOLOR tColor = color;
			bool bValidAlpha = StgShotData::IsAlphaBlendValidType(shotBlendType);
			if (bValidAlpha) {
				int colorA = ColorAccess::GetColorA(tColor);
				tColor = ColorAccess::SetColorA(tColor, tAlpha * colorA);
			} else {
				tColor = ColorAccess::ApplyAlpha(tColor, tAlpha / 255.0);
			}

			VERTEX_TLX verts[4];
			double srcX[] = { rcSrcD.left, rcSrcD.right, rcSrcD.left, rcSrcD.right };
			double srcY[] = { rcSrcD.top, rcSrcD.top, rcSrcD.bottom, rcSrcD.bottom };
			double destY[] = { rcDestD.left, rcDestD.right, rcDestD.left, rcDestD.right };
			double destX[] = { rcDestD.top, rcDestD.top, rcDestD.bottom, rcDestD.bottom };
			for (int iVert = (iPos > 0 ? 2 : 0); iVert < 4; iVert++) {
				VERTEX_TLX vt;
				_SetVertexUV(vt, srcX[iVert], srcY[iVert]);
				_SetVertexPosition(vt, destX[iVert], destY[iVert]);
				_SetVertexColorARGB(vt, tColor);

				double px = vt.position.x;
				double py = vt.position.y;
				vt.position.x = (px * c - py * s) + posXS;
				vt.position.y = (px * s + py * c) + posYS;
				vt.position.z = data.z[row];
				vt.position = woo::transform(vt.position, mat);
				verts[iVert] = vt;
			}

			if (iPos > 0) {
				verts[0] = oldVerts[2];
				verts[1] = oldVerts[3];
			}
			memcpy(&oldVerts, verts, sizeof(VERTEX_TLX) * 4);

			renderer->AddSquareVertex(verts);
		}
	}
}
