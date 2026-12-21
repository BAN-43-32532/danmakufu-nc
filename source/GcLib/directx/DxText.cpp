#include "DxText.hpp"
import std;
import dnc.engine.unicode;
#include "DirectGraphics.hpp"
#include "DxUtility.hpp"
#include "RenderObject.hpp"

using namespace gstd;
using namespace directx;

/**********************************************************
//DxFont
**********************************************************/
DxFont::DxFont()
{
	ZeroMemory(&info_, sizeof(LOGFONT));
	colorTop_ = D3DCOLOR_ARGB(255, 128, 128, 255);
	colorBottom_ = D3DCOLOR_ARGB(255, 32, 32, 255);
	typeBorder_ = BORDER_NONE;
	widthBorder_ = 2;
	colorBorder_ = D3DCOLOR_ARGB(128, 255, 255, 255);
}
DxFont::~DxFont()
{
}

/**********************************************************
//DxChar
**********************************************************/
DxChar::DxChar()
{
}
DxChar::~DxChar()
{
}

namespace {
namespace layout=engine::text;
auto style_of(DxFont font)->layout::FontStyle {
  auto f=font.GetLogFont();
  auto end=std::ranges::find(f.lfFaceName,L'\0');
  return {std::wstring(f.lfFaceName, end),f.lfHeight,f.lfWidth,f.lfEscapement,f.lfOrientation,f.lfWeight,
    f.lfItalic,f.lfUnderline,f.lfStrikeOut,f.lfCharSet,f.lfOutPrecision,f.lfClipPrecision,f.lfQuality,f.lfPitchAndFamily,
    font.GetTopColor(),font.GetBottomColor(),font.GetBorderColor(),static_cast<layout::Border>(font.GetBorderType()),font.GetBorderWidth()};
}
auto options_of(DxText& text)->layout::LayoutOptions {
  auto m=text.GetMargin();
  return {style_of(text.GetFont()),text.GetMaxWidth(),text.GetMaxHeight(),m.left,m.top,text.GetSidePitch(),text.GetLinePitch(),
    static_cast<layout::Align>(text.GetHorizontalAlignment()),static_cast<layout::Align>(text.GetVerticalAlignment()),text.IsSyntacticAnalysis()};
}
}
bool DxChar::Create(int code, Font& winFont, DxFont& dxFont) {
  code_ = code;
  font_ = dxFont;

  int      widthBorder = font_.GetBorderType() != DxFont::BORDER_NONE ? font_.GetBorderWidth() : 0;

  HDC   hDC     = ::GetDC(NULL);
  HFONT oldFont = (HFONT) SelectObject(hDC, winFont.GetHandle());

  // フォントビットマップ取得
  TEXTMETRIC   tm{};
  bool         have_metrics = GetTextMetricsW(hDC, &tm);
  GLYPHMETRICS gm{};
  MAT2         mat{
    {0, 1},
    {0, 0},
    {0, 0},
    {0, 1}
  };
  auto size = code > 0xffff ? GDI_ERROR : GetGlyphOutlineW(hDC, code, GGO_METRICS, &gm, 0, nullptr, &mat);
  if (size == GDI_ERROR) size = GetGlyphOutlineW(hDC, 0, GGO_METRICS | GGO_GLYPH_INDEX, &gm, 0, nullptr, &mat);
  SelectObject(hDC, oldFont);
  ReleaseDC(nullptr, hDC);
  if (!have_metrics || size == GDI_ERROR) return false;
  auto&                   session = DirectGraphics::GetBase()->session;
  auto result=layout::rasterize(session.atlas,{static_cast<char32_t>(code),style_of(font_)},
    {layout::clamp_pixel(int64_t(tm.tmHeight)-tm.tmInternalLeading),session.raster_scale()});
  if(!result){RuntimeFailure::report(StringUtility::Format(L"DirectWrite glyph layout failed U+%04X",code));return false;}
  quads = std::move(*result);
  textures_.clear();
  for (auto const& page: quads.pages) {
    if (!textures_.empty() && page == quads.pages[textures_.size() - 1]) {
      auto previous = textures_.back();
      textures_.push_back(previous);
    } else {
      ref_count_ptr<Texture> texture = new Texture();
      texture->use_atlas(page);
      textures_.push_back(texture);
    }
  }

  auto width=std::ceil(static_cast<double>(quads.width));
  if(!std::isfinite(width)||width<0||width>INT_MAX)return false;
  width_=layout::clamp_pixel((code>0xffff?static_cast<int>(width):gm.gmCellIncX)+2LL*widthBorder);
  height_=layout::clamp_pixel(tm.tmHeight+2LL*widthBorder);
  return true;
}
//DxTextRenderObject
DxTextRenderObject::DxTextRenderObject()
{
	position_.x = 0;
	position_.y = 0;

	angle_ = woo::Vec3(0.0f, 0.0f, 0.0f);
	scale_ = woo::Vec3(1.0f, 1.0f, 1.0f);
	color_ = D3DCOLOR_ARGB(255, 255, 255, 255);
	center_ = woo::Vec2(0.0f, 0.0f);
	bAutoCenter_ = true;
	bPermitCamera_ = true;
}
void DxTextRenderObject::Render()
{
	POINT pos = position_;

	bool bAngle = angle_.x != 0.0f || angle_.y != 0.0f || angle_.z != 0.0f;
	bool bScale = scale_.x != 1.0f || scale_.y != 1.0f || scale_.z != 1.0f;
	bool bMatrix = bAngle || bScale;
	woo::Mat4 mat;
	woo::identity(&mat);
	if (bScale) {
		woo::Mat4 matScale;
		woo::scale(&matScale, scale_.x, scale_.y, scale_.z);
		mat = mat * matScale;
	}
	if (bAngle) {
    woo::Mat4 matRot;
    woo::rotate(
      &matRot, woo::degrees_to_radians(angle_.y), woo::degrees_to_radians(angle_.x), woo::degrees_to_radians(angle_.z)
    );
    mat = mat * matRot;
	}

	woo::Vec2 center = center_;
	if (bMatrix && bAutoCenter_) {
		RECT rect;
		ZeroMemory(&rect, sizeof(RECT));
		std::list<ObjectData>::iterator itr = listData_.begin();
		for (; itr != listData_.end(); itr++) {
			ObjectData obj = *itr;
			gstd::ref_count_ptr<Sprite2D> sprite = obj.sprite;
			RECT_D rcDest = sprite->GetDestinationRect();
			rect.left = min(rect.left, rcDest.left);
			rect.top = min(rect.top, rcDest.top);
			rect.right = max(rect.right, rcDest.right);
			rect.bottom = max(rect.bottom, rcDest.bottom);
		}
		center.x = (rect.right + rect.left) / 2;
		center.y = (rect.bottom + rect.top) / 2;
	}

	std::list<ObjectData>::iterator itr = listData_.begin();
	for (; itr != listData_.end(); itr++) {
		ObjectData obj = *itr;
		POINT bias = obj.bias;
		gstd::ref_count_ptr<Sprite2D> sprite = obj.sprite;
    auto                          tint   = [&](D3DCOLOR base) {
      unsigned color = 0;
      for (int shift = 0; shift < 32; shift += 8)
        color |= (((base >> shift) & 255) * ((color_ >> shift) & 255) / 255) << shift;
      return color;
    };
    for (int i = 0; i < 4; ++i) sprite->SetVertexColor(i, tint(i < 2 ? obj.top : obj.bottom));
    RECT_D rcDestCopy = sprite->GetDestinationRect();

		//座標変換
		if (bMatrix) {
			int countVertex = sprite->GetVertexCount();
			for (int iVert = 0; iVert < countVertex; iVert++) {
				VERTEX_TLX* vert = sprite->GetVertex(iVert);
                // VERTEX_TLX carries a Vec4. Accessing it through a Vec3*
                // violates strict aliasing and loses scale/rotation under LTO.
                auto& point = vert->position;
                woo::Vec3 local{point.x - center.x, point.y - center.y, point.z};
                woo::coord(&local, &local, &mat);
                point.x = local.x + (center.x + pos.x + bias.x);
                point.y = local.y + (center.y + pos.y + bias.y);
                point.z = local.z;
			}
		} else {
			RECT_D tRect = sprite->GetDestinationRect();
			tRect.left += pos.x + bias.x;
			tRect.right += pos.x + bias.x;
			tRect.top += pos.y + bias.y;
			tRect.bottom += pos.y + bias.y;
			sprite->SetDestinationRect(tRect);
		}

		sprite->SetPermitCamera(bPermitCamera_);
		sprite->SetShader(shader_);
		sprite->Render();
		sprite->SetDestinationRect(rcDestCopy);
	}
}
void DxTextRenderObject::AddRenderObject(gstd::ref_count_ptr<Sprite2D> obj,D3DCOLOR top,D3DCOLOR bottom)
{
	ObjectData data;
	ZeroMemory(&data.bias, sizeof(POINT));
data.sprite=obj;data.top=top;data.bottom=bottom;
	listData_.push_back(data);
}
void DxTextRenderObject::AddRenderObject(gstd::ref_count_ptr<DxTextRenderObject> obj, POINT bias)
{
	std::list<ObjectData>::iterator itr = obj->listData_.begin();
	for (; itr != obj->listData_.end(); itr++) {
		(*itr).bias = bias;
		listData_.push_back(*itr);
	}
}

