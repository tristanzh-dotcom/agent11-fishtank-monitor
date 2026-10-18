#pragma once
#include <cstddef>
#include <cstring>
inline unsigned rng_calls=0;
inline bool rng_zero=false;
inline void esp_fill_random(void* out,std::size_t n){++rng_calls;std::memset(out,rng_zero?0:0x5A,n);}
