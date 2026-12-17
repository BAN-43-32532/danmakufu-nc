#include "Order.hpp"
#include <algorithm>
#include "FrameProfile.hpp"
#include <memory>
#include <cstring>
#include "Script.hpp"
#include "GstdUtility.hpp"

#include <cassert>
#include <cctype>
#include <clocale>
#include <cmath>
#include <cstdio>
#include <vector>
#include <unordered_map>
#include <windows.h>
#include <string_view>
import dnh.engine.math;
import dnh.engine.unicode;

using namespace gstd;

std::string gstd::to_mbcs(std::wstring const& s)
{
	std::string result = StringUtility::ConvertWideToMulti(s);
	// int len = std::wcstombs(NULL, s.c_str(), s.size());
	// if (len < 0)
	// 	return "(BAD-DATA)";
	// char * buffer = new char[len + 1];
	// std::wcstombs(buffer, s.c_str(), len);
	// std::string result(buffer, len);
	// delete[] buffer;
	return result;
}

std::wstring gstd::to_wide(std::string const& s)
{
	std::wstring result = StringUtility::ConvertMultiToWide(s);
	// int len = std::mbstowcs(NULL, s.c_str(), s.size());
	// wchar_t * buffer = new wchar_t[len + 1];
	// std::mbstowcs(buffer, s.c_str(), len);
	// std::wstring result(buffer, len);
	// delete[] buffer;
	return result;
}

double fmod2(double i, double j)
{
	if (j < 0) {
		// return (i < 0) ? -(-i % -j) : (i % -j) + j;
		return (i < 0) ? -fmod(-i, -j) : fmod(i, -j) + j;
	} else {
		// return (i < 0) ? -(-i % j) + j : i % j;
		return (i < 0) ? -fmod(-i, j) + j : fmod(i, j);
	}
}

/* value */

value::value(type_data* t, std::wstring const& v): cell_(Cell::string(t, v)) {}

double value::array_number() const {
  return get_type()->get_element()->get_kind() == type_data::tk_char ? std::atof(to_mbcs(as_string()).c_str()) : 0.;
}

char32_t value::as_char() const {
  switch (cell_.kind()) {
  case Kind::real     : return number() >= 0 && number() < 4294967296. ? static_cast<char32_t>(number()) : U'\0';
  case Kind::boolean  : return cell_.scalar() ? U'1' : U'0';
  case Kind::character: return static_cast<char32_t>(cell_.scalar());
  default             : return U'\0';
  }
}

std::wstring value::as_string() const {
  std::wstring result;
  switch (cell_.kind()) {
  case Kind::real     : return StringUtility::Format(L"%f", number());
  case Kind::character: engine::text::append_point(result, as_char()); return result;
  case Kind::boolean  : return as_boolean() ? L"true" : L"false";
  case Kind::array:
    if (get_type()->get_element()->get_kind() == type_data::tk_char) {
      result.reserve(cell_.size());
      if (auto cps = points(); !cps.empty()) {
        for (char32_t cp: cps) {
          if (cp <= 0xffff) result.push_back(static_cast<wchar_t>(cp));
          else engine::text::append_point(result, cp);
        }
        return result;
      }
      for (unsigned i = 0; i < length_as_array(); ++i) engine::text::append_point(result, index_as_array(i).as_char());
      return result;
    }
    result = L"[";
    for (unsigned i = 0; i < length_as_array(); ++i) {
      if (i) result += L",";
      result += index_as_array(i).as_string();
    }
    return result + L"]";
  default: return L"(VOID)";
  }
}

/* parser_error */

class parser_error : public gstd::wexception {
public:
	parser_error(std::wstring const& the_message)
		: gstd::wexception(the_message)
	{
	}
};

/* lexical analyzer */

enum token_kind {
	tk_end,
	tk_invalid,
	tk_word,
	tk_real,
	tk_char,
	tk_string,
	tk_open_par,
	tk_close_par,
	tk_open_bra,
	tk_close_bra,
	tk_open_cur,
	tk_close_cur,
	tk_open_abs,
	tk_close_abs,
	tk_comma,
	tk_semicolon,
	tk_tilde,
	tk_assign,
	tk_plus,
	tk_minus,
	tk_inc,
	tk_dec,
	tk_asterisk,
	tk_slash,
	tk_percent,
	tk_caret,
	tk_e,
	tk_g,
	tk_ge,
	tk_l,
	tk_le,
	tk_ne,
	tk_exclamation,
	tk_ampersand,
	tk_and_then,
	tk_vertical,
	tk_or_else,
	tk_at,
	tk_add_assign,
	tk_subtract_assign,
	tk_multiply_assign,
	tk_divide_assign,
	tk_remainder_assign,
	tk_power_assign,
	tk_range,
	tk_ALTERNATIVE,
	tk_ASCENT,
	tk_BREAK,
	tk_CASE,
	tk_DESCENT,
	tk_ELSE,
	tk_FUNCTION,
	tk_IF,
	tk_IN,
	tk_LET,
	tk_LOCAL,
	tk_LOOP,
	tk_OTHERS,
	tk_REAL,
	tk_RETURN,
	tk_SUB,
	tk_TASK,
	tk_TIMES,
	tk_WHILE,
	tk_YIELD,
};

namespace gstd { class parser; }
class scanner {
 friend class gstd::parser;
public:
	token_kind next;
	std::string word;
	double real_value;
	char32_t char_value{};
	std::wstring string_value;
	int line;

	scanner(char const* source, char const* end)
		: current(source)
		, line(1)
	{
		endPoint = end;
		encoding = Encoding::SHIFT_JIS;
		if (source != end && end-source>=2 && Encoding::IsUtf16Le(source, 2)) {
			encoding = Encoding::UTF16LE;

			int bomSize = Encoding::GetBomSize(source, 2);
			current += bomSize;
		}

	}

	scanner(scanner const& source)
		: encoding(source.encoding)
		, current(source.current)
		, endPoint(source.endPoint)
		, next(source.next)
		, word(source.word)
		, line(source.line)
	{
	}

	void skip();
	void advance();
  void nested_token();

	void AddLog(wchar_t* data);

private:
	int encoding;
	char const* current;
	char const* endPoint;

	inline wchar_t current_char();
	inline wchar_t index_from_current_char(int index);
	inline wchar_t next_char();
};

wchar_t scanner::current_char()
{
 return index_from_current_char(0);
}
wchar_t scanner::index_from_current_char(int index)
{
 auto const units=encoding==Encoding::UTF16LE?2:1;
 if (current==endPoint || index >= (endPoint-current)/units)return 0;
 if(units==1)return current[index];
 wchar_t result;
 std::memcpy(&result,current+index*2,sizeof result);
 return result;
}
wchar_t scanner::next_char()
{
 if(current!=endPoint)current+=std::min<std::ptrdiff_t>(endPoint-current,encoding==Encoding::UTF16LE?2:1);
 return current_char();
}

void scanner::skip()
{
	//空白を飛ばす
	wchar_t ch1 = current_char();
	wchar_t ch2 = index_from_current_char(1);
	while (ch1 == '\r' || ch1 == '\n' || ch1 == L'\t' || ch1 == L' '
		|| ch1 == L'#' || (ch1 == L'/' && (ch2 == L'/' || ch2 == L'*'))) {
		//コメントを飛ばす
		if (ch1 == L'#' || (ch1 == L'/' && (ch2 == L'/' || ch2 == L'*'))) {
			if (ch1 == L'#' || ch2 == L'/') {
				do {
					ch1 = next_char();
				} while (ch1 && ch1 != L'\r' && ch1 != L'\n');
			} else {
				next_char();
				ch1 = next_char();
				ch2 = index_from_current_char(1);
				while (ch1 != L'*' || ch2 != L'/') {
     if (!ch1) throw parser_error(L"Unterminated comment");
					if (ch1 == L'\n')
						++line;
					ch1 = next_char();
					ch2 = index_from_current_char(1);
				}
				ch1 = next_char();
				ch1 = next_char();
			}
		} else if (ch1 == L'\n') {
			++line;
			ch1 = next_char();
		} else
			ch1 = next_char();
		ch2 = index_from_current_char(1);
	}
}

void scanner::AddLog(wchar_t* data)
{
	wchar_t* pStart = (wchar_t*)current;
	wchar_t* pEnd = (wchar_t*)(current + min(16, endPoint - current));
	std::wstring wstr = std::wstring(pStart, pEnd);
	// Logger::WriteTop(StringUtility::Format(L"%s current=%d, endPoint=%d, val=%d, ch=%s", data, pStart, endPoint, (wchar_t)*current, wstr.c_str()));
}

void scanner::nested_token() {
  if (encoding == Encoding::UTF16LE) {
    while (endPoint - current >= 2) {
      wchar_t ch;
      std::memcpy(&ch, current, sizeof ch);
      switch (ch) {
      case 0: case L'{': case L'}': case L'#': case L'/':
      case L'\\': case L'\'': case L'"': case L'\n':
        return advance();
      default: current += 2; break;
      }
    }
  }
  advance();
}

void scanner::advance()
{
	skip();

	wchar_t ch = current_char();
	if (ch == L'\0' || current >= endPoint) {
		next = tk_end;
		return;
	}

	switch (ch) {
	case L'[':
		next = tk_open_bra;
		ch = next_char();
		break;
	case L']':
		next = tk_close_bra;
		ch = next_char();
		break;
	case L'(':
		next = tk_open_par;
		ch = next_char();
		if (ch == L'|') {
			next = tk_open_abs;
			ch = next_char();
		}
		break;
	case L')':
		next = tk_close_par;
		ch = next_char();
		break;
	case L'{':
		next = tk_open_cur;
		ch = next_char();
		break;
	case L'}':
		next = tk_close_cur;
		ch = next_char();
		break;
	case L'@':
		next = tk_at;
		ch = next_char();
		break;
	case L',':
		next = tk_comma;
		ch = next_char();
		break;
	case L';':
		next = tk_semicolon;
		ch = next_char();
		break;
	case L'~':
		next = tk_tilde;
		ch = next_char();
		break;
	case L'*':
		next = tk_asterisk;
		ch = next_char();
		if (ch == L'=') {
			next = tk_multiply_assign;
			ch = next_char();
		}
		break;
	case L'/':
		next = tk_slash;
		ch = next_char();
		if (ch == L'=') {
			next = tk_divide_assign;
			ch = next_char();
		}
		break;
	case L'%':
		next = tk_percent;
		ch = next_char();
		if (ch == L'=') {
			next = tk_remainder_assign;
			ch = next_char();
		}
		break;
	case L'^':
		next = tk_caret;
		ch = next_char();
		if (ch == L'=') {
			next = tk_power_assign;
			ch = next_char();
		}
		break;
	case L'=':
		next = tk_assign;
		ch = next_char();
		if (ch == L'=') {
			next = tk_e;
			ch = next_char();
		}
		break;
	case L'>':
		next = tk_g;
		ch = next_char();
		if (ch == L'=') {
			next = tk_ge;
			ch = next_char();
		}
		break;
	case L'<':
		next = tk_l;
		ch = next_char();
		if (ch == L'=') {
			next = tk_le;
			ch = next_char();
		}
		break;
	case L'!':
		next = tk_exclamation;
		ch = next_char();
		if (ch == L'=') {
			next = tk_ne;
			ch = next_char();
		}
		break;
	case L'+':
		next = tk_plus;
		ch = next_char();
		if (ch == L'+') {
			next = tk_inc;
			ch = next_char();
		} else if (ch == L'=') {
			next = tk_add_assign;
			ch = next_char();
		}
		break;
	case L'-':
		next = tk_minus;
		ch = next_char();
		if (ch == L'-') {
			next = tk_dec;
			ch = next_char();
		} else if (ch == L'=') {
			next = tk_subtract_assign;
			ch = next_char();
		}
		break;
	case L'&':
		next = tk_ampersand;
		ch = next_char();
		if (ch == L'&') {
			next = tk_and_then;
			ch = next_char();
		}
		break;
	case L'|':
		next = tk_vertical;
		ch = next_char();
		if (ch == L'|') {
			next = tk_or_else;
			ch = next_char();
		} else if (ch == L')') {
			next = tk_close_abs;
			ch = next_char();
		}
		break;
	case L'.':
		ch = next_char();
		if (ch == L'.') {
			next = tk_range;
			ch = next_char();
		} else {
			std::wstring error;
			error += L"It's script does not allow to alone period\r\n";
			error += L"(単独のピリオドはこのスクリプトでは使いません)";
			throw parser_error(error);
		}
		break;

	case L'\'':
	case L'\"': {
		wchar_t q = current_char();
		next = (q == L'\"') ? tk_string : tk_char;
		ch = next_char();
		wchar_t pre = next;
		if (encoding == Encoding::UTF16LE) {
			std::wstring s;
			while (true) {
				if (!ch) throw parser_error(L"Unterminated string literal");
				if (ch == q && pre != L'\\')
					break;

				if (ch == L'\\') {
					if (pre == L'\\')
						s += ch;
				} else {
					s += ch;
				}

				pre = ch;
				ch = next_char();
			}
			ch = next_char();
			string_value = s;
		} else {
			std::string s;
			while (true) {
				if (!ch) throw parser_error(L"Unterminated string literal");
				if (ch == q && pre != L'\\')
					break;

				if (ch == L'\\') {
					if (pre == L'\\')
						s += *current;
				} else {
					s += *current;
				}

				pre = ch;

				if (IsDBCSLeadByteEx(Encoding::CP_SHIFT_JIS, ch)) {
					ch = next_char();
					s += ch;
				}
				ch = next_char();
			}
			ch = next_char();
			string_value = to_wide(s);
		}

		if (q == L'\'') {
			std::wstring_view rest(string_value);
			char_value = engine::text::take_point(rest);
			if (!rest.empty() || !engine::text::scalar(char_value))
				throw parser_error(L"文字型の値の長さは1だけです");
		}
	} break;
	case L'\\': {
		ch = next_char();
		next = tk_char;
		wchar_t c = ch;
		ch = next_char();
		switch (c) {
		case L'0':
			char_value = L'\0';
			break;
		case L'n':
			char_value = L'\n';
			break;
		case L'r':
			char_value = L'\r';
			break;
		case L't':
			char_value = L'\t';
			break;
		case L'x':
			char_value = 0;
			while (std::isxdigit(ch)) {
				char_value = char_value * 16 + (ch >= L'a') ? ch - L'a' + 10 : (ch >= L'A') ? ch - L'A' + 10 : ch - L'0';
				ch = next_char();
			}
			break;
		default: {
			std::wstring error;
			error += L"There is a strange character.\r\n";
			error += L"特殊文字が変です(「\"...\"」を忘れていませんか)";
			throw parser_error(error);
		}
		}
	} break;
	default:
		if ((ch>=L'0' && ch<=L'9')) {
			next = tk_real;
			real_value = 0.0;
			do {
				real_value = real_value * 10. + (ch - L'0');
				ch = next_char();
			} while ((ch>=L'0' && ch<=L'9'));

			wchar_t ch2 = index_from_current_char(1);
			if (ch == L'.' && std::iswdigit(ch2)) {
				ch = next_char();
				double d = 1;
				while ((ch>=L'0' && ch<=L'9')) {
					d = d / 10;
					real_value = real_value + d * (ch - L'0');
					ch = next_char();
				}
			}
		} else if (((ch>=L'A' && ch<=L'Z') || (ch>=L'a' && ch<=L'z') || (ch>=128 && std::iswalpha(ch))) || ch == L'_') {
			next = tk_word;
			if (encoding == Encoding::UTF16LE) {
				word = "";
				do {
					word += (char)ch;
					ch = next_char();
				} while (((ch>=L'A' && ch<=L'Z') || (ch>=L'a' && ch<=L'z') || (ch>=128 && std::iswalpha(ch))) || ch == '_' || (ch>=L'0' && ch<=L'9'));
			} else {
				char* pStart = (char*)current;
				char* pEnd = pStart;
				do {
					ch = next_char();
					pEnd = (char*)current;
				} while (((ch>=L'A' && ch<=L'Z') || (ch>=L'a' && ch<=L'z') || (ch>=128 && std::iswalpha(ch))) || ch == '_' || (ch>=L'0' && ch<=L'9'));
				word.assign(pStart, pEnd);
			}

      switch (word.size()) {
      case 2:
        if (word == "if") { next = tk_IF; break; }
        if (word == "in") { next = tk_IN; break; }
        break;
      case 3:
        if (word == "let") { next = tk_LET; break; }
        if (word == "sub") { next = tk_SUB; break; }
        if (word == "var") { next = tk_LET; break; }
        break;
      case 4:
        if (word == "case") { next = tk_CASE; break; }
        if (word == "else") { next = tk_ELSE; break; }
        if (word == "loop") { next = tk_LOOP; break; }
        if (word == "real") { next = tk_REAL; break; }
        if (word == "task") { next = tk_TASK; break; }
        break;
      case 5:
        if (word == "break") { next = tk_BREAK; break; }
        if (word == "local") { next = tk_LOCAL; break; }
        if (word == "times") { next = tk_TIMES; break; }
        if (word == "while") { next = tk_WHILE; break; }
        if (word == "yield") { next = tk_YIELD; break; }
        break;
      case 6:
        if (word == "ascent") { next = tk_ASCENT; break; }
        if (word == "others") { next = tk_OTHERS; break; }
        if (word == "return") { next = tk_RETURN; break; }
        break;
      case 7:
        if (word == "descent") { next = tk_DESCENT; break; }
        break;
      case 8:
        if (word == "function") { next = tk_FUNCTION; break; }
        break;
      case 11:
        if (word == "alternative") { next = tk_ALTERNATIVE; break; }
        break;
      default: break;
      }
		} else {
			next = tk_invalid;
		}
	}
}