//DxTextRenderer
DxTextRenderer* DxTextRenderer::thisBase_ = NULL;
DxTextRenderer::DxTextRenderer()
{
	colorVertex_ = D3DCOLOR_ARGB(255, 255, 255, 255);
}
DxTextRenderer::~DxTextRenderer()
{
	if (thisBase_ == this) thisBase_ = nullptr;
}
bool DxTextRenderer::Initialize()
{
	if (thisBase_ != NULL)
		return false;

	winFont_.CreateFont(Font::GOTHIC, 20, true);

	thisBase_ = this;
	return true;
}
ref_count_ptr<DxTextInfo> DxTextRenderer::GetTextInfo(DxText* text){
  ref_count_ptr<DxTextInfo> result=new DxTextInfo();
  if(!text)return result;
  auto font=text->GetFont().GetLogFont();
  SetFont(font);
  auto dc=::GetDC(nullptr);
  if(!dc)return result;
  auto old=SelectObject(dc,winFont_.GetHandle());
  ref_count_ptr<Font> temp;
  int selected=font.lfHeight;
  auto measure=[&](std::wstring_view run,int size){
    if(size!=selected){
      SelectObject(dc,winFont_.GetHandle());
      temp=NULL;
      if(size!=font.lfHeight){
        auto f=font;f.lfHeight=size;
        temp=new Font();
        temp->CreateFontIndirect(f);
        SelectObject(dc,temp->GetHandle());
      }
      selected=size;
    }
    SIZE extent{};
    if(!run.empty()&&run.size()<=INT_MAX&&!GetTextExtentPoint32W(dc,run.data(),static_cast<int>(run.size()),&extent))return layout::Extent{};
    return layout::Extent{extent.cx,extent.cy};
  };
  result->info_=layout::layout_text(text->GetText(),options_of(*text),measure,[](std::wstring_view s){
    if(s.empty()||s.size()>INT_MAX/2)return 0;
    std::wstring copy(s);
    return StringUtility::CountAsciiSizeCharacter(copy);
  });
  SelectObject(dc,old);
  ReleaseDC(nullptr,dc);
  for(auto const& line:result->info_.lines){
    auto& view=result->textLine_.emplace_back(new DxTextLine());
    view->count=static_cast<int>(std::min(line.codes.size(),size_t(INT_MAX)));
  }
  if(!result->info_.diagnostic.empty())RuntimeFailure::report(result->info_.diagnostic);
  return result;
}
directx::GraphicsSession& DxTextRenderer::sync_atlas() {
  auto& session = DirectGraphics::GetBase()->session;
  auto  scale   = session.raster_scale();
  if (raster_scale != scale) {
    if (raster_scale != 0) session.atlas.reset();
    raster_scale = scale;
  }
  if (atlas_epoch != session.atlas.epoch()) {
    cache_.clear();
    atlas_epoch = session.atlas.epoch();
  }
  return session;
}

