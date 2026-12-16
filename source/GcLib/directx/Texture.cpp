#include "Texture.hpp"
#include "DirectGraphics.hpp"

using namespace gstd;
using namespace directx;

/**********************************************************
//TextureData
**********************************************************/
TextureData::TextureData()
{
	manager_ = NULL;

	bLoad_ = true;

	ZeroMemory(&infoImage_, sizeof(ImageSize));
	type_ = TYPE_TEXTURE;
}

TextureData::~TextureData() = default;

namespace {
// Dimension-only loads need just IHDR for PNG. Other formats can carry
// variable-length headers, so fall back to the complete input for them.
auto read_texture(FileReader& reader, bool dimensions) -> std::vector<std::byte> {
  auto const size = reader.GetFileSize();
  if (size <= 0) throw gstd::wexception(L"Empty image");
  auto const length = static_cast<DWORD>(size);
  auto const prefix = dimensions ? std::min<DWORD>(33, length) : length;
  std::vector<std::byte> bytes(prefix);
  if (reader.Read(bytes.data(), prefix) != prefix) throw gstd::wexception(L"Short image read");
  if (prefix == length) return bytes;
  auto const info = engine::image::probe(bytes);
  if (info && info->format == engine::image::image_format::png) return bytes;
  bytes.resize(length);
  if (reader.Read(bytes.data() + prefix, length - prefix) != length - prefix)
    throw gstd::wexception(L"Short image read");
  return bytes;
}
} // namespace

auto TextureData::load_image(std::wstring const& path, std::span<std::byte const> bytes) -> void {
  if (!DirectGraphics::GetBase()->rendering()) {
    auto info = engine::image::probe(bytes);
    if (!info) throw gstd::wexception(L"Invalid image header");
    infoImage_ = {info->width, info->height};
    return;
  }
  auto decoded = engine::image::decode(bytes);
  if (!decoded) throw gstd::wexception(L"Image decoding failed");
  engine::image::apply_color_key(*decoded, path.find(L".bmp") != std::wstring::npos);
  infoImage_    = {decoded->width, decoded->height};
  image->pixels = std::move(*decoded);
}

/**********************************************************
//Texture
**********************************************************/
Texture::Texture()
{
}
Texture::Texture(Texture* texture)
{
	{
		Lock lock(TextureManager::GetBase()->GetLock());
		data_ = texture->data_;
	}
}
Texture::~Texture()
{
	Release();
}
void Texture::Release()
{
	{
		Lock lock(TextureManager::GetBase()->GetLock());
		if (data_ != NULL) {
			TextureManager* manager = data_->manager_;
			if (manager != NULL && manager->IsDataExists(data_->name_)) {
				int countRef = data_.GetReferenceCount();
				//自身とTextureManager内の数だけになったら削除
				if (countRef == 2) {
					manager->_ReleaseTextureData(data_->name_);
				}
			}
			data_ = NULL;
		}
	}
}
std::wstring Texture::GetName()
{
	std::wstring res = L"";
	{
		Lock lock(TextureManager::GetBase()->GetLock());
		if (data_ != NULL)
			res = data_->GetName();
	}
	return res;
}
bool Texture::CreateFromFile(std::wstring path)
{
	path = PathProperty::GetUnique(path);

	bool res = false;
	{
		Lock lock(TextureManager::GetBase()->GetLock());
		if (data_ != NULL)
			Release();
		TextureManager* manager = TextureManager::GetBase();
		ref_count_ptr<Texture> texture = manager->CreateFromFile(path);
		if (texture != NULL) {
			data_ = texture->data_;
		}
		res = data_ != NULL;
	}

	return res;
}

