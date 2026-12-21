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
	std::size_t const len = ::strnlen(text.data(), text.size());
	return ConvertMultiToWide(std::string(text.data(), len), CP_UTF8);
}

//----------------------------------------------------------------
std::vector<std::string> StringUtility::Split(std::string str, std::string delim)
{
	std::vector<std::string> res;
	Split(str, delim, res);
	return res;
}
void StringUtility::Split(std::string str, std::string delim, std::vector<std::string>& res)
{
	//wcstok
	std::wstring wstr = StringUtility::ConvertMultiToWide(str);
	wchar_t* wsource = new wchar_t[wstr.size() + sizeof(wchar_t)];
	memcpy(wsource, wstr.c_str(), wstr.size() * sizeof(wchar_t));
	wsource[wstr.size()] = 0;
	std::wstring wdelim = StringUtility::ConvertMultiToWide(delim);

	wchar_t* pStr = NULL;
	wchar_t* cDelim = const_cast<wchar_t*>(wdelim.c_str());
	while ((pStr = wcstok(pStr == NULL ? wsource : NULL, cDelim)) != NULL) {
		//切り出した文字列を追加
		std::string s = StringUtility::ConvertWideToMulti(std::wstring(pStr));
		s = s.substr(0, s.size() - 1); //最後の\0を削除
		res.push_back(s);
	}
	delete[] wsource;
}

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
		i += IsDBCSLeadByteEx(Encoding::CP_SHIFT_JIS, static_cast<BYTE>(str[i])) ? 2 : 1;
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
{
	return atoi(s.c_str());
}
double StringUtility::ToDouble(std::string const& s)
{
	return atof(s.c_str());
}
std::string StringUtility::Replace(std::string& source, std::string pattern, std::string placement)
{
	std::string res = ReplaceAll(source, pattern, placement, 1);
	return res;
}
std::string StringUtility::ReplaceAll(const std::string& source, std::string pattern, std::string placement, int replaceCount, int start, int end)
{
	bool bDBCSLeadByteCheck = (pattern.size() == 1);
	std::string result;
	if (end == 0)
		end = source.size();
	std::string::size_type pos_before = 0;
	std::string::size_type pos = start;
	std::string::size_type len = pattern.size();

	int count = 0;
	while ((pos = source.find(pattern, pos)) != std::string::npos) {
		if (pos > 0) {
			char ch = source[pos - 1];
			if (bDBCSLeadByteCheck && IsDBCSLeadByteEx(Encoding::CP_SHIFT_JIS, ch)) {
				pos++;
				if (pos >= end)
					break;
				else
					continue;
			}
			if (pos >= end)
				break;
		}

		result.append(source, pos_before, pos - pos_before);
		result.append(placement);
		pos += len;
		pos_before = pos;

		count++;
		if (count >= replaceCount)
			break;
	}
	result.append(source, pos_before, source.size() - pos_before);
	return result;
}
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
{
	std::vector<std::wstring> res;
	Split(str, delim, res);
	return res;
}
void StringUtility::Split(std::wstring str, std::wstring delim, std::vector<std::wstring>& res)
{
	wchar_t* wsource = (wchar_t*)str.c_str();
	wchar_t* pStr = NULL;
	wchar_t* cDelim = const_cast<wchar_t*>(delim.c_str());
	while ((pStr = wcstok(pStr == NULL ? wsource : NULL, cDelim)) != NULL) {
		//切り出した文字列を追加
		std::wstring s = std::wstring(pStr);
		// s = s.substr(0, s.size() - 1);//最後の\0を削除
		res.push_back(s);
	}
}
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
{
	return _wtoi(s.c_str());
}
double StringUtility::ToDouble(std::wstring const& s)
{
	wchar_t* stopscan;
	return wcstod(s.c_str(), &stopscan);
	// return _wtof(s.c_str());
}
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
	if (type == ERROR_FILE_NOTFOUND) return L"Cannot open file";
	if (type == ERROR_PARSE) return L"Parse failed";
	if (type == ERROR_END_OF_FILE) return L"End of file error";
	return type == ERROR_OUTOFRANGE_INDEX ? L"Invalid index" : L"Unknown error";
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
	std::wstring res = GetErrorMessage(ERROR_PARSE);
	res += StringUtility::Format(L" path[%s] line[%d] msg[%s]", PathProperty::ReduceModuleDirectory(path).c_str(), line, what.c_str());
	return res;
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
//Scanner
Scanner::Scanner(char* str, int size)
{
	std::vector<char> buf;
	if (size > 0) buf.assign(str, str + size);
	init_buffer(buf);
}
Scanner::Scanner(std::string str)
{
	std::vector<char> buf(str.begin(), str.end());
	init_buffer(buf);
}
Scanner::Scanner(std::wstring wstr)
{
	std::vector<char> buf;
	auto const textSize = wstr.size() * sizeof(wchar_t);
	buf.resize(textSize + 4);
	memcpy(&buf[0], &Encoding::BOM_UTF16LE[0], 2);
	memcpy(&buf[2], wstr.c_str(), textSize + 2);
	init_buffer(buf);
}
Scanner::Scanner(std::vector<char>& buf)
{
	init_buffer(buf);
}
void Scanner::init_buffer(std::vector<char>& buf)
{
	bPermitSignNumber_ = true;
	token_.error_ = std::make_unique<std::wstring>();
	buffer_ = Encoding::ScriptBuffer(buf);
	if (buffer_.empty()) { buffer_.resize(2); _RaiseError(L"Invalid text encoding"); }
	typeEncoding_ = Encoding::UTF16LE;
	textStartPointer_ = 2;
	buffer_.resize(buffer_.size() + 2);
	SetPointerBegin();
}
Scanner::~Scanner()
{
}
wchar_t Scanner::_CurrentChar()
{
	wchar_t res = L'\0';
	if (typeEncoding_ == Encoding::UTF16LE) {
		if (pointer_ + 1 < buffer_.size())
			memcpy(&res,buffer_.data()+pointer_,sizeof res);
	} else {
		if (pointer_ < buffer_.size()) {
			char ch = buffer_[pointer_];
			res = ch;
		}
	}
	return res;
}