gstd::ref_count_ptr<DxTextRenderObject> DxTextRenderer::CreateRenderObject(DxText* dxText, ref_count_ptr<DxTextInfo> textInfo)
{
	{
		Lock lock(lock_);
		gstd::ref_count_ptr<DxTextRenderObject> objRender;
		for (int attempt = 0; attempt < 2; ++attempt) {
			auto& session = sync_atlas();
			auto const start_epoch = session.atlas.epoch();
			auto const start_page  = session.atlas.page();
			objRender = new DxTextRenderObject();
			objRender->SetPosition(dxText->GetPosition());
			objRender->SetVertexColor(dxText->GetVertexColor());
			objRender->SetPermitCamera(dxText->IsPermitCamera());
			objRender->SetShader(dxText->GetShader());

			DxFont dxFont = dxText->GetFont();
    auto options=options_of(*dxText);
    auto selected=dxFont.GetLogFont();
    SetFont(selected);
    auto style=options.font;
    using layout::place_text;
    place_text(textInfo->info_,options,[&](layout::Placement glyph)->std::optional<int>{
      if(!glyph.ruby.empty()){
        DxText ruby;
        ruby.SetText(std::wstring(glyph.ruby));
        ruby.SetFont(dxText->GetFont());
        ruby.SetPosition(dxText->GetPosition());
        ruby.SetMaxWidth(options.width);
        ruby.SetSidePitch(glyph.pitch);
        ruby.SetLinePitch(glyph.leading);
        ruby.SetFontBold(true);
        ruby.SetFontItalic(false);
        ruby.SetFontUnderLine(false);
        ruby.SetFontSize(glyph.size);
        ruby.SetFontBorderWidth(options.font.thickness/2);
        RECT margin{glyph.x,glyph.y,0,0};
        ruby.SetMargin(margin);
        objRender->AddRenderObject(ruby.CreateRenderObject(),POINT{});
        SetFont(selected);
        return 0;
      }
      if(selected.lfHeight!=glyph.size){
        selected.lfHeight=glyph.size;
        style.height=glyph.size;
        dxFont.SetLogFont(selected);
        SetFont(selected);
      }
      layout::GlyphCacheKey key{glyph.code,style};
      sync_atlas();
      auto dxChar=cache_.find(key);
      if(dxChar==NULL){
        dxChar=new DxChar();
        if(!dxChar->Create(static_cast<int>(glyph.code),winFont_,dxFont))return 0;
        sync_atlas();
        cache_.add(std::move(key),dxChar);
      }
      int xRender=glyph.x;
    int const border = dxFont.GetBorderType() != DxFont::BORDER_NONE ? dxFont.GetBorderWidth() : 0;
    size_t    index  = 0;
    for (auto const& q: dxChar->quads.instances) {
      ref_count_ptr<Sprite2D> spriteText = new Sprite2D();
      auto                    texture    = dxChar->GetTexture(index++);
      spriteText->SetTexture(texture);
      auto   side = session.atlas.side();
      double x = layout::clamp_pixel(int64_t(xRender)+border) + q.x, y = layout::clamp_pixel(int64_t(glyph.y)+border) + q.y;
      RECT_D rcDest{x, y, x + q.w, y + q.h};
      RECT_D rcSrc{q.u0 * side, q.v0 * side, q.u1 * side, q.v1 * side};
      spriteText->SetVertex(rcSrc, rcDest, colorVertex_);
      objRender->AddRenderObject(
        spriteText, q.color, q.mode == gfx::sprite_mode::gradient_glyph ? q.bottom_color : q.color
      );
    }
      return layout::clamp_pixel(int64_t(dxChar->GetWidth())-style.thickness+options.spacing);
    });
			if (session.atlas.epoch() == start_epoch && session.atlas.page() == start_page)
				break;
		}
		return objRender;
	}
}

