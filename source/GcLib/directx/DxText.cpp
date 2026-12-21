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
auto utf8(std::wstring_view input) -> std::string {
  int         n = WideCharToMultiByte(CP_UTF8, 0, input.data(), input.size(), nullptr, 0, nullptr, nullptr);
  std::string result(n, '\0');
  WideCharToMultiByte(CP_UTF8, 0, input.data(), input.size(), result.data(), n, nullptr, nullptr);
  return result;
}
}  // namespace

bool DxChar::Create(int code, Font& winFont, DxFont& dxFont) {
  code_ = code;
  font_ = dxFont;

  int      typeBorder  = font_.GetBorderType();
  D3DCOLOR colorTop    = font_.GetTopColor();
  D3DCOLOR colorBottom = font_.GetBottomColor();
  D3DCOLOR colorBorder = font_.GetBorderColor();
  int      widthBorder = typeBorder != DxFont::BORDER_NONE ? font_.GetBorderWidth() : 0;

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
  auto                    lf      = font_.GetLogFont();
  engine::text::TextStyle style;
  style.family        = utf8(lf.lfFaceName);
  style.bold          = lf.lfWeight >= FW_BOLD;
  style.italic        = lf.lfItalic;
  style.font_size_px  = std::max(1L, tm.tmHeight - tm.tmInternalLeading);
  style.raster_scale  = session.raster_scale();
  style.top_color     = woo::m::Color::from_argb_u32(colorTop);
  style.bottom_color  = woo::m::Color::from_argb_u32(colorBottom);
  style.outline_color = style.shadow_color = woo::m::Color::from_argb_u32(colorBorder);
  if (typeBorder == DxFont::BORDER_FULL) style.outline_width_px = widthBorder;
  if (typeBorder == DxFont::BORDER_SHADOW) style.shadow_offset_x = style.shadow_offset_y = widthBorder;
  std::wstring glyph;
  engine::text::append_point(glyph, static_cast<char32_t>(code));
  auto const start_epoch = session.atlas.epoch();
  auto const start_page  = session.atlas.page();
  auto       result      = session.atlas.layout(utf8(glyph), style);
  if (!result) { gstd::RuntimeFailure::report(StringUtility::Format(L"DirectWrite glyph layout failed U+%04X", code)); return {}; }
  if (session.atlas.epoch() != start_epoch || session.atlas.page() != start_page) {
    result = session.atlas.layout(utf8(glyph), style);
    if (!result) { gstd::RuntimeFailure::report(StringUtility::Format(L"DirectWrite glyph layout failed U+%04X", code)); return {}; }
  }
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

  width_  = (code > 0xffff ? static_cast<int>(std::ceil(quads.width)) : gm.gmCellIncX) + widthBorder * 2;
  height_ = tm.tmHeight + widthBorder * 2;

  return true;
}

/**********************************************************
//DxCharCache
**********************************************************/
DxCharCache::DxCharCache()
{
	sizeMax_ = 512;
	countPri_ = 0;
}
DxCharCache::~DxCharCache()
{
	Clear();
}
void DxCharCache::_arrange()
{
	countPri_ = 0;
	std::map<int, DxCharCacheKey> mapPriKeyLast = mapPriKey_;
	mapPriKey_.clear();
	mapKeyPri_.clear();
	std::map<int, DxCharCacheKey>::iterator itr;
	for (itr = mapPriKeyLast.begin(); itr != mapPriKeyLast.end(); itr++) {
		DxCharCacheKey key = itr->second;
		int pri = countPri_;

		mapPriKey_[pri] = key;
		mapKeyPri_[key] = pri;

		countPri_++;
	}
}
void DxCharCache::Clear()
{
	mapPriKey_.clear();
	mapKeyPri_.clear();
	mapCache_.clear();
}
ref_count_ptr<DxChar> DxCharCache::GetChar(DxCharCacheKey& key)
{
	gstd::ref_count_ptr<DxChar> res;
	bool bExist = mapCache_.find(key) != mapCache_.end();
	if (bExist) {
		res = mapCache_[key];
	}
	return res;
}

void DxCharCache::AddChar(DxCharCacheKey& key, ref_count_ptr<DxChar> value)
{
	bool bExist = mapCache_.find(key) != mapCache_.end();
	if (bExist)
		return;
	mapCache_[key] = value;

	if (mapCache_.size() >= sizeMax_) {
		mapCache_.clear();
	}
}