/* operations */

value add(script_machine* machine, int argc, value const* argv)
{
	assert(argc == 2);
	if (argv[0].get_type()->get_kind() == type_data::tk_array) {
		if (argv[0].get_type() != argv[1].get_type()) {
			std::wstring error;
			error += L"variable type mismatch\r\n";
			error += L"(型が一致しません)";
			machine->raise_error(error);
			return value();
		}
		if (argv[0].length_as_array() != argv[1].length_as_array()) {
			std::wstring error;
			error += L"array length mismatch\r\n";
			error += L"(長さが一致しません)";
			machine->raise_error(error);
			return value();
		}
		value result;
		for (unsigned i = 0; i < argv[1].length_as_array(); ++i) {
			value v[2];
			v[0] = argv[0].index_as_array(i);
			v[1] = argv[1].index_as_array(i);
			result.append(argv[1].get_type(), add(machine, 2, v));
		}
		return result;
	} else
		return value(machine->get_engine()->get_real_type(), argv[0].as_real() + argv[1].as_real());
}

value subtract(script_machine* machine, int argc, value const* argv)
{
	assert(argc == 2);
	if (argv[0].get_type()->get_kind() == type_data::tk_array) {
		if (argv[0].get_type() != argv[1].get_type()) {
			std::wstring error;
			error += L"variable type mismatch\r\n";
			error += L"(型が一致しません)";
			machine->raise_error(error);
			return value();
		}
		if (argv[0].length_as_array() != argv[1].length_as_array()) {
			std::wstring error;
			error += L"array length mismatch\r\n";
			error += L"(長さが一致しません)";
			machine->raise_error(error);
			return value();
		}
		value result;
		for (unsigned i = 0; i < argv[1].length_as_array(); ++i) {
			value v[2];
			v[0] = argv[0].index_as_array(i);
			v[1] = argv[1].index_as_array(i);
			result.append(argv[1].get_type(), subtract(machine, 2, v));
		}
		return result;
	} else
		return value(machine->get_engine()->get_real_type(), argv[0].as_real() - argv[1].as_real());
}

#ifdef __BORLANDC__
#pragma argsused
#endif
value multiply(script_machine* machine, int argc, value const* argv)
{
	return value(machine->get_engine()->get_real_type(), argv[0].as_real() * argv[1].as_real());
}

#ifdef __BORLANDC__
#pragma argsused
#endif
value divide(script_machine* machine, int argc, value const* argv)
{
	return value(machine->get_engine()->get_real_type(), argv[0].as_real() / argv[1].as_real());
}

#ifdef __BORLANDC__
#pragma argsused
#endif
value remainder(script_machine* machine, int argc, value const* argv)
{
	double x = argv[0].as_real();
	double y = argv[1].as_real();
	return value(machine->get_engine()->get_real_type(), fmod2(x, y));
}

#ifdef __BORLANDC__
#pragma argsused
#endif
value modc(script_machine* machine, int argc, value const* argv)
{
	double x = argv[0].as_real();
	double y = argv[1].as_real();
	return value(machine->get_engine()->get_real_type(), fmod(x, y));
}

#ifdef __BORLANDC__
#pragma argsused
#endif
value negative(script_machine* machine, int argc, value const* argv)
{
	return value(machine->get_engine()->get_real_type(), -argv[0].as_real());
}

#ifdef __BORLANDC__
#pragma argsused
#endif
value power(script_machine* machine, int argc, value const* argv)
{
	return value(machine->get_engine()->get_real_type(), ::engine::math::pow(argv[0].as_real(), argv[1].as_real()));
}

#ifdef __BORLANDC__
#pragma argsused
#endif
value compare(script_machine* machine, int argc, value const* argv)
{
	if (argv[0].get_type() == argv[1].get_type()) {
		int r = 0;

		switch (argv[0].get_type()->get_kind()) {
		case type_data::tk_real: {
			double a = argv[0].as_real();
			double b = argv[1].as_real();
			r = (a == b) ? 0 : (a < b) ? -1 : 1;
		} break;

		case type_data::tk_char: {
			char32_t a = argv[0].as_char();
			char32_t b = argv[1].as_char();
			r = (a == b) ? 0 : (a < b) ? -1 : 1;
		} break;

		case type_data::tk_boolean: {
			bool a = argv[0].as_boolean();
			bool b = argv[1].as_boolean();
			r = (a == b) ? 0 : (a < b) ? -1 : 1;
		} break;

		case type_data::tk_array: {
            auto const left = argv[0].points(), right = argv[1].points();
            if (!left.empty() && !right.empty()) {
              r = left == right ? 0 : left < right ? -1 : 1;
              break;
            }
			for (unsigned i = 0; i < argv[0].length_as_array(); ++i) {
				if (i >= argv[1].length_as_array()) {
					r = +1; //"123" > "12"
					break;
				}

				value v[2];
				v[0] = argv[0].index_as_array(i);
				v[1] = argv[1].index_as_array(i);
				r = compare(machine, 2, v).as_real();
				if (r != 0)
					break;
			}
			if (r == 0 && argv[0].length_as_array() < argv[1].length_as_array()) {
				r = -1; //"12" < "123"
			}
		} break;

		default:
			assert(false);
		}
		return value(machine->get_engine()->get_real_type(), static_cast<double>(r));
	} else {
		std::wstring error;
		error += L"Variables of different types are being compared\r\n";
		error += L"(型が違う値同士を比較しようとしました)";
		machine->raise_error(error);
		return value();
	}
}

value predecessor(script_machine* machine, int argc, value const* argv)
{
	assert(argc == 1);
	assert(argv[0].has_data());
	switch (argv[0].get_type()->get_kind()) {
	case type_data::tk_real:
		return value(argv[0].get_type(), argv[0].as_real() - 1);
	case type_data::tk_char: {
		char32_t c = argv[0].as_char();
		--c;
		return value(argv[0].get_type(), c);
	}
	case type_data::tk_boolean:
		return value(argv[0].get_type(), false);
	default:
		std::wstring error;
		error += L"This variables does not allow predecessor\r\n";
		error += L"(この型の値にpredecessorは使えません)";
		machine->raise_error(error);
		return value();
	}
}

value successor(script_machine* machine, int argc, value const* argv)
{
	assert(argc == 1);
	assert(argv[0].has_data());
	switch (argv[0].get_type()->get_kind()) {
	case type_data::tk_real:
		return value(argv[0].get_type(), argv[0].as_real() + 1);

	case type_data::tk_char: {
		char32_t c = argv[0].as_char();
		++c;
		return value(argv[0].get_type(), c);
	}
	case type_data::tk_boolean:
		return value(argv[0].get_type(), true);
	default: {
		std::wstring error;
		error += L"This variables does not allow successor\r\n";
		error += L"(この型の値にpredecessorは使えません)";
		machine->raise_error(error);
		return value();
	}
	}
}

#ifdef __BORLANDC__
#pragma argsused
#endif
value true_(script_machine* machine, int argc, value const* argv)
{
	return value(machine->get_engine()->get_boolean_type(), true);
}

#ifdef __BORLANDC__
#pragma argsused
#endif
value false_(script_machine* machine, int argc, value const* argv)
{
	return value(machine->get_engine()->get_boolean_type(), false);
}

#ifdef __BORLANDC__
#pragma argsused
#endif
value not_(script_machine* machine, int argc, value const* argv)
{
	return value(machine->get_engine()->get_boolean_type(), !argv[0].as_boolean());
}

value length(script_machine* machine, int argc, value const* argv)
{
	assert(argc == 1);
	if(!argv[0].has_data() || argv[0].get_type()->get_kind()!=type_data::tk_array){
  machine->raise_error(L"length requires an array");
  return value();
 }
 return value(machine->get_engine()->get_real_type(), static_cast<double>(argv[0].length_as_array()));
}

value index(script_machine* machine, int argc, value const* argv)
{
	assert(argc == 2);

	if (argv[0].get_type()->get_kind() != type_data::tk_array) {
		std::wstring error;
		error += L"This variables does not allow to array index operation.\r\n";
		error += L"(配列以外にindexを使いました)";
		machine->raise_error(error);
		return value();
	}

	double index = argv[1].as_real();

	if (!std::isfinite(index) || index != std::trunc(index)) {
		std::wstring error;
		error += L"Array index access does not allow to period.\r\n";
		error += L"(小数点以下があります)";
		machine->raise_error(error);
		return value();
	}

	if (index < 0 || index >= argv[0].length_as_array()) {
		std::wstring error;
		error += L"Array index out of bounds.\r\n";
		error += L"(配列のサイズを超えています)";
		machine->raise_error(error);
		return value();
	}

	value const& result = argv[0].index_as_array(index);
	return result;
}

value index_writable(script_machine* machine, int argc, value const* argv)
{
	assert(argc == 2);

	if (argv[0].get_type()->get_kind() != type_data::tk_array) {
		std::wstring error;
		error += L"This variables does not allow to array index operation.\r\n";
		error += L"(配列以外にindex!を使いました)";
		machine->raise_error(error);
		return value();
	}

	double index = argv[1].as_real();

	if (!std::isfinite(index) || index != std::trunc(index)) {
		std::wstring error;
		error += L"Array index access does not allow to period.\r\n";
		error += L"(小数点以下があります)";
		machine->raise_error(error);
		return value();
	}

	if (index < 0 || index >= argv[0].length_as_array()) {
		std::wstring error;
		error += L"Array index out of bounds.\r\n";
		error += L"(配列のサイズを超えています)";
		machine->raise_error(error);
		return value();
	}

	return argv[0].index_as_array(static_cast<unsigned>(index));
}

value slice(script_machine* machine, int argc, value const* argv)
{
	assert(argc == 3);

	if (argv[0].get_type()->get_kind() != type_data::tk_array) {
		std::wstring error;
		error += L"This variables does not allow to array slice operation.\r\n";
		error += L"(配列以外にindexを使いました)";
		machine->raise_error(error);
		return value();
	}

	double index_1 = argv[1].as_real();

	if (index_1 != static_cast<int>(index_1)) {
		std::wstring error;
		error += L"Array slicing does not allow to period.\r\n";
		error += L"(開始位置に小数点以下があります)";
		machine->raise_error(error);
		return value();
	}

	double index_2 = argv[2].as_real();

	if (index_2 != static_cast<int>(index_2)) {
		std::wstring error;
		error += L"Array slicing does not allow to period.\r\n";
		error += L"(終端位置に小数点以下があります)";
		machine->raise_error(error);
		return value();
	}

	if (index_1 < 0 || index_1 > index_2 || index_2 > argv[0].length_as_array()) {
		std::wstring error;
		error += L"Array index out of bounds.\r\n";
		error += L"(配列のサイズを超えています)";
		machine->raise_error(error);
		return value();
	}

	value result(argv[0].get_type(), std::wstring());

	for (int i = index_1; i < index_2; ++i) {
		result.append(result.get_type(), argv[0].index_as_array(i));
	}

	return result;
}

value erase(script_machine* machine, int argc, value const* argv)
{
	assert(argc == 2);

	if (argv[0].get_type()->get_kind() != type_data::tk_array) {
		std::wstring error;
		error += L"This variables does not allow to array erase operation.\r\n";
		error += L"(配列以外にeraseを使いました)";
		machine->raise_error(error);
		return value();
	}

	double index_1 = argv[1].as_real();
	double length = argv[0].length_as_array();

	if (index_1 != static_cast<int>(index_1)) {
		std::wstring error;
		error += L"Array erasing does not allow to period.\r\n";
		error += L"(削除位置に小数点以下があります)";
		machine->raise_error(error);
		return value();
	}

	if (index_1 < 0 || index_1 >= argv[0].length_as_array()) {
		std::wstring error;
		error += L"Array index out of bounds.\r\n";
		error += L"(配列のサイズを超えています)";
		machine->raise_error(error);
		return value();
	}

	value result(argv[0].get_type(), std::wstring());

	for (int i = 0; i < index_1; ++i) {
		result.append(result.get_type(), argv[0].index_as_array(i));
	}
	for (int i = index_1 + 1; i < length; ++i) {
		result.append(result.get_type(), argv[0].index_as_array(i));
	}
	return result;
}

#ifdef __BORLANDC__
#pragma argsused
#endif
value append(script_machine* machine, int argc, value const* argv)
{
	assert(argc == 2);

	if (argv[0].get_type()->get_kind() != type_data::tk_array) {
		std::wstring error;
		error += L"This variables does not allow to array append operation.\r\n";
		error += L"(配列以外にappendを使いました)";
		machine->raise_error(error);
		return value();
	}

	if (argv[0].length_as_array() > 0 && argv[0].get_type()->get_element() != argv[1].get_type()) {
		std::wstring error;
		error += L"variable type mismatch\r\n";
		error += L"(型が一致しません)";
		machine->raise_error(error);
		return value();
	}

	value result = argv[0];
	result.append(machine->get_engine()->get_array_type(argv[1].get_type()), argv[1]);
	return result;
}

