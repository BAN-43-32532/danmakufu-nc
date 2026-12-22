#include "GstdUtility.hpp"
import std;
#include "Order.hpp"
#include "FrameProfile.hpp"
#include "Script.hpp"

import dnc.engine.stg.game;
namespace gstd {
auto script_hooks() noexcept -> ::engine::script::VmRuntimeHooks {
  using namespace ::engine::script;
  using Profile = woo::Profile;
  return {
    .object_leaf = engine::stg::game::object_leaf,
    .observer = {
      .order_active = []() noexcept { return woo::Order::active()!=nullptr; },
      .order_mark_task = [](std::size_t thread,std::size_t pc) noexcept {
        woo::Order::mark(woo::Order::task,thread,pc);
      },
      .profiling_active = []() noexcept { return Profile::get()!=nullptr; },
      .detail_enabled = []() noexcept { return Profile::detail_enabled.load(std::memory_order_relaxed); },
      .enter_phase = [](VmPhase phase) noexcept {
        auto* p=Profile::get();
        auto previous=static_cast<std::uint8_t>(p->active);
        p->enter(phase==VmPhase::cache?Profile::cache:Profile::vm_bytecode);
        return previous;
      },
      .leave_phase = [](std::uint8_t previous) noexcept {
        Profile::get()->enter(static_cast<Profile::Phase>(previous));
      },
      .startup = [](bool enter) noexcept {
        auto* p=Profile::get();
        if(enter)++p->startup_depth;
        else --p->startup_depth;
      },
      .cache_times = [](bool workers) noexcept -> std::array<double,16>* {
        auto* p=Profile::get();
        return p&&p->detail?(workers?&p->workers:&p->cache_times):nullptr;
      },
      .record_compile_stats = [](Program const& program,bool cached) noexcept {
        auto* p=Profile::get();
        p->typed+=program.inferred;
        p->expressions+=program.expressions;
        p->folded+=program.folded;
        p->cache_hits+=cached;
        ++p->programs;
      },
      .record_native = [](Counters info) noexcept {
        auto* p=Profile::get();
        p->native_traces+=info.traces;
        p->native_loaded+=info.loaded;
      },
      .begin_binding = []() noexcept {
        auto* p=Profile::get();
        auto previous=static_cast<std::uint8_t>(p->active);
        p->begin_binding();
        return previous;
      },
      .end_binding = [](std::string const* name,std::uint8_t previous) noexcept {
        auto* p=Profile::get();
        if(p->detail){
          if(name)p->charge(*name);
          else p->nesting.pop_back();
        }
        p->enter(static_cast<Profile::Phase>(previous));
      },
      .begin_dispatch = []() noexcept -> std::int64_t {
        auto* p=Profile::get();
        return p->op_detail?p->vm_clock():0;
      },
      .end_dispatch = [](unsigned op,std::int64_t start) noexcept {
        auto* p=Profile::get();
        if(!p->op_detail)return;
        auto elapsed=p->vm_clock()-start;
        ++p->visits[op];
        p->elapsed[op]+=elapsed;
        p->accounted+=elapsed;
      },
      .native_step = [](unsigned op) noexcept {
        if(auto* p=Profile::get();p->op_detail)++p->native_steps[op];
      },
      .native_hit = [](unsigned count) noexcept {
        auto* p=Profile::get();
        ++p->native_hits;
        p->native_turns+=count;
      },
    }
  };
}
}
