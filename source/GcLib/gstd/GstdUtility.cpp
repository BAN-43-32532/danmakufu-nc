#include <climits>
#include <cstring>
#include "GstdUtility.hpp"
import std;
import dnc.engine.log;
#include "Logger.hpp"
import dnc.engine.core.types;
import dnc.engine.unicode;
import dnc.engine.vfs;
using namespace gstd;

//================================================================
//DebugUtility
void DebugUtility::DumpMemoryLeaksOnExit()
{
#ifdef _DEBUG
	_CrtSetDbgFlag(_CRTDBG_ALLOC_MEM_DF | _CRTDBG_LEAK_CHECK_DF);
	// _CrtSetDbgFlag(_CRTDBG_ALLOC_MEM_DF | _CRTDBG_LEAK_CHECK_DF | _CRTDBG_CHECK_ALWAYS_DF);
	// if (!_CrtCheckMemory())
#endif
}

//================================================================
//Encoding
const unsigned char Encoding::BOM_UTF16LE[] = { 0xFF, 0xFE };
int Encoding::Detect(const void* data, int dataSize)
{
	return UNKNOWN;
}
std::vector<char> Encoding::ScriptBuffer(std::vector<char> const& bytes)
{
	auto decoded = engine::text::decode_text(std::as_bytes(std::span(bytes)), engine::text::script_codepage());
	if (!decoded) return {}; // Valid buffers always include the two-byte BOM.
	auto const& text = decoded->text;
	std::vector<char> out(2 + text.size() * sizeof(wchar_t));
	memcpy(out.data(), BOM_UTF16LE, 2);
	memcpy(out.data() + 2, text.data(), text.size() * sizeof(wchar_t));
	return out;
}

bool Encoding::IsUtf16Le(const void* data, int dataSize)
{
	if (dataSize < 2)
		return false;
	if (memcmp(data, "\0", 1) == 0)
		return false;

	bool res = memcmp(data, BOM_UTF16LE, 2) == 0;
	if (!res && false) {
		int test = IS_TEXT_UNICODE_UNICODE_MASK;
		int resIsTextUnicode = IsTextUnicode((void*)data, dataSize, &test);
		res = resIsTextUnicode > 0;
	}
	return res;
}
int Encoding::GetBomSize(const void* data, int dataSize)
{
	if (dataSize < 2)
		return 0;

	int res = 0;
	if (memcmp(data, BOM_UTF16LE, 2) == 0)
		res = 2;
	return res;
}

//================================================================
//StringUtility
std::string StringUtility::ConvertWideToMulti(std::wstring const& wstr, int codeMulti)
{
	return engine::text::to_codepage(wstr, static_cast<unsigned>(codeMulti));
}

std::wstring StringUtility::ConvertMultiToWide(std::string const& str, int codeMulti)
{
	return engine::text::from_codepage(str, static_cast<unsigned>(codeMulti));
}

std::string StringUtility::ConvertUtf8ToMulti(std::vector<char>& text)
{
	std::wstring wstr = ConvertUtf8ToWide(text); //UTF16に変換
	std::string strShiftJIS = ConvertWideToMulti(wstr); //ShiftJISに変換

	return strShiftJIS;
}
std::wstring StringUtility::ConvertUtf8ToWide(std::vector<char>& text)
{
	if (text.empty()) return {};
 auto len = std::ranges::find(text, char{}) - text.begin();
	return ConvertMultiToWide(std::string(text.data(), len), CP_UTF8);
}

//----------------------------------------------------------------
std::vector<std::string> StringUtility::Split(std::string str, std::string delim)
{ return engine::utility::split(str,delim); }
void StringUtility::Split(std::string str, std::string delim, std::vector<std::string>& res)
{ res.append_range(engine::utility::split(str,delim)); }
std::string StringUtility::Format(const char* str, ...)
{
	std::string res;
	char buf[256];
	va_list vl;
	va_start(vl, str);
	if (_vsnprintf(buf, sizeof(buf), str, vl) < 0) { //バッファを超えていた場合、動的に確保する
		int size = sizeof(buf);
		while (true) {
			size *= 2;
			char* nBuf = new char[size];
			if (_vsnprintf(nBuf, size, str, vl) >= 0) {
				res = nBuf;
				delete[] nBuf;
				break;
			}
			delete[] nBuf;
		}
	} else {
		res = buf;
	}
	va_end(vl);
	return res;
}

