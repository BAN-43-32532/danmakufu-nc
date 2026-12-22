#ifndef __GSTD_FILE__
#define __GSTD_FILE__

#include "GstdConstant.hpp"
#include "GstdUtility.hpp"
#include "Thread.hpp"

import dnc.engine.core.record;
namespace gstd {
struct EngineServices;

const std::string HEADER_ARCHIVEFILE = "ArchiveFile";
const std::string HEADER_RECORDFILE = "RecordBufferFile";

class ByteBuffer;
class FileManager;
/**********************************************************
//Writer
**********************************************************/
class Writer {
public:
	virtual ~Writer(){};
	virtual DWORD Write(LPVOID buf, DWORD size) = 0;
	template <typename T>
	DWORD Write(T& data)
	{
		return Write(&data, sizeof(T));
	}
	void WriteBoolean(bool b) { Write(b); }
	void WriteCharacter(char ch) { Write(ch); }
	void WriteShort(short num) { Write(num); }
	void WriteInteger(int num) { Write(num); }
	void WriteInteger64(_int64 num) { Write(num); }
	void WriteFloat(float num) { Write(num); }
	void WriteDouble(double num) { Write(num); }
};

/**********************************************************
//Reader
**********************************************************/
class Reader {
public:
	virtual ~Reader(){};
	virtual DWORD Read(LPVOID buf, DWORD size) = 0;
	template <typename T>
	DWORD Read(T& data)
	{
		return Read(&data, sizeof(T));
	}
	bool ReadBoolean()
	{
		bool res;
		Read(res);
		return res;
	}
	char ReadCharacter()
	{
		char res;
		Read(res);
		return res;
	}
	short ReadShort()
	{
		short res;
		Read(res);
		return res;
	}
	int ReadInteger()
	{
		int num;
		Read(num);
		return num;
	}
	_int64 ReadInteger64()
	{
		_int64 num;
		Read(num);
		return num;
	}
	float ReadFloat()
	{
		float num;
		Read(num);
		return num;
	}
	double ReadDouble()
	{
		double num;
		Read(num);
		return num;
	}

	std::string ReadString(int size)
	{
		if (size <= 0) return "";
		std::string res(static_cast<std::size_t>(size), '\0');
		DWORD got = Read(res.data(), static_cast<DWORD>(size));
		res.resize(got);
		return res;
	}
};

/**********************************************************
//FileReader
**********************************************************/
class FileReader : public Reader {
	friend FileManager;

public:
	virtual bool Open() = 0;
	virtual void Close() = 0;
	virtual int GetFileSize() = 0;
	virtual BOOL SetFilePointerBegin() = 0;
	virtual BOOL SetFilePointerEnd() = 0;
	virtual BOOL Seek(LONG offset) = 0;
	virtual LONG GetFilePointer() = 0;
	virtual bool IsArchived() { return false; }
	virtual bool IsCompressed() { return false; }

	std::wstring GetOriginalPath() { return pathOriginal_; }
	std::string ReadAllString()
	{
		SetFilePointerBegin();
		return ReadString(GetFileSize());
	}

protected:
	std::wstring pathOriginal_;
	void _SetOriginalPath(std::wstring path) { pathOriginal_ = path; }
};

/**********************************************************
//ByteBuffer
**********************************************************/
class ByteBuffer : public Writer, public Reader, public engine::record::ByteBuffer {
public:
 using Reader::ReadInteger;
 using Writer::WriteInteger;
 int Decompress();
 int Decompress(int size);
 DWORD Write(LPVOID buf,DWORD size) override;
 DWORD Read(LPVOID buf,DWORD size) override;
};

/**********************************************************
//File
//ファイルは、x:\fffff.xxx
//ディレクトリはx:\ddddd\
**********************************************************/
class File : public Writer, public Reader {
public:
	enum AccessType {
		READ,
		WRITE,
	};

public:
	File();
	File(std::wstring path);
	virtual ~File();
	bool CreateDirectory();
	void Delete();
	bool IsExists();
	static bool IsExists(std::wstring path);
	bool IsDirectory();

	int GetSize();
	std::wstring& GetPath() { return path_; }
	HANDLE GetHandle() { return hFile_; }

	virtual bool Open();
	bool Open(AccessType typeAccess);
	bool Create();
	void Close();

	virtual DWORD Write(LPVOID buf, DWORD size);
	virtual DWORD Read(LPVOID buf, DWORD size);

	BOOL SetFilePointerBegin() { return hFile_ != NULL && (::SetFilePointer(hFile_, 0, NULL, FILE_BEGIN) != INVALID_SET_FILE_POINTER); }
	BOOL SetFilePointerEnd() { return hFile_ != NULL && (::SetFilePointer(hFile_, 0, NULL, FILE_END) != INVALID_SET_FILE_POINTER); }
	BOOL Seek(LONG offset, DWORD seek = FILE_BEGIN) { return hFile_ != NULL && (::SetFilePointer(hFile_, offset, NULL, seek) != INVALID_SET_FILE_POINTER); }
	LONG GetFilePointer() { return hFile_ != NULL ? static_cast<LONG>(::SetFilePointer(hFile_, 0, NULL, FILE_CURRENT)) : -1; }

