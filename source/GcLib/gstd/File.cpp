#include <cassert>
#include <climits>
#include <cstring>
#include "File.hpp"
import std;
import dnc.engine.callback;
#include "GstdUtility.hpp"
#include "Logger.hpp"
#include "EngineServices.hpp"

using namespace gstd;

namespace {
int apply_decompressed(ByteBuffer& buf, engine::result<std::vector<std::byte>> const& out)
{
	if (!out)
		return 0;
	int outSize = static_cast<int>(out->size());
	buf.Clear();
	if (outSize > 0) {
 if(!buf.SetSize(outSize)) return 0;
		memcpy(buf.GetPointer(0), out->data(), static_cast<std::size_t>(outSize));
	}
	buf.Seek(0);
	return outSize;
}
}

/**********************************************************
//ByteBuffer
**********************************************************/
DWORD ByteBuffer::Write(LPVOID buf,DWORD size){return static_cast<DWORD>(engine::record::ByteBuffer::Write(buf,size));}
DWORD ByteBuffer::Read(LPVOID buf,DWORD size){return static_cast<DWORD>(engine::record::ByteBuffer::Read(buf,size));}
int ByteBuffer::Decompress()
{
	if (GetSize() <= 0)
		return 0;
	return apply_decompressed(
		*this, engine::vfs::inflate_zlib(std::as_bytes(std::span(GetPointer(), static_cast<std::size_t>(GetSize()))))
	);
}
int ByteBuffer::Decompress(int size)
{
	if (size < 0 || GetSize() <= 0)
		return 0;
	return apply_decompressed(
		*this,
		engine::vfs::inflate_zlib(
			std::as_bytes(std::span(GetPointer(), static_cast<std::size_t>(GetSize()))),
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
FileManager::FileManager():loading_(PathProperty::GetUnique(PathProperty::GetModuleDirectory())){}
FileManager::~FileManager()
{
	EndLoadThread();
	if (thisBase_ == this) thisBase_ = nullptr;
}

auto EngineServices::dependencies(FileManager& manager) -> engine::content::Catalog& {
  return manager.loading_.catalog();
}

void FileManager::BindJobs(EngineServices& services)
{
	loading_.bind(services.jobs,services.files,services.catalog);
}

bool FileManager::Initialize()
{
	if (thisBase_ != NULL) return false;
	thisBase_ = this;
	return true;
}

void FileManager::EndLoadThread(){loading_.shutdown();}
bool FileManager::AddArchiveFile(std::wstring path, std::uint64_t* confirmed)
{
  std::wstring conflict;
  auto mounted=loading_.mount(path,conflict,confirmed);
  if (mounted) return true;
  if (conflict.empty()) {
    auto reason = L"unknown";
 switch(mounted.error()){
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
bool FileManager::RemoveArchiveFile(std::wstring path){loading_.unmount(path);return true;}
void FileManager::ClearArchives(){loading_.clear();}
engine::result<engine::ByteSource> EngineServices::OpenSource(FileManager& manager,std::wstring const& path){
 if(path.empty())return std::unexpected(engine::error::invalid_argument);
 return manager.loading_.open(PathProperty::GetUnique(path));
}
ref_count_ptr<FileReader> FileManager::GetFileReader(std::wstring path){
 if(path.empty())return NULL;
 auto reader=loading_.resolve(PathProperty::GetUnique(path));
 if(!reader)return NULL;
 ref_count_ptr<FileReader> result=new ManagedFileReader(std::move(*reader));
 result->_SetOriginalPath(path);
 return result;
}
bool FileManager::CachedInclude(std::wstring const& path,unsigned length,std::uint64_t& hash){
 engine::runtime::IncludeBatch batch;
 auto digest=loading_.cached(path,length,batch);
 if(digest)hash=*digest;
 return digest.has_value();
}
bool FileManager::AddLoadThreadEvent(ref_count_ptr<LoadThreadEvent> event){
 if(event==NULL)return false;
 auto* listener=event->GetListener();
 return loading_.post(listener,engine::Callback<void()>([listener,event]{listener->CallFromLoadThread(event);}));
}
void FileManager::AddLoadThreadListener(LoadThreadListener* listener){loading_.subscribe(listener);}
void FileManager::RemoveLoadThreadListener(LoadThreadListener* listener){loading_.unsubscribe(listener);}
bool FileManager::IsThreadLoadComplete(){return loading_.idle();}
void FileManager::WaitForThreadLoadComplete(){loading_.wait();}

ManagedFileReader::ManagedFileReader(ref_count_ptr<File> file,ref_count_ptr<ArchiveFileEntry> entry):
 reader_(entry==NULL?engine::vfs::Entry{file->GetPath(),{},{},0,static_cast<unsigned>(file->GetSize())}:
 engine::vfs::Entry{file->GetPath(),entry->GetDirectory(),entry->GetName(),static_cast<unsigned>(entry->GetOffset()),
 static_cast<unsigned>(entry->GetDataSize()),static_cast<unsigned>(entry->GetCompressedDataSize()),
 entry->GetCompressType()!=ArchiveFileEntry::CT_NON}){}
DWORD ManagedFileReader::Read(LPVOID buf,DWORD size){
 return buf?static_cast<DWORD>(reader_.read({static_cast<std::byte*>(buf),size})):0;
}


bool PropertyFile::Load(std::wstring path)
{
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
 } else return engine::utility::PropertyFile::Load(path);
 if(parse(text)) return true;
 Logger::WriteError(ErrorUtility::GetParseErrorMessage(path,line(),issue()));
 return false;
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