wchar_t Scanner::_NextChar()
{
	if (HasNext() == false) {
		Logger::WriteError(L"End of file error");

		int size = buffer_.size() - textStartPointer_;
		std::wstring source = GetString(textStartPointer_, size);
		std::wstring target = StringUtility::Format(L"Input text \r\n%s...", source.c_str());
		Logger::WriteError(target);

		int index = 1;
		for(auto const& tokenPos:listDebugToken_){
   auto element=GetString(tokenPos.start,tokenPos.end);
   if(tokenPos.type==Token::TK_STRING)element=StringUtility::ReplaceAll(element,L"\\\"",L"\"");
   Token token(tokenPos.type,element,tokenPos.start,tokenPos.end);
   std::wstring log = StringUtility::Format(L"  %2d token -> type=%2d, element=%s, start=%d, end=%d",
				index, token.GetType(), token.GetElement().c_str(), token.GetStartPointer(), token.GetEndPointer());
			Logger::WriteTop(log);
			index++;
		}

		_RaiseError(L"Scanner: End-of-file already reached.");
		return 0;
	}

	if (typeEncoding_ == Encoding::UTF16LE) {
		pointer_ += 2;
	} else {
		if (IsDBCSLeadByteEx(Encoding::CP_SHIFT_JIS, buffer_[pointer_])) {
			while (IsDBCSLeadByteEx(Encoding::CP_SHIFT_JIS, buffer_[pointer_]))
				pointer_ += 2;
		} else {
			pointer_++;
		}
	}

	wchar_t res = _CurrentChar();
	return res;
}
void Scanner::_SkipComment()
{
	while (true) {
		int posStart = pointer_;
		_SkipSpace();

		wchar_t ch = _CurrentChar();

		if (ch == L'/') { //コメントアウト処理
			int tPos = pointer_;
			ch = _NextChar();
			if (ch == L'/') { // "//"
				while (ch != L'\r' && ch != L'\n' && HasNext())
					ch = _NextChar();
			} else if (ch == L'*') { // "/*"-"*/"
				while (true) {
					ch = _NextChar();
					if (HasError()) return;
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
void Scanner::_SkipSpace()
{
	wchar_t ch = _CurrentChar();
	while (true) {
		if (ch != L' ' && ch != L'\t')
			break;
		ch = _NextChar();
	}
}
void Scanner::_RaiseError(std::wstring str)
{
	token_.fail(str);
}

Token& Scanner::GetToken()
{
	return token_;
}
Token& Scanner::Next(bool materialize)
{
	if (!HasNext()) {
		_RaiseError(L"Scanner::Next: End-of-file already reached.");
		token_.type_ = Token::TK_EOF;
		return token_;
	}

	_SkipComment();
	if (HasError()) { token_.type_ = Token::TK_EOF; return token_; }

	wchar_t ch = _CurrentChar();

	Token::Type type = Token::TK_UNKNOWN;
	int posStart = pointer_; //先頭を保存

	switch (ch) {
	case L'\0':
		type = Token::TK_EOF;
		break; //終端
	case L',':
		_NextChar();
		type = Token::TK_COMMA;
		break;
	case L'.':
		_NextChar();
		type = Token::TK_PERIOD;
		break;
	case L'=':
		_NextChar();
		type = Token::TK_EQUAL;
		break;
	case L'(':
		_NextChar();
		type = Token::TK_OPENP;
		break;
	case L')':
		_NextChar();
		type = Token::TK_CLOSEP;
		break;
	case L'[':
		_NextChar();
		type = Token::TK_OPENB;
		break;
	case L']':
		_NextChar();
		type = Token::TK_CLOSEB;
		break;
	case L'{':
		_NextChar();
		type = Token::TK_OPENC;
		break;
	case L'}':
		_NextChar();
		type = Token::TK_CLOSEC;
		break;
	case L'*':
		_NextChar();
		type = Token::TK_ASTERISK;
		break;
	case L'/':
		_NextChar();
		type = Token::TK_SLASH;
		break;
	case L':':
		_NextChar();
		type = Token::TK_COLON;
		break;
	case L';':
		_NextChar();
		type = Token::TK_SEMICOLON;
		break;
	case L'~':
		_NextChar();
		type = Token::TK_TILDE;
		break;
	case L'!':
		_NextChar();
		type = Token::TK_EXCLAMATION;
		break;
	case L'#':
		_NextChar();
		type = Token::TK_SHARP;
		break;
	case L'|':
		_NextChar();
		type = Token::TK_PIPE;
		break;
	case L'&':
		_NextChar();
		type = Token::TK_AMPERSAND;
		break;
	case L'<':
		_NextChar();
		type = Token::TK_LESS;
		break;
	case L'>':
		_NextChar();
		type = Token::TK_GREATER;
		break;

	case L'"': {
		ch = _NextChar(); //1つ進めて

		wchar_t pre = ch;
		while (ch) {
			if (ch == L'"' && pre != L'\\')
				break;
			pre = ch;
			ch = _NextChar(); //次のダブルクオーテーションまで進める
		}
		if (ch == L'"')
			_NextChar(); //ダブルクオーテーションだったら1つ進める
		else {
			std::wstring error = GetString(posStart, pointer_);
			std::wstring log = StringUtility::Format(L"Scanner::Next: End-of-file already reached. -> %s", error.c_str());
			pointer_ = posStart;
			_RaiseError(log);
			token_.type_ = Token::TK_EOF;
			return token_;
		}
		type = Token::TK_STRING;
		break;
	}

	case L'\r':
	case L'\n': //改行
		//改行がいつまでも続くようなのも1つの改行として扱う
		while (ch == L'\r' || ch == L'\n')
			ch = _NextChar();
		type = Token::TK_NEWLINE;
		break;

	case L'+':
	case L'-': {
		if (ch == L'+') {
			ch = _NextChar();
			type = Token::TK_PLUS;

		} else if (ch == L'-') {
			ch = _NextChar();
			type = Token::TK_MINUS;
		}

		if (!bPermitSignNumber_ || !(ch>=L'0' && ch<=L'9'))
			break; //次が数字でないなら抜ける
	}

	default: {
		if ((ch>=L'0' && ch<=L'9')) {
			//整数か実数
			while ((ch>=L'0' && ch<=L'9'))
				ch = _NextChar(); //数字だけの間ポインタを進める
			type = Token::TK_INT;
			if (ch == L'.') {
				//実数か整数かを調べる。小数点があったら実数
				ch = _NextChar();
				while ((ch>=L'0' && ch<=L'9'))
					ch = _NextChar(); //数字だけの間ポインタを進める
				type = Token::TK_REAL;
			}

			if (ch == L'E' || ch == L'e') {
				//1E-5みたいなケース
				ch = _NextChar();
				while ((ch>=L'0' && ch<=L'9') || ch == L'-')
					ch = _NextChar(); //数字だけの間ポインタを進める
				type = Token::TK_REAL;
			}

		} else if (((ch>=L'A' && ch<=L'Z') || (ch>=L'a' && ch<=L'z') || (ch>=128 && iswalpha(ch))) || ch == L'_' || ch >= 0x80) {
			//たぶん識別子
			while (((ch>=L'A' && ch<=L'Z') || (ch>=L'a' && ch<=L'z') || (ch>=128 && iswalpha(ch))) || (ch>=L'0' && ch<=L'9') || ch == L'_' || ch >= 0x80)
				ch = _NextChar(); //たぶん識別子な間ポインタを進める
			type = Token::TK_ID;
		} else {
			_NextChar();
			type = Token::TK_UNKNOWN;
		}

		break;
	}
	}

 token_.type_=type;
 token_.posStart_=posStart;
 token_.posEnd_=pointer_;
 auto& text=token_.element_;
 if(!materialize) {
  text.clear();
  return token_;
 }
 // The scanner normalizes all input to UTF-16LE. Reuse the token's
 // capacity rather than allocating and copying a string for every identifier.
 auto const bytes=static_cast<size_t>(pointer_-posStart);
 text.resize(bytes/sizeof(wchar_t));
 if(bytes)memcpy(text.data(),buffer_.data()+posStart,bytes);
 if(type==Token::TK_STRING)text=StringUtility::ReplaceAll(text,L"\\\"",L"\"");

	listDebugToken_.push_back({type,posStart,pointer_});

	return token_;
}
bool Scanner::HasNext()
{
	return !HasError() && pointer_ < buffer_.size() && _CurrentChar() != 0 && token_.GetType() != Token::TK_EOF;
}
void Scanner::CheckType(Token& tok, Token::Type type)
{
	if (tok.type_ != type) {
		std::wstring str = StringUtility::Format(L"CheckType error[%s]:", tok.element_.c_str());
		_RaiseError(str);
	}
}
void Scanner::CheckIdentifer(Token& tok, std::wstring id)
{
	if (tok.type_ != Token::TK_ID || tok.GetIdentifier() != id) {
		std::wstring str = StringUtility::Format(L"CheckID error[%s]:", tok.element_.c_str());
		_RaiseError(str);
	}
}
int Scanner::GetCurrentLine()
{
	if (buffer_.size() == 0)
		return 0;

	int line = 1;
	char* pbuf = &buffer_[0];
	char* ebuf = &buffer_[pointer_];
	while (true) {
		if (typeEncoding_ == Encoding::UTF16LE) {
			if (pbuf + 1 >= ebuf)
				break;
			wchar_t wch = (wchar_t&)*pbuf;
			if (wch == L'\n')
				line++;
			pbuf += 2;
		} else {
			if (pbuf >= ebuf)
				break;
			if (IsDBCSLeadByteEx(Encoding::CP_SHIFT_JIS, *pbuf)) {
				pbuf += 2;
			} else {
				if (*pbuf == '\n')
					line++;
				pbuf++;
			}
		}
	}
	return line;
}
int Scanner::GetCurrentPointer()
{
	return pointer_;
}
void Scanner::SetCurrentPointer(int pos)
{
	pointer_ = pos;
}
void Scanner::SetPointerBegin()
{
	pointer_ = textStartPointer_;
}
std::wstring Scanner::GetString(int start, int end)
{
	if (start < 0 || end < start || end > buffer_.size()) { _RaiseError(L"Invalid text range"); return {}; }
	std::wstring res;
	if (typeEncoding_ == Encoding::UTF16LE) {
		wchar_t* pPosStart = (wchar_t*)&buffer_[start];
		wchar_t* pPosEnd = (wchar_t*)&buffer_[end];
		res = std::wstring(pPosStart, pPosEnd);
	} else {
		char* pPosStart = &buffer_[start];
		char* pPosEnd = &buffer_[end];
		std::string str = std::string(pPosStart, pPosEnd);
		res = StringUtility::ConvertMultiToWide(str);
	}
	return res;
}
bool Scanner::CompareMemory(int start, int end, const char* data)
{
	if (end >= buffer_.size())
		return false;

	int bufSize = end - start;
	bool res = memcmp(&buffer_[start], data, bufSize) == 0;
	return res;
}

//Token
std::wstring& Token::GetIdentifier()
{
	if (type_ != TK_ID) {
		fail(L"Token::GetIdentifier: Incorrect token type");
	}
	return element_;
}
std::wstring Token::GetString()
{
	if (type_ != TK_STRING || element_.size() < 2) {
		fail(L"Token::GetString: Incorrect token type");
		return {};
	}
	return element_.substr(1, element_.size() - 2);
}
int Token::GetInteger()
{
	if (type_ != TK_INT) {
		fail(L"Token::GetInterger: Incorrect token type");
		return {};
	}
	return StringUtility::ToInteger(element_);
}
double Token::GetReal()
{
	if (type_ != TK_REAL && type_ != TK_INT) {
		fail(L"Token::GetReal: Incorrect token type");
		return {};
	}
	return StringUtility::ToDouble(element_);
}
bool Token::GetBoolean()
{
	bool res = false;
	if (type_ == TK_REAL && type_ == TK_INT) {
		res = GetReal() == 1;
	} else {
		res = element_ == L"true";
	}
	return res;
}

std::string Token::GetElementA()
{
	std::wstring wstr = GetElement();
	std::string res = StringUtility::ConvertWideToMulti(wstr);
	return res;
}
std::string Token::GetStringA()
{
	std::wstring wstr = GetString();
	std::string res = StringUtility::ConvertWideToMulti(wstr);
	return res;
}
std::string Token::GetIdentifierA()
{
	std::wstring wstr = GetIdentifier();
	std::string res = StringUtility::ConvertWideToMulti(wstr);
	return res;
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

namespace gstd::path_detail {
Parts split_path(std::wstring_view path) noexcept
{
	auto p = engine::vfs::split_path(path);
	return {p.drive, p.dir, p.name, p.ext};
}
std::wstring module_path()
{
	return engine::vfs::module_path();
}
std::wstring canonicalize_path(std::wstring_view path)
{
	return engine::vfs::canonicalize_path(path);
}
}