void DxTextRenderer::Render(DxText* dxText)
{
	{
		Lock lock(lock_);
		ref_count_ptr<DxTextInfo> textInfo = GetTextInfo(dxText);
		Render(dxText, textInfo);
	}
}
void DxTextRenderer::Render(DxText* dxText, gstd::ref_count_ptr<DxTextInfo> textInfo)
{
	{
		Lock lock(lock_);
		ref_count_ptr<DxTextRenderObject> objRender = CreateRenderObject(dxText, textInfo);
		objRender->Render();
	}
}

bool DxTextRenderer::AddFontFromFile(std::wstring path) {
  if (path.empty()) return false;
  Lock guard(lock_);
  path = PathProperty::GetUnique(path);
  auto fail = [](std::wstring message) { Logger::WriteWarn(message); return false; };
  if (fonts.contains(path)) return true;
  ref_count_ptr<FileReader> reader = FileManager::GetBase()->GetFileReader(path);
  if (reader == NULL)
    return fail(StringUtility::Format(L"AddFontFromFile: Cannot open file \"%s\"", PathProperty::ReduceModuleDirectory(path).c_str()));
  if (!reader->Open())
    return fail(StringUtility::Format(L"AddFontFromFile: Cannot open file \"%s\"", PathProperty::ReduceModuleDirectory(path).c_str()));

  int        size = reader->GetFileSize();
  if (size <= 0 || size > 128 * 1024 * 1024) return fail(L"Invalid font size");
  auto buf = std::make_unique_for_overwrite<char[]>(size);
  if (reader->Read(buf.get(), size) != DWORD(size))
    return fail((L"Font read failed " + path));

  DWORD                              count = 0;
  std::unique_ptr<void, FontRelease> handle(AddFontMemResourceEx(buf.get(), size, nullptr, &count));
  auto&                              session = DirectGraphics::GetBase()->session;
  if (!handle || !session.atlas.install_font(std::as_bytes(std::span(buf.get(), size))))
    return fail((L"Cannot register font " + path));
  fonts.emplace(path, std::move(handle));
  ++session.fonts;
  cache_.clear();
  Logger::WriteTop(L"AddFontFromFile: Font loaded. [" + PathProperty::ReduceModuleDirectory(path) + L"]");
  return true;
}

