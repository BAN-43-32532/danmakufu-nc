#ifndef __DIRECTX_TEXTURE__
#define __DIRECTX_TEXTURE__

#include <atomic>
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
	std::wstring GetName() { return name_; }
	ImageSize GetImageInfo() { return infoImage_; }

protected:
	int type_;
	TextureManager* manager_;
  auto                      load_image(std::wstring const& path, std::vector<std::byte> bytes) -> void;
  std::shared_ptr<GpuImage> image = std::make_shared<GpuImage>();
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
	bool IsLoad() { return data_ != NULL && data_->bLoad_; }

protected:
	gstd::ref_count_ptr<TextureData> data_;
	TextureData* _GetTextureData() { return data_.GetPointer(); }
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
	gstd::CriticalSection& GetLock() { return lock_; }

	virtual void Clear();
	virtual void Add(std::wstring name, gstd::ref_count_ptr<Texture> texture); //テクスチャの参照を保持します
	virtual void Release(std::wstring name); //保持している参照を解放します
	virtual bool IsDataExists(std::wstring name);

	virtual void ReleaseDirectGraphics() { ReleaseDxResource(); }
	virtual void RestoreDirectGraphics() { RestoreDxResource(); }
	void ReleaseDxResource();
	void RestoreDxResource();

	gstd::ref_count_ptr<TextureData> GetTextureData(std::wstring name);
	gstd::ref_count_ptr<Texture> FromCanonical(std::wstring const& path);
    gstd::ref_count_ptr<Texture> CreateFromFile(std::wstring path); //テクスチャを読み込みます。TextureDataは保持しますが、Textureは保持しません。
	gstd::ref_count_ptr<Texture> CreateRenderTarget(std::wstring name);
	gstd::ref_count_ptr<Texture> GetTexture(std::wstring name); //作成済みのテクスチャを取得します
	gstd::ref_count_ptr<Texture> CreateFromFileInLoadThread(std::wstring path, bool bLoadImageInfo = false);
	virtual void CallFromLoadThread(gstd::ref_count_ptr<gstd::FileManager::LoadThreadEvent> event);


protected:
	gstd::CriticalSection lock_;
	std::map<std::wstring, gstd::ref_count_ptr<Texture>> mapTexture_;
	std::map<std::wstring, gstd::ref_count_ptr<TextureData>> mapTextureData_;

	void _ReleaseTextureData(std::wstring name);
	bool _CreateFromFile(std::wstring path);
	bool _CreateRenderTarget(std::wstring name);
};


} // namespace directx

#endif