static int count_sjis_char(std::string_view str, char c)
{
	int count = 0;
	for (std::size_t i = 0; i < str.size();) {
		if (str[i] == c)
			count++;
 i += engine::utility::lead(static_cast<BYTE>(str[i])) ? 2 : 1;
	}
	return count;
}
int StringUtility::CountCharacter(std::string& str, char c)
{
	return count_sjis_char(str, c);
}
int StringUtility::CountCharacter(std::vector<char>& str, char c)
{
	if (str.empty())
		return 0;
	if (!Encoding::IsUtf16Le(str.data(), static_cast<int>(str.size())))
		return count_sjis_char({str.data(), str.size()}, c);
	int count = 0;
	wchar_t const target = static_cast<wchar_t>(static_cast<unsigned char>(c));
	for (std::size_t i = 0; i + sizeof(wchar_t) <= str.size(); i += sizeof(wchar_t)) {
		wchar_t ch{};
		memcpy(&ch, &str[i], sizeof(ch));
		if (ch == target)
			count++;
	}
	return count;
}
int StringUtility::ToInteger(std::string const& s)
{ return engine::utility::number<int>(s); }
double StringUtility::ToDouble(std::string const& s)
{ return engine::utility::number<double>(s); }
std::string StringUtility::Replace(std::string& source, std::string pattern, std::string placement)
{
	std::string res = ReplaceAll(source, pattern, placement, 1);
	return res;
}
std::string StringUtility::ReplaceAll(const std::string& source, std::string pattern, std::string placement, int replaceCount, int start, int end)
{ return engine::utility::replace({source,pattern,placement,replaceCount,start,end}); }
std::string StringUtility::Slice(std::string const& s, int length)
{
	length = min(s.size() - 1, length);
	return s.substr(0, length);
}
std::string StringUtility::Trim(const std::string& str)
{
	if (str.empty())
		return str;
	return StringUtility::ConvertWideToMulti(StringUtility::Trim(StringUtility::ConvertMultiToWide(str)));
}
//----------------------------------------------------------------
std::vector<std::wstring> StringUtility::Split(std::wstring str, std::wstring delim)
{ return engine::utility::split(str,delim); }
void StringUtility::Split(std::wstring str, std::wstring delim, std::vector<std::wstring>& res)
{ res.append_range(engine::utility::split(str,delim)); }
std::wstring StringUtility::Format(const wchar_t* str, ...)
{
	std::wstring res;
	wchar_t buf[256];
	va_list vl;
	va_start(vl, str);
	if (_vsnwprintf(buf, sizeof(buf) / 2, str, vl) < 0) { //バッファを超えていた場合、動的に確保する
		int size = sizeof(buf);
		while (true) {
			size *= 2;
			wchar_t* nBuf = new wchar_t[size];
			if (_vsnwprintf(nBuf, size / 2, str, vl) >= 0) {
				res = nBuf;
				delete[] nBuf;
				break;
			}
			delete[] nBuf;
		}
	} else {
		res = buf;
	}
	va_end(vl);
	return res;
}
std::wstring StringUtility::FormatToWide(const char* str, ...)
{
	std::string res;
	char buf[256];
	va_list vl;
	va_start(vl, str);
	if (_vsnprintf(buf, sizeof(buf), str, vl) < 0) { //バッファを超えていた場合、動的に確保する
		int size = sizeof(buf);
		while (true) {
			size *= 2;
			char* nBuf = new char[size];
			if (_vsnprintf(nBuf, size, str, vl) >= 0) {
				res = nBuf;
				delete[] nBuf;
				break;
			}
			delete[] nBuf;
		}
	} else {
		res = buf;
	}
	va_end(vl);

	std::wstring wres = StringUtility::ConvertMultiToWide(res);
	return wres;
}

