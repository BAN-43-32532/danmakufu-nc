#include "ScriptClient.hpp"
import std;
#include "FrameProfile.hpp"
#include "Order.hpp"
#include "File.hpp"
#include "Logger.hpp"

#include "EngineServices.hpp"
import dnc.engine.math;
import dnc.engine.unicode;
using namespace gstd;

/**********************************************************
//ScriptEngineData
**********************************************************/
ScriptEngineData::ScriptEngineData(): mapLine_(new ScriptFileLineMap()),encoding_(Encoding::UNKNOWN) {}
ScriptEngineData::~ScriptEngineData()=default;
void ScriptEngineData::SetSource(std::vector<char> source)
{
    encoding_=Encoding::IsUtf16Le(source.data(),source.size())?Encoding::UTF16LE:Encoding::SHIFT_JIS;
    source_=std::move(source);
}

/**********************************************************
//ScriptEngineCache
**********************************************************/
ScriptEngineCache::ScriptEngineCache()=default;
ScriptEngineCache::~ScriptEngineCache()=default;
void ScriptEngineCache::Clear()
{
	std::lock_guard guard(gate_);cache_.clear();
}
void ScriptEngineCache::AddCache(std::wstring name, ref_count_ptr<ScriptEngineData> data)
{
	std::lock_guard guard(gate_);cache_[name] = data;
}
ref_count_ptr<ScriptEngineData> ScriptEngineCache::GetCache(std::wstring const& name,std::uint64_t key){
    std::lock_guard guard(gate_);auto it=cache_.find(name);
    return it!=cache_.end() && it->second->bindings==key ? it->second : ref_count_ptr<ScriptEngineData>{};
}

script_type_manager ScriptClientBase::typeManagerDefault_;
namespace {
using ::engine::script::ScriptConst;
enum class CommonConst : int { null_value [[=ScriptConst{"NULL"}]] = 0 };
constexpr auto commonFunction = ::engine::script::collect_bindings<ScriptClientBase, BindingAdapter>();
constexpr auto commonConstants = ::engine::script::collect_constants<CommonConst, function,
  [](std::string_view name, auto n) { return function{name, constant<n.value>::func, 0}; }>();
static_assert(commonFunction.size() == 48 && commonConstants.size() == 1);
}  // namespace

ScriptClientBase::ScriptClientBase(::engine::script::DialectProfile profile): profile_(profile),registry_(profile.fingerprint())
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
	_AddFunction<commonFunction>();
    _AddFunction<commonConstants>();
}
ScriptClientBase::~ScriptClientBase()
{
    delete machine_;
	machine_ = NULL;
	engine_ = NULL;
}

void ScriptClientBase::_AddFunction(std::string_view name, callback f, unsigned arguments)
{
    func_.emplace_back(name,f,arguments);
    auto key=signature({&func_.back(),1});
    registry_=::engine::script::fingerprint(std::as_bytes(std::span(&key,1)),registry_);
}

