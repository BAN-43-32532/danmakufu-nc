#pragma once
#include <windows.h>

namespace woo {
// Main-thread inclusive scopes with nested time charged only to the innermost phase.
struct Profile {
  enum Phase {
    other,
    vm_bytecode,
    binding_startup,
    binding_frame,
    preprocess,
    compile,
    cache,
    objects,
    collisions,
    rendering,
    count
  };

  using Clock         = std::chrono::steady_clock;
  // Raw QPC ticks avoid re-querying the frequency and converting to ns on
  // every binding transition. A comparison run can use the old clock.
  bool         legacy = std::getenv("DNH_PROFILE_STEADY") != nullptr;
  std::int64_t last{}, ticks[count]{};
  double tick_ms{};
  std::int64_t slot_ticks{}, wait_ticks{}, drain_ticks{};
  Phase        active = other;

  std::int64_t sample() const {
    if (legacy) return Clock::now().time_since_epoch().count();
    LARGE_INTEGER q;
    QueryPerformanceCounter(&q);
    return q.QuadPart;
  }

  std::array<std::uint64_t,256> slowTypes{};
  std::uint64_t                       moved{}, deferred{}, passive{}, motionFallback{}, parallel{}, candidates{}, batches{}, sorted{};
  static inline thread_local Profile* current{};
  static inline std::atomic<unsigned> observers{};
  static Profile* get() noexcept {
    if(observers.load(std::memory_order_relaxed)) [[unlikely]] return current;
    return nullptr;
  }

  unsigned startup_depth{}, native_hits{}, native_turns{}, native_loaded{}, native_traces{};
  std::atomic<unsigned> native_compiled{};
  std::uint64_t                 typed{}, expressions{}, folded{}, cache_hits{}, programs{};
  bool                          detail = std::getenv("DNH_PROFILE_BINDINGS") != nullptr;
  struct Stat { double ms{}; unsigned long long calls{}; };
  std::map<std::string,Stat> bindings[2];
  static inline std::atomic<bool> detail_enabled{};
  std::array<double,16> cache_times{},workers{};
  enum Component { device, shader, audio, submit, readback, write_bmp, component_count };
  double parts[component_count]{};
  Component part=component_count;
  std::int64_t part_started{};

  struct BindingSample { Phase phase; std::int64_t elapsed{}; };
  std::vector<BindingSample> nesting;
  void charge(std::string const& name) {
    enter(active);
    auto const row=nesting.back();
    nesting.pop_back();
    auto& item=bindings[row.phase==binding_frame][name];
    item.ms+=double(row.elapsed)*tick_ms;
    ++item.calls;
  }
  void begin_binding() {
    auto phase=startup_depth ? binding_startup : binding_frame;
    enter(phase);
    if(detail) nesting.push_back({phase});
  }
  void switch_part(Component next) {
    auto now=sample();
    if(part!=component_count) parts[part]+=(now-part_started)*tick_ms;
    part_started=now;
    part=next;
  }
  void report_detail() const {
    for (int group : {0,1}) {
      auto const& rows=bindings[group];
      unsigned long long n=0;
      double all=0;
      std::vector<decltype(rows.begin())> order;
      for(auto it=rows.begin();it!=rows.end();++it){
        n+=it->second.calls;
        all+=it->second.ms;
        order.push_back(it);
      }
      std::sort(order.begin(),order.end(),[](auto a,auto b){ return a->second.ms>b->second.ms; });
      unsigned rank=0;
      for(auto it:order) {
        auto const& [name,x]=*it;
        std::fprintf(stderr,"binding_%s rank=%u ms=%.5f calls=%llu time_pct=%.3f calls_pct=%.3f %s\n",
          group?"runtime":"startup",++rank,x.ms,x.calls,all?100*x.ms/all:0.,100.*x.calls/n,name.c_str());
      }
    }
    std::fprintf(stderr,"cache_workers hits=%.0f file=%.4f hash=%.4f auth=%.4f decode=%.4f native=%.4f install=%.4f unwind=%.4f sites=%.4f\n",
      workers[15],workers[0],workers[1],workers[2],workers[3],workers[4],workers[5]-workers[6],workers[6],workers[11]);
    auto const& t=cache_times;
    double total=ticks[cache]*tick_ms;
    double accounted=0;
    for(auto n:t)accounted+=n;
    // install encloses RtlAddFunctionTable. The outer QPC charge covers
    // open misses, dispatch and temporary storage destruction as well.
    std::fprintf(stderr,"cache_detail file=%.4f hash=%.4f auth=%.4f decode=%.4f native=%.4f install=%.4f unwind=%.4f includes=%.4f link=%.4f annotate=%.4f lower=%.4f sites=%.4f registry=%.4f lines=%.4f store=%.4f lookup=%.4f scope=%.4f\n",
      t[0],t[1],t[2],t[3],t[4],t[5]-t[6],t[6],t[7],t[8],t[9],t[10],t[11],t[12],t[13],t[14],t[15],total-accounted+t[6]);
    std::fprintf(stderr,"component device=%.4f shader=%.4f audio=%.4f submit=%.4f readback=%.4f bmp=%.4f\n",
      parts[device],parts[shader],parts[audio],parts[submit],parts[readback],parts[write_bmp]);
  }

