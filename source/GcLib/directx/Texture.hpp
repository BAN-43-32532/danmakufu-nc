#ifndef __DIRECTX_TEXTURE__
#define __DIRECTX_TEXTURE__

#include "DirectGraphics.hpp"
#include "DxConstant.hpp"

namespace directx {

class TextureData;
class Texture;
class TextureManager;

/**********************************************************
//Texture
**********************************************************/
class TextureData {
  friend struct GraphicsSession;
	friend Texture;
	friend TextureManager;

public:
	enum {
		TYPE_TEXTURE,
		TYPE_RENDER_TARGET,
	};

public:
	TextureData();
	virtual ~TextureData();
  auto GetName() const -> std::wstring { return name_; }
  auto GetImageInfo() const -> ImageSize;
  auto GetWidth() const -> int { return GetImageInfo().Width; }
  auto GetHeight() const -> int { return GetImageInfo().Height; }
  auto asset() const -> std::shared_ptr<GpuImage>;
  static auto missing() -> std::shared_ptr<TextureData>;
  auto loaded() const noexcept -> bool { return bLoad_.load(std::memory_order_acquire); }

protected:
  int type_;
  std::weak_ptr<gstd::CriticalSection> load_lock_;
  auto                      load_image(std::wstring const& path, std::vector<std::byte> bytes) -> std::expected<void, std::wstring_view>;
  std::shared_ptr<GpuImage> image = std::make_unique<GpuImage>();
  ImageSize                 infoImage_;
  std::wstring name_;
	std::atomic<bool> bLoad_{};


};

class Texture : public gstd::FileManager::LoadObject {
	friend TextureData;
	friend TextureManager;

public:
	Texture();
	Texture(Texture* texture);
  explicit Texture(std::shared_ptr<TextureData> data) noexcept;
  auto SharedData() const noexcept -> std::shared_ptr<TextureData> const& { return data_; }
	virtual ~Texture();
	void Release();

	std::wstring GetName();
	bool CreateFromFile(std::wstring path);
	bool CreateRenderTarget(std::wstring name);
	bool CreateFromFileInLoadThread(std::wstring path, bool bLoadImageInfo = false);

  auto asset() -> std::shared_ptr<GpuImage>;
  void use_atlas(engine::text::glyph_page page);

  int GetWidth();
	int GetHeight();
  bool IsLoad() const noexcept { return data_ && data_->loaded(); }

protected:
  std::shared_ptr<TextureData> data_;
};

/**********************************************************
	//TextureManager
	**********************************************************/
class TextureManager : public DirectGraphicsListener, public gstd::FileManager::LoadThreadListener {
	friend Texture;
	friend TextureData;
	static TextureManager* thisBase_;

public:
	static const std::wstring TARGET_TRANSITION;

public:
	TextureManager();
	virtual ~TextureManager();
	static TextureManager* GetBase() { return thisBase_; }
	virtual bool Initialize();
	auto GetLock() -> gstd::CriticalSection&;

	virtual void Clear();
	virtual void Add(std::wstring name, gstd::ref_count_ptr<Texture> texture); //テクスチャの参照を保持します
	virtual void Release(std::wstring name); //保持している参照を解放します
	virtual bool IsDataExists(std::wstring name);

	virtual void ReleaseDirectGraphics() { ReleaseDxResource(); }
	virtual void RestoreDirectGraphics() { RestoreDxResource(); }
	void ReleaseDxResource();
	void RestoreDxResource();

	auto GetTextureData(std::wstring const& name) -> std::shared_ptr<TextureData>;
  auto AcquireCanonical(std::wstring const& canonical_path) -> std::shared_ptr<TextureData>;
  auto Version() const noexcept -> std::uint64_t;
	gstd::ref_count_ptr<Texture> FromCanonical(std::wstring const& path);
    gstd::ref_count_ptr<Texture> CreateFromFile(std::wstring path); //テクスチャを読み込みます。TextureDataは保持しますが、Textureは保持しません。
	gstd::ref_count_ptr<Texture> CreateRenderTarget(std::wstring name);
	gstd::ref_count_ptr<Texture> GetTexture(std::wstring name); //作成済みのテクスチャを取得します
	gstd::ref_count_ptr<Texture> CreateFromFileInLoadThread(std::wstring path, bool bLoadImageInfo = false);
	virtual void CallFromLoadThread(gstd::ref_count_ptr<gstd::FileManager::LoadThreadEvent> event);


private:
  struct Registry;
  std::shared_ptr<Registry> registry_;
  std::map<std::wstring, gstd::ref_count_ptr<Texture>> mapTexture_;

  auto make_data(std::wstring const& key) -> std::shared_ptr<TextureData>;
  auto _CreateFromFile(std::wstring const& path) -> std::shared_ptr<TextureData>;
  auto _CreateRenderTarget(std::wstring const& name) -> std::shared_ptr<TextureData>;
};


} // namespace directx

#endif
