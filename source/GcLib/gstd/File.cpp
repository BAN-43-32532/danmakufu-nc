#include <cassert>
#include <climits>
#include <cstring>
#include "File.hpp"
import std;
#include "GstdUtility.hpp"
#include "Logger.hpp"
#include "EngineServices.hpp"

using namespace gstd;

namespace {
bool read_exact(Reader& reader, void* dst, DWORD size)
{
	return size == 0 || (dst != nullptr && reader.Read(dst, size) == size);
}
std::size_t reader_remaining(Reader& reader)
{
	if (auto* bb = dynamic_cast<ByteBuffer*>(&reader))
		return bb->GetOffset() <= bb->GetSize() ? static_cast<std::size_t>(bb->GetSize() - bb->GetOffset()) : 0;
	if (auto* f = dynamic_cast<File*>(&reader)) {
		int const sz = f->GetSize();
		LONG const pos = f->GetFilePointer();
		return (sz >= 0 && pos >= 0 && pos <= sz) ? static_cast<std::size_t>(sz - pos) : 0;
	}
	return static_cast<std::size_t>(INT_MAX);
}
int apply_decompressed(ByteBuffer& buf, engine::result<std::vector<std::byte>> const& out)
{
	if (!out)
		return 0;
	int outSize = static_cast<int>(out->size());
	buf.Clear();
	if (outSize > 0) {
		buf.SetSize(outSize);
		memcpy(buf.GetPointer(0), out->data(), static_cast<std::size_t>(outSize));
	}
	buf.Seek(0);
	return outSize;
}
}

/**********************************************************
//ByteBuffer
**********************************************************/
ByteBuffer::ByteBuffer():reserve_(0),size_(0),offset_(0),data_(&empty_) {}
ByteBuffer::ByteBuffer(ByteBuffer& src):ByteBuffer(){Copy(src);}
ByteBuffer::~ByteBuffer(){if(data_!=local_)delete[] data_;}
int ByteBuffer::_GetReservedSize(){return reserve_;}
bool ByteBuffer::_Resize(int size)
{
    if (size < 0) return false;
    char* next=size<=capacity_?local_:new char[size];
    int copied=min(size,size_);
    if(next!=data_){
        if(copied)memcpy(next,data_,copied);
        if(data_!=local_)delete[] data_;
        data_=next;
    }
    if(size>copied)ZeroMemory(next+copied,size-copied);
    reserve_ = size_ = size;
    return true;
}
void ByteBuffer::Copy(ByteBuffer& src)
{
    if(this==&src)return;
    if(reserve_!=src.reserve_)_Resize(src.reserve_);
    offset_=src.offset_;
    size_=src.size_;
    if(reserve_)memcpy(data_,src.data_,reserve_);
}
void ByteBuffer::Clear()
{
    if(data_!=local_)delete[] data_;
    data_=local_;
    offset_=reserve_=size_=0;
}
void ByteBuffer::Seek(int pos)
{
	offset_ = pos;
	if (offset_ < 0)
		offset_ = 0;
	else if (offset_ > size_)
		offset_ = size_;
}
bool ByteBuffer::SetSize(int size)
{
	return _Resize(size);
}
DWORD ByteBuffer::Write(LPVOID buf, DWORD size)
{
	if (!size || !buf || offset_ < 0)
		return 0;
	std::uint64_t end = static_cast<std::uint64_t>(offset_) + size;
	if (end > static_cast<std::uint64_t>(INT_MAX))
		return 0;
	if (end > static_cast<std::uint64_t>(reserve_)) {
		int prev = size_;
		int sizeNew = end > static_cast<std::uint64_t>(INT_MAX / 2) ? INT_MAX : static_cast<int>(end * 2);
		_Resize(sizeNew);
		size_ = prev;
	}
	memcpy(&data_[offset_], buf, size);
	offset_ += static_cast<int>(size);
	size_ = max(size_, offset_);
	return size;
}
DWORD ByteBuffer::Read(LPVOID buf, DWORD size)
{
	if (!size || !buf || offset_ < 0 || offset_ >= size_)
		return 0;
	DWORD count = min(size, static_cast<DWORD>(size_ - offset_));
	memcpy(buf, &data_[offset_], count);
	offset_ += static_cast<int>(count);
	return count;
}
char* ByteBuffer::GetPointer(int offset)
{
	if (offset < 0 || offset > size_)
		return nullptr;
	return &data_[offset];
}
int ByteBuffer::Decompress()
{
	if (size_ <= 0)
		return 0;
	return apply_decompressed(
		*this, engine::vfs::inflate_zlib(std::as_bytes(std::span(data_, static_cast<std::size_t>(size_))))
	);
}
int ByteBuffer::Decompress(int size)
{
	if (size < 0 || size_ <= 0)
		return 0;
	return apply_decompressed(
		*this,
		engine::vfs::inflate_zlib(
			std::as_bytes(std::span(data_, static_cast<std::size_t>(size_))),
			static_cast<std::size_t>(size)
		)
	);
}

/**********************************************************
//File
**********************************************************/
File::File()
{
	hFile_ = NULL;
	path_ = L"";
}
File::File(std::wstring path)
{
	hFile_ = NULL;
	path_ = path;
}
File::~File()
{
	Close();
}
bool File::CreateDirectory()
{
	std::wstring dir = PathProperty::GetFileDirectory(path_);
	if (dir.empty())
		return true;
	return engine::vfs::create_directories(dir);
}
void File::Delete()
{
	Close();
	::DeleteFile(path_.c_str());
}
bool File::IsExists()
{
	if (hFile_ != NULL)
		return true;

	bool res = IsExists(path_);
	return res;
}
bool File::IsExists(std::wstring path)
{
	bool res = PathFileExists(path.c_str()) == TRUE;
	return res;
}
bool File::IsDirectory()
{
	WIN32_FIND_DATA fData;
	HANDLE hFile = ::FindFirstFile(path_.c_str(), &fData);
	bool res = hFile != INVALID_HANDLE_VALUE ? true : false;
	if (res)
		res = (FILE_ATTRIBUTE_DIRECTORY & fData.dwFileAttributes) > 0;

	::FindClose(hFile);
	return res;
}
int File::GetSize()
{
	if (hFile_ != NULL) {
		LARGE_INTEGER size{};
		if (!::GetFileSizeEx(hFile_, &size)) return 0;
		return size.QuadPart > INT_MAX ? INT_MAX : static_cast<int>(size.QuadPart);
	}

	int res = 0;
	WIN32_FIND_DATA fData;
	HANDLE hFile = ::FindFirstFile(path_.c_str(), &fData);
	if(hFile==INVALID_HANDLE_VALUE)return 0;
	res=fData.nFileSizeHigh||fData.nFileSizeLow>INT_MAX?INT_MAX:int(fData.nFileSizeLow);
	::FindClose(hFile);
	return res;
}

