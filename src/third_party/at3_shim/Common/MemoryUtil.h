#pragma once
// Stand-in for PPSSPP's aligned allocation helpers (cross-platform: Windows + POSIX + Emscripten).
#include <cstddef>
#include <cstdlib>
#ifdef _WIN32
#include <malloc.h>
#endif

inline void *AllocateAlignedMemory(std::size_t size, std::size_t alignment) {
    const std::size_t alloc_size = size == 0 ? 1 : size;
#ifdef _WIN32
    return _aligned_malloc(alloc_size, alignment);
#else
    void *ptr = nullptr;
    if (posix_memalign(&ptr, alignment, alloc_size) != 0) return nullptr;
    return ptr;
#endif
}

inline void FreeAlignedMemory(void *ptr) {
#ifdef _WIN32
    _aligned_free(ptr);
#else
    std::free(ptr);
#endif
}
