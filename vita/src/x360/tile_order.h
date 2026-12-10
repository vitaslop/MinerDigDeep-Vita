// GAME: allocation-free stable ordering of the world tile queue by key (perf2 item 1, switch_360_tilesort).
// Same result as std::stable_sort on key: equal keys keep their queue order. Scratch buffers persist between calls.
#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>

namespace x360 {

struct KeyOrderScratch {
    std::vector<uint32_t> keys;  // distinct keys (sorted)
    std::vector<uint8_t> rank;   // rank of item i's key
    std::vector<int> start;      // first output slot per rank
    std::vector<int> order;      // output: item indices in stable key order
};

// Returns 1 = keys already non-decreasing (emit in queue order, order[] unused), 0 = order[0..n) filled,
// -1 = too many distinct keys (caller falls back to std::stable_sort).
inline int stableKeyOrder(const uint32_t* key, int n, KeyOrderScratch& s) {
    const int kMaxKeys = 200;
    bool sorted = true;
    for (int i = 1; i < n; i++)
        if (key[i] < key[i - 1]) { sorted = false; break; }
    if (sorted) return 1;
    s.keys.clear();
    int last = 0;
    for (int i = 0; i < n; i++) {
        if (!s.keys.empty() && s.keys[(size_t)last] == key[i]) continue;
        size_t k = 0;
        while (k < s.keys.size() && s.keys[k] != key[i]) k++;
        if (k == s.keys.size()) {
            if ((int)s.keys.size() >= kMaxKeys) return -1;
            s.keys.push_back(key[i]);
        }
        last = (int)k;
    }
    std::sort(s.keys.begin(), s.keys.end());
    const size_t K = s.keys.size();
    s.rank.resize((size_t)n);
    s.start.assign(K + 1, 0);
    size_t lastR = 0;
    for (int i = 0; i < n; i++) {
        if (s.keys[lastR] != key[i]) {
            lastR = 0;
            while (s.keys[lastR] != key[i]) lastR++;
        }
        s.rank[(size_t)i] = (uint8_t)lastR;
        s.start[lastR + 1]++;
    }
    for (size_t k = 0; k < K; k++) s.start[k + 1] += s.start[k];
    s.order.resize((size_t)n);
    for (int i = 0; i < n; i++) s.order[(size_t)s.start[s.rank[(size_t)i]]++] = i;
    return 0;
}

}  // namespace x360
