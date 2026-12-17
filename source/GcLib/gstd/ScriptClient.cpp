#include "FrameProfile.hpp"
#include "Order.hpp"
#include "ScriptClient.hpp"
#include "File.hpp"
#include "Logger.hpp"

#include <string_view>
#include "EngineServices.hpp"
import dnh.engine.math;
import dnh.engine.unicode;
using namespace gstd;

/**********************************************************
//ScriptEngineData
**********************************************************/
ScriptEngineData::ScriptEngineData()
{
	encoding_ = Encoding::UNKNOWN;
	mapLine_ = new ScriptFileLineMap();
}
ScriptEngineData::~ScriptEngineData()
{
}
void ScriptEngineData::SetSource(std::vector<char>& source)
{
	encoding_ = Encoding::SHIFT_JIS;
	if (Encoding::IsUtf16Le(&source[0], source.size())) {
		encoding_ = Encoding::UTF16LE;
	}
	source_ = source;
}

/**********************************************************
//ScriptEngineCache
**********************************************************/
ScriptEngineCache::ScriptEngineCache()
{
}
ScriptEngineCache::~ScriptEngineCache()
{
}
void ScriptEngineCache::Clear()
{
	cache_.clear();
}
void ScriptEngineCache::AddCache(std::wstring name, ref_count_ptr<ScriptEngineData> data)
{
	cache_[name] = data;
}
ref_count_ptr<ScriptEngineData> ScriptEngineCache::GetCache(std::wstring name)
{
	if (!IsExists(name))
		return NULL;
	return cache_[name];
}
bool ScriptEngineCache::IsExists(std::wstring name)
{
	return cache_.find(name) != cache_.end();
}

/**********************************************************
//ScriptClientBase
**********************************************************/
script_type_manager ScriptClientBase::typeManagerDefault_;
function const commonFunction[] = {
	//共通関数：スクリプト引数結果
	{ "GetScriptArgument", ScriptClientBase::Func_GetScriptArgument, 1 },
	{ "GetScriptArgumentCount", ScriptClientBase::Func_GetScriptArgumentCount, 0 },
	{ "SetScriptResult", ScriptClientBase::Func_SetScriptResult, 1 },

	//共通関数：数学系
	{ "min", ScriptClientBase::Func_Min, 2, NumericBinding::min },
	{ "max", ScriptClientBase::Func_Max, 2, NumericBinding::max },
	{ "log", ScriptClientBase::Func_Log, 1, NumericBinding::log },
	{ "log10", ScriptClientBase::Func_Log10, 1, NumericBinding::log10 },
	{ "cos", ScriptClientBase::Func_Cos, 1, NumericBinding::cos },
	{ "sin", ScriptClientBase::Func_Sin, 1, NumericBinding::sin },
	{ "tan", ScriptClientBase::Func_Tan, 1, NumericBinding::tan },
	{ "acos", ScriptClientBase::Func_Acos, 1, NumericBinding::acos },
	{ "asin", ScriptClientBase::Func_Asin, 1, NumericBinding::asin },
	{ "atan", ScriptClientBase::Func_Atan, 1, NumericBinding::atan },
	{ "atan2", ScriptClientBase::Func_Atan2, 2, NumericBinding::atan2 },
	{ "rand", ScriptClientBase::Func_Rand, 2 },

	//共通関数：文字列操作
	{ "ToString", ScriptClientBase::Func_ToString, 1 },
	{ "IntToString", ScriptClientBase::Func_IntToString, 1 },
	{ "itoa", ScriptClientBase::Func_ItoA, 1 },
	{ "rtoa", ScriptClientBase::Func_RtoA, 1 },
	{ "rtos", ScriptClientBase::Func_RtoS, 2 },
	{ "vtos", ScriptClientBase::Func_VtoS, 2 },
	{ "atoi", ScriptClientBase::Func_AtoI, 1 },
	{ "ator", ScriptClientBase::Func_AtoR, 1 },
	{ "TrimString", ScriptClientBase::Func_TrimString, 1 },
	{ "SplitString", ScriptClientBase::Func_SplitString, 2 },

	//共通関数：パス関連
	{ "GetModuleDirectory", ScriptClientBase::Func_GetModuleDirectory, 0 },
	{ "GetMainScriptDirectory", ScriptClientBase::Func_GetMainScriptDirectory, 0 },
	{ "GetCurrentScriptDirectory", ScriptClientBase::Func_GetCurrentScriptDirectory, 0 },
	{ "GetFileDirectory", ScriptClientBase::Func_GetFileDirectory, 1 },
	{ "GetFilePathList", ScriptClientBase::Func_GetFilePathList, 1 },
	{ "GetDirectoryList", ScriptClientBase::Func_GetDirectoryList, 1 },

	//共通関数：時刻関連
	{ "GetCurrentDateTimeS", ScriptClientBase::Func_GetCurrentDateTimeS, 0 },

	//共通関数：デバッグ関連
	{ "WriteLog", ScriptClientBase::Func_WriteLog, 1 },
	{ "RaiseError", ScriptClientBase::Func_RaiseError, 1 },

	//共通関数：共通データ
	{ "SetDefaultCommonDataArea", ScriptClientBase::Func_SetDefaultCommonDataArea, 1 },
	{ "SetCommonData", ScriptClientBase::Func_SetCommonData, 2 },
	{ "GetCommonData", ScriptClientBase::Func_GetCommonData, 2 },
	{ "ClearCommonData", ScriptClientBase::Func_ClearCommonData, 0 },
	{ "DeleteCommonData", ScriptClientBase::Func_DeleteCommonData, 1 },
	{ "SetAreaCommonData", ScriptClientBase::Func_SetAreaCommonData, 3 },
	{ "GetAreaCommonData", ScriptClientBase::Func_GetAreaCommonData, 3 },
	{ "ClearAreaCommonData", ScriptClientBase::Func_ClearAreaCommonData, 1 },
	{ "DeleteAreaCommonData", ScriptClientBase::Func_DeleteAreaCommonData, 2 },
	{ "CreateCommonDataArea", ScriptClientBase::Func_CreateCommonDataArea, 1 },
	{ "CopyCommonDataArea", ScriptClientBase::Func_CopyCommonDataArea, 2 },
	{ "IsCommonDataAreaExists", ScriptClientBase::Func_IsCommonDataAreaExists, 1 },
	{ "GetCommonDataAreaKeyList", ScriptClientBase::Func_GetCommonDataAreaKeyList, 0 },
	{ "GetCommonDataValueKeyList", ScriptClientBase::Func_GetCommonDataValueKeyList, 1 },

	//定数
	{ "NULL", constant<0>::func, 0 },
};

ScriptClientBase::ScriptClientBase()
{
	bError_ = false;
	engine_ = new ScriptEngineData();
	machine_ = NULL;
	mainThreadID_ = -1;
	idScript_ = ID_SCRIPT_FREE;
	valueRes_ = value();

	commonDataManager_ = new ScriptCommonDataManager();
	mt_ = new MersenneTwister();
	mt_->Initialize(woo::Order::clock_seed(timeGetTime()));
	_AddFunction(commonFunction, sizeof(commonFunction) / sizeof(function));
}
ScriptClientBase::~ScriptClientBase()
{
	if (machine_ != NULL)
		delete machine_;
	machine_ = NULL;
	engine_ = NULL;
}

void ScriptClientBase::_AddFunction(char const* name, callback f, unsigned arguments)
{
	function tFunc;
	tFunc.name = name;
	tFunc.func = f;
	tFunc.arguments = arguments;
	func_.push_back(tFunc);
}
void ScriptClientBase::_AddFunction(const function* f, int count)
{
	int funcPos = func_.size();
	func_.resize(funcPos + count);
	memcpy(&func_[funcPos], f, sizeof(function) * count);
}

