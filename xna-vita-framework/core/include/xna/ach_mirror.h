// FW: achievements (FW-ACH-MIRROR; origin: the watchers hand-written in johnny-biscuit-romp-vita). Mirrors flags the game keeps itself
// (its own award list, "level finished", "boss dead") to achievement keys, without touching the game's code. Header-only, no
// platform or achievements dependency: `award` is any function taking the key (xna_ach_award, or a lambda on SignedInGamer).
//   static const xna::AchFlag kFlags[] = {{"first_win", [] { return World::won; }}, {"all_maps", [] { return Save::maps == 12; }, true}};
//   static xna::AchMirror mirror(kFlags, 2, [](const char* key) { xna_ach_award(key); });
//   mirror.Poll(dtSeconds, paused);   // once per frame, on the game thread
#pragma once
#include <stdint.h>

namespace xna {

struct AchFlag {
    const char* key;
    bool (*get)();          // must be safe at any time Poll runs with paused = false (null checks belong in it)
    bool catchUp = false;   // true: a flag already set at the first look awards too (a lasting record, e.g. from the save)
};

class AchMirror {
public:
    static constexpr int kMax = 128;   // further flags are ignored; Count() tells how many are watched
    AchMirror(const AchFlag* flags, int count, void (*award)(const char* key), float periodSeconds = 1.0f)
        : flags_(flags), count_(count < 0 ? 0 : count > kMax ? kMax : count), award_(award), period_(periodSeconds) {}
    int Count() const { return count_; }
    // Looks at the flags once per period and awards on a change from false to true. While paused (pause menu, loading, a level being
    // torn down) nothing is read and the time does not run: a reset then is not taken for an event. Returns the awards made.
    int Poll(float dtSeconds, bool paused = false) {
        if (paused) return 0;
        if (primed_) { wait_ += dtSeconds; if (wait_ < period_) return 0; }
        wait_ = 0;
        int n = 0;
        for (int i = 0; i < count_; i++) {
            const bool now = flags_[i].get(), was = Bit(i);
            if (now != was) seen_[i >> 5] ^= 1u << (i & 31);
            if (now && !was && (primed_ || flags_[i].catchUp)) { award_(flags_[i].key); n++; }
        }
        primed_ = true;
        return n;
    }
    // Next Poll takes the flags as they are (awards only catchUp ones). Call it after loading another save.
    void Rebase() { primed_ = false; for (uint32_t& s : seen_) s = 0; }

private:
    bool Bit(int i) const { return (seen_[i >> 5] >> (i & 31)) & 1u; }
    const AchFlag* flags_; int count_; void (*award_)(const char*); float period_, wait_ = 0; bool primed_ = false;
    uint32_t seen_[kMax / 32] = {};
};

}  // namespace xna
