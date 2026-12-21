#ifndef __GSTD_MERSENNETWISTER__
#define __GSTD_MERSENNETWISTER__

#include"GstdConstant.hpp"
import dnc.engine.core.runtime;
namespace gstd {

/**********************************************************
//MersenneTwister
//Mersenne Twisterは、松本眞 ・西村拓士（アルファベット順）
//により1996年から1997年に渡って開発された
//疑似乱数生成アルゴリズムです。
// http://www.math.sci.hiroshima-u.ac.jp/~m-mat/MT/what-is-mt.html
**********************************************************/
class MersenneTwister {
  engine::runtime::Random rng_{0};
public:
	MersenneTwister();
	MersenneTwister(unsigned long s);
	virtual ~MersenneTwister() {}
	void Initialize(unsigned long s);
	void Initialize(unsigned long* init_key, int key_length);

	int GetSeed() { return rng_.seed(); }
	int SeedRNG();
	long GetInt();
	long GetInt(long min, long max);
	_int64 GetInt64();
	_int64 GetInt64(_int64 min, _int64 max);
	double GetReal();
	double GetReal(double min, double max);
};

} // namespace gstd

#endif