bool File::Open()
{
	return this->Open(AccessType::READ);
}
bool File::Open(AccessType typeAccess)
{
	if (hFile_ != NULL)
		this->Close();

	DWORD access = typeAccess == AccessType::READ ? GENERIC_READ : GENERIC_READ | GENERIC_WRITE;
	hFile_ = ::CreateFile(path_.c_str(), access,
		FILE_SHARE_READ, NULL, OPEN_EXISTING,
		FILE_ATTRIBUTE_NORMAL, NULL);
	if (hFile_ == INVALID_HANDLE_VALUE) {
		hFile_ = NULL;
		return false;
	}
	return true;
}
bool File::Create()
{
	if (hFile_ != NULL)
		this->Close();
	hFile_ = CreateFile(path_.c_str(), GENERIC_READ | GENERIC_WRITE,
		FILE_SHARE_READ, NULL, CREATE_ALWAYS,
		FILE_ATTRIBUTE_NORMAL, NULL);
	if (hFile_ == INVALID_HANDLE_VALUE) {
		hFile_ = NULL;
		return false;
	}
	return true;
}
void File::Close()
{
	if (hFile_ != NULL)
		CloseHandle(hFile_);
	hFile_ = NULL;
}

DWORD File::Read(LPVOID buf, DWORD size)
{
	if (hFile_ == NULL || !buf || !size) return 0;
	DWORD res = 0;
	if (!::ReadFile(hFile_, buf, size, &res, NULL)) return 0;
	return res;
}
DWORD File::Write(LPVOID buf, DWORD size)
{
	if (hFile_ == NULL || !buf || !size) return 0;
	DWORD res = 0;
	if (!::WriteFile(hFile_, buf, size, &res, NULL)) return 0;
	return res;
}
bool File::IsEqualsPath(std::wstring path1, std::wstring path2)
{
	path1 = PathProperty::GetUnique(path1);
	path2 = PathProperty::GetUnique(path2);
	bool res = (wcscmp(path1.c_str(), path2.c_str()) == 0);
	return res;
}
std::vector<std::wstring> File::GetFilePathList(std::wstring dir)
{
	std::vector<std::wstring> res;

	WIN32_FIND_DATA data;
	HANDLE hFind;
	std::wstring findDir = dir + L"*.*";
	hFind = FindFirstFile(findDir.c_str(), &data);
	if (hFind == INVALID_HANDLE_VALUE) return res;
	do {
		std::wstring name = data.cFileName;
		if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
			&& (name != L".." && name != L".")) {
			//ディレクトリ
			std::wstring tDir = dir + name;
			tDir += L"\\";

			continue;
		}
		if (wcscmp(data.cFileName, L"..") == 0 || wcscmp(data.cFileName, L".") == 0)
			continue;

		//ファイル
		std::wstring path = dir + name;

		res.push_back(path);

	} while (FindNextFile(hFind, &data));
	FindClose(hFind);

	return res;
}
std::vector<std::wstring> File::GetDirectoryPathList(std::wstring dir)
{
	std::vector<std::wstring> res;

	WIN32_FIND_DATA data;
	HANDLE hFind;
	std::wstring findDir = dir + L"*.*";
	hFind = FindFirstFile(findDir.c_str(), &data);
	if (hFind == INVALID_HANDLE_VALUE) return res;
	do {
		std::wstring name = data.cFileName;
		if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && (name != L".." && name != L".")) {
			//ディレクトリ
			std::wstring tDir = dir + name;
			tDir += L"\\";
			res.push_back(tDir);
			continue;
		}
		if (wcscmp(data.cFileName, L"..") == 0 || wcscmp(data.cFileName, L".") == 0)
			continue;

		//ファイル

	} while (FindNextFile(hFind, &data));
	FindClose(hFind);

	return res;
}