void ScriptClientBase::_RaiseError(int line, std::wstring message)
{
	if (bError_) return;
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
	errorMessage_ = std::move(str);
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
    auto full = _Include(engine_->GetSource());
    engine_->SetScriptFileLineMap(saved);
    if (full.empty()) return {};
    engine_->SetSource(std::move(full));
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

struct FileManager::IncludeBatch {
    using Identity=FILE_STAT_BASIC_INFORMATION;
    std::map<std::wstring,Identity> archives;
    std::vector<char>* root_bytes{};
    static auto inspect(std::wstring const& path,HANDLE h=INVALID_HANDLE_VALUE) -> Identity {
        Identity info{};
        bool open=!h||h==INVALID_HANDLE_VALUE;
        if(open){
            // Win11 exposes identity, size and ChangeTime together. Follow links via a real handle.
            static auto const query=std::bit_cast<decltype(&GetFileInformationByName)>(
                GetProcAddress(GetModuleHandleW(L"kernel32.dll"),"GetFileInformationByName"));
            if(query && query(path.c_str(),FileStatBasicByNameInfo,&info,sizeof info) &&
               !(info.FileAttributes&FILE_ATTRIBUTE_REPARSE_POINT) && info.FileId.QuadPart && info.ChangeTime.QuadPart)return info;
            h=CreateFileW(path.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,0,nullptr);
            if(h==INVALID_HANDLE_VALUE)return {};
        }
        FILE_BASIC_INFO basic{};
        BY_HANDLE_FILE_INFORMATION file{};
        bool ok=GetFileInformationByHandle(h,&file)&&GetFileInformationByHandleEx(h,FileBasicInfo,&basic,sizeof basic);
        if(open)CloseHandle(h);
        if(!ok)return {};
        info.FileId.QuadPart=std::bit_cast<LONGLONG>((std::uint64_t(file.nFileIndexHigh)<<32)|file.nFileIndexLow);
        info.EndOfFile.QuadPart=std::bit_cast<LONGLONG>((std::uint64_t(file.nFileSizeHigh)<<32)|file.nFileSizeLow);
        info.VolumeSerialNumber.QuadPart=file.dwVolumeSerialNumber;
        info.LastWriteTime=basic.LastWriteTime;
        info.ChangeTime=basic.ChangeTime;
        return info;
    }
    auto archive(std::wstring const& path) -> Identity const& {
        auto [it,added]=archives.try_emplace(path);
        if(added)it->second=inspect(path);
        return it->second;
    }
};
bool FileManager::CachedInclude(std::wstring const& path,unsigned length,std::uint64_t& hash,IncludeBatch* batch) {
    return EngineServices::dependencies(*this).lookup(path,[&](auto const& old){
        if(old.length!=length || (old.archived && GetFileAttributesW(path.c_str())!=INVALID_FILE_ATTRIBUTES))return false;
        auto const id=batch&&old.archived?batch->archive(old.backing):IncludeBatch::inspect(old.backing);
        if(DWORD(id.VolumeSerialNumber.QuadPart)!=old.volume || std::uint64_t(id.ChangeTime.QuadPart)!=old.change ||
           std::uint64_t(id.LastWriteTime.QuadPart)!=old.write || std::uint64_t(id.FileId.QuadPart)!=old.index ||
           (!old.archived && id.EndOfFile.QuadPart!=length))return false;
        hash=old.hash;
        return true;
    });
}

bool FileManager::IncludeDigest(FileReader& reader, std::wstring const& path, unsigned length, std::uint64_t& hash,std::vector<char>* normalized,IncludeBatch* batch) {
  auto* managed=dynamic_cast<ManagedFileReader*>(&reader);
  auto const archive=managed && managed->IsArchived();
  IncludeBatch::Identity info{};
  if(managed)info=archive&&batch?batch->archive(managed->BackingPath()):IncludeBatch::inspect(managed->BackingPath(),managed->BackingFile());
  bool const valid=info.ChangeTime.QuadPart && info.FileId.QuadPart;
  engine::content::Fingerprint stamp{std::uint64_t(info.FileId.QuadPart),std::uint64_t(info.ChangeTime.QuadPart),
    std::uint64_t(info.LastWriteTime.QuadPart),0,DWORD(info.VolumeSerialNumber.QuadPart),length};
  bool const raw=batch && batch->root_bytes;
  if(valid){
    stamp.backing=managed->BackingPath();
    stamp.archived=archive;
    if(!raw && EngineServices::dependencies(*this).lookup(path,[&](auto const& old){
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
  if (raw) *batch->root_bytes = std::move(bytes);
  else if (normalized && (*normalized = Encoding::ScriptBuffer(bytes)).empty()) return false;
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
bool verify_expansion(engine::script::Expansion const& saved, std::uint64_t seed, int root_lines,
                      FileManager& files,FileManager::IncludeBatch& batch) {
  auto* stats=woo::Profile::get();
  engine::script::CacheTimer dependencies(stats&&stats->detail ? &stats->cache_times:nullptr,7);
  auto lines = static_cast<std::uint64_t>(root_lines);
  for (auto const& dep: saved.inputs) {
    if (dep.line > lines || lines + dep.count > INT_MAX) return false;
    lines += dep.count - 1;
    std::uint64_t hash;
    if(!files.CachedInclude(dep.path,dep.size,hash,&batch)){
    auto reader = files.GetFileReader(dep.path);
    if (reader == NULL || !reader->Open() || dep.size > INT_MAX || reader->GetFileSize() != int(dep.size)) return false;
    if(!files.IncludeDigest(*reader.GetPointer(),dep.path,dep.size,hash,nullptr,&batch))return false;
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
  dependency_hash_=::engine::script::fingerprint(std::as_bytes(std::span(keyPath)),profile_.fingerprint(dependency_hash_ ^ overlay_key_) ^ std::to_underlying(::engine::text::script_codepage()));
  ::engine::script::Cache expansion_cache;
  if(auto* p=woo::Profile::get();p&&p->detail) expansion_cache.times=&p->cache_times;
  ::engine::script::Expansion expansion;
  ref_count_ptr<ScriptFileLineMap> mapLine = new ScriptFileLineMap();
  engine_->SetScriptFileLineMap(mapLine);
  // On an IR hit only the line count is needed. LF is a single byte in UTF-8 and CP932.
  bool const raw=engine_->GetEncoding()==Encoding::UNKNOWN;
  std::string_view const bytes(source.data(),source.size());
  bool const le=bytes.starts_with("\xff\xfe") && bytes.size()%2==0;
  bool const narrow=raw && !le && !bytes.starts_with("\xfe\xff") && !bytes.starts_with("\xff\xfe") && !bytes.contains('\0');
  if (raw && !narrow && !le) {
      auto decoded = Encoding::ScriptBuffer(source);
      if (decoded.empty()) { fail(L"Invalid text encoding: " + pathSource); return {}; }
      engine_->SetSource(std::move(decoded));
  }
  int const root_lines=1+(narrow?int(std::count(source.begin(),source.end(),'\n')):StringUtility::CountCharacter(source,'\n'));
  mapLine->AddEntry(pathSource, 1, root_lines);
  auto* files=FileManager::GetBase();
  FileManager::IncludeBatch batch;
  if(cache_!=NULL){engine_->root_lines=root_lines;engine_->seed=dependency_hash_;}
  if (!script_engine::directory().empty() && !pathSource.empty()) {
    woo::Measure lookup(woo::Profile::cache);
    expansion_cache.directory = script_engine::directory();
    expansion_cache.manifest=true;
    expansion_cache.key = dependency_hash_;
    if (!expand_text_ && expansion_cache.read(expansion) && files && verify_expansion(expansion, dependency_hash_, root_lines,*files,batch)) {
      ::engine::script::CacheTimer lines(expansion_cache.times,13);
      for (auto const& dep : expansion.inputs)
          if (!mapLine->AddEntry(dep.path, int(dep.line), int(dep.count))) { fail(L"Invalid include line: " + dep.path); return {}; }
      dependency_hash_ = expansion.digest;
      if(cache_!=NULL)engine_->dependencies=std::move(expansion);
      manifest_hit_=true;
      return {};
    }
    expansion = {};
  }
  // The scanner decodes and validates the original bytes on a miss or source diagnostic.
	struct IncludeScanner final : Scanner {
		using Scanner::Scanner;
		auto& bytes() { return buffer_; }
  // Only a sharp token can introduce a directive. Skip ordinary UTF-16
  // text in place and reuse Scanner's rules for quoted strings and comments.
  bool seek_directive(int& restart) {
   while (!HasError() && pointer_ + 1 < buffer_.size()) {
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
	if (scanner.HasError()) { fail(scanner.GetErrorMessage() + L": " + pathSource); return {}; }
	auto& res = scanner.bytes();
	auto scan_error = [&] {
	    source.assign(res.begin(), res.end() - sizeof(wchar_t));
	    engine_->SetSource(source);
	    _RaiseError(scanner.GetCurrentLine(), scanner.GetErrorMessage());
	};
	int restart = scanner.GetCurrentPointer();
	FileManager* fileManager = files;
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
				if (scanner.HasError()) { scan_error(); return {}; }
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
						return {};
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
					return {};
				}

				auto const length = reader->GetFileSize();
				auto const line = scanner.GetCurrentLine();
				std::uint64_t digest{};
				if (length < 0 || !fileManager->IncludeDigest(*reader.GetPointer(), wPath, length, digest, &placement, &batch)) {
				    source.assign(res.begin(), res.end() - sizeof(wchar_t));
				    engine_->SetSource(source);
				    _RaiseError(line, L"Invalid text encoding: " + wPath);
				    return {};
				}
				dependency_hash_ = hash_include(dependency_hash_, wPath, digest, length);
				int const count = StringUtility::CountCharacter(placement, '\n') + 1;
        if (!mapLine->AddEntry(wPath, line, count)) { _RaiseError(line, L"Invalid include line"); return {}; }
        if (cache_!=NULL || !expansion_cache.directory.empty()) {
          expansion.inputs.push_back({wPath, unsigned(line), unsigned(count), unsigned(length)});
        }
				auto at = res.erase(res.begin() + posInclude, res.begin() + posAfterInclude);
				res.insert(at, placement.begin() + 2, placement.end());
				setReadPath.insert(wPath);
				break;
			}
		}
	}

  if (scanner.HasError()) { scan_error(); return {}; }
  expansion.digest = dependency_hash_;
  if (!expansion_cache.directory.empty() && !expansion.inputs.empty()) {
    woo::Measure store(woo::Profile::cache);
    ::engine::script::CacheTimer storing(expansion_cache.times,14);
    expansion_cache.write(expansion);
  }
  if(cache_!=NULL)engine_->dependencies=std::move(expansion);
  return std::move(res);
}
bool ScriptClientBase::_CreateEngine()
{
	woo::Measure timer(woo::Profile::compile);
    delete machine_;
	machine_ = NULL;

	std::vector<char>& source = engine_->GetSource();

  ::engine::script::Cache cache;
  if(auto* p=woo::Profile::get();p&&p->detail) cache.times=&p->cache_times;
 if(!script_engine::directory().empty() && !engine_->GetPath().empty()){
  cache.directory=script_engine::directory();
  cache.key=dependency_hash_;
  cache.manifest=manifest_hit_;
 }
 ref_count_ptr<script_engine> engine = new script_engine(&typeManagerDefault_, source, func_.size(), func_.data(),std::move(cache),profile_);
	if(engine->need_source)return false;
    engine_->SetEngine(engine);
	return true;
}
bool ScriptClientBase::SetSourceFromFile(std::wstring path)
{
	woo::Measure timer(woo::Profile::preprocess);
	bError_ = false;
	errorMessage_.clear();
	delete machine_;
	machine_ = nullptr;
	if (path.empty()) return fail(ErrorUtility::GetFileNotFoundErrorMessage(path));
	path = PathProperty::GetUnique(path);
    auto& files=*FileManager::GetBase();
    if(cache_!=NULL){
        auto cached=cache_->GetCache(path,registry_);
        FileManager::IncludeBatch batch;
        std::uint64_t hash{};
        if(cached!=NULL && files.CachedInclude(path,cached->root_size,hash,&batch) &&
           (hash^cached->root_size)==cached->root_digest &&
           verify_expansion(cached->dependencies,cached->seed,cached->root_lines,files,batch)){
            engine_=cached;
            return true;
        }
    }
    engine_=new ScriptEngineData();
    engine_->SetPath(path);
    auto reader=files.GetFileReader(path);
    if(reader==NULL || !reader->Open() || reader->GetFileSize()<0)
        return fail(ErrorUtility::GetFileNotFoundErrorMessage(path));
    unsigned size=reader->GetFileSize();
    if(cache_!=NULL){
        FileManager::IncludeBatch root;
        root.root_bytes=&engine_->GetSource();
        if(!files.IncludeDigest(*reader.GetPointer(),path,size,dependency_hash_,nullptr,&root))
            return fail(ErrorUtility::GetFileNotFoundErrorMessage(path));
        dependency_hash_^=size;
        engine_->root_size=size;
    }else{
        std::vector<char> source(size);
        if (size && reader->Read(source.data(), size) != size) return fail(L"Read failed: " + path);
        return SetSource(source);
    }
    return true;
}
bool ScriptClientBase::SetSource(std::string source)
{
	std::vector<char> vect(source.begin(),source.end());
	return SetSource(vect);
}
bool ScriptClientBase::SetSource(std::vector<char>& source)
{
	bError_ = false;
	errorMessage_.clear();
	delete machine_;
	machine_ = nullptr;
	woo::Measure timer(woo::Profile::preprocess);
	dependency_hash_=::engine::script::fingerprint(std::as_bytes(std::span(source)))^source.size();
 auto normalized = Encoding::ScriptBuffer(source);
 if (engine_->GetEngine() != NULL || !engine_->GetSource().empty()) {
     auto path = engine_->GetPath();
     engine_ = new ScriptEngineData();
     engine_->SetPath(std::move(path));
 }
	if (normalized.empty()) return fail(L"Invalid text encoding: " + engine_->GetPath());
	engine_->SetSource(std::move(normalized));
	gstd::ref_count_ptr<ScriptFileLineMap> mapLine = engine_->GetScriptFileLineMap();
	return mapLine->AddEntry(engine_->GetPath(), 1, StringUtility::CountCharacter(engine_->GetSource(), '\n') + 1);
}
bool ScriptClientBase::Compile()
{
    if (bError_) return false;
    if (cache_ != NULL && engine_->GetEngine() != NULL && engine_->bindings != registry_ && !SetSourceFromFile(engine_->GetPath())) return false;
	if (engine_->GetEngine() == NULL) {
    auto const root=dependency_hash_;
    manifest_hit_=expand_text_=false;
    auto source = _Include(engine_->GetSource());
    if (bError_) return false;
    engine_->root_digest = root;
    if(cache_!=NULL)engine_->bindings=registry_;
    if(!manifest_hit_) engine_->SetSource(std::move(source));
    if(!_CreateEngine()){
      // Missing or corrupt IR: reconstruct from the verified root and VFS.
      dependency_hash_=root;
      manifest_hit_=false;
      expand_text_=true;
      source=_Include(engine_->GetSource());
      if (bError_) return false;
      engine_->SetSource(std::move(source));
      if (!_CreateEngine()) return fail(L"Cannot compile " + engine_->GetPath());
    }
		engine_->manifest=manifest_hit_;
    if (engine_->GetEngine()->get_error()) {
			_RaiseErrorFromEngine();
			return false;
		}
		if (cache_ != NULL && engine_->GetPath().size() != 0) {
			cache_->AddCache(engine_->GetPath(), engine_);
		}
	}

    delete machine_;
	machine_ = new script_machine(engine_->GetEngine().GetPointer());
	if (machine_->get_error()) {
		_RaiseErrorFromMachine();
		return false;
	}
	machine_->data = this;
	return true;
}

bool ScriptClientBase::Run()
{
	if (bError_ || !machine_)
		return false;
	machine_->run();
	if (machine_->get_error()) {
		_RaiseErrorFromMachine();
		return false;
	}
	return true;
}

bool ScriptClientBase::Run(std::string target)
{
	if (bError_ || !machine_)
		return false;
	if (!machine_->has_event(target)) {
		std::wstring error;
		error += StringUtility::FormatToWide("@ not found[%s]", target.c_str());
		error += StringUtility::FormatToWide("(イベントが存在しません[%s])", target.c_str());
		_RaiseError(0, error);
		return false;
	}

	if (!Run()) return false;
	machine_->call(target);
	if (machine_->get_error()) {
		_RaiseErrorFromMachine();
		return false;
	}
	return true;
}
bool ScriptClientBase::IsEventExists(std::string name)
{
	if (bError_ || !machine_)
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
bool ScriptClientBase::SetArgumentValue(value v, int index)
{
    if (index < 0 || index == INT_MAX) return false;
    std::lock_guard guard(argument_lock_); v.publish();
    arguments_[index]=std::move(v);argument_count_=std::max(argument_count_,index+1);
    return true;
}
value ScriptClientBase::CreateRealValue(double r)
{
    return value(&gstd::real_descriptor,r);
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
value ScriptClientBase::CreateRealArrayValue(std::span<double const> list)
{
	script_type_manager* typeManager = machine_->get_engine()->get_type_manager();
    // The historical empty result carries the empty-string descriptor.
    auto* type=list.empty()?typeManager->get_string_type():typeManager->get_array_type(typeManager->get_real_type());
    if(list.size()==2)return machine_->coordinates_.pair(type,list[0],list[1]);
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
		res.append(typeManager->get_array_type(typeManager->get_string_type()), value(typeManager->get_string_type(), list[iData]));
	}

	return res;
}
value ScriptClientBase::CreateValueArrayValue(std::vector<value>& list)
{
	script_type_manager* typeManager = GetEngine()->GetEngine().GetPointer()->get_type_manager();
	value res(typeManager->get_string_type(), std::wstring());
	auto* type = typeManager->get_array_type(typeManager->get_real_type());
	for (auto const& data : list) res.append(type, data);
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
bool ScriptClientBase::CheckRunInMainThread(){
    if(mainThreadID_==-1 || DWORD(mainThreadID_)==GetCurrentThreadId())return true;
    machine_->raise_error(L"This function can call in main thread only.\r\n(メインスレッド以外では実行できません。)");
    return false;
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
auto ScriptClientBase::Func_GetScriptArgument(double raw) -> value {
  std::lock_guard guard(argument_lock_);
  if (!(raw >= 0 && raw < argument_count_)) { RaiseError(L"Invalid script argument index."); return {}; }
  auto it = arguments_.find(int(raw));
  return it == arguments_.end() ? value{} : it->second;
}

auto ScriptClientBase::Func_GetScriptArgumentCount() -> int {
  std::lock_guard guard(argument_lock_);
  return argument_count_;
}

auto ScriptClientBase::Func_SetScriptResult(value const& result) -> void {
  result.publish();
  valueRes_ = result;
}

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

auto ScriptClientBase::Func_Min(double x, double y) -> double {
  return evaluate(NumericBinding::min, x, y);
}

auto ScriptClientBase::Func_Max(double x, double y) -> double {
  return evaluate(NumericBinding::max, x, y);
}

auto ScriptClientBase::Func_Log(double x) -> double {
  return evaluate(NumericBinding::log, x, 0.);
}

auto ScriptClientBase::Func_Log10(double x) -> double {
  return evaluate(NumericBinding::log10, x, 0.);
}

auto ScriptClientBase::Func_Cos(double x) -> double {
  return evaluate(NumericBinding::cos, x, 0.);
}

auto ScriptClientBase::Func_Sin(double x) -> double {
  return evaluate(NumericBinding::sin, x, 0.);
}

auto ScriptClientBase::Func_Tan(double x) -> double {
  return evaluate(NumericBinding::tan, x, 0.);
}

auto ScriptClientBase::Func_Acos(double x) -> double {
  return evaluate(NumericBinding::acos, x, 0.);
}

auto ScriptClientBase::Func_Asin(double x) -> double {
  return evaluate(NumericBinding::asin, x, 0.);
}

auto ScriptClientBase::Func_Atan(double x) -> double {
  return evaluate(NumericBinding::atan, x, 0.);
}

auto ScriptClientBase::Func_Atan2(double x, double y) -> double {
  return evaluate(NumericBinding::atan2, x, y);
}

auto ScriptClientBase::Func_Rand(double low, double high) -> double {
  if (!CheckRunInMainThread()) return 0.;
  return mt_->GetReal(low, high);
}

auto ScriptClientBase::Func_ToString(script_machine& vm, value const& input) -> ScriptString {
  auto* type = vm.get_engine()->get_string_type();
  auto const points = input.points();
  if (input.get_type() == type && !points.empty() && std::ranges::all_of(points, engine::text::scalar)) return {input};
  return {value(type, input.as_string())};
}

auto ScriptClientBase::Func_IntToString(int number) -> std::wstring {
  return StringUtility::Format(L"%d", number);
}

auto ScriptClientBase::Func_ItoA(int number) -> std::wstring {
  return StringUtility::Format(L"%d", number);
}

auto ScriptClientBase::Func_RtoA(double number) -> std::wstring {
  return StringUtility::Format(L"%f", number);
}

auto ScriptClientBase::Func_RtoS(std::wstring format, double num) -> std::wstring {
	std::string res = "";
	std::string fmtV = to_mbcs(format);

	bool bF = false;
	int countIS = 0;
	int countI0 = 0;
	int countF = 0;

	for (int iCh = 0; iCh < fmtV.size(); iCh++) {
		char ch = fmtV[iCh];
		if (IsDBCSLeadByte(ch))
			return L"error format";

		if (ch == '#')
			countIS++;
		else if (ch == '.' && bF)
			return L"error format";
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

	return to_wide(res);
}

auto ScriptClientBase::Func_VtoS(std::wstring format, value const& input) -> std::wstring {
	std::string res = "";
	std::string fmtV = to_mbcs(format);

	int countIS = 0;
	int countI0 = 0;
	int countF = 0;

	int advance = 0; //0:-, 1:0, 2:num, 3:[d,s,f], 4:., 5:num
	for (int iCh = 0; iCh < fmtV.size(); iCh++) {
		char ch = fmtV[iCh];
		if (IsDBCSLeadByte(ch))
			return L"error format";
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
			return L"error format";
	}

	fmtV = std::string("%") + fmtV;
	char* fmt = (char*)fmtV.c_str();
	if (strstr(fmt, "d") != NULL)
		res = StringUtility::Format(fmt, (int)input.as_real());
	else if (strstr(fmt, "f") != NULL)
		res = StringUtility::Format(fmt, static_cast<double>(input.as_real()));
	else if (strstr(fmt, "s") != NULL)
		res = StringUtility::Format(fmt, to_mbcs(input.as_string()).c_str());

	return to_wide(res);
}

auto ScriptClientBase::Func_AtoI(std::wstring text) -> int {
  return StringUtility::ToInteger(text);
}

auto ScriptClientBase::Func_AtoR(std::wstring text) -> double {
  return StringUtility::ToDouble(text);
}

auto ScriptClientBase::Func_TrimString(std::wstring text) -> std::wstring {
  return StringUtility::Trim(text);
}

auto ScriptClientBase::Func_SplitString(std::wstring text, std::wstring delimiter) -> std::vector<std::wstring> {
  return StringUtility::Split(std::move(text), std::move(delimiter));
}

auto ScriptClientBase::Func_GetModuleDirectory() -> std::wstring {
  return PathProperty::GetModuleDirectory();
}

auto ScriptClientBase::Func_GetMainScriptDirectory() -> std::wstring {
  return PathProperty::GetFileDirectory(GetEngine()->GetPath());
}

auto ScriptClientBase::Func_GetCurrentScriptDirectory(script_machine& vm) -> ScriptString {
  auto& cache = directory_cache_;
  auto const line = vm.get_current_line();
  auto* map = engine_->LineMap();
  if (map == cache.map.GetPointer() && line >= cache.first && line <= cache.last)
    return {cache.directory};

  auto const entry = map->GetEntry(line);
  value directory(vm.get_engine()->get_string_type(), PathProperty::GetFileDirectory(profile_.semantics.current_dir==::engine::script::CurrentDirMode::root_script ? engine_->GetPath() : entry.path_));
  directory.publish();
  cache = {engine_->GetScriptFileLineMap(), entry.lineStart_, entry.lineEnd_, std::move(directory)};
  return {cache.directory};
}

auto ScriptClientBase::Func_GetFileDirectory(std::wstring path) -> std::wstring {
  return PathProperty::GetFileDirectory(path);
}

auto ScriptClientBase::Func_GetFilePathList(std::wstring path) -> std::vector<std::wstring> {
  return File::GetFilePathList(PathProperty::GetFileDirectory(path));
}

auto ScriptClientBase::Func_GetDirectoryList(std::wstring path) -> std::vector<std::wstring> {
  return File::GetDirectoryPathList(PathProperty::GetFileDirectory(path));
}

auto ScriptClientBase::Func_GetCurrentDateTimeS() -> std::wstring {
  SYSTEMTIME date;
  GetLocalTime(&date);
  return StringUtility::Format(L"%04d%02d%02d%02d%02d%02d",
    date.wYear, date.wMonth, date.wDay, date.wHour, date.wMinute, date.wSecond);
}

auto ScriptClientBase::Func_WriteLog(std::wstring message) -> void {
  Logger::WriteScript(message);
}

auto ScriptClientBase::Func_RaiseError(std::wstring message) -> void {
  RaiseError(message);
}

auto ScriptClientBase::Func_SetDefaultCommonDataArea(std::wstring area) -> void {
  commonDataManager_->SetDefaultAreaName(to_mbcs(area));
}

auto ScriptClientBase::Func_SetCommonData(script_machine& vm, value const& key, value const& input) -> void {
  commonDataManager_->access<false, true>(vm, nullptr, key, input);
}

auto ScriptClientBase::Func_GetCommonData(script_machine& vm, value const& key, value const& input) -> value {
  return commonDataManager_->access<false, false>(vm, nullptr, key, input);
}

auto ScriptClientBase::Func_ClearCommonData() -> void {
  auto& manager = *GetCommonDataManager();
  Lock guard(manager.GetLock());
  if (auto* data = manager.Default()) data->Clear();
}

auto ScriptClientBase::Func_DeleteCommonData(value const& key) -> void {
  auto& manager = *GetCommonDataManager();
  Lock guard(manager.GetLock());
  if (auto* data = manager.Default()) data->DeleteValue(manager.Intern(key));
}

auto ScriptClientBase::Func_SetAreaCommonData(script_machine& vm, value const& area, value const& key, value const& input) -> void {
  commonDataManager_->access<true, true>(vm, &area, key, input);
}

auto ScriptClientBase::Func_GetAreaCommonData(script_machine& vm, value const& area, value const& key, value const& input) -> value {
  return commonDataManager_->access<true, false>(vm, &area, key, input);
}

auto ScriptClientBase::Func_ClearAreaCommonData(std::wstring area) -> void {
  auto data = commonDataManager_->GetData(to_mbcs(area));
  if (data != NULL) data->Clear();
}

auto ScriptClientBase::Func_DeleteAreaCommonData(std::wstring area, value const& key) -> void {
  auto data = commonDataManager_->GetData(to_mbcs(area));
  if (data != NULL) data->DeleteValue(to_mbcs(key.as_string()));
}

auto ScriptClientBase::Func_CreateCommonDataArea(std::wstring area) -> void {
  commonDataManager_->CreateArea(to_mbcs(area));
}

auto ScriptClientBase::Func_CopyCommonDataArea(std::wstring dst, std::wstring src) -> void {
  commonDataManager_->CopyArea(to_mbcs(dst), to_mbcs(src));
}

auto ScriptClientBase::Func_IsCommonDataAreaExists(std::wstring area) -> bool {
  return commonDataManager_->IsExists(to_mbcs(area));
}

auto ScriptClientBase::Func_GetCommonDataAreaKeyList() -> std::vector<std::string> {
  return commonDataManager_->GetKeyList();
}

auto ScriptClientBase::Func_GetCommonDataValueKeyList(std::wstring area) -> std::vector<std::string> {
  auto data = commonDataManager_->GetData(to_mbcs(area));
  return data != NULL ? data->GetKeyList() : std::vector<std::string>{};
}

template<bool named, bool write>
auto ScriptCommonDataManager::access(script_machine& vm, value const* area, value const& key, value const& input) -> value {
    std::optional<Lock> guard;
    if (!ExclusiveMainThread()) guard.emplace(*lock_);
    auto& fc = vm.data_field_site();
    auto const epoch = StructureEpoch();
    auto* slot = fc.slot;
    std::optional<Lock> other;
    if (!fc.matches(area, key, epoch, &GetLock())) {
        auto& sites = vm.data_sites();
        auto* data = named ? Borrow(Cached(sites[0], *area)) : Default();
        fc.slot = nullptr;
        if (!data) return write ? value{} : input;
        // A replay area may be independently modified under its own gate.
        if (data->gate_ != lock_) other.emplace(*data->gate_);
        slot = data->fields_.locate(Cached(sites[named ? 1 : 0], key), write);
        if (!slot) return input;
        if (!other) {
            if constexpr (named) fc.area_held = *area;
            fc.key_held = key;
            fc.epoch = epoch;
            fc.owner_gate = &GetLock();
            fc.gate_pin = lock_;
            fc.slot = slot;
        }
    }
    if constexpr (write) {
        if (!slot->shares(input)) {
            input.publish();
            *slot = input;
        }
        return {};
    }
    return *slot;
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
bool ScriptFileLineMap::AddEntry(std::wstring path, int lineAdd, int lineCount)
{
	Entry entryNew;
	entryNew.path_ = path;
	entryNew.lineStartOriginal_ = 1;
	entryNew.lineEndOriginal_ = lineCount;
	entryNew.lineStart_ = lineAdd;
	entryNew.lineEnd_ = entryNew.lineStart_ + lineCount - 1;
	if (listEntry_.size() == 0) {
		listEntry_.push_back(entryNew);
		return true;
	}

	// Replace exactly one directive line, preserving both sides' original coordinates.
	auto it = listEntry_.begin();
	while (it != listEntry_.end() && it->lineEnd_ < lineAdd) ++it;
	if (it == listEntry_.end() || it->lineStart_ > lineAdd) return false;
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
    return true;
}
ScriptFileLineMap::Entry ScriptFileLineMap::GetEntry(int line)
{
	Entry res{};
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
ScriptCommonDataManager::ScriptCommonDataManager(DWORD main_thread_id) : main_thread_id_(main_thread_id)
{
    lock_->epoch = &structure_epoch_;
	nameAreaDefailt_ = "";
	CreateArea("");
}
ScriptCommonDataManager::~ScriptCommonDataManager()
{
    Lock guard(*lock_);
    lock_->epoch = nullptr;
}
void ScriptCommonDataManager::Clear()
{ Lock guard(*lock_);
	default_=nullptr;
    areas_.clear();
    names_.clear();
    lock_->invalidate();
}
bool ScriptCommonDataManager::IsExists(std::string name)
{ Lock guard(*lock_);
	return areas_.find(name)!=nullptr;
}
void ScriptCommonDataManager::CreateArea(std::string name)
{ Lock guard(*lock_);
	if (areas_.find(name))
		return;
	areas_[name] = new ScriptCommonData(lock_);
}
void ScriptCommonDataManager::CopyArea(std::string nameDest, std::string nameSrc)
{ Lock guard(*lock_);
	auto* src=areas_.find(nameSrc);
    if(!src)return;
	gstd::ref_count_ptr<ScriptCommonData> dataDest = new ScriptCommonData(lock_);
	dataDest->Copy(*src);
	areas_[nameDest] = dataDest;
    lock_->invalidate();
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
  auto hint=key.hint();
  auto const& cached=names_.intern(text,hint,[&]{return to_mbcs(key.as_string());});
  if(hint!=cached.slot)key.remember(static_cast<std::uint32_t>(cached.slot));
  return cached;
}
gstd::ref_count_ptr<ScriptCommonData> ScriptCommonDataManager::GetData(std::string const& name)
{ Lock guard(*lock_);
 auto* ref=areas_.find(name);
 return ref?*ref:gstd::ref_count_ptr<ScriptCommonData>{};
}
void ScriptCommonDataManager::SetData(std::string name, gstd::ref_count_ptr<ScriptCommonData> commonData)
{ Lock guard(*lock_);
	areas_[name] = commonData;
    lock_->invalidate();
}
std::vector<std::string> ScriptCommonDataManager::GetKeyList(){ Lock guard(*lock_);return areas_.keys();}

value ScriptCommonData::GetValue(std::string const& name,value const& fallback){ Lock guard(*gate_);
    auto* item=fields_.find(name);
    return item?*item:fallback;
}
void ScriptCommonData::SetValue(std::string name,value v){ Lock guard(*gate_);v.publish();fields_[name]=std::move(v);}
void ScriptCommonData::DeleteValue(std::string name) {
    Lock guard(*gate_);
    if (!fields_.find(name)) return;
    fields_.erase(name);
    gate_->invalidate();
}
void ScriptCommonData::Copy(gstd::ref_count_ptr<ScriptCommonData> src){
    if(!src.GetPointer()||src.GetPointer()==this)return;
    auto copy=[&]{Lock read(*src->gate_);return src->fields_.rows();}();
    Lock write(*gate_);
    for(auto& pair:copy)pair.second.publish();
    fields_.replace(std::move(copy));
    gate_->invalidate();
}
std::vector<std::string> ScriptCommonData::GetKeyList(){ Lock guard(*gate_);return fields_.keys();}
bool ScriptCommonData::ReadRecord(gstd::RecordBuffer& record, bool replay)
{ Lock guard(*gate_);
	engine::world::Slots<value>::Map values;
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
		item.publish();values[key] = item;
	}
	fields_.replace(std::move(values));
    gate_->invalidate();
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
	bool hasChar = false;
	for (int i = 0; i < count; ++i) {
		auto item = _ReadRecord(buffer, depth + 1);
		if (!item.has_data()) return {};
		if (item.get_type() == types->get_char_type()) {
			if (array.has_data()) return {};
			hasChar = true;
			units += static_cast<wchar_t>(item.as_char());
		} else {
			if (hasChar) return {};
			array.append(types->get_array_type(item.get_type()), item);
		}
	}
	// No element type is stored for empty arrays. Keep a real, zero-length value.
	if (hasChar || !array.has_data()) {
		std::wstring sanitized;
		sanitized.reserve(units.size());
		std::wstring_view view(units);
		while (!view.empty()) engine::text::append_point(sanitized, engine::text::take_point(view));
		return value(types->get_array_type(types->get_char_type()), sanitized);
	}
	return array;
}
bool ScriptCommonData::WriteRecord(gstd::RecordBuffer& record)
{ Lock guard(*gate_);
    for(auto const& [key,item]:fields_.rows()){
        gstd::value comVal=item;
		gstd::ByteBuffer buffer;
		if (!_WriteRecord(buffer, comVal)) return false;
		auto keyValSize = std::string(key.c_str()) + "_size";
		int valSize = buffer.GetSize();
		record.SetRecordAsInteger(keyValSize, valSize);
		record.SetRecord(key, buffer.GetPointer(), valSize);
	}
    return true;
}
bool ScriptCommonData::_WriteRecord(gstd::ByteBuffer& buffer, gstd::value& comValue)
{
	if (!comValue.has_data()) return false;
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
			return true;
		}
		int arrayLength = comValue.length_as_array();
		buffer.WriteInteger(arrayLength);

		for (int iArray = 0; iArray < arrayLength; iArray++) {
			value arrayValue = comValue.index_as_array(iArray);
			if (!_WriteRecord(buffer, arrayValue)) return false;
		}
	}
    return true;
}
