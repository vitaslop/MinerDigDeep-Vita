// FW: memory (origin: xna-vita-framework, BME2 b80 crash of 12-24). "Would this block fit in the heap now?", asked before a std::vector is sized:
// the core and the platform are built without exceptions, so a failed operator new ends the app. One real allocation, given back at once
// (free space alone does not show fragmentation). Another thread can still take the block in between: the margin makes that unlikely, not impossible.
#pragma once
#include <stddef.h>
#include <stdlib.h>

namespace xna {

inline void* (*g_heapTrial)(size_t) = nullptr;  // tests: a stand-in for malloc

inline bool HeapFits(size_t bytes, size_t margin = 256u << 10) {
    void* volatile p = g_heapTrial ? g_heapTrial(bytes + margin) : malloc(bytes + margin);  // volatile: GCC drops an unused allocate/free pair
    if (!p) return false;
    free(p);
    return true;
}

}  // namespace xna
