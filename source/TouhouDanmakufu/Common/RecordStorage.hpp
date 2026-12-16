#pragma once
#include "../../GcLib/gstd/File.hpp"
#include <span>

namespace record_storage {
using gstd::ByteBuffer;
using gstd::File;
using gstd::RecordBuffer;
using gstd::RecordEntry;

// Each level has its own exact boundary. Never let a nested size consume a sibling.
struct Reader {
	std::span<char> rest;

	template<class T> bool take(T& out)
	{
		if (rest.size() < sizeof(T)) return false;
		memcpy(&out, rest.data(), sizeof(T));
		rest = rest.subspan(sizeof(T));
		return true;
	}
	bool block(std::span<char>& out)
	{
		int size;
		if (!take(size) || size < 0 || size > rest.size()) return false;
		out = rest.first(size);
		rest = rest.subspan(size);
		return true;
	}
	bool unpack(RecordBuffer& rec)
	{
		int count;
		if (!take(count) || count < 0 || count > rest.size() / 9) return false;
		rec.Clear();
		for (int i = 0; i < count; ++i) {
			char type;
			std::span<char> name, bytes;
			if (!take(type) || !block(name) || !block(bytes)) return false;
			std::string key(name.data(), name.size());
			if (rec.IsExists(key) || (type == RecordEntry::TYPE_STRING_W && bytes.size() % sizeof(wchar_t))) return false;
			rec.SetRecord(type, key, bytes.data(), static_cast<DWORD>(bytes.size()));
		}
		return rest.empty();
	}
};

inline bool load(std::wstring const& path, std::string_view header, RecordBuffer& rec)
{
	File file(path);
	LARGE_INTEGER size{};
	if (!file.Open() || !GetFileSizeEx(file.GetHandle(), &size) || size.QuadPart < 0 ||
		size.QuadPart > INT_MAX || static_cast<size_t>(size.QuadPart) < header.size() + sizeof(int)) return false;
	std::vector<char> bytes(size.QuadPart);
	return file.Read(bytes.data(), static_cast<DWORD>(bytes.size())) == bytes.size()
		&& !memcmp(bytes.data(), header.data(), header.size())
		&& Reader{std::span(bytes).subspan(header.size())}.unpack(rec);
}

inline bool save(std::wstring const& path, std::string header, RecordBuffer& rec, auto validate)
{
	ByteBuffer bytes;
	bytes.Write(header.data(), static_cast<DWORD>(header.size()));
	rec.Write(bytes);
	auto temp = path + L"." + std::to_wstring(GetCurrentProcessId()) + L"." +
		std::to_wstring(GetCurrentThreadId()) + L"." + std::to_wstring(GetTickCount64()) + L".tmp";
	auto file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE) return false;
	DWORD written = 0;
	auto size = static_cast<DWORD>(bytes.GetSize());
	bool complete = WriteFile(file, bytes.GetPointer(), size, &written, nullptr) && written == size && FlushFileBuffers(file);
	if (CloseHandle(file) && complete && validate(temp)
		&& MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
		return true;
	DeleteFileW(temp.c_str());
	return false;
}
} // namespace record_storage