int StringUtility::CountCharacter(std::wstring& str, wchar_t c)
{
	int count = 0;
	for (wchar_t wch : str) {
		if (wch == c) count++;
	}
	return count;
}
int StringUtility::ToInteger(std::wstring const& s)
{ return engine::utility::number<int>(s); }
double StringUtility::ToDouble(std::wstring const& s)
{ return engine::utility::number<double>(s); }
std::wstring StringUtility::Replace(std::wstring& source, std::wstring pattern, std::wstring placement)
{
	std::wstring res = ReplaceAll(source, pattern, placement, 1);
	return res;
}
std::wstring StringUtility::ReplaceAll(const std::wstring& source, std::wstring pattern, std::wstring placement, int replaceCount, int start, int end)
{
	std::size_t const limit = replaceCount > 0 ? static_cast<std::size_t>(replaceCount) : 1;
	std::size_t const begin = start >= 0 ? static_cast<std::size_t>(start) : std::wstring_view::npos;
	return engine::text::replace_all({source, pattern, placement, limit, begin});
}
std::wstring StringUtility::Slice(std::wstring const& s, int length)
{
	length = min(s.size() - 1, length);
	return s.substr(0, length);
}
std::wstring StringUtility::Trim(const std::wstring& str)
{
	return engine::text::trim_legacy_wide(str);
}
int StringUtility::CountAsciiSizeCharacter(std::wstring& str)
{
	if (str.size() == 0)
		return 0;

	int wcount = str.size();
	WORD* listType = new WORD[wcount];
	GetStringTypeEx(0, CT_CTYPE3, str.c_str(), wcount, listType);

	int res = 0;
	for (int iType = 0; iType < wcount; iType++) {
		WORD type = listType[iType];
		if ((type & C3_HALFWIDTH) == C3_HALFWIDTH) {
			res++;
		} else {
			res += 2;
		}
	}

	delete[] listType;
	return res;
}
int StringUtility::GetByteSize(std::wstring& str)
{
	int res = str.size() * sizeof(wchar_t);
	return res;
}

//================================================================
//ErrorUtility
std::wstring ErrorUtility::GetLastErrorMessage(DWORD error)
{
	return engine::text::win32_error_message(error);
}
std::wstring ErrorUtility::GetLastErrorMessage()
{
	return GetLastErrorMessage(GetLastError());
}
std::wstring ErrorUtility::GetErrorMessage(int type) {
 return engine::utility::error(type);
}
std::wstring ErrorUtility::GetFileNotFoundErrorMessage(std::wstring path) {
	return StringUtility::Format(L"Cannot open file \"%s\"", PathProperty::ReduceModuleDirectory(path).c_str());
}
std::wstring ErrorUtility::GetParseErrorMessage(int line, std::wstring what)
{
	return GetParseErrorMessage(L"", line, what);
}
std::wstring ErrorUtility::GetParseErrorMessage(std::wstring path, int line, std::wstring what)
{
 return engine::utility::parse_error(path,line,what);
}

//================================================================
//Math
void Math::InitializeFPU()
{
	__asm__ volatile ("finit");
}

//================================================================
//ByteOrder
void ByteOrder::Reverse(LPVOID buf, DWORD size)
{
	unsigned char* pStart = (unsigned char*)buf;
	unsigned char* pEnd = (unsigned char*)buf + size - 1;

	for (; pStart < pEnd;) {
		unsigned char temp = *pStart;
		*pStart = *pEnd;
		*pEnd = temp;

		pStart++;
		pEnd--;
	}
}


//================================================================
//TextParser
TextParser::TextParser()
{
}
TextParser::TextParser(std::string source)
{
	SetSource(source);
}
TextParser::~TextParser()
{
}
void TextParser::_RaiseError(std::wstring message)
{
	if (!HasError()) error_ = std::move(message);
}
TextParser::Result TextParser::_ParseComparison(int pos)
{
	Result res = _ParseSum(pos);
	while (!HasError() && scan_->HasNext()) {
		scan_->SetCurrentPointer(res.pos_);

		Token& tok = scan_->Next();
		int type = tok.GetType();
		if (type == Token::TK_EXCLAMATION || type == Token::TK_EQUAL) {
			//「==」「!=」
			bool bNot = type == Token::TK_EXCLAMATION;
			tok = scan_->Next();
			type = tok.GetType();
			if (type != Token::TK_EQUAL)
				break;

			Result tRes = _ParseSum(scan_->GetCurrentPointer());
			res.pos_ = tRes.pos_;
			if (res.type_ == TYPE_BOOLEAN && tRes.type_ == TYPE_BOOLEAN) {
				res.valueBoolean_ = bNot ? res.valueBoolean_ != tRes.valueBoolean_ : res.valueBoolean_ == tRes.valueBoolean_;
			} else if (res.type_ == TYPE_REAL && tRes.type_ == TYPE_REAL) {
				res.valueBoolean_ = bNot ? res.valueReal_ != tRes.valueReal_ : res.valueReal_ == tRes.valueReal_;
			} else {
				_RaiseError(L"Cannot compare these types.");
			}
			res.type_ = TYPE_BOOLEAN;
		} else if (type == Token::TK_PIPE) {
			tok = scan_->Next();
			type = tok.GetType();
			if (type != Token::TK_PIPE)
				break;
			Result tRes = _ParseSum(scan_->GetCurrentPointer());
			res.pos_ = tRes.pos_;
			if (res.type_ == TYPE_BOOLEAN && tRes.type_ == TYPE_BOOLEAN) {
				res.valueBoolean_ = res.valueBoolean_ || tRes.valueBoolean_;
			} else {
				_RaiseError(L"Expected boolean operands for ||");
			}
		} else if (type == Token::TK_AMPERSAND) {
			tok = scan_->Next();
			type = tok.GetType();
			if (type != Token::TK_AMPERSAND)
				break;
			Result tRes = _ParseSum(scan_->GetCurrentPointer());
			res.pos_ = tRes.pos_;
			if (res.type_ == TYPE_BOOLEAN && tRes.type_ == TYPE_BOOLEAN) {
				res.valueBoolean_ = res.valueBoolean_ && tRes.valueBoolean_;
			} else {
				_RaiseError(L"Expected boolean operands for &&");
			}
		} else
			break;
	}
	return res;
}

