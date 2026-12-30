// FW: see xvc_convert.h. Runs the framework converter (modules/xvc) with the Miner Dig Deep opt-ins and moves its tree into the
// native pack folder. (mixed with game logic: the Vita button glyphs, scenery.xml and trial_map.sav handling.)
#include "x360/conv/xvc_convert.h"

#include <dirent.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include <string>
#include <vector>

#include "x360/conv/vita_glyphs.h"
#include "xvc.h"

namespace x360conv {
namespace {

bool IsDir(const std::string& p) { struct stat st; return stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode); }
bool Exists(const std::string& p) { struct stat st; return stat(p.c_str(), &st) == 0; }

bool MkDirs(const std::string& p) {
    std::string cur;
    for (size_t i = 0; i <= p.size(); i++) {
        if (i == p.size() || p[i] == '/') {
            if (!cur.empty() && cur.back() != ':' && !IsDir(cur) && mkdir(cur.c_str(), 0777) != 0 && errno != EEXIST) return false;
        }
        if (i < p.size()) cur += p[i];
    }
    return IsDir(p);
}

void ListDir(const std::string& d, std::vector<std::string>* names) {
    DIR* dp = opendir(d.c_str());
    if (!dp) return;
    while (dirent* e = readdir(dp)) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        names->push_back(e->d_name);
    }
    closedir(dp);
}

void RmTree(const std::string& p) {
    struct stat st;
    if (lstat(p.c_str(), &st) != 0) return;
    if (S_ISDIR(st.st_mode)) {
        std::vector<std::string> n;
        ListDir(p, &n);
        for (auto& s : n) RmTree(p + "/" + s);
        rmdir(p.c_str());
    } else {
        remove(p.c_str());
    }
}

std::string Lower(std::string s) { for (auto& c : s) if (c >= 'A' && c <= 'Z') c += 32; return s; }

bool EndsWith(const std::string& s, const char* suf) {
    size_t n = strlen(suf);
    return s.size() >= n && Lower(s.substr(s.size() - n)) == suf;
}

// Walks dir; calls f(path, size) for each file.
template <class F> void Walk(const std::string& dir, F&& f) {
    std::vector<std::string> n;
    ListDir(dir, &n);
    for (auto& s : n) {
        std::string p = dir + "/" + s;
        struct stat st;
        if (stat(p.c_str(), &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) Walk(p, f); else f(p, (long long)st.st_size);
    }
}

std::string FindFileCI(const std::string& dir, const std::string& lname) {
    std::string found;
    Walk(dir, [&](const std::string& p, long long) {
        size_t sl = p.rfind('/');
        if (found.empty() && Lower(p.substr(sl + 1)) == lname) found = p;
    });
    return found;
}

bool CopyFile(const std::string& from, const std::string& to) {
    FILE* a = fopen(from.c_str(), "rb");
    if (!a) return false;
    FILE* b = fopen(to.c_str(), "wb");
    if (!b) { fclose(a); return false; }
    char buf[16384];
    size_t n;
    bool ok = true;
    while ((n = fread(buf, 1, sizeof buf, a)) > 0) if (fwrite(buf, 1, n, b) != n) { ok = false; break; }
    fclose(a);
    if (fclose(b) != 0) ok = false;
    return ok;
}

struct Ctx {
    const XvcConvOptions* opt;
    uint32_t last_done = 0xFFFFFFFFu;
    uint32_t total = 0;
};

void OnProgress(void* user, const XvcProgress* p) {
    Ctx* c = (Ctx*)user;
    if (p->stage != XVC_STAGE_CONVERT) return;
    c->total = p->total_files;
    if (c->opt->progress && p->done_files != c->last_done) {
        c->last_done = p->done_files;
        c->opt->progress((int)p->done_files, (int)p->total_files, p->file ? p->file : "", c->opt->user);
    }
}

int OnCancelled(void* user) {
    Ctx* c = (Ctx*)user;
    return c->opt->cancelled ? c->opt->cancelled(c->opt->user) : 0;
}

// The 14 Vita button glyphs: Content/vita glyphs/<name>.xtex (XTX1, RGBA8) so pack360 writes textures/vita glyphs/<name>.png
// and lists "vita glyphs/<name>" like the old converter did.
int OnExtraFiles(void* user, const char* out_dir, FILE* report) {
    (void)user;
    std::string d = std::string(out_dir) + "/Content/vita glyphs";
    if (!MkDirs(d)) { if (report) fprintf(report, "glyph dir not writable\n"); return 1; }
    for (const char* nm : kVitaGlyphNames) {
        std::vector<uint8_t> px;
        if (!RenderVitaGlyph(nm, &px)) return 1;
        uint32_t hdr[5] = {0x31585458u, (uint32_t)kVitaGlyphSize, (uint32_t)kVitaGlyphSize, 1u, (uint32_t)px.size()};
        uint8_t h[20];
        for (int i = 0; i < 5; i++) for (int k = 0; k < 4; k++) h[i * 4 + k] = (uint8_t)(hdr[i] >> (8 * k));
        std::string fn = d + "/" + nm + ".xtex";
        FILE* f = fopen(fn.c_str(), "wb");
        if (!f) return 1;
        bool ok = fwrite(h, 1, 20, f) == 20 && fwrite(px.data(), 1, px.size(), f) == px.size();
        if (fclose(f) != 0 || !ok) return 1;
    }
    return 0;
}

const char* StatusName(XvcStatus s) {
    switch (s) {
        case XVC_CANCELLED: return "cancelled";
        case XVC_NOSPACE: return "no space left";
        case XVC_BADPKG: return "damaged package";
        case XVC_IOERR: return "package or folder not readable";
        case XVC_PARTIAL: return "partly converted";
        case XVC_NOMEM: return "out of memory";
        case XVC_FAILED: return "a required file failed";
        default: return "bad arguments";
    }
}

}  // namespace

