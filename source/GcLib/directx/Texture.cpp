#include "Texture.hpp"
import std;
#include "DirectGraphics.hpp"

using namespace gstd;
using namespace directx;

/**********************************************************
//TextureData
**********************************************************/
TextureData::TextureData()
{
	bLoad_ = true;

	ZeroMemory(&infoImage_, sizeof(ImageSize));
	type_ = TYPE_TEXTURE;
}

TextureData::~TextureData() = default;

namespace {
// Dimension-only loads need just IHDR for PNG. Other formats can carry
// variable-length headers, so fall back to the complete input for them.
using ImageBytes = std::expected<std::vector<std::byte>, std::wstring_view>;
auto read_texture(std::wstring const& path, bool dimensions) -> ImageBytes {
  auto file = FileManager::GetBase()->GetFileReader(path);
  if (file == NULL) return std::unexpected(L"Cannot open file");
  if (!file->Open()) return std::unexpected(L"Cannot open file");
  auto& reader = *file;
  auto const size = reader.GetFileSize();
  if (size <= 0) return std::unexpected(L"Empty image");
  auto const length = static_cast<DWORD>(size);
  auto const prefix = dimensions ? std::min<DWORD>(33, length) : length;
  std::vector<std::byte> bytes(prefix);
  if (reader.Read(bytes.data(), prefix) != prefix) return std::unexpected(L"Short image read");
  if (prefix == length) return bytes;
  auto const info = engine::image::probe(bytes);
  if (info && info->format == engine::image::image_format::png) return bytes;
  bytes.resize(length);
  if (reader.Read(bytes.data() + prefix, length - prefix) != length - prefix)
    return std::unexpected(L"Short image read");
  return bytes;
}
} // namespace

auto TextureData::load_image(std::wstring const& path, std::vector<std::byte> bytes) -> std::expected<void, std::wstring_view> {
  auto& graphics=*DirectGraphics::GetBase();
  if (!graphics.rendering()) {
    auto info = engine::image::probe(bytes);
    if (!info) return std::unexpected(L"Invalid image header");
    infoImage_ = {info->width, info->height};
    return {};
  }
  if(auto ready=graphics.session.find_preloaded(path,bytes)){
    image=std::move(ready);
    infoImage_={image->pixels.width,image->pixels.height};
    return {};
  }
  auto decoded = engine::image::decode(bytes);
  if (!decoded) return std::unexpected(L"Image decoding failed");
  image->keyed = engine::preload::bmp_color_key(path);
  engine::image::apply_color_key(*decoded, image->keyed);
  infoImage_    = {decoded->width, decoded->height};
  image->pixels = std::move(*decoded);
  image->encoded = std::move(bytes);
  return {};
}

/**********************************************************
//Texture
**********************************************************/
// Failed binds used to install a non-null wrapper with zero dimensions.
// Keep UV operations distinct from a sprite that was never bound.
auto TextureData::missing() -> std::shared_ptr<TextureData> {
  static auto const empty = [] {
    std::shared_ptr<TextureData> data = std::make_unique<TextureData>();
    data->image.reset();
    return data;
  }();
  return empty;
}

auto TextureData::GetImageInfo() const -> ImageSize {
  if (loaded()) return infoImage_;
  // Before decoding, Woo exposes the optional header dimensions (otherwise zero).
  if (auto gate = load_lock_.lock()) {
    Lock guard(*gate);
    return infoImage_;
  }
  return infoImage_;
}

auto TextureData::asset() const -> std::shared_ptr<GpuImage> {
  if (loaded()) return image;
  auto const start = timeGetTime();
  while (auto gate = load_lock_.lock()) {
    {
      Lock guard(*gate);
      if (loaded()) return image;
    }
    if (timeGetTime() - start > 10000) { gstd::RuntimeFailure::report(L"Texture loading timed out"); return {}; }
    Sleep(1);
  }
  return loaded() ? image : nullptr;
}

Texture::Texture() = default;
Texture::Texture(Texture* texture) : data_(texture->data_) {}
Texture::Texture(std::shared_ptr<TextureData> data) noexcept : data_(std::move(data)) {}
Texture::~Texture() = default;

void Texture::Release() { data_.reset(); }

std::wstring Texture::GetName() { return data_ ? data_->GetName() : std::wstring{}; }

bool Texture::CreateFromFile(std::wstring path) {
  if (path.empty()) return false;
  path = PathProperty::GetUnique(std::move(path));
  Release();
  data_ = TextureManager::GetBase()->AcquireCanonical(path);
  return bool(data_);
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
  if (path.empty()) return false;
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
  data_               = std::make_unique<TextureData>();
  data_->image->glyph = true;
  data_->image->page  = std::move(page);
  auto side           = DirectGraphics::GetBase()->session.atlas.side();
  data_->infoImage_   = {side, side};
}

