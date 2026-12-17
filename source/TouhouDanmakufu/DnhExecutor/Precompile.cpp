#include <algorithm>
#include <filesystem>
#include <memory>
#include <set>
#include "GcLibImpl.hpp"
#include "../Common/StgStageScript.hpp"
#include "../Common/StgPackageScript.hpp"
#include "../../GcLib/gstd/EngineServices.hpp"
#include "../Common/StgSystem.hpp"
import dnh.engine.unicode;
import dnh.engine.vfs;
import dnh.engine.shader;

namespace {
namespace fs = std::filesystem;
using namespace engine::script;

struct Compiler {
  Runtime runtime{{},PathProperty::GetModuleDirectory()+L"dnh_script_cache"};
  gstd::script_engine::Installation install{runtime};
  gstd::FileManager files;
  engine::shader::Cache cache{PathProperty::GetModuleDirectory()+L"dnh_shader_cache"};
  std::set<fs::path> paths;
  unsigned scripts{}, shaders{}, fragments{}, failed{}, traces{}, loaded{}, built{};
  bool both{};

  void add(fs::path const& root,fs::path const& path) {
    auto const ext=path.extension();
    if(ext==L".dat"){
      auto archive=engine::vfs::index_archive(path.wstring());
      if(!archive||!files.AddArchiveFile(path.wstring()))return;
      for(auto const& entry:*archive){
        auto relative=(fs::path(entry.directory)/entry.name).lexically_normal();
        if(!relative.empty()&&!relative.has_root_path()&&*relative.begin()!=L"..")paths.emplace(root/relative);
      }
    }else paths.insert(path);
  }

  bool shader(std::string const& source) {
    auto program=cache.compile(source);
    if(!program)return false;
    for(auto const& technique:program->techniques)
      for(auto const& pass:technique.passes)
        for(auto* code:{&pass.vertex,&pass.pixel})
          if(!code->empty()&&!cache.translate_dxbc(*code))return false;
    ++shaders;
    return true;
  }

  template<class Script>
  void compile(std::wstring const& path) {
    Script unit(nullptr);
    unit.SetSourceFromFile(path);
    unit.Compile();
    auto const info=unit.GetEngine()->GetEngine()->native_stats();
    traces+=info.traces;
    built+=info.compiled;
    loaded+=info.loaded;
  }

  // Multiple binding sets share the same grammar. An entry without a
  // declared type may be loaded by a package, a stage, or a child manager.
  // Try their real registries, without ever starting a VM or running @Loading.
  template<class Script>
  bool accepts(std::wstring const& path) {
    try {
      compile<Script>(path);
      return true;
    } catch(gstd::ScriptException&) {
      return false;
    }
  }

  static bool entry(std::wstring_view text) {
    while(!text.empty()){
      if(text.starts_with(L"//")){
        auto const end=text.find_first_of(L"\r\n");
        if(end==text.npos)return false;
        text.remove_prefix(end);
      }else if(text.starts_with(L"/*")){
        auto const end=text.find(L"*/",2);
        if(end==text.npos)return false;
        text.remove_prefix(end+2);
      }else if(text.front()==L'"'||text.front()==L'\''){
        auto const quote=text.front();
        text.remove_prefix(1);
        while(!text.empty()){
          auto const c=text.front();
          text.remove_prefix(1);
          if(c==quote)break;
          if(c==L'\\'&&!text.empty())text.remove_prefix(1);
        }
      }else{
        if(text.starts_with(L"#TouhouDanmakufu")||text.starts_with(L"#東方弾幕風")
            ||text.starts_with(L"@MainLoop")||text.starts_with(L"@Initialize")||text.starts_with(L"@Loading"))return true;
        text.remove_prefix(1);
      }
    }
    return false;
  }