#ifdef __BORLANDC__
#pragma argsused
#endif
value concatenate(script_machine* machine, int argc, value const* argv)
{
	assert(argc == 2);

	if (argv[0].get_type()->get_kind() != type_data::tk_array || argv[1].get_type()->get_kind() != type_data::tk_array) {
		std::wstring error;
		error += L"This variables does not allow to array concatenate operation.\r\n";
		error += L"(配列以外にconcatenateを使いました)";
		machine->raise_error(error);
		return value();
	}

	if (argv[0].length_as_array() > 0 && argv[1].length_as_array() > 0 && argv[0].get_type() != argv[1].get_type()) {
		std::wstring error;
		error += L"variable type mismatch\r\n";
		error += L"(型が一致しません)";
		machine->raise_error(error);
		return value();
	}

	value result = argv[0];
	result.concatenate(argv[1]);
	return result;
}

#ifdef __BORLANDC__
#pragma argsused
#endif
value round(script_machine* machine, int argc, value const* argv)
{
	double r = std::floor(argv[0].as_real() + 0.5);
	return value(machine->get_engine()->get_real_type(), r);
}

#ifdef __BORLANDC__
#pragma argsused
#endif
value truncate(script_machine* machine, int argc, value const* argv)
{
	double r = argv[0].as_real();
	r = (r > 0) ? std::floor(r) : std::ceil(r);
	return value(machine->get_engine()->get_real_type(), r);
}

#ifdef __BORLANDC__
#pragma argsused
#endif
value ceil(script_machine* machine, int argc, value const* argv)
{
	return value(machine->get_engine()->get_real_type(), std::ceil(argv[0].as_real()));
}

#ifdef __BORLANDC__
#pragma argsused
#endif
value floor(script_machine* machine, int argc, value const* argv)
{
	return value(machine->get_engine()->get_real_type(), std::floor(argv[0].as_real()));
}

#ifdef __BORLANDC__
#pragma argsused
#endif
value absolute(script_machine* machine, int argc, value const* argv)
{
	double r = std::fabs(argv[0].as_real());
	return value(machine->get_engine()->get_real_type(), r);
}

#ifdef __BORLANDC__
#pragma argsused
#endif
value pi(script_machine* machine, int argc, value const* argv)
{
	return value(machine->get_engine()->get_real_type(), (double)3.14159265358979323846);
}

#ifdef __BORLANDC__
#pragma argsused
#endif
value assert_(script_machine* machine, int argc, value const* argv)
{
	assert(argc == 2);
	if (!argv[0].as_boolean()) {
		machine->raise_error(argv[1].as_string());
	}
	return value();
}

function const operations[] = {
	{ "true", true_, 0 },
	{ "false", false_, 0 },
	{ "pi", pi, 0 },
	{ "length", length, 1 },
	{ "not", not_, 1 },
	{ "negative", negative, 1 },
	{ "predecessor", predecessor, 1 },
	{ "successor", successor, 1 },
	{ "round", round, 1 },
	{ "trunc", truncate, 1 },
	{ "truncate", truncate, 1 },
	{ "ceil", ceil, 1 },
	{ "floor", floor, 1 },
	{ "absolute", absolute, 1 },
	{ "add", add, 2 },
	{ "subtract", subtract, 2 },
	{ "multiply", multiply, 2 },
	{ "divide", divide, 2 },
	{ "remainder", remainder, 2 },
	{ "modc", modc, 2 },
	{ "power", power, 2, NumericBinding::power },
	{ "index_", index, 2 },
	{ "index!", index_writable, 2 },
	{ "slice", slice, 3 },
	{ "erase", erase, 2 },
	{ "append", append, 2 },
	{ "concatenate", concatenate, 2 },
	{ "compare", compare, 2 },
	{ "assert", assert_, 2 }
};

/* parser */

class gstd::parser {
public:
	struct symbol {
		int level;
		script_engine::block* sub;
		int variable;
	};

	struct scope : public std::unordered_map<std::string, symbol> {
		script_engine::block_kind kind;

		scope(script_engine::block_kind the_kind)
			: kind(the_kind)
		{
		}
	};

	std::vector<scope> frame;
	scanner* lex;
 struct Cursor {char const* position;int line;};
 std::unordered_map<char const*,Cursor> closing_braces;
	script_engine* engine;
	bool error;
	std::wstring error_message;
	int error_line;
	std::map<std::string, script_engine::block*> events;

	parser(script_engine* e, scanner* s, int funcc, function const* funcv, bool cached);

	virtual ~parser()
	{
	}

	void parse_parentheses(script_engine::block* block);
	void parse_clause(script_engine::block* block);
	void parse_prefix(script_engine::block* block);
	void parse_suffix(script_engine::block* block);
	void parse_product(script_engine::block* block);
	void parse_sum(script_engine::block* block);
	void parse_comparison(script_engine::block* block);
	void parse_logic(script_engine::block* block);
	void parse_expression(script_engine::block* block);
	int parse_arguments(script_engine::block* block);
	void parse_statements(script_engine::block* block);
	void parse_inline_block(script_engine::block* block, script_engine::block_kind kind);
	void parse_block(script_engine::block* block, std::vector<std::string> const* args, bool adding_result);

private:
	void register_function(function const& func, bool external, bool cached);
	symbol* search(std::string const& name);
	symbol* search_result();
	void scan_current_scope(int level, std::vector<std::string> const* args, bool adding_result);
	void write_operation(script_engine::block* block, char const* name, int clauses);

	typedef script_engine::code code;
};

parser::parser(script_engine* e, scanner* s, int funcc, function const* funcv, bool cached)
	: engine(e)
	, lex(s)
	, frame()
	, error(false)
{
	frame.emplace_back(script_engine::bk_normal);
  if (!cached) frame.front().reserve(funcc + std::size(operations));

	for (int i = 0; i < sizeof(operations) / sizeof(function); ++i)
		register_function(operations[i], false, cached);

	for (int i = 0; i < funcc; ++i)
		register_function(funcv[i], true, cached);
 if(cached)return;

	try {
		lex->advance();
  scan_current_scope(0, NULL, false);
		parse_statements(engine->main_block);
		if (lex->next != tk_end) {
			std::wstring error;
			error += L"Unable to be interpreted (Don't forget \";\"s).\r\n";
			error += L"(解釈できないものがあります(「;」を忘れていませんか))";
			throw parser_error(error);
		}
	} catch (parser_error& e) {
		error = true;
		error_message = e.what();
		error_line = lex->line;
	}
}

void parser::register_function(function const& func, bool external, bool cached)
{
	symbol s;
	s.level = 0;
	s.sub = engine->new_block(0, script_engine::bk_function);
	s.sub->arguments = func.arguments;
	if (!cached || (woo::Profile::current && woo::Profile::current->detail)) s.sub->name = func.name;
	s.sub->func = func.func;
	s.sub->externalBinding = external;
 s.sub->numeric = func.numeric;
 s.sub->literal=func.literal;
 s.sub->number=func.number;
	s.variable = -1;
	if (!cached) frame[0][func.name] = s;
}

parser::symbol* parser::search(std::string const& name)
{
	for (int i = frame.size() - 1; i >= 0; --i) {
		if(auto it=frame[i].find(name);it!=frame[i].end())return &it->second;
	}
	return NULL;
}

parser::symbol* parser::search_result()
{
	for (int i = frame.size() - 1; i >= 0; --i) {
		if (frame[i].find("result") != frame[i].end())
			return &(frame[i]["result"]);
		if (frame[i].kind == script_engine::bk_sub || frame[i].kind == script_engine::bk_microthread)
			return NULL;
	}
	return NULL;
}

void parser::scan_current_scope(int level, std::vector<std::string> const* args, bool adding_result)
{
	//先読みして識別子を登録する
	scanner lex2(*lex);
 std::vector<char const*> openings;
	try {
		scope* current_frame = &frame[frame.size() - 1];
		int cur = 0;
		int var = 0;

		if (adding_result) {
			symbol s;
			s.level = level;
			s.sub = NULL;
			s.variable = var;
			++var;
			(*current_frame)["result"] = s;
		}

		if (args != NULL) {
			for (unsigned i = 0; i < args->size(); ++i) {
				symbol s;
				s.level = level;
				s.sub = NULL;
				s.variable = var;
				++var;
				(*current_frame)[(*args)[i]] = s;
			}
		}

		while (cur >= 0 && lex2.next != tk_end && lex2.next != tk_invalid) {
      // The parent needs only the boundaries of nested scopes. Their
      // declarations are scanned when the parser actually enters them.
      if (cur && lex2.next != tk_open_cur && lex2.next != tk_close_cur) {
        lex2.nested_token();
        continue;
      }
			switch (lex2.next) {
			case tk_open_cur:
    if(auto end=closing_braces.find(lex2.current);end!=closing_braces.end()){
     lex2.current=end->second.position;
     lex2.line=end->second.line;
     lex2.advance();
     break;
    }
    openings.push_back(lex2.current);
    ++cur;
        lex2.nested_token();
				break;
			case tk_close_cur:
    if(!openings.empty()){
     closing_braces.emplace(openings.back(), Cursor{lex2.current,lex2.line});
     openings.pop_back();
    }
    --cur;
        if (cur > 0) lex2.nested_token();
        else lex2.advance();
				break;
			case tk_at:
			case tk_SUB:
			case tk_FUNCTION:
			case tk_TASK: {
				token_kind type = lex2.next;
				lex2.advance();
				if (cur == 0) {
					if ((*current_frame).find(lex2.word) != (*current_frame).end()) {
						std::wstring error;
						error += L"Functions and variables of the same name are declared in the same scope.\r\n";
						error += L"(同じスコープで同名のルーチンが複数宣言されています)";
						throw parser_error(error);
					}
					script_engine::block_kind kind = (type == tk_SUB || type == tk_at) ? script_engine::bk_sub : (type == tk_FUNCTION) ? script_engine::bk_function : script_engine::bk_microthread;

					symbol s;
					s.level = level;
					s.sub = engine->new_block(level + 1, kind);
					s.sub->name = lex2.word;
					s.sub->func = NULL;
					s.variable = -1;
					(*current_frame)[lex2.word] = s;
					lex2.advance();
					if (kind != script_engine::bk_sub && lex2.next == tk_open_par) {
						lex2.advance();
						while (lex2.next == tk_word || lex2.next == tk_LET || lex2.next == tk_REAL) {
							++(s.sub->arguments);
							if (lex2.next == tk_LET || lex2.next == tk_REAL)
								lex2.advance();
							if (lex2.next == tk_word)
								lex2.advance();
							if (lex2.next != tk_comma)
								break;
							lex2.advance();
						}
					}
				}
			} break;
			case tk_REAL:
			case tk_LET:
				lex2.advance();
				if (cur == 0) {
#ifdef __SCRIPT_H__NO_CHECK_DUPLICATED
					if (lex2.word == "result") {
#endif
						if ((*current_frame).find(lex2.word) != (*current_frame).end()) {
							std::wstring error;
							error += L"Variables of the same name are declared in the same scope.\r\n";
							error += L"(同じスコープで同名の変数が複数宣言されています)";
							throw parser_error(error);
						}
#ifdef __SCRIPT_H__NO_CHECK_DUPLICATED
					}
#endif
					symbol s;
					s.level = level;
					s.sub = NULL;
					s.variable = var;
					++var;
					(*current_frame)[lex2.word] = s;

					lex2.advance();
				}
				break;
			default:
				lex2.advance();
				break;
			}
		}
	} catch (...) {
		lex->line = lex2.line;
		throw;
	}
}

void parser::write_operation(script_engine::block* block, char const* name, int clauses)
{
	symbol* s = search(name);
	assert(s != NULL);
	if (s->sub->arguments != clauses) {
		std::wstring error;
		error += L"Overwriting function does not allow to different argument count.\r\n";
		error += L"(演算子に対応する関数が上書き定義されましたが引数の数が違います)";
		throw parser_error(error);
	}

	block->codes.push_back(script_engine::code(lex->line, script_engine::pc_call_and_push_result, s->sub, clauses));
}

void parser::parse_parentheses(script_engine::block* block)
{
	if (lex->next != tk_open_par) {
		std::wstring error;
		error += L"\"(\" is nessasary.\r\n";
		error += L"(\"(\"が必要です)";
		throw parser_error(error);
	}
	lex->advance();

	parse_expression(block);

	if (lex->next != tk_close_par) {
		std::wstring error;
		error += L"\")\" is nessasary.\r\n";
		error += L"(\")\"が必要です)";
		throw parser_error(error);
	}
	lex->advance();
}

void parser::parse_clause(script_engine::block* block)
{
	if (lex->next == tk_real) {
		block->codes.push_back(code(lex->line, script_engine::pc_push_value, value(engine->get_real_type(), lex->real_value)));
		lex->advance();
	} else if (lex->next == tk_char) {
		block->codes.push_back(code(lex->line, script_engine::pc_push_value, value(engine->get_char_type(), lex->char_value)));
		lex->advance();
	} else if (lex->next == tk_string) {
		std::wstring str = lex->string_value;
		lex->advance();
		while (lex->next == tk_string || lex->next == tk_char) {
			if (lex->next == tk_string) str += lex->string_value;
			else engine::text::append_point(str, lex->char_value);
			lex->advance();
		}
		block->codes.push_back(code(lex->line, script_engine::pc_push_value, value(engine->get_string_type(), str)));
	} else if (lex->next == tk_word) {
		symbol* s = search(lex->word);
		if (s == NULL) {
			std::wstring error;
			error += StringUtility::FormatToWide("%s is not defined.\r\n", lex->word.c_str());
			error += StringUtility::FormatToWide("(%sは未定義の識別子です)", lex->word.c_str());
			throw parser_error(error);
		}

		lex->advance();

		if (s->sub != NULL) {
			if (s->sub->kind != script_engine::bk_function) {
				std::wstring error;
				error += L"sub and task cannot call in the statement.\r\n";
				error += L"(subやtaskは式中で呼べません)";
				throw parser_error(error);
			}

			int argc = parse_arguments(block);

			if (argc != s->sub->arguments) {
				std::wstring error;
				error += StringUtility::FormatToWide(
					"%s incorrect number of parameters. Check to make sure you have the correct number of parameters.\r\n",
					s->sub->name.c_str());
				error += StringUtility::FormatToWide("(%sの引数の数が違います)", s->sub->name.c_str());
				throw parser_error(error);
			}

			block->codes.push_back(code(lex->line, script_engine::pc_call_and_push_result, s->sub, argc));
		} else {
			//変数
			block->codes.push_back(code(lex->line, script_engine::pc_push_variable, s->level, s->variable));
		}
	} else if (lex->next == tk_open_bra) {
		lex->advance();
		block->codes.push_back(code(lex->line, script_engine::pc_push_value, value(engine->get_string_type(), std::wstring())));
		while (lex->next != tk_close_bra) {
			parse_expression(block);
			write_operation(block, "append", 2);
			if (lex->next != tk_comma)
				break;
			lex->advance();
		}
		if (lex->next != tk_close_bra) {
			std::wstring error;
			error += L"\"]\" is nessasary.\r\n";
			error += L"(\"]\"が必要です)";
			throw parser_error(error);
		}
		lex->advance();
	} else if (lex->next == tk_open_abs) {
		lex->advance();
		parse_expression(block);
		write_operation(block, "absolute", 1);
		if (lex->next != tk_close_abs) {
			std::wstring error;
			error += L"\"|\" is nessasary.\r\n";
			error += L"(\"|)\"が必要です)";
			throw parser_error(error);
		}
		lex->advance();
	} else if (lex->next == tk_open_par) {
		parse_parentheses(block);
	} else {
		std::wstring error;
		error += L"Invalid expression.\r\n";
		error += L"(項として無効な式があります)";
		throw parser_error(error);
	}
}