auto Texture::asset() -> std::shared_ptr<GpuImage> { return data_ ? data_->asset() : nullptr; }
int Texture::GetWidth() { return data_ ? data_->GetWidth() : 0; }
int Texture::GetHeight() { return data_ ? data_->GetHeight() : 0; }

struct TextureManager::Registry {
  CriticalSection lock_;
  std::unordered_map<std::wstring, std::weak_ptr<TextureData>> mapTextureData_;
  std::atomic<std::uint64_t> version_{1};

  auto find(std::wstring const& key) const -> std::shared_ptr<TextureData> {
    auto it = mapTextureData_.find(key);
    return it == mapTextureData_.end() ? nullptr : it->second.lock();
  }

  void visit(auto&& fn) {
    // Releasing our pin can recursively erase the current node.
    for (auto it = mapTextureData_.begin(); it != mapTextureData_.end();) {
      if (auto data = (it++)->second.lock()) fn(*data);
    }
  }
};

auto TextureManager::GetLock() -> CriticalSection& { return registry_->lock_; }

auto TextureManager::Version() const noexcept -> std::uint64_t {
  return registry_->version_.load(std::memory_order_acquire);
}

auto TextureManager::make_data(std::wstring const& key) -> std::shared_ptr<TextureData> {
  auto evict = [weak_registry = std::weak_ptr{registry_}, key](TextureData* ptr) {
    std::unique_ptr<TextureData> destroy(ptr);
    if (auto reg = weak_registry.lock()) {
      Lock guard(reg->lock_);
      auto it = reg->mapTextureData_.find(key);
      if (it == reg->mapTextureData_.end() || !it->second.expired()) return;
      reg->mapTextureData_.erase(it);
      ++reg->version_;
      Logger::WriteTop(StringUtility::Format(L"TextureManager: Texture released. [%s]", PathProperty::ReduceModuleDirectory(key).c_str()));
    }
  };
  std::shared_ptr<TextureData> data(new TextureData(), std::move(evict));
  data->name_ = key;
  return data;
}