/**********************************************************
//DxTextScanner
**********************************************************/
const int DxTextScanner::TOKEN_TAG_START = DxTextToken::TK_OPENB;
const int DxTextScanner::TOKEN_TAG_END = DxTextToken::TK_CLOSEB;
const std::wstring DxTextScanner::TAG_START = L"[";
const std::wstring DxTextScanner::TAG_END = L"]";
const std::wstring DxTextScanner::TAG_NEW_LINE = L"r";
const std::wstring DxTextScanner::TAG_RUBY = L"ruby";
const std::wstring DxTextScanner::TAG_FONT = L"font";
const wchar_t CHAR_TAG_START = L'[';
const wchar_t CHAR_TAG_END = L']';
DxTextScanner::DxTextScanner(wchar_t* str, int charCount)
{
	std::vector<wchar_t> buf;
	buf.resize(charCount);
	if (buf.size() != 0) {
		memcpy(&buf[0], str, charCount * sizeof(wchar_t));
	}

	buf.push_back(L'\0');
	init_buffer(buf);
}
DxTextScanner::DxTextScanner(std::wstring str)
{
	std::vector<wchar_t> buf;
	buf.resize(str.size() + 1);
	memcpy(&buf[0], str.c_str(), (str.size() + 1) * sizeof(wchar_t));
	init_buffer(buf);
}
DxTextScanner::DxTextScanner(std::vector<wchar_t>& buf)
{
	init_buffer(buf);
}
void DxTextScanner::init_buffer(std::vector<wchar_t>& buf)
{
	buffer_ = buf;
	if (buffer_.empty() || buffer_.back()) buffer_.push_back(0);
	pointer_ = buffer_.begin();

	line_ = 1;
	bTagScan_ = false;
}
DxTextScanner::~DxTextScanner()
{
}