void parser::parse_suffix(script_engine::block* block)
{
	parse_clause(block);
	if (lex->next == tk_caret) {
		lex->advance();
		parse_suffix(block); //再帰
		write_operation(block, "power", 2);
	} else {
		while (lex->next == tk_open_bra) {
			lex->advance();
			parse_expression(block);

			if (lex->next == tk_range) {
				lex->advance();
				parse_expression(block);
				write_operation(block, "slice", 3);
			} else {
				write_operation(block, "index_", 2);
			}

			if (lex->next != tk_close_bra) {
				std::wstring error;
				error += L"\"]\" is nessasary.\r\n";
				error += L"(\"]\"が必要です)";
				throw parser_error(error);
			}
			lex->advance();
		}
	}
}

void parser::parse_prefix(script_engine::block* block)
{
	if (lex->next == tk_plus) {
		lex->advance();
		parse_prefix(block); //再帰
	} else if (lex->next == tk_minus) {
		lex->advance();
		parse_prefix(block); //再帰
		write_operation(block, "negative", 1);
	} else if (lex->next == tk_exclamation) {
		lex->advance();
		parse_prefix(block); //再帰
		write_operation(block, "not", 1);
	} else {
		parse_suffix(block);
	}
}

void parser::parse_product(script_engine::block* block)
{
	parse_prefix(block);
	while (lex->next == tk_asterisk || lex->next == tk_slash || lex->next == tk_percent) {
		char const* name = (lex->next == tk_asterisk) ? "multiply" : (lex->next == tk_slash) ? "divide" : "remainder";
		lex->advance();
		parse_prefix(block);
		write_operation(block, name, 2);
	}
}

void parser::parse_sum(script_engine::block* block)
{
	parse_product(block);
	while (lex->next == tk_tilde || lex->next == tk_plus || lex->next == tk_minus) {
		char const* name = (lex->next == tk_tilde) ? "concatenate" : (lex->next == tk_plus) ? "add" : "subtract";
		lex->advance();
		parse_product(block);
		write_operation(block, name, 2);
	}
}

void parser::parse_comparison(script_engine::block* block)
{
	parse_sum(block);
	switch (lex->next) {
	case tk_assign: {
		std::wstring error;
		error += L"Do you not mistake it for \"==\"?\r\n";
		error += L"(\"==\"と間違えてませんか？)";
		throw parser_error(error);
	}

	case tk_e:
	case tk_g:
	case tk_ge:
	case tk_l:
	case tk_le:
	case tk_ne:
		token_kind op = lex->next;
		lex->advance();
		parse_sum(block);
		write_operation(block, "compare", 2);
		switch (op) {
		case tk_e:
			block->codes.push_back(code(lex->line, script_engine::pc_compare_e));
			break;
		case tk_g:
			block->codes.push_back(code(lex->line, script_engine::pc_compare_g));
			break;
		case tk_ge:
			block->codes.push_back(code(lex->line, script_engine::pc_compare_ge));
			break;
		case tk_l:
			block->codes.push_back(code(lex->line, script_engine::pc_compare_l));
			break;
		case tk_le:
			block->codes.push_back(code(lex->line, script_engine::pc_compare_le));
			break;
		case tk_ne:
			block->codes.push_back(code(lex->line, script_engine::pc_compare_ne));
			break;
		}
		break;
	}
}

void parser::parse_logic(script_engine::block* block)
{
	parse_comparison(block);
	while (lex->next == tk_and_then || lex->next == tk_or_else) {
		script_engine::command_kind cmd = (lex->next == tk_and_then) ? script_engine::pc_case_if_not : script_engine::pc_case_if;
		lex->advance();

		block->codes.push_back(code(lex->line, script_engine::pc_dup));
		block->codes.push_back(code(lex->line, script_engine::pc_case_begin));
		block->codes.push_back(code(lex->line, cmd));
		block->codes.push_back(code(lex->line, script_engine::pc_pop));

		parse_comparison(block);

		block->codes.push_back(code(lex->line, script_engine::pc_case_end));
	}
}

void parser::parse_expression(script_engine::block* block)
{
	parse_logic(block);
}

int parser::parse_arguments(script_engine::block* block)
{
	int result = 0;
	if (lex->next == tk_open_par) {
		lex->advance();
		while (lex->next != tk_close_par) {
			++result;
			parse_expression(block);
			if (lex->next != tk_comma)
				break;
			lex->advance();
		}
		if (lex->next != tk_close_par) {
			std::wstring error;
			error += L"\")\" is nessasary.\r\n";
			error += L"(\")\"が必要です)";
			throw parser_error(error);
		}
		lex->advance();
	}
	return result;
}

void parser::parse_statements(script_engine::block* block)
{
	while (true) {
		bool need_semicolon = true;

		if (lex->next == tk_word) {
			symbol* s = search(lex->word);
			if (s == NULL) {
				std::wstring error;
				error += StringUtility::FormatToWide("%s is not defined.\r\n", lex->word.c_str());
				error += StringUtility::FormatToWide("(%sは未定義の識別子です)", lex->word.c_str());
				throw parser_error(error);
			}
			lex->advance();
			switch (lex->next) {
			case tk_assign:
				lex->advance();
				parse_expression(block);
				block->codes.push_back(code(lex->line, script_engine::pc_assign, s->level, s->variable));
				break;

			case tk_open_bra:
				block->codes.push_back(code(lex->line, script_engine::pc_push_variable_writable, s->level, s->variable));
				lex->advance();
				parse_expression(block);
				if (lex->next != tk_close_bra) {
					std::wstring error;
					error += L"\"]\" is nessasary.\r\n";
					error += L"(\"]\"が必要です)";
					throw parser_error(error);
				}
				lex->advance();
				block->codes.push_back(code(lex->line, script_engine::pc_check_index));
				if (lex->next != tk_assign) {
					std::wstring error;
					error += L"\"=\" is nessasary.\r\n";
					error += L"(\"=\"が必要です)";
					throw parser_error(error);
				}
				lex->advance();
				parse_expression(block);
				block->codes.push_back(code(lex->line, script_engine::pc_assign_writable, s->level, s->variable));
				break;

			case tk_add_assign:
			case tk_subtract_assign:
			case tk_multiply_assign:
			case tk_divide_assign:
			case tk_remainder_assign:
			case tk_power_assign: {
				char const* f;
				switch (lex->next) {
				case tk_add_assign:
					f = "add";
					break;
				case tk_subtract_assign:
					f = "subtract";
					break;
				case tk_multiply_assign:
					f = "multiply";
					break;
				case tk_divide_assign:
					f = "divide";
					break;
				case tk_remainder_assign:
					f = "remainder";
					break;
				case tk_power_assign:
					f = "power";
					break;
				}
				lex->advance();

				block->codes.push_back(code(lex->line, script_engine::pc_push_variable, s->level, s->variable));

				parse_expression(block);
				write_operation(block, f, 2);

				block->codes.push_back(code(lex->line, script_engine::pc_assign, s->level, s->variable));
			} break;

			case tk_inc:
			case tk_dec: {
				char const* f = (lex->next == tk_inc) ? "successor" : "predecessor";
				lex->advance();

				block->codes.push_back(code(lex->line, script_engine::pc_push_variable, s->level, s->variable));
				write_operation(block, f, 1);
				block->codes.push_back(code(lex->line, script_engine::pc_assign, s->level, s->variable));
			} break;
			default:
				//関数, sub呼出し
				if (s->sub == NULL) {
					std::wstring error;
					error += L"You cannot call a variable as if it were a function or a subroutine.\r\n";
					error += L"(変数は関数やsubのようには呼べません)";
					throw parser_error(error);
				}

				int argc = parse_arguments(block);

				if (argc != s->sub->arguments) {
					std::wstring error;
					error += StringUtility::FormatToWide(
						"%s incorrect number of parameters. Check to make sure you have the correct number of parameters.\r\n",
						s->sub->name.c_str());
					error += StringUtility::FormatToWide("(%sの引数の数が違います)", s->sub->name.c_str());
					throw parser_error(error);
				}

				block->codes.push_back(code(lex->line, script_engine::pc_call, s->sub, argc));
			}
		} else if (lex->next == tk_LET || lex->next == tk_REAL) {
			lex->advance();

			if (lex->next != tk_word) {
				std::wstring error;
				error += L"Symbol name is nessasary.\r\n";
				error += L"(識別子が必要です)";
				throw parser_error(error);
			}

			symbol* s = search(lex->word);

			lex->advance();
			if (lex->next == tk_assign) {
				lex->advance();
				parse_expression(block);
				block->codes.push_back(code(lex->line, script_engine::pc_assign, s->level, s->variable));
			}
		} else if (lex->next == tk_LOCAL) {
			lex->advance();
			parse_inline_block(block, script_engine::bk_normal);
			need_semicolon = false;
		} else if (lex->next == tk_LOOP) {
			lex->advance();
			if (lex->next == tk_open_par) {
				parse_parentheses(block);
				int ip = block->codes.length;
				block->codes.push_back(code(lex->line, script_engine::pc_loop_count));
				parse_inline_block(block, script_engine::bk_loop);
				block->codes.push_back(code(lex->line, script_engine::pc_loop_back, ip));
				block->codes.push_back(code(lex->line, script_engine::pc_pop));
			} else {
				int ip = block->codes.length;
				parse_inline_block(block, script_engine::bk_loop);
				block->codes.push_back(code(lex->line, script_engine::pc_loop_back, ip));
			}
			need_semicolon = false;
		} else if (lex->next == tk_TIMES) {
			lex->advance();
			parse_parentheses(block);
			int ip = block->codes.length;
			if (lex->next == tk_LOOP) {
				lex->advance();
			}
			block->codes.push_back(code(lex->line, script_engine::pc_loop_count));
			parse_inline_block(block, script_engine::bk_loop);
			block->codes.push_back(code(lex->line, script_engine::pc_loop_back, ip));
			block->codes.push_back(code(lex->line, script_engine::pc_pop));
			need_semicolon = false;
		} else if (lex->next == tk_WHILE) {
			lex->advance();
			int ip = block->codes.length;
			parse_parentheses(block);
			if (lex->next == tk_LOOP) {
				lex->advance();
			}
			block->codes.push_back(code(lex->line, script_engine::pc_loop_if));
			parse_inline_block(block, script_engine::bk_loop);
			block->codes.push_back(code(lex->line, script_engine::pc_loop_back, ip));
			need_semicolon = false;
		} else if (lex->next == tk_ASCENT || lex->next == tk_DESCENT) {
			bool back = lex->next == tk_DESCENT;
			lex->advance();

			if (lex->next != tk_open_par) {
				std::wstring error;
				error += L"\"(\" is nessasary.\r\n";
				error += L"(\"(\"が必要です)";
				throw parser_error(error);
			}
			lex->advance();

			if (lex->next == tk_LET || lex->next == tk_REAL) {
				lex->advance();
			}

			if (lex->next != tk_word) {
				std::wstring error;
				error += L"The symbol name is nessasary.\r\n";
				error += L"(識別子が必要です)";
				throw parser_error(error);
			}

			std::string s = lex->word;

			lex->advance();

			if (lex->next != tk_IN) {
				std::wstring error;
				error += L"\"in\" is nessasary.\r\n";
				error += L"(inが必要です)";
				throw parser_error(error);
			}
			lex->advance();

			parse_expression(block);

			if (lex->next != tk_range) {
				std::wstring error;
				error += L"\"..\" is nessasary.\r\n";
				error += L"(\"..\"が必要です)";
				throw parser_error(error);
			}
			lex->advance();

			parse_expression(block);

			if (lex->next != tk_close_par) {
				std::wstring error;
				error += L"\")\" is nessasary.\r\n";
				error += L"(\")\"が必要です)";
				throw parser_error(error);
			}
			lex->advance();

			if (lex->next == tk_LOOP) {
				lex->advance();
			}

			if (!back) {
				block->codes.push_back(code(lex->line, script_engine::pc_swap));
			}

			int ip = block->codes.length;

			block->codes.push_back(code(lex->line, script_engine::pc_dup2));
			write_operation(block, "compare", 2);

			block->codes.push_back(code(lex->line, back ? script_engine::pc_loop_descent : script_engine::pc_loop_ascent));

			if (back) {
				write_operation(block, "predecessor", 1);
			}

			script_engine::block* b = engine->new_block(block->level + 1, script_engine::bk_loop);
			std::vector<std::string> counter;
			counter.push_back(s);
			parse_block(b, &counter, false);
			block->codes.push_back(code(lex->line, script_engine::pc_dup));
			block->codes.push_back(code(lex->line, script_engine::pc_call, b, 1));

			if (!back) {
				write_operation(block, "successor", 1);
			}

			block->codes.push_back(code(lex->line, script_engine::pc_loop_back, ip));
			block->codes.push_back(code(lex->line, script_engine::pc_pop));
			block->codes.push_back(code(lex->line, script_engine::pc_pop));

			need_semicolon = false;
		} else if (lex->next == tk_IF) {
			lex->advance();
			block->codes.push_back(code(lex->line, script_engine::pc_case_begin));

			parse_parentheses(block);
			block->codes.push_back(code(lex->line, script_engine::pc_case_if_not));
			parse_inline_block(block, script_engine::bk_normal);
			while (lex->next == tk_ELSE) {
				lex->advance();
				block->codes.push_back(code(lex->line, script_engine::pc_case_next));
				if (lex->next == tk_IF) {
					lex->advance();
					parse_parentheses(block);
					block->codes.push_back(code(lex->line, script_engine::pc_case_if_not));
					parse_inline_block(block, script_engine::bk_normal);
				} else {
					parse_inline_block(block, script_engine::bk_normal);
					break;
				}
			}

			block->codes.push_back(code(lex->line, script_engine::pc_case_end));
			need_semicolon = false;
		} else if (lex->next == tk_ALTERNATIVE) {
			lex->advance();
			parse_parentheses(block);
			block->codes.push_back(code(lex->line, script_engine::pc_case_begin));
			while (lex->next == tk_CASE) {
				lex->advance();

				if (lex->next != tk_open_par) {
					std::wstring error;
					error += L"\"(\" is nessasary.\r\n";
					error += L"(\"(\"が必要です)";
					throw parser_error(error);
				}
				block->codes.push_back(code(lex->line, script_engine::pc_case_begin));
				do {
					lex->advance();

					block->codes.push_back(code(lex->line, script_engine::pc_dup));
					parse_expression(block);
					write_operation(block, "compare", 2);
					block->codes.push_back(code(lex->line, script_engine::pc_compare_e));
					block->codes.push_back(code(lex->line, script_engine::pc_dup));
					block->codes.push_back(code(lex->line, script_engine::pc_case_if));
					block->codes.push_back(code(lex->line, script_engine::pc_pop));

				} while (lex->next == tk_comma);
				block->codes.push_back(code(lex->line, script_engine::pc_push_value, value(engine->get_boolean_type(), false)));
				block->codes.push_back(code(lex->line, script_engine::pc_case_end));
				if (lex->next != tk_close_par) {
					std::wstring error;
					error += L"\")\" is nessasary.\r\n";
					error += L"(\")\"が必要です)";
					throw parser_error(error);
				}
				lex->advance();

				block->codes.push_back(code(lex->line, script_engine::pc_case_if_not));
				block->codes.push_back(code(lex->line, script_engine::pc_pop));
				parse_inline_block(block, script_engine::bk_normal);
				block->codes.push_back(code(lex->line, script_engine::pc_case_next));
			}
			if (lex->next == tk_OTHERS) {
				lex->advance();
				block->codes.push_back(code(lex->line, script_engine::pc_pop));
				parse_inline_block(block, script_engine::bk_normal);
			} else {
				block->codes.push_back(code(lex->line, script_engine::pc_pop));
			}
			block->codes.push_back(code(lex->line, script_engine::pc_case_end));
			need_semicolon = false;
		} else if (lex->next == tk_BREAK) {
			lex->advance();
			block->codes.push_back(code(lex->line, script_engine::pc_break_loop));
		} else if (lex->next == tk_RETURN) {
			lex->advance();
			switch (lex->next) {
			case tk_end:
			case tk_invalid:
			case tk_semicolon:
			case tk_close_cur:
				break;
			default:
				parse_expression(block);
				symbol* s = search_result();
				if (s == NULL) {
					std::wstring error;
					error += L"\"return\" can call in function only.\r\n";
					error += L"(ここはfunctionの中ではありません)";
					throw parser_error(error);
				}

				block->codes.push_back(code(lex->line, script_engine::pc_assign, s->level, s->variable));
			}
			block->codes.push_back(code(lex->line, script_engine::pc_break_routine));
		} else if (lex->next == tk_YIELD) {
			lex->advance();
			block->codes.push_back(code(lex->line, script_engine::pc_yield));
		} else if (lex->next == tk_at || lex->next == tk_SUB || lex->next == tk_FUNCTION || lex->next == tk_TASK) {
			bool is_event = lex->next == tk_at;

			lex->advance();
			if (lex->next != tk_word) {
				std::wstring error;
				error += L"Symbol name is nessasary.\r\n";
				error += L"(識別子が必要です)";
				throw parser_error(error);
			}

			symbol* s = search(lex->word);

			if (is_event) {
				if (s->sub->level > 1) {
					std::wstring error;
					error += L"\"@\" cannot use in inner function and task.\r\n";
					error += L"(イベントを深い階層に記述することはできません)";
					throw parser_error(error);
				}
				events[s->sub->name] = s->sub;
			}

			lex->advance();

			std::vector<std::string> args;
			if (s->sub->kind != script_engine::bk_sub) {
				if (lex->next == tk_open_par) {
					lex->advance();
					while (lex->next == tk_word || lex->next == tk_LET || lex->next == tk_REAL) {
						if (lex->next == tk_LET || lex->next == tk_REAL) {
							lex->advance();
							if (lex->next != tk_word) {
								std::wstring error;
								error += L"Function parameter is nessasary.\r\n";
								error += L"(仮引数が必要です)";
								throw parser_error(error);
							}
						}
						args.push_back(lex->word);
						lex->advance();
						if (lex->next != tk_comma)
							break;
						lex->advance();
					}
					if (lex->next != tk_close_par) {
						std::wstring error;
						error += L"\")\" is nessasary.\r\n";
						error += L"(\")\"が必要です)";
						throw parser_error(error);
					}
					lex->advance();
				}
			} else {
				//互換性のため空の括弧だけ許す
				if (lex->next == tk_open_par) {
					lex->advance();
					if (lex->next != tk_close_par) {
						std::wstring error;
						error += L"\")\" is nessasary.\r\n";
						error += L"(\")\"が必要…というか\"(\"要らんです)";
						throw parser_error(error);
					}
					lex->advance();
				}
			}
			parse_block(s->sub, &args, s->sub->kind == script_engine::bk_function);
			need_semicolon = false;
		}

		//セミコロンが無いと継続しない
		if (need_semicolon && lex->next != tk_semicolon)
			break;

		if (lex->next == tk_semicolon)
			lex->advance();
	}
}

