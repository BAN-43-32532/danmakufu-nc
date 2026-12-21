#include <cstring>
#include <cassert>
#include <cctype>
#include <clocale>
#include <cstdio>
#include "GstdUtility.hpp"
import std;
#include "Order.hpp"
#include "FrameProfile.hpp"
#include "Script.hpp"

#include <windows.h>
import dnc.engine.math;
import dnc.engine.unicode;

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
	std::wstring error_message;
	void fail(std::wstring_view message) {
	    if (error_message.empty()) error_message = message;
	    next = tk_end;
	}
	std::string word;
	double real_value;
	char32_t char_value{};
	std::wstring string_value;
	int line;

	scanner(char const* source, char const* end, ::engine::script::SyntaxFeatures features)
		: syntax(features), current(source)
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
		: syntax(source.syntax), encoding(source.encoding)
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


private:
    ::engine::script::SyntaxFeatures syntax;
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
            if (ch1 == L'/' && !syntax.slash_comments) return fail(L"Slash comments disabled");
            if (ch1 == L'#' && !syntax.include_directive) {
                int i=1;
                while(index_from_current_char(i)==L' ' || index_from_current_char(i)==L'\t') ++i;
                constexpr std::wstring_view directive=L"include";
                if(std::ranges::all_of(directive,[&](wchar_t c){return index_from_current_char(i++)==c;}) &&
                   !iswalnum(index_from_current_char(i)) && index_from_current_char(i)!=L'_')
                    return fail(L"#include disabled");
            }
			if (ch1 == L'#' || ch2 == L'/') {
				do {
					ch1 = next_char();
				} while (ch1 && ch1 != L'\r' && ch1 != L'\n');
			} else {
				next_char();
				ch1 = next_char();
				ch2 = index_from_current_char(1);
				while (ch1 != L'*' || ch2 != L'/') {
     if (!ch1) return fail(L"Unterminated comment");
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
	if (!error_message.empty()) return;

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
			return fail(error);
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
				if (!ch) return fail(L"Unterminated string literal");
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
				if (!ch) return fail(L"Unterminated string literal");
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
				return fail(L"文字型の値の長さは1だけです");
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
			return fail(error);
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

	if (!std::isfinite(index_1) || index_1 != std::trunc(index_1)) {
		std::wstring error;
		error += L"Array slicing does not allow to period.\r\n";
		error += L"(開始位置に小数点以下があります)";
		machine->raise_error(error);
		return value();
	}

	double index_2 = argv[2].as_real();

	if (!std::isfinite(index_2) || index_2 != std::trunc(index_2)) {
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
	unsigned const end = static_cast<unsigned>(index_2);
	for (unsigned i = static_cast<unsigned>(index_1); i < end; ++i) {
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
	unsigned const length = argv[0].length_as_array();

	if (!std::isfinite(index_1) || index_1 != std::trunc(index_1)) {
		std::wstring error;
		error += L"Array erasing does not allow to period.\r\n";
		error += L"(削除位置に小数点以下があります)";
		machine->raise_error(error);
		return value();
	}

	if (index_1 < 0 || index_1 >= length) {
		std::wstring error;
		error += L"Array index out of bounds.\r\n";
		error += L"(配列のサイズを超えています)";
		machine->raise_error(error);
		return value();
	}

	value result(argv[0].get_type(), std::wstring());
	unsigned const pos = static_cast<unsigned>(index_1);
	for (unsigned i = 0; i < pos; ++i) {
		result.append(result.get_type(), argv[0].index_as_array(i));
	}
	for (unsigned i = pos + 1; i < length; ++i) {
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

    if (!argv[0].owns_array()) {
        machine->raise_error(L"This variables does not allow to array append operation.\r\n(配列以外にappendを使いました)");
        return {};
    }
    if (argv[0].length_as_array() && argv[0].get_type()->get_element() != argv[1].get_type()) {
        machine->raise_error(L"variable type mismatch\r\n(型が一致しません)");
        return {};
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
	{ "round", round, 1, Leaf{} },
	{ "trunc", truncate, 1, Leaf{} },
	{ "truncate", truncate, 1 },
	{ "ceil", ceil, 1, Leaf{} },
	{ "floor", floor, 1, Leaf{} },
	{ "absolute", absolute, 1, Leaf{} },
	{ "add", add, 2 },
	{ "subtract", subtract, 2 },
	{ "multiply", multiply, 2 },
	{ "divide", divide, 2 },
	{ "remainder", remainder, 2 },
	{ "modc", modc, 2, Leaf{} },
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
	int error_line{};
	void fail(std::wstring_view message, int line) {
	    if (error) return;
	    error = true;
	    error_line = line;
	    error_message = message;
	    lex->next = tk_end;
	}
	bool advance() { lex->advance(); return !failed(*lex); }
	bool failed(scanner const& cursor) {
	    if (!cursor.error_message.empty()) fail(cursor.error_message, cursor.line);
	    return error;
	}
	std::map<std::string, script_engine::block*, std::less<>> events;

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

	if (!advance()) return;

	scan_current_scope(0, NULL, false);
	if (error) return;
	parse_statements(engine->main_block);
	if (error) return;
	if (lex->next != tk_end) {
		std::wstring error;
		error += L"Unable to be interpreted (Don't forget \";\"s).\r\n";
		error += L"(解釈できないものがあります(「;」を忘れていませんか))";
		fail(error, lex->line);
	}
}

void parser::register_function(function const& func, bool external, bool cached)
{
	symbol s;
	s.level = 0;
	s.sub = engine->new_block(0, script_engine::bk_function);
	s.sub->arguments = func.arguments;
	if (!cached || woo::Profile::detail_enabled.load(std::memory_order_relaxed)) s.sub->name = func.name;
	s.sub->func = func.func;
	s.sub->externalBinding = external;
 s.sub->numeric = func.numeric;
 s.sub->leaf = func.leaf;
 if (external) s.sub->effects = func.effects;
 s.sub->return_kind = func.return_kind;
 s.sub->direct = func.direct;
 s.sub->literal=func.literal;
 s.sub->number=func.number;
	s.variable = -1;
	if (!cached) frame[0][s.sub->name] = s;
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
    lex2.nested_token(); if (failed(lex2)) return;
    continue;
  }
		switch (lex2.next) {
		case tk_open_cur:
if(auto end=closing_braces.find(lex2.current);end!=closing_braces.end()){
 lex2.current=end->second.position;
 lex2.line=end->second.line;
 lex2.advance(); if (failed(lex2)) return;
 break;
}
openings.push_back(lex2.current);
++cur;
    lex2.nested_token(); if (failed(lex2)) return;
			break;
		case tk_close_cur:
if(!openings.empty()){
 closing_braces.emplace(openings.back(), Cursor{lex2.current,lex2.line});
 openings.pop_back();
}
--cur;
    if (cur > 0) lex2.nested_token();
    else lex2.advance();
    if (failed(lex2)) return;
			break;
		case tk_at:
		case tk_SUB:
		case tk_FUNCTION:
		case tk_TASK: {
			token_kind type = lex2.next;
			lex2.advance(); if (failed(lex2)) return;
			if (cur == 0) {
				if ((*current_frame).find(lex2.word) != (*current_frame).end()) {
					std::wstring error;
					error += L"Functions and variables of the same name are declared in the same scope.\r\n";
					error += L"(同じスコープで同名のルーチンが複数宣言されています)";
					return fail(error, lex2.line);
				}
				script_engine::block_kind kind = (type == tk_SUB || type == tk_at) ? script_engine::bk_sub : (type == tk_FUNCTION) ? script_engine::bk_function : script_engine::bk_microthread;

				symbol s;
				s.level = level;
				s.sub = engine->new_block(level + 1, kind);
				s.sub->name = lex2.word;
				s.sub->func = NULL;
				s.variable = -1;
				(*current_frame)[lex2.word] = s;
				lex2.advance(); if (failed(lex2)) return;
				if (kind != script_engine::bk_sub && lex2.next == tk_open_par) {
					lex2.advance(); if (failed(lex2)) return;
					while (lex2.next == tk_word || lex2.next == tk_LET || lex2.next == tk_REAL) {
						++(s.sub->arguments);
						if (lex2.next == tk_LET || lex2.next == tk_REAL)
							{ lex2.advance(); if (failed(lex2)) return; }
						if (lex2.next == tk_word)
							{ lex2.advance(); if (failed(lex2)) return; }
						if (lex2.next != tk_comma)
							break;
						lex2.advance(); if (failed(lex2)) return;
					}
				}
			}
		} break;
		case tk_REAL:
		case tk_LET:
			lex2.advance(); if (failed(lex2)) return;
			if (cur == 0) {
#ifdef __SCRIPT_H__NO_CHECK_DUPLICATED
				if (lex2.word == "result") {
#endif
					if ((*current_frame).find(lex2.word) != (*current_frame).end()) {
						std::wstring error;
						error += L"Variables of the same name are declared in the same scope.\r\n";
						error += L"(同じスコープで同名の変数が複数宣言されています)";
						return fail(error, lex2.line);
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

				lex2.advance(); if (failed(lex2)) return;
			}
			break;
		default:
			lex2.advance(); if (failed(lex2)) return;
			break;
		}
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
		return fail(error, lex->line);
	}

	block->codes.push_back(script_engine::code(lex->line, script_engine::pc_call_and_push_result, s->sub, clauses));
}

void parser::parse_parentheses(script_engine::block* block)
{
	if (lex->next != tk_open_par) {
		std::wstring error;
		error += L"\"(\" is nessasary.\r\n";
		error += L"(\"(\"が必要です)";
		return fail(error, lex->line);
	}
	if (!advance()) return;

	parse_expression(block);
	if (error) return;

	if (lex->next != tk_close_par) {
		std::wstring error;
		error += L"\")\" is nessasary.\r\n";
		error += L"(\")\"が必要です)";
		return fail(error, lex->line);
	}
	if (!advance()) return;
}

void parser::parse_clause(script_engine::block* block)
{
	if (lex->next == tk_real) {
		block->codes.push_back(code(lex->line, script_engine::pc_push_value, value(engine->get_real_type(), lex->real_value)));
		if (!advance()) return;
	} else if (lex->next == tk_char) {
		block->codes.push_back(code(lex->line, script_engine::pc_push_value, value(engine->get_char_type(), lex->char_value)));
		if (!advance()) return;
	} else if (lex->next == tk_string) {
		std::wstring str = lex->string_value;
		if (!advance()) return;
		while (lex->next == tk_string || lex->next == tk_char) {
			if (lex->next == tk_string) str += lex->string_value;
			else engine::text::append_point(str, lex->char_value);
			if (!advance()) return;
		}
		block->codes.push_back(code(lex->line, script_engine::pc_push_value, value(engine->get_string_type(), str)));
	} else if (lex->next == tk_word) {
		symbol* s = search(lex->word);
		if (s == NULL) {
			std::wstring error;
			error += StringUtility::FormatToWide("%s is not defined.\r\n", lex->word.c_str());
			error += L"(" + gstd::to_wide(lex->word) + L"は未定義の識別子です)";
			return fail(error, lex->line);
		}

		if (!advance()) return;

		if (s->sub != NULL) {
			if (s->sub->kind != script_engine::bk_function) {
				std::wstring error;
				error += L"sub and task cannot call in the statement.\r\n";
				error += L"(subやtaskは式中で呼べません)";
				return fail(error, lex->line);
			}

			int argc = parse_arguments(block);
			if (error) return;

			if (argc != s->sub->arguments) {
				std::wstring error;
				error += StringUtility::FormatToWide(
					"%s incorrect number of parameters. Check to make sure you have the correct number of parameters.\r\n",
					s->sub->name.c_str());
				error += L"(" + gstd::to_wide(s->sub->name) + L"の引数の数が違います)";
				return fail(error, lex->line);
			}

			block->codes.push_back(code(lex->line, script_engine::pc_call_and_push_result, s->sub, argc));
		} else {
			//変数
			block->codes.push_back(code(lex->line, script_engine::pc_push_variable, s->level, s->variable));
		}
	} else if (lex->next == tk_open_bra) {
		if (!advance()) return;
		block->codes.push_back(code(lex->line, script_engine::pc_push_value, value(engine->get_string_type(), std::wstring())));
		while (lex->next != tk_close_bra) {
			parse_expression(block);
			if (error) return;
			write_operation(block, "append", 2);
			if (error) return;
			if (lex->next != tk_comma)
				break;
			if (!advance()) return;
		}
		if (lex->next != tk_close_bra) {
			std::wstring error;
			error += L"\"]\" is nessasary.\r\n";
			error += L"(\"]\"が必要です)";
			return fail(error, lex->line);
		}
		if (!advance()) return;
	} else if (lex->next == tk_open_abs) {
		if (!advance()) return;
		parse_expression(block);
		if (error) return;
		write_operation(block, "absolute", 1);
		if (error) return;
		if (lex->next != tk_close_abs) {
			std::wstring error;
			error += L"\"|\" is nessasary.\r\n";
			error += L"(\"|)\"が必要です)";
			return fail(error, lex->line);
		}
		if (!advance()) return;
	} else if (lex->next == tk_open_par) {
		parse_parentheses(block);
		if (error) return;
	} else {
		std::wstring error;
		error += L"Invalid expression.\r\n";
		error += L"(項として無効な式があります)";
		return fail(error, lex->line);
	}
}

void parser::parse_suffix(script_engine::block* block)
{
	parse_clause(block);
	if (error) return;
	if (lex->next == tk_caret) {
		if (!advance()) return;
		parse_suffix(block); //再帰
		if (error) return;
		write_operation(block, "power", 2);
		if (error) return;
	} else {
		while (lex->next == tk_open_bra) {
			if (!advance()) return;
			parse_expression(block);
			if (error) return;

			if (lex->next == tk_range) {
				if (!advance()) return;
				parse_expression(block);
				if (error) return;
				write_operation(block, "slice", 3);
				if (error) return;
			} else {
				write_operation(block, "index_", 2);
				if (error) return;
			}

			if (lex->next != tk_close_bra) {
				std::wstring error;
				error += L"\"]\" is nessasary.\r\n";
				error += L"(\"]\"が必要です)";
				return fail(error, lex->line);
			}
			if (!advance()) return;
		}
	}
}

void parser::parse_prefix(script_engine::block* block)
{
	if (lex->next == tk_plus) {
		if (!advance()) return;
		parse_prefix(block); //再帰
		if (error) return;
	} else if (lex->next == tk_minus) {
		if (!advance()) return;
		parse_prefix(block); //再帰
		if (error) return;
		write_operation(block, "negative", 1);
		if (error) return;
	} else if (lex->next == tk_exclamation) {
		if (!advance()) return;
		parse_prefix(block); //再帰
		if (error) return;
		write_operation(block, "not", 1);
		if (error) return;
	} else {
		parse_suffix(block);
		if (error) return;
	}
}

void parser::parse_product(script_engine::block* block)
{
	parse_prefix(block);
	if (error) return;
	while (lex->next == tk_asterisk || lex->next == tk_slash || lex->next == tk_percent) {
		char const* name = (lex->next == tk_asterisk) ? "multiply" : (lex->next == tk_slash) ? "divide" : "remainder";
		if (!advance()) return;
		parse_prefix(block);
		if (error) return;
		write_operation(block, name, 2);
		if (error) return;
	}
}

void parser::parse_sum(script_engine::block* block)
{
	parse_product(block);
	if (error) return;
	while (lex->next == tk_tilde || lex->next == tk_plus || lex->next == tk_minus) {
		char const* name = (lex->next == tk_tilde) ? "concatenate" : (lex->next == tk_plus) ? "add" : "subtract";
		if (!advance()) return;
		parse_product(block);
		if (error) return;
		write_operation(block, name, 2);
		if (error) return;
	}
}

void parser::parse_comparison(script_engine::block* block)
{
	parse_sum(block);
	if (error) return;
	switch (lex->next) {
	case tk_assign: {
		std::wstring error;
		error += L"Do you not mistake it for \"==\"?\r\n";
		error += L"(\"==\"と間違えてませんか？)";
		return fail(error, lex->line);
	}

	case tk_e:
	case tk_g:
	case tk_ge:
	case tk_l:
	case tk_le:
	case tk_ne:
		token_kind op = lex->next;
		if (!advance()) return;
		parse_sum(block);
		if (error) return;
		write_operation(block, "compare", 2);
		if (error) return;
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
	if (error) return;
	while (lex->next == tk_and_then || lex->next == tk_or_else) {
		script_engine::command_kind cmd = (lex->next == tk_and_then) ? script_engine::pc_case_if_not : script_engine::pc_case_if;
		if (!advance()) return;

		block->codes.push_back(code(lex->line, script_engine::pc_dup));
		block->codes.push_back(code(lex->line, script_engine::pc_case_begin));
		block->codes.push_back(code(lex->line, cmd));
		block->codes.push_back(code(lex->line, script_engine::pc_pop));

		parse_comparison(block);
		if (error) return;

		block->codes.push_back(code(lex->line, script_engine::pc_case_end));
	}
}

void parser::parse_expression(script_engine::block* block)
{
	parse_logic(block);
	if (error) return;
}

int parser::parse_arguments(script_engine::block* block)
{
	int result = 0;
	if (lex->next == tk_open_par) {
		if (!advance()) return 0;
		while (lex->next != tk_close_par) {
			++result;
			parse_expression(block);
			if (error) return 0;
			if (lex->next != tk_comma)
				break;
			if (!advance()) return 0;
		}
		if (lex->next != tk_close_par) {
			std::wstring error;
			error += L"\")\" is nessasary.\r\n";
			error += L"(\")\"が必要です)";
			fail(error, lex->line); return 0;
		}
		if (!advance()) return 0;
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
				error += L"(" + gstd::to_wide(lex->word) + L"は未定義の識別子です)";
				return fail(error, lex->line);
			}
			if (!advance()) return;
			switch (lex->next) {
			case tk_assign:
				if (!advance()) return;
				parse_expression(block);
				if (error) return;
				block->codes.push_back(code(lex->line, script_engine::pc_assign, s->level, s->variable));
				break;

			case tk_open_bra:
				block->codes.push_back(code(lex->line, script_engine::pc_push_variable_writable, s->level, s->variable));
				if (!advance()) return;
				parse_expression(block);
				if (error) return;
				if (lex->next != tk_close_bra) {
					std::wstring error;
					error += L"\"]\" is nessasary.\r\n";
					error += L"(\"]\"が必要です)";
					return fail(error, lex->line);
				}
				if (!advance()) return;
				block->codes.push_back(code(lex->line, script_engine::pc_check_index));
				if (lex->next != tk_assign) {
					std::wstring error;
					error += L"\"=\" is nessasary.\r\n";
					error += L"(\"=\"が必要です)";
					return fail(error, lex->line);
				}
				if (!advance()) return;
				parse_expression(block);
				if (error) return;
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
				case tk_add_assign: f = "add"; break;
				case tk_subtract_assign: f = "subtract"; break;
				case tk_multiply_assign: f = "multiply"; break;
				case tk_divide_assign: f = "divide"; break;
				case tk_remainder_assign: f = "remainder"; break;
				case tk_power_assign: f = "power"; break;
				}
				if (!advance()) return;

				block->codes.push_back(code(lex->line, script_engine::pc_push_variable, s->level, s->variable));

				parse_expression(block);
				if (error) return;
				write_operation(block, f, 2);
				if (error) return;

				block->codes.push_back(code(lex->line, script_engine::pc_assign, s->level, s->variable));
			} break;

			case tk_inc:
			case tk_dec: {
				char const* f = (lex->next == tk_inc) ? "successor" : "predecessor";
				if (!advance()) return;

				block->codes.push_back(code(lex->line, script_engine::pc_push_variable, s->level, s->variable));
				write_operation(block, f, 1);
				if (error) return;
				block->codes.push_back(code(lex->line, script_engine::pc_assign, s->level, s->variable));
			} break;
			default:
				//関数, sub呼出し
				if (s->sub == NULL) {
					std::wstring error;
					error += L"You cannot call a variable as if it were a function or a subroutine.\r\n";
					error += L"(変数は関数やsubのようには呼べません)";
					return fail(error, lex->line);
				}

				int argc = parse_arguments(block);
				if (error) return;

				if (argc != s->sub->arguments) {
					std::wstring error;
					error += StringUtility::FormatToWide(
						"%s incorrect number of parameters. Check to make sure you have the correct number of parameters.\r\n",
						s->sub->name.c_str());
					error += L"(" + gstd::to_wide(s->sub->name) + L"の引数の数が違います)";
					return fail(error, lex->line);
				}

				block->codes.push_back(code(lex->line, script_engine::pc_call, s->sub, argc));
			}
		} else if (lex->next == tk_LET || lex->next == tk_REAL) {
			if (!advance()) return;

			if (lex->next != tk_word) {
				std::wstring error;
				error += L"Symbol name is nessasary.\r\n";
				error += L"(識別子が必要です)";
				return fail(error, lex->line);
			}

			symbol* s = search(lex->word);

			if (!advance()) return;
			if (lex->next == tk_assign) {
				if (!advance()) return;
				parse_expression(block);
				if (error) return;
				block->codes.push_back(code(lex->line, script_engine::pc_assign, s->level, s->variable));
			}
		} else if (lex->next == tk_LOCAL) {
			if (!advance()) return;
			parse_inline_block(block, script_engine::bk_normal);
			if (error) return;
			need_semicolon = false;
		} else if (lex->next == tk_LOOP) {
			if (!advance()) return;
			if (lex->next == tk_open_par) {
				parse_parentheses(block);
				if (error) return;
				int ip = block->codes.length;
				block->codes.push_back(code(lex->line, script_engine::pc_loop_count));
				parse_inline_block(block, script_engine::bk_loop);
				if (error) return;
				block->codes.push_back(code(lex->line, script_engine::pc_loop_back, ip));
				block->codes.push_back(code(lex->line, script_engine::pc_pop));
			} else {
				int ip = block->codes.length;
				parse_inline_block(block, script_engine::bk_loop);
				if (error) return;
				block->codes.push_back(code(lex->line, script_engine::pc_loop_back, ip));
			}
			need_semicolon = false;
		} else if (lex->next == tk_TIMES) {
			if (!advance()) return;
			parse_parentheses(block);
			if (error) return;
			int ip = block->codes.length;
			if (lex->next == tk_LOOP) {
				if (!advance()) return;
			}
			block->codes.push_back(code(lex->line, script_engine::pc_loop_count));
			parse_inline_block(block, script_engine::bk_loop);
			if (error) return;
			block->codes.push_back(code(lex->line, script_engine::pc_loop_back, ip));
			block->codes.push_back(code(lex->line, script_engine::pc_pop));
			need_semicolon = false;
		} else if (lex->next == tk_WHILE) {
			if (!advance()) return;
			int ip = block->codes.length;
			parse_parentheses(block);
			if (error) return;
			if (lex->next == tk_LOOP) {
				if (!advance()) return;
			}
			block->codes.push_back(code(lex->line, script_engine::pc_loop_if));
			parse_inline_block(block, script_engine::bk_loop);
			if (error) return;
			block->codes.push_back(code(lex->line, script_engine::pc_loop_back, ip));
			need_semicolon = false;
		} else if (lex->next == tk_ASCENT || lex->next == tk_DESCENT) {
			bool back = lex->next == tk_DESCENT;
			if (!advance()) return;

			if (lex->next != tk_open_par) {
				std::wstring error;
				error += L"\"(\" is nessasary.\r\n";
				error += L"(\"(\"が必要です)";
				return fail(error, lex->line);
			}
			if (!advance()) return;

			if (lex->next == tk_LET || lex->next == tk_REAL) {
				if (!advance()) return;
			}

			if (lex->next != tk_word) {
				std::wstring error;
				error += L"The symbol name is nessasary.\r\n";
				error += L"(識別子が必要です)";
				return fail(error, lex->line);
			}

			std::string s = lex->word;

			if (!advance()) return;

			if (lex->next != tk_IN) {
				std::wstring error;
				error += L"\"in\" is nessasary.\r\n";
				error += L"(inが必要です)";
				return fail(error, lex->line);
			}
			if (!advance()) return;

			parse_expression(block);
			if (error) return;

			if (lex->next != tk_range) {
				std::wstring error;
				error += L"\"..\" is nessasary.\r\n";
				error += L"(\"..\"が必要です)";
				return fail(error, lex->line);
			}
			if (!advance()) return;

			parse_expression(block);
			if (error) return;

			if (lex->next != tk_close_par) {
				std::wstring error;
				error += L"\")\" is nessasary.\r\n";
				error += L"(\")\"が必要です)";
				return fail(error, lex->line);
			}
			if (!advance()) return;

			if (lex->next == tk_LOOP) {
				if (!advance()) return;
			}

			if (!back) {
				block->codes.push_back(code(lex->line, script_engine::pc_swap));
			}

			int ip = block->codes.length;

			block->codes.push_back(code(lex->line, script_engine::pc_dup2));
			write_operation(block, "compare", 2);
			if (error) return;

			block->codes.push_back(code(lex->line, back ? script_engine::pc_loop_descent : script_engine::pc_loop_ascent));

			if (back) {
				write_operation(block, "predecessor", 1);
				if (error) return;
			}

			script_engine::block* b = engine->new_block(block->level + 1, script_engine::bk_loop);
			std::vector<std::string> counter;
			counter.push_back(s);
			parse_block(b, &counter, false);
			if (error) return;
			block->codes.push_back(code(lex->line, script_engine::pc_dup));
			block->codes.push_back(code(lex->line, script_engine::pc_call, b, 1));

			if (!back) {
				write_operation(block, "successor", 1);
				if (error) return;
			}

			block->codes.push_back(code(lex->line, script_engine::pc_loop_back, ip));
			block->codes.push_back(code(lex->line, script_engine::pc_pop));
			block->codes.push_back(code(lex->line, script_engine::pc_pop));

			need_semicolon = false;
		} else if (lex->next == tk_IF) {
			if (!advance()) return;
			block->codes.push_back(code(lex->line, script_engine::pc_case_begin));

			parse_parentheses(block);
			if (error) return;
			block->codes.push_back(code(lex->line, script_engine::pc_case_if_not));
			parse_inline_block(block, script_engine::bk_normal);
			if (error) return;
			while (lex->next == tk_ELSE) {
				if (!advance()) return;
				block->codes.push_back(code(lex->line, script_engine::pc_case_next));
				if (lex->next == tk_IF) {
					if (!advance()) return;
					parse_parentheses(block);
					if (error) return;
					block->codes.push_back(code(lex->line, script_engine::pc_case_if_not));
					parse_inline_block(block, script_engine::bk_normal);
					if (error) return;
				} else {
					parse_inline_block(block, script_engine::bk_normal);
					if (error) return;
					break;
				}
			}

			block->codes.push_back(code(lex->line, script_engine::pc_case_end));
			need_semicolon = false;
		} else if (lex->next == tk_ALTERNATIVE) {
			if (!advance()) return;
			parse_parentheses(block);
			if (error) return;
			block->codes.push_back(code(lex->line, script_engine::pc_case_begin));
			while (lex->next == tk_CASE) {
				if (!advance()) return;

				if (lex->next != tk_open_par) {
					std::wstring error;
					error += L"\"(\" is nessasary.\r\n";
					error += L"(\"(\"が必要です)";
					return fail(error, lex->line);
				}
				block->codes.push_back(code(lex->line, script_engine::pc_case_begin));
				do {
					if (!advance()) return;

					block->codes.push_back(code(lex->line, script_engine::pc_dup));
					parse_expression(block);
					if (error) return;
					write_operation(block, "compare", 2);
					if (error) return;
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
					return fail(error, lex->line);
				}
				if (!advance()) return;

				block->codes.push_back(code(lex->line, script_engine::pc_case_if_not));
				block->codes.push_back(code(lex->line, script_engine::pc_pop));
				parse_inline_block(block, script_engine::bk_normal);
				if (error) return;
				block->codes.push_back(code(lex->line, script_engine::pc_case_next));
			}
			if (lex->next == tk_OTHERS) {
				if (!advance()) return;
				block->codes.push_back(code(lex->line, script_engine::pc_pop));
				parse_inline_block(block, script_engine::bk_normal);
				if (error) return;
			} else {
				block->codes.push_back(code(lex->line, script_engine::pc_pop));
			}
			block->codes.push_back(code(lex->line, script_engine::pc_case_end));
			need_semicolon = false;
		} else if (lex->next == tk_BREAK) {
			if (!advance()) return;
			block->codes.push_back(code(lex->line, script_engine::pc_break_loop));
		} else if (lex->next == tk_RETURN) {
			if (!advance()) return;
			switch (lex->next) {
			case tk_end:
			case tk_invalid:
			case tk_semicolon:
			case tk_close_cur:
				break;
			default:
				parse_expression(block);
				if (error) return;
				symbol* s = search_result();
				if (s == NULL) {
					std::wstring error;
					error += L"\"return\" can call in function only.\r\n";
					error += L"(ここはfunctionの中ではありません)";
					return fail(error, lex->line);
				}

				block->codes.push_back(code(lex->line, script_engine::pc_assign, s->level, s->variable));
			}
			block->codes.push_back(code(lex->line, script_engine::pc_break_routine));
		} else if (lex->next == tk_YIELD) {
			if (!advance()) return;
			block->codes.push_back(code(lex->line, script_engine::pc_yield));
		} else if (lex->next == tk_at || lex->next == tk_SUB || lex->next == tk_FUNCTION || lex->next == tk_TASK) {
			bool is_event = lex->next == tk_at;

			if (!advance()) return;
			if (lex->next != tk_word) {
				std::wstring error;
				error += L"Symbol name is nessasary.\r\n";
				error += L"(識別子が必要です)";
				return fail(error, lex->line);
			}

			symbol* s = search(lex->word);

			if (is_event) {
				if (s->sub->level > 1) {
					std::wstring error;
					error += L"\"@\" cannot use in inner function and task.\r\n";
					error += L"(イベントを深い階層に記述することはできません)";
					return fail(error, lex->line);
				}
				events[s->sub->name] = s->sub;
			}

			if (!advance()) return;

			std::vector<std::string> args;
			if (s->sub->kind != script_engine::bk_sub) {
				if (lex->next == tk_open_par) {
					if (!advance()) return;
					while (lex->next == tk_word || lex->next == tk_LET || lex->next == tk_REAL) {
						if (lex->next == tk_LET || lex->next == tk_REAL) {
							if (!advance()) return;
							if (lex->next != tk_word) {
								std::wstring error;
								error += L"Function parameter is nessasary.\r\n";
								error += L"(仮引数が必要です)";
								return fail(error, lex->line);
							}
						}
						args.push_back(lex->word);
						if (!advance()) return;
						if (lex->next != tk_comma)
							break;
						if (!advance()) return;
					}
					if (lex->next != tk_close_par) {
						std::wstring error;
						error += L"\")\" is nessasary.\r\n";
						error += L"(\")\"が必要です)";
						return fail(error, lex->line);
					}
					if (!advance()) return;
				}
			} else {
				//互換性のため空の括弧だけ許す
				if (lex->next == tk_open_par) {
					if (!advance()) return;
					if (lex->next != tk_close_par) {
						std::wstring error;
						error += L"\")\" is nessasary.\r\n";
						error += L"(\")\"が必要…というか\"(\"要らんです)";
						return fail(error, lex->line);
					}
					if (!advance()) return;
				}
			}
			parse_block(s->sub, &args, s->sub->kind == script_engine::bk_function);
			if (error) return;
			need_semicolon = false;
		}

		//セミコロンが無いと継続しない
		if (need_semicolon && lex->next != tk_semicolon)
			break;

		if (lex->next == tk_semicolon)
			{ if (!advance()) return; }
	}
}

void parser::parse_inline_block(script_engine::block* block, script_engine::block_kind kind)
{
	script_engine::block* b = engine->new_block(block->level + 1, kind);
	parse_block(b, NULL, false);
	if (error) return;
	block->codes.push_back(code(lex->line, script_engine::pc_call, b, 0));
}

void parser::parse_block(script_engine::block* block, std::vector<std::string> const* args, bool adding_result)
{
	if (lex->next != tk_open_cur) {
		std::wstring error;
		error += L"\"{\" is nessasary.\r\n";
		error += L"(\"{\"が必要です)";
		return fail(error, lex->line);
	}
	if (!advance()) return;

	frame.emplace_back(block->kind);

	scan_current_scope(block->level, args, adding_result);
	if (error) return;

	if (args != NULL) {
		for (unsigned i = 0; i < args->size(); ++i) {
			symbol* s = search((*args)[i]);
			block->codes.push_back(code(lex->line, script_engine::pc_assign, s->level, s->variable));
		}
	}
	parse_statements(block);
	if (error) return;

	frame.pop_back();

	if (lex->next != tk_close_cur) {
		std::wstring error;
		error += L"\"}\" is nessasary.\r\n";
		error += L"(\"}\"が必要です)";
		return fail(error, lex->line);
	}
	if (!advance()) return;
}

/* script_type_manager */

script_type_manager::script_type_manager()
{
	real_type = &real_descriptor;
 char_type = &char_descriptor;
 boolean_type = &bool_descriptor;
 auto array=[&](type_data* element){return &types.emplace_back(type_data::tk_array,element);};
 string_type=array(char_type);
 reals_=array(real_type);
 booleans_=array(boolean_type);
 strings_=array(string_type);
}

type_data* script_type_manager::get_array_type(type_data* element)
{
    if(element==real_type)return reals_;
    if(element==char_type)return string_type;
    if(element==boolean_type)return booleans_;
    if(element==string_type)return strings_;
    std::lock_guard guard(types_lock_);
    auto [slot,added]=arrays_.try_emplace(element);
    if(added)slot->second=&types.emplace_back(type_data::tk_array,element);
    return slot->second;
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
    r.leaf      = b.leaf;
    r.effects = b.effects;
    r.return_kind = b.return_kind;
    r.direct_numeric = b.direct != nullptr;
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
        v.form = Literal::Form::scalar;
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
          v.form = Literal::Form::string;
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

namespace gstd {
struct RegionCall {
  void* owner;
  woo::Profile* profile;
  int* line;
  script_machine* machine;
  script_engine::block* const* targets;
  ::engine::world::SlotGuard guard{};
  auto const& leaf_name(unsigned id) const {
    auto const& engine = *machine->get_engine();
    if (id < engine.leaf_names.size()) return engine.leaf_names[id];
    for (auto* target: engine.targets)
      if (unsigned(target->numeric) == id) return target->name;
    static const std::string unknown = "<unknown numeric binding>";
    return unknown;
  }
};
}  // namespace gstd

namespace {
template<NumericBinding id>
double direct_leaf(::engine::script::Batch* packet, unsigned tag, double const* args, int line) noexcept {
  auto& site=*static_cast<RegionCall*>(packet->context);
  if constexpr(id<=NumericBinding::atan2){
    constexpr bool binary=id==NumericBinding::min||id==NumericBinding::max||id==NumericBinding::atan2||id==NumericBinding::power;
    return evaluate(id,args[0],binary?args[1]:0.);
  } else {
    *site.line = line; auto result = object_leaf(id, site.owner, args, &site.guard, tag);
    if (site.guard.rejected()) [[unlikely]] { packet->reject_slot(tag); return 0.; }
    packet->failed = site.machine->get_error() || site.machine->get_stopped();
    return result;
  }
}

double region_leaf(::engine::script::Batch* packet, unsigned ordinal, double const* args, int line) noexcept {
  auto& site=*static_cast<RegionCall*>(packet->context);
  auto const id=static_cast<NumericBinding>(ordinal & 255u);
  auto* profile=site.profile;
  *site.line=line;
  if(profile)profile->begin_binding();
  bool const binary=id==NumericBinding::min||id==NumericBinding::max||id==NumericBinding::atan2||id==NumericBinding::power;
  auto const result=id<=NumericBinding::atan2 ? evaluate(id,args[0],binary?args[1]:0.) : object_leaf(id,site.owner,args,&site.guard,ordinal);
  packet->failed = site.machine->get_error() || site.machine->get_stopped();
  if(profile){
    if(profile->detail && !site.guard.rejected())profile->charge(site.leaf_name(ordinal & 255u));
    profile->enter(woo::Profile::vm_bytecode);
  }
  if(site.guard.rejected()) [[unlikely]] packet->reject_slot(ordinal);
  return result;
}
}

namespace gstd {
struct NativeCalls {
  using Batch = ::engine::script::Batch;
  using Cell = ::engine::script::Value;

  // Start real C++ object lifetimes for the callback. The source VM slots
  // and constant pool retain ownership throughout the non-reentrant call.
  struct Arguments {
    alignas(value) std::byte raw_slots[8 * sizeof(value)];
    value* slots;
    unsigned size;

    Arguments(void const* raw, unsigned count) noexcept
        : slots(count ? std::start_lifetime_as_array<value>(raw_slots, count) : nullptr), size(count) {
      auto const* words = static_cast<std::uint64_t const*>(raw);
      for (unsigned i = 0; i < size; ++i)
        std::construct_at(slots + i, value(Cell::from_raw(words[i])));
    }
    ~Arguments() {
      for (unsigned i = 0; i < size; ++i) {
        slots[i].cell_.into_raw();
        std::destroy_at(slots + i);
      }
    }
  };

  // Both Win64 bridges use the same call PC, profiling boundary and failure protocol.
  template<class Result, class Invoke>
  [[gnu::always_inline]] static inline auto invoke(Batch* batch, std::uint32_t meta, std::uint32_t pc, Invoke call) noexcept -> Result {
    auto& site = *static_cast<RegionCall*>(batch->context);
    auto& vm = *site.machine;
    auto* target = site.targets[meta & 0xffffffu];
    auto* profile = site.profile;
    batch->active_pc = pc;
    vm.error_line = vm.engine->program.code[pc].line;
    vm.native_pc_ = pc + 1;
    Result result{};
    if (profile) [[unlikely]] profile->begin_binding();
    if (target->effects.barrier()) site.guard.reset();
    result = call(site, *target);
    if (profile) [[unlikely]] {
      if (profile->detail) profile->charge(target->name);
      profile->enter(woo::Profile::vm_bytecode);
    }
    vm.native_pc_ = ~0u;
    if (!vm.get_stopped()) vm.resuming = false;
    batch->failed = vm.get_error() || vm.get_stopped();
    return result;
  }

  // Keep the argument buffer out of advance's frame, including under LTO.
  [[gnu::noinline]] static bool unbox(::engine::script::DirectNumericFn fn, void* owner,
                                     value const* argv, unsigned count, double& result) {
    double args[BindingAdapter::max_direct_args];
    for (unsigned i = 0; i < count; ++i) {
      if (!argv[i].numeric()) return false;
      args[i] = argv[i].number();
    }
    result = fn(owner, args);
    return true;
  }

  static double direct_leaf(Batch* batch, std::uint32_t meta, double const* args, std::uint32_t pc) noexcept {
    return invoke<double>(batch, meta, pc, [args](RegionCall& site, auto& target) {
      return target.direct(site.owner, args);
    });
  }

  static std::uint64_t leaf(Batch* batch, std::uint32_t meta, void const* raw, std::uint32_t pc) noexcept {
    auto const argc = (meta >> 24) & 127u;
    Arguments args(raw, argc);
    auto result = invoke<value>(batch, meta, pc, [&](RegionCall& site, auto& target) {
      return target.func(site.machine, static_cast<int>(argc), args.slots);
    });
    if (batch->failed || (meta >> 31)) return 0;
    return result.cell_.into_raw();
  }

  static bool assign(Batch* batch, void* slot, std::uint64_t bits, std::uint32_t flags) noexcept {
    auto& site = *static_cast<RegionCall*>(batch->context);
    auto& vm = *site.machine;
    auto& dst = *static_cast<value*>(slot);
    auto const pc = flags & 0x7fffffffu;
    batch->active_pc = pc;
    value src(Cell::from_raw(bits));
    if (!(flags >> 31)) {
      // Retain once for the destination before releasing a possibly aliased slot.
      auto retained = src;
      src.cell_.into_raw();
      src = std::move(retained);
    }
    if (dst.has_data() && dst.get_type() != src.get_type() &&
        !(dst.owns_array() && src.owns_array() && (dst.length_as_array() || src.length_as_array()))) {
      vm.error_line = vm.engine->program.code[pc].line;
      vm.raise_error(L"A variable was changing it's value type.\r\n(代入によって型が変えられようとしました)");
      batch->failed = true;
      return false;
    }
    dst = std::move(src);
    return true;
  }

  static bool update(value& var, auto c, auto const& constants) noexcept {
    if (!var.numbers()) return false;
    auto const& dst = constants[c[1].operand];
    auto const& src = constants[c[4].operand];
    auto const& rhs = constants[c[6].operand];
    if (!dst.numeric() || !src.numeric() || !rhs.numeric()) return false;
    auto const a = dst.number(), b = src.number();
    auto const n = var.length_as_array();
    if (!(a >= 0 && a < n && b >= 0 && b < n && static_cast<unsigned>(a) == a && static_cast<unsigned>(b) == b)) return false;
    auto const x = var.index_as_array(static_cast<unsigned>(b)).number();
    var.write_index(static_cast<unsigned>(a), value(&real_descriptor, numeric_binary(c->primitive, x, rhs.number())));
    return true;
  }
  static bool update_array(Batch* batch, void* slot, unsigned pc) noexcept {
    auto* engine = static_cast<RegionCall*>(batch->context)->machine->get_engine();
    auto& var = *static_cast<value*>(slot);
    return var.cell_.writable() && update(var,engine->program.code.data()+pc,engine->constants);
  }

  static bool index(std::uint64_t bits, double n, std::uint64_t* out) noexcept {
    auto base = Cell::from_raw(bits);
    bool ok = base.is_array() && n >= 0 && n < static_cast<double>(base.size()) && n == std::trunc(n);
    if (ok) {
      auto item = base.at(static_cast<unsigned>(n));
      ok = item.is_real() || item.kind() == ::engine::script::Kind::boolean ||
           item.kind() == ::engine::script::Kind::character;
      if (ok) *out = item.into_raw();
    }
    base.into_raw();
    return ok;
  }

  static std::uint32_t boolean(std::uint64_t bits, std::uint32_t owned) noexcept {
    value v(Cell::from_raw(bits));
    auto const result = v.as_boolean();
    if (!owned) v.cell_.into_raw();
    return result;
  }
};
}  // namespace gstd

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
    auto& r = program.blocks[b.id];
    if (cached && r.kind == Routine::binding) {
      r.leaf = b.leaf;
      r.effects = b.effects;
      r.return_kind = b.return_kind;
      r.direct_numeric = b.direct != nullptr;
    }
    if(!cached) specialize(std::span(program.code).subspan(r.begin, r.length), program);
    b.body = std::span(program.code).subspan(r.begin, r.length);
    b.local_slots = r.local_slots;
    b.borrowed = !r.may_yield && !r.escapes;
    b.fast = r.kind == Routine::task ? r.synchronous() : b.borrowed;
    b.scalar_task = b.fast && r.kind == Routine::task && ::engine::script::scalar_update(b.body,b.level);
  };
  if (cached) std::ranges::for_each(restored,bind);
  else std::ranges::for_each(blocks,bind);
  constants.reserve(program.literals.size());
  for (auto const& l: program.literals) {
    switch (l.kind) {
    case Kind::real     : constants.emplace_back(get_real_type(), l.number); break;
    case Kind::character: constants.emplace_back(get_char_type(), static_cast<char32_t>(l.number)); break;
    case Kind::boolean  : constants.emplace_back(get_boolean_type(), l.number != 0); break;
    case Kind::array: {
      using enum Literal::Form;
      if (l.form == string) constants.emplace_back(get_string_type(), l.text);
      else if (l.form == real_array) constants.push_back(value::numbers(get_array_type(get_real_type()), l.numbers));
      else {
        auto* element = l.form == bool_array ? get_boolean_type() : get_char_type();
        auto* array = get_array_type(element);
        value items;
        for (double x: l.numbers)
          items.append(array, l.form == bool_array ? value(element, x != 0.) : value(element, static_cast<char32_t>(x)));
        constants.push_back(std::move(items));
      }
      break;
    }
    default             : break;
    }
  }
  if (auto* stats = woo::Profile::get()) {
    stats->typed       += program.inferred;
    stats->expressions += program.expressions;
    stats->folded      += program.folded;
    stats->cache_hits  += cached;
    ++stats->programs;
  }
}

static auto resolve_symbols(::engine::script::Options mode) {

  auto& symbols = mode.symbols;
  symbols.numeric_bridge = region_leaf;
  symbols.generic_leaf = NativeCalls::leaf;
  symbols.direct_leaf = NativeCalls::direct_leaf;
  symbols.value_assign = NativeCalls::assign;
  symbols.array_index = NativeCalls::index;
  symbols.array_update = NativeCalls::update_array;
  symbols.value_to_bool = NativeCalls::boolean;
  // Profiled runs retain per-binding QPC accounting through the bridge.
  if (!woo::Profile::get() && !woo::Profile::detail_enabled.load(std::memory_order_relaxed)) {
    [&]<std::size_t... I>(std::index_sequence<I...>) {
      ((symbols.numeric_direct[I + 1] = direct_leaf<static_cast<NumericBinding>(I + 1)>), ...);
    }(std::make_index_sequence<static_cast<unsigned>(NumericBinding::player_y)>{});
  }
  return mode;
}
void script_engine::prime_cache(){
  auto& options=Installation::active->options;
  auto const& directory=Installation::active->directory;
  options=resolve_symbols(options);
  if(!options.queue)return;
  woo::Measure measure(woo::Profile::cache);
  auto* p=woo::Profile::get();
  ::engine::script::CacheTimer prime(p&&p->detail?&p->cache_times:nullptr,15);
  options.queue->prime({directory,0},options);
}

script_engine::script_engine(
  script_type_manager* types,
  std::string const&   source,
  int                  count,
  function const*      functions, ::engine::script::DialectProfile dialect
):
  script_engine(types, std::vector<char>(source.begin(), source.end()), count, functions, {}, dialect) {}

script_engine::script_engine(
  script_type_manager*     types,
  std::vector<char> const& source,
  int                      count,
  function const*          functions,
  ::engine::script::Cache  cache, ::engine::script::DialectProfile dialect
):
  type_manager(types) {
  main_block = nullptr;
  auto mode=Installation::active ? Installation::active->options : ::engine::script::Options{};
  if(!mode.symbols.numeric_bridge)mode=resolve_symbols(std::move(mode));
  jit=mode.mode;
  bool cached = false,prefetched=false;
  if (!cache.directory.empty()) {
    woo::Measure timer(woo::Profile::cache);
    {
    ::engine::script::CacheTimer registry(cache.times,12);
    cache.key=dialect.fingerprint(cache.key);
    for (int i = 0; i < count; ++i) {
      auto const& f = functions[i];
      cache.key     = ::engine::script::fingerprint(std::as_bytes(std::span(std::string_view(f.name))), cache.key);
      std::array<std::uint32_t,7> abi{f.arguments,unsigned(f.numeric),f.literal,f.leaf,
          f.effects.bits(),unsigned(f.return_kind),f.direct != nullptr};
        cache.key = ::engine::script::fingerprint(std::as_bytes(std::span(abi)),cache.key);
        if (f.literal) cache.key = ::engine::script::fingerprint(std::as_bytes(std::span(&f.number, 1)), cache.key);
    }
    }
    if(mode.queue){
      auto* profile=woo::Profile::get();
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
  scanner lex(source.data(), source.data() + source.size(), dialect.syntax);
  parser  p(this, &lex, count, functions, cached);
  error = p.error;
  if (error) {
    error_message = p.error_message;
    error_line    = p.error_line;
    return;
  }
  auto prepare_native=[&]{
    for(auto const& v:constants)v.publish();
    if(!cached){
      for(unsigned i=0;i<program.code.size();++i){
        auto const& op=program.code[i];
        if(op.command!=pc_call && op.command!=pc_call_and_push_result)continue;
        auto const* target=targets[op.operand];
        if(target->numeric!=NumericBinding::none||target->func==not_||(!op.arg && target->leaf)||
          (op.command==pc_call && op.arg==1 && target->body.size()==6))program.leaves.push_back(i);
      }
    }
    {
      ::engine::script::CacheTimer annotate(cache.times,9);
      using enum ::engine::script::Op;
      if (woo::Profile::detail_enabled.load(std::memory_order_relaxed)) {
        leaf_names.resize(::engine::script::NativeRuntimeSymbols::generic_id);
        for(auto* target:targets)if(target->numeric!=NumericBinding::none)
          leaf_names[static_cast<unsigned>(target->numeric)]=target->name;
      }
      for(auto pc:program.leaves){auto& op=program.code[pc];
        if(op.command!=pc_call&&op.command!=pc_call_and_push_result)continue;
        auto const* target=targets[op.operand];
        if (target->func == not_ && op.command == pc_call_and_push_result && op.arg == 1) {
          op.numeric = logical_not;
          continue;
        }
        if(target->numeric!=NumericBinding::none&&!target->effects.reenters&&op.arg==target->arguments&&op.arg<=6){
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
    if(!prefetched || !native.stats().loaded)native.prepare(program,cache,mode);
    bool const upgrade=!program.indexed && jit!=::engine::script::Jit::off;
    if(upgrade)native.index(program);
    if((!cached||upgrade) && !cache.directory.empty()){
      woo::Measure timer(woo::Profile::cache);
      auto* prof=woo::Profile::get();
      ::engine::script::CacheTimer store(prof&&prof->detail?&prof->cache_times:nullptr,14);
      cache.write(program);
    }
    if(jit!=::engine::script::Jit::off) native.mark(program);
    if(auto* stats=woo::Profile::get()){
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
    if(auto it=engine->events.find("Event");it!=engine->events.end())listener_=it->second;

	error = false;
	bTerminate = false;
}

script_machine::~script_machine() {
  if (retirement) arena.retire(*retirement);
}

script_machine::environment* script_machine::new_environment(environment* parent, script_engine::block* b) {
  auto* result = arena.acquire();
  if (!parent) first_using_environment = result;
  result->inherit(parent, b->level, first_using_environment);
  if (!woo::Order::active()) result->reserve_locals(b->local_slots);
  result->ref_count  = 1;
  result->sub        = b;
  result->ip         = 0;
  result->has_result = false;
  return result;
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
    threads.insert(0,new_environment(NULL, engine->main_block));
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

void script_machine::call(std::string_view event_name, script_engine::block* event) {
  woo::StartupScope startup(!event_name.empty() && woo::Profile::get() && (event_name == "Initialize" || event_name == "Loading"));
  if (!event) {
    auto it = engine->events.find(event_name);
    if (it == engine->events.end()) return;
    event = it->second;
  }
  woo::Measure timer(woo::Profile::vm_bytecode);
  if (bTerminate || !event) return;
  assert(!error && !stopped);
  if (!first_using_environment) run();
  if(error || bTerminate) return;
  {
    int threadIndex      = current_thread_index;
    current_thread_index = 0;

    if (!event->borrowed) ++threads[0]->ref_count;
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
  return event_name=="Event" ? listener_!=nullptr : engine->events.contains(event_name);
}

int script_machine::get_current_line() {
  environment* current = threads[current_thread_index];
  if (native_pc_ != ~0u) {
    auto const end = current->sub->body.data() + current->sub->body.size();
    auto const* next = engine->program.code.data() + native_pc_;
    return next == end ? error_line : next->line;
  }
  if (current->ip >= current->sub->body.size()) return error_line;
  auto const* c = &current->sub->body[current->ip];
  return c->line;
}

void script_machine::advance(bool profiling) {
  auto native_view = engine->native.snapshot();
  auto step = [&]<bool observe>() {
  // Elided scheduler positions exist only until the caller returns. A queued
  // child resumes later with its physical index, even if it captured the caller.
  unsigned elided{};
  bool entering_function{};
  using enum ::engine::script::Op;
  auto* profile = profiling ? woo::Profile::get() : nullptr;
  RegionCall callsite{data, profile, &error_line, this, engine->targets.data()};
  do {
    assert(current_thread_index < threads.size());
    environment* current = threads[current_thread_index];
    auto const body = current->sub->body;
    if constexpr (observe) {
      // The order trace records logical PCs, including each original push/append pair.
      unsigned pc = entering_function ? 0 : current->ip;
      if (pc) {
        for (auto const& op: body.first(pc))
          if (op.command == pc_push_value)
            pc += static_cast<unsigned>(2 * engine->program.literals[op.operand].numbers.size());
      }
      woo::Order::mark(woo::Order::task, current_thread_index + elided, pc);
      entering_function = false;
    }
    if (current->ip >= body.size()) {
      environment* removing = current;
      current               = current->parent;

      bool const bFinish = !current || (call_start_parent_environment_list.size() > 1 &&
          current == call_start_parent_environment_list.back());

        if (bFinish) {
        finished = true;
      } else {
        threads[current_thread_index] = current;

        if constexpr(observe) if(removing->sub->kind==script_engine::bk_microthread && removing->sub->fast) --elided;
        if (removing->has_result) {
          assert(current != NULL && removing->variables.length > 0);
          current->stack.push_back(removing->variables.at[0]);
        } else if (removing->sub->kind == script_engine::bk_microthread && !removing->sub->fast) {
          threads.erase(current_thread_index);
          yield();
        }

        assert(removing->stack.length == 0);

        if (removing->sub->borrowed && removing->ref_count == 1) {
          arena.recycle(removing);
        } else for (;;) {
          --(removing->ref_count);
          if (removing->ref_count > 0) break;
          environment* next     = removing->parent;
          // A nonescaping synchronous call borrows its caller. Captured
          // parents retain their original lifetime across task suspension.
          bool const   borrowed = removing->sub->borrowed;
          arena.recycle(removing);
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
          auto* next = threads[current_thread_index-1];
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
          auto& locals=current->variables;
          auto const& globals=first_using_environment->variables;
          // Only expression entries write the result registers.
          ::engine::script::Batch packet;
          packet.locals = locals.at;
          packet.globals = globals.at;
          packet.local_count = locals.length;
          packet.global_count = globals.length;
          if (auto* outer = current->parent) {
            packet.outer = outer->variables.at;
            packet.outer_count = outer->variables.length;
            packet.outer_level = outer->sub->level;
          }
          unsigned const site=static_cast<unsigned>(c-engine->program.code.data());
          callsite.guard.reset();
          packet.context=&callsite;
          packet.local_capacity=locals.capacity;
          auto invoke = [&]() -> ::engine::script::Output {
            auto* pool = engine->constants.data();
            if (!native_view.site_index) {
              auto result = engine->native.evaluate(site, packet, pool, &engine->program);
              if (result.consumed || result.resume != ~0u) native_view = engine->native.snapshot();
              return result;
            }
            auto const* m = native_view.find(site);
            if (!m || !m->accepts(packet)) return {};
            packet.constants = pool;
            auto entry = reinterpret_cast<::engine::script::NativeEntry>(m->entry);
            return m->finish(packet, entry(packet.locals, packet.globals, &packet, pool));
          };
          auto span = invoke();
          if(packet.missing_level) {
            if(auto* frame=current->owner(packet.missing_level)){
              packet.outer_level=packet.missing_level;
              packet.outer=frame->variables.at;
              packet.outer_count=frame->variables.length;
              span = invoke();
            }
          }
          if(profile && profile->op_detail && (span.resume!=~0u||span.consumed))++profile->native_steps[dispatch.op];
          if(packet.local_count>locals.length)locals.length=packet.local_count;
          if (packet.failed) {
            auto const begin = static_cast<unsigned>(body.data() - engine->program.code.data());
            current->ip = packet.active_pc - begin + unsigned(!stopped);
            goto switch_frame;
          }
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

          auto const numeric = c->numeric & (::engine::script::expression_head - 1);
          if (numeric == logical_not) {
            auto& top = current_stack->back();
            top.set(&bool_descriptor,!top.as_boolean());
            break;
          }
          if (numeric >= first_leaf && numeric < logical_not) {
            auto const id = static_cast<NumericBinding>(numeric-first_leaf);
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
          if(numeric==inline_wait&&current_stack->back().numeric()){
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
            if (c->primitive == array_append && c->arg == 2 && a->owns_array() && a[1].has_data()
                && (!a->length_as_array() || a->get_type()->get_element()==a[1].get_type())) {
              a->append(engine->get_array_type(a[1].get_type()),a[1]);
              current_stack->pop_back();
              break;
            }
            if (numeric || (a->numeric() && (c->arg == 1 || a[1].numeric()))) {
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
          if (target->func != NULL) {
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
            } else if (target->direct && c->arg <= BindingAdapter::max_direct_args && c->arg == unsigned(target->arguments)) {
              double result;
              direct = NativeCalls::unbox(target->direct, data, argv, c->arg, result);
              if (direct && c->command == script_engine::pc_call_and_push_result && !error) {
                using K = ::engine::script::Kind;
                if (target->return_kind == K::real) ret.set(&real_descriptor, result);
                if (target->return_kind == K::boolean) ret.set(&bool_descriptor, result != 0.);
              }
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
                (stopped || bTerminate || current_thread_index >= threads.size() ||
                 threads[current_thread_index] != current || current->ip != ip)) goto switch_frame;
          } else {
            if constexpr (!observe) {
              if (target->scalar_task && c->command == pc_call && c->arg == 1) {
                  auto const& op = target->body[1];
                auto* outer = op.operand ? current->owner(op.operand) : first_using_environment;
                if (outer && op.arg < outer->variables.length && current_stack->back().numeric()) {
                  auto& dst = outer->variables.at[op.arg];
                  if (dst.numeric()) {
                    dst.set(&real_descriptor, numeric_binary(op.primitive, dst.number(), current_stack->back().number()));
                    --current_stack->length;
                    break;
                  }
                }
              }
            }
            if (!target->borrowed) ++current->ref_count;
            auto* e = new_environment(current,target);
            if(target->kind==script_engine::bk_microthread && !target->fast)
              threads.insert(++current_thread_index,e);
            else {
              if constexpr(observe) if(target->kind==script_engine::bk_microthread) ++elided;
              e->has_result=c->command==pc_call_and_push_result;
              threads[current_thread_index]=e;
            }
            e->take(*current_stack,c->arg,pc_assign,target->kind==script_engine::bk_function && c->arg<target->body.size());
            if constexpr(observe) entering_function=target->kind==script_engine::bk_function;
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
          if (c->arg && stack->back().numeric()) {
            auto const sel = stack->back().number();
            auto const& sw = engine->program.switches[c->arg - 1];
            ip = sw.default_pc;
            if (std::isnan(sel)) break;
            if (sw.dense_count) {
              if (sel >= sw.dense_base && sel < double(sw.dense_base) + sw.dense_count && sel == std::trunc(sel)) {
                auto const idx = static_cast<unsigned>(sel - sw.dense_base);
                auto const target = engine->program.switch_dense[sw.dense_begin + idx];
                if (target != ~0u) ip = target;
              }
            } else {
              auto const first = engine->program.switch_arms.begin() + sw.arms_begin;
              auto const end = first + sw.arms_count;
              auto it = std::lower_bound(first, end, sel, [](auto const& arm, double key) { return arm.key < key; });
              if (it != end && it->key == sel) ip = it->target;
            }
            break;
          }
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
            if(auto const* trace=engine->native.lookup({pc,trips},&engine->program)){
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
                      auto* next=threads[current_thread_index-run];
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
                  } else if (c->command == script_engine::pc_push_variable_writable && NativeCalls::update(*var,c,engine->constants)) {
                    ip += 8;
                    break;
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
  };
  if (woo::Order::active()) [[unlikely]] step.template operator()<true>();
  else step.template operator()<false>();
}