bool Texture::CreateRenderTarget(std::wstring name)
{
	bool res = false;
	{
		Lock lock(TextureManager::GetBase()->GetLock());
		if (data_ != NULL)
			Release();
		TextureManager* manager = TextureManager::GetBase();
		ref_count_ptr<Texture> texture = manager->CreateRenderTarget(name);
		if (texture != NULL) {
			data_ = texture->data_;
		}
		res = data_ != NULL;
	}
	return res;
}
bool Texture::CreateFromFileInLoadThread(std::wstring path, bool bLoadImageInfo)
{
	path = PathProperty::GetUnique(path);

	bool res = false;
	{
		Lock lock(TextureManager::GetBase()->GetLock());
		if (data_ != NULL)
			Release();
		TextureManager* manager = TextureManager::GetBase();
		ref_count_ptr<Texture> texture = manager->CreateFromFileInLoadThread(path, bLoadImageInfo);
		if (texture != NULL) {
			data_ = texture->data_;
		}
		res = data_ != NULL;
	}

	return res;
}

void Texture::use_atlas(engine::text::glyph_page page) {
  data_               = new TextureData();
  data_->image->glyph = true;
  data_->image->page  = std::move(page);
  auto side           = DirectGraphics::GetBase()->session.atlas.side();
  data_->infoImage_   = {side, side};
}

auto Texture::asset() -> std::shared_ptr<GpuImage> {
  auto start = timeGetTime();
  for (;;) {
    {
      Lock lock(TextureManager::GetBase()->GetLock());
      if (data_ == NULL) return {};
      if (data_->bLoad_) return data_->image;
    }
    if (timeGetTime() - start > 10000) throw gstd::wexception(L"Texture loading timed out");
    Sleep(1);
  }
}
int Texture::GetWidth()
{
	int res = 0;
	{
		Lock lock(TextureManager::GetBase()->GetLock());
		TextureData* data = _GetTextureData();
		if (data != NULL)
			res = data->infoImage_.Width;
	}
	return res;
}
int Texture::GetHeight()
{
	int res = 0;
	{
		Lock lock(TextureManager::GetBase()->GetLock());
		TextureData* data = _GetTextureData();
		if (data != NULL)
			res = data->infoImage_.Height;
	}
	return res;
}
/**********************************************************
//TextureManager
**********************************************************/
const std::wstring TextureManager::TARGET_TRANSITION = L"__RENDERTARGET_TRANSITION__";
TextureManager* TextureManager::thisBase_ = NULL;
TextureManager::TextureManager()
{
}
TextureManager::~TextureManager()
{
	DirectGraphics* graphics = DirectGraphics::GetBase();
	graphics->RemoveDirectGraphicsListener(this);
	this->Clear();

	FileManager::GetBase()->RemoveLoadThreadListener(this);

	panelInfo_ = NULL;
	thisBase_ = NULL;
}
bool TextureManager::Initialize()
{
	if (thisBase_ != NULL)
		return false;

	thisBase_ = this;
	DirectGraphics* graphics = DirectGraphics::GetBase();
	graphics->AddDirectGraphicsListener(this);

	ref_count_ptr<Texture> texTransition = new Texture();
	bool res = texTransition->CreateRenderTarget(TARGET_TRANSITION);
	Add(TARGET_TRANSITION, texTransition);

	FileManager::GetBase()->AddLoadThreadListener(this);

	return res;
}
void TextureManager::Clear()
{
	{
		Lock lock(lock_);
		mapTexture_.clear();
		mapTextureData_.clear();
	}
}
void TextureManager::_ReleaseTextureData(std::wstring name)
{
	{
		Lock lock(lock_);
		if (IsDataExists(name)) {
			mapTextureData_[name]->bLoad_ = true; //読み込み完了扱い
			mapTextureData_.erase(name);
			Logger::WriteTop(StringUtility::Format(L"TextureManager：テクスチャを解放しました[%s]", name.c_str()));
		}
	}
}

// The session owns GPU handles. CPU images survive a device rebuild.
void TextureManager::ReleaseDxResource() {
  Lock lock(lock_);
  for (auto& [name, data]: mapTextureData_) {
    auto& asset  = *data->image;
    asset.rt     = {};
    asset.handle = {};
    asset.mip    = {};
  }
}