	static bool IsEqualsPath(std::wstring path1, std::wstring path2);
	static std::vector<std::wstring> GetFilePathList(std::wstring dir);
	static std::vector<std::wstring> GetDirectoryPathList(std::wstring dir);

protected:
	HANDLE hFile_;
	std::wstring path_;
};

/**********************************************************
//ArchiveFileEntry
**********************************************************/
class FileArchiver;
class ArchiveFile;

class ArchiveFileEntry {
	friend FileArchiver;
	friend FileManager;
	friend ArchiveFile;

public:
	enum CompressType {
		CT_NON,
		CT_COMPRESS,
	};

public:
	ArchiveFileEntry();
	virtual ~ArchiveFileEntry();

	void SetDirectory(std::wstring dir) { dir_ = dir; }
	std::wstring& GetDirectory() { return dir_; }
	void SetName(std::wstring name) { name_ = name; }
	std::wstring& GetName() { return name_; }
	void SetCompressType(CompressType type) { typeCompress_ = type; }
	CompressType& GetCompressType() { return typeCompress_; }

	int GetOffset() { return offset_; }
	int GetDataSize() { return sizeData_; }
	int GetCompressedDataSize() { return sizeCompressed_; }

	std::wstring& GetArchivePath() { return pathArchive_; }

private:
	std::wstring dir_;
	std::wstring name_;
	CompressType typeCompress_;
	int sizeData_;
	int sizeCompressed_;
	int offset_;
	std::wstring pathArchive_;

	int _GetEntryRecordSize();
	void _WriteEntryRecord(ByteBuffer& buf);
	void _ReadEntryRecord(ByteBuffer& buf);

	void _SetOffset(int offset) { offset_ = offset; }
	void _SetDataSize(int size) { sizeData_ = size; }
	void _SetCompressedDataSize(int size) { sizeCompressed_ = size; }
	void _SetArchivePath(std::wstring path) { pathArchive_ = path; }
};

/**********************************************************
//FileArchiver
**********************************************************/
class FileArchiver {
public:
	FileArchiver();
	virtual ~FileArchiver();

	void AddEntry(ref_count_ptr<ArchiveFileEntry> entry) { listEntry_.push_back(entry); }
	bool CreateArchiveFile(std::wstring path);

private:
	std::list<ref_count_ptr<ArchiveFileEntry>> listEntry_;
};

/**********************************************************
//ArchiveFile
**********************************************************/
class ArchiveFile {
public:
	ArchiveFile(std::wstring path);
	virtual ~ArchiveFile();
	bool Open();
	void Close();

	std::set<std::wstring> GetKeyList();
	std::multimap<std::wstring, ref_count_ptr<ArchiveFileEntry>> GetEntryMap() { return mapEntry_; }
	std::vector<ref_count_ptr<ArchiveFileEntry>> GetEntryList(std::wstring name);
	bool IsExists(std::wstring name);
	static ref_count_ptr<ByteBuffer> CreateEntryBuffer(ref_count_ptr<ArchiveFileEntry> entry);
	//ref_count_ptr<ByteBuffer> GetBuffer(std::string name);
private:
	ref_count_ptr<File> file_;
	std::multimap<std::wstring, ref_count_ptr<ArchiveFileEntry>> mapEntry_;
};

/**********************************************************
//FileManager
**********************************************************/
class ManagedFileReader;
class FileManager {
public:
	class LoadObject;
	class LoadThreadListener;
	class LoadThreadEvent;
	friend ManagedFileReader;
	friend struct EngineServices;

public:
	static FileManager* GetBase() { return thisBase_; }
	FileManager();
	virtual ~FileManager();
	virtual bool Initialize();
	void BindJobs(EngineServices& services);
	bool IsThreadLoadComplete();
	void EndLoadThread();
	[[nodiscard]] auto MountEpoch() const noexcept -> std::uint64_t { return mount_epoch_.load(std::memory_order_acquire); }
  [[nodiscard]] bool IsArchiveMounted(std::wstring_view path) const { return archive_mounted(*this, path); }
  bool AddArchiveFile(std::wstring path, std::uint64_t* confirmed = nullptr);
	bool RemoveArchiveFile(std::wstring path);
	ref_count_ptr<FileReader> GetFileReader(std::wstring path);