void parser::parse_inline_block(script_engine::block* block, script_engine::block_kind kind)
{
	script_engine::block* b = engine->new_block(block->level + 1, kind);
	parse_block(b, NULL, false);
	block->codes.push_back(code(lex->line, script_engine::pc_call, b, 0));
}

void parser::parse_block(script_engine::block* block, std::vector<std::string> const* args, bool adding_result)
{
	if (lex->next != tk_open_cur) {
		std::wstring error;
		error += L"\"{\" is nessasary.\r\n";
		error += L"(\"{\"が必要です)";
		throw parser_error(error);
	}
	lex->advance();

	frame.emplace_back(block->kind);

	scan_current_scope(block->level, args, adding_result);

	if (args != NULL) {
		for (unsigned i = 0; i < args->size(); ++i) {
			symbol* s = search((*args)[i]);
			block->codes.push_back(code(lex->line, script_engine::pc_assign, s->level, s->variable));
		}
	}
	parse_statements(block);

	frame.pop_back();

	if (lex->next != tk_close_cur) {
		std::wstring error;
		error += L"\"}\" is nessasary.\r\n";
		error += L"(\"}\"が必要です)";
		throw parser_error(error);
	}
	lex->advance();
}

/* script_type_manager */

script_type_manager::script_type_manager()
{
	real_type = &real_descriptor;
 char_type = &char_descriptor;
 boolean_type = &bool_descriptor;
 string_type = &*types.insert(types.end(), type_data(type_data::tk_array, char_type));
}

type_data* script_type_manager::get_array_type(type_data* element)
{
	for (std::list<type_data>::iterator i = types.begin(); i != types.end(); ++i) {
		if (i->get_kind() == type_data::tk_array && i->get_element() == element) {
			return &*i;
		}
	}
	return &*types.insert(types.end(), type_data(type_data::tk_array, element));
}

/* script_engine */

// The parser retains Woo's name and scope rules. No parser or callback pointer
// crosses the boundary to the flat program.
void script_engine::lower() {
  using namespace ::engine::script;
  uint32_t id   = 0;
  size_t   size = 0;
  for (auto& b: blocks) {
    b.id  = id++;
    size += b.codes.length;
  }
  program.code.reserve(size);
  program.blocks.reserve(blocks.size());
  for (auto& b: blocks) {
    Region r;
    r.begin     = static_cast<unsigned>(program.code.size());
    r.length    = b.codes.length;
    r.level     = b.level;
    r.arguments = b.arguments;
    r.name      = b.name;
    r.kind      = b.func ? (b.externalBinding ? Routine::binding : Routine::builtin) : static_cast<Routine>(b.kind);
    r.event     = events.contains(b.name) && events.at(b.name) == &b;
    program.blocks.push_back(std::move(r));
    for (unsigned i = 0; i < b.codes.length; ++i) {
      auto const& c = b.codes.at[i];
      Instruction x{};
      x.command = c.command;
      x.line    = c.line;
      switch (c.command) {
      case pc_call:
      case pc_call_and_push_result:
        if (
          c.command == pc_call_and_push_result
          && !c.arguments
          && (c.sub->literal || c.sub->func == true_ || c.sub->func == false_)
        ) {
          x.command = pc_push_value;
          x.operand = static_cast<unsigned>(program.literals.size());
          if (c.sub->literal) program.literals.push_back({Kind::real, static_cast<double>(c.sub->number), {}});
          else program.literals.push_back({Kind::boolean, c.sub->func == true_ ? 1. : 0., {}});
          ++program.folded;
        } else {
          x.operand = c.sub->id;
          x.arg     = c.arguments;
        }
        break;
      case pc_push_variable         :
      case pc_push_variable_writable:
      case pc_assign                :
      case pc_assign_writable:
        x.operand = c.level;
        x.arg     = c.variable;
        break;
      case pc_loop_back : x.operand = c.ip; break;
      case pc_push_value: {
        Literal v;
        switch (c.data.get_type()->get_kind()) {
        case type_data::tk_real:
          v.kind   = Kind::real;
          v.number = c.data.number();
          break;
        case type_data::tk_char:
          v.kind   = Kind::character;
          v.number = c.data.as_char();
          break;
        case type_data::tk_boolean:
          v.kind   = Kind::boolean;
          v.number = c.data.as_boolean();
          break;
        case type_data::tk_array:
          v.kind = Kind::array;
          v.text = c.data.as_string();
          break;
        }
        x.operand = static_cast<unsigned>(program.literals.size());
        program.literals.push_back(std::move(v));
        break;
      }
      default: break;
      }
      program.code.push_back(x);
    }
    b.codes.release();
  }
  if (auto status = analyze(program); !status) {
    error         = true;
    error_line    = status.error().line;
    error_message = to_wide(std::string(status.error().message));
  }
}

// Install guarded arithmetic instructions after cache validation. The original
// sequence remains executable for dynamic types, bounds errors and CoW aliases.
static void specialize(std::span<::engine::script::Instruction> body, ::engine::script::Program const& program) {
  using enum ::engine::script::Op;
  using enum ::engine::script::Primitive;
  auto same   = [](auto const& a, auto const& b) { return a.operand == b.operand && a.arg == b.arg; };
  auto binary = [](auto const& op) {
    return op.command == pc_call_and_push_result && op.primitive >= add && op.primitive <= div && op.arg == 2;
  };
  for (size_t i = 0; i < body.size(); ++i) {
    auto* p = body.data() + i;
    auto  n = body.size() - i;
    // Thread the yield continuation through a plain back edge. Keep the
    // original instruction and line so jumps into a yield run stay valid.
    if (p->command == pc_yield) {
      p->operand = n >= 2 && p[1].command == pc_loop_back ? p[1].operand : static_cast<unsigned>(i + 1);
    }
    if (p->command == pc_loop_count) p->arg = n >= 2 && p[1].command == pc_yield;
    if (p->command == pc_push_variable || p->command == pc_push_value) {
      p->numeric = n >= 3
                && (p[1].command == pc_push_value || p[1].command == pc_push_variable)
                && p[2].command == pc_call_and_push_result
                && p[2].arg == 2
                && p[2].primitive >= add
                && p[2].primitive <= compare;
    }
    if (p->command == pc_push_value) {
      p->primitive = none;
      if (n >= 2 && binary(p[1]) && program.literals[p->operand].kind == ::engine::script::Kind::real)
        p->primitive = p[1].primitive;
    } else if (p->command == pc_push_variable) {
      p->primitive = none;
      if (
        n >= 3
        && p[1].command == pc_call_and_push_result
        && (p[1].primitive == successor || p[1].primitive == predecessor)
        && p[2].command == pc_assign
        && same(*p, p[2])
      )
        p->primitive = p[1].primitive;
      else if (
        n >= 4
        && (p[1].command == pc_push_value || p[1].command == pc_push_variable)
        && binary(p[2])
        && p[3].command == pc_assign
        && same(*p, p[3])
      )
        p->primitive = p[2].primitive;
    } else if (
      p->command == pc_push_variable_writable
      && n >= 9
      && p[1].command == pc_push_value
      && p[2].command == pc_check_index
      && p[3].command == pc_push_variable
      && same(*p, p[3])
      && p[4].command == pc_push_value
      && p[5].command == pc_call_and_push_result
      && p[5].primitive == index
      && p[6].command == pc_push_value
      && binary(p[7])
      && p[8].command == pc_assign_writable
      && same(*p, p[8])
    )
      p->primitive = p[7].primitive;
  }
}

// Values 0 and 1 belong to the portable type lattice. Higher numbers
// are process-local call-site annotations added only after IR serialization.
static constexpr unsigned inline_wait = 2, first_leaf = 3;
static constexpr unsigned logical_not = ::engine::script::expression_head - 1;
static_assert(first_leaf + static_cast<unsigned>(NumericBinding::vertex) < logical_not);
static double numeric_binary(::engine::script::Primitive op, double x, double y) {
  using enum ::engine::script::Primitive;
  switch (op) {
  case add: return x + y;
  case sub: return x - y;
  case mul: return x * y;
  default : return x / y;
  }
}

namespace {
struct RegionCall {
  void* owner;
  woo::Profile* profile;
  int* line;
  std::exception_ptr failure;
};

template<NumericBinding id>
double direct_leaf(::engine::script::Batch* packet, unsigned, double const* args, int line) noexcept {
  auto& site=*static_cast<RegionCall*>(packet->context);
  if constexpr(id<=NumericBinding::atan2){
    constexpr bool binary=id==NumericBinding::min||id==NumericBinding::max||id==NumericBinding::atan2||id==NumericBinding::power;
    return evaluate(id,args[0],binary?args[1]:0.);
  } else {
    try {return object_leaf(id,site.owner,args);}
    catch (...) {
      *site.line=line;
      site.failure=std::current_exception();
      packet->failed=true;
      return 0.;
    }
  }
}

double region_leaf(::engine::script::Batch* packet, unsigned ordinal, double const* args, int line) noexcept {
  auto& site=*static_cast<RegionCall*>(packet->context);
  auto const id=static_cast<NumericBinding>(ordinal);
  auto* profile=site.profile;
  *site.line=line;
  if(profile)profile->begin_binding();
  double result{};
  try {
    bool const binary=id==NumericBinding::min||id==NumericBinding::max||id==NumericBinding::atan2||id==NumericBinding::power;
    result=id<=NumericBinding::atan2 ? evaluate(id,args[0],binary?args[1]:0.) : object_leaf(id,site.owner,args);
  } catch (...) {
    site.failure=std::current_exception();
    packet->failed=true;
  }
  if(profile){
    if(profile->detail)profile->charge(profile->leaf_names[ordinal]);
    profile->enter(woo::Profile::vm_bytecode);
  }
  return result;
}
}

void script_engine::link(bool cached) {
  using namespace ::engine::script;
  if (cached) {
    auto known = restored.size();
    for (std::size_t i = known; i < program.blocks.size(); ++i) {
      auto const& r = program.blocks[i];
      auto*       b = new_block(r.level, static_cast<block_kind>(r.kind));
      b->arguments  = r.arguments;
      if (r.event) events[r.name] = b;
    }
  }
  targets.reserve(program.blocks.size());
  auto bind = [&](auto& b) {
    b.id = static_cast<unsigned>(targets.size());
    targets.push_back(&b);
    auto const& r = program.blocks[b.id];
    if(!cached) specialize(std::span(program.code).subspan(r.begin, r.length), program);
    b.body = std::span(program.code).subspan(r.begin, r.length);
    b.fast = r.kind != Routine::task && !r.may_yield && !r.escapes;
  };
  if (cached) std::ranges::for_each(restored,bind);
  else std::ranges::for_each(blocks,bind);
  constants.reserve(program.literals.size());
  for (auto const& l: program.literals) {
    switch (l.kind) {
    case Kind::real     : constants.emplace_back(get_real_type(), l.number); break;
    case Kind::character: constants.emplace_back(get_char_type(), static_cast<char32_t>(l.number)); break;
    case Kind::boolean  : constants.emplace_back(get_boolean_type(), l.number != 0); break;
    case Kind::array    : constants.emplace_back(get_string_type(), l.text); break;
    default             : break;
    }
  }
  if (auto* stats = woo::Profile::current) {
    stats->typed       += program.inferred;
    stats->expressions += program.expressions;
    stats->folded      += program.folded;
    stats->cache_hits  += cached;
    ++stats->programs;
  }
}