void TextureManager::RestoreDxResource() {
  Lock  lock(lock_);
  auto& session = DirectGraphics::GetBase()->session;
  for (auto& [name, data]: mapTextureData_)
    if (data->image->target) session.resolve(data->image);
}
bool TextureManager::_CreateFromFile(std::wstring path)
{
	if (IsDataExists(path)) {
		return true;
	}

	//まだ作成されていないなら、作成
	try {
		ref_count_ptr<FileReader> reader = FileManager::GetBase()->GetFileReader(path);
		if (reader == NULL)
			throw gstd::wexception(L"ファイルが見つかりません");
		if (!reader->Open())
			throw gstd::wexception(L"ファイルが開けません");

    ref_count_ptr<TextureData> data(new TextureData());
    data->load_image(path, read_texture(*reader, !DirectGraphics::GetBase()->rendering()));

    mapTextureData_[path] = data;
		data->manager_ = this;
		data->name_ = path;


		Logger::WriteTop(StringUtility::Format(L"TextureManager：テクスチャを読み込みました[%s]", path.c_str()));
	} catch (gstd::wexception& e) {
		std::wstring str = StringUtility::Format(L"TextureManager：テクスチャ読み込み失敗[%s]\n\t%s", path.c_str(), e.what());
		Logger::WriteTop(str);
		return false;
	}
	return true;
}
bool TextureManager::_CreateRenderTarget(std::wstring name)
{
	if (IsDataExists(name)) {
		return true;
	}

	bool res = true;
	try {
		ref_count_ptr<TextureData> data = new TextureData();
		DirectGraphics* graphics = DirectGraphics::GetBase();
    auto                       width    = gfx::target_extent(graphics->GetScreenWidth()),
                               height   = gfx::target_extent(graphics->GetScreenHeight());
    if (!width || !height) throw gstd::wexception(L"Invalid target dimensions");
    data->image->target = true;
    data->image->pixels = {width, height, {}};

    mapTextureData_[name] = data;
		data->manager_ = this;
		data->name_ = name;
		data->type_ = TextureData::TYPE_RENDER_TARGET;
		data->infoImage_.Width = width;
		data->infoImage_.Height = height;

		Logger::WriteTop(StringUtility::Format(L"TextureManager：レンダリングターゲット作成[%s]", name.c_str()));

	} catch (...) {
		Logger::WriteTop(StringUtility::Format(L"TextureManager：レンダリングターゲット作成失敗[%s]", name.c_str()));
		res = false;
	}
	return res;
}
gstd::ref_count_ptr<Texture> TextureManager::CreateFromFile(std::wstring path)
{
	path = PathProperty::GetUnique(path);
	gstd::ref_count_ptr<Texture> res;
	{
		Lock lock(lock_);
		bool bExist = mapTexture_.find(path) != mapTexture_.end();
		if (bExist) {
			res = mapTexture_[path];
		} else {
			bool bSuccess = _CreateFromFile(path);
			if (bSuccess) {
				res = new Texture();
				res->data_ = mapTextureData_[path];
			}
		}
	}
	return res;
}