/**********************************************************
//ArchiveFileEntry
**********************************************************/
ArchiveFileEntry::ArchiveFileEntry()
{
	typeCompress_ = CT_NON;
	sizeData_ = 0;
	sizeCompressed_ = 0;
	offset_ = 0;
}
ArchiveFileEntry::~ArchiveFileEntry()
{
}
int ArchiveFileEntry::_GetEntryRecordSize()
{
	int res = 0;

	res += sizeof(int);
	res += StringUtility::GetByteSize(dir_);
	res += sizeof(int);
	res += StringUtility::GetByteSize(name_);
	res += sizeof(CompressType);
	res += sizeof(int);
	res += sizeof(int);
	res += sizeof(int);

	return res;
}
void ArchiveFileEntry::_WriteEntryRecord(ByteBuffer& buf)
{
	buf.WriteInteger(dir_.size());
	buf.Write(&dir_[0], StringUtility::GetByteSize(dir_));
	buf.WriteInteger(name_.size());
	buf.Write(&name_[0], StringUtility::GetByteSize(name_));
	buf.Write(&typeCompress_, sizeof(CompressType));
	buf.WriteInteger(sizeData_);
	buf.WriteInteger(sizeCompressed_);
	buf.WriteInteger(offset_);
}
void ArchiveFileEntry::_ReadEntryRecord(ByteBuffer& buf)
{
	int dirLen = buf.ReadInteger();
	if (dirLen < 0 || dirLen > (16 << 20)) return;
	dir_.resize(static_cast<std::size_t>(dirLen));
	buf.Read(dir_.data(), static_cast<DWORD>(StringUtility::GetByteSize(dir_)));
	int nameLen = buf.ReadInteger();
	if (nameLen < 0 || nameLen > (16 << 20)) return;
	name_.resize(static_cast<std::size_t>(nameLen));
	buf.Read(name_.data(), static_cast<DWORD>(StringUtility::GetByteSize(name_)));
	buf.Read(&typeCompress_, sizeof(CompressType));
	sizeData_ = buf.ReadInteger();
	sizeCompressed_ = buf.ReadInteger();
	offset_ = buf.ReadInteger();
}
/**********************************************************
//FileArchiver
**********************************************************/
FileArchiver::FileArchiver()
{
}
FileArchiver::~FileArchiver()
{
}
bool FileArchiver::CreateArchiveFile(std::wstring path)
{
	bool res = true;
	File fileArchive(path);
	if (!fileArchive.Create())
		return false;

	fileArchive.Write((char*)&HEADER_ARCHIVEFILE[0], HEADER_ARCHIVEFILE.size());
	fileArchive.WriteInteger(listEntry_.size());

	int posArchiveEntryHeaderStart = fileArchive.GetFilePointer();
	fileArchive.WriteBoolean(false);
	fileArchive.WriteInteger(0);

	int posEntryStart = fileArchive.GetFilePointer();

	std::list<ref_count_ptr<ArchiveFileEntry>>::iterator itr;
	for (itr = listEntry_.begin(); itr != listEntry_.end(); itr++) {
		ref_count_ptr<ArchiveFileEntry> entry = *itr;

		std::wstring name = entry->GetName();
		entry->SetName(PathProperty::GetFileName(name));

		fileArchive.WriteInteger(entry->_GetEntryRecordSize());

		ByteBuffer buf;
		entry->_WriteEntryRecord(buf);
		fileArchive.Write(buf.GetPointer(), buf.GetSize());

		entry->SetName(name);
	}
	int posEntryEnd = fileArchive.GetFilePointer();

	for (itr = listEntry_.begin(); itr != listEntry_.end(); itr++) {
		ref_count_ptr<ArchiveFileEntry> entry = *itr;
		std::wstring path = entry->GetName();
		File file(path);
		if (!file.Open())
			return false;

		entry->_SetDataSize(file.GetSize());
		entry->_SetOffset(fileArchive.GetFilePointer());
		ByteBuffer buf;
		buf.SetSize(file.GetSize());
		file.Read(buf.GetPointer(), buf.GetSize());

		ArchiveFileEntry::CompressType typeCompress = entry->GetCompressType();
		if (typeCompress == ArchiveFileEntry::CT_NON) {
			fileArchive.Write(buf.GetPointer(), buf.GetSize());
		} else if (typeCompress == ArchiveFileEntry::CT_COMPRESS) {
			ByteBuffer bufComp;
			Compressor inflater;
			inflater.Compress(buf, bufComp);

			entry->_SetCompressedDataSize(bufComp.GetSize());
			fileArchive.Write(bufComp.GetPointer(), bufComp.GetSize());
		}
	}

	//とりあえず非圧縮で書き込む
	fileArchive.Seek(posArchiveEntryHeaderStart);
	fileArchive.WriteBoolean(false);
	fileArchive.WriteInteger(0);
	for (itr = listEntry_.begin(); itr != listEntry_.end(); itr++) {
		ref_count_ptr<ArchiveFileEntry> entry = *itr;

		std::wstring name = entry->GetName();
		entry->SetName(PathProperty::GetFileName(name));

		fileArchive.WriteInteger(entry->_GetEntryRecordSize());

		ByteBuffer buf;
		entry->_WriteEntryRecord(buf);
		fileArchive.Write(buf.GetPointer(), buf.GetSize());

		entry->SetName(name);
	}

	//圧縮可能か調べる
	fileArchive.Seek(posEntryStart);
	int sizeEntry = posEntryEnd - posEntryStart;
	ByteBuffer bufEntryIn;
	ByteBuffer bufEntryOut;
	bufEntryIn.SetSize(sizeEntry);
	fileArchive.Read(bufEntryIn.GetPointer(), sizeEntry);

	Compressor compEntry;
	compEntry.Compress(bufEntryIn, bufEntryOut);
	if (bufEntryOut.GetSize() < sizeEntry) {
		//エントリ圧縮
		fileArchive.Seek(posArchiveEntryHeaderStart);
		fileArchive.WriteBoolean(true);
		fileArchive.WriteInteger(bufEntryOut.GetSize());
		fileArchive.Write(bufEntryOut.GetPointer(), bufEntryOut.GetSize());

		int sizeGap = sizeEntry - bufEntryOut.GetSize();
		ByteBuffer bufGap;
		bufGap.SetSize(sizeGap);
		fileArchive.Write(bufGap.GetPointer(), sizeGap);
	}

	return res;
}

/**********************************************************
//ArchiveFile
**********************************************************/
ArchiveFile::ArchiveFile(std::wstring path)
{
	file_ = new File(path);
}
ArchiveFile::~ArchiveFile()
{
	Close();
}
bool ArchiveFile::Open()
{
 if (!mapEntry_.empty()) return true;
 auto entries = engine::vfs::index_archive(file_->GetPath());
 if (!entries) return false;
 for (auto& source : *entries) {
  ref_count_ptr<ArchiveFileEntry> entry = new ArchiveFileEntry();
  entry->_SetArchivePath(source.path);
  entry->SetDirectory(source.directory);
  entry->SetName(source.name);
  entry->SetCompressType(source.compressed ? ArchiveFileEntry::CT_COMPRESS : ArchiveFileEntry::CT_NON);
  entry->_SetDataSize(static_cast<int>(source.size));
  entry->_SetCompressedDataSize(static_cast<int>(source.packed));
  entry->_SetOffset(static_cast<int>(source.offset));
  mapEntry_.emplace(source.name, entry);
 }
 return true;
}
void ArchiveFile::Close()
{
	file_->Close();
}
std::set<std::wstring> ArchiveFile::GetKeyList()
{
	std::set<std::wstring> res;
	std::multimap<std::wstring, ref_count_ptr<ArchiveFileEntry>>::iterator itr = mapEntry_.begin();
	for (; itr != mapEntry_.end(); itr++) {
		ref_count_ptr<ArchiveFileEntry> entry = itr->second;
		// std::wstring key = entry->GetDirectory() + entry->GetName();
		std::wstring key = entry->GetName();
		res.insert(key);
	}
	return res;
}
std::vector<ref_count_ptr<ArchiveFileEntry>> ArchiveFile::GetEntryList(std::wstring name)
{
	std::vector<ref_count_ptr<ArchiveFileEntry>> res;
	if (!IsExists(name))
		return res;

	std::pair<std::multimap<std::wstring, ref_count_ptr<ArchiveFileEntry>>::iterator,
		std::multimap<std::wstring, ref_count_ptr<ArchiveFileEntry>>::iterator>
		itrPair = mapEntry_.equal_range(name);
	for (; itrPair.first != itrPair.second; itrPair.first++) {
		ref_count_ptr<ArchiveFileEntry> entry = (itrPair.first)->second;
		res.push_back(entry);
	}

	return res;
}
bool ArchiveFile::IsExists(std::wstring name)
{
	return mapEntry_.find(name) != mapEntry_.end();
}
ref_count_ptr<ByteBuffer> ArchiveFile::CreateEntryBuffer(ref_count_ptr<ArchiveFileEntry> entry)
{
 if (entry == NULL || entry->GetOffset() < 0 || entry->GetDataSize() < 0 || entry->GetCompressedDataSize() < 0) return NULL;
 engine::vfs::Entry source{entry->GetArchivePath(), {}, {}, static_cast<uint64_t>(entry->GetOffset()),
  static_cast<uint64_t>(entry->GetDataSize()), static_cast<uint64_t>(entry->GetCompressedDataSize()),
  entry->GetCompressType() == ArchiveFileEntry::CT_COMPRESS};
 ref_count_ptr<ByteBuffer> buffer = new ByteBuffer();
 buffer->SetSize(entry->GetDataSize());
 if (!source.read({reinterpret_cast<std::byte*>(buffer->GetPointer()), source.size})) return NULL;
 return buffer;
}