wchar_t DxTextScanner::_NextChar()
{
	if (HasNext() == false) {
		std::wstring source;
		source.resize(buffer_.size());
		memcpy(&source[0], &buffer_[0], source.size() * sizeof(wchar_t));
		std::wstring log = StringUtility::Format(L"_NextChar(Text): End-of-file already reached. -> %s", source.c_str());
		_RaiseError(log);
		return 0;
	}

	pointer_++;

	if (*pointer_ == L'\n')
		line_++;
	return *pointer_;
}
void DxTextScanner::_SkipComment()
{
	while (!failed_) {
		std::vector<wchar_t>::iterator posStart = pointer_;
		_SkipSpace();

		wchar_t ch = *pointer_;

		if (ch == L'/') { //コメントアウト処理
			std::vector<wchar_t>::iterator tPos = pointer_;
			ch = _NextChar();
			if (ch == L'/') { // "//"
				while (!failed_) {
					ch = _NextChar();
					if (ch == L'\r' || ch == L'\n')
						break;
				}
			} else if (ch == L'*') { // "/*"-"*/"
				while (!failed_) {
					ch = _NextChar();
					if (ch == L'*') {
						ch = _NextChar();
						if (ch == L'/')
							break;
					}
				}
				ch = _NextChar();
			} else {
				pointer_ = tPos;
				ch = L'/';
			}
		}

		//スキップも空白飛ばしも無い場合、終了
		if (posStart == pointer_)
			break;
	}
}
void DxTextScanner::_SkipSpace()
{
	wchar_t ch = *pointer_;
	while (true) {
		if (ch != L' ' && ch != L'\t')
			break;
		ch = _NextChar();
	}
}
void DxTextScanner::_RaiseError(std::wstring str)
{
	if (!failed_) gstd::RuntimeFailure::report(std::move(str));
	failed_ = true;
}
bool DxTextScanner::_IsTextStartSign()
{
	if (bTagScan_)
		return false;

	bool res = false;
	wchar_t ch = *pointer_;

	if (false && ch == L'\\') {
		std::vector<wchar_t>::iterator pos = pointer_;
		ch = _NextChar(); //次のタグまで進める
		bool bLess = ch == CHAR_TAG_START;
		if (!bLess) {
			res = false;
			SetCurrentPointer(pos);
		} else {
			res = !bLess;
		}
	} else {
		bool bLess = ch == CHAR_TAG_START;
		res = !bLess;
	}

	return res;
}
bool DxTextScanner::_IsTextScan()
{
	bool res = false;
	wchar_t ch = _NextChar();
	if (!HasNext()) {
		return false;
	} else if (ch == L'/') {
		ch = *(pointer_ + 1);
		if (ch == L'/' || ch == L'*')
			res = false;
	} else if (false && ch == L'\\') {
		ch = _NextChar(); //次のタグまで進める
		res = true;
	} else {
		bool bGreater = ch == CHAR_TAG_END;
		if (bGreater) {
			_RaiseError(L"Unexpected closing tag in text.");
		}
		bool bNotLess = ch != CHAR_TAG_START;
		res = bNotLess;
	}
	return res;
}
DxTextToken& DxTextScanner::GetToken()
{
	return token_;
}
DxTextToken& DxTextScanner::Next()
{
	if (!HasNext()) {
		std::wstring source;
		source.resize(buffer_.size());
		memcpy(&source[0], &buffer_[0], source.size() * sizeof(wchar_t));
		std::wstring log = StringUtility::Format(L"Next(Text): End-of-file already reached. -> %s", source.c_str());
		_RaiseError(log);
		return token_ = DxTextToken(DxTextToken::TK_EOF, L"");
	}

	_SkipComment(); //コメントをとばします

	wchar_t ch = *pointer_;
	if (ch == L'\0') {
		token_ = DxTextToken(DxTextToken::TK_EOF, L"\0");
		return token_;
	}

	DxTextToken::Type type = DxTextToken::TK_UNKNOWN;
	std::vector<wchar_t>::iterator posStart = pointer_; //先頭を保存

	if (_IsTextStartSign()) {
		ch = *pointer_;

		posStart = pointer_;
		while (_IsTextScan()) {
		}

		ch = *pointer_;
		if (ch == CHAR_TAG_START) {
		} else if (!HasNext()) {
		}
		// else _RaiseError("Next: End-of-file already reached.");

		type = DxTextToken::TK_TEXT;
		std::wstring text = std::wstring(posStart, pointer_);
		text = StringUtility::ReplaceAll(text, L"\\", L"");
		token_ = DxTextToken(type, text);
	} else {
		switch (ch) {
		case L'\0':
			type = DxTextToken::TK_EOF;
			break; //終端
		case L',':
			_NextChar();
			type = DxTextToken::TK_COMMA;
			break;
		case L'=':
			_NextChar();
			type = DxTextToken::TK_EQUAL;
			break;
		case L'(':
			_NextChar();
			type = DxTextToken::TK_OPENP;
			break;
		case L')':
			_NextChar();
			type = DxTextToken::TK_CLOSEP;
			break;
		case L'[':
			_NextChar();
			type = DxTextToken::TK_OPENB;
			break;
		case L']':
			_NextChar();
			type = DxTextToken::TK_CLOSEB;
			break;
		case L'{':
			_NextChar();
			type = DxTextToken::TK_OPENC;
			break;
		case L'}':
			_NextChar();
			type = DxTextToken::TK_CLOSEC;
			break;
		case L'*':
			_NextChar();
			type = DxTextToken::TK_ASTERISK;
			break;
		case L'/':
			_NextChar();
			type = DxTextToken::TK_SLASH;
			break;
		case L':':
			_NextChar();
			type = DxTextToken::TK_COLON;
			break;
		case L';':
			_NextChar();
			type = DxTextToken::TK_SEMICOLON;
			break;
		case L'~':
			_NextChar();
			type = DxTextToken::TK_TILDE;
			break;
		case L'!':
			_NextChar();
			type = DxTextToken::TK_EXCLAMATION;
			break;
		case L'#':
			_NextChar();
			type = DxTextToken::TK_SHARP;
			break;
		case L'<':
			_NextChar();
			type = DxTextToken::TK_LESS;
			break;
		case L'>':
			_NextChar();
			type = DxTextToken::TK_GREATER;
			break;

		case L'"': {
			ch = _NextChar(); //1つ進めて
			wchar_t pre = ch;
			while (!failed_) {
				if (ch == L'"' && pre != L'\\')
					break;
				pre = ch;
				ch = _NextChar(); //次のダブルクオーテーションまで進める
			}

			if (ch == L'"')
				_NextChar(); //ダブルクオーテーションだったら1つ進める
			else
				_RaiseError(L"Next(Text): End-of-file already reached.");
			type = DxTextToken::TK_STRING;
			break;
		}

		case L'\r':
		case L'\n': //改行
			//改行がいつまでも続くようなのも1つの改行として扱う
			while (ch == L'\r' || ch == L'\n')
				ch = _NextChar();
			type = DxTextToken::TK_NEWLINE;
			break;

		case L'+':
		case L'-': {
			if (ch == L'+') {
				ch = _NextChar();
				type = DxTextToken::TK_PLUS;

			} else if (ch == L'-') {
				ch = _NextChar();
				type = DxTextToken::TK_MINUS;
			}

			if (!iswdigit(ch))
				break; //次が数字でないなら抜ける
		}

		default: {
			if (iswdigit(ch)) {
				//整数か実数
				while (iswdigit(ch))
					ch = _NextChar(); //数字だけの間ポインタを進める
				type = DxTextToken::TK_INT;
				if (ch == L'.') {
					//実数か整数かを調べる。小数点があったら実数
					ch = _NextChar();
					while (iswdigit(ch))
						ch = _NextChar(); //数字だけの間ポインタを進める
					type = DxTextToken::TK_REAL;
				}

				if (ch == L'E' || ch == L'e') {
					//1E-5みたいなケース
					std::vector<wchar_t>::iterator pos = pointer_;
					ch = _NextChar();
					while (iswdigit(ch) || ch == L'-')
						ch = _NextChar(); //数字だけの間ポインタを進める
					type = DxTextToken::TK_REAL;
				}

			} else if (iswalpha(ch) || ch == L'_') {
				//たぶん識別子
				while (iswalpha(ch) || iswdigit(ch) || ch == L'_')
					ch = _NextChar(); //たぶん識別子な間ポインタを進める
				type = DxTextToken::TK_ID;
			} else {
				_NextChar();
				type = DxTextToken::TK_UNKNOWN;
			}
			break;
		}
		}
		if (type == DxTextScanner::TOKEN_TAG_START)
			bTagScan_ = true;
		else if (type == DxTextScanner::TOKEN_TAG_END)
			bTagScan_ = false;

		if (type == DxTextToken::TK_STRING) {
			//\を除去
			std::wstring str = StringUtility::ReplaceAll(std::wstring(posStart, pointer_), L"\\\"", L"\"");
			token_ = DxTextToken(type, str);
		} else {
			token_ = DxTextToken(type, std::wstring(posStart, pointer_));
		}
	}

	return token_;
}
bool DxTextScanner::HasNext()
{
	return !failed_ && pointer_ != buffer_.end() && *pointer_ != L'\0' && token_.GetType() != DxTextToken::TK_EOF;
}
void DxTextScanner::CheckType(DxTextToken& tok, int type)
{
	if (tok.type_ != type) {
		std::wstring str = StringUtility::Format(L"CheckType error[%s]:", tok.element_.c_str());
		_RaiseError(str);
	}
}
void DxTextScanner::CheckIdentifer(DxTextToken& tok, std::wstring id)
{
	if (tok.type_ != DxTextToken::TK_ID || tok.GetIdentifier() != id) {
		std::wstring str = StringUtility::Format(L"CheckID error[%s]:", tok.element_.c_str());
		_RaiseError(str);
	}
}
int DxTextScanner::GetCurrentLine()
{
	return line_;
}
int DxTextScanner::SearchCurrentLine()
{
	int line = 1;
	wchar_t* pbuf = &(*buffer_.begin());
	wchar_t* ebuf = &(*pointer_);
	while (true) {
		if (pbuf >= ebuf)
			break;
		else if (*pbuf == L'\n')
			line++;

		pbuf++;
	}
	return line;
}
std::vector<wchar_t>::iterator DxTextScanner::GetCurrentPointer()
{
	return pointer_;
}
void DxTextScanner::SetCurrentPointer(std::vector<wchar_t>::iterator pos)
{
	pointer_ = pos;
}
int DxTextScanner::GetCurrentPosition()
{
	if (buffer_.size() == 0)
		return 0;
	wchar_t* pos = (wchar_t*)&*pointer_;
	return pos - &buffer_[0];
}

