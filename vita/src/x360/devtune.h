// GAME: DEV MENU runtime tunables (playtest build). Every field defaults to 1 = the original behaviour; the
// table in menus/options_menu.cpp sets them from the options file (key dev_*_pct) and the Options > Dev page.
#pragma once
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
namespace x360 {
struct DevTune {
    float light = 1.0f;    // lantern light radius scale (minor.cpp drawGame)
    float move = 1.0f;     // player max run speed + acceleration (player.cpp)
    float jump = 1.0f;     // jump launch speed
    float grav = 1.0f;     // player gravity
    float dig = 1.0f;      // dig rate (pickaxe / drill damage per second)
    float pgrav = 1.0f;    // particle gravity
    float plife = 1.0f;    // particle lifetime
    float pcount = 1.0f;   // dig particles spawned per request (0 = none, 3 = triple)
    float scen = 1.0f;     // scenery animation speed (clouds, leaves, falling things); 0 freezes
    float boulder = 1.0f;  // boulder gravity
    float cull = 1.0f;     // world tile draw extent, centred (world_draw.cpp drawWorld); <1 = fewer tiles drawn, edges go blank
    float fps = 1.0f;      // frame cap as fraction of 60: 1 = 60, ~.5 = 30, ~.3 = 20, 0 = uncapped (main360.cpp after swap)
};
inline DevTune g_dev;

// GAME: dev_tuning.cfg fps_cap (frames per second) -> slider percent of 60 on the slider's step of 10: bands 60+ = 100, 30..59 = 50,
// 20..29 = 30, below = 0 (uncapped, vsync off).
inline int fpsCapCfgToPct(int v) { return v >= 60 ? 100 : v >= 30 ? 50 : v >= 20 ? 30 : 0; }
// GAME: cfg value -> dev slider value: the fps_cap mapping, then clamp to the row's range.
inline int devCfgMapValue(const char* cfgKey, int v, int mn, int mx) {
    if (!strcmp(cfgKey, "fps_cap")) v = fpsCapCfgToPct(v);
    return v < mn ? mn : (v > mx ? mx : v);
}
// GAME: extra vblank waits after the swap for a cap fraction of 60 fps (0.5 -> 1 = 30 fps, 0.3 -> 2 = 20 fps; 0.79+ or 0 -> none).
inline int fpsExtraVblanks(float fp) {
    if (!(fp > 0.0f && fp < 0.79f)) return 0;
    int extra = (int)(1.0f / fp + 0.5f) - 1;
    return extra > 2 ? 2 : extra;
}

// FW: reads ux0:data/xcc/dev_tuning.cfg (key=value ints, # comments) once; same file as the framework's
// xna::vita::DevTuneGet, parsed here because that code needs the XNA game types (not linkable from this app).
inline int devCfgGet(const char* key, int def, bool* found = nullptr) {
    static char buf[4096];
    static int n = -1;
    if (n < 0) {
        n = 0;
        if (FILE* f = fopen("ux0:data/xcc/dev_tuning.cfg", "rb")) { n = (int)fread(buf, 1, sizeof buf - 1, f); fclose(f); if (n < 0) n = 0; }
        buf[n] = 0;
    }
    if (found) *found = false;
    const size_t kl = strlen(key);
    for (const char* p = buf; *p;) {
        while (*p == ' ' || *p == '\t') p++;
        if (strncmp(p, key, kl) == 0 && (p[kl] == '=' || p[kl] == ' ' || p[kl] == '\t')) {
            const char* q = p + kl;
            while (*q == ' ' || *q == '\t') q++;
            if (*q == '=') {
                q++;
                while (*q == ' ' || *q == '\t') q++;
                if (found) *found = true;
                return atoi(q);
            }
        }
        while (*p && *p != '\n') p++;
        if (*p) p++;
    }
    return def;
}
}  // namespace x360