static auto resolve_symbols(::engine::script::Options mode) {

    mode.bridge=reinterpret_cast<std::uintptr_t>(&region_leaf);
    // The measured bridge preserves the same per-binding QPC accounting as
    // interpreted calls. Ungauged runs resolve individual native symbols.
    if (!woo::Profile::current) {
      mode.bind_min=reinterpret_cast<std::uintptr_t>(&direct_leaf<NumericBinding::min>);
      mode.bind_max=reinterpret_cast<std::uintptr_t>(&direct_leaf<NumericBinding::max>);
      mode.bind_log=reinterpret_cast<std::uintptr_t>(&direct_leaf<NumericBinding::log>);
      mode.bind_log10=reinterpret_cast<std::uintptr_t>(&direct_leaf<NumericBinding::log10>);
      mode.bind_sin=reinterpret_cast<std::uintptr_t>(&direct_leaf<NumericBinding::sin>);
      mode.bind_cos=reinterpret_cast<std::uintptr_t>(&direct_leaf<NumericBinding::cos>);
      mode.bind_tan=reinterpret_cast<std::uintptr_t>(&direct_leaf<NumericBinding::tan>);
      mode.bind_asin=reinterpret_cast<std::uintptr_t>(&direct_leaf<NumericBinding::asin>);
      mode.bind_acos=reinterpret_cast<std::uintptr_t>(&direct_leaf<NumericBinding::acos>);
      mode.bind_atan=reinterpret_cast<std::uintptr_t>(&direct_leaf<NumericBinding::atan>);
      mode.bind_power=reinterpret_cast<std::uintptr_t>(&direct_leaf<NumericBinding::power>);
      mode.bind_atan2=reinterpret_cast<std::uintptr_t>(&direct_leaf<NumericBinding::atan2>);
      mode.bind_get_x=reinterpret_cast<std::uintptr_t>(&direct_leaf<NumericBinding::get_x>);
      mode.bind_get_y=reinterpret_cast<std::uintptr_t>(&direct_leaf<NumericBinding::get_y>);
      mode.bind_get_speed=reinterpret_cast<std::uintptr_t>(&direct_leaf<NumericBinding::get_speed>);
      mode.bind_get_angle=reinterpret_cast<std::uintptr_t>(&direct_leaf<NumericBinding::get_angle>);
      mode.bind_set_x=reinterpret_cast<std::uintptr_t>(&direct_leaf<NumericBinding::set_x>);
      mode.bind_set_y=reinterpret_cast<std::uintptr_t>(&direct_leaf<NumericBinding::set_y>);
      mode.bind_set_speed=reinterpret_cast<std::uintptr_t>(&direct_leaf<NumericBinding::set_speed>);
      mode.bind_set_angle=reinterpret_cast<std::uintptr_t>(&direct_leaf<NumericBinding::set_angle>);
      mode.bind_shot_a1=reinterpret_cast<std::uintptr_t>(&direct_leaf<NumericBinding::shot_a1>);
      mode.bind_deleted=reinterpret_cast<std::uintptr_t>(&direct_leaf<NumericBinding::deleted>);
      mode.bind_render_z=reinterpret_cast<std::uintptr_t>(&direct_leaf<NumericBinding::render_z>);
      mode.bind_alpha=reinterpret_cast<std::uintptr_t>(&direct_leaf<NumericBinding::alpha>);
      mode.bind_scale=reinterpret_cast<std::uintptr_t>(&direct_leaf<NumericBinding::scale>);
      mode.bind_position=reinterpret_cast<std::uintptr_t>(&direct_leaf<NumericBinding::position>);
      mode.bind_priority=reinterpret_cast<std::uintptr_t>(&direct_leaf<NumericBinding::priority>);
      mode.bind_vertex=reinterpret_cast<std::uintptr_t>(&direct_leaf<NumericBinding::vertex>);
      mode.bind_render_x_set=reinterpret_cast<std::uintptr_t>(&direct_leaf<NumericBinding::render_x_set>);
      mode.bind_render_y_set=reinterpret_cast<std::uintptr_t>(&direct_leaf<NumericBinding::render_y_set>);
      mode.bind_player_x=reinterpret_cast<std::uintptr_t>(&direct_leaf<NumericBinding::player_x>);
      mode.bind_player_y=reinterpret_cast<std::uintptr_t>(&direct_leaf<NumericBinding::player_y>);
    }

    return mode;
}
void script_engine::prime_cache(){
  auto& options=Installation::active->options;
  auto const& directory=Installation::active->directory;
  options=resolve_symbols(options);
  if(!options.queue)return;
  woo::Measure measure(woo::Profile::cache);
  auto* p=woo::Profile::current;
  ::engine::script::CacheTimer prime(p&&p->detail?&p->cache_times:nullptr,15);
  options.queue->prime({directory,0},options);
}

script_engine::script_engine(
  script_type_manager* types,
  std::string const&   source,
  int                  count,
  function const*      functions
):
  script_engine(types, std::vector<char>(source.begin(), source.end()), count, functions, {}) {}

script_engine::script_engine(
  script_type_manager*     types,
  std::vector<char> const& source,
  int                      count,
  function const*          functions,
  ::engine::script::Cache  cache
):
  type_manager(types) {
  main_block = nullptr;
  auto mode=Installation::active ? Installation::active->options : ::engine::script::Options{};
  if(!mode.bridge)mode=resolve_symbols(std::move(mode));
  jit=mode.mode;
  bool cached = false,prefetched=false;
  if (!cache.directory.empty()) {
    woo::Measure timer(woo::Profile::cache);
    {
    ::engine::script::CacheTimer registry(cache.times,12);
    for (int i = 0; i < count; ++i) {
      auto const& f = functions[i];
      cache.key     = ::engine::script::fingerprint(std::as_bytes(std::span(std::string_view(f.name))), cache.key);
      cache.key     = ::engine::script::fingerprint(std::as_bytes(std::span(&f.arguments, 1)), cache.key);
      cache.key     = ::engine::script::fingerprint(std::as_bytes(std::span(&f.numeric, 1)), cache.key);
      cache.key     = ::engine::script::fingerprint(std::as_bytes(std::span(&f.literal, 1)), cache.key);
      if (f.literal) cache.key = ::engine::script::fingerprint(std::as_bytes(std::span(&f.number, 1)), cache.key);
    }
    }
    if(mode.queue){
      auto* profile=woo::Profile::current;
      ::engine::script::CacheTimer schedule(cache.times,15);
      prefetched=mode.queue->take(cache,mode,program,native,profile&&profile->detail?&profile->workers:nullptr);
    }
    cached = prefetched || cache.read(program);
    if(!cached && mode.queue)mode.queue->missed();
  }
  if(cached && program.blocks.size()<1+std::size(operations)+count){
    cached=prefetched=false;
    program={};
    native=::engine::script::Native{};
  }
  if(!cached && cache.manifest){need_source=true;return;}
  if(cached)restored.reserve(program.blocks.size());
  main_block = new_block(0, bk_normal);
  scanner lex(source.data(), source.data() + source.size());
  parser  p(this, &lex, count, functions, cached);
  error = p.error;
  if (error) {
    error_message = p.error_message;
    error_line    = p.error_line;
    return;
  }
  auto prepare_native=[&]{
    if(!cached){
      for(unsigned i=0;i<program.code.size();++i){
        auto const& op=program.code[i];
        if(op.command!=pc_call && op.command!=pc_call_and_push_result)continue;
        auto const* target=targets[op.operand];
        if(target->numeric!=NumericBinding::none||target->func==not_||
          (op.command==pc_call && op.arg==1 && target->body.size()==6))program.leaves.push_back(i);
      }
    }
    if(jit!=::engine::script::Jit::off){
      ::engine::script::CacheTimer annotate(cache.times,9);
      using enum ::engine::script::Op;
      if(auto* stats=woo::Profile::current;stats && stats->detail){
        for(auto* target:targets)if(target->numeric!=NumericBinding::none)
          stats->leaf_names[static_cast<unsigned>(target->numeric)]=target->name;
      }
      for(auto pc:program.leaves){auto& op=program.code[pc];
        if(op.command!=pc_call&&op.command!=pc_call_and_push_result)continue;
        auto const* target=targets[op.operand];
        if (target->func == not_ && op.command == pc_call_and_push_result && op.arg == 1) {
          op.numeric = logical_not;
          continue;
        }
        if(target->numeric!=NumericBinding::none&&op.arg==target->arguments&&op.arg<=6){
          op.numeric=static_cast<unsigned char>(first_leaf+static_cast<unsigned>(target->numeric));
          auto const id=target->numeric;
          using K=::engine::script::Kind;
          op.inferred=id==NumericBinding::deleted ? K::boolean :
            (id<=NumericBinding::get_angle || id==NumericBinding::render_z || id==NumericBinding::shot_a1 || id==NumericBinding::player_x || id==NumericBinding::player_y) ? K::real : K::empty;
          continue;
        }
        // A private first parameter used only as a loop counter cannot
        // escape. Its caller's argument slot is an equivalent continuation.
        auto const b=target->body;
        if(op.command==pc_call&&op.arg==1&&target->kind!=bk_microthread&&b.size()==6&&
           b[0].command==pc_assign&&b[0].operand==target->level&&target->level&&
           b[1].command==pc_push_variable&&b[1].operand==b[0].operand&&b[1].arg==b[0].arg&&
           b[2].command==pc_loop_count&&b[2].operand==5&&b[3].command==pc_yield&&
           b[4].command==pc_loop_back&&b[4].operand==2&&b[5].command==pc_pop)
          op.numeric=inline_wait;
      }
    }
    if(!prefetched || (!native.pending()&&!native.stats().loaded))native.prepare(program,cache,mode);
    bool const upgrade=!program.indexed && jit!=::engine::script::Jit::off;
    if(upgrade)native.index(program);
    if((!cached||upgrade) && !cache.directory.empty()){
      woo::Measure timer(woo::Profile::cache);
      auto* prof=woo::Profile::current;
      ::engine::script::CacheTimer store(prof&&prof->detail?&prof->cache_times:nullptr,14);
      cache.write(program);
    }
    if(jit!=::engine::script::Jit::off){
      if(!native.stats().loaded && program.indexed){
        for(auto pc:program.heads)program.code[pc].numeric|=::engine::script::expression_head;
      }else native.mark(program.code);
    }
    if(auto* stats=woo::Profile::current){
      auto const info=native.stats();
      stats->native_traces+=info.traces;
      stats->native_loaded+=info.loaded;
    }
  };
  if (cached) {
    woo::Measure timer(woo::Profile::cache);
    { ::engine::script::CacheTimer linking(cache.times,8); link(true); }
    prepare_native();
    return;
  }
  events = std::move(p.events);
  lower();
  if (error) return;
  link(false);
  cache.times=nullptr;
  prepare_native();
}

script_engine::~script_engine() { blocks.clear(); }

/* script_machine */

script_machine::script_machine(script_engine* the_engine)
{
	assert(!the_engine->get_error());
	engine = the_engine;

	error = false;
	bTerminate = false;
}

script_machine::~script_machine() {
  if (retirement) arena.retire(*retirement);
}

script_machine::environment* script_machine::new_environment(environment* parent, script_engine::block* b) {
  auto* result = arena.acquire();
  if (!parent) first_using_environment = result;
  result->parent = parent;
  // Copy the nearest activation of each lexical level. Calls may recurse
  // or jump out to a sibling, so the dynamic chain need not be monotone.
  if (parent) {
    result->display = parent->display;
    auto const level = parent->sub->level;
    if (result->display.size()<=level) result->display.resize(level+1);
    result->display[level]=parent;
  } else result->display.clear();
  result->ref_count  = 1;
  result->sub        = b;
  result->ip         = 0;
  result->has_result = false;
  return result;
}

void script_machine::dispose_environment(environment* object) {
  assert(object->ref_count == 0);
  arena.recycle(object);
}

void script_machine::run() {
  if (first_using_environment) return;
  woo::Measure timer(woo::Profile::vm_bytecode);
  if (bTerminate) return;

  assert(!error);
  if (first_using_environment == NULL) {
    woo::StartupScope startup;
    error_line = -1;
    threads.clear();
    threads.push_back(new_environment(NULL, engine->main_block));
    current_thread_index = 0;
    finished             = false;
    stopped              = false;
    resuming             = false;

    while (!finished && !bTerminate) { advance(timer.p != nullptr); }
  }
}

void script_machine::resume() {
  woo::Measure timer(woo::Profile::vm_bytecode);
  if (bTerminate) return;

  assert(!error);
  assert(stopped);
  stopped  = false;
  finished = false;
  resuming = true;
  while (!finished && !bTerminate) { advance(timer.p != nullptr); }
}

void script_machine::call(std::string event_name) {
  woo::StartupScope startup(woo::Profile::current && (event_name == "Initialize" || event_name == "Loading"));
  woo::Measure      timer(woo::Profile::vm_bytecode);
  if (bTerminate) return;

  assert(!error);
  assert(!stopped);
  if (auto event_it = engine->events.find(event_name); event_it != engine->events.end()) {
    run();  // 念のため

    int threadIndex      = current_thread_index;
    current_thread_index = 0;

    script_engine::block* event = event_it->second;
    if (!event->fast) ++threads[0]->ref_count;
    threads[0] = new_environment(threads[0], event);

    finished         = false;
    environment* epp = threads[0]->parent->parent;
    call_start_parent_environment_list.push_back(epp);
    while (!finished && !bTerminate) { advance(timer.p != nullptr); }
    call_start_parent_environment_list.pop_back();
    finished             = false;
    current_thread_index = threadIndex;
  }
}

bool script_machine::has_event(std::string event_name) {
  assert(!error);
  return engine->events.find(event_name) != engine->events.end();
}

int script_machine::get_current_line() {
  environment* current = threads.at[current_thread_index];
  if (current->ip >= current->sub->body.size()) return error_line;
  auto const* c = &current->sub->body[current->ip];
  return c->line;
}