TextParser::Result TextParser::_ParseSum(int pos)
{
	Result res = _ParseProduct(pos);
	while (!HasError() && scan_->HasNext()) {
		scan_->SetCurrentPointer(res.pos_);

		Token& tok = scan_->Next();
		int type = tok.GetType();
		if (type != Token::TK_PLUS && type != Token::TK_MINUS)
			break;

		Result tRes = _ParseProduct(scan_->GetCurrentPointer());
		if (res.IsString() || tRes.IsString()) {
			res.type_ = TYPE_STRING;
			res.valueString_ = res.GetString() + tRes.GetString();
		} else {
			if (tRes.type_ == TYPE_BOOLEAN)
				_RaiseError(L"Cannot add or subtract boolean values.");
			res.pos_ = tRes.pos_;
			if (type == Token::TK_PLUS) {
				res.valueReal_ += tRes.valueReal_;
			} else if (type == Token::TK_MINUS) {
				res.valueReal_ -= tRes.valueReal_;
			}
		}
	}
	return res;
}
TextParser::Result TextParser::_ParseProduct(int pos)
{
	Result res = _ParseTerm(pos);
	while (!HasError() && scan_->HasNext()) {
		scan_->SetCurrentPointer(res.pos_);
		Token& tok = scan_->Next();
		int type = tok.GetType();
		if (type != Token::TK_ASTERISK && type != Token::TK_SLASH)
			break;

		Result tRes = _ParseTerm(scan_->GetCurrentPointer());
		if (tRes.type_ == TYPE_BOOLEAN)
			_RaiseError(L"Cannot multiply or divide boolean values.");

		res.type_ = tRes.type_;
		res.pos_ = tRes.pos_;
		if (type == Token::TK_ASTERISK) {
			res.valueReal_ *= tRes.valueReal_;
		} else if (type == Token::TK_SLASH) {
			res.valueReal_ /= tRes.valueReal_;
		}
	}
	return res;
}