const std::wstring TextureManager::TARGET_TRANSITION = L"__RENDERTARGET_TRANSITION__";
TextureManager* TextureManager::thisBase_ = NULL;
TextureManager::TextureManager() : registry_(std::make_unique<Registry>()) {}
TextureManager::~TextureManager()
{
	FileManager::GetBase()->RemoveLoadThreadListener(this);
	DirectGraphics* graphics = DirectGraphics::GetBase();
	graphics->RemoveDirectGraphicsListener(this);
	this->Clear();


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
void TextureManager::Clear() {
  Lock guard(GetLock());
  mapTexture_.clear();
  registry_->visit([](TextureData& data) {
    if (!data.loaded()) {
      data.image.reset();
      data.bLoad_.store(true, std::memory_order_release);
    }
  });
  registry_->mapTextureData_.clear();
  ++registry_->version_;
}

// The session owns GPU handles. Immutable encoded sources survive a device rebuild.
void TextureManager::ReleaseDxResource() {
  Lock guard(GetLock());
  registry_->visit([](TextureData& data) {
    if (!data.image) return;
    data.image->rt = {};
    data.image->handle = {};
    data.image->mip = {};
  });
}

void TextureManager::RestoreDxResource() {
  Lock guard(GetLock());
  auto& session = DirectGraphics::GetBase()->session;
  registry_->visit([&](TextureData& data) {
    if (data.image && data.image->target) session.resolve(data.image);
  });
}

namespace {
void image_error(std::wstring const& path, std::wstring_view reason) {
  Logger::WriteWarn(L"TextureManager: Failed to load texture [" + PathProperty::ReduceModuleDirectory(path) + L"]\n\t" + std::wstring(reason));
}
}

// Creation and publication run under the caller's registry lock.
auto TextureManager::_CreateFromFile(std::wstring const& path) -> std::shared_ptr<TextureData> {
  auto data = make_data(path);
  auto loaded = read_texture(path, !DirectGraphics::GetBase()->rendering()).and_then(
      [&](auto bytes) { return data->load_image(path, std::move(bytes)); });
  if (!loaded) { image_error(path, loaded.error()); return {}; }
  registry_->mapTextureData_[path] = data;
  Logger::WriteTop(StringUtility::Format(L"TextureManager: Texture loaded. [%s]", PathProperty::ReduceModuleDirectory(path).c_str()));
  return data;
}

auto TextureManager::_CreateRenderTarget(std::wstring const& name) -> std::shared_ptr<TextureData> {
  auto* graphics = DirectGraphics::GetBase();
  auto width = gfx::target_extent(graphics->GetScreenWidth());
  auto height = gfx::target_extent(graphics->GetScreenHeight());
  if (!width || !height) { image_error(name, L"Invalid target dimensions"); return {}; }
  auto data = make_data(name);
  data->image->target = true;
  data->image->pixels = {width, height, {}};
  data->type_ = TextureData::TYPE_RENDER_TARGET;
  data->infoImage_ = {width, height};
  registry_->mapTextureData_[name] = data;
  Logger::WriteTop(StringUtility::Format(L"TextureManager: Render target created. [%s]", PathProperty::ReduceModuleDirectory(name).c_str()));
  return data;
}

auto TextureManager::AcquireCanonical(std::wstring const& path) -> std::shared_ptr<TextureData> {
  Lock guard(GetLock());
  if (auto it = mapTexture_.find(path); it != mapTexture_.end())
    return it->second.GetPointer() ? it->second->SharedData() : nullptr;
  if (auto data = registry_->find(path)) return data;
  return _CreateFromFile(path);
}

auto TextureManager::FromCanonical(std::wstring const& path) -> ref_count_ptr<Texture> {
  auto data = AcquireCanonical(path);
  return data ? new Texture(std::move(data)) : nullptr;
}

auto TextureManager::CreateFromFile(std::wstring path) -> ref_count_ptr<Texture> {
  if (path.empty()) return NULL;
  return FromCanonical(PathProperty::GetUnique(std::move(path)));
}

auto TextureManager::CreateRenderTarget(std::wstring name) -> ref_count_ptr<Texture> {
  Lock guard(GetLock());
  if (auto it = mapTexture_.find(name); it != mapTexture_.end()) return it->second;
  auto data = registry_->find(name);
  if (!data) data = _CreateRenderTarget(name);
  return data ? new Texture(std::move(data)) : nullptr;
}

auto TextureManager::CreateFromFileInLoadThread(std::wstring path, bool bLoadImageInfo) -> ref_count_ptr<Texture> {
  if (path.empty()) return NULL;
  path = PathProperty::GetUnique(std::move(path));
  Lock guard(GetLock());
  if (auto it = mapTexture_.find(path); it != mapTexture_.end()) return it->second;
  if (auto data = registry_->find(path)) return new Texture(std::move(data));

  auto data = make_data(path);
  data->load_lock_ = std::shared_ptr<CriticalSection>(registry_, &GetLock());
  data->bLoad_.store(false, std::memory_order_relaxed);
  registry_->mapTextureData_[path] = data;
  ref_count_ptr<Texture> result = new Texture(data);
  auto failed = [&](std::wstring_view reason) {
    image_error(path, reason);
    data->image.reset();
    data->bLoad_.store(true, std::memory_order_release);
    return result;
  };
  if (bLoadImageInfo) {
    auto bytes = read_texture(path, true);
    if (!bytes) return failed(bytes.error());
    auto info = engine::image::probe(*bytes);
    if (!info) return failed(L"Invalid image header");
    data->infoImage_ = {info->width, info->height};
  }
  if (!FileManager::GetBase()->AddLoadThreadEvent(new FileManager::LoadThreadEvent(this, path, result)))
    return failed(L"File loader unavailable");
  return result;
}

void TextureManager::CallFromLoadThread(ref_count_ptr<FileManager::LoadThreadEvent> event) {
  auto path = event->GetPath();
  Lock guard(GetLock());
  auto texture = ref_count_ptr<Texture>::DownCast(event->GetSource());
  if (texture == NULL) return;
  auto data = texture->SharedData();
  if (!data || data->loaded()) return;
  // Clear publishes cancellation under this lock. Reuse of the wrapper is irrelevant.
  if (registry_->find(path) != data) {
    data->image.reset();
    data->bLoad_.store(true, std::memory_order_release);
    return;
  }
  auto loaded = read_texture(path, !DirectGraphics::GetBase()->rendering()).and_then(
      [&](auto bytes) { return data->load_image(path, std::move(bytes)); });
  if (loaded) {
    Logger::WriteTop(L"TextureManager(LT): Texture loaded. [" + PathProperty::ReduceModuleDirectory(path) + L"]");
  } else {
    image_error(path, loaded.error());
    data->image.reset();
  }
  data->bLoad_.store(true, std::memory_order_release);
}

auto TextureManager::GetTextureData(std::wstring const& name) -> std::shared_ptr<TextureData> {
  Lock guard(GetLock());
  return registry_->find(name);
}

auto TextureManager::GetTexture(std::wstring name) -> ref_count_ptr<Texture> {
  Lock guard(GetLock());
  if (auto it = mapTexture_.find(name); it != mapTexture_.end()) return it->second;
  return {};
}

void TextureManager::Add(std::wstring name, ref_count_ptr<Texture> texture) {
  Lock guard(GetLock());
  mapTexture_.try_emplace(std::move(name), texture);
  ++registry_->version_;
}

void TextureManager::Release(std::wstring name) {
  Lock guard(GetLock());
  mapTexture_.erase(name);
  ++registry_->version_;
}

bool TextureManager::IsDataExists(std::wstring name) {
  Lock guard(GetLock());
  auto it = registry_->mapTextureData_.find(name);
  return it != registry_->mapTextureData_.end() && !it->second.expired();
}