//DxTextToken
std::wstring& DxTextToken::GetIdentifier()
{
	if (type_ != TK_ID) {
		{ gstd::RuntimeFailure::report(L"DxTextToken::GetIdentifier: Incorrect token type"); }
	}
	return element_;
}
std::wstring DxTextToken::GetString()
{
	if (type_ != TK_STRING || element_.size() < 2) {
		{ gstd::RuntimeFailure::report(L"DxTextToken::GetString: Incorrect token type"); return {}; }
	}
	return element_.substr(1, element_.size() - 2);
}
int DxTextToken::GetInteger()
{
	if (type_ != TK_INT) {
		{ gstd::RuntimeFailure::report(L"DxTextToken::GetInterger: Incorrect token type"); return {}; }
	}
	int res = StringUtility::ToInteger(element_);
	return res;
}
double DxTextToken::GetReal()
{
	if (type_ != TK_REAL && type_ != TK_INT) {
		{ gstd::RuntimeFailure::report(L"DxTextToken::GetReal: Incorrect token type"); return {}; }
	}

	double res = StringUtility::ToDouble(element_);
	return res;
}
bool DxTextToken::GetBoolean()
{
	bool res = false;
	if (type_ == TK_REAL && type_ == TK_INT) {
		res = GetReal() == 1;
	} else {
		res = element_ == L"true";
	}
	return res;
}

/**********************************************************
//DxTextRenderer
//テキスト描画エンジン
**********************************************************/
//Tag