gstd::ref_count_ptr<Texture> TextureManager::CreateRenderTarget(std::wstring name)
{
	gstd::ref_count_ptr<Texture> res;
	{
		Lock lock(lock_);
		bool bExist = mapTexture_.find(name) != mapTexture_.end();
		if (bExist) {
			res = mapTexture_[name];
		} else {
			bool bSuccess = _CreateRenderTarget(name);
			if (bSuccess) {
				res = new Texture();
				res->data_ = mapTextureData_[name];
			}
		}
	}
	return res;
}
gstd::ref_count_ptr<Texture> TextureManager::CreateFromFileInLoadThread(std::wstring path, bool bLoadImageInfo)
{
	path = PathProperty::GetUnique(path);
	gstd::ref_count_ptr<Texture> res;
	{
		Lock lock(lock_);
		bool bExist = mapTexture_.find(path) != mapTexture_.end();

		if (bExist) {
			res = mapTexture_[path];
		} else {
			bool bLoadTarget = true;
			res = new Texture();
			if (!IsDataExists(path)) {
				ref_count_ptr<TextureData> data(new TextureData());
				mapTextureData_[path] = data;
				data->manager_ = this;
				data->name_ = path;
				data->bLoad_ = false;

				//画像情報だけ事前に読み込み
				if (bLoadImageInfo) {
					try {
						ref_count_ptr<FileReader> reader = FileManager::GetBase()->GetFileReader(path);
						if (reader == NULL)
							throw gstd::wexception(L"ファイルが見つかりません");
						if (!reader->Open())
							throw gstd::wexception(L"ファイルが開けません");

            auto bytes = read_texture(*reader, true);
            auto info  = engine::image::probe(bytes);
            if (!info) throw gstd::wexception(L"Invalid image header");
            data->infoImage_ = {info->width, info->height};

          } catch (gstd::wexception& e) {
						std::wstring str = StringUtility::Format(L"TextureManager：テクスチャ読み込み失敗[%s]\n\t%s", path.c_str(), e.what());
						Logger::WriteTop(str);
						data->bLoad_ = true; //読み込み完了扱い
						bLoadTarget = false;
					}
				}
			} else
				bLoadTarget = false;

			res->data_ = mapTextureData_[path];
			if (bLoadTarget) {
				ref_count_ptr<FileManager::LoadObject> source = res;
				ref_count_ptr<FileManager::LoadThreadEvent> event = new FileManager::LoadThreadEvent(this, path, res);
				FileManager::GetBase()->AddLoadThreadEvent(event);
			}
		}
	}
	return res;
}
void TextureManager::CallFromLoadThread(ref_count_ptr<FileManager::LoadThreadEvent> event)
{
	std::wstring path = event->GetPath();
	{
		Lock lock(lock_);
		ref_count_ptr<Texture> texture = ref_count_ptr<Texture>::DownCast(event->GetSource());
		if (texture == NULL)
			return;

		ref_count_ptr<TextureData> data = texture->data_;
		if (data == NULL || data->bLoad_)
			return;

		int countRef = data.GetReferenceCount();
		//自身とTextureManager内の数だけになったら読み込まない。
		if (countRef <= 2) {
			data->bLoad_ = true; //念のため読み込み完了扱い
			return;
		}

		try {
			ref_count_ptr<FileReader> reader = FileManager::GetBase()->GetFileReader(path);
			if (reader == NULL)
				throw gstd::wexception(L"ファイルが見つかりません");
			if (!reader->Open())
				throw gstd::wexception(L"ファイルが開けません");

      data->load_image(path, read_texture(*reader, !DirectGraphics::GetBase()->rendering()));

      Logger::WriteTop(StringUtility::Format(L"TextureManager：テクスチャを読み込みました(LT)[%s]", path.c_str()));
		} catch (gstd::wexception& e) {
			std::wstring str = StringUtility::Format(L"TextureManager：テクスチャ読み込み失敗(LT)[%s]\n\t%s", path.c_str(), e.what());
			Logger::WriteTop(str);
		}
		data->bLoad_ = true;
	}
}

gstd::ref_count_ptr<TextureData> TextureManager::GetTextureData(std::wstring name)
{
	gstd::ref_count_ptr<TextureData> res;
	{
		Lock lock(lock_);
		bool bExist = mapTextureData_.find(name) != mapTextureData_.end();
		if (bExist) {
			res = mapTextureData_[name];
		}
	}
	return res;
}

gstd::ref_count_ptr<Texture> TextureManager::GetTexture(std::wstring name)
{
	gstd::ref_count_ptr<Texture> res;
	{
		Lock lock(lock_);
		bool bExist = mapTexture_.find(name) != mapTexture_.end();
		if (bExist) {
			res = mapTexture_[name];
		}
	}
	return res;
}

void TextureManager::Add(std::wstring name, gstd::ref_count_ptr<Texture> texture)
{
	{
		Lock lock(lock_);
		bool bExist = mapTexture_.find(name) != mapTexture_.end();
		if (!bExist) {
			mapTexture_[name] = texture;
		}
	}
}
void TextureManager::Release(std::wstring name)
{
	{
		Lock lock(lock_);
		mapTexture_.erase(name);
	}
}
bool TextureManager::IsDataExists(std::wstring name)
{
	bool res = false;
	{
		Lock lock(lock_);
		res = mapTextureData_.find(name) != mapTextureData_.end();
	}
	return res;
}

