#include "Texture.hpp"
import std;
import dnc.engine.callback;
#include "DirectGraphics.hpp"

using namespace gstd;
using namespace directx;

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

bool Texture::CreateRenderTarget(std::wstring name){
 Release();auto tex=TextureManager::GetBase()->CreateRenderTarget(std::move(name));
 if(tex!=NULL)data_=tex->data_;
 return bool(data_);
}
bool Texture::CreateFromFileInLoadThread(std::wstring path,bool probe){
 if(path.empty())return false;
 Release();auto tex=TextureManager::GetBase()->CreateFromFileInLoadThread(std::move(path),probe);
 if(tex!=NULL)data_=tex->data_;
 return bool(data_);
}
void Texture::use_atlas(engine::text::glyph_page page) {
  data_               = std::make_unique<TextureData>();
  data_->image->glyph = true;
  data_->image->page  = std::move(page);
  auto side           = DirectGraphics::GetBase()->session.atlas.side();
  data_->info   = {side, side};
}

auto Texture::asset() -> std::shared_ptr<GpuImage> { return data_ ? data_->asset() : nullptr; }
int Texture::GetWidth() { return data_ ? data_->GetWidth() : 0; }
int Texture::GetHeight() { return data_ ? data_->GetHeight() : 0; }

auto TextureManager::GetLock()->CriticalSection&{return gate_;}
auto TextureManager::Version() const noexcept->std::uint64_t{return catalog.version();}
const std::wstring TextureManager::TARGET_TRANSITION = L"__RENDERTARGET_TRANSITION__";
TextureManager* TextureManager::thisBase_ = NULL;
TextureManager::TextureManager() : catalog(engine::Callback<void(std::wstring const&)>([](auto const& key){
 Logger::WriteTop(L"TextureManager: Texture released. ["+PathProperty::ReduceModuleDirectory(key)+L"]");
})) {}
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
void TextureManager::Clear(){catalog.clear();}
void TextureManager::ReleaseDxResource(){catalog.invalidate();}
void TextureManager::RestoreDxResource(){if(!catalog.restore(DirectGraphics::GetBase()->session))RuntimeFailure::report(L"Texture restore failed");}
namespace {
void image_error(std::wstring const& path, std::wstring_view reason) {
  Logger::WriteWarn(L"TextureManager: Failed to load texture [" + PathProperty::ReduceModuleDirectory(path) + L"]\n\t" + std::wstring(reason));
}
}

// Creation and publication run under the caller's registry lock.
namespace {
bool complete(engine::runtime::TextureCatalog& catalog,std::shared_ptr<TextureData> const& entry,bool async){
 auto* graphics=DirectGraphics::GetBase();
 auto const& path=entry->name;
 auto loaded=catalog.complete(entry,graphics&&graphics->rendering()?&graphics->session:nullptr,[&](bool prefix){return read_texture(path,prefix);});
 if(!loaded){image_error(path,loaded.error());return false;}
 Logger::WriteTop((async?L"TextureManager(LT): Texture loaded. [":L"TextureManager: Texture loaded. [")+PathProperty::ReduceModuleDirectory(path)+L"]");
 return true;
}
}
auto TextureManager::AcquireCanonical(std::wstring const& path)->std::shared_ptr<TextureData>{
 auto [data,fresh]=catalog.reserve(path);
 return fresh&&!complete(catalog,data,false)?nullptr:data;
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
 auto* g=DirectGraphics::GetBase();
 auto [data,fresh]=catalog.target(name,{g->GetScreenWidth(),g->GetScreenHeight()});
 if(fresh) Logger::WriteTop(L"TextureManager: Render target created. ["+PathProperty::ReduceModuleDirectory(name)+L"]");
 return data?new Texture(std::move(data)):nullptr;
}
auto TextureManager::CreateFromFileInLoadThread(std::wstring path,bool probe)->ref_count_ptr<Texture>{
 auto [entry,fresh]=catalog.request(std::move(path));
 if(!entry)return {};
 ref_count_ptr<Texture> result=new Texture(entry);
 if(!fresh)return result;
 auto fail=[&](std::wstring_view msg){catalog.cancel(entry);image_error(entry->name,msg);return result;};
 if(probe){
 auto loaded=catalog.probe(entry,read_texture(entry->name,true));
 if(!loaded)return fail(loaded.error());
 }
 if(!FileManager::GetBase()->AddLoadThreadEvent(new FileManager::LoadThreadEvent(this,entry->name,result)))return fail(L"File loader unavailable");
 return result;
}
void TextureManager::CallFromLoadThread(ref_count_ptr<FileManager::LoadThreadEvent> event){
 auto texture=ref_count_ptr<Texture>::DownCast(event->GetSource());
 if(texture==NULL)return;
 auto data=texture->SharedData();
 { Lock guard(GetLock());if(!data||data->loaded())return; }
 complete(catalog,data,true);
}
auto TextureManager::GetTextureData(std::wstring const& name)->std::shared_ptr<TextureData>{return catalog.find(name);}
auto TextureManager::GetTexture(std::wstring name)->ref_count_ptr<Texture>{
 auto data=catalog.named(name);return data?new Texture(std::move(data)):nullptr;
}
void TextureManager::Add(std::wstring name,ref_count_ptr<Texture> texture){if(texture!=NULL)catalog.add(name,texture->SharedData());}
void TextureManager::Release(std::wstring name){catalog.release(name);}
bool TextureManager::IsDataExists(std::wstring name){return bool(catalog.find(name));}