//DxTextTag_Ruby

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
SIZE DxTextRenderer::_GetTextSize(HDC hDC, wchar_t* pText)
{
	//文字コード
	int charCount = IS_SURROGATE_PAIR(pText[0], pText[1]) ? 2 : 1;

	//文字サイズ計算
	SIZE size;
	::GetTextExtentPoint32(hDC, pText, charCount, &size);
	return size;
}
ref_count_ptr<DxTextLine> DxTextRenderer::_GetTextInfoSub(std::wstring text, DxText* dxText, DxTextInfo* textInfo, ref_count_ptr<DxTextLine> textLine, HDC& hDC, int& totalWidth, int& totalHeight)
{
	DxFont dxFont = dxText->GetFont();
	int sidePitch = dxText->GetSidePitch();
	int linePitch = dxText->GetLinePitch();
	int widthMax = dxText->GetMaxWidth();
	int heightMax = dxText->GetMaxHeight();
	int widthBorder = dxFont.GetBorderType() != DxFont::BORDER_NONE ? dxFont.GetBorderWidth() : 0;
	textLine->SetSidePitch(sidePitch);

	const std::wstring strFirstForbid = L"」、。";

	wchar_t* pText = const_cast<wchar_t*>(text.data());
	wchar_t* eText = const_cast<wchar_t*>(text.data() + text.size());
	while (true) {
		if (pText >= eText || *pText == L'\0')
			break;

		//文字コード
		std::wstring_view remaining(pText, static_cast<size_t>(eText - pText));
		int code = static_cast<int>(engine::text::take_point(remaining));
		int charCount = code > 0xffff && code <= 0x10ffff ? 2 : 1;

		//禁則処理
		SIZE sizeNext;
		ZeroMemory(&sizeNext, sizeof(SIZE));
		wchar_t* pNextChar = pText + charCount;
		if (pNextChar < eText) {
			//次の文字
			bool bFirstForbid = strFirstForbid.find(*pNextChar) != std::wstring::npos;
			if (bFirstForbid)
				sizeNext = _GetTextSize(hDC, pNextChar);
		}

		//文字サイズ計算
		SIZE size = _GetTextSize(hDC, pText);
		int lw = size.cx + widthBorder + sidePitch;
		int lh = size.cy;
		if (!textLine->code_.empty() && textLine->width_ + lw + sizeNext.cx >= widthMax) {
			//改行
			totalWidth = max(totalWidth, textLine->width_);
			totalHeight += textLine->height_ + linePitch;
			textInfo->AddTextLine(textLine);
			textLine = new DxTextLine();
			textLine->SetSidePitch(sidePitch);
			continue;
		}
		if (totalHeight + size.cy > heightMax) {
			textLine = NULL;
			break;
		}
		textLine->width_ += lw;
		textLine->height_ = max(textLine->height_, lh);
		textLine->code_.push_back(code);

		pText += charCount;
	}
	return textLine;
}
gstd::ref_count_ptr<DxTextInfo> DxTextRenderer::GetTextInfo(DxText* dxText)
{
	SetFont(dxText->dxFont_.GetLogFont());
	DxTextInfo* res = new DxTextInfo();
	std::wstring& text = dxText->GetText();
	DxFont dxFont = dxText->GetFont();
	int linePitch = dxText->GetLinePitch();
	int widthMax = dxText->GetMaxWidth();
	int heightMax = dxText->GetMaxHeight();
	RECT margin = dxText->GetMargin();

	ref_count_ptr<Font> fontTemp;

	HDC hDC = ::GetDC(NULL);
	HFONT const oldFont = (HFONT)SelectObject(hDC, winFont_.GetHandle());

	bool bEnd = false;
	int totalWidth = 0;
	int totalHeight = 0;
	int widthBorder = dxFont.GetBorderType() != DxFont::BORDER_NONE ? dxFont.GetBorderWidth() : 0;
	ref_count_ptr<DxTextLine> textLine = new DxTextLine();
	textLine->width_ = margin.left;

	if (dxText->IsSyntacticAnalysis()) {
		DxTextScanner scan(text);
		while (!bEnd) {
			if (!scan.HasNext()) {
				//残りを加える
				if (textLine->code_.size() > 0) {
					totalWidth = max(totalWidth, textLine->width_);
					totalHeight += textLine->height_;
					res->AddTextLine(textLine);
				}
				break;
			}

			DxTextToken& tok = scan.Next();
			int typeToken = tok.GetType();
			if (typeToken == DxTextToken::TK_TEXT) {
				std::wstring text = tok.GetElement();
				text = _ReplaceRenderText(text);
				if (text.size() == 0 || text == L"")
					continue;

				textLine = _GetTextInfoSub(text, dxText, res, textLine, hDC, totalWidth, totalHeight);
				if (textLine == NULL)
					bEnd = true;
			} else if (typeToken == DxTextScanner::TOKEN_TAG_START) {
				int indexTag = textLine->code_.size();
				tok = scan.Next();
				std::wstring element = tok.GetElement();
				if (element == DxTextScanner::TAG_NEW_LINE) {
					//改行
					if (textLine->height_ == 0) {
						//空文字の場合も空白文字で高さを計算する
						textLine = _GetTextInfoSub(L" ", dxText, res, textLine, hDC, totalWidth, totalHeight);
					}

					if (textLine != NULL) {
						totalWidth = max(totalWidth, textLine->width_);
						totalHeight += textLine->height_ + linePitch;
						res->AddTextLine(textLine);
					}

					textLine = new DxTextLine();
				} else if (element == DxTextScanner::TAG_RUBY) {
					ref_count_ptr<DxTextTag_Ruby> tag = new DxTextTag_Ruby();
					tag->SetTagIndex(indexTag);

					while (!scan.HasError()) {
						tok = scan.Next();
						if (tok.GetType() == DxTextScanner::TOKEN_TAG_END)
							break;
						std::wstring str = tok.GetElement();
						if (str == L"rb") {
							scan.CheckType(scan.Next(), DxTextToken::TK_EQUAL);
							std::wstring text = scan.Next().GetString();
							tag->SetText(text);
						} else if (str == L"rt") {
							scan.CheckType(scan.Next(), DxTextToken::TK_EQUAL);
							std::wstring text = scan.Next().GetString();
							tag->SetRuby(text);
						}
					}

					int linePos = res->GetLineCount();
					int codeCount = textLine->GetTextCodes().size();
					std::wstring text = tag->GetText();
					ref_count_ptr<DxTextLine> textLineRuby = textLine;
					textLine = _GetTextInfoSub(text, dxText, res, textLine, hDC, totalWidth, totalHeight);

					SIZE sizeText{};
					if (!text.empty()) ::GetTextExtentPoint32(hDC, text.data(), text.size(), &sizeText);
					int rubyWidth = dxText->GetFontSize() / 2;
					std::wstring sRuby = tag->GetRuby();
					int rubyCount = StringUtility::CountAsciiSizeCharacter(sRuby);
					if (rubyCount > 0) {
						int rubyPitch = max(sizeText.cx / rubyCount - rubyWidth, 0);
						int rubyMarginLeft = rubyPitch / 2;
						tag->SetLeftMargin(rubyMarginLeft);

						gstd::ref_count_ptr<DxText> dxTextRuby = new DxText();
						dxTextRuby->SetText(tag->GetRuby());
						dxTextRuby->SetFont(dxFont);
						dxTextRuby->SetPosition(dxText->GetPosition());
						dxTextRuby->SetMaxWidth(dxText->GetMaxWidth());
						dxTextRuby->SetSidePitch(rubyPitch);
						dxTextRuby->SetLinePitch(linePitch + dxText->GetFontSize() - rubyWidth);
						dxTextRuby->SetFontBold(true);
						dxTextRuby->SetFontItalic(false);
						dxTextRuby->SetFontUnderLine(false);
						dxTextRuby->SetFontSize(rubyWidth);
						dxTextRuby->SetFontBorderWidth(dxFont.GetBorderWidth() / 2);
						tag->SetRenderText(dxTextRuby);

						int currentCodeCount = textLineRuby->GetTextCodes().size();
						if (textLine == NULL) {
							bEnd = true;
						} else if (codeCount == currentCodeCount) {
							//タグが完全に次の行に回る場合
							tag->SetTagIndex(0);
							textLine->tag_.push_back(tag);
						} else {
							textLineRuby->tag_.push_back(tag);
						}
					}

				} else if (element == DxTextScanner::TAG_FONT) {
					DxTextTag_Font* tag = new DxTextTag_Font();
					DxFont font = dxText->GetFont();
					LOGFONT logFont = font.GetLogFont();
					tag->SetTagIndex(indexTag);

					bool bClear = false;
					while (!scan.HasError()) {
						tok = scan.Next();
						if (tok.GetType() == DxTextScanner::TOKEN_TAG_END)
							break;
						std::wstring str = tok.GetElement();
						if (str == L"clear") {
							bClear = true;
						} else if (str == L"size") {
							scan.CheckType(scan.Next(), DxTextToken::TK_EQUAL);
							int size = scan.Next().GetInteger();
							logFont.lfHeight = size;
						}
					}

					if (bClear) {
						widthBorder = dxFont.GetBorderType() != DxFont::BORDER_NONE ? dxFont.GetBorderWidth() : 0;
						SelectObject(hDC, winFont_.GetHandle());
						fontTemp = NULL;
					} else {
						widthBorder = font.GetBorderType() != DxFont::BORDER_NONE ? font.GetBorderWidth() : 0;
						ref_count_ptr<Font> nextFont = new Font();
						nextFont->CreateFontIndirect(logFont);
						font.SetLogFont(logFont);
						SelectObject(hDC, nextFont->GetHandle());
						fontTemp = nextFont;
					}
					tag->SetFont(font);
					if (textLine != NULL) textLine->tag_.push_back(tag);
				} else {
					std::wstring text = DxTextScanner::TAG_START;
					text += tok.GetElement();
					while (!scan.HasError()) {
						if (tok.GetType() == DxTextScanner::TOKEN_TAG_END)
							break;
						tok = scan.Next();
						text += tok.GetElement();
					}
					text = _ReplaceRenderText(text);
					if (text.size() == 0 || text == L"")
						continue;

					textLine = _GetTextInfoSub(text, dxText, res, textLine, hDC, totalWidth, totalHeight);
					if (textLine == NULL)
						bEnd = true;
				}
			}
		}
	} else {
		std::wstring& text = dxText->GetText();
		text = _ReplaceRenderText(text);
		if (text.size() > 0) {
			textLine = _GetTextInfoSub(text, dxText, res, textLine, hDC, totalWidth, totalHeight);
			if (textLine != NULL) res->AddTextLine(textLine);
		}
	}

	res->totalWidth_ = totalWidth + widthBorder;
	res->totalHeight_ = totalHeight + widthBorder;
	::SelectObject(hDC, oldFont);
	fontTemp = NULL;
	::ReleaseDC(NULL, hDC);
	return res;
}
std::wstring DxTextRenderer::_ReplaceRenderText(std::wstring& text)
{
	text = StringUtility::ReplaceAll(text, L"\r", L"");
	text = StringUtility::ReplaceAll(text, L"\n", L"");
	text = StringUtility::ReplaceAll(text, L"\t", L"");
	text = StringUtility::ReplaceAll(text, L"&nbsp;", L" ");
	text = StringUtility::ReplaceAll(text, L"&quot;", L"\"");
	text = StringUtility::ReplaceAll(text, L"&osb;", L"[");
	text = StringUtility::ReplaceAll(text, L"&csb;", L"]");
	return text;
}

