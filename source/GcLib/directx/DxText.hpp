#ifndef __DIRECTX_DXTEXT__
#define __DIRECTX_DXTEXT__

#include "DxConstant.hpp"
#include "RenderObject.hpp"
#include "Texture.hpp"

import dnc.engine.text.layout;
namespace directx {

class DxChar;
class DxTextRenderer;
class DxText;

/**********************************************************
//DxFont
**********************************************************/
class DxFont {

public:
	enum {
		BORDER_NONE,
		BORDER_FULL,
		BORDER_SHADOW,
	};

public:
	DxFont();
	virtual ~DxFont();
	void SetLogFont(LOGFONT& font) { info_ = font; }
	LOGFONT GetLogFont() { return info_; }
	void SetTopColor(D3DCOLOR color) { colorTop_ = color; }
	D3DCOLOR GetTopColor() { return colorTop_; }
	void SetBottomColor(D3DCOLOR color) { colorBottom_ = color; }
	D3DCOLOR GetBottomColor() { return colorBottom_; }
	void SetBorderType(int type) { typeBorder_ = type; }
	int GetBorderType() { return typeBorder_; }
	void SetBorderWidth(int width) { widthBorder_ = width; }
	int GetBorderWidth() { return widthBorder_; }
	void SetBorderColor(D3DCOLOR color) { colorBorder_ = color; }
	D3DCOLOR GetBorderColor() { return colorBorder_; }

protected:
	LOGFONT info_; //フォント種別
	D3DCOLOR colorTop_;
	D3DCOLOR colorBottom_;
	int typeBorder_; //縁取り
	int widthBorder_;
	D3DCOLOR colorBorder_; //縁取り色
};

/**********************************************************
//DxChar
//文字1文字のテクスチャ
**********************************************************/
class DxChar {
public:
	DxChar();
	virtual ~DxChar();
  bool Create(int code, gstd::Font& winFont, DxFont& dxFont);

  gstd::ref_count_ptr<Texture> GetTexture(size_t i) { return textures_.at(i); }

  int GetWidth() { return width_; }

  int GetHeight() { return height_; }

  LOGFONT GetInfo() { return font_.GetLogFont(); }

  engine::text::TextQuads quads;

 private:
  std::vector<gstd::ref_count_ptr<Texture>> textures_;
  int code_;
	DxFont font_;

	int width_;
	int height_;
};


class DxTextLine {
 public:
  int count{};
  int GetTextCodeCount(){return count;}
};
class DxTextInfo {
  friend DxTextRenderer;
  engine::text::TextInfo info_;
  std::vector<gstd::ref_count_ptr<DxTextLine>> textLine_;
public:
  int GetTotalWidth(){return info_.width;}
  int GetTotalHeight(){return info_.height;}
  int GetValidStartLine(){return info_.first;}
  int GetValidEndLine(){return info_.last;}
  void SetValidStartLine(int line){info_.first=line;}
  void SetValidEndLine(int line){info_.last=line;}
  bool IsAutoIndent(){return info_.indent;}
  void SetAutoIndent(bool value){info_.indent=value;}
  int GetLineCount(){return static_cast<int>(info_.lines.size());}
  gstd::ref_count_ptr<DxTextLine> GetTextLine(int pos){return textLine_[pos];}
};
class DxTextRenderObject {
private:
	struct ObjectData {
		POINT bias;
		gstd::ref_count_ptr<Sprite2D> sprite;
D3DCOLOR top,bottom;
	};

public:
	DxTextRenderObject();
	virtual ~DxTextRenderObject() {}

	void Render();
void AddRenderObject(gstd::ref_count_ptr<Sprite2D> obj,D3DCOLOR top,D3DCOLOR bottom);
	void AddRenderObject(gstd::ref_count_ptr<DxTextRenderObject> obj, POINT bias);

	POINT GetPosition() { return position_; }
	void SetPosition(POINT pos)
	{
		position_.x = pos.x;
		position_.y = pos.y;
	}
	void SetPosition(int x, int y)
	{
		position_.x = x;
		position_.y = y;
	}
	void SetVertexColor(D3DCOLOR color) { color_ = color; }

