// FW: photo export (FW-PHOTO-EXPORT; origin: Baby Maker Extreme vita/src/bme_photo.cpp). Copies a PNG or JPEG file into the Vita's
// Photos app: #include <xna_kernels/photo_export.h>, both routes; the cmake files link ScePhotoExport_stub. Blocks while the system
// copies: call it from a worker thread, one call at a time.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace xna { namespace vita {

// UTF-8 to UTF-32, always terminated; a broken byte becomes '?'. Returns the characters written.
inline int PhotoTitle32(uint32_t* out, int cap, const char* s) {
    int n = 0;
    while (s && *s && n < cap - 1) {
        const unsigned char c = (unsigned char)*s++;
        int more = c < 0x80 ? 0 : (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : -1;
        uint32_t v = more <= 0 ? c : c & (0x3Fu >> more);
        for (; more > 0 && ((unsigned char)*s & 0xC0) == 0x80; more--) v = (v << 6) | ((unsigned char)*s++ & 0x3Fu);
        out[n++] = more == 0 ? v : '?';
    }
    if (cap > 0) out[n] = 0;
    return n;
}

}}  // namespace xna::vita

#ifdef __vita__
#include <psp2/photoexport.h>
#include <psp2/sysmodule.h>
#include <string.h>

namespace xna { namespace vita {

// path: full Vita path (ux0:data/...). title / game: UTF-8, shown in Photos (31 characters kept). 0 or more = exported, else the
// system's error code; the file at `path` is left alone either way (delete it after a success if Photos should hold the only copy).
inline int ExportPhoto(const char* path, const char* title, const char* game) {
    // Loaded once and kept: a second load may answer "already loaded", which looks like a missing module.
    static const int module = sceSysmoduleLoadModule(SCE_SYSMODULE_PHOTO_EXPORT);
    if (module < 0) return module;
    static_assert(sizeof(SceWChar32) == sizeof(uint32_t), "SceWChar32 is 32 bits");
    static uint32_t t[32], g[32];
    PhotoTitle32(t, 32, title); PhotoTitle32(g, 32, game);
    PhotoExportParam param; memset(&param, 0, sizeof param);
    param.version = 0x03150021;
    param.photoTitle = (const SceWChar32*)t; param.gameTitle = (const SceWChar32*)g;
    static uint8_t work[64 * 1024] __attribute__((aligned(64)));
    static char out[1024]; out[0] = 0;
    return scePhotoExportFromFile(path, &param, work, nullptr, nullptr, out, sizeof out);
}

}}  // namespace xna::vita
#endif