directx::GraphicsSession& DxTextRenderer::sync_atlas() {
  auto& session = DirectGraphics::GetBase()->session;
  auto  scale   = session.raster_scale();
  if (raster_scale != scale) {
    if (raster_scale != 0) session.atlas.reset();
    raster_scale = scale;
  }
  if (atlas_epoch != session.atlas.epoch()) {
    cache_.Clear();
    atlas_epoch = session.atlas.epoch();
  }
  return session;
}

void DxTextRenderer::_CreateRenderObject(
  gstd::ref_count_ptr<DxTextRenderObject> objRender,
  POINT                                   pos,
  DxFont&                                 dxFont,
  gstd::ref_count_ptr<DxTextLine>         textLine
) {
  SetFont(dxFont.GetLogFont());
  DxCharCacheKey keyFont;
  keyFont.font_  = dxFont;
  int textHeight = textLine->GetHeight();

  int xRender = pos.x;
  int yRender = pos.y;

  int countTag  = textLine->GetTagCount();
  int indexTag  = 0;
  int countCode = textLine->code_.size();
  for (int iCode = 0; iCode < countCode; iCode++) {
    for (; indexTag < countTag;) {
      gstd::ref_count_ptr<DxTextTag> tag   = textLine->GetTag(indexTag);
      int                            tagNo = tag->GetTagIndex();
      if (tagNo != iCode) break;
      int type = tag->GetTagType();
      if (type == DxTextTag::TYPE_FONT) {
        DxTextTag_Font* font = (DxTextTag_Font*) tag.GetPointer();
        dxFont               = font->GetFont();
        keyFont.font_        = dxFont;
        winFont_.CreateFontIndirect(dxFont.GetLogFont());
        indexTag++;
      } else if (type == DxTextTag::TYPE_RUBY) {
        DxTextTag_Ruby*       ruby     = (DxTextTag_Ruby*) tag.GetPointer();
        ref_count_ptr<DxText> textRuby = ruby->GetRenderText();

        RECT margin;
        ZeroMemory(&margin, sizeof(RECT));
        margin.left = xRender + ruby->GetLeftMargin();
        margin.top  = pos.y - textRuby->GetFontSize();
        textRuby->SetMargin(margin);

        POINT bias;
        ZeroMemory(&bias, sizeof(POINT));

        objRender->AddRenderObject(textRuby->CreateRenderObject(), bias);

        SetFont(dxFont.GetLogFont());

        indexTag++;
      } else break;
    }

    // 文字コード
    int code = textLine->code_[iCode];

    // キャッシュに存在するか確認
    keyFont.code_ = code;
    keyFont.font_ = dxFont;
    auto& session = sync_atlas();
    ref_count_ptr<DxChar> dxChar = cache_.GetChar(keyFont);
    if (dxChar == NULL) {
      // キャッシュにない場合、作成して追加
      dxChar = new DxChar();
      if (!dxChar->Create(code, winFont_, dxFont)) continue;
      sync_atlas();
      cache_.AddChar(keyFont, dxChar);
    }
    int const border = dxFont.GetBorderType() != DxFont::BORDER_NONE ? dxFont.GetBorderWidth() : 0;
    size_t    index  = 0;
    for (auto const& q: dxChar->quads.instances) {
      ref_count_ptr<Sprite2D> spriteText = new Sprite2D();
      auto                    texture    = dxChar->GetTexture(index++);
      spriteText->SetTexture(texture);
      auto   side = session.atlas.side();
      double x = xRender + border + q.x, y = pos.y + border + q.y;
      RECT_D rcDest{x, y, x + q.w, y + q.h};
      RECT_D rcSrc{q.u0 * side, q.v0 * side, q.u1 * side, q.v1 * side};
      spriteText->SetVertex(rcSrc, rcDest, colorVertex_);
      objRender->AddRenderObject(
        spriteText, q.color, q.mode == gfx::sprite_mode::gradient_glyph ? q.bottom_color : q.color
      );
    }

    // 次の文字
    xRender += dxChar->GetWidth() - dxFont.GetBorderWidth() + textLine->GetSidePitch();
  }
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
			int linePitch = dxText->GetLinePitch();
			int widthMax = dxText->GetMaxWidth();
			int heightMax = dxText->GetMaxHeight();
			RECT margin = dxText->GetMargin();
			int alignmentHorizontal = dxText->GetHorizontalAlignment();
			int alignmentVertical = dxText->GetVerticalAlignment();
			POINT pos;
			ZeroMemory(&pos, sizeof(POINT));
			bool bAutoIndent = textInfo->IsAutoIndent();

			switch (alignmentVertical) {
			case ALIGNMENT_TOP:
				break;
			case ALIGNMENT_CENTER:
				pos.y += heightMax / 2 - textInfo->totalHeight_ / 2;
				break;
			case ALIGNMENT_BOTTOM:
				pos.y += heightMax - textInfo->totalHeight_;
				break;
			}
			pos.y += margin.top;
			int heightTotal = 0;
			int lineStart = textInfo->GetValidStartLine() - 1;
			int lineEnd = textInfo->GetValidEndLine() - 1;
			for (int iLine = lineStart; iLine <= lineEnd; iLine++) {
				gstd::ref_count_ptr<DxTextLine> textLine = textInfo->GetTextLine(iLine);
				pos.x = iLine == 0 ? margin.left : 0;
				switch (alignmentHorizontal) {
				case ALIGNMENT_LEFT:
					if (iLine >= 1 && bAutoIndent)
						pos.x = dxText->GetFontSize();
					break;
				case ALIGNMENT_CENTER:
					pos.x += widthMax / 2 - textLine->width_ / 2;
					break;
				case ALIGNMENT_RIGHT:
					pos.x += widthMax - textLine->width_;
					break;
				}
				heightTotal += textLine->height_ + linePitch;
				if (heightTotal > heightMax)
					break;
				_CreateRenderObject(objRender, pos, dxFont, textLine);
				if (attempt == 0 && (session.atlas.epoch() != start_epoch || session.atlas.page() != start_page))
					break;
				pos.y += textLine->height_ + linePitch;
			}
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
  cache_.Clear();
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
	lstrcpy(info.lfFaceName, type);
	info.lfCharSet = DEFAULT_CHARSET;

	for (int i = 0; i < (int)wcslen(type); i++) {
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

	if (source_[posNext_] == DxTextScanner::TAG_START[0]) {
		text_ += source_[posNext_];
		posNext_++;
		while (HasNext()) {
			auto unit = source_[posNext_++];
			text_ += unit;
			if (unit == DxTextScanner::TAG_END[0]) break;
		}
	} else {
		auto remaining = std::wstring_view(source_).substr(posNext_);
		engine::text::append_point(text_, engine::text::take_point(remaining));
		posNext_ = static_cast<int>(source_.size() - remaining.size());
	}
}
void DxTextStepper::Next()
{
	double ratioFrame = (double)countNextPerFrame_ / (double)framePerSec_;
	int lastCountFrame = (int)countFrame_;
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