/**********************************************************
//FileManager
**********************************************************/
FileManager* FileManager::thisBase_ = NULL;
struct FileManager::Loading {
 engine::vfs::FileSystem standalone;
 engine::vfs::FileSystem* files{&standalone};
 engine::content::Catalog privateCatalog;
 engine::content::Catalog* catalog{&privateCatalog};
 std::wstring module = PathProperty::GetUnique(PathProperty::GetModuleDirectory());
	// A queued event keeps just its registration alive. Reusing a listener address
	// after removal cannot redirect old events to the new object.
	struct Registration {
		std::recursive_mutex callback;
		LoadThreadListener* listener{};
	};
	std::mutex gate;
	std::map<LoadThreadListener*, std::shared_ptr<Registration>> listeners;
	std::unique_ptr<engine::jobs::JobSystem> fallback;
	engine::jobs::JobSystem* jobs{};
	bool closed{};
};

namespace gstd {
bool archive_mounted(FileManager const& manager, std::wstring_view path) {
  return manager.loading_->files->is_mounted(path);
}
}

FileManager::FileManager() : loading_(std::make_unique<Loading>()) {}
FileManager::~FileManager()
{
	EndLoadThread();
	if (thisBase_ == this) thisBase_ = nullptr;
}

auto EngineServices::dependencies(FileManager& manager) -> engine::content::Catalog& {
  return *manager.loading_->catalog;
}

void FileManager::BindJobs(EngineServices& services)
{
	loading_->jobs = &services.jobs;
	loading_->files = &services.files;
  mount_epoch_.fetch_add(1, std::memory_order_release);
  if(services.catalog) loading_->catalog=services.catalog;
}

bool FileManager::Initialize()
{
	if (thisBase_ != NULL) return false;
	thisBase_ = this;
	return true;
}

void FileManager::EndLoadThread()
{
	auto& state = *loading_;
	engine::jobs::JobSystem* jobs;
	{
		std::lock_guard lock(state.gate);
		state.closed = true;
		jobs = state.jobs;
	}
	if (!jobs || jobs->is_loading_thread()) return;
	jobs->wait_loading_idle();
	if (state.fallback) jobs->stop();
}

bool FileManager::AddArchiveFile(std::wstring path, std::uint64_t* confirmed)
{
  auto const epoch = MountEpoch();
  if (IsArchiveMounted(path)) {
    if (confirmed) *confirmed = epoch;
    return true;
  }
  std::wstring conflict;
  bool mounted{};
  engine::error failure{};
  loading_->catalog->change([&] {
    auto change = loading_->files->mount(path, &conflict);
    mounted = change.has_value();
    if (!mounted) failure = change.error();
    if (change.value_or(false)) mount_epoch_.fetch_add(1, std::memory_order_release);
    // Capture the version while the catalog still excludes removal.
    if (mounted && confirmed) *confirmed = MountEpoch();
    return change.value_or(false);
  });
  if (mounted) return true;
  if (conflict.empty()) {
    auto reason = L"unknown";
    switch (failure) {
    case engine::error::invalid_argument: reason = L"invalid_argument"; break;
    case engine::error::invalid_handle: reason = L"invalid_handle"; break;
    case engine::error::invalid_stream: reason = L"invalid_stream"; break;
    case engine::error::unsupported_format: reason = L"unsupported_format"; break;
    case engine::error::read_failed: reason = L"read_failed"; break;
    case engine::error::platform_unavailable: reason = L"platform_unavailable"; break;
    case engine::error::seek_failed: reason = L"seek_failed"; break;
    }
    Logger::WriteWarn(L"Archive mount failed [" + PathProperty::ReduceModuleDirectory(path) + L"] " + reason);
    return false;
  }
  auto log = StringUtility::Format(L"archive file entry already exists[%s]", PathProperty::ReduceModuleDirectory(conflict).c_str());
  Logger::WriteWarn(log);
  return false;
}
bool FileManager::RemoveArchiveFile(std::wstring path)
{
  loading_->catalog->change([&] {
    auto removed = loading_->files->unmount(path);
    mount_epoch_.fetch_add(1, std::memory_order_release);
    return removed;
  });
  return true;
}
void FileManager::ClearArchives()
{
  loading_->catalog->change([&] {
    auto changed = loading_->files->clear();
    mount_epoch_.fetch_add(1, std::memory_order_release);
    return changed;
  });
}
engine::result<engine::ByteSource> EngineServices::OpenSource(FileManager& manager, std::wstring const& path)
{
 if (path.empty()) return std::unexpected(engine::error::invalid_argument);
 auto& loading = *manager.loading_;
 return loading.files->open(PathProperty::GetUnique(path), loading.module);
}
ref_count_ptr<FileReader> FileManager::GetFileReader(std::wstring path)
{
 if (path.empty()) return NULL;
 std::uint64_t ticket{};
 auto const source = loading_->catalog->resolve(*loading_->files,PathProperty::GetUnique(path), loading_->module,ticket);
 if (!source) return NULL;
 ref_count_ptr<ArchiveFileEntry> entry;
 if (!source->name.empty() || !source->directory.empty() || source->offset > 0 || source->compressed) {
  entry = new ArchiveFileEntry();
  entry->_SetArchivePath(source->path);
  entry->SetDirectory(source->directory);
  entry->SetName(source->name);
  entry->SetCompressType(source->compressed ? ArchiveFileEntry::CT_COMPRESS : ArchiveFileEntry::CT_NON);
  entry->_SetDataSize(static_cast<int>(source->size));
  entry->_SetCompressedDataSize(static_cast<int>(source->packed));
  entry->_SetOffset(static_cast<int>(source->offset));
 }
 auto* managed=new ManagedFileReader(new File(source->path), entry);
 managed->generation=ticket;
 ref_count_ptr<FileReader> reader=managed;
 reader->_SetOriginalPath(path);
 return reader;
}