  bool process(fs::path const& path,bool single) {
    auto ext=path.extension().wstring();
    std::ranges::transform(ext,ext.begin(),[](wchar_t c){return static_cast<wchar_t>(std::towlower(c));});
    if(ext!=L".dnh"&&ext!=L".txt"&&ext!=L".fx"&&!single)return true;
    auto name=path.wstring();
    auto f=files.GetFileReader(name);
    if(f==NULL||!f->Open()||f->GetFileSize()<0)return false;
    std::vector<std::byte> bytes(f->GetFileSize());
    if(!bytes.empty()&&f->Read(bytes.data(),bytes.size())!=bytes.size())return false;
    auto decoded=engine::text::decode_text(bytes);
    if(!decoded)return ext==L".txt"&&!single;
    auto const& text=decoded->text;
    if(ext==L".fx"||(ext==L".txt"&&text.contains(L"technique")&&text.contains(L"compile "))){
      auto s=engine::text::to_utf8(text);
      return s&&shader(*s);
    }
    if(!single&&!entry(text)){
      ++fragments;
      return true;
    }
    // A header identifies the language environment. Headerless support
    // scripts have no declared registry. Try the actual loader contexts.
    auto info=ScriptInformation::CreateScriptInformation(name,true);
    auto const type=info!=NULL?info->GetType():ScriptInformation::TYPE_UNKNOWN;
    for(auto target:{Isa::sse2,Isa::avx2}){
      if(target==Isa::avx2&&!both)break;
      runtime.options.mode=Jit::offline;
      runtime.options.target=target;
      if(type==ScriptInformation::TYPE_PACKAGE) compile<StgPackageScript>(name);
      else if(type==ScriptInformation::TYPE_PLAYER) compile<StgStagePlayerScript>(name);
      else if(type!=ScriptInformation::TYPE_UNKNOWN) {
        compile<StgStageScript>(name);
        // A stage manager may instantiate a declared stage or single
        // encounter as a system-managed script, even on the loading thread.
        accepts<StgStageSystemScript>(name);
      }
      else {
        // A successful parse against the common subset does not identify
        // the eventual caller. Cache each compatible binding fingerprint.
        bool ok=accepts<StgStageScript>(name);
        ok=accepts<StgPackageScript>(name)||ok;
        ok=accepts<StgStageSystemScript>(name)||ok;
        ok=accepts<StgStageShotScript>(name)||ok;
        ok=accepts<StgStageItemScript>(name)||ok;
        ok=accepts<StgStagePlayerScript>(name)||ok;
        if(!ok)return false;
      }
    }
    ++scripts;
    return true;
  }
};
}

bool precompile(std::string_view input,bool both) {
  auto wide=engine::text::from_utf8(input);
  if(!wide||wide->empty())return false;
  auto target=fs::absolute(*wide).lexically_normal();
  Compiler batch;
  if(!batch.files.Initialize())return false;
  batch.both=both;
  bool const single=fs::is_regular_file(target);
  if(single)batch.add(target.parent_path(),target);
  else if(fs::is_directory(target)){
    for(auto const& f:fs::recursive_directory_iterator(target)){
      if(f.is_regular_file()&&!f.is_symlink())batch.add(target,f.path());
    }
  }else return false;
  for(auto const& file:batch.paths){
    bool ok=false;
    try{
      ok=batch.process(file,single&&target.extension()!=L".dat");
    }catch(gstd::wexception& e){
      std::fprintf(stderr,"compiler: %s\n",gstd::to_mbcs(e.what()).c_str());
    }
    if(!ok){
      ++batch.failed;
      std::fprintf(stderr,"precompile failed: %s\n",engine::text::to_utf8(file.wstring()).value_or("?").c_str());
    }
  }
  std::printf("precompile scripts=%u shaders=%u fragments=%u traces=%u compiled=%u loaded=%u failures=%u\n",
    batch.scripts,batch.shaders,batch.fragments,batch.traces,batch.built,batch.loaded,batch.failed);
  return batch.failed==0&&(batch.scripts||batch.shaders);
}