void ScriptClientBase::_RaiseError(int line, std::wstring message)
{
	bError_ = true;
	std::wstring errorPos = _GetErrorLineSource(line);

	gstd::ref_count_ptr<ScriptFileLineMap> mapLine = engine_->GetScriptFileLineMap();
	ScriptFileLineMap::Entry entry = mapLine->GetEntry(line);
	int lineOriginal = entry.lineEndOriginal_ - (entry.lineEnd_ - line);

	std::wstring fileName = PathProperty::GetFileName(entry.path_);

	std::wstring str = StringUtility::Format(L"%s\r\n%s \r\n%s line(行)=%d\r\n\r\n↓\r\n%s\r\n～～～",
		message.c_str(),
		entry.path_.c_str(),
		fileName.c_str(),
		lineOriginal,
		errorPos.c_str());
	throw ScriptException(str);
}
void ScriptClientBase::_RaiseErrorFromEngine()
{
	int line = engine_->GetEngine()->get_error_line();
	_RaiseError(line, engine_->GetEngine()->get_error_message());
}
void ScriptClientBase::_RaiseErrorFromMachine()
{
	int line = machine_->get_error_line();
	_RaiseError(line, machine_->get_error_message());
}
std::wstring ScriptClientBase::_GetErrorLineSource(int line)
{
	if (line <= 0) return {};
  if(engine_->manifest){
    engine_->manifest=false;
    dependency_hash_=engine_->root_digest;
    expand_text_=true;
    auto const saved=engine_->GetScriptFileLineMap();
    try {
      auto full=_Include(engine_->GetSource());
      engine_->SetSource(full);
    } catch(...) { engine_->SetScriptFileLineMap(saved);return {}; }
    engine_->SetScriptFileLineMap(saved);
  }
	auto const& source = engine_->GetSource();
	if (source.size() < 2) return {};
	std::wstring text((source.size() - 2) / 2, L'\0');
	memcpy(text.data(), source.data() + 2, text.size() * 2);
	std::wstring_view rest(text);
	while (--line) {
		auto const next = rest.find(L'\n');
		if (next == rest.npos) return {};
		rest.remove_prefix(next + 1);
	}
	std::wstring result;
	while (!rest.empty() && rest.front() && rest.front() != L'\r' && rest.front() != L'\n' && result.size() < 256)
		engine::text::append_point(result, engine::text::take_point(rest));
	return result;
}

// Bound to the VFS instance, never persisted. Use the opened file identity
// and NTFS change time as well as last write time. Archive or weak metadata
// always takes the full read path, including after a remount.
// The session catalog owns dependency stamps. Never persist timestamp-only trust
// across restarts. A mount change drops all entries, loose files win.
bool FileManager::CachedInclude(std::wstring const& path,unsigned length,std::uint64_t& hash) {
  return EngineServices::dependencies(*this).lookup(path,[&](auto const& old){
  WIN32_FILE_ATTRIBUTE_DATA info{};
  if(old.archived && GetFileAttributesW(path.c_str())!=INVALID_FILE_ATTRIBUTES)return false;
  if(old.length!=length||!GetFileAttributesExW(old.backing.c_str(),GetFileExInfoStandard,&info))return false;
  if((!old.archived && (info.nFileSizeHigh || info.nFileSizeLow!=length))||
     ((std::uint64_t(info.ftLastWriteTime.dwHighDateTime)<<32)|info.ftLastWriteTime.dwLowDateTime)!=old.write)return false;
  hash=old.hash;
  return true;
  });
}

