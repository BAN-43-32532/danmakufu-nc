#include <atomic>
#include <thread>
#include <memory>
#include <utility>
#include "CacheAction.hpp"
#include <array>
#include <cstdio>
#include <windows.h>

namespace {

auto root() -> std::wstring {
    std::wstring path(32768, L'\0');
    auto const n=GetModuleFileNameW(nullptr,path.data(),DWORD(path.size()));
    if (!n || n >= path.size()) return {};
    path.resize(n);
    auto const slash=path.find_last_of(L"\\/");
    if (slash==std::wstring::npos) return {};
    path.resize(slash+1);
    return path;
}

bool recognized(std::wstring_view name, bool shader) {
    auto const dot=name.rfind(L'.');
    if (dot==name.npos || !dot) return false;
    auto const suffix=name.substr(dot);
    name=name.substr(0,dot);
    if (!shader) {
        return (suffix==L".seq" || suffix==L".src" || suffix==L".ir" || suffix==L".sse2" || suffix==L".avx2") &&
            name.find_first_not_of(L"0123456789")==name.npos;
    }
    if (suffix!=L".bin") return false;
    if(name.starts_with(L"dxbc-")) name.remove_prefix(5);
    else if(name.starts_with(L"spv-")) name.remove_prefix(4);
    else return false;
    return name.size()==16 && name.find_first_not_of(L"0123456789abcdef")==name.npos;
}

auto clear(std::wstring const& base) -> CacheResult {
    unsigned removed=0, failures=0;
    unsigned long long bytes=0;
    for (bool shader : {false,true}) {
        auto dir=base+(shader ? L"dnh_shader_cache" : L"dnh_script_cache");
        auto attrs=GetFileAttributesW(dir.c_str());
        if (attrs==INVALID_FILE_ATTRIBUTES && GetLastError()==ERROR_FILE_NOT_FOUND) continue;
        if (attrs==INVALID_FILE_ATTRIBUTES || (attrs&FILE_ATTRIBUTE_REPARSE_POINT) || !(attrs&FILE_ATTRIBUTE_DIRECTORY)) {
            ++failures;
            continue;
        }
        // Pin the directory against renames. Never traverse subdirectories or links.
        HANDLE pin=CreateFileW(dir.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,
            OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        BY_HANDLE_FILE_INFORMATION info{};
        if (pin==INVALID_HANDLE_VALUE || !GetFileInformationByHandle(pin,&info) ||
            (info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)) {
            if (pin!=INVALID_HANDLE_VALUE) CloseHandle(pin);
            ++failures;
            continue;
        }
        WIN32_FIND_DATAW item{};
        auto find=FindFirstFileW((dir+L"\\*").c_str(),&item);
        bool keep=false;
        if (find!=INVALID_HANDLE_VALUE) {
            do {
                std::wstring_view name=item.cFileName;
                if(name==L"." || name==L"..") continue;
                if ((item.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)) || !recognized(name,shader)) {
                    keep=true;
                    continue;
                }
                if (DeleteFileW((dir+L"\\"+item.cFileName).c_str())) {
                    ++removed;
                    bytes+=(static_cast<unsigned long long>(item.nFileSizeHigh)<<32)+item.nFileSizeLow;
                } else ++failures;
            } while (FindNextFileW(find,&item));
            if (GetLastError()!=ERROR_NO_MORE_FILES) ++failures;
            FindClose(find);
        } else if(GetLastError()!=ERROR_FILE_NOT_FOUND) ++failures;
        CloseHandle(pin);
        if (!keep && !RemoveDirectoryW(dir.c_str()) && GetLastError()!=ERROR_DIR_NOT_EMPTY) ++failures;
    }
    return {!failures,L"清除 " + std::to_wstring(removed)+L" 个缓存文件，释放 "+std::to_wstring(bytes)+L" 字节，失败 "+std::to_wstring(failures)};
}

struct Handle {
    HANDLE h{};
    ~Handle(){if(h && h!=INVALID_HANDLE_VALUE) CloseHandle(h);}
};
}

CacheResult cache_action(bool compile) {
    const CacheResult error{false,L"缓存操作失败，请检查执行器和缓存目录。"};
    auto dir=root();
    if (dir.empty()) return error;
    if (!compile) return clear(dir);
    auto exe=dir+L"dnh_woo2.exe";
    std::wstring args=L"\""+exe+L"\" --precompile . --simd=auto";
    SECURITY_ATTRIBUTES sa{sizeof(sa),nullptr,TRUE};
    Handle input,output;
    if(!CreatePipe(&input.h,&output.h,&sa,0) || !SetHandleInformation(input.h,HANDLE_FLAG_INHERIT,0)) return error;
    Handle null{CreateFileW(L"NUL",GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,&sa,OPEN_EXISTING,0,nullptr)};
    if(null.h==INVALID_HANDLE_VALUE) return error;
    STARTUPINFOW startup{sizeof(startup)};
    startup.dwFlags=STARTF_USESTDHANDLES;
    startup.hStdOutput=output.h;
    startup.hStdInput=startup.hStdError=null.h;
    PROCESS_INFORMATION pi{};
    if(!CreateProcessW(exe.c_str(),args.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW,nullptr,dir.c_str(),&startup,&pi)) return error;
    Handle process{pi.hProcess},thread{pi.hThread};
    CloseHandle(output.h);
    output.h=nullptr;
    std::string text;
    char buffer[1024];
    DWORD n=0,code=1;
    while(ReadFile(input.h,buffer,sizeof buffer,&n,nullptr)&&n) text.append(buffer,n);
    if(WaitForSingleObject(process.h,INFINITE)!=WAIT_OBJECT_0 || !GetExitCodeProcess(process.h,&code)) return error;
    unsigned scripts{},shaders{},fragments{},traces{},built{},loaded{},failed{};
    auto offset=text.rfind("precompile scripts=");
    if(offset==text.npos || std::sscanf(text.c_str()+offset,
      "precompile scripts=%u shaders=%u fragments=%u traces=%u compiled=%u loaded=%u failures=%u",
      &scripts,&shaders,&fragments,&traces,&built,&loaded,&failed)!=7) return error;
    return {code==0,(code ? std::wstring(L"预编译失败") : std::wstring(L"预编译完成"))+
        L"  脚本 "+std::to_wstring(scripts)+L"  着色器 "+std::to_wstring(shaders)+
        L"  原生映像 "+std::to_wstring(built+loaded)+L"  失败 "+std::to_wstring(failed)};
}

struct CacheJob::State {
    CacheResult result;
    std::atomic<bool> ready{};
    std::jthread worker;
    explicit State(bool compile): worker([this,compile]{
        try {result=cache_action(compile);}
        catch (...) { result.success=false; }
        ready.store(true,std::memory_order_release);
    }) {}
};
CacheJob::~CacheJob() { delete state_; }
void CacheJob::start(bool compile) {
    if (!busy()) state_=new State(compile);
}
bool CacheJob::poll(CacheResult& out) {
    if (!busy() || !state_->ready.load(std::memory_order_acquire)) return false;
    std::unique_ptr<State> complete(std::exchange(state_,nullptr));
    out=std::move(complete->result);
    if(out.status.empty())out.status=L"缓存操作失败。";
    return true;
}
