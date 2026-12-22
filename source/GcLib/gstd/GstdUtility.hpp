#ifndef __GSTD_UTILITIY__
#define __GSTD_UTILITIY__

#include "GstdConstant.hpp"
#include "SmartPointer.hpp"

import dnc.engine.log;
import dnc.engine.core.utility;
namespace gstd {

// Void callbacks can fail during a frame or on the file worker. Keep the
// first diagnostic until the application boundary has reported it.
class RuntimeFailure {
    inline static std::mutex gate_;
    inline static std::wstring message_;
public:
    static void report(std::wstring message) {
        std::lock_guard lock(gate_);
        if (message_.empty()) message_ = std::move(message);
    }
    static std::wstring take() {
        std::lock_guard lock(gate_);
        return std::exchange(message_, {});
    }
};

//================================================================
//DebugUtility
class DebugUtility {
public:
	static void DumpMemoryLeaksOnExit();
};

//================================================================
//SystemUtility
class SystemUtility {
public:
};

//================================================================
//Encoding
class Encoding {
	//http://msdn.microsoft.com/ja-jp/library/system.text.encoding(v=vs.110).aspx
	//babel
	//http://d.hatena.ne.jp/A7M/20100801/1280629387
public:
	enum {
		UNKNOWN = -1,
		SHIFT_JIS = 1,
		UTF16LE,
	};

	enum {
		CP_SHIFT_JIS = 932,
	};

public:
	static int Detect(const void* data, int dataSize);
	static std::vector<char> ScriptBuffer(std::vector<char> const& bytes);
	static bool IsUtf16Le(const void* data, int dataSize);
	static int GetBomSize(const void* data, int dataSize);

	static const unsigned char BOM_UTF16LE[];
};

//================================================================
//StringUtility
class StringUtility {
public:
	static std::string ConvertWideToMulti(std::wstring const& wstr, int codeMulti = 932);
	static std::wstring ConvertMultiToWide(std::string const& str, int codeMulti = 932);
	static std::string ConvertUtf8ToMulti(std::vector<char>& text);
	static std::wstring ConvertUtf8ToWide(std::vector<char>& text);

	//----------------------------------------------------------------
	static std::vector<std::string> Split(std::string str, std::string delim);
	static void Split(std::string str, std::string delim, std::vector<std::string>& res);
	static std::string Format(const char* str, ...);

	static int CountCharacter(std::string& str, char c);
	static int CountCharacter(std::vector<char>& str, char c);
	static int ToInteger(std::string const& s);
	static double ToDouble(std::string const& s);
	static std::string Replace(std::string& source, std::string pattern, std::string placement);
	static std::string ReplaceAll(const std::string& source, std::string pattern, std::string placement, int replaceCount = INT_MAX, int start = 0, int end = 0);
	static std::string Slice(std::string const& s, int length);
	static std::string Trim(const std::string& str);

	//----------------------------------------------------------------
	//std::wstring.sizeは文字数を返す。バイト数ではない。
	static std::vector<std::wstring> Split(std::wstring str, std::wstring delim);
	static void Split(std::wstring str, std::wstring delim, std::vector<std::wstring>& res);
	static std::wstring Format(const wchar_t* str, ...);
	static std::wstring FormatToWide(const char* str, ...);

	static int CountCharacter(std::wstring& str, wchar_t c);
	static int ToInteger(std::wstring const& s);
	static double ToDouble(std::wstring const& s);
	static std::wstring Replace(std::wstring& source, std::wstring pattern, std::wstring placement);
	static std::wstring ReplaceAll(const std::wstring& source, std::wstring pattern, std::wstring placement, int replaceCount = INT_MAX, int start = 0, int end = 0);
	static std::wstring Slice(std::wstring const& s, int length);
	static std::wstring Trim(const std::wstring& str);
	static int CountAsciiSizeCharacter(std::wstring& str);
	static int GetByteSize(std::wstring& str);
};

//================================================================
//ErrorUtility
class ErrorUtility {
public:
	enum {
		ERROR_FILE_NOTFOUND,
		ERROR_PARSE,
		ERROR_END_OF_FILE,
		ERROR_OUTOFRANGE_INDEX,
	};

public:
	static std::wstring GetLastErrorMessage(DWORD error);
	static std::wstring GetLastErrorMessage();
	static std::wstring GetErrorMessage(int type);
	static std::wstring GetFileNotFoundErrorMessage(std::wstring path);
	static std::wstring GetParseErrorMessage(int line, std::wstring what);
	static std::wstring GetParseErrorMessage(std::wstring path, int line, std::wstring what);
};

//================================================================
//Math
const double PAI = 3.14159265358979323846;
class Math {
public:
	static constexpr double Square(double x) noexcept { return x * x; }
	inline static double DegreeToRadian(double angle) { return angle * PAI / 180; }
	inline static double RadianToDegree(double angle) { return angle * 180 / PAI; }

