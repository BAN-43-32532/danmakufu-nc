#include "MersenneTwister.hpp"
#include "Order.hpp"
import std;

using namespace gstd;
namespace {
constexpr auto observer = []() -> engine::runtime::Random::Observe {
  if (!woo::Order::active()) return nullptr;
  return [](std::uint32_t word) { woo::Order::mark(woo::Order::random,word); };
};
}
MersenneTwister::MersenneTwister() = default;
MersenneTwister::MersenneTwister(unsigned long seed) { Initialize(seed); }
void MersenneTwister::Initialize(unsigned long seed) { rng_.initialize(seed); }
void MersenneTwister::Initialize(unsigned long*,int) { Initialize(0); }
int MersenneTwister::SeedRNG() { return rng_.reseed(observer()); }
long MersenneTwister::GetInt() { return GetInt(0,INT_MAX); }
long MersenneTwister::GetInt(long low,long high) { return rng_.integer(low,high,observer()); }
_int64 MersenneTwister::GetInt64() { return GetInt64(0,INT64_MAX); }
_int64 MersenneTwister::GetInt64(_int64 low,_int64 high) { return rng_.integer64(low,high,observer()); }
double MersenneTwister::GetReal() { return GetReal(0,3.402822e+38); }
double MersenneTwister::GetReal(double low,double high) { return rng_.real(low,high,observer()); }
