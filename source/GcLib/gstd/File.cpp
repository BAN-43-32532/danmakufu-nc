#include "File.hpp"
#include "GstdUtility.hpp"
#include "Logger.hpp"
#include <cassert>
#include <expected>
#include <mutex>
#include <zlib.h>
#include "EngineServices.hpp"

using namespace gstd;

/**********************************************************
//ByteBuffer
**********************************************************/
ByteBuffer::ByteBuffer()
{
	data_ = NULL;
	Clear();
}
ByteBuffer::ByteBuffer(ByteBuffer& buffer)
{
	data_ = NULL;
	Clear();
	Copy(buffer);
}
ByteBuffer::~ByteBuffer()
{
	Clear();
	if (data_ != NULL)
		delete[] data_;
}
int ByteBuffer::_GetReservedSize()
{
	return reserve_;
}
void ByteBuffer::_Resize(int size)
{
	char* oldData = data_;
	int oldSize = size_;

	data_ = new char[size];
	ZeroMemory(data_, size);

	//元のデータをコピー
	int sizeCopy = min(size, oldSize);
	if (oldData != NULL) {
		memcpy(data_, oldData, sizeCopy);
		//古いデータを削除
		delete[] oldData;
	}
	reserve_ = size;
	size_ = size;
}
void ByteBuffer::Copy(ByteBuffer& src)
{
	if (data_ != NULL && src.reserve_ != reserve_) {
		delete[] data_;
		data_ = new char[src.reserve_];
		ZeroMemory(data_, src.reserve_);
	}

	offset_ = src.offset_;
	reserve_ = src.reserve_;
	size_ = src.size_;

	memcpy(data_, src.data_, reserve_);
}
void ByteBuffer::Clear()
{
	if (data_ != NULL)
		delete[] data_;

	data_ = new char[0];
	offset_ = 0;
	reserve_ = 0;
	size_ = 0;
}
void ByteBuffer::Seek(int pos)
{
	offset_ = pos;
	if (offset_ < 0)
		offset_ = 0;
	else if (offset_ > size_)
		offset_ = size_;
}
void ByteBuffer::SetSize(int size)
{
	_Resize(size);
}
DWORD ByteBuffer::Write(LPVOID buf, DWORD size)
{
	if (!size) return 0;
	if (offset_ + size > reserve_) {
		int sizeNew = (offset_ + size) * 2;
		_Resize(sizeNew);
		size_ = 0; //あとで再計算
	}

	memcpy(&data_[offset_], buf, size);
	offset_ += size;
	size_ = max(size_, offset_);
	return size;
}
DWORD ByteBuffer::Read(LPVOID buf, DWORD size)
{
	if (!size) return 0;
	memcpy(buf, &data_[offset_], size);
	offset_ += size;
	return size;
}
char* ByteBuffer::GetPointer(int offset)
{
	if (offset > size_) {
		throw gstd::wexception(L"ByteBuffer:インデックスエラー");
	}
	return &data_[offset];
}
int ByteBuffer::Decompress()
{
	int size = size_ * 1000;
	char* dest = new char[size];

	z_stream infstream;
	infstream.zalloc = Z_NULL;
	infstream.zfree = Z_NULL;
	infstream.opaque = Z_NULL;
	infstream.avail_in = (uInt)size_;
	infstream.next_in = (Bytef*)data_;
	infstream.avail_out = (uInt)size;
	infstream.next_out = (Bytef*)dest;

	inflateInit(&infstream);
	inflate(&infstream, Z_NO_FLUSH);
	inflateEnd(&infstream);
	delete[] data_;
	data_ = dest;
	return infstream.total_out;
}
int ByteBuffer::Decompress(int size)
{
	char* dest = new char[size];

	z_stream infstream;
	infstream.zalloc = Z_NULL;
	infstream.zfree = Z_NULL;
	infstream.opaque = Z_NULL;
	infstream.avail_in = (uInt)size_;
	infstream.next_in = (Bytef*)data_;
	infstream.avail_out = (uInt)size;
	infstream.next_out = (Bytef*)dest;

	inflateInit(&infstream);
	inflate(&infstream, Z_NO_FLUSH);
	inflateEnd(&infstream);
	delete[] data_;
	data_ = dest;
	size_ = size;
	reserve_ = size;
	return infstream.total_out;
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
	if (File::IsExists(dir))
		return true;

	std::vector<std::wstring> str = StringUtility::Split(dir, L"\\/");
	std::wstring tPath;
	for (int iDir = 0; iDir < str.size(); iDir++) {
		tPath += str[iDir] + L"\\";
		WIN32_FIND_DATA fData;
		HANDLE hFile = ::FindFirstFile(tPath.c_str(), &fData);
		if (hFile == INVALID_HANDLE_VALUE) {
			SECURITY_ATTRIBUTES attr;
			attr.nLength = sizeof(SECURITY_ATTRIBUTES);
			attr.lpSecurityDescriptor = NULL;
			attr.bInheritHandle = FALSE;
			::CreateDirectory(tPath.c_str(), &attr);
		} else {
			::FindClose(hFile);
		}
	}
	return true;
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
	if (hFile_ != NULL)
		return ::GetFileSize(hFile_, NULL);

	int res = 0;
	WIN32_FIND_DATA fData;
	HANDLE hFile = ::FindFirstFile(path_.c_str(), &fData);
	res = hFile != INVALID_HANDLE_VALUE ? ::GetFileSize(hFile, NULL) : 0;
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
	DWORD res = 0;
	::ReadFile(hFile_, buf, size, &res, NULL);
	return res;
}
DWORD File::Write(LPVOID buf, DWORD size)
{
	DWORD res = 0;
	::WriteFile(hFile_, buf, size, &res, NULL);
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
	dir_.resize(buf.ReadInteger());
	buf.Read(&dir_[0], StringUtility::GetByteSize(dir_));
	name_.resize(buf.ReadInteger());
	buf.Read(&name_[0], StringUtility::GetByteSize(name_));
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
		throw gstd::wexception(StringUtility::Format(L"ファイル作成失敗[%s]", path.c_str()).c_str());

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
			throw gstd::wexception(StringUtility::Format(L"ファイルオープン失敗[%s]", path.c_str()).c_str());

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
 engine::content::Catalog privateCatalog;
 engine::content::Catalog* catalog{&privateCatalog};
 engine::vfs::FileSystem* files{&standalone};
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

bool FileManager::AddArchiveFile(std::wstring path)
{
 std::wstring conflict;
 bool mounted{};
 loading_->catalog->change([&]{mounted=loading_->files->mount(path, &conflict).has_value();});
 if(mounted)return true;
 if (conflict.empty()) return false;
 auto log = StringUtility::Format(L"archive file entry already exists[%s]", conflict.c_str());
 Logger::WriteTop(log);
 throw wexception(log.c_str());
}
bool FileManager::RemoveArchiveFile(std::wstring path)
{
 loading_->catalog->change([&]{loading_->files->unmount(path);});
 return true;
}
void FileManager::ClearArchives()
{
 loading_->catalog->change([&]{loading_->files->clear();});
}
engine::result<engine::ByteSource> EngineServices::OpenSource(FileManager& manager, std::wstring const& path)
{
 auto& loading = *manager.loading_;
 return loading.files->open(PathProperty::GetUnique(path), loading.module);
}
ref_count_ptr<FileReader> FileManager::GetFileReader(std::wstring path)
{
 std::uint64_t ticket{};
 auto const source = loading_->catalog->resolve(*loading_->files,PathProperty::GetUnique(path), loading_->module,ticket);
 if (!source) return NULL;
 ref_count_ptr<ArchiveFileEntry> entry;
 if (!source->name.empty()) {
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
	try {
		Lock lock(lock_);
		std::wstring key = entry->GetDirectory() + entry->GetName();
		if (mapByteBuffer_.find(key) != mapByteBuffer_.end()) {
			res = mapByteBuffer_[key];
		} else {
			res = ArchiveFile::CreateEntryBuffer(entry);
			if (res != NULL)
				mapByteBuffer_[key] = res;
		}
	} catch (...) {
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
void FileManager::AddLoadThreadEvent(ref_count_ptr<LoadThreadEvent> event)
{
	auto& state = *loading_;
	std::lock_guard lock(state.gate);
	if (state.closed && (!state.jobs || !state.jobs->is_loading_thread())) return;
	auto it = state.listeners.find(event->GetListener());
	if (it == state.listeners.end()) return;
	if (!state.jobs) {
		// Standalone tools that only read files never launch a pool.
		auto jobs = std::make_unique<engine::jobs::JobSystem>();
		if (!jobs->start({1})) throw wexception(L"Cannot start file loader");
		state.fallback = std::move(jobs);
		state.jobs = state.fallback.get();
	}
	if (!state.jobs->post_loading([registration = it->second, event] {
		std::lock_guard guard(registration->callback);
		if (registration->listener) registration->listener->CallFromLoadThread(event);
	})) throw wexception(L"File loader unavailable");
}

void FileManager::AddLoadThreadListener(LoadThreadListener* listener)
{
	auto& state = *loading_;
	std::lock_guard lock(state.gate);
	if (state.closed || !listener || state.listeners.contains(listener)) return;
	auto registration = std::make_shared<Loading::Registration>();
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
		res = file_->Open();
		if (res) {
			file_->Seek(entry_->GetOffset());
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
	DWORD res = 0;
	if (type_ == TYPE_NORMAL) {
		res = file_->Read(buf, size);
	} else if (type_ == TYPE_ARCHIVED) {
		int read = size;
		if (entry_->GetDataSize() < offset_ + size) {
			read = entry_->GetDataSize() - offset_;
		}
		res = file_->Read(buf, read);
	} else if (type_ == TYPE_ARCHIVED_COMPRESSED) {
		int read = size;
		if (buffer_->GetSize() < offset_ + size) {
			read = buffer_->GetSize() - offset_;
		}
		memcpy(buf, &buffer_->GetPointer()[offset_], read);
		res = read;
	}
	offset_ += res;
	return res;
}
BOOL ManagedFileReader::SetFilePointerBegin()
{
	BOOL res = FALSE;
	offset_ = 0;
	if (type_ == TYPE_NORMAL) {
		res = file_->SetFilePointerBegin();
	} else if (type_ == TYPE_ARCHIVED) {
		res = file_->Seek(entry_->GetOffset());
	} else if (type_ == TYPE_ARCHIVED_COMPRESSED) {
	}
	return res;
}
BOOL ManagedFileReader::SetFilePointerEnd()
{
	BOOL res = FALSE;
	if (type_ == TYPE_NORMAL) {
		res = file_->SetFilePointerEnd();
		offset_ = file_->GetSize();
	} else if (type_ == TYPE_ARCHIVED) {
		res = file_->Seek(entry_->GetOffset() + entry_->GetDataSize());
		offset_ = entry_->GetDataSize();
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
	BOOL res = FALSE;
	if (type_ == TYPE_NORMAL) {
		res = file_->Seek(offset);
	} else if (type_ == TYPE_ARCHIVED) {
		res = file_->Seek(entry_->GetOffset() + offset);
	} else if (type_ == TYPE_ARCHIVED_COMPRESSED) {
		if (buffer_ != NULL) {
			res = TRUE;
		}
	}
	if (res == TRUE)
		offset_ = offset;
	return res;
}
LONG ManagedFileReader::GetFilePointer()
{
	LONG res = 0;
	if (type_ == TYPE_NORMAL) {
		res = file_->GetFilePointer();
	} else if (type_ == TYPE_ARCHIVED) {
		res = file_->GetFilePointer() - entry_->GetOffset();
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
	writer.WriteInteger(key_.size());
	writer.Write(&key_[0], key_.size());

	writer.WriteInteger(buffer_.GetSize());
	writer.Write(buffer_.GetPointer(), buffer_.GetSize());
}
void RecordEntry::_ReadEntryRecord(Reader& reader)
{
	type_ = reader.ReadCharacter();
	key_.resize(reader.ReadInteger());
	reader.Read(&key_[0], key_.size());

	buffer_.Clear();
	buffer_.SetSize(reader.ReadInteger());
	reader.Read(buffer_.GetPointer(), buffer_.GetSize());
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
void RecordBuffer::Read(Reader& reader)
{
	this->Clear();
	int countEntry = reader.ReadInteger();
	for (int iEntry = 0; iEntry < countEntry; iEntry++) {
		ref_count_ptr<RecordEntry> entry = new RecordEntry();
		entry->_ReadEntryRecord(reader);

		std::string key = entry->GetKey();
		mapEntry_[key] = entry;
	}
}
bool RecordBuffer::WriteToFile(std::wstring path, std::string header)
{
	File file(path);
	if (!file.Create())
		return false;

	file.Write((char*)&header[0], header.size());
	Write(file);
	file.Close();

	return true;
}
bool RecordBuffer::ReadFromFile(std::wstring path, std::string header)
{
	File file(path);
	if (!file.Open())
		return false;

	std::string fHead;
	fHead.resize(header.size());
	file.Read(&fHead[0], fHead.size());
	if (fHead != header)
		return false;

	Read(file);
	file.Close();

	return true;
}
int RecordBuffer::GetEntryType(std::string key)
{
	if (!IsExists(key))
		return RecordEntry::TYPE_NOENTRY;
	return mapEntry_[key]->GetType();
}
int RecordBuffer::GetEntrySize(std::string key)
{
	if (!IsExists(key))
		return 0;
	ByteBuffer& buffer = mapEntry_[key]->GetBufferRef();
	return buffer.GetSize();
}
bool RecordBuffer::GetRecord(std::string key, LPVOID buf, DWORD size)
{
	if (!IsExists(key))
		return false;
	ByteBuffer& buffer = mapEntry_[key]->GetBufferRef();
	buffer.Seek(0);
	buffer.Read(buf, size);
	return true;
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
		res.resize(buffer.GetSize());
		buffer.Read(&res[0], buffer.GetSize());
	} else if (type == RecordEntry::TYPE_STRING_W) {
		std::wstring wstr;
		wstr.resize(buffer.GetSize() / sizeof(wchar_t));
		buffer.Read(&wstr[0], buffer.GetSize());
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
		std::string str;
		str.resize(buffer.GetSize());
		buffer.Read(&str[0], buffer.GetSize());

		res = StringUtility::ConvertMultiToWide(str);
	} else if (type == RecordEntry::TYPE_STRING_W) {
		res.resize(buffer.GetSize() / sizeof(wchar_t));
		buffer.Read(&res[0], buffer.GetSize());
	}
	return res;
}
bool RecordBuffer::GetRecordAsRecordBuffer(std::string key, RecordBuffer& record)
{
	if (!IsExists(key))
		return false;
	ByteBuffer& buffer = mapEntry_[key]->GetBufferRef();
	buffer.Seek(0);
	record.Read(buffer);
	return true;
}
void RecordBuffer::SetRecord(int type, std::string key, LPVOID buf, DWORD size)
{
	ref_count_ptr<RecordEntry> entry = new RecordEntry();
	entry->SetType((char)type);
	entry->SetKey(key);
	ByteBuffer& buffer = entry->GetBufferRef();
	buffer.SetSize(size);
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
			Logger::WriteTop(ErrorUtility::GetFileNotFoundErrorMessage(path));
			return false;
		}

		int size = reader->GetFileSize();
		text.resize(size);
		reader->Read(&text[0], size);
	} else {
		File file(path);
		if (!file.Open())
			return false;

		int size = file.GetSize();
		text.resize(size);
		file.Read(&text[0], size);
	}

	bool res = false;
	int line = 1;
	try {
		gstd::Scanner scanner(text);
		while (scanner.HasNext()) {
			line = scanner.GetCurrentLine();
			gstd::Token& tok = scanner.Next();
			if (tok.GetType() != Token::TK_ID)
				continue;
			std::wstring key = tok.GetElement();
			while (true) {
				tok = scanner.Next();
				if (tok.GetType() == Token::TK_EQUAL)
					break;
				key += tok.GetElement();
			}

			std::wstring value;
			try {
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
			} catch (...) {
			}

			mapEntry_[key] = value;
		}

		res = true;
	} catch (gstd::wexception& e) {
		mapEntry_.clear();
		Logger::WriteTop(
			ErrorUtility::GetParseErrorMessage(path, line, e.what()));
		res = false;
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
