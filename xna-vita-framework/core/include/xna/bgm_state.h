// FW: audio (origin: xna-vita-framework)
// BGM overlay playlist state: ux0:data/xcc/music_state.txt (key=value lines).
#pragma once
#include <cstdlib>
#include <string>
#include <vector>

namespace xna {

struct BgmState {
    bool enabled = false;
    int volume = 100;      // 0..100
    bool shuffle = false;
    int repeat = 1;        // 0 off, 1 all, 2 one
    int index = 0;
    long long posMs = 0;
    std::vector<std::string> tracks;
};

namespace bgm_detail {

// Parses a whole number; returns false (leaving out untouched) if there is no valid number.
inline bool ParseInt(const std::string& s, long long& out) {
    if (s.empty()) return false;
    const char* b = s.c_str();
    char* e = nullptr;
    long long v = std::strtoll(b, &e, 10);
    if (e == b) return false;
    while (*e == ' ' || *e == '\t') ++e;
    if (*e != '\0') return false;
    out = v;
    return true;
}

inline std::string Trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t')) ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
    return s.substr(a, b - a);
}

}  // namespace bgm_detail

inline BgmState ParseBgmState(const std::string& text) {
    BgmState st;
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t nl = text.find('\n', pos);
        std::string line = (nl == std::string::npos) ? text.substr(pos) : text.substr(pos, nl - pos);
        pos = (nl == std::string::npos) ? text.size() + 1 : nl + 1;

        // tolerate CR
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
        if (line.empty()) continue;
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string key = bgm_detail::Trim(line.substr(0, eq));
        std::string val = line.substr(eq + 1);

        long long n = 0;
        if (key == "track") {
            std::string p = bgm_detail::Trim(val);
            if (!p.empty()) st.tracks.push_back(p);
        } else if (key == "enabled") {
            if (bgm_detail::ParseInt(bgm_detail::Trim(val), n)) st.enabled = (n != 0);
        } else if (key == "volume") {
            if (bgm_detail::ParseInt(bgm_detail::Trim(val), n)) {
                if (n < 0) n = 0;
                if (n > 100) n = 100;
                st.volume = static_cast<int>(n);
            }
        } else if (key == "shuffle") {
            if (bgm_detail::ParseInt(bgm_detail::Trim(val), n)) st.shuffle = (n != 0);
        } else if (key == "repeat") {
            if (bgm_detail::ParseInt(bgm_detail::Trim(val), n)) {
                if (n < 0) n = 0;
                if (n > 2) n = 2;
                st.repeat = static_cast<int>(n);
            }
        } else if (key == "index") {
            if (bgm_detail::ParseInt(bgm_detail::Trim(val), n)) {
                if (n < 0) n = 0;
                if (n > 0x7fffffffLL) n = 0x7fffffffLL;
                st.index = static_cast<int>(n);
            }
        } else if (key == "pos_ms") {
            if (bgm_detail::ParseInt(bgm_detail::Trim(val), n)) {
                if (n < 0) n = 0;
                st.posMs = n;
            }
        }
        // unknown keys ignored
    }

    // index into range
    if (st.tracks.empty()) {
        st.index = 0;
    } else if (st.index < 0 || st.index >= static_cast<int>(st.tracks.size())) {
        st.index = 0;
    }
    return st;
}

inline std::string WriteBgmState(const BgmState& st) {
    std::string out;
    out += "enabled=";
    out += st.enabled ? "1" : "0";
    out += "\nvolume=";
    out += std::to_string(st.volume);
    out += "\nshuffle=";
    out += st.shuffle ? "1" : "0";
    out += "\nrepeat=";
    out += std::to_string(st.repeat);
    out += "\nindex=";
    out += std::to_string(st.index);
    out += "\npos_ms=";
    out += std::to_string(st.posMs);
    out += "\n";
    for (size_t i = 0; i < st.tracks.size(); ++i) {
        out += "track=";
        out += st.tracks[i];
        out += "\n";
    }
    return out;
}

// Returns the next track index when the current track ends, or -1 to stop.
// repeat 2 = same track, repeat 1 = wrap to 0 after the last, repeat 0 = stop after the last.
// NOTE: shuffle is deliberately ignored here; the caller applies any shuffle ordering.
inline int NextBgmTrack(const BgmState& st) {
    const int n = static_cast<int>(st.tracks.size());
    if (n <= 0) return -1;
    int cur = st.index;
    if (cur < 0 || cur >= n) cur = 0;
    if (st.repeat == 2) return cur;
    if (cur + 1 < n) return cur + 1;
    if (st.repeat == 1) return 0;
    return -1;
}

}  // namespace xna