void script_machine::advance(bool profiling) {
  using enum ::engine::script::Op;
  auto* profile = profiling ? woo::Profile::current : nullptr;
  do {
    assert(current_thread_index < threads.length);
    environment* current = threads.at[current_thread_index];

    woo::Order::mark(woo::Order::task,current_thread_index,current->ip);
    auto const body = current->sub->body;
    if (current->ip >= body.size()) {
      environment* removing = current;
      current               = current->parent;

      bool bFinish = false;
      if (current == NULL) bFinish = true;
      else {
        if (call_start_parent_environment_list.size() > 1) {
          environment* env = *call_start_parent_environment_list.rbegin();
          if (current == env) bFinish = true;
        }
      }

      if (bFinish) {
        finished = true;
      } else {
        threads[current_thread_index] = current;

        if (removing->has_result) {
          assert(current != NULL && removing->variables.length > 0);
          current->stack.push_back(removing->variables.at[0]);
        } else if (removing->sub->kind == script_engine::bk_microthread) {
          threads.erase(threads.begin() + current_thread_index);
          yield();
        }

        assert(removing->stack.length == 0);

        for (;;) {
          --(removing->ref_count);
          if (removing->ref_count > 0) break;
          environment* next     = removing->parent;
          // A nonescaping synchronous call borrows its caller. Captured
          // parents retain their original lifetime across task suspension.
          bool const   borrowed = removing->sub->fast;
          dispose_environment(removing);
          if (borrowed) break;
          removing = next;
        }
      }
    } else {
      auto suspend_counter = [&](unsigned index) {
        current->ip = index;
        // Consume each adjacent ready continuation once, in scheduler
        // order. Stop at the main event, a different PC, an exhausted
        // counter or a type change. Never scan beyond a runnable task.
        while (current_thread_index > 1) {
          auto* next = threads.at[current_thread_index-1];
          if (next->sub != current->sub || next->ip != index || !next->stack.length) break;
          auto& n = next->stack.back();
          if (!n.numeric() || !(n.number()>0.)) break;
          n.set(&real_descriptor,n.number()-1.);
          --current_thread_index;
        }
        yield();
      };
      // Keep the PC local until a call, suspension or block boundary.
      auto ip = current->ip;
      do {
        auto const* c = &body[ip];
        woo::Profile::Dispatch dispatch(profile,static_cast<unsigned>(c->command));
        if(c->numeric & ::engine::script::expression_head) {
          auto const& locals=current->variables;
          auto const& globals=first_using_environment->variables;
          ::engine::script::Batch packet{locals.at,globals.at,locals.length,globals.length};
          if (auto* outer = current->parent) {
            packet.outer = outer->variables.at;
            packet.outer_count = outer->variables.length;
            packet.outer_level = outer->sub->level;
          }
          unsigned const site=static_cast<unsigned>(c-engine->program.code.data());
          RegionCall callsite{data,profile,&error_line,{}};
          packet.context=&callsite;
          if(engine->native.pending())engine->native.activate(engine->program,site,false);
          auto span=engine->native.evaluate(site, packet,engine->constants.data());
          if(packet.missing_level) {
            if(auto* frame=current->owner(packet.missing_level)){
              packet.outer_level=packet.missing_level;
              packet.outer=frame->variables.at;
              packet.outer_count=frame->variables.length;
              span=engine->native.evaluate(site,packet,engine->constants.data());
            }
          }
          if(profile && profile->op_detail && (span.resume!=~0u||span.consumed))++profile->native_steps[dispatch.op];
          if(packet.failed)std::rethrow_exception(callsite.failure);
          if(span.resume!=~0u){
            ip=span.resume;
            if(profile){++profile->native_hits;++profile->native_turns;}
            continue;
          }
          if(span.consumed){
            ip+=span.consumed;
            if(profile){++profile->native_hits;++profile->native_turns;}
            if (ip < body.size() && body[ip].arg == span.produced && body[ip].numeric >= first_leaf &&
                body[ip].numeric < logical_not && (body[ip].command == pc_call || body[ip].command == pc_call_and_push_result)) {
              // A complete group of numeric arguments can stay unboxed up
              // to a non-reentrant binding, including cross-include calls.
              auto const& call = body[ip++];
              auto const id = static_cast<NumericBinding>(call.numeric - first_leaf);
              error_line = call.line;
              if (profile) profile->begin_binding();
              auto const out = id <= NumericBinding::atan2 ?
                evaluate(id,packet.results[0],span.produced == 2 ? packet.results[1] : 0.) :
                object_leaf(id,data,packet.results.data());
              if (profile) {
                if (profile->detail) profile->charge(engine->targets[call.operand]->name);
                profile->enter(woo::Profile::vm_bytecode);
              }
              if (call.command == pc_call_and_push_result) {
                if (id == NumericBinding::deleted) current->stack.push_back(value(&bool_descriptor,out!=0.));
                else if (id <= NumericBinding::get_angle || id == NumericBinding::render_z || id == NumericBinding::shot_a1 || id == NumericBinding::player_x || id == NumericBinding::player_y)
                  current->stack.push_back(value(&real_descriptor,out));
                else current->stack.push_back(value{});
              }
            } else {
              auto& stack = current->stack;
              while (stack.capacity - stack.length < span.produced) stack.expand();
              for (unsigned n=0;n<span.produced;++n) stack.at[stack.length++].set(&real_descriptor,packet.results[n]);
            }
            continue;
          }
        }
        ++(ip);

        // Transfer a run of plain arguments in source order. Stop at any
        // writable operand, unresolved name or specialization boundary.
        // The slow path still owns error reporting at the original PC.
        while (c->command == script_engine::pc_push_variable || c->command == script_engine::pc_push_value) {
          auto load = [&](auto const& op) -> value* {
            if (op.command == script_engine::pc_push_value) return &engine->constants[op.operand];
            auto* owner = op.operand ? current->owner(op.operand) : first_using_environment;
            if (!owner || op.arg >= owner->variables.length) return nullptr;
            auto* slot = &owner->variables.at[op.arg];
            return slot->has_data() ? slot : nullptr;
          };
          auto* lhs = load(*c);
          if (!lhs) break;
          if ((c->numeric & 1u) && lhs->numeric()) {
            auto* rhs = load(c[1]);
            if (rhs && rhs->numeric()) {
              auto const x = lhs->number(), y = rhs->number();
              if (c[2].primitive == ::engine::script::Primitive::compare) {
                if (ip + 2 >= body.size()) break;
                bool test;
                switch (c[3].command) {
                case script_engine::pc_compare_e : test = x == y; break;
                case script_engine::pc_compare_ne: test = x != y; break;
                case script_engine::pc_compare_g : test = !(x <= y); break;
                case script_engine::pc_compare_ge: test = !(x < y); break;
                case script_engine::pc_compare_l : test = x < y; break;
                case script_engine::pc_compare_le: test = x <= y; break;
                default                          : goto slow_operand;
                }
                if (ip + 3 < body.size() &&
                    (c[4].command == script_engine::pc_case_if_not || c[4].command == script_engine::pc_case_if)) {
                  ip = test == (c[4].command == script_engine::pc_case_if) ? c[4].operand : ip + 4;
                } else {
                  current->stack.push_back(value(&bool_descriptor, test));
                  ip += 3;
                }
              } else {
                auto const result = numeric_binary(c[2].primitive, x, y);
                if (ip + 2 < body.size() && c[3].command == script_engine::pc_assign &&
                    c->command == script_engine::pc_push_variable && c->operand == c[3].operand && c->arg == c[3].arg) {
                  lhs->set(&real_descriptor, result);
                  ip += 3;
                } else {
                  current->stack.push_back(value(&real_descriptor, result));
                  ip += 2;
                }
              }
              goto next_instruction;
            }
          }
          // One-input native leaves consume the variable without a VM
          // push/pop pair. Lookup and fault reporting still use the call PC.
          if (ip < body.size() && body[ip].numeric >= first_leaf &&
              body[ip].numeric < logical_not &&
              body[ip].arg == 1 && lhs->numeric() && body[ip].command == pc_call_and_push_result) {
            auto const id = static_cast<NumericBinding>(body[ip].numeric - first_leaf);
            double const input = lhs->number();
            error_line = body[ip].line;
            if (profile) profile->begin_binding();
            auto const out = id <= NumericBinding::atan2 ? evaluate(id,input,0.) : object_leaf(id,data,&input);
            if (profile) {
              if (profile->detail) profile->charge(engine->targets[body[ip].operand]->name);
              profile->enter(woo::Profile::vm_bytecode);
            }
            ++ip;
            if (id == NumericBinding::deleted) {
              bool test = out != 0.;
              if (ip < body.size() && body[ip].numeric == logical_not) {
                ++ip;
                test = !test;
              }
              if (ip < body.size() && (body[ip].command == pc_loop_if || body[ip].command == pc_case_if_not ||
                                       body[ip].command == pc_case_if))
                ip = test == (body[ip].command == pc_case_if) ? body[ip].operand : ip + 1;
              else current->stack.push_back(value(&bool_descriptor,test));
            }
            else current->stack.push_back(value(&real_descriptor,out));
            goto next_instruction;
          }
          // Compact character arrays have the same unsigned code point
          // order as Woo's recursive compare. A mismatch in the type or
          // representation still takes the checked interpreter path.
          if ((c->numeric & 1u) && c[2].primitive == ::engine::script::Primitive::compare &&
              ip + 3 < body.size() && (c[3].command == pc_compare_e || c[3].command == pc_compare_ne) &&
              (c[4].command == pc_case_if_not || c[4].command == pc_case_if)) {
            auto const* rhs = load(c[1]);
            if (rhs && !lhs->points().empty() && !rhs->points().empty() && lhs->get_type() == rhs->get_type()) {
              bool const equal = lhs->points() == rhs->points();
              bool const test = equal == (c[3].command == pc_compare_e);
              ip = test == (c[4].command == pc_case_if) ? c[4].operand : ip + 4;
              goto next_instruction;
            }
          }
          if (c->primitive != ::engine::script::Primitive::none) break;
          current->stack.push_back(*lhs);
          if (ip == body.size()) goto next_instruction;
          if(body[ip].numeric & ::engine::script::expression_head)goto next_instruction;
          c = &body[ip++];
        }
slow_operand:
        switch (c->command) {
        case script_engine::pc_assign: {
          stack_t* stack = &current->stack;
          assert(stack->length > 0);
          for (environment* i = c->operand ? current->owner(c->operand) : first_using_environment; i; i = nullptr) {
            if (i->sub->level == c->operand) {
              variables_t* vars = &i->variables;
              if (vars->length <= c->arg) {
                while (vars->capacity <= c->arg) vars->expand();
                vars->length = c->arg + 1;
              }
              value* dest = &(vars->at[c->arg]);
              value* src  = &stack->at[stack->length - 1];
              if (src->numeric() && dest->numeric()) {
                dest->set(&real_descriptor, src->number());
                --stack->length;
                break;
              }
              if (
                dest->has_data()
                && dest->get_type() != src->get_type()
                && !(
                  dest->get_type()->get_kind() == type_data::tk_array
                  && src->get_type()->get_kind() == type_data::tk_array
                  && (dest->length_as_array() > 0 || src->length_as_array() > 0)
                )
              ) {
                std::wstring error;
                error += L"A variable was changing it's value type.\r\n";
                error += L"(代入によって型が変えられようとしました)";
                error_line = c->line;
                raise_error(error);
              }
              *dest = std::move(*src);
              stack->pop_back();
              break;
            }
          }
        } break;

        case script_engine::pc_check_index: {
          error_line = c->line;
          auto& stack = current->stack;
          // Keep the checked base and subscript alive across calls or a yielding RHS.
          index_writable(this, 2, stack.at + stack.length - 2);
          break;
        }
        case script_engine::pc_assign_writable: {
          error_line = c->line;
          auto& stack = current->stack;
          auto  next  = std::move(stack.back());
          stack.pop_back();
          auto const index = static_cast<unsigned>(stack.back().as_real());
          stack.pop_back();
          auto       checked = std::move(stack.back());
          auto const old     = checked.index_as_array(index);
          stack.pop_back();
          if (
            old.get_type() != next.get_type()
            && !(
              old.get_type()->get_kind() == type_data::tk_array
              && next.get_type()->get_kind() == type_data::tk_array
              && (old.length_as_array() || next.length_as_array())
            )
          ) {
            raise_error(L"A variable was changing it's value type.\r\n(代入によって型が変えられようとしました)");
            break;
          }
          for (auto* i = current; i; i = i->parent)
            if (i->sub->level == c->operand) {
              auto& dest = i->variables.at[c->arg];
              if (!dest.shares(checked)) break;
              checked = value{};
              if (index >= dest.length_as_array()) raise_error(L"Array index out of bounds.");
              else dest.write_index(index, next);
              break;
            }
          break;
        }

        case script_engine::pc_break_loop:
        case script_engine::pc_break_routine:
          ip = static_cast<unsigned>(body.size());
          for (environment* i = current; i != NULL; i = i->parent) {
            i->ip = i->sub->body.size();

            if (c->command == script_engine::pc_break_loop) {
              if (i->sub->kind == script_engine::bk_loop) {
                environment* e = i->parent;
                assert(e != NULL);
                do ++(e->ip);
                while (e->sub->body[e->ip - 1].command != script_engine::pc_loop_back);
                break;
              }
            } else {
              if (
                i->sub->kind == script_engine::bk_sub
                || i->sub->kind == script_engine::bk_function
                || i->sub->kind == script_engine::bk_microthread
              )
                break;
              else if (i->sub->kind == script_engine::bk_loop) i->parent->stack.clear(); /*小細工もいいところ*/
            }
          }
          break;

        case script_engine::pc_call                :
        case script_engine::pc_call_and_push_result: {
          error_line = c->line;
          stack_t* current_stack = &current->stack;
          assert(current_stack->length >= c->arg);
          using enum ::engine::script::Primitive;

          if (c->numeric == logical_not) {
            auto& top = current_stack->back();
            top.set(&bool_descriptor,!top.as_boolean());
            break;
          }
          if (c->numeric >= first_leaf && c->numeric < logical_not) {
            auto const id = static_cast<NumericBinding>(c->numeric-first_leaf);
            if (!c->arg && current_stack->length==current_stack->capacity) current_stack->expand();
            auto* args = current_stack->at + current_stack->length - c->arg;
            double cells[6];
            unsigned n = 0;
            while (n < c->arg && args[n].numeric()) {
              cells[n] = args[n].number();
              ++n;
            }
            if (n == c->arg) {
              if (profile) profile->begin_binding();
              auto const out = id <= NumericBinding::atan2 ? evaluate(id,cells[0],n == 2 ? cells[1] : 0.)
                                                           : object_leaf(id,data,cells);
              if (profile) {
                if (profile->detail) profile->charge(engine->targets[c->operand]->name);
                profile->enter(woo::Profile::vm_bytecode);
              }
              current_stack->length -= n;
              if (c->command == pc_call_and_push_result) {
                if (id == NumericBinding::deleted) args->set(&bool_descriptor,out != 0.);
                else if (id <= NumericBinding::get_angle || id == NumericBinding::render_z || id == NumericBinding::shot_a1 || id == NumericBinding::player_x || id == NumericBinding::player_y)
                  args->set(&real_descriptor,out);
                else *args = value{};
                ++current_stack->length;
              }
              break;
            }
          }
          if(c->numeric==inline_wait&&current_stack->back().numeric()){
            auto& counter=current_stack->back();
            auto const n=counter.number();
            if(n>0.){
              counter.set(&real_descriptor,n-1.);
              error_line=engine->targets[c->operand]->body[3].line;
              suspend_counter(ip-1);
              goto switch_frame;
            }
            current_stack->pop_back();
            break;
          }
          if (c->primitive != none && c->command == script_engine::pc_call_and_push_result) {
            auto* a = current_stack->at + current_stack->length - c->arg;
            if (c->primitive == length && a->has_data() && a->get_type()->get_kind() == type_data::tk_array) {
              a->set(&real_descriptor, static_cast<double>(a->length_as_array()));
              break;
            }
            if (
              c->primitive == index
              && a->has_data()
              && a->get_type()->get_kind() == type_data::tk_array
              && a[1].numeric()
            ) {
              double const n = a[1].number();
              if (n >= 0 && n < a->length_as_array() && static_cast<unsigned>(n) == n) {
                auto item = a->index_as_array(static_cast<unsigned>(n));
                --current_stack->length;
                *a = std::move(item);
                break;
              }
            }
            // Booleans and characters are ordered by the same integer
            // payload as the generic compare, without its recursive bridge.
            if (c->primitive == compare && !a->numeric() && a->has_data() && a[1].has_data() &&
                !a->owns_array() && a->get_type() == a[1].get_type()) {
              auto const left = a->as_real(), right = a[1].as_real();
              a->set(&real_descriptor, left == right ? 0. : left < right ? -1. : 1.);
              --current_stack->length;
              break;
            }
            if (c->numeric || (a->numeric() && (c->arg == 1 || a[1].numeric()))) {
              auto const x = a[0].number(), y = c->arg == 2 ? a[1].number() : 0.;
              double     out;
              switch (c->primitive) {
              case add    : out = x + y; break;
              case sub    : out = x - y; break;
              case mul    : out = x * y; break;
              case div    : out = x / y; break;
              case compare: {
                out = (x == y) ? 0. : (x < y) ? -1. : 1.;
                if (ip == body.size()) break;
                bool test;
                switch (c[1].command) {
                case script_engine::pc_compare_e : test = out == 0.; break;
                case script_engine::pc_compare_g : test = out > 0.; break;
                case script_engine::pc_compare_ge: test = out >= 0.; break;
                case script_engine::pc_compare_l : test = out < 0.; break;
                case script_engine::pc_compare_le: test = out <= 0.; break;
                case script_engine::pc_compare_ne: test = out != 0.; break;
                default                          : goto plain_result;
                }
                ++ip;
                --current_stack->length;
                if (
                  ip < body.size()
                  && (c[2].command == script_engine::pc_case_if || c[2].command == script_engine::pc_case_if_not)
                ) {
                  --current_stack->length;
                  ip = test == (c[2].command == script_engine::pc_case_if) ? c[2].operand : ip + 1;
                } else a->set(engine->get_boolean_type(), test);
                continue;
              }
              case negate     : out = -x; break;
              case predecessor: out = x - 1.; break;
              case successor  : out = x + 1.; break;
              default         : goto slow;
              }
plain_result:
              if (c->arg == 2) --current_stack->length;
              a->set(&real_descriptor, out);
              break;
            }
          }
slow:
          current->ip  = ip;
          auto* target = engine->targets[c->operand];
          auto transfer = [](environment* frame, stack_t* stack, unsigned count) {
            if (!count) return;
            auto const callee = frame->sub->body;
            auto* args = stack->at + stack->length - count;
            unsigned k = 0;
            // Only consecutive parameter slots of the new lexical frame
            // are private. Keep the source order, including duplicate names.
            while (k < count && k < callee.size() && callee[k].command == pc_assign &&
                   callee[k].operand == frame->sub->level && callee[k].arg == frame->variables.length &&
                   frame->variables.length < frame->variables.capacity) {
              frame->variables.at[frame->variables.length++] = std::move(args[k]);
              ++k;
            }
            frame->ip = k;
            for (unsigned i = count; i > k; --i) frame->stack.push_back(std::move(args[i-1]));
            stack->length -= count;
          };
          if (target->func != NULL) {
            // ネイティブ呼び出し
            value* argv = c->arg ? current_stack->at + current_stack->length - c->arg : nullptr;
            bool const timed = profiling && target->externalBinding;
            auto const previous = timed ? profile->active : woo::Profile::vm_bytecode;
            if (timed) [[unlikely]]
              profile->begin_binding();
            // Only explicitly registered leaf bindings may bypass the VM ABI.
            // These cannot yield, resize the operand stack or reenter a script.
            auto const id=target->numeric;
            bool direct=false;
            value ret;
            if(id!=NumericBinding::none && id<=NumericBinding::atan2 && (c->arg==1||c->arg==2) &&
               argv[0].numeric() && (c->arg==1||argv[1].numeric())){
              direct=true;
              ret.set(&real_descriptor,evaluate(id,argv[0].number(),c->arg==2?argv[1].number():0.));
            }
            if(!direct)ret=target->func(this,c->arg,argv);
            if (timed) [[unlikely]] {
              if (profile->detail) profile->charge(target->name);
              profile->enter(previous);
            }
            if (stopped) {
              ip = --current->ip;
            } else {
              resuming = false;
              // Drop only owning arguments. The first argument becomes the result
              // slot in place, including when a callback has relocated the stack.
              bool const push = c->command == script_engine::pc_call_and_push_result;
              if (c->arg) {
                auto* dst = current_stack->at + current_stack->length - c->arg;
                for (unsigned n = c->arg; n > unsigned(push); --n)
                  if (dst[n - 1].owns_array()) dst[n - 1] = value{};
                if (push) *dst = std::move(ret);
                current_stack->length -= c->arg - unsigned(push);
              } else if (push) current_stack->push_back(std::move(ret));
            }
            // A callback can replace threads[0] without setting stopped/finished.
            if (target->externalBinding && !direct &&
                (stopped || bTerminate || current_thread_index >= threads.length ||
                 threads.at[current_thread_index] != current || current->ip != ip)) goto switch_frame;
          } else if (target->kind == script_engine::bk_microthread) {
            // マイクロスレッド起動
            if (!target->fast) ++current->ref_count;
            environment* e = new_environment(current, target);
            ++current_thread_index;
            threads.insert(threads.begin() + current_thread_index, e);
            transfer(e, current_stack, c->arg);
            goto switch_frame;
          } else {
            // スクリプト間の呼び出し
            if (!target->fast) ++current->ref_count;
            environment* e                = new_environment(current, target);
            e->has_result                 = c->command == script_engine::pc_call_and_push_result;
            threads[current_thread_index] = e;
            transfer(e, current_stack, c->arg);
            goto switch_frame;
          }
        } break;

        case script_engine::pc_skip      :
        case script_engine::pc_case_begin:
        case script_engine::pc_case_end  : break;

        case script_engine::pc_case_if    :
        case script_engine::pc_case_if_not:
        case script_engine::pc_case_next  : {
          bool exit = true;
          if (c->command != script_engine::pc_case_next) {
            stack_t* current_stack = &current->stack;
            exit                   = current_stack->at[current_stack->length - 1].as_boolean();
            if (c->command == script_engine::pc_case_if_not) exit = !exit;
            current_stack->pop_back();
          }
          if (exit) ip = c->operand;
        } break;
        case script_engine::pc_compare_e :
        case script_engine::pc_compare_g :
        case script_engine::pc_compare_ge:
        case script_engine::pc_compare_l :
        case script_engine::pc_compare_le:
        case script_engine::pc_compare_ne: {
          stack_t* stack = &current->stack;
          value&   t     = stack->at[stack->length - 1];
          double   r     = t.as_real();
          bool     b;
          switch (c->command) {
          case script_engine::pc_compare_e : b = r == 0; break;
          case script_engine::pc_compare_g : b = r > 0; break;
          case script_engine::pc_compare_ge: b = r >= 0; break;
          case script_engine::pc_compare_l : b = r < 0; break;
          case script_engine::pc_compare_le: b = r <= 0; break;
          case script_engine::pc_compare_ne: b = r != 0; break;
          }
          t.set(engine->get_boolean_type(), b);
        } break;

        case script_engine::pc_dup: {
          stack_t* stack = &current->stack;
          // && and || keep the original value on the taken edge and
          // discard it on the other. No duplicate or CoW traffic needed.
          if (ip + 1 < body.size() && (c[1].command == pc_case_if_not || c[1].command == pc_case_if) &&
              c[2].command == pc_pop) {
            if (stack->back().as_boolean() == (c[1].command == pc_case_if)) ip = c[1].operand;
            else { stack->pop_back(); ip += 2; }
            break;
          }
          // Literal case labels cannot change the selector or yield.
          if (ip + 7 < body.size() && c[1].command == pc_push_value && c[2].primitive == ::engine::script::Primitive::compare &&
              c[2].command == pc_call_and_push_result && c[3].command == pc_compare_e &&
              c[4].command == pc_dup && c[5].command == pc_case_if && c[6].command == pc_pop &&
              c[7].command == pc_push_value && c[8].command == pc_case_if_not &&
              c[5].operand == ip + 7 && engine->constants[c[7].operand].get_type() == &bool_descriptor &&
              !engine->constants[c[7].operand].as_boolean() && stack->back().numeric() && engine->constants[c[1].operand].numeric()) {
            ip = stack->back().number() == engine->constants[c[1].operand].number() ? ip + 8 : c[8].operand;
            break;
          }
          assert(stack->length > 0);
          stack->push_back(stack->at[stack->length - 1]);
        } break;

        case script_engine::pc_dup2: {
          stack_t* stack = &current->stack;
          if (ip + 1 < body.size() && c[1].command == pc_call_and_push_result &&
              c[1].primitive == ::engine::script::Primitive::compare &&
              (c[2].command == pc_loop_ascent || c[2].command == pc_loop_descent) &&
              stack->at[stack->length-2].numeric() && stack->back().numeric()) {
            double const a = stack->at[stack->length-2].number(), b = stack->back().number();
            // Woo orders unordered operands after equal/less.
            bool const exit = c[2].command == pc_loop_ascent ? a <= b : !(a < b);
            ip = exit ? c[2].operand : ip + 2;
            break;
          }
          int      len   = stack->length;
          assert(len >= 2);
          stack->push_back(stack->at[len - 2]);
          stack->push_back(stack->at[len - 1]);
        } break;

        case script_engine::pc_loop_back: ip = c->operand; break;

        case script_engine::pc_loop_ascent: {
          error_line = c->line;
          stack_t* stack = &current->stack;
          value*   i     = &stack->at[stack->length - 1];
          if (i->as_real() <= 0) { ip = c->operand; }
          current->stack.pop_back();
        } break;

        case script_engine::pc_loop_descent: {
          error_line = c->line;
          stack_t* stack = &current->stack;
          value*   i     = &stack->at[stack->length - 1];
          if (i->as_real() >= 0) { ip = c->operand; }
          current->stack.pop_back();
        } break;

        case script_engine::pc_loop_count: {
          error_line = c->line;
          stack_t* stack = &current->stack;
          value*   i     = &stack->at[stack->length - 1];
          assert(i->get_type()->get_kind() == type_data::tk_real);
          double r = i->as_real();
          if(!c->arg&&r>0.&&r<=static_cast<double>(UINT_MAX)&&engine->jit!=::engine::script::Jit::off){
            using namespace ::engine::script;
            unsigned const index = ip - 1;
            auto const trips = static_cast<unsigned>(std::ceil(r));
            auto const pc=engine->program.blocks[current->sub->id].begin + index;
            if(engine->native.pending())engine->native.activate(engine->program,pc,true);
            if(auto const* trace=engine->native.lookup({pc,trips})){
              std::array<value*,Trace::registers> sources;
              std::array<double,Trace::registers> cells;
              unsigned k=0;
              for(;k<trace->size;++k){
                auto const& input=trace->inputs[k];
                auto* owner=input.level?current:first_using_environment;
                owner=current->owner(input.level);
                if(!owner||input.slot>=owner->variables.length)break;
                auto* v=&owner->variables.at[input.slot];
                sources[k]=v;
                if(input.index==Operand::scalar){
                  if(!v->numeric())break;
                  cells[k]=v->number();
                }else{
                  if(!v->numbers()||input.index>=v->length_as_array())break;
                  cells[k]=v->index_as_array(input.index).number();
                }
              }
              if(k==trace->size){
                // No side effects before all guards pass. Only identical
                // ready continuations operating entirely on globals may
                // share a register file, in descending scheduler order.
                unsigned run=trips;
                if(trace->suspend){
                  i->set(&real_descriptor,r-1.);
                  current->ip=index;
                  run=1;
                  if(trace->shared){
                    while(run<current_thread_index){
                      auto* next=threads.at[current_thread_index-run];
                      if(next->sub!=current->sub||next->ip!=index||!next->stack.length)break;
                      auto& count=next->stack.back();
                      if(!count.numeric()||!(count.number()>0.))break;
                      count.set(&real_descriptor,count.number()-1.);
                      ++run;
                    }
                  }
                }
                engine->native.execute(*trace,cells,run);
                for(unsigned j=0;j<trace->size;++j){
                  auto const& dest=trace->inputs[j];
                  if(!dest.written)continue;
                  if(dest.index==Operand::scalar)sources[j]->set(&real_descriptor,cells[j]);
                  else sources[j]->write_index(dest.index,value(&real_descriptor,cells[j]));
                }
                if(profile){++profile->native_hits;profile->native_turns+=run;}
                if(trace->suspend){
                  error_line=body[c->operand-2].line;
                  current_thread_index-=run-1;
                  yield();
                  goto switch_frame;
                }
                ip=c->operand;
                break;
              }
            }
          }
          if (r > 0) {
            i->set(engine->get_real_type(), r - 1);
            // The double counter preserves fractional counts and values
            // above 2^53. Consume exactly one scheduler turn per yield.
            if (c->arg) {
              error_line  = c[1].line;
              if (c[1].operand == ip-1) suspend_counter(ip-1);
              else {
                current->ip = c[1].operand;
                yield();
              }
              goto switch_frame;
            }
          } else ip = c->operand;
        } break;

        case script_engine::pc_loop_if: {
          error_line = c->line;
          stack_t*   stack     = &current->stack;
          bool const condition = stack->at[stack->length - 1].as_boolean();
          current->stack.pop_back();
          if (!condition) { ip = c->operand; }
        } break;

        case script_engine::pc_pop:
          assert(current->stack.length > 0);
          current->stack.pop_back();
          break;

        case script_engine::pc_push_value:
          if (
            c->primitive != ::engine::script::Primitive::none
            && current->stack.length
            && current->stack.back().numeric()
          ) {
            auto& top = current->stack.back();
            top.set(
              &real_descriptor, numeric_binary(c->primitive, top.number(), engine->constants[c->operand].number())
            );
            ++ip;
          } else current->stack.push_back(engine->constants[c->operand]);
          break;

        case script_engine::pc_push_variable:
        case script_engine::pc_push_variable_writable:
          for (environment* i = c->operand ? current->owner(c->operand) : first_using_environment; i; i = nullptr) {
            if (i->sub->level == c->operand) {
              variables_t* vars = &i->variables;
              if (vars->length <= c->arg || !((*vars).at[c->arg].has_data())) {
                std::wstring error;
                error += L"you are using a variable that has not been set yet.\r\n";
                error += L"(一回も代入していない変数を使おうとしました)";
                error_line = c->line;
                raise_error(error);
              } else {
                value* var = &(*vars).at[c->arg];

                if (c->primitive != ::engine::script::Primitive::none) {
                  using enum ::engine::script::Primitive;
                  if (c->command == script_engine::pc_push_variable && var->numeric()) {
                    if (c->primitive == successor || c->primitive == predecessor) {
                      var->set(&real_descriptor, c->primitive == successor ? var->number() + 1. : var->number() - 1.);
                      ip += 2;
                      break;
                    }
                    auto const&  op    = c[1];
                    value const* right = nullptr;
                    if (op.command == script_engine::pc_push_value) right = &engine->constants[op.operand];
                    else if (op.operand == c->operand && op.arg < vars->length) right = &vars->at[op.arg];
                    if (right && right->numeric()) {
                      var->set(&real_descriptor, numeric_binary(c->primitive, var->number(), right->number()));
                      ip += 3;
                      break;
                    }
                  } else if (c->command == script_engine::pc_push_variable_writable && var->numbers()) {
                    auto const& dst = engine->constants[c[1].operand];
                    auto const& src = engine->constants[c[4].operand];
                    auto const& rhs = engine->constants[c[6].operand];
                    if (dst.numeric() && src.numeric() && rhs.numeric()) {
                      auto const a = dst.number(), b = src.number();
                      auto const n = var->length_as_array();
                      if (
                        a >= 0
                        && a < n
                        && b >= 0
                        && b < n
                        && static_cast<unsigned>(a) == a
                        && static_cast<unsigned>(b) == b
                      ) {
                        auto const x = var->index_as_array(static_cast<unsigned>(b)).number();
                        var->write_index(
                          static_cast<unsigned>(a),
                          value(&real_descriptor, numeric_binary(c->primitive, x, rhs.number()))
                        );
                        ip += 8;
                        break;
                      }
                    }
                  }
                }
                if (c->command == script_engine::pc_push_variable_writable) var->unique();
                current->stack.push_back(*var);
              }
              break;
            }
          }
          break;

        case script_engine::pc_swap: {
          int len = current->stack.length;
          assert(len >= 2);
          std::swap(current->stack[len - 1], current->stack[len - 2]);
        } break;

        case script_engine::pc_yield:
          current->ip = c->operand;
          yield();
          goto switch_frame;

        default: assert(false);
        }
next_instruction:;
      } while (!finished && ip < body.size());
      current->ip = ip;
    }
switch_frame:;
  } while (!finished && !bTerminate);
}