    struct IncludeBatch;
    bool IncludeDigest(FileReader& reader,std::wstring const& path,unsigned length,std::uint64_t& hash,std::vector<char>* normalized=nullptr,IncludeBatch* batch=nullptr);
    bool CachedInclude(std::wstring const& path,unsigned length,std::uint64_t& hash,IncludeBatch* batch=nullptr);
    bool AddLoadThreadEvent(ref_count_ptr<LoadThreadEvent> event);
	void AddLoadThreadListener(FileManager::LoadThreadListener* listener);
	void RemoveLoadThreadListener(FileManager::LoadThreadListener* listener);
	void WaitForThreadLoadComplete();

protected:
	gstd::CriticalSection lock_;
	struct Loading;
	std::unique_ptr<Loading> loading_;
  friend bool archive_mounted(FileManager const&, std::wstring_view);
  std::atomic<std::uint64_t> mount_epoch_{};
	void ClearArchives();
	std::map<std::wstring, ref_count_ptr<ByteBuffer>> mapByteBuffer_;

	ref_count_ptr<ByteBuffer> _GetByteBuffer(ref_count_ptr<ArchiveFileEntry> entry);
	void _ReleaseByteBuffer(ref_count_ptr<ArchiveFileEntry> entry);

private:
	static FileManager* thisBase_;
};

class FileManager::LoadObject {
public:
	virtual ~LoadObject(){};
};

class FileManager::LoadThreadListener {
public:
	virtual ~LoadThreadListener() {}
	virtual void CallFromLoadThread(ref_count_ptr<FileManager::LoadThreadEvent> event) = 0;
};

class FileManager::LoadThreadEvent {
protected:
	FileManager::LoadThreadListener* listener_;
	std::wstring path_;
	ref_count_ptr<FileManager::LoadObject> source_;

public:
	LoadThreadEvent(FileManager::LoadThreadListener* listener, std::wstring path, ref_count_ptr<FileManager::LoadObject> source)
	{
		listener_ = listener;
		path_ = path;
		source_ = source;
	};
	virtual ~LoadThreadEvent() {}

	FileManager::LoadThreadListener* GetListener() { return listener_; }
	std::wstring GetPath() { return path_; }
	ref_count_ptr<FileManager::LoadObject> GetSource() { return source_; }
};

/**********************************************************
//ManagedFileReader
**********************************************************/
class ManagedFileReader : public FileReader {
public:
	ManagedFileReader(ref_count_ptr<File> file, ref_count_ptr<ArchiveFileEntry> entry);
	~ManagedFileReader();

	virtual bool Open();
	virtual void Close();
	virtual int GetFileSize();
	virtual DWORD Read(LPVOID buf, DWORD size);
	virtual BOOL SetFilePointerBegin();
	virtual BOOL SetFilePointerEnd();
	virtual BOOL Seek(LONG offset);
	virtual LONG GetFilePointer();

	virtual bool IsArchived();
	virtual bool IsCompressed();

  std::uint64_t generation{};
  HANDLE BackingFile() { return file_->GetHandle(); }
  std::wstring const& BackingPath() { return file_->GetPath(); }
  int BackingOffset() { return type_ == TYPE_ARCHIVED ? entry_->GetOffset() : 0; }

private:
	enum FILETYPE {
		TYPE_NORMAL,
		TYPE_ARCHIVED,
		TYPE_ARCHIVED_COMPRESSED,
	};

	FILETYPE type_;
	ref_count_ptr<File> file_;
	ref_count_ptr<ArchiveFileEntry> entry_;
	ref_count_ptr<ByteBuffer> buffer_;
 engine::record::FileCursor cursor_;
};

/**********************************************************
//Recordable
**********************************************************/
using RecordEntry = engine::record::RecordEntry;
using RecordBuffer = engine::record::RecordBuffer;

/**********************************************************
//PropertyFile
**********************************************************/
class PropertyFile : public engine::utility::PropertyFile {
public:
 bool Load(std::wstring path);
};

/**********************************************************
//Compressor
**********************************************************/
class Compressor {
protected:
public:
	Compressor();
	virtual ~Compressor();
	bool Compress(ByteBuffer& bufIn, ByteBuffer& bufOut);
};

/**********************************************************
//DeCompressor
**********************************************************/
class DeCompressor {
public:
	DeCompressor();
	virtual ~DeCompressor();
	bool DeCompress(ByteBuffer& bufIn, ByteBuffer& bufOut);
	bool DeCompressHeader(ByteBuffer& bufIn, ByteBuffer& bufOut);

protected:
};

/**********************************************************
//SystemValueManager
**********************************************************/
class SystemValueManager {
public:
	const static std::string RECORD_SYSTEM;
	const static std::string RECORD_SYSTEM_GLOBAL;

public:
	SystemValueManager();
	virtual ~SystemValueManager();
	static SystemValueManager* GetBase() { return thisBase_; }
	virtual bool Initialize();

	virtual void ClearRecordBuffer(std::string key);
	bool IsExists(std::string key);
	bool IsExists(std::string keyRecord, std::string keyValue);
	gstd::ref_count_ptr<RecordBuffer> GetRecordBuffer(std::string key);

protected:
	std::map<std::string, gstd::ref_count_ptr<RecordBuffer>> mapRecord_;

private:
	static SystemValueManager* thisBase_;
};

} // namespace gstd

#endif