/**********************************************************
//TextureInfoPanel
**********************************************************/
TextureInfoPanel::TextureInfoPanel()
{
	timeUpdateInterval_ = 500;
}
TextureInfoPanel::~TextureInfoPanel()
{
	Stop();
	Join(1000);
}
bool TextureInfoPanel::_AddedLogger(HWND hTab)
{
	Create(hTab);

	gstd::WListView::Style styleListView;
	styleListView.SetStyle(WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SHOWSELALWAYS | LVS_SINGLESEL | LVS_NOSORTHEADER);
	styleListView.SetStyleEx(WS_EX_CLIENTEDGE);
	styleListView.SetListViewStyleEx(LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
	wndListView_.Create(hWnd_, styleListView);

	wndListView_.AddColumn(64, ROW_ADDRESS, L"Address");
	wndListView_.AddColumn(96, ROW_NAME, L"Name");
	wndListView_.AddColumn(48, ROW_FULLNAME, L"FullName");
	wndListView_.AddColumn(32, ROW_COUNT_REFFRENCE, L"Ref");
	wndListView_.AddColumn(48, ROW_WIDTH_IMAGE, L"Width");
	wndListView_.AddColumn(48, ROW_HEIGHT_IMAGE, L"Height");

	Start();

	return true;
}
void TextureInfoPanel::LocateParts()
{
	int wx = GetClientX();
	int wy = GetClientY();
	int wWidth = GetClientWidth();
	int wHeight = GetClientHeight();

	wndListView_.SetBounds(wx, wy, wWidth, wHeight);
}
void TextureInfoPanel::_Run()
{
	while (GetStatus() == RUN) {
		TextureManager* manager = TextureManager::GetBase();
		if (manager != NULL)
			Update(manager);
		Sleep(timeUpdateInterval_);
	}
}
void TextureInfoPanel::Update(TextureManager* manager)
{
	if (!IsWindowVisible())
		return;
	std::set<std::wstring> setKey;
	std::map<std::wstring, gstd::ref_count_ptr<TextureData>>::iterator itrMap;
	{
		Lock lock(manager->GetLock());

		std::map<std::wstring, gstd::ref_count_ptr<TextureData>>& mapData = manager->mapTextureData_;
		for (itrMap = mapData.begin(); itrMap != mapData.end(); itrMap++) {
			std::wstring name = itrMap->first;
			TextureData* data = (itrMap->second).GetPointer();

			void* address = data;
			std::wstring key = StringUtility::Format(L"%p", address);
			int index = wndListView_.GetIndexInColumn(key, ROW_ADDRESS);
			if (index == -1) {
				index = wndListView_.GetRowCount();
				wndListView_.SetText(index, ROW_ADDRESS, key);
			}

			int countRef = (itrMap->second).GetReferenceCount();
			ImageSize* infoImage = &data->infoImage_;

			wndListView_.SetText(index, ROW_NAME, PathProperty::GetFileName(name));
			wndListView_.SetText(index, ROW_FULLNAME, name);
			wndListView_.SetText(index, ROW_COUNT_REFFRENCE, StringUtility::Format(L"%d", countRef));
			wndListView_.SetText(index, ROW_WIDTH_IMAGE, StringUtility::Format(L"%d", infoImage->Width));
			wndListView_.SetText(index, ROW_HEIGHT_IMAGE, StringUtility::Format(L"%d", infoImage->Height));

			setKey.insert(key);
		}
	}

	for (int iRow = 0; iRow < wndListView_.GetRowCount();) {
		std::wstring key = wndListView_.GetText(iRow, ROW_ADDRESS);
		if (setKey.find(key) != setKey.end())
			iRow++;
		else
			wndListView_.DeleteRow(iRow);
	}
}