TextParser::Result TextParser::_ParseTerm(int pos)
{
	scan_->SetCurrentPointer(pos);
	Result res;
	Token& tok = scan_->Next();

	bool bMinus = false;
	bool bNot = false;
	int type = tok.GetType();
	if (type == Token::TK_PLUS || type == Token::TK_MINUS || type == Token::TK_EXCLAMATION) {
		if (type == Token::TK_MINUS)
			bMinus = true;
		if (type == Token::TK_EXCLAMATION)
			bNot = true;
		tok = scan_->Next();
	}

	if (tok.GetType() == Token::TK_OPENP) {
		res = _ParseComparison(scan_->GetCurrentPointer());
		scan_->SetCurrentPointer(res.pos_);
		tok = scan_->Next();
		if (tok.GetType() != Token::TK_CLOSEP)
			_RaiseError(L"Missing closing parenthesis");
	} else {
		int type = tok.GetType();
		if (type == Token::TK_INT || type == Token::TK_REAL) {
			res.valueReal_ = tok.GetReal();
			res.type_ = TYPE_REAL;
		} else if (type == Token::TK_ID) {
			Result tRes = _ParseIdentifer(scan_->GetCurrentPointer());
			res = tRes;
		} else if (type == Token::TK_STRING) {
			res.valueString_ = tok.GetString();
			res.type_ = TYPE_STRING;
		} else
			_RaiseError(StringUtility::Format(L"Invalid token: %s", tok.GetElement().c_str()));
	}

	if (bMinus) {
		if (res.type_ != TYPE_REAL)
			_RaiseError(L"Expected a number after the minus sign.");
		res.valueReal_ = -res.valueReal_;
	}
	if (bNot) {
		if (res.type_ != TYPE_BOOLEAN)
			_RaiseError(L"Expected a boolean value after negation.");
		res.valueBoolean_ = !res.valueBoolean_;
	}
	res.pos_ = scan_->GetCurrentPointer();
	return res;
}
TextParser::Result TextParser::_ParseIdentifer(int pos)
{
	Result res;
	res.pos_ = scan_->GetCurrentPointer();

	Token& tok = scan_->GetToken();
	std::wstring id = tok.GetElement();
	if (id == L"true") {
		res.type_ = TYPE_BOOLEAN;
		res.valueBoolean_ = true;
	} else if (id == L"false") {
		res.type_ = TYPE_BOOLEAN;
		res.valueBoolean_ = false;
	} else {
		_RaiseError(StringUtility::Format(L"Invalid identifier: %s", id.c_str()));
	}
	return res;
}

void TextParser::SetSource(std::string source)
{
	error_.clear();
	std::vector<char> buf;
	buf.resize(source.size() + 1);
	memcpy(&buf[0], source.c_str(), source.size() + 1);
	scan_ = new Scanner(buf);
	scan_->SetPermitSignNumber(false);
}
TextParser::Result TextParser::GetResult()
{
	if (scan_ == NULL)
		{ _RaiseError(L"Text has not been set."); return {}; }
	scan_->SetPointerBegin();
	Result res = _ParseComparison(scan_->GetCurrentPointer());
	if (scan_->HasNext())
		_RaiseError(StringUtility::Format(L"Invalid token: %s", scan_->GetToken().GetElement().c_str()));
	return res;
}
double TextParser::GetReal()
{
	if (scan_ == NULL)
		{ _RaiseError(L"Text has not been set."); return {}; }
	scan_->SetPointerBegin();
	Result res = _ParseSum(scan_->GetCurrentPointer());
	if (scan_->HasNext())
		_RaiseError(StringUtility::Format(L"Invalid token: %s", scan_->GetToken().GetElement().c_str()));
	return res.GetReal();
}

//================================================================
//Font
// const wchar_t* Font::GOTHIC  = L"標準ゴシック";
// const wchar_t* Font::MINCHOH = L"標準明朝";
const wchar_t* Font::GOTHIC = L"MS Gothic";
const wchar_t* Font::MINCHOH = L"MS Mincho";

Font::Font()
{
	hFont_ = NULL;
}
Font::~Font()
{
	this->Clear();
}
void Font::Clear()
{
	if (hFont_ != NULL) {
		::DeleteObject(hFont_);
		hFont_ = NULL;
		ZeroMemory(&info_, sizeof(LOGFONT));
	}
}
void Font::CreateFont(const wchar_t* type, int size, bool bBold, bool bItalic, bool bLine)
{
	LOGFONT fontInfo;

	lstrcpy(fontInfo.lfFaceName, type);
	fontInfo.lfWeight = (bBold == false) * FW_NORMAL + (bBold == TRUE) * FW_BOLD;
	fontInfo.lfEscapement = 0;
	fontInfo.lfWidth = 0;
	fontInfo.lfHeight = size;
	fontInfo.lfItalic = bItalic;
	fontInfo.lfUnderline = bLine;
	fontInfo.lfCharSet = ANSI_CHARSET;
	for (int i = 0; i < (int)wcslen(type); i++) {
		if (!(IsCharAlphaNumeric(type[i]) || type[i] == L' ' || type[i] == L'-')) {
			fontInfo.lfCharSet = SHIFTJIS_CHARSET;
			break;
		}
	}

	this->CreateFontIndirect(fontInfo);
}
void Font::CreateFontIndirect(const LOGFONT& fontInfo)
{
	if (hFont_ != NULL)
		this->Clear();
	hFont_ = ::CreateFontIndirect(&fontInfo);
	info_ = fontInfo;
}