ref_count_ptr<ByteBuffer> FileManager::_GetByteBuffer(ref_count_ptr<ArchiveFileEntry> entry)
{
	ref_count_ptr<ByteBuffer> res = NULL;
	Lock lock(lock_);
	std::wstring key = entry->GetDirectory() + entry->GetName();
	if (mapByteBuffer_.find(key) != mapByteBuffer_.end()) {
		res = mapByteBuffer_[key];
	} else {
		res = ArchiveFile::CreateEntryBuffer(entry);
		if (res != NULL)
			mapByteBuffer_[key] = res;
	}
	return res;
}
void FileManager::_ReleaseByteBuffer(ref_count_ptr<ArchiveFileEntry> entry)
{
	{
		Lock lock(lock_);
		std::wstring key = entry->GetDirectory() + entry->GetName();
		if (mapByteBuffer_.find(key) == mapByteBuffer_.end())
			return;
		ref_count_ptr<ByteBuffer> buffer = mapByteBuffer_[key];
		if (buffer.GetReferenceCount() == 2) {
			mapByteBuffer_.erase(key);
		}
	}
}
bool FileManager::AddLoadThreadEvent(ref_count_ptr<LoadThreadEvent> event)
{
	auto& state = *loading_;
	std::lock_guard lock(state.gate);
	if (state.closed && (!state.jobs || !state.jobs->is_loading_thread())) return false;
	auto it = state.listeners.find(event->GetListener());
	if (it == state.listeners.end()) return false;
	if (!state.jobs) {
		// Standalone tools that only read files never launch a pool.
		auto jobs = std::make_unique<engine::jobs::JobSystem>();
		if (!jobs->start({1})) return false;
		state.fallback = std::move(jobs);
		state.jobs = state.fallback.get();
	}
	return static_cast<bool>(state.jobs->post_loading([registration = it->second, event] {
		std::lock_guard guard(registration->callback);
		if (registration->listener) registration->listener->CallFromLoadThread(event);
	}));
}

void FileManager::AddLoadThreadListener(LoadThreadListener* listener)
{
	auto& state = *loading_;
	std::lock_guard lock(state.gate);
	if (state.closed || !listener || state.listeners.contains(listener)) return;
	std::shared_ptr<Loading::Registration> registration = std::make_unique<Loading::Registration>();
	registration->listener = listener;
	state.listeners.emplace(listener, std::move(registration));
}

void FileManager::RemoveLoadThreadListener(LoadThreadListener* listener)
{
	std::shared_ptr<Loading::Registration> registration;
	{
		std::lock_guard lock(loading_->gate);
		auto node = loading_->listeners.extract(listener);
		if (node.empty()) return;
		registration = std::move(node.mapped());
	}
	// Never wait for a callback under the file, queue or listener-map lock.
	std::lock_guard guard(registration->callback);
	registration->listener = nullptr;
}

bool FileManager::IsThreadLoadComplete()
{
	std::lock_guard lock(loading_->gate);
	return !loading_->jobs || loading_->jobs->is_loading_idle();
}

void FileManager::WaitForThreadLoadComplete()
{
	engine::jobs::JobSystem* jobs;
	{
		std::lock_guard lock(loading_->gate);
		jobs = loading_->jobs;
	}
	// The single consumer cannot wait for its own callback to finish.
	if (jobs && !jobs->is_loading_thread()) jobs->wait_loading_idle();
}