	static void InitializeFPU();

	static double Round(double val) { return floor(val + 0.5); }
};

//================================================================
//ByteOrder
class ByteOrder {
public:
	enum {
		ENDIAN_LITTLE,
		ENDIAN_BIG,
	};

public:
	static void Reverse(LPVOID buf, DWORD size);
};

//================================================================
//Sort
class SortUtility {
public:
	template <class BidirectionalIterator, class Predicate>
	static void CombSort(BidirectionalIterator first,
		BidirectionalIterator last,
		Predicate pr)
	{
		int gap = static_cast<int>(std::distance(first, last));
		if (gap < 1)
			return;

		BidirectionalIterator first2 = last;
		bool swapped = false;
		do {
			int newgap = (gap * 10 + 3) / 13;
			if (newgap < 1)
				newgap = 1;
			if (newgap == 9 || newgap == 10)
				newgap = 11;
			std::advance(first2, newgap - gap);
			gap = newgap;
			swapped = false;
			for (BidirectionalIterator target1 = first, target2 = first2;
				 target2 != last;
				 ++target1, ++target2) {
				if (pr(*target2, *target1)) {
					std::iter_swap(target1, target2);
					swapped = true;
				}
			}
		} while ((gap > 1) || swapped);
	}
};

//================================================================
//PathProperty
using PathProperty = engine::utility::PathProperty;

//================================================================
//BitAccess
class BitAccess {
public:
	template <typename T>
	static bool GetBit(T value, int bit)
	{
		T mask = (T)1 << bit;
		return (value & mask) != 0;
	}
	template <typename T>
	static T& SetBit(T& value, int bit, bool b)
	{
		T mask = (T)1 << bit;
		T write = (T)b << bit;
		value &= ~mask;
		value |= write;
		return value;
	}
	template <typename T>
	static unsigned char GetByte(T value, int bit)
	{
		return (unsigned char)(value >> bit);
	}
	template <typename T>
	static T& SetByte(T& value, int bit, unsigned char c)
	{
		T mask = (T)0xff << bit;
		T write = (T)c << bit;
		value &= ~mask;
		value |= write;
		return value;
	}
};

//================================================================
//IStringInfo
class IStringInfo {
public:
	virtual ~IStringInfo() {}
	virtual std::wstring GetInfoAsString()
	{
		void* address = this;
		char* name = (char*)typeid(*this).name();
		std::string str = StringUtility::Format("%s[%p]", name, address);
		std::wstring res = StringUtility::ConvertMultiToWide(str);
		return res;
	}
};

//================================================================
//InnerClass
//C++には内部クラスがないので、外部クラスアクセス用
template <class T>
class InnerClass {
public:
	InnerClass(T* outer = NULL) { outer_ = outer; }

protected:
	T* _GetOuter() { return outer_; }
	void _SetOuter(T* outer) { outer_ = outer; }

private:
	T* outer_;
};

//================================================================
//Singleton
template <class T>
class Singleton {
public:
	virtual ~Singleton(){};
	static T* CreateInstance()
	{
		if (_This() == NULL)
			_This() = new T();
		return _This();
	}
	static T* GetInstance()
	{
		if (_This() == NULL) {
			std::fputs("Singleton::GetInstance before initialization\n", stderr);
			std::abort();
		}
		return _This();
	}
	static void DeleteInstance()
	{
		if (_This() != NULL)
			delete _This();
		_This() = NULL;
	}

protected:
	Singleton(){};
	inline static T*& _This()
	{
		static T* s = NULL;
		return s;
	}
};

//================================================================
//Scanner
using Token = engine::utility::Token;
using Scanner = engine::utility::Scanner;

//================================================================
//TextParser
class TextParser {
public:
	enum {
		TYPE_REAL,
		TYPE_BOOLEAN,
		TYPE_STRING,
	};

	class Result {
		friend TextParser;

	protected:
		int type_{};
		int pos_{};
		std::wstring valueString_;
		union {
			double valueReal_{};
			bool valueBoolean_;
		};

