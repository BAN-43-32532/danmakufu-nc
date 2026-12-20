#pragma once

// A passive tap on the Woo main thread. Never query another subsystem from here.
namespace woo {
struct Order {
  static_assert(sizeof(double)==8 && std::numeric_limits<double>::is_iec559 && std::numeric_limits<double>::digits==53);
  enum Kind { boot, frame, scene, stage, pause, input, replay, random, task, event, work, position,
              erase, hit, draw, submit, sound, tick, quit, count };
  static inline thread_local Order* current{};
  // Avoid the MinGW TLS helper on every disabled mark, also on loader threads.
  static inline std::atomic<unsigned> observers{};
  static Order* active() noexcept {
    if(observers.load(std::memory_order_relaxed)) [[unlikely]] return current;
    return nullptr;
  }
  std::FILE* file{},*detail{};
  bool scalar{};
  std::uint64_t identity{14695981039346656037ULL};
  void observe(std::uint64_t tag,std::uint64_t a,std::uint64_t b){
    for(auto v:{tag,a,b})identity=(identity^v)*1099511628211ULL;
  }
  void body(unsigned id,unsigned generation,double x,double y){
    observe(work,id,generation);
    observe(position,std::bit_cast<std::uint64_t>(x),std::bit_cast<std::uint64_t>(y));
  }
  std::uint64_t counts[count]{}, sequence{}, hash{};
  static void mark(Kind kind, std::uint64_t a=0, std::uint64_t b=0) noexcept {
    if(observers.load(std::memory_order_relaxed)) [[unlikely]] record(kind,a,b);
  }
  [[gnu::cold,gnu::noinline]] static void record(Kind kind,std::uint64_t a,std::uint64_t b) noexcept {
    if(auto* self=current){
      ++self->counts[kind];
      for(auto value:{std::uint64_t(kind),a,b}) self->hash=(self->hash ^ value)*1099511628211ULL;
    }
  }
  static void xy(double x,double y) noexcept {
    mark(position,std::bit_cast<std::uint64_t>(x),std::bit_cast<std::uint64_t>(y));
  }
  void flush() {
    if(!file)return;
    if(detail){std::fprintf(detail,"%llu %016llx\n",sequence,identity);identity=14695981039346656037ULL;}
    std::fprintf(file,"%llu %016llx",sequence++,hash);
    for(auto& n: counts){std::fprintf(file," %llu",n); n=0;}
    std::fputc('\n',file);
    hash=14695981039346656037ULL;
  }
  // Captured clock input for reproducible menu seeds. Never override replay/script seeds.
  static unsigned clock_seed(unsigned clock) noexcept {
    if(active())if(auto* seed=std::getenv("DNH_ORDER_SEED"))return std::strtoul(seed,nullptr,10);
    return clock;
  }
  Order() {
    if(auto* path=std::getenv("DNH_ORDER_TRACE");path && *path){
      file=std::fopen(path,"wb");
      if(!file) return;
      std::fputs("row order boot frame scene stage pause input replay rng task event work xy erase hit draw submit sound tick quit\n",file);
      if(auto* ids=std::getenv("DNH_ORDER_IDENTITIES"))detail=std::fopen(ids,"wb");
      scalar=std::getenv("DNH_ORDER_FALLBACK")!=nullptr;
      current=this;
      observers.fetch_add(1,std::memory_order_relaxed);
      mark(boot);
    }
  }
  ~Order(){
    if(!file)return;
    mark(quit);
    flush();
    observers.fetch_sub(1,std::memory_order_relaxed);
    current=nullptr;
    if(detail)std::fclose(detail);
    std::fclose(file);
  }
};
} // namespace woo
