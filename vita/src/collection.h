// FW: XNA Games Collection support (xna-games-collection/ports/CONTRACT.md): the same eboot runs as app0:mdd.self
// inside the one collection VPK. Standalone (no app0:mdd.self) keeps every path, relaunch and exit as before.
#pragma once
#include <string>
#ifdef __vita__
#include <psp2/appmgr.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include "vita_profile.h"   // framework: modules/tmf-transpiler/engine/vita
#include "xcollection.h"    // framework: modules/collection (detection, log folder, return to the menu)
#endif

namespace mdd_xgc {

#define MDD_DATA_ROOT "ux0:data/MinerDigDeepVita"   // GAME: standalone data folder (content, first profile's saves)

#ifdef __vita__
inline const xcoll::Options& coll_options() {
    static const xcoll::Options o = [] { xcoll::Options q; q.gameId = "mdd"; q.returnDelayUs = 5u * 1000 * 1000; return q; }();
    return o;
}
inline xcoll::State& coll_state() {
    static xcoll::State st = [] { xcoll::State s; xcoll::Detect(coll_options(), xcoll::DefaultOps(), MDD_DATA_ROOT, &s); return s; }();
    return st;
}
#endif

inline bool in_collection() {
#ifdef __vita__
    return coll_state().inside;
#else
    return false;
#endif
}

// Saves and settings (trailing slash): the data folder; inside the collection another profile gets its own folder.
inline const std::string& save_dir() {
    static const std::string dir = [] {
#ifdef __vita__
        // FW: profile_save_lookup tells "default profile" from "profile file unreadable" (FW-MDD-PROFILEDIR).
        std::string p;   // "" = default profile
        if (in_collection()) {
            const xna::vita::ProfileSave r = xna::vita::profile_save_lookup("ux0:data/xcc", "mdd", p);
            printf("[profile] lookup=%d dir=%s\n", (int)r, p.c_str());
            // vita.log is opened "w" later, so keep the proof line in its own file next to it.
            sceIoMkdir("ux0:data/xcc", 0777); sceIoMkdir("ux0:data/xcc/mdd", 0777);
            if (FILE* pf = fopen("ux0:data/xcc/mdd/profile_lookup.txt", "w")) { fprintf(pf, "[profile] lookup=%d dir=%s\n", (int)r, p.c_str()); fclose(pf); }
            // Error: never fall back to the default save folder; use a throwaway folder so no real save is touched.
            if (r == xna::vita::ProfileSave::Error) { sceIoMkdir("ux0:data/xcc", 0777); sceIoMkdir("ux0:data/xcc/mdd", 0777); sceIoMkdir("ux0:data/xcc/mdd/profile_error", 0777); return std::string("ux0:data/xcc/mdd/profile_error/"); }
        }
        if (p.empty()) return std::string(MDD_DATA_ROOT "/");
        sceIoMkdir(p.substr(0, p.rfind('/')).c_str(), 0777);
        sceIoMkdir(p.c_str(), 0777);
        return p + "/";
#else
        return std::string(MDD_DATA_ROOT "/");
#endif
    }();
    return dir;
}

// Logs, screenshots and test request files (trailing slash): the data folder; ux0:data/xcc/mdd/ inside the collection.
inline const std::string& log_dir() {
    static const std::string dir = [] {
#ifdef __vita__
        return coll_state().dataDir + "/";
#else
        return std::string(MDD_DATA_ROOT "/");
#endif
    }();
    return dir;
}

inline std::string save_path(const char* name) { return save_dir() + name; }
inline std::string log_path(const char* name) { return log_dir() + name; }

// What an in-app version switch relaunches (inside the collection app0:eboot.bin is the collection's menu).
inline const char* self_path() { return in_collection() ? "app0:mdd.self" : "app0:eboot.bin"; }

// Set by the Guide's "Turn Off": leave to LiveArea instead.
inline bool& turn_off() { static bool off; return off; }

// Call right before the final exit: inside the collection it goes back to the menu and does not return.
inline void return_to_menu() {
#ifdef __vita__
    coll_state().noReturn = turn_off();
    xcoll::ReturnToMenu(coll_options(), coll_state(), xcoll::DefaultOps());
#endif
}

}  // namespace mdd_xgc