bool FileManager::IncludeDigest(FileReader& reader, std::wstring const& path, unsigned length, std::uint64_t& hash,std::vector<char>* normalized) {
  auto* managed=dynamic_cast<ManagedFileReader*>(&reader);
  auto const archive=managed && managed->IsArchived();
  auto handle=managed?managed->BackingFile():INVALID_HANDLE_VALUE;
  HANDLE extra=INVALID_HANDLE_VALUE;
  if(archive && (!handle||handle==INVALID_HANDLE_VALUE)){
    extra=CreateFileW(managed->BackingPath().c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    handle=extra;
  }
  FILE_BASIC_INFO basic{};
  BY_HANDLE_FILE_INFORMATION info{};
  bool const valid=handle && handle!=INVALID_HANDLE_VALUE && GetFileInformationByHandle(handle,&info) &&
    GetFileInformationByHandleEx(handle,FileBasicInfo,&basic,sizeof basic) && basic.ChangeTime.QuadPart &&
    (info.nFileIndexHigh||info.nFileIndexLow);
  if(extra!=INVALID_HANDLE_VALUE)CloseHandle(extra);
  engine::content::Fingerprint stamp{(std::uint64_t(info.nFileIndexHigh)<<32)|info.nFileIndexLow,
    std::uint64_t(basic.ChangeTime.QuadPart),std::uint64_t(basic.LastWriteTime.QuadPart),0,info.dwVolumeSerialNumber,length};
  if(valid){
    stamp.backing=managed->BackingPath();
    stamp.archived=archive;
    if(EngineServices::dependencies(*this).lookup(path,[&](auto const& old){
      if(old.index==stamp.index && old.change==stamp.change && old.write==stamp.write &&
          old.volume==stamp.volume && old.length==length && (!normalized||!old.normalized.empty())){
        hash=old.hash;
        if(normalized)*normalized=old.normalized;
        return true;
      }
      return false;
    }))return true;
  }
  std::vector<char> bytes(length);
  if(length && reader.Read(bytes.data(),length)!=length) return false;
  hash=engine::script::fingerprint(std::as_bytes(std::span(bytes)));
  if(normalized) *normalized=Encoding::ScriptBuffer(bytes);
  if(valid){
    stamp.hash=hash;
    if(normalized)stamp.normalized=*normalized;
    EngineServices::dependencies(*this).publish(managed->generation,path,std::move(stamp));
  }
  return true;
}
namespace {
auto hash_include(std::uint64_t seed, std::wstring const& path, std::uint64_t hash, std::size_t size) {
  auto const h=engine::script::fingerprint(std::as_bytes(std::span(path)),seed);
  return engine::script::fingerprint(std::as_bytes(std::span(&hash,1)),h^size);
}

// Resolve each dependency again through Woo's read-only VFS. Only publish
// the saved expansion after every input matches, including nested includes.
bool verify_expansion(engine::script::Expansion const& saved, std::uint64_t seed, int root_lines) {
  auto* stats=woo::Profile::current;
  engine::script::CacheTimer dependencies(stats&&stats->detail ? &stats->cache_times:nullptr,7);
  auto lines = static_cast<std::uint64_t>(root_lines);
  for (auto const& dep: saved.inputs) {
    if (dep.line > lines || lines + dep.count > INT_MAX) return false;
    lines += dep.count - 1;
    std::uint64_t hash;
    if(!FileManager::GetBase()->CachedInclude(dep.path,dep.size,hash)){
    auto reader = FileManager::GetBase()->GetFileReader(dep.path);
    if (reader == NULL || !reader->Open() || dep.size > INT_MAX || reader->GetFileSize() != int(dep.size)) return false;
    if(!FileManager::GetBase()->IncludeDigest(*reader.GetPointer(),dep.path,dep.size,hash))return false;
    }
    seed=hash_include(seed,dep.path,hash,dep.size);
  }
  return seed == saved.digest;
}
} // namespace

std::vector<char> ScriptClientBase::_Include(std::vector<char>& source)
{
	woo::Measure timer(woo::Profile::preprocess);
	std::wstring pathSource = engine_->GetPath();
  // A header can spell the final disk component differently from the
  // directory enumerator. Keep the script-visible spelling and the VFS
  // lookup intact. Only the cache key uses the actual on-disk component.
  auto keyPath = pathSource;
  if (!script_engine::directory().empty() && !keyPath.empty() && keyPath.find_first_of(L"*?") == keyPath.npos) {
    WIN32_FIND_DATAW info{};
    auto const file = FindFirstFileW(keyPath.c_str(), &info);
    if (file != INVALID_HANDLE_VALUE) {
      FindClose(file);
      auto const start=keyPath.find_last_of(L"/\\")+1;
      if (_wcsicmp(keyPath.c_str()+start,info.cFileName)==0)
        keyPath.replace(start,keyPath.npos,info.cFileName);
    }
  }
  dependency_hash_=::engine::script::fingerprint(std::as_bytes(std::span(keyPath)),dependency_hash_);
  ::engine::script::Cache expansion_cache;
  if(auto* p=woo::Profile::current;p&&p->detail) expansion_cache.times=&p->cache_times;
  ::engine::script::Expansion expansion;
  ref_count_ptr<ScriptFileLineMap> mapLine = new ScriptFileLineMap();
  engine_->SetScriptFileLineMap(mapLine);
  int const root_lines = StringUtility::CountCharacter(source, '\n') + 1;
  mapLine->AddEntry(pathSource, 1, root_lines);
  if (!script_engine::directory().empty() && !pathSource.empty()) {
    woo::Measure lookup(woo::Profile::cache);
    expansion_cache.directory = script_engine::directory();
    expansion_cache.manifest=true;
    expansion_cache.key = dependency_hash_;
    if (!expand_text_ && expansion_cache.read(expansion) && verify_expansion(expansion, dependency_hash_, root_lines)) {
      ::engine::script::CacheTimer lines(expansion_cache.times,13);
      for (auto const& dep: expansion.inputs) mapLine->AddEntry(dep.path, int(dep.line), int(dep.count));
      dependency_hash_ = expansion.digest;
      manifest_hit_=true;
      return {};
    }
    expansion = {};
  }
	// The scanner already owns a normalized copy including its UTF-16 terminator.
	struct IncludeScanner final : Scanner {
		using Scanner::Scanner;
		auto& bytes() { return buffer_; }
  // Only a sharp token can introduce a directive. Skip ordinary UTF-16
  // text in place and reuse Scanner's rules for quoted strings and comments.
  bool seek_directive(int& restart) {
   while(pointer_+1<buffer_.size()){
    wchar_t ch;
    memcpy(&ch,buffer_.data()+pointer_,sizeof ch);
    if(!ch)return false;
    if(ch==L'#')return true;
    if(ch==L'"' || ch==L'/'){
     Next(false);
     continue;
    }
    pointer_+=2;
    if(ch==L'\n' || ch==L'\r')restart=pointer_;
   }
   return false;
  }
	} scanner(source);
	auto& res = scanner.bytes();
	int restart = scanner.GetCurrentPointer();
	FileManager* fileManager = FileManager::GetBase();
	std::set<std::wstring> setReadPath;

	bool bEnd = false;
	while (true) {
		if (bEnd)
			break;
		// Restart at a scanned newline, never inside a comment or quoted string.
		// A replacement can change tokenization earlier on the same line.
		scanner.SetCurrentPointer(restart);


		bEnd = true;
		while (scanner.seek_directive(restart)) {
			Token& tok = scanner.Next(false);
			if (tok.GetType() == Token::TK_NEWLINE)
				restart = scanner.GetCurrentPointer();
			if (tok.GetType() == Token::TK_EOF) { //Eofの識別子が来たらファイルの調査終了
				break;
			} else if (tok.GetType() == Token::TK_SHARP) {
				int posInclude = tok.GetStartPointer();
				tok = scanner.Next();
				if (tok.GetElement() != L"include")
					continue;

				bEnd = false;
				int posCurrent = scanner.GetCurrentPointer();
				std::wstring wPath = scanner.Next().GetString();
				if (scanner.HasNext()) {
					int posBeforeNewLine = scanner.GetCurrentPointer();
					if (scanner.Next().GetType() != Token::TK_NEWLINE) {
						int line = scanner.GetCurrentLine();
						source.assign(res.begin(), res.end() - sizeof(wchar_t));
						engine_->SetSource(source);

						std::wstring error;
						error += L"New line is not found after #include.\r\n";
						error += L"(#include後に改行がありません)";
						_RaiseError(line, error);
					}
					scanner.SetCurrentPointer(posBeforeNewLine);
				}
				int posAfterInclude = scanner.GetCurrentPointer();
				scanner.SetCurrentPointer(posCurrent);

				// "../"から始まっていたら、前に"./"をつける。
				if (wPath.find(L"../") == 0 || wPath.find(L"..\\") == 0) {
					wPath = L"./" + wPath;
				}

				if (wPath.find(L".\\") != std::wstring::npos || wPath.find(L"./") != std::wstring::npos) { //".\"展開
					int line = scanner.GetCurrentLine();
					std::wstring linePath = mapLine->GetPath(line);
					std::wstring tDir = PathProperty::GetFileDirectory(linePath);
					// std::string tDir = PathProperty::GetFileDirectory(pathSource);
					wPath = tDir.substr(PathProperty::GetModuleDirectory().size()) + wPath.substr(2);
				}
				wPath = PathProperty::GetModuleDirectory() + wPath;
				wPath = PathProperty::GetUnique(wPath);

				bool bReadPath = setReadPath.find(wPath) != setReadPath.end();
				if (bReadPath) { //すでに読み込まれていた
					res.erase(res.begin() + posInclude, res.begin() + posAfterInclude);
					break;
				}

				std::vector<char> placement;
				ref_count_ptr<FileReader> reader;
				reader = fileManager->GetFileReader(wPath);
				if (reader == NULL || !reader->Open()) {
					int line = scanner.GetCurrentLine();
					source.assign(res.begin(), res.end() - sizeof(wchar_t));
					engine_->SetSource(source);

					std::wstring error;
					error += StringUtility::Format(L"#Include file is not found[%s].\r\n", wPath.c_str());
					error += StringUtility::Format(L"(#includeで置換するファイル[%s]が見つかりません)", wPath.c_str());
					_RaiseError(line, error);
				}

				auto const length = reader->GetFileSize();
				auto const line = scanner.GetCurrentLine();
				if (length < 0) _RaiseError(line, wPath);
				try {
          std::uint64_t digest{};
          if(!fileManager->IncludeDigest(*reader.GetPointer(),wPath,length,digest,&placement))_RaiseError(line,wPath);
          dependency_hash_=hash_include(dependency_hash_,wPath,digest,length);
				} catch (gstd::wexception const&) {
					source.assign(res.begin(), res.end() - sizeof(wchar_t));
					engine_->SetSource(source);
					_RaiseError(line, L"Invalid text encoding: " + wPath);
				}
				int const count = StringUtility::CountCharacter(placement, '\n') + 1;
        mapLine->AddEntry(wPath, line, count);
        if (!expansion_cache.directory.empty()) {
          expansion.inputs.push_back({wPath, unsigned(line), unsigned(count), unsigned(length)});
        }
				auto at = res.erase(res.begin() + posInclude, res.begin() + posAfterInclude);
				res.insert(at, placement.begin() + 2, placement.end());
				setReadPath.insert(wPath);
				break;
			}
		}
	}

  if (!expansion_cache.directory.empty() && !expansion.inputs.empty()) {
    woo::Measure store(woo::Profile::cache);
    expansion.digest = dependency_hash_;

    ::engine::script::CacheTimer storing(expansion_cache.times,14);
    expansion_cache.write(expansion);
    return std::move(res);
  }
  return std::move(res);
}
bool ScriptClientBase::_CreateEngine()
{
	woo::Measure timer(woo::Profile::compile);
	if (machine_ != NULL)
		delete machine_;
	machine_ = NULL;

	std::vector<char>& source = engine_->GetSource();

	// Only this registry counts as external bindings. The parser's built-in
  // operations (value arithmetic, comparisons etc.) stay in bytecode time.
  ::engine::script::Cache cache;
  if(auto* p=woo::Profile::current;p&&p->detail) cache.times=&p->cache_times;
 if(!script_engine::directory().empty() && !engine_->GetPath().empty()){
  cache.directory=script_engine::directory();
  cache.key=dependency_hash_;
  cache.manifest=manifest_hit_;
 }
 ref_count_ptr<script_engine> engine = new script_engine(&typeManagerDefault_, source, func_.size(), func_.data(),std::move(cache));
	if(engine->need_source)return false;
    engine_->SetEngine(engine);
	return true;
}
bool ScriptClientBase::SetSourceFromFile(std::wstring path)
{
	woo::Measure timer(woo::Profile::preprocess);
	path = PathProperty::GetUnique(path);
	if (cache_ != NULL && cache_->IsExists(path)) {
		woo::Measure lookup(woo::Profile::cache);
		auto* stats=woo::Profile::current;
    ::engine::script::CacheTimer memory(stats&&stats->detail?&stats->cache_times:nullptr,15);
    engine_ = cache_->GetCache(path);
		return true;
	}

	engine_->SetPath(path);
	ref_count_ptr<FileReader> reader;
	reader = FileManager::GetBase()->GetFileReader(path);
	if (reader == NULL)
		throw gstd::wexception(ErrorUtility::GetFileNotFoundErrorMessage(path).c_str());
	if (!reader->Open())
		throw gstd::wexception(ErrorUtility::GetFileNotFoundErrorMessage(path).c_str());

	int size = reader->GetFileSize();
	std::vector<char> source;
	source.resize(size);
	if (size) reader->Read(source.data(), size);
	this->SetSource(source);
	return true;
}
void ScriptClientBase::SetSource(std::string source)
{
	std::vector<char> vect;
	vect.resize(source.size());
	if (!source.empty()) memcpy(vect.data(), source.data(), source.size());
	this->SetSource(vect);
}
void ScriptClientBase::SetSource(std::vector<char>& source)
{
	woo::Measure timer(woo::Profile::preprocess);
	dependency_hash_=::engine::script::fingerprint(std::as_bytes(std::span(source)))^source.size();
 auto normalized = Encoding::ScriptBuffer(source);
	engine_->SetSource(normalized);
	gstd::ref_count_ptr<ScriptFileLineMap> mapLine = engine_->GetScriptFileLineMap();
	mapLine->AddEntry(engine_->GetPath(), 1, StringUtility::CountCharacter(normalized, '\n') + 1);
}
void ScriptClientBase::Compile()
{
	if (engine_->GetEngine() == NULL) {
    auto const root=dependency_hash_;
    manifest_hit_=expand_text_=false;
    auto source = _Include(engine_->GetSource());
    engine_->root_digest=root;
    if(!manifest_hit_) engine_->SetSource(source);
    if(!_CreateEngine()){
      // Missing or corrupt IR: reconstruct from the verified root and VFS.
      dependency_hash_=root;
      manifest_hit_=false;
      expand_text_=true;
      source=_Include(engine_->GetSource());
      engine_->SetSource(source);
      _CreateEngine();
    }
		engine_->manifest=manifest_hit_;
    if (engine_->GetEngine()->get_error()) {
			bError_ = true;
			_RaiseErrorFromEngine();
		}
		if (cache_ != NULL && engine_->GetPath().size() != 0) {
			cache_->AddCache(engine_->GetPath(), engine_);
		}
	}

	if (machine_ != NULL)
		delete machine_;
	machine_ = new script_machine(engine_->GetEngine().GetPointer());
	if (machine_->get_error()) {
		bError_ = true;
		_RaiseErrorFromMachine();
	}
	machine_->data = this;
}

bool ScriptClientBase::Run()
{
	if (bError_)
		return false;
	machine_->run();
	if (machine_->get_error()) {
		bError_ = true;
		_RaiseErrorFromMachine();
	}
	return true;
}

bool ScriptClientBase::Run(std::string target)
{
	if (bError_)
		return false;
	if (!machine_->has_event(target)) {
		std::wstring error;
		error += StringUtility::FormatToWide("@ not found[%s]", target.c_str());
		error += StringUtility::FormatToWide("(イベントが存在しません[%s])", target.c_str());
		_RaiseError(0, error);
	}

	Run();
	machine_->call(target);
	if (machine_->get_error()) {
		bError_ = true;
		_RaiseErrorFromMachine();
	}
	return true;
}
bool ScriptClientBase::IsEventExists(std::string name)
{
	if (bError_)
		return false;
	return machine_->has_event(name);
}
int ScriptClientBase::GetThreadCount()
{
	if (machine_ == NULL)
		return 0;
	int res = machine_->get_thread_count();
	return res;
}
void ScriptClientBase::SetArgumentValue(value v, int index)
{
	if (listValueArg_.size() <= index) {
		listValueArg_.resize(index + 1);
	}
	listValueArg_[index] = v;
}
value ScriptClientBase::CreateRealValue(double r)
{
	script_type_manager* typeManager = GetEngine()->GetEngine().GetPointer()->get_type_manager();
	value res(typeManager->get_real_type(), (double)r);
	return res;
}
value ScriptClientBase::CreateBooleanValue(bool b)
{
	script_type_manager* typeManager = GetEngine()->GetEngine().GetPointer()->get_type_manager();
	value res(typeManager->get_boolean_type(), b);
	return res;
}
value ScriptClientBase::CreateStringValue(std::string s)
{
	script_type_manager* typeManager = GetEngine()->GetEngine().GetPointer()->get_type_manager();
	std::wstring wstr = to_wide(s);
	value res(typeManager->get_string_type(), wstr);
	return res;
}
value ScriptClientBase::CreateStringValue(std::wstring s)
{
	script_type_manager* typeManager = GetEngine()->GetEngine().GetPointer()->get_type_manager();
	value res(typeManager->get_string_type(), s);
	return res;
}
value ScriptClientBase::CreateRealArrayValue(const std::vector<double>& list)
{
	script_type_manager* typeManager = GetEngine()->GetEngine().GetPointer()->get_type_manager();
    // The historical empty result carries the empty-string descriptor.
    auto* type=list.empty()?typeManager->get_string_type():typeManager->get_array_type(typeManager->get_real_type());
    return value::numbers(type,list);
}
value ScriptClientBase::CreateStringArrayValue(std::vector<std::string>& list)
{
	script_type_manager* typeManager = GetEngine()->GetEngine().GetPointer()->get_type_manager();
	value res(typeManager->get_string_type(), std::wstring());
	for (int iData = 0; iData < list.size(); iData++) {
		value data = CreateStringValue(list[iData]);
		res.append(typeManager->get_array_type(typeManager->get_string_type()), data);
	}

	return res;
}
value ScriptClientBase::CreateStringArrayValue(std::vector<std::wstring>& list)
{
	script_type_manager* typeManager = GetEngine()->GetEngine().GetPointer()->get_type_manager();
	value res(typeManager->get_string_type(), std::wstring());
	for (int iData = 0; iData < list.size(); iData++) {
		value data = CreateStringValue(list[iData]);
		res.append(typeManager->get_array_type(typeManager->get_string_type()), data);
	}

	return res;
}
value ScriptClientBase::CreateValueArrayValue(std::vector<value>& list)
{
	script_type_manager* typeManager = GetEngine()->GetEngine().GetPointer()->get_type_manager();
	value res(typeManager->get_string_type(), std::wstring());
	for (int iData = 0; iData < list.size(); iData++) {
		value data = list[iData];
		res.append(typeManager->get_array_type(typeManager->get_real_type()), data);
	}
	return res;
}
bool ScriptClientBase::IsRealValue(value& v)
{
	if (bError_)
		return false;
	if (!v.has_data())
		return false;

	script_type_manager* typeManager = GetEngine()->GetEngine().GetPointer()->get_type_manager();
	return v.get_type() == typeManager->get_real_type();
}
bool ScriptClientBase::IsBooleanValue(value& v)
{
	if (bError_)
		return false;
	if (!v.has_data())
		return false;

	script_type_manager* typeManager = GetEngine()->GetEngine().GetPointer()->get_type_manager();
	return v.get_type() == typeManager->get_boolean_type();
}
bool ScriptClientBase::IsStringValue(value& v)
{
	if (bError_)
		return false;
	if (!v.has_data())
		return false;

	script_type_manager* typeManager = GetEngine()->GetEngine().GetPointer()->get_type_manager();
	return v.get_type() == typeManager->get_string_type();
}
bool ScriptClientBase::IsRealArrayValue(value& v)
{
	if (bError_)
		return false;
	if (!v.has_data())
		return false;

	script_type_manager* typeManager = GetEngine()->GetEngine().GetPointer()->get_type_manager();
	return v.get_type() == typeManager->get_array_type(typeManager->get_real_type());
}
void ScriptClientBase::CheckRunInMainThread()
{
	if (mainThreadID_ < 0)
		return;
	if (mainThreadID_ != GetCurrentThreadId()) {
		std::wstring error;
		error += L"This function can call in main thread only.\r\n";
		error += L"(メインスレッド以外では実行できません。)";
		machine_->raise_error(error);
	}
}
std::wstring ScriptClientBase::_ExtendPath(std::wstring path)
{
	int line = machine_->get_current_line();
	std::wstring pathScript = GetEngine()->GetScriptFileLineMap()->GetPath(line);

	path = StringUtility::ReplaceAll(path, L"\\", L"/");
	path = StringUtility::ReplaceAll(path, L"./", pathScript);

	return path;
}

//共通関数：スクリプト引数結果
value ScriptClientBase::Func_GetScriptArgument(script_machine* machine, int argc, value const* argv)
{
	ScriptClientBase* script = (ScriptClientBase*)machine->data;
	int index = (int)argv[0].as_real();
	if (index < 0 || index >= script->listValueArg_.size()) {
		std::wstring error;
		error += L"Invalid script argument index.\r\n";
		error += L"(スクリプト引数のインデックスが不正です。)";
		throw gstd::wexception(error);
	}
	return script->listValueArg_[index];
}
value ScriptClientBase::Func_GetScriptArgumentCount(script_machine* machine, int argc, value const* argv)
{
	ScriptClientBase* script = (ScriptClientBase*)machine->data;
	int res = script->listValueArg_.size();
	return value(machine->get_engine()->get_real_type(), (double)res);
}
value ScriptClientBase::Func_SetScriptResult(script_machine* machine, int argc, value const* argv)
{
	ScriptClientBase* script = (ScriptClientBase*)machine->data;
	script->valueRes_ = argv[0];
	return value();
}

//組み込み関数：数学系
double gstd::evaluate(NumericBinding id, double x, double y) {
  switch (id) {
  case NumericBinding::min: return x <= y ? x : y;
  case NumericBinding::max: return x >= y ? x : y;
  case NumericBinding::power: return ::engine::math::pow(x,y);
  case NumericBinding::log: return ::engine::math::log(x);
  case NumericBinding::log10: return ::engine::math::log10(x);
  case NumericBinding::sin: return ::engine::math::sin(Math::DegreeToRadian(x));
  case NumericBinding::cos: return ::engine::math::cos(Math::DegreeToRadian(x));
  case NumericBinding::tan: return ::engine::math::tan(Math::DegreeToRadian(x));
  case NumericBinding::asin: return Math::RadianToDegree(::engine::math::asin(x));
  case NumericBinding::acos: return Math::RadianToDegree(::engine::math::acos(x));
  case NumericBinding::atan: return Math::RadianToDegree(::engine::math::atan(x));
  case NumericBinding::atan2: return Math::RadianToDegree(::engine::math::atan2(x, y));
  case NumericBinding::none: break;
  }
  std::abort();
}

value ScriptClientBase::Func_Min(script_machine* machine, int, value const* argv) {
  auto x = evaluate(NumericBinding::min, argv[0].as_real(), argv[1].as_real());
  return value(machine->get_engine()->get_real_type(), x);
}
value ScriptClientBase::Func_Max(script_machine* machine, int, value const* argv) {
  auto x = evaluate(NumericBinding::max, argv[0].as_real(), argv[1].as_real());
  return value(machine->get_engine()->get_real_type(), x);
}
value ScriptClientBase::Func_Log(script_machine* machine, int, value const* argv) {
  auto x = evaluate(NumericBinding::log, argv[0].as_real(), 0.);
  return value(machine->get_engine()->get_real_type(), x);
}
value ScriptClientBase::Func_Log10(script_machine* machine, int, value const* argv) {
  auto x = evaluate(NumericBinding::log10, argv[0].as_real(), 0.);
  return value(machine->get_engine()->get_real_type(), x);
}
value ScriptClientBase::Func_Sin(script_machine* machine, int, value const* argv) {
  auto x = evaluate(NumericBinding::sin, argv[0].as_real(), 0.);
  return value(machine->get_engine()->get_real_type(), x);
}
value ScriptClientBase::Func_Cos(script_machine* machine, int, value const* argv) {
  auto x = evaluate(NumericBinding::cos, argv[0].as_real(), 0.);
  return value(machine->get_engine()->get_real_type(), x);
}
value ScriptClientBase::Func_Tan(script_machine* machine, int, value const* argv) {
  auto x = evaluate(NumericBinding::tan, argv[0].as_real(), 0.);
  return value(machine->get_engine()->get_real_type(), x);
}
value ScriptClientBase::Func_Asin(script_machine* machine, int, value const* argv) {
  auto x = evaluate(NumericBinding::asin, argv[0].as_real(), 0.);
  return value(machine->get_engine()->get_real_type(), x);
}
value ScriptClientBase::Func_Acos(script_machine* machine, int, value const* argv) {
  auto x = evaluate(NumericBinding::acos, argv[0].as_real(), 0.);
  return value(machine->get_engine()->get_real_type(), x);
}
value ScriptClientBase::Func_Atan(script_machine* machine, int, value const* argv) {
  auto x = evaluate(NumericBinding::atan, argv[0].as_real(), 0.);
  return value(machine->get_engine()->get_real_type(), x);
}
value ScriptClientBase::Func_Atan2(script_machine* machine, int, value const* argv) {
  auto x = evaluate(NumericBinding::atan2, argv[0].as_real(), argv[1].as_real());
  return value(machine->get_engine()->get_real_type(), x);
}
value ScriptClientBase::Func_Rand(script_machine* machine, int argc, value const* argv)
{
	ScriptClientBase* script = (ScriptClientBase*)machine->data;
	script->CheckRunInMainThread();

	double min = argv[0].as_real();
	double max = argv[1].as_real();
	double res = script->mt_->GetReal(min, max);
	return value(machine->get_engine()->get_real_type(), res);
}

//組み込み関数：文字列操作
value ScriptClientBase::Func_ToString(script_machine* machine, int argc, value const* argv)
{
	return value(machine->get_engine()->get_string_type(), argv[0].as_string());
}
value ScriptClientBase::Func_IntToString(script_machine* machine, int argc, value const* argv)
{
	std::wstring res = StringUtility::Format(L"%d", (int)argv[0].as_real());
	return value(machine->get_engine()->get_string_type(), res);
}
value ScriptClientBase::Func_ItoA(script_machine* machine, int argc, value const* argv)
{
	std::wstring res = StringUtility::Format(L"%d", (int)argv[0].as_real());
	return value(machine->get_engine()->get_string_type(), res);
}
value ScriptClientBase::Func_RtoA(script_machine* machine, int argc, value const* argv)
{
	std::wstring res = StringUtility::Format(L"%f", static_cast<double>(argv[0].as_real()));
	return value(machine->get_engine()->get_string_type(), res);
}
value ScriptClientBase::Func_RtoS(script_machine* machine, int argc, value const* argv)
{
	std::string res = "";
	std::string fmtV = to_mbcs(argv[0].as_string());
	double num = argv[1].as_real();

	try {
		bool bF = false;
		int countIS = 0;
		int countI0 = 0;
		int countF = 0;

		for (int iCh = 0; iCh < fmtV.size(); iCh++) {
			char ch = fmtV[iCh];
			if (IsDBCSLeadByte(ch))
				throw false;

			if (ch == '#')
				countIS++;
			else if (ch == '.' && bF)
				throw false;
			else if (ch == '.')
				bF = true;
			else if (ch == '0') {
				if (bF)
					countF++;
				else
					countI0++;
			}
		}

		std::string fmt = "";
		if (countI0 > 0 && countF >= 0) {
			fmt += "%0";
			fmt += StringUtility::Format("%d", countI0);
			fmt += ".";
			fmt += StringUtility::Format("%d", countF);
			fmt += "f";
		} else if (countIS > 0 && countF >= 0) {
			fmt += "%";
			fmt += StringUtility::Format("%d", countIS);
			fmt += ".";
			fmt += StringUtility::Format("%d", countF);
			fmt += "f";
		}

		if (fmt.size() > 0) {
			res = StringUtility::Format((char*)fmt.c_str(), num);
		}
	} catch (...) {
		res = "error format";
	}

	return value(machine->get_engine()->get_string_type(), to_wide(res));
}
value ScriptClientBase::Func_VtoS(script_machine* machine, int argc, value const* argv)
{
	std::string res = "";
	std::string fmtV = to_mbcs(argv[0].as_string());

	try {
		int countIS = 0;
		int countI0 = 0;
		int countF = 0;

		int advance = 0; //0:-, 1:0, 2:num, 3:[d,s,f], 4:., 5:num
		for (int iCh = 0; iCh < fmtV.size(); iCh++) {
			char ch = fmtV[iCh];
			if (IsDBCSLeadByte(ch))
				throw false;
			if (advance == 0 && ch == '-')
				advance = 1;
			else if ((advance == 0 || advance == 1 || advance == 2) && (ch >= '0' && ch <= '9'))
				advance = 2;
			else if (advance == 2 && (ch == 'd' || ch == 's' || ch == 'f'))
				advance = 4;
			else if (advance == 2 && ('.'))
				advance = 5;
			else if (advance == 4 && ('.'))
				advance = 5;
			else if (advance == 5 && (ch >= '0' && ch <= '9'))
				advance = 5;
			else if (advance == 5 && (ch == 'd' || ch == 's' || ch == 'f'))
				advance = 6;
			else
				throw false;
		}

		fmtV = std::string("%") + fmtV;
		char* fmt = (char*)fmtV.c_str();
		if (strstr(fmt, "d") != NULL)
			res = StringUtility::Format(fmt, (int)argv[1].as_real());
		else if (strstr(fmt, "f") != NULL)
			res = StringUtility::Format(fmt, static_cast<double>(argv[1].as_real()));
		else if (strstr(fmt, "s") != NULL)
			res = StringUtility::Format(fmt, to_mbcs(argv[1].as_string()).c_str());
	} catch (...) {
		res = "error format";
	}

	return value(machine->get_engine()->get_string_type(), to_wide(res));
}
value ScriptClientBase::Func_AtoI(script_machine* machine, int argc, value const* argv)
{
	std::wstring str = argv[0].as_string();
	int num = StringUtility::ToInteger(str);
	return value(machine->get_engine()->get_real_type(), (double)num);
}
value ScriptClientBase::Func_AtoR(script_machine* machine, int argc, value const* argv)
{
	std::wstring str = argv[0].as_string();
	double num = StringUtility::ToDouble(str);
	return value(machine->get_engine()->get_real_type(), (double)num);
}
value ScriptClientBase::Func_TrimString(script_machine* machine, int argc, value const* argv)
{
	std::wstring str = argv[0].as_string();
	std::wstring res = StringUtility::Trim(str);
	return value(machine->get_engine()->get_string_type(), res);
}
value ScriptClientBase::Func_SplitString(script_machine* machine, int argc, value const* argv)
{
	ScriptClientBase* script = (ScriptClientBase*)machine->data;
	std::wstring str = argv[0].as_string();
	std::wstring delim = argv[1].as_string();
	std::vector<std::wstring> list = StringUtility::Split(str, delim);

	gstd::value res = script->CreateStringArrayValue(list);
	return res;
}

//共通関数：パス関連
value ScriptClientBase::Func_GetModuleDirectory(script_machine* machine, int argc, value const* argv)
{
	std::wstring res = PathProperty::GetModuleDirectory();
	return value(machine->get_engine()->get_string_type(), res);
}
value ScriptClientBase::Func_GetMainScriptDirectory(script_machine* machine, int argc, value const* argv)
{
	ScriptClientBase* script = (ScriptClientBase*)machine->data;
	std::wstring path = script->GetEngine()->GetPath();
	std::wstring res = PathProperty::GetFileDirectory(path);
	return value(machine->get_engine()->get_string_type(), res);
}
value ScriptClientBase::Func_GetCurrentScriptDirectory(script_machine* machine, int argc, value const* argv)
{
	ScriptClientBase* script = (ScriptClientBase*)machine->data;
	int line = machine->get_current_line();
	std::wstring path = script->GetEngine()->GetScriptFileLineMap()->GetPath(line);
	std::wstring res = PathProperty::GetFileDirectory(path);
	return value(machine->get_engine()->get_string_type(), res);
}
value ScriptClientBase::Func_GetFileDirectory(script_machine* machine, int argc, value const* argv)
{
	ScriptClientBase* script = (ScriptClientBase*)machine->data;
	std::wstring path = argv[0].as_string();
	// path = StringUtility::ReplaceAll(path, "/", "\\");
	std::wstring res = PathProperty::GetFileDirectory(path);
	return value(machine->get_engine()->get_string_type(), res);
}
value ScriptClientBase::Func_GetFilePathList(script_machine* machine, int argc, value const* argv)
{
	ScriptClientBase* script = (ScriptClientBase*)machine->data;
	std::wstring path = argv[0].as_string();
	std::wstring dir = PathProperty::GetFileDirectory(path);
	std::vector<std::wstring> listDir = File::GetFilePathList(dir);
	gstd::value res = script->CreateStringArrayValue(listDir);
	return res;
}
value ScriptClientBase::Func_GetDirectoryList(script_machine* machine, int argc, value const* argv)
{
	ScriptClientBase* script = (ScriptClientBase*)machine->data;
	std::wstring path = argv[0].as_string();
	std::wstring dir = PathProperty::GetFileDirectory(path);
	std::vector<std::wstring> listDir = File::GetDirectoryPathList(dir);
	gstd::value res = script->CreateStringArrayValue(listDir);
	return res;
}

//共通関数：時刻関連
value ScriptClientBase::Func_GetCurrentDateTimeS(script_machine* machine, int argc, value const* argv)
{
	SYSTEMTIME date;
	GetLocalTime(&date);

	std::wstring strDateTime = StringUtility::Format(
		L"%04d%02d%02d%02d%02d%02d",
		date.wYear, date.wMonth, date.wDay,
		date.wHour, date.wMinute, date.wSecond);
	std::wstring res = strDateTime;
	return value(machine->get_engine()->get_string_type(), res);
}

//共通関数：デバッグ関連
value ScriptClientBase::Func_WriteLog(script_machine* machine, int argc, value const* argv)
{
	std::wstring msg = argv[0].as_string();
	Logger::WriteTop(msg);
	return value();
}
value ScriptClientBase::Func_RaiseError(script_machine* machine, int argc, value const* argv)
{
	ScriptClientBase* script = (ScriptClientBase*)machine->data;
	std::wstring msg = argv[0].as_string();
	script->RaiseError(msg);

	return value();
}

//共通関数：共通データ
value ScriptClientBase::Func_SetDefaultCommonDataArea(script_machine* machine, int argc, value const* argv)
{
	ScriptClientBase* script = (ScriptClientBase*)machine->data;
	ScriptCommonDataManager* commonDataManager = script->GetCommonDataManager();

	std::string name = to_mbcs(argv[0].as_string());
	commonDataManager->SetDefaultAreaName(name);
	return value();
}
value ScriptClientBase::Func_SetCommonData(script_machine* machine, int argc, value const* argv)
{
	ScriptClientBase* script = (ScriptClientBase*)machine->data;
	ScriptCommonDataManager* commonDataManager = script->GetCommonDataManager();
	auto const& area = commonDataManager->GetDefaultAreaName();

	auto const& key=commonDataManager->Key(argv[0]);
    auto* data=commonDataManager->Borrow(area);
    auto* slot=data ? data->Locate(key,true) : nullptr;
    if(slot)*slot=argv[1];
    return value();
}
value ScriptClientBase::Func_GetCommonData(script_machine* machine, int argc, value const* argv)
{
	ScriptClientBase* script = (ScriptClientBase*)machine->data;
	ScriptCommonDataManager* commonDataManager = script->GetCommonDataManager();
	auto const& area = commonDataManager->GetDefaultAreaName();

	auto const& key=commonDataManager->Key(argv[0]);
    auto* data=commonDataManager->Borrow(area);
    auto* slot=data ? data->Locate(key,false) : nullptr;
    return slot ? *slot : argv[1];
}
value ScriptClientBase::Func_ClearCommonData(script_machine* machine, int argc, value const* argv)
{
	ScriptClientBase* script = (ScriptClientBase*)machine->data;
	ScriptCommonDataManager* commonDataManager = script->GetCommonDataManager();
	auto const& area = commonDataManager->GetDefaultAreaName();

	if (!commonDataManager->IsExists(area))
		return value();
	gstd::ref_count_ptr<ScriptCommonData> data = commonDataManager->GetData(area);
	data->Clear();
	return value();
}
value ScriptClientBase::Func_DeleteCommonData(script_machine* machine, int argc, value const* argv)
{
	ScriptClientBase* script = (ScriptClientBase*)machine->data;
	ScriptCommonDataManager* commonDataManager = script->GetCommonDataManager();
	auto const& area = commonDataManager->GetDefaultAreaName();

	auto const& key = commonDataManager->Intern(argv[0]);
	if (!commonDataManager->IsExists(area))
		return value();
	gstd::ref_count_ptr<ScriptCommonData> data = commonDataManager->GetData(area);
	data->DeleteValue(key);
	return value();
}
value ScriptClientBase::Func_SetAreaCommonData(script_machine* machine, int argc, value const* argv)
{
	ScriptClientBase* script = (ScriptClientBase*)machine->data;
	ScriptCommonDataManager* commonDataManager = script->GetCommonDataManager();

	auto const& area = commonDataManager->Intern(argv[0]);
	auto const& key=commonDataManager->Key(argv[1]);
    auto* data=commonDataManager->Borrow(area);
    auto* slot=data ? data->Locate(key,true) : nullptr;
    if(slot)*slot=argv[2];
    return value();
}
value ScriptClientBase::Func_GetAreaCommonData(script_machine* machine, int argc, value const* argv)
{
	ScriptClientBase* script = (ScriptClientBase*)machine->data;
	ScriptCommonDataManager* commonDataManager = script->GetCommonDataManager();

	auto const& area = commonDataManager->Intern(argv[0]);
	auto const& key=commonDataManager->Key(argv[1]);
    auto* data=commonDataManager->Borrow(area);
    auto* slot=data ? data->Locate(key,false) : nullptr;
    return slot ? *slot : argv[2];
}
value ScriptClientBase::Func_ClearAreaCommonData(script_machine* machine, int argc, value const* argv)
{
	ScriptClientBase* script = (ScriptClientBase*)machine->data;
	ScriptCommonDataManager* commonDataManager = script->GetCommonDataManager();

	std::string area = to_mbcs(argv[0].as_string());
	if (!commonDataManager->IsExists(area))
		return value();
	gstd::ref_count_ptr<ScriptCommonData> data = commonDataManager->GetData(area);
	data->Clear();
	return value();
}
value ScriptClientBase::Func_DeleteAreaCommonData(script_machine* machine, int argc, value const* argv)
{
	ScriptClientBase* script = (ScriptClientBase*)machine->data;
	ScriptCommonDataManager* commonDataManager = script->GetCommonDataManager();

	std::string area = to_mbcs(argv[0].as_string());
	std::string key = to_mbcs(argv[1].as_string());
	if (!commonDataManager->IsExists(area))
		return value();
	gstd::ref_count_ptr<ScriptCommonData> data = commonDataManager->GetData(area);
	data->DeleteValue(key);
	return value();
}
value ScriptClientBase::Func_CreateCommonDataArea(script_machine* machine, int argc, value const* argv)
{
	ScriptClientBase* script = (ScriptClientBase*)machine->data;
	ScriptCommonDataManager* commonDataManager = script->GetCommonDataManager();

	std::string area = to_mbcs(argv[0].as_string());
	commonDataManager->CreateArea(area);
	return value();
}
value ScriptClientBase::Func_CopyCommonDataArea(script_machine* machine, int argc, value const* argv)
{
	ScriptClientBase* script = (ScriptClientBase*)machine->data;
	ScriptCommonDataManager* commonDataManager = script->GetCommonDataManager();

	std::string areaDest = to_mbcs(argv[0].as_string());
	std::string areaSrc = to_mbcs(argv[1].as_string());
	if (commonDataManager->IsExists(areaSrc))
		commonDataManager->CopyArea(areaDest, areaSrc);
	return value();
}
value ScriptClientBase::Func_IsCommonDataAreaExists(script_machine* machine, int argc, value const* argv)
{
	ScriptClientBase* script = (ScriptClientBase*)machine->data;
	ScriptCommonDataManager* commonDataManager = script->GetCommonDataManager();

	std::string area = to_mbcs(argv[0].as_string());
	bool res = commonDataManager->IsExists(area);
	return value(machine->get_engine()->get_boolean_type(), res);
}
value ScriptClientBase::Func_GetCommonDataAreaKeyList(script_machine* machine, int argc, value const* argv)
{
	ScriptClientBase* script = (ScriptClientBase*)machine->data;
	ScriptCommonDataManager* commonDataManager = script->GetCommonDataManager();

	std::vector<std::string> listKey = commonDataManager->GetKeyList();
	gstd::value res = script->CreateStringArrayValue(listKey);
	return res;
}
value ScriptClientBase::Func_GetCommonDataValueKeyList(script_machine* machine, int argc, value const* argv)
{
	ScriptClientBase* script = (ScriptClientBase*)machine->data;
	ScriptCommonDataManager* commonDataManager = script->GetCommonDataManager();

	std::vector<std::string> listKey;
	std::string area = to_mbcs(argv[0].as_string());
	if (commonDataManager->IsExists(area)) {
		gstd::ref_count_ptr<ScriptCommonData> data = commonDataManager->GetData(area);
		listKey = data->GetKeyList();
	}
	gstd::value res = script->CreateStringArrayValue(listKey);
	return res;
}

/**********************************************************
//ScriptFileLineMap
**********************************************************/
ScriptFileLineMap::ScriptFileLineMap()
{
}
ScriptFileLineMap::~ScriptFileLineMap()
{
}
void ScriptFileLineMap::AddEntry(std::wstring path, int lineAdd, int lineCount)
{
	Entry entryNew;
	entryNew.path_ = path;
	entryNew.lineStartOriginal_ = 1;
	entryNew.lineEndOriginal_ = lineCount;
	entryNew.lineStart_ = lineAdd;
	entryNew.lineEnd_ = entryNew.lineStart_ + lineCount - 1;
	if (listEntry_.size() == 0) {
		listEntry_.push_back(entryNew);
		return;
	}

	// Replace exactly one directive line, preserving both sides' original coordinates.
	auto it = listEntry_.begin();
	while (it != listEntry_.end() && it->lineEnd_ < lineAdd) ++it;
	if (it == listEntry_.end() || it->lineStart_ > lineAdd) throw ScriptException(L"Invalid include line");
	auto const old = *it;
	it = listEntry_.erase(it);
	auto const original = old.lineStartOriginal_ + lineAdd - old.lineStart_;
	if (old.lineStart_ < lineAdd) {
		auto left = old;
		left.lineEnd_ = lineAdd - 1;
		left.lineEndOriginal_ = original - 1;
		listEntry_.insert(it, left);
	}
	listEntry_.insert(it, entryNew);
	if (lineAdd < old.lineEnd_) {
		auto right = old;
		right.lineStart_ = entryNew.lineEnd_ + 1;
		right.lineStartOriginal_ = original + 1;
		right.lineEnd_ += lineCount - 1;
		listEntry_.insert(it, right);
	}
	for (; it != listEntry_.end(); ++it) {
		it->lineStart_ += lineCount - 1;
		it->lineEnd_ += lineCount - 1;
	}
}
ScriptFileLineMap::Entry ScriptFileLineMap::GetEntry(int line)
{
	Entry res;
	std::list<Entry>::iterator itrInsert;
	for (itrInsert = listEntry_.begin(); itrInsert != listEntry_.end(); itrInsert++) {
		res = *itrInsert;
		if (line >= res.lineStart_ && line <= res.lineEnd_)
			break;
	}
	return res;
}
std::wstring ScriptFileLineMap::GetPath(int line)
{
	Entry entry = GetEntry(line);
	return entry.path_;
}

/**********************************************************
//ScriptCommonDataManager
**********************************************************/
ScriptCommonDataManager::ScriptCommonDataManager()
{
	nameAreaDefailt_ = "";
	CreateArea("");
}
ScriptCommonDataManager::~ScriptCommonDataManager()
{
}
void ScriptCommonDataManager::Clear()
{
	mapData_.clear();
 names_.clear();
}
bool ScriptCommonDataManager::IsExists(std::string name)
{
	return mapData_.find(name) != mapData_.end();
}
void ScriptCommonDataManager::CreateArea(std::string name)
{
	if (IsExists(name))
		return;
	mapData_[name] = new ScriptCommonData();
}
void ScriptCommonDataManager::CopyArea(std::string nameDest, std::string nameSrc)
{
	gstd::ref_count_ptr<ScriptCommonData> dataSrc = mapData_[nameSrc];
	gstd::ref_count_ptr<ScriptCommonData> dataDest = new ScriptCommonData();
	dataDest->Copy(dataSrc);
	mapData_[nameDest] = dataDest;
}
InternedKey const& ScriptCommonDataManager::Key(value const& key) {
  auto text=key.points();
  std::u32string converted;
  if(text.empty()){
    auto source=key.as_string();
    std::wstring_view rest=source;
    while(!rest.empty())converted.push_back(engine::text::take_point(rest));
    text=converted;
  }
  if(auto found=names_.find(text);found!=names_.end())return found->second;
  return names_.emplace(std::u32string(text),InternedKey{to_mbcs(key.as_string()),names_.size()}).first->second;
}
ScriptCommonData* ScriptCommonDataManager::Borrow(std::string const& area) {
  auto it=mapData_.find(area);
  return it==mapData_.end()?nullptr:it->second.GetPointer();
}
value* ScriptCommonData::Locate(InternedKey const& key,bool create) {
  if(key.slot<slots_.size()){
    auto* node=slots_[key.slot];
    if(node && node->first==key.name)return &node->second;
  }
  auto it=mapValue_.find(key.name);
  if(it==mapValue_.end()){
    if(!create)return nullptr;
    it=mapValue_.try_emplace(key.name).first;
  }
  if(slots_.size()<=key.slot)slots_.resize(key.slot+1);
  slots_[key.slot]=&*it;
  return &it->second;
}
gstd::ref_count_ptr<ScriptCommonData> ScriptCommonDataManager::GetData(std::string const& name)
{
 auto it=mapData_.find(name);
 if(it==mapData_.end())return NULL;
 return it->second;
}
void ScriptCommonDataManager::SetData(std::string name, gstd::ref_count_ptr<ScriptCommonData> commonData)
{
	mapData_[name] = commonData;
}
std::vector<std::string> ScriptCommonDataManager::GetKeyList()
{
	std::vector<std::string> res;
	std::map<std::string, gstd::ref_count_ptr<ScriptCommonData>>::iterator itrValue;
	for (itrValue = mapData_.begin(); itrValue != mapData_.end(); itrValue++) {
		std::string key = itrValue->first;
		res.push_back(key);
	}
	return res;
}
/**********************************************************
//ScriptCommonData
**********************************************************/
ScriptCommonData::ScriptCommonData()
{
}
ScriptCommonData::~ScriptCommonData()
{
}
void ScriptCommonData::Clear()
{
	slots_.clear();
	mapValue_.clear();
}
bool ScriptCommonData::IsExists(std::string name)
{
	return mapValue_.find(name) != mapValue_.end();
}
gstd::value ScriptCommonData::GetValue(std::string const& name, value const& fallback)
{
 auto const found=mapValue_.find(name);
 return found==mapValue_.end()?fallback:found->second;
}
void ScriptCommonData::SetValue(std::string name, gstd::value v)
{
	mapValue_[name] = v;
}
void ScriptCommonData::DeleteValue(std::string name)
{
	slots_.clear();
	mapValue_.erase(name);
}
void ScriptCommonData::Copy(gstd::ref_count_ptr<ScriptCommonData> dataSrc)
{
	slots_.clear();
	mapValue_.clear();
	std::vector<std::string> listSrcKey = dataSrc->GetKeyList();
	for (int iKey = 0; iKey < listSrcKey.size(); iKey++) {
		std::string key = listSrcKey[iKey];
		gstd::value vSrc = dataSrc->GetValue(key);
		gstd::value vDest = vSrc;
		vDest.unique();
		mapValue_[key] = vDest;
	}
}
std::vector<std::string> ScriptCommonData::GetKeyList()
{
	std::vector<std::string> res;
	std::map<std::string, gstd::value>::iterator itrValue;
	for (itrValue = mapValue_.begin(); itrValue != mapValue_.end(); itrValue++) {
		std::string key = itrValue->first;
		res.push_back(key);
	}
	return res;
}
bool ScriptCommonData::ReadRecord(gstd::RecordBuffer& record, bool replay)
{
	decltype(mapValue_) values;
	for (auto const& key : record.GetKeyList()) {
		auto sizeKey = key + "_size";
		if (!record.IsExists(sizeKey)) {
			if (replay && (!key.ends_with("_size") || !record.IsExists(key.substr(0, key.size() - 5)))) return false;
			continue;
		}
		if (record.GetEntrySize(sizeKey) != sizeof(int) || record.GetEntryType(sizeKey) != RecordEntry::TYPE_INTEGER
			|| record.GetEntryType(key) != RecordEntry::TYPE_UNKNOWN) return false;
		int size = record.GetRecordAsInteger(sizeKey);
		auto& buffer = record.GetEntry(key)->GetBufferRef();
		if (size < 0 || size != buffer.GetSize()) return false;
		buffer.Seek(0);
		auto item = _ReadRecord(buffer, 0);
		if (!item.has_data() || buffer.GetOffset() != size) return false;
		values[key] = item;
	}
	slots_.clear();
	mapValue_.swap(values);
	return true;
}
gstd::value ScriptCommonData::_ReadRecord(gstd::ByteBuffer& buffer, int depth)
{
	auto remaining = [&] { return buffer.GetSize() - buffer.GetOffset(); };
	if (depth > 128 || remaining() < sizeof(int)) return {};
	auto* types = ScriptClientBase::GetDefaultScriptTypeManager();
	int kind = buffer.ReadInteger();
	if (kind == type_data::tk_real && remaining() >= sizeof(double))
		return value(types->get_real_type(), static_cast<double>(buffer.ReadDouble()));
	if (kind == type_data::tk_boolean && remaining() >= 1) {
		char bit = buffer.ReadCharacter();
		if (bit == 0 || bit == 1) return value(types->get_boolean_type(), bit != 0);
	}
	if (kind == type_data::tk_char && remaining() >= sizeof(wchar_t)) {
		wchar_t unit;
		buffer.Read(&unit, sizeof(unit));
		if (!depth && unit >= 0xd800 && unit <= 0xdbff && remaining() == sizeof(wchar_t)) {
			wchar_t low;
			buffer.Read(&low, sizeof(low));
			if (low < 0xdc00 || low > 0xdfff) return {};
			return value(types->get_char_type(), static_cast<char32_t>(0x10000 + (unit - 0xd800) * 1024 + low - 0xdc00));
		}
		return value(types->get_char_type(), unit);
	}
	if (kind != type_data::tk_array || remaining() < sizeof(int)) return {};
	int count = buffer.ReadInteger();
	if (count < 0 || count > remaining() / 5) return {};
	value array;
	std::wstring units;
	for (int i = 0; i < count; ++i) {
		auto item = _ReadRecord(buffer, depth + 1);
		if (!item.has_data()) return {};
		if (item.get_type() == types->get_char_type()) {
			units += static_cast<wchar_t>(item.as_char());
		} else {
			array.append(types->get_array_type(item.get_type()), item);
		}
	}
	// No element type is stored for empty arrays. Keep a real, zero-length value.
	if (!units.empty() || !array.has_data()) return value(types->get_array_type(types->get_char_type()), units);
	return array;
}
void ScriptCommonData::WriteRecord(gstd::RecordBuffer& record)
{
	std::map<std::string, gstd::value>::iterator itrValue;
	for (itrValue = mapValue_.begin(); itrValue != mapValue_.end(); itrValue++) {
		std::string key = itrValue->first;
		gstd::value comVal = itrValue->second;

		gstd::ByteBuffer buffer;
		_WriteRecord(buffer, comVal);
		std::string keyValSize = StringUtility::Format("%s_size", key.c_str());
		int valSize = buffer.GetSize();
		record.SetRecordAsInteger(keyValSize, valSize);
		record.SetRecord(key, buffer.GetPointer(), valSize);
	}
}
void ScriptCommonData::_WriteRecord(gstd::ByteBuffer& buffer, gstd::value& comValue)
{
	if (!comValue.has_data()) throw gstd::wexception(L"empty CommonData value");
	type_data::type_kind kind = comValue.get_type()->get_kind();
	buffer.WriteInteger(kind);
	if (kind == type_data::tk_real) {
		buffer.WriteDouble(comValue.as_real());
	} else if (kind == type_data::tk_char) {
		auto text = comValue.as_string();
		buffer.Write(text.data(), text.size() * sizeof(wchar_t));
	} else if (kind == type_data::tk_boolean) {
		buffer.WriteBoolean(comValue.as_boolean());
	} else if (kind == type_data::tk_array) {
		// Legacy string arrays count UTF-16 units, each with its own tk_char tag.
		if (comValue.get_type()->get_element() == ScriptClientBase::GetDefaultScriptTypeManager()->get_char_type()) {
			auto text = comValue.as_string();
			buffer.WriteInteger(static_cast<int>(text.size()));
			for (auto unit : text) {
				buffer.WriteInteger(type_data::tk_char);
				buffer.Write(&unit, sizeof(unit));
			}
			return;
		}
		int arrayLength = comValue.length_as_array();
		buffer.WriteInteger(arrayLength);

		for (int iArray = 0; iArray < arrayLength; iArray++) {
			value arrayValue = comValue.index_as_array(iArray);
			_WriteRecord(buffer, arrayValue);
		}
	}
}
