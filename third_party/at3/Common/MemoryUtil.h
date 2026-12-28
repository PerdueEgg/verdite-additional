// Stand-in for PPSSPP's aligned memory (not part of PPSSPP).
#pragma once
#include <cstdlib>
#ifdef _WIN32
#include <malloc.h>
inline void*AllocateAlignedMemory(size_t n,size_t a){return _aligned_malloc(n,a);}
inline void FreeAlignedMemory(void*p){_aligned_free(p);}
#else
inline void*AllocateAlignedMemory(size_t n,size_t a){void*p=nullptr;return posix_memalign(&p,a,n)?nullptr:p;}
inline void FreeAlignedMemory(void*p){free(p);}
#endif