bool ConvertPackageXvc(const std::string& package, const std::string& outDir, const XvcConvOptions& opt,
                       XvcConvStats* stats, std::string* err) {
    XvcConvStats st;
    std::string work = outDir + ".work";
    RmTree(work);
    if (!MkDirs(work)) { if (err) *err = "cannot create " + work; return false; }

    static const XvcKind* const kKinds[] = {&xvc_kind_texture, &xvc_kind_font, &xvc_kind_sound, nullptr};
    static const XvcRule kRules[] = {{nullptr, 0, 0}};
    XvcLayout layout;
    memset(&layout, 0, sizeof layout);
    layout.pack360 = 1;
    layout.pack360_sound_nodup = 1;
    XvcJob job;
    memset(&job, 0, sizeof job);
    job.struct_size = sizeof job;
    job.src = package.c_str();
    job.out_dir = work.c_str();
    job.kinds = kKinds;
    job.rules = kRules;
    job.layout = &layout;
    job.tex_level = 1;
    // FW: same thread setup as xvc_port.cpp; switch_xvc_threads1 / switch_xvc_threads3 beside the package = device A/B
    job.threads = 2;
    job.overlap = 1;
    size_t sl = package.find_last_of('/');
    std::string dir = sl == std::string::npos ? std::string() : package.substr(0, sl + 1);
    for (int n = 1; n <= 3; n += 2)
        if (FILE* f = fopen((dir + "switch_xvc_threads" + (char)('0' + n)).c_str(), "rb")) { fclose(f); job.threads = n; }
    job.warn_empty = 1;
    job.xma_passthrough = 1;
    job.sound_loop = 1;

    Ctx ctx;
    ctx.opt = &opt;
    XvcHooks hooks;
    memset(&hooks, 0, sizeof hooks);
    hooks.progress = OnProgress;
    hooks.cancelled = OnCancelled;
    hooks.extra_files = OnExtraFiles;
    hooks.user = &ctx;

    char summary[512] = "";
    XvcStatus s = xvc_convert(&job, &hooks, summary, sizeof summary);
    if (s != XVC_OK) {
        if (err) *err = std::string(StatusName(s)) + (summary[0] ? ": " : "") + summary;
        RmTree(work);
        return false;
    }
    if (opt.progress) opt.progress((int)ctx.total, (int)ctx.total, "", opt.user);

    // The game reads Resources/trial_map.sav by file path (main360.cpp) and Resources/scenery.xml through the manifest
    // (data/scenery.xml here; minor.cpp falls back to it).
    std::string sav = FindFileCI(work, "trial_map.sav");
    if (sav.empty()) { if (err) *err = "trial_map.sav not found in the package"; RmTree(work); return false; }
    if (!Exists(work + "/manifest.json") || !Exists(work + "/data/scenery.xml")) {
        if (err) *err = "manifest.json or scenery.xml missing after conversion";
        RmTree(work);
        return false;
    }
    if (!MkDirs(work + "/Resources") || !CopyFile(sav, work + "/Resources/trial_map.sav")) {
        if (err) *err = "cannot write Resources/trial_map.sav";
        RmTree(work);
        return false;
    }

    // Stats from the finished tree.
    Walk(work + "/textures", [&](const std::string& p, long long sz) {
        if (EndsWith(p, ".png") && p.find("/vita glyphs/") == std::string::npos) st.textures++;
        st.bytes_written += sz;
    });
    Walk(work + "/fonts", [&](const std::string& p, long long sz) { if (EndsWith(p, ".json")) st.fonts++; st.bytes_written += sz; });
    Walk(work + "/sound", [&](const std::string& p, long long sz) { if (EndsWith(p, ".xma")) st.sounds++; st.bytes_written += sz; });
    Walk(work + "/data", [&](const std::string&, long long sz) { st.data++; st.bytes_written += sz; });
    st.data++;  // Resources/trial_map.sav

    // Move into place, manifest last. The folder also holds "shaders" (not ours): never remove outDir itself.
    if (!MkDirs(outDir)) { if (err) *err = "cannot create " + outDir; RmTree(work); return false; }
    remove((outDir + "/manifest.json").c_str());
    static const char* const kDirs[] = {"textures", "fonts", "sound", "data", "Resources"};
    for (const char* d : kDirs) {
        RmTree(outDir + "/" + d);
        if (rename((work + "/" + d).c_str(), (outDir + "/" + d).c_str()) != 0 && Exists(work + "/" + d)) {
            if (err) *err = std::string("cannot move ") + d + " into place";
            RmTree(work);
            return false;
        }
    }
    if (rename((work + "/manifest.json").c_str(), (outDir + "/manifest.json").c_str()) != 0) {
        if (err) *err = "cannot move manifest.json into place";
        RmTree(work);
        return false;
    }
    RmTree(work);
    if (stats) *stats = st;
    return true;
}

}  // namespace x360conv