/**********************************************************
//ManagedFileReader
**********************************************************/
ManagedFileReader::ManagedFileReader(ref_count_ptr<File> file, ref_count_ptr<ArchiveFileEntry> entry)
{
	offset_ = 0;
	file_ = file;
	entry_ = entry;

	if (entry_ == NULL) {
		type_ = TYPE_NORMAL;
	} else if (entry_->GetCompressType() == ArchiveFileEntry::CT_NON && entry_ != NULL) {
		type_ = TYPE_ARCHIVED;
	} else if (entry_->GetCompressType() != ArchiveFileEntry::CT_NON && entry_ != NULL) {
		type_ = TYPE_ARCHIVED_COMPRESSED;
	}
}
ManagedFileReader::~ManagedFileReader()
{
	Close();
}
bool ManagedFileReader::Open()
{
	bool res = false;
	offset_ = 0;
	if (type_ == TYPE_NORMAL) {
		res = file_->Open();
	} else if (type_ == TYPE_ARCHIVED) {
		res = entry_ != NULL && file_->Open();
		if (res && !file_->Seek(entry_->GetOffset())) {
			file_->Close();
			res = false;
		}
	} else if (type_ == TYPE_ARCHIVED_COMPRESSED) {
		buffer_ = FileManager::GetBase()->_GetByteBuffer(entry_);
		res = buffer_ != NULL;
	}
	return res;
}
void ManagedFileReader::Close()
{
	if (file_ != NULL)
		file_->Close();
	if (buffer_ != NULL) {
		buffer_ = NULL;
		FileManager::GetBase()->_ReleaseByteBuffer(entry_);
	}
}
int ManagedFileReader::GetFileSize()
{
	int res = 0;
	if (type_ == TYPE_NORMAL)
		res = file_->GetSize();
	else if (type_ == TYPE_ARCHIVED)
		res = entry_->GetDataSize();
	else if (type_ == TYPE_ARCHIVED_COMPRESSED && buffer_ != NULL)
		res = buffer_->GetSize();
	return res;
}
DWORD ManagedFileReader::Read(LPVOID buf, DWORD size)
{
	if (!buf || !size || offset_ < 0)
		return 0;
	DWORD res = 0;
	auto clamp_read = [&](int total) -> DWORD {
		if (offset_ >= total)
			return 0;
		return static_cast<DWORD>(min<std::uint64_t>(size, static_cast<std::uint64_t>(total - offset_)));
	};
	if (type_ == TYPE_NORMAL) {
		res = file_->Read(buf, size);
	} else if (type_ == TYPE_ARCHIVED && entry_ != NULL) {
		if (DWORD toRead = clamp_read(entry_->GetDataSize()))
			res = file_->Read(buf, toRead);
	} else if (type_ == TYPE_ARCHIVED_COMPRESSED && buffer_ != NULL) {
		if (DWORD toRead = clamp_read(buffer_->GetSize())) {
			memcpy(buf, buffer_->GetPointer(offset_), toRead);
			res = toRead;
		}
	}
	std::uint64_t next = static_cast<std::uint64_t>(offset_) + res;
	offset_ = next > static_cast<std::uint64_t>(INT_MAX) ? INT_MAX : static_cast<int>(next);
	return res;
}
BOOL ManagedFileReader::SetFilePointerBegin()
{
	BOOL res = FALSE;
	if (type_ == TYPE_NORMAL) {
		res = file_->SetFilePointerBegin();
	} else if (type_ == TYPE_ARCHIVED) {
		if (entry_ != NULL) res = file_->Seek(entry_->GetOffset());
	} else if (type_ == TYPE_ARCHIVED_COMPRESSED) {
		if (buffer_ != NULL) res = TRUE;
	}
	if (res == TRUE) offset_ = 0;
	return res;
}
BOOL ManagedFileReader::SetFilePointerEnd()
{
	BOOL res = FALSE;
	if (type_ == TYPE_NORMAL) {
		res = file_->SetFilePointerEnd();
		if (res == TRUE) offset_ = file_->GetSize();
	} else if (type_ == TYPE_ARCHIVED) {
		if (entry_ != NULL) {
			std::int64_t target = static_cast<std::int64_t>(entry_->GetOffset()) + entry_->GetDataSize();
			if (target >= 0 && target <= LONG_MAX) {
				res = file_->Seek(static_cast<LONG>(target));
				if (res == TRUE) offset_ = entry_->GetDataSize();
			}
		}
	} else if (type_ == TYPE_ARCHIVED_COMPRESSED) {
		if (buffer_ != NULL) {
			offset_ = buffer_->GetSize();
			res = TRUE;
		}
	}
	return res;
}
BOOL ManagedFileReader::Seek(LONG offset)
{
	if (offset < 0) return FALSE;
	BOOL res = FALSE;
	if (type_ == TYPE_NORMAL) {
		if (file_->GetHandle() != NULL && offset <= file_->GetSize()) res = file_->Seek(offset);
	} else if (type_ == TYPE_ARCHIVED) {
		if (entry_ != NULL && offset <= entry_->GetDataSize()) {
			std::int64_t target = static_cast<std::int64_t>(entry_->GetOffset()) + offset;
			if (target <= LONG_MAX) res = file_->Seek(static_cast<LONG>(target));
		}
	} else if (type_ == TYPE_ARCHIVED_COMPRESSED) {
		if (buffer_ != NULL && offset <= buffer_->GetSize()) res = TRUE;
	}
	if (res == TRUE) offset_ = offset;
	return res;
}
LONG ManagedFileReader::GetFilePointer()
{
	LONG res = 0;
	if (type_ == TYPE_NORMAL) {
		res = file_->GetFilePointer();
	} else if (type_ == TYPE_ARCHIVED) {
		res = (entry_ != NULL && file_->GetHandle() != NULL) ? (file_->GetFilePointer() - entry_->GetOffset()) : -1;
	} else if (type_ == TYPE_ARCHIVED_COMPRESSED) {
		if (buffer_ != NULL) {
			res = offset_;
		}
	}
	return res;
}
bool ManagedFileReader::IsArchived()
{
	return type_ != TYPE_NORMAL;
}
bool ManagedFileReader::IsCompressed()
{
	return type_ == TYPE_ARCHIVED_COMPRESSED;
}

/**********************************************************
//RecordEntry
**********************************************************/
RecordEntry::RecordEntry()
{
	type_ = TYPE_UNKNOWN;
}
RecordEntry::~RecordEntry()
{
}
int RecordEntry::_GetEntryRecordSize()
{
	int res = 0;
	res += sizeof(char);
	res += sizeof(int);
	res += key_.size();
	res += sizeof(int);
	res += buffer_.GetSize();
	return res;
}
void RecordEntry::_WriteEntryRecord(Writer& writer)
{
	writer.WriteCharacter(type_);
	writer.WriteInteger(static_cast<int>(key_.size()));
	if (!key_.empty()) writer.Write(key_.data(), static_cast<DWORD>(key_.size()));

	writer.WriteInteger(buffer_.GetSize());
	if (buffer_.GetSize() > 0) writer.Write(buffer_.GetPointer(), static_cast<DWORD>(buffer_.GetSize()));
}
bool RecordEntry::_ReadEntryRecord(Reader& reader)
{
	int keySize = 0;
	if (!read_exact(reader, &type_, sizeof(type_)) || !read_exact(reader, &keySize, sizeof(keySize)))
		return false;
	std::size_t rem = reader_remaining(reader);
	if (keySize < 0 || static_cast<std::size_t>(keySize) > rem || keySize > (64 << 20))
		return false;
	key_.resize(static_cast<std::size_t>(keySize));
	if (!read_exact(reader, key_.data(), static_cast<DWORD>(keySize)))
		return false;

	int valSize = 0;
	if (!read_exact(reader, &valSize, sizeof(valSize)))
		return false;
	rem = reader_remaining(reader);
	if (valSize < 0 || static_cast<std::size_t>(valSize) > rem || valSize > (256 << 20))
		return false;
	if (type_ == TYPE_STRING_W && (valSize % static_cast<int>(sizeof(wchar_t))) != 0)
		return false;
	buffer_.Clear();
	buffer_.SetSize(valSize);
	if (!read_exact(reader, buffer_.GetPointer(), static_cast<DWORD>(valSize)))
		return false;
    return true;
}

/**********************************************************
//RecordBuffer
**********************************************************/
RecordBuffer::RecordBuffer()
{
}
RecordBuffer::~RecordBuffer()
{
	this->Clear();
}
void RecordBuffer::Clear()
{
	mapEntry_.clear();
}
ref_count_ptr<RecordEntry> RecordBuffer::GetEntry(std::string key)
{
	return IsExists(key) ? mapEntry_[key] : NULL;
}
bool RecordBuffer::IsExists(std::string key)
{
	return mapEntry_.find(key) != mapEntry_.end();
}
std::vector<std::string> RecordBuffer::GetKeyList()
{
	std::vector<std::string> res;
	std::map<std::string, ref_count_ptr<RecordEntry>>::iterator itr;
	for (itr = mapEntry_.begin(); itr != mapEntry_.end(); itr++) {
		std::string key = itr->first;
		res.push_back(key);
	}
	return res;
}