  void enter(Phase phase) {
    auto now       = sample();
    ticks[active] += now - last;
    if(detail && !nesting.empty() && nesting.back().phase==active) nesting.back().elapsed+=now-last;
    last           = now;
    active         = phase;
  }

  void start() {
    LARGE_INTEGER frequency;
    QueryPerformanceFrequency(&frequency);
    tick_ms =
      legacy ? 1000. * Clock::period::num / Clock::period::den : 1000. / static_cast<double>(frequency.QuadPart);
    last    = sample();
    if(!current) observers.fetch_add(1,std::memory_order_relaxed);
    detail_enabled.store(detail, std::memory_order_relaxed);
    current = this;
  }

  bool const pulse_only=std::getenv("DNH_PULSE_DRILL")!=nullptr;
  bool op_detail=std::getenv("DNH_PROFILE_OPS")!=nullptr;
  static constexpr unsigned kinds=32;
  std::uint64_t visits[kinds]{},native_steps[kinds]{};
  std::int64_t elapsed[kinds]{},accounted{};
  // Only the diagnostic run pays for per-dispatch timestamps. Nested VM
  // calls already charged to their own opcode must not be charged twice.
  auto vm_clock() const -> std::int64_t {
    return ticks[vm_bytecode]+(active==vm_bytecode ? sample()-last : 0)-accounted;
  }
  struct Dispatch {
    Profile* p;
    unsigned op;
    std::int64_t begin;
    Dispatch(Profile* stats,unsigned code): p(stats && stats->op_detail ? stats : nullptr), op(code),begin(p?p->vm_clock():0){}
    ~Dispatch(){
      if(!p)return;
      auto const dt=p->vm_clock()-begin;
      ++p->visits[op];p->elapsed[op]+=dt;p->accounted+=dt;
    }
  };
  void report_pulse(){
    std::fprintf(stderr,"pulse detail\n");
    for(unsigned i=0;i<kinds;++i)if(visits[i])
      std::fprintf(stderr,"op %u count=%llu native=%llu vm_ms=%.4f\n",i,visits[i],native_steps[i],static_cast<double>(elapsed[i])*tick_ms);
    report_detail();
    op_detail=detail=false;
  }
  void report() {
    if (current != this) return;
    enter(other);
    detail_enabled.store(false, std::memory_order_relaxed);
    current = nullptr;
    observers.fetch_sub(1,std::memory_order_relaxed);
    double ms[count]{};
    for (unsigned i = 0; i < count; ++i) ms[i] = static_cast<double>(ticks[i]) * tick_ms;
    std::fprintf(
      stderr,
      "script typed=%llu expressions=%llu folded=%llu cache_hits=%llu programs=%llu\n",
      typed,
      expressions,
      folded,
      cache_hits,
      programs
    );
    std::fprintf(stderr,"native entries=%u turns=%u loaded=%u compiled=%u traces=%u\n",native_hits,native_turns,native_loaded,native_compiled.load(),native_traces);
    if(op_detail)for(unsigned i=0;i<kinds;++i)if(visits[i])
      std::fprintf(stderr,"op %u count=%llu native=%llu vm_ms=%.4f\n",i,visits[i],native_steps[i],static_cast<double>(elapsed[i])*tick_ms);
    if(detail)report_detail();
    for(unsigned i=0;i<slowTypes.size();++i)if(slowTypes[i])std::fprintf(stderr,"deferred type=%u count=%llu\n",i,slowTypes[i]);
    std::fprintf(
      stderr,
      "profile vm_bytecode=%.6f vm_binding=%.6f vm_startup_binding=%.6f vm_runtime_binding=%.6f "
      "script_preprocess=%.6f script_compile=%.6f script_cache=%.6f objects=%.6f collision=%.6f render=%.6f other=%.6f "
      "moved=%llu deferred=%llu passive=%llu fallback=%llu parallel=%llu "
      "candidates=%llu batches=%llu sorted=%llu\n",
      ms[vm_bytecode],
      ms[binding_startup] + ms[binding_frame],
      ms[binding_startup],
      ms[binding_frame],
      ms[preprocess],
      ms[compile],
      ms[cache],
      ms[objects],
      ms[collisions],
      ms[rendering],
      ms[other],
      moved,
      deferred,
      passive,
      motionFallback,
      parallel,
      candidates,
      batches,
      sorted
    );
  }
};

// The main program and Loading/Initialize callbacks own all nested binding calls.
// A task that resumes in the main loop is charged to that frame.
struct StartupScope {
  Profile* p;

  explicit StartupScope(bool enable = true): p(enable ? Profile::get() : nullptr) {
    if (p) ++p->startup_depth;
  }

  ~StartupScope() {
    if (p) --p->startup_depth;
  }
};

struct Part {
  Profile* p=Profile::get();
  Profile::Component prev{};
  explicit Part(Profile::Component component){
    if(p && p->detail){prev=p->part;p->switch_part(component);}
    else p=nullptr;
  }
  ~Part(){if(p)p->switch_part(prev);}
};

struct Measure {
  Profile*       p    = Profile::get();
  Profile::Phase prev = Profile::other;

  explicit Measure(Profile::Phase phase) {
    if (p) {
      prev = p->active;
      p->enter(phase);
    }
  }

  ~Measure() {
    if (p) p->enter(prev);
  }
};
}  // namespace woo