	void SetAngle(woo::Vec3& angle) { angle_ = angle; }
	void SetScale(woo::Vec3& scale) { scale_ = scale; }
	void SetTransCenter(woo::Vec2& center) { center_ = center; }
	void SetAutoCenter(bool bAuto) { bAutoCenter_ = bAuto; }
	void SetPermitCamera(bool bPermit) { bPermitCamera_ = bPermit; }

	gstd::ref_count_ptr<Shader> GetShader() { return shader_; }
	void SetShader(gstd::ref_count_ptr<Shader> shader) { shader_ = shader; }

protected:
	POINT position_; //移動先座標
	woo::Vec3 angle_; //回転角度
	woo::Vec3 scale_; //拡大率
	D3DCOLOR color_;
	std::list<ObjectData> listData_;
	woo::Vec2 center_; //座標変換の中心
	bool bAutoCenter_;
	bool bPermitCamera_;
	gstd::ref_count_ptr<Shader> shader_;
};

class DxTextRenderer {
private:
	static DxTextRenderer* thisBase_;

public:
	enum {
		ALIGNMENT_LEFT,
		ALIGNMENT_RIGHT,
		ALIGNMENT_TOP,
		ALIGNMENT_BOTTOM,
		ALIGNMENT_CENTER,
	};

public:
	DxTextRenderer();
	virtual ~DxTextRenderer();
	static DxTextRenderer* GetBase() { return thisBase_; }
	bool Initialize();
	gstd::CriticalSection& GetLock() { return lock_; }

	void ClearCache() { cache_.clear(); }
	void SetFont(const LOGFONT& logFont) { winFont_.CreateFontIndirect(logFont); }
	void SetVertexColor(D3DCOLOR color) { colorVertex_ = color; }
	gstd::ref_count_ptr<DxTextInfo> GetTextInfo(DxText* dxText);

	gstd::ref_count_ptr<DxTextRenderObject> CreateRenderObject(DxText* dxText, gstd::ref_count_ptr<DxTextInfo> textInfo);

	void Render(DxText* dxText);
	void Render(DxText* dxText, gstd::ref_count_ptr<DxTextInfo> textInfo);

	int GetCacheCount() { return static_cast<int>(cache_.size()); }

	bool AddFontFromFile(std::wstring path);

protected:
 engine::text::GlyphCache<gstd::ref_count_ptr<DxChar>> cache_;

 struct FontRelease {
   auto operator()(void* h) const -> void { RemoveFontMemResourceEx(h); }
 };

 std::map<std::wstring, std::unique_ptr<void, FontRelease>> fonts;
 float                                                      raster_scale{};
 std::uint64_t                                              atlas_epoch{};
 directx::GraphicsSession&                                  sync_atlas();
 gstd::Font                                                 winFont_;
 D3DCOLOR                                                   colorVertex_;
 gstd::CriticalSection                                      lock_;

};

/**********************************************************
//DxText
//テキスト描画
**********************************************************/
class DxText {
	friend DxTextRenderer;

public:
	enum {
		ALIGNMENT_LEFT = DxTextRenderer::ALIGNMENT_LEFT,
		ALIGNMENT_RIGHT = DxTextRenderer::ALIGNMENT_RIGHT,
		ALIGNMENT_TOP = DxTextRenderer::ALIGNMENT_TOP,
		ALIGNMENT_BOTTOM = DxTextRenderer::ALIGNMENT_BOTTOM,
		ALIGNMENT_CENTER = DxTextRenderer::ALIGNMENT_CENTER,
	};
public:
	DxText();
	virtual ~DxText();
	void Copy(const DxText& src);
	virtual void Render();
	void Render(gstd::ref_count_ptr<DxTextInfo> textInfo);

	gstd::ref_count_ptr<DxTextInfo> GetTextInfo();
	gstd::ref_count_ptr<DxTextRenderObject> CreateRenderObject();
	gstd::ref_count_ptr<DxTextRenderObject> CreateRenderObject(gstd::ref_count_ptr<DxTextInfo> textInfo);

	DxFont GetFont() { return dxFont_; }
	void SetFont(DxFont font) { dxFont_ = font; }
	void SetFont(LOGFONT logFont) { dxFont_.SetLogFont(logFont); }