void RecordBuffer::Write(Writer& writer)
{
	int countEntry = mapEntry_.size();
	writer.WriteInteger(countEntry);

	std::map<std::string, ref_count_ptr<RecordEntry>>::iterator itr;
	for (itr = mapEntry_.begin(); itr != mapEntry_.end(); itr++) {
		ref_count_ptr<RecordEntry> entry = itr->second;
		entry->_WriteEntryRecord(writer);
	}
}
bool RecordBuffer::Read(Reader& reader)
{
	this->Clear();
	int countEntry = 0;
	if (!read_exact(reader, &countEntry, sizeof(countEntry)))
		return false;
	std::size_t const rem = reader_remaining(reader);
	if (countEntry < 0 || static_cast<std::size_t>(countEntry) > rem / 9)
		return false;
	for (int iEntry = 0; iEntry < countEntry; iEntry++) {
		ref_count_ptr<RecordEntry> entry = new RecordEntry();
		if (!entry->_ReadEntryRecord(reader)) { Clear(); return false; }

		std::string key = entry->GetKey();
		if (mapEntry_.contains(key))
			{ Clear(); return false; }
		mapEntry_[key] = entry;
	}
    return true;
}
bool RecordBuffer::WriteToFile(std::wstring path, std::string header, bool durable)
{
	ByteBuffer bytes;
	if (!header.empty())
		bytes.Write(header.data(), static_cast<DWORD>(header.size()));
	Write(bytes);
	return engine::vfs::write_file_atomic(
		path, std::as_bytes(std::span(bytes.GetPointer(), static_cast<std::size_t>(bytes.GetSize()))), durable
	);
}
bool RecordBuffer::ReadFromFile(std::wstring path, std::string header)
{
	this->Clear();
	auto raw = engine::vfs::read_file_bytes(path, header.size() + sizeof(int));
	if (!raw)
		return false;
	ByteBuffer buf;
	buf.SetSize(static_cast<int>(raw->size()));
	if (!raw->empty())
		memcpy(buf.GetPointer(0), raw->data(), raw->size());
	std::string fHead(header.size(), '\0');
	if (buf.Read(fHead.data(), static_cast<DWORD>(fHead.size())) != fHead.size() || fHead != header)
		return false;
	if (!Read(buf) || buf.GetOffset() != buf.GetSize()) { Clear(); return false; }
	return true;
}
int RecordBuffer::GetEntryType(std::string key)
{
	return IsExists(key) ? mapEntry_[key]->GetType() : RecordEntry::TYPE_NOENTRY;
}
int RecordBuffer::GetEntrySize(std::string key)
{
	return IsExists(key) ? mapEntry_[key]->GetBufferRef().GetSize() : 0;
}
bool RecordBuffer::GetRecord(std::string key, LPVOID buf, DWORD size)
{
	if (!IsExists(key))
		return false;
	if (!size)
		return true;
	if (!buf)
		return false;
	ByteBuffer& buffer = mapEntry_[key]->GetBufferRef();
	buffer.Seek(0);
	return buffer.Read(buf, size) == size;
}
bool RecordBuffer::GetRecordAsBoolean(std::string key)
{
	bool res = 0;
	GetRecord(key, res);
	return res;
}
int RecordBuffer::GetRecordAsInteger(std::string key)
{
	int res = 0;
	GetRecord(key, res);
	return res;
}
float RecordBuffer::GetRecordAsFloat(std::string key)
{
	float res = 0;
	GetRecord(key, res);
	return res;
}
double RecordBuffer::GetRecordAsDouble(std::string key)
{
	double res = 0;
	GetRecord(key, res);
	return res;
}
std::string RecordBuffer::GetRecordAsStringA(std::string key)
{
	if (!IsExists(key))
		return "";
	std::string res;
	ref_count_ptr<RecordEntry> entry = mapEntry_[key];
	int type = entry->GetType();
	ByteBuffer& buffer = entry->GetBufferRef();
	buffer.Seek(0);
	if (type == RecordEntry::TYPE_STRING_A) {
		res.resize(static_cast<std::size_t>(buffer.GetSize()));
		buffer.Read(res.data(), static_cast<DWORD>(res.size()));
	} else if (type == RecordEntry::TYPE_STRING_W) {
		std::wstring wstr(static_cast<std::size_t>(buffer.GetSize()) / sizeof(wchar_t), L'\0');
		buffer.Read(wstr.data(), static_cast<DWORD>(wstr.size() * sizeof(wchar_t)));
		res = StringUtility::ConvertWideToMulti(wstr);
	}
	return res;
}
std::wstring RecordBuffer::GetRecordAsStringW(std::string key)
{
	if (!IsExists(key))
		return {};
	std::wstring res;
	ref_count_ptr<RecordEntry> entry = mapEntry_[key];
	int type = entry->GetType();
	ByteBuffer& buffer = entry->GetBufferRef();
	buffer.Seek(0);
	if (type == RecordEntry::TYPE_STRING_A) {
		std::string str(static_cast<std::size_t>(buffer.GetSize()), '\0');
		buffer.Read(str.data(), static_cast<DWORD>(str.size()));
		res = StringUtility::ConvertMultiToWide(str);
	} else if (type == RecordEntry::TYPE_STRING_W) {
		res.resize(static_cast<std::size_t>(buffer.GetSize()) / sizeof(wchar_t));
		buffer.Read(res.data(), static_cast<DWORD>(res.size() * sizeof(wchar_t)));
	}
	return res;
}
bool RecordBuffer::GetRecordAsRecordBuffer(std::string key, RecordBuffer& record)
{
	if (!IsExists(key))
		return false;
	ByteBuffer& buffer = mapEntry_[key]->GetBufferRef();
	buffer.Seek(0);
	if (!record.Read(buffer) || buffer.GetOffset() != buffer.GetSize()) { record.Clear(); return false; }
	return true;
}
void RecordBuffer::SetRecord(int type, std::string key, LPVOID buf, DWORD size)
{
	if (!buf && size) return;
	ref_count_ptr<RecordEntry> entry = new RecordEntry();
	entry->SetType((char)type);
	entry->SetKey(key);
	ByteBuffer& buffer = entry->GetBufferRef();
	buffer.SetSize(static_cast<int>(size));
	buffer.Write(buf, size);
	mapEntry_[key] = entry;
}
void RecordBuffer::SetRecordAsRecordBuffer(std::string key, RecordBuffer& record)
{
	ref_count_ptr<RecordEntry> entry = new RecordEntry();
	entry->SetType((char)RecordEntry::TYPE_RECORD);
	entry->SetKey(key);
	ByteBuffer& buffer = entry->GetBufferRef();
	record.Write(buffer);
	mapEntry_[key] = entry;
}

