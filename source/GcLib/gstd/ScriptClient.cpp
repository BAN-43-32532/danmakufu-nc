#include "ScriptClient.hpp"
import std;
import dnc.engine.runtime.script_host;
#include "FrameProfile.hpp"
#include "Order.hpp"
#include "File.hpp"
#include "Logger.hpp"

#include "EngineServices.hpp"
import dnc.engine.math;
import dnc.engine.unicode;
namespace gstd {
double evaluate(NumericBinding id,double x,double y){return engine::script::evaluate_numeric(id,x,y);}
engine::runtime::ClientServices client_services(){
 auto* files = FileManager::GetBase();
 using Profile = woo::Profile;
 return {[](int type,std::size_t count){woo::Order::mark(woo::Order::event,type,count);}, [](std::wstring const& message){Logger::WriteError(message);}, files?&files->host():nullptr,script_hooks(),woo::Order::clock_seed(timeGetTime()),
 [](std::uint32_t word){woo::Order::mark(woo::Order::random,word);},
 [](std::wstring const& text){Logger::WriteScript(text);},
 [](bool compile)->std::uint8_t{
    auto* p=Profile::get();
    if(!p)return 0;
    auto previous=static_cast<std::uint8_t>(p->active);
    p->enter(compile?Profile::compile:Profile::preprocess);
    return previous;
 },
 [](std::uint8_t previous){ if(auto* p=Profile::get())p->enter(static_cast<Profile::Phase>(previous)); },[](std::wstring const& message){ Logger::WriteWarn(message); }};
}
}