/**********************************************************
//DxText
//テキスト描画
**********************************************************/
DxText::DxText()
{
	dxFont_.SetTopColor(D3DCOLOR_ARGB(255, 255, 255, 255));
	dxFont_.SetBottomColor(D3DCOLOR_ARGB(255, 255, 255, 255));
	dxFont_.SetBorderType(DxFont::BORDER_NONE);
	dxFont_.SetBorderWidth(0);
	dxFont_.SetBorderColor(D3DCOLOR_ARGB(255, 255, 255, 255));

	LOGFONT logFont;
	ZeroMemory(&logFont, sizeof(LOGFONT));
	logFont.lfEscapement = 0;
	logFont.lfWidth = 0;
	logFont.lfCharSet = ANSI_CHARSET;
	SetFont(logFont);
	SetFontSize(20);
	SetFontType(Font::GOTHIC);
	SetFontBold(false);
	SetFontItalic(false);
	SetFontUnderLine(false);

	pos_.x = 0;
	pos_.y = 0;
	widthMax_ = INT_MAX;
	heightMax_ = INT_MAX;
	sidePitch_ = 0;
	linePitch_ = 4;
	alignmentHorizontal_ = ALIGNMENT_LEFT;
	alignmentVertical_ = ALIGNMENT_TOP;
	ZeroMemory(&margin_, sizeof(RECT));

	colorVertex_ = D3DCOLOR_ARGB(255, 255, 255, 255);
	bPermitCamera_ = true;
	bSyntacticAnalysis_ = true;
}
DxText::~DxText()
{
}
void DxText::Copy(const DxText& src)
{
	dxFont_ = src.dxFont_;
	pos_ = src.pos_;
	widthMax_ = src.widthMax_;
	heightMax_ = src.heightMax_;
	sidePitch_ = src.sidePitch_;
	linePitch_ = src.linePitch_;
	margin_ = src.margin_;
	alignmentHorizontal_ = src.alignmentHorizontal_;
	alignmentVertical_ = src.alignmentVertical_;
	colorVertex_ = src.colorVertex_;
	text_ = src.text_;
}
void DxText::SetFontType(const wchar_t* type)
{
	LOGFONT info = dxFont_.GetLogFont();
	if(!type)return;
    lstrcpynW(info.lfFaceName,type,LF_FACESIZE);
	info.lfCharSet = DEFAULT_CHARSET;

	for (int i = 0; info.lfFaceName[i]; i++) {
		if (!(IsCharAlphaNumeric(type[i]) || type[i] == L' ' || type[i] == L'-')) {
			info.lfCharSet = SHIFTJIS_CHARSET;
			break;
		}
	}
	SetFont(info);
}
void DxText::Render()
{
	DxTextRenderer* renderer = DxTextRenderer::GetBase();
	{
		Lock lock(renderer->GetLock());
		renderer->SetVertexColor(colorVertex_);
		renderer->Render(this);
	}
}
void DxText::Render(gstd::ref_count_ptr<DxTextInfo> textInfo)
{
	DxTextRenderer* renderer = DxTextRenderer::GetBase();
	{
		Lock lock(renderer->GetLock());
		renderer->SetVertexColor(colorVertex_);
		renderer->Render(this, textInfo);
	}
}
gstd::ref_count_ptr<DxTextInfo> DxText::GetTextInfo()
{
	DxTextRenderer* renderer = DxTextRenderer::GetBase();
	{
		Lock lock(renderer->GetLock());
		renderer->SetVertexColor(colorVertex_);
		return renderer->GetTextInfo(this);
	}
}
gstd::ref_count_ptr<DxTextRenderObject> DxText::CreateRenderObject()
{
	DxTextRenderer* renderer = DxTextRenderer::GetBase();
	{
		Lock lock(renderer->GetLock());
		renderer->SetVertexColor(colorVertex_);
		gstd::ref_count_ptr<DxTextInfo> textInfo = renderer->GetTextInfo(this);
		gstd::ref_count_ptr<DxTextRenderObject> res = renderer->CreateRenderObject(this, textInfo);
		return res;
	}
}
gstd::ref_count_ptr<DxTextRenderObject> DxText::CreateRenderObject(gstd::ref_count_ptr<DxTextInfo> textInfo)
{
	DxTextRenderer* renderer = DxTextRenderer::GetBase();
	{
		Lock lock(renderer->GetLock());
		renderer->SetVertexColor(colorVertex_);
		gstd::ref_count_ptr<DxTextRenderObject> res = renderer->CreateRenderObject(this, textInfo);
		return res;
	}
}