void RecordBuffer::Read(RecordBuffer& record)
{
}
void RecordBuffer::Write(RecordBuffer& record)
{
}

/**********************************************************
//PropertyFile
**********************************************************/
PropertyFile::PropertyFile()
{
}
PropertyFile::~PropertyFile()
{
}
bool PropertyFile::Load(std::wstring path)
{
	mapEntry_.clear();

	std::vector<char> text;
	FileManager* fileManager = FileManager::GetBase();
	if (fileManager != NULL) {
		ref_count_ptr<FileReader> reader = fileManager->GetFileReader(path);

		if (reader == NULL || !reader->Open()) {
			Logger::WriteWarn(ErrorUtility::GetFileNotFoundErrorMessage(path));
			return false;
		}

		int size = reader->GetFileSize();
		if (size < 0) return false;
		text.resize(size);
		if (size && reader->Read(text.data(), size) != DWORD(size)) return false;
	} else {
		File file(path);
		if (!file.Open())
			return false;

		int size = file.GetSize();
		if (size < 0) return false;
		text.resize(size);
		if (size && file.Read(text.data(), size) != DWORD(size)) return false;
	}

	bool res = false;
	int line = 1;
	gstd::Scanner scanner(text);
	while (scanner.HasNext()) {
		line = scanner.GetCurrentLine();
		gstd::Token& tok = scanner.Next();
		if (tok.GetType() != Token::TK_ID)
			continue;
		std::wstring key = tok.GetElement();
		while (true) {
			tok = scanner.Next();
			if (scanner.HasError() || tok.GetType() == Token::TK_EQUAL)
				break;
			key += tok.GetElement();
		}

		std::wstring value;
		int posS = scanner.GetCurrentPointer();
		int posE = posS;
		while (true) {
			bool bEndLine = false;
			if (!scanner.HasNext()) {
				bEndLine = true;
			} else {
				tok = scanner.Next();
				bEndLine = tok.GetType() == Token::TK_NEWLINE;
			}

			if (bEndLine) {
				posE = scanner.GetCurrentPointer();
				value = scanner.GetString(posS, posE);
				value = StringUtility::Trim(value);
				break;
			}
		}
		mapEntry_[key] = value;
	}

	res = !scanner.HasError();
	if (!res) {
	    mapEntry_.clear();
	    Logger::WriteError(ErrorUtility::GetParseErrorMessage(path, line, scanner.GetErrorMessage()));
	}
	return res;
}
bool PropertyFile::HasProperty(std::wstring key)
{
	return mapEntry_.find(key) != mapEntry_.end();
}
std::wstring PropertyFile::GetString(std::wstring key, std::wstring def)
{
	if (!HasProperty(key))
		return def;
	return mapEntry_[key];
}
int PropertyFile::GetInteger(std::wstring key, int def)
{
	if (!HasProperty(key))
		return def;
	std::wstring strValue = mapEntry_[key];
	return StringUtility::ToInteger(strValue);
}
double PropertyFile::GetReal(std::wstring key, double def)
{
	if (!HasProperty(key))
		return def;
	std::wstring strValue = mapEntry_[key];
	return StringUtility::ToDouble(strValue);
}

/**********************************************************
//Compressor
**********************************************************/
Compressor::Compressor()
{
}
Compressor::~Compressor()
{
}
bool Compressor::Compress(ByteBuffer& bufIn, ByteBuffer& bufOut)
{
	//TODO 要独自の圧縮を実装
	//公開ソースでは、受け渡されたデータをそのまま返す
	bool res = true;

	int inputSize = bufIn.GetSize();
	bufOut.SetSize(inputSize);
	memcpy(bufOut.GetPointer(0), bufIn.GetPointer(0), inputSize);

	return res;
}

/**********************************************************
//DeCompressor
**********************************************************/
DeCompressor::DeCompressor()
{
}
DeCompressor::~DeCompressor()
{
}

bool DeCompressor::DeCompress(ByteBuffer& bufIn, ByteBuffer& bufOut)
{
	//TODO 要独自の圧縮を実装
	//公開ソースでは、受け渡されたデータをそのまま返す
	//why mkm why
	bool res = true;
	//zlib stuff
	/*
	if (!Compressed)
		return 0;*/

	return res;
}

bool DeCompressor::DeCompressHeader(ByteBuffer& bufIn, ByteBuffer& bufOut)
{
	//TODO 要独自の圧縮を実装
	//公開ソースでは、受け渡されたデータをそのまま返す
	//why mkm why
	bool res = true;
	int inputSize = bufIn.GetSize();
	bufOut.SetSize(inputSize);
	memcpy(bufOut.GetPointer(0), bufIn.GetPointer(0), inputSize);
	return res;
}

/**********************************************************
//SystemValueManager
**********************************************************/
const std::string SystemValueManager::RECORD_SYSTEM = "__RECORD_SYSTEM__";
const std::string SystemValueManager::RECORD_SYSTEM_GLOBAL = "__RECORD_SYSTEM_GLOBAL__";
SystemValueManager* SystemValueManager::thisBase_ = NULL;
SystemValueManager::SystemValueManager()
{
}
SystemValueManager::~SystemValueManager()
{
}
bool SystemValueManager::Initialize()
{
	if (thisBase_ != NULL)
		return false;

	mapRecord_[RECORD_SYSTEM] = new RecordBuffer();
	mapRecord_[RECORD_SYSTEM_GLOBAL] = new RecordBuffer();

	thisBase_ = this;
	return true;
}
void SystemValueManager::ClearRecordBuffer(std::string key)
{
	if (!IsExists(key))
		return;
	mapRecord_[key]->Clear();
}
bool SystemValueManager::IsExists(std::string key)
{
	return mapRecord_.find(key) != mapRecord_.end();
}
bool SystemValueManager::IsExists(std::string keyRecord, std::string keyValue)
{
	if (!IsExists(keyRecord))
		return false;
	gstd::ref_count_ptr<RecordBuffer> record = GetRecordBuffer(keyRecord);
	return record->IsExists(keyValue);
}
gstd::ref_count_ptr<RecordBuffer> SystemValueManager::GetRecordBuffer(std::string key)
{
	return IsExists(key) ? mapRecord_[key] : NULL;
}
