// Card L1i/L1k: which game this app boots, the Xbox 360 game (default) or the PC (Steam) game as an extra option.
// L1k: the choice lives in its OWN file <data>/game_version.cfg (key=value lines; the only file both versions share):
//   game_version=pc|x360   saved choice (missing = Xbox 360)
//   next=pc|x360           one-shot target of an in-app switch, consumed at the next boot
// The L1i key in 360/options is read only while game_version.cfg does not exist (migrated once at boot) and is never
// written there again. Plain C++ (stdio only) so the 360 menus, both mains and the host tests share one reader/writer.
#pragma once
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include "safe_file.h"

namespace game_select {

// GAME: file name, keys and values ("x360" or missing = the Xbox 360 game).
static const char kCfgName[] = "game_version.cfg";  // relative to the data dir (ux0:data/MinerDigDeepVita/)
static const char kKey[] = "game_version=";
static const char kNextKey[] = "next=";
static const char kPc[] = "pc";
static const char kX360[] = "x360";

inline bool file_present(const char* path) {
    return safefile::present(path) || safefile::present(std::string(path) + ".new");
}

// FW: value of one key in a key=value file ("" = no file or no key; the last line wins).
inline std::string read_key(const char* path, const char* key) {
    std::string v, text;
    if (safefile::read(path, text) != safefile::OK) return v;
    const size_t n = strlen(key);
    for (size_t pos = 0, end = 0; pos < text.size(); pos = end) {
        end = text.find('\n', pos);
        end = end == std::string::npos ? text.size() : end + 1;
        if (end - pos < n || text.compare(pos, n, key) != 0) continue;
        v = text.substr(pos + n, end - pos - n);
        while (!v.empty() && (v.back() == '\n' || v.back() == '\r' || v.back() == ' ')) v.pop_back();
    }
    return v;
}

// FW: rewrite one key of a key=value file, keeping every other line; value nullptr = drop the key (safefile
// replace; the folder must exist). A file that cannot be read is left alone.
inline bool write_key(const char* path, const char* key, const char* value) {
    std::string keep, text;
    const size_t n = strlen(key);
    if (safefile::read(path, text) == safefile::FAILED) return false;
    for (size_t pos = 0, end = 0; pos < text.size(); pos = end) {
        end = text.find('\n', pos);
        end = end == std::string::npos ? text.size() : end + 1;
        if (end - pos < n || text.compare(pos, n, key) != 0) keep += text.substr(pos, end - pos);
    }
    if (!keep.empty() && keep[keep.size() - 1] != '\n') keep += '\n';
    if (value) {
        keep += key;
        keep += value;
        keep += '\n';
    }
    return safefile::replace(path, keep);
}

// L1i names, kept for the tests and the legacy 360/options key.
inline std::string read_version(const char* path) { return read_key(path, kKey); }
inline bool is_pc(const char* path) { return read_version(path) == kPc; }
inline bool write_version(const char* path, const char* value) { return write_key(path, kKey, value); }

// GAME: L1k saved choice: game_version.cfg when it exists, else the old L1i key of 360/options (read only).
inline std::string saved_choice(const char* cfgPath, const char* legacyOptionsPath) {
    if (file_present(cfgPath)) return read_key(cfgPath, kKey);
    return legacyOptionsPath ? read_key(legacyOptionsPath, kKey) : std::string();
}
// GAME: L1k one-time migration at boot: no game_version.cfg yet and the old key set -> copy it into the new file.
// The old line in 360/options stays (it is ignored from now on and dropped by the next Options save).
inline bool migrate(const char* cfgPath, const char* legacyOptionsPath) {
    if (file_present(cfgPath) || !legacyOptionsPath) return false;
    const std::string v = read_key(legacyOptionsPath, kKey);
    if (v.empty()) return false;
    return write_key(cfgPath, kKey, v.c_str());
}
// GAME: L1k in-app switch: save the choice and the one-shot target for the relaunch.
inline bool request_switch(const char* cfgPath, bool toPc) {
    const char* v = toPc ? kPc : kX360;
    const bool a = write_key(cfgPath, kKey, v);
    const bool b = write_key(cfgPath, kNextKey, v);
    return a && b;
}

enum Choice { X360 = 0, STEAM = 1 };

// Card L1j: game chosen by the LiveArea button for this launch only (gate = none, frame1 = pc).
enum Launch { LAUNCH_NONE = 0, LAUNCH_PC = 1, LAUNCH_X360 = 2 };

// FW: value of `param=` in a Vita launch string from sceAppMgrGetAppParam. A LiveArea <target>
// psgm:play?titleid=XXXX00000&param=V arrives as that whole URI (RetroArch/PCSX_AwO parse "&param="); a bare
// "param=V" or a bare "V" (no '=', '?', '&') is accepted too in case the shell passes only the value.
inline std::string launch_param_value(const char* s) {
    if (!s) return std::string();
    const char* v = nullptr;
    for (const char* p = strstr(s, "param="); p; p = strstr(p + 1, "param="))
        if (p == s || p[-1] == '&' || p[-1] == '?') { v = p + 6; break; }
    if (!v) {
        if (strpbrk(s, "=?&")) return std::string();
        v = s;
    }
    std::string out;
    for (; *v && *v != '&'; v++) {
        char c = *v;
        if (c == '%' && isxdigit((unsigned char)v[1]) && isxdigit((unsigned char)v[2])) {
            char hex[3] = {v[1], v[2], 0};
            c = (char)strtol(hex, nullptr, 16);
            v += 2;
        } else if (c == '+') c = ' ';
        out += c;
    }
    while (!out.empty() && (out.back() == ' ' || out.back() == '\n' || out.back() == '\r')) out.pop_back();
    return out;
}

// GAME: launch string -> which game ("pc"/"steam" = PC game, "x360"/"360" = Xbox 360, anything else = none).
inline Launch parse_launch(const char* s) {
    std::string v = launch_param_value(s);
    for (size_t i = 0; i < v.size(); i++) v[i] = (char)tolower((unsigned char)v[i]);
    if (v == "pc" || v == "steam") return LAUNCH_PC;
    if (v == "x360" || v == "360") return LAUNCH_X360;
    return LAUNCH_NONE;
}

// GAME: boot choice. switch_game_steam (test switch) wins; then the LiveArea launch button (this launch only, L1j);
// then the Options choice when the PC game's pack exists; with no 360 game available the PC game runs as before.
inline Choice decide_launch(bool switchSteam, Launch launch, bool optionPc, bool x360Available, bool steamAvailable,
                            const char** reason) {
    const char* r;
    Choice c;
    if (switchSteam) { c = STEAM; r = "switch_game_steam"; }
    else if (launch == LAUNCH_PC && steamAvailable) { c = STEAM; r = "launch param pc"; }
    else if (launch == LAUNCH_PC && x360Available) { c = X360; r = "launch param pc but no PC pack: Xbox 360"; }
    else if (launch == LAUNCH_X360 && x360Available) { c = X360; r = "launch param x360"; }
    else if (optionPc && steamAvailable) { c = STEAM; r = "game_version=pc"; }
    else if (x360Available) { c = X360; r = optionPc ? "game_version=pc but no PC pack: Xbox 360" : "Xbox 360 (default)"; }
    else { c = STEAM; r = "no Xbox 360 game found"; }
    if (reason) *reason = r;
    return c;
}
// GAME: L1i form (no launch param): unchanged behaviour.
inline Choice decide(bool switchSteam, bool optionPc, bool x360Available, bool steamAvailable, const char** reason) {
    return decide_launch(switchSteam, LAUNCH_NONE, optionPc, x360Available, steamAvailable, reason);
}

// GAME: L1k one-shot `next=` of game_version.cfg: read and drop it (it must hold for exactly one boot).
inline Launch take_next(const char* cfgPath) {
    const std::string v = read_key(cfgPath, kNextKey);
    if (v.empty()) return LAUNCH_NONE;
    write_key(cfgPath, kNextKey, nullptr);
    return parse_launch(v.c_str());
}
// GAME: L1k boot choice with the in-app switch target. `next` is the launch param of our own relaunch, so it sits in
// the launch-param slot and beats a LiveArea param the shell may still report after sceAppMgrLoadExec.
inline Choice decide_boot(bool switchSteam, Launch next, Launch liveArea, bool optionPc, bool x360Available,
                          bool steamAvailable, const char** reason) {
    if (!switchSteam && next == LAUNCH_PC && steamAvailable) { if (reason) *reason = "in-app switch pc"; return STEAM; }
    if (!switchSteam && next == LAUNCH_X360 && x360Available) { if (reason) *reason = "in-app switch x360"; return X360; }
    return decide_launch(switchSteam, liveArea, optionPc, x360Available, steamAvailable, reason);
}

}  // namespace game_select