	void SetFontType(const wchar_t* type);
	int GetFontSize() { return dxFont_.GetLogFont().lfHeight; }
	void SetFontSize(int size)
	{
		LOGFONT info = dxFont_.GetLogFont();
		info.lfHeight = size;
		SetFont(info);
	}
	void SetFontBold(bool bBold)
	{
		LOGFONT info = dxFont_.GetLogFont();
		info.lfWeight = (bBold == false) * FW_NORMAL + (bBold == TRUE) * FW_BOLD;
		SetFont(info);
	}
	void SetFontItalic(bool bItalic)
	{
		LOGFONT info = dxFont_.GetLogFont();
		info.lfItalic = bItalic;
		SetFont(info);
	}
	void SetFontUnderLine(bool bLine)
	{
		LOGFONT info = dxFont_.GetLogFont();
		info.lfUnderline = bLine;
		SetFont(info);
	}

	void SetFontColorTop(D3DCOLOR color) { dxFont_.SetTopColor(color); }
	void SetFontColorBottom(D3DCOLOR color) { dxFont_.SetBottomColor(color); }
	void SetFontBorderWidth(int width) { dxFont_.SetBorderWidth(width); }
	void SetFontBorderType(int type) { dxFont_.SetBorderType(type); }
	void SetFontBorderColor(D3DCOLOR color) { dxFont_.SetBorderColor(color); }

	POINT GetPosition() { return pos_; }
	void SetPosition(int x, int y)
	{
		pos_.x = x;
		pos_.y = y;
	}
	void SetPosition(POINT pos) { pos_ = pos; }
	int GetMaxWidth() { return widthMax_; }
	void SetMaxWidth(int width) { widthMax_ = width; }
	int GetMaxHeight() { return heightMax_; }
	void SetMaxHeight(int height) { heightMax_ = height; }
	int GetSidePitch() { return sidePitch_; }
	void SetSidePitch(int pitch) { sidePitch_ = pitch; }
	int GetLinePitch() { return linePitch_; }
	void SetLinePitch(int pitch) { linePitch_ = pitch; }
	RECT GetMargin() { return margin_; }
	void SetMargin(RECT margin) { margin_ = margin; }
	int GetHorizontalAlignment() { return alignmentHorizontal_; }
	void SetHorizontalAlignment(int value) { alignmentHorizontal_ = value; }
	int GetVerticalAlignment() { return alignmentVertical_; }
	void SetVerticalAlignment(int value) { alignmentVertical_ = value; }

	D3DCOLOR GetVertexColor() { return colorVertex_; }
	void SetVertexColor(D3DCOLOR color) { colorVertex_ = color; }
	bool IsPermitCamera() { return bPermitCamera_; }
	void SetPermitCamera(bool bPermit) { bPermitCamera_ = bPermit; }
	bool IsSyntacticAnalysis() { return bSyntacticAnalysis_; }
	void SetSyntacticAnalysis(bool bEnable) { bSyntacticAnalysis_ = bEnable; }

	std::wstring& GetText() { return text_; }
	void SetText(std::wstring text) { text_ = text; }

	gstd::ref_count_ptr<Shader> GetShader() { return shader_; }
	void SetShader(gstd::ref_count_ptr<Shader> shader) { shader_ = shader; }

protected:
	DxFont dxFont_;
	POINT pos_;
	int widthMax_;
	int heightMax_;
	int sidePitch_;
	int linePitch_;
	RECT margin_;
	int alignmentHorizontal_;
	int alignmentVertical_;
	D3DCOLOR colorVertex_;
	bool bPermitCamera_;
	bool bSyntacticAnalysis_;

	gstd::ref_count_ptr<Shader> shader_;
	std::wstring text_;
};

/**********************************************************
//DxTextStepper
**********************************************************/
class DxTextStepper {
public:
	DxTextStepper();
	virtual ~DxTextStepper();
	void Clear();

	std::wstring GetText() { return text_; }
	void Next();
	void NextSkip();
	bool HasNext();
	void SetSource(std::wstring text);

protected:
	int posNext_;
	std::wstring text_;
	std::wstring source_;
	int framePerSec_;
	int countNextPerFrame_;
	double countFrame_;
	void _Next();
};

} // namespace directx

#endif
