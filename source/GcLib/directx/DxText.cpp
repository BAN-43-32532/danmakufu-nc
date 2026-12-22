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
void DxTextRenderObject::Render(){
  auto* graph=DirectGraphics::GetBase();
  if(!graph)return;
  auto camera=graph->GetCamera2D();
  auto view=camera->GetMatrix();
  batch_.draw({graph->session,bPermitCamera_&&camera->IsEnable()?&view:nullptr},
    {position_.x,position_.y,angle_,scale_,center_,color_,bAutoCenter_},
    [&](engine::session::VertexStream v,TextureData const* texture){
      if(shader_!=NULL)shader_->Begin();
      graph->session.draw_data(int(v.primitive),v.count,v.vertices,v.indices,texture,v.format,v.sprite);
      if(shader_!=NULL)shader_->End();
    });
}

DxTextRenderer* DxTextRenderer::thisBase_ = nullptr;
DxTextRenderer::DxTextRenderer()=default;
DxTextRenderer::~DxTextRenderer()
{
	if (thisBase_ == this) thisBase_ = nullptr;
}
bool DxTextRenderer::Initialize()
{
	if (thisBase_ != NULL)
		return false;



	thisBase_ = this;
	return true;
}
ref_count_ptr<DxTextInfo> DxTextRenderer::GetTextInfo(DxText* text){
  ref_count_ptr<DxTextInfo> result=new DxTextInfo();
  if(!text)return result;
  auto font=text->GetFont().GetLogFont();
  Font winFont_;
  winFont_.CreateFontIndirect(font);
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
gstd::ref_count_ptr<DxTextRenderObject> DxTextRenderer::CreateRenderObject(DxText* dxText, ref_count_ptr<DxTextInfo> textInfo){
  ref_count_ptr<DxTextRenderObject> objRender=new DxTextRenderObject();
  auto* graph=DirectGraphics::GetBase();
  if(!dxText||textInfo==NULL||!graph)return objRender;
  objRender->SetPosition(dxText->GetPosition());
  objRender->SetVertexColor(dxText->GetVertexColor());
  objRender->SetPermitCamera(dxText->IsPermitCamera());
  objRender->SetShader(dxText->GetShader());
  auto options=options_of(*dxText);
  auto selected=dxText->GetFont().GetLogFont();
  Font font;
  font.CreateFontIndirect(selected);
  auto measure=[&](layout::GlyphCacheKey const& key)->std::optional<engine::runtime::GlyphMetrics>{
    if(selected.lfHeight!=key.font.height){
       selected.lfHeight=key.font.height;
       font.CreateFontIndirect(selected);
    }
    auto dc=::GetDC(nullptr);
    if(!dc)return {};
    auto old=SelectObject(dc,font.GetHandle());
    TEXTMETRIC tm{};
    GLYPHMETRICS gm{};
    MAT2 mat{{0,1},{0,0},{0,0},{0,1}};
    auto valid=GetTextMetricsW(dc,&tm);
    auto size=key.code>0xffff?GDI_ERROR:GetGlyphOutlineW(dc,key.code,GGO_METRICS,&gm,0,nullptr,&mat);
    if(size==GDI_ERROR)size=GetGlyphOutlineW(dc,0,GGO_METRICS|GGO_GLYPH_INDEX,&gm,0,nullptr,&mat);
    SelectObject(dc,old);
    ReleaseDC(nullptr,dc);
    if(!valid||size==GDI_ERROR)return {};
    return engine::runtime::GlyphMetrics{layout::clamp_pixel(int64_t(tm.tmHeight)-tm.tmInternalLeading),gm.gmCellIncX};
  };
  auto annotate=[&](layout::Placement glyph,engine::runtime::TextBatch& batch){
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
        auto item=ruby.CreateRenderObject();
        if(item!=NULL)batch.sprites.append_range(std::move(item->batch_.sprites)|std::views::as_rvalue);
  };
  Lock lock(lock_);
  objRender->batch_=cache_.build(graph->session,textInfo->info_,options,measure,annotate);
  return objRender;
}

void DxTextRenderer::Render(DxText* text){Render(text,GetTextInfo(text));}
void DxTextRenderer::Render(DxText* text, ref_count_ptr<DxTextInfo> info){CreateRenderObject(text,info)->Render();}

bool DxTextRenderer::AddFontFromFile(std::wstring path) {
  if (path.empty()) return false;
  path = PathProperty::GetUnique(path);
  auto fail = [](std::wstring message) { Logger::WriteWarn(message); return false; };
  {Lock guard(lock_); if (fonts.contains(path)) return true;}
  ref_count_ptr<FileReader> reader = FileManager::GetBase()->GetFileReader(path);
  if (reader == NULL)
    return fail(StringUtility::Format(L"AddFontFromFile: Cannot open file \"%s\"", PathProperty::ReduceModuleDirectory(path).c_str()));
  if (!reader->Open())
    return fail(StringUtility::Format(L"AddFontFromFile: Cannot open file \"%s\"", PathProperty::ReduceModuleDirectory(path).c_str()));

  int        size = reader->GetFileSize();
  if (size <= 0 || size > 128 * 1024 * 1024) return fail(L"Invalid font size");
  auto buf = std::make_unique_for_overwrite<char[]>(size);
  if (reader->Read(buf.get(), size) != DWORD(size))
    return fail((L"Font read failed " + PathProperty::ReduceModuleDirectory(path)));

  DWORD                              count = 0;
  std::unique_ptr<void, FontRelease> handle(AddFontMemResourceEx(buf.get(), size, nullptr, &count));
  auto&                              session = DirectGraphics::GetBase()->session;
  {Lock guard(lock_);
  if(fonts.contains(path))return true;
  if (!handle || !session.atlas.install_font(std::as_bytes(std::span(buf.get(), size))))
    return fail((L"Cannot register font " + PathProperty::ReduceModuleDirectory(path)));
  fonts.emplace(path, std::move(handle));
  ++session.fonts;
  cache_.clear();}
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
void DxText::Render(){DxTextRenderer::GetBase()->Render(this);}
void DxText::Render(ref_count_ptr<DxTextInfo> info){DxTextRenderer::GetBase()->Render(this,info);}
ref_count_ptr<DxTextInfo> DxText::GetTextInfo(){return DxTextRenderer::GetBase()->GetTextInfo(this);}
ref_count_ptr<DxTextRenderObject> DxText::CreateRenderObject(){return CreateRenderObject(GetTextInfo());}
ref_count_ptr<DxTextRenderObject> DxText::CreateRenderObject(ref_count_ptr<DxTextInfo> info){
  return DxTextRenderer::GetBase()->CreateRenderObject(this,info);
}