/**********************************************************
//DxTextStepper
**********************************************************/
DxTextStepper::DxTextStepper()
{
	posNext_ = 0;
	framePerSec_ = 60;
	countNextPerFrame_ = 60;
	countFrame_ = 0;
	Clear();
}
DxTextStepper::~DxTextStepper()
{
}
void DxTextStepper::Clear()
{
	posNext_ = 0;
	text_ = L"";
	source_ = L"";
}
void DxTextStepper::_Next()
{
	if (!HasNext())
		return;

	if (source_[posNext_] == L'[') {
		text_ += source_[posNext_];
		posNext_++;
		while (HasNext()) {
			auto unit = source_[posNext_++];
			text_ += unit;
			if (unit == L']') break;
		}
	} else {
		auto remaining = std::wstring_view(source_).substr(posNext_);
		engine::text::append_point(text_, engine::text::take_point(remaining));
		posNext_ = static_cast<int>(source_.size() - remaining.size());
	}
}
void DxTextStepper::Next()
{
	if(framePerSec_<=0)return;
    double ratioFrame = (double)countNextPerFrame_ / (double)framePerSec_;
	
	countFrame_ += ratioFrame;
	while (true) {
		if (countFrame_ < 1.0)
			break;
		countFrame_ -= 1.0;
		_Next();
	}
}
void DxTextStepper::NextSkip()
{
	while (HasNext())
		_Next();
}
bool DxTextStepper::HasNext()
{
	return posNext_ < source_.size();
}
void DxTextStepper::SetSource(std::wstring text)
{
	posNext_ = 0;
	source_ = text;
	// text_ = "";
}