	public:
		virtual ~Result(){};
		int GetType() { return type_; }
		double GetReal()
		{
			double res = valueReal_;
			if (IsBoolean())
				res = valueBoolean_ ? 1.0 : 0.0;
			if (IsString())
				res = StringUtility::ToDouble(valueString_);
			return res;
		}
		void SetReal(double value)
		{
			type_ = TYPE_REAL;
			valueReal_ = value;
		}
		bool GetBoolean()
		{
			bool res = valueBoolean_;
			if (IsReal())
				res = (valueReal_ != 0.0 ? true : false);
			if (IsString())
				res = (valueString_ == L"true" ? true : false);
			return res;
		}
		void SetBoolean(bool value)
		{
			type_ = TYPE_BOOLEAN;
			valueBoolean_ = value;
		}
		std::wstring GetString()
		{
			std::wstring res = valueString_;
			if (IsReal())
				res = gstd::StringUtility::Format(L"%f", valueReal_);
			if (IsBoolean())
				res = (valueBoolean_ ? L"true" : L"false");
			return res;
		}
		void SetString(std::wstring value)
		{
			type_ = TYPE_STRING;
			valueString_ = value;
		}
		bool IsReal() { return type_ == TYPE_REAL; }
		bool IsBoolean() { return type_ == TYPE_BOOLEAN; }
		bool IsString() { return type_ == TYPE_STRING; }
	};

public:
	TextParser();
	TextParser(std::string source);
	virtual ~TextParser();

	void SetSource(std::string source);
	Result GetResult();
	double GetReal();
	bool HasError() const { return !error_.empty() || (scan_ != NULL && scan_->HasError()); }
	std::wstring const& GetErrorMessage() const { return !error_.empty() || scan_ == NULL ? error_ : scan_->GetErrorMessage(); }

protected:
	std::wstring error_;
	gstd::ref_count_ptr<Scanner> scan_;

	void _RaiseError(std::wstring message);
	Result _ParseComparison(int pos);
	Result _ParseSum(int pos);
	Result _ParseProduct(int pos);
	Result _ParseTerm(int pos);
	virtual Result _ParseIdentifer(int pos);
};

//================================================================
//Font
class Font {
public:
	Font();
	virtual ~Font();
	void CreateFont(const wchar_t* type, int size, bool bBold = false, bool bItalic = false, bool bLine = false);
	void CreateFontIndirect(const LOGFONT& fontInfo);
	void Clear();
	HFONT GetHandle() { return hFont_; }
	LOGFONT GetInfo() { return info_; }

public:
	const static wchar_t* GOTHIC;
	const static wchar_t* MINCHOH;

protected:
	HFONT hFont_;
	LOGFONT info_;
};

//================================================================
//ObjectPool
template <class T, bool SYNC>
class ObjectPool {
public:
	ObjectPool() {}
	virtual ~ObjectPool() {}
	virtual gstd::ref_count_ptr<T, SYNC> GetPoolObject(int type)
	{
		gstd::ref_count_ptr<T, SYNC> res = NULL;
		if (listCachePool_[type].size() > 0) {
			res = listCachePool_[type].back();
			listCachePool_[type].pop_back();
		} else {
			res = _CreatePoolObject(type);
		}
		listUsedPool_[type].push_back(res);
		return res;
	}

	int GetUsedPoolObjectCount()
	{
		int res = 0;
		for (int i = 0; i < listUsedPool_.size(); i++) {
			res += listUsedPool_[i].size();
		}
		return res;
	}

	int GetCachePoolObjectCount()
	{
		int res = 0;
		for (int i = 0; i < listCachePool_.size(); i++) {
			res += listCachePool_[i].size();
		}
		return res;
	}

protected:
	std::vector<std::list<gstd::ref_count_ptr<T, SYNC>>> listUsedPool_;
	std::vector<std::vector<gstd::ref_count_ptr<T, SYNC>>> listCachePool_;

	virtual void _CreatePool(int countType)
	{
		listUsedPool_.resize(countType);
		listCachePool_.resize(countType);
	}
	virtual gstd::ref_count_ptr<T, SYNC> _CreatePoolObject(int type) = 0;
	virtual void _ResetPoolObject(gstd::ref_count_ptr<T, SYNC>& obj) {}
	virtual void _ArrangePool()
	{
		int countType = listUsedPool_.size();
		for (int iType = 0; iType < countType; iType++) {
			std::list<gstd::ref_count_ptr<T, SYNC>>* listUsed = &listUsedPool_[iType];
			std::vector<gstd::ref_count_ptr<T, SYNC>>* listCache = &listCachePool_[iType];

			auto itr = listUsed->begin();
			for (; itr != listUsed->end();) {
				gstd::ref_count_ptr<T, SYNC> obj = (*itr);
				if (obj.GetReferenceCount() == 2) {
					itr = listUsed->erase(itr);
					_ResetPoolObject(obj);
					listCache->push_back(obj);
				} else {
					itr++;
				}
			}
		}
	}
};

} // namespace gstd

#endif
