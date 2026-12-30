#include "x360/first_boot.h"
#include <dirent.h>
#include <sys/stat.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>
#include "x360/conv/xvc_convert.h"

namespace x360 {

static std::string joinPath(const std::string& dir, const char* name) {
    if (dir.empty() || dir[dir.size() - 1] == '/') return dir + name;
    return dir + "/" + name;
}

static bool hasStfsMagic(const std::string& path) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    char m[4] = {0, 0, 0, 0};
    size_t n = fread(m, 1, 4, f);
    fclose(f);
    return n == 4 && (!memcmp(m, "LIVE", 4) || !memcmp(m, "CON ", 4) || !memcmp(m, "PIRS", 4));
}

std::string FindPackage360(const std::string& dataDir) {
    for (const char* name : {kPackageName360, "360.live"}) {
        std::string named = joinPath(dataDir, name);
        if (hasStfsMagic(named)) return named;
    }
    DIR* d = opendir(dataDir.c_str());
    if (!d) return "";
    std::vector<std::string> names;
    while (struct dirent* e = readdir(d)) {
        if (e->d_name[0] == '.') continue;
        names.push_back(e->d_name);
    }
    closedir(d);
    std::sort(names.begin(), names.end());
    for (const std::string& n : names) {
        std::string p = joinPath(dataDir, n.c_str());
        struct stat st;
        if (stat(p.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) continue;
        if (st.st_size < 5LL * 1024 * 1024 || st.st_size > 20LL * 1024 * 1024) continue;
        if (hasStfsMagic(p)) return p;
    }
    return "";
}

bool NativePackPresent(const std::string& nativeDir) {
    struct stat st;
    return stat(joinPath(nativeDir, "manifest.json").c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

namespace {
struct Ctx {
    const FirstBootHooks* h;
    FirstBootResult* r;
};
void sample(Ctx& c) {
    if (!c.h->memUsed) return;
    long long m = c.h->memUsed();
    if (m > c.r->peakBytes) c.r->peakBytes = m;
}
void onConvProgress(int done, int total, const char* key, void* user) {
    Ctx& c = *static_cast<Ctx*>(user);
    sample(c);
    if (c.h->progress) c.h->progress(FB_StageConvert, done, total, key ? key : "", c.h->user);
}
}  // namespace

bool RunFirstBoot(const std::string& package, const std::string& nativeDir, const FirstBootHooks& hooks,
                  FirstBootResult* out) {
    FirstBootResult r;
    Ctx c{&hooks, &r};
    double t0 = hooks.now ? hooks.now() : 0.0;
    if (hooks.memUsed) r.startBytes = r.peakBytes = hooks.memUsed();
    if (hooks.progress) hooks.progress(FB_StageRead, 0, 0, "Reading the package", hooks.user);

    // FW: the framework converter (xvc) through the glue; it reports a cancel or a full disk as a failure with the text in err.
    x360conv::XvcConvOptions o;
    o.progress = onConvProgress;
    o.user = &c;
    x360conv::XvcConvStats st;
    std::string err;
    bool ok = x360conv::ConvertPackageXvc(package, nativeDir, o, &st, &err);
    sample(c);
    if (hooks.progress) hooks.progress(FB_StageCheck, 0, 0, "Checking", hooks.user);
    r.textures = st.textures; r.fonts = st.fonts; r.sounds = st.sounds; r.data = st.data;
    r.bytesWritten = st.bytes_written;
    if (ok && !NativePackPresent(nativeDir)) { ok = false; err = "manifest.json missing after conversion"; }
    if (ok && (st.textures == 0 || st.fonts == 0 || st.sounds == 0)) {
        ok = false;
        err = "conversion produced no textures, fonts or sounds";
        remove(joinPath(nativeDir, "manifest.json").c_str());  // not a usable pack: convert again next boot
    }
    r.ok = ok;
    r.err = err;
    r.seconds = hooks.now ? hooks.now() - t0 : 0.0;
    if (out) *out = r;
    return ok;
}

}  // namespace x360
