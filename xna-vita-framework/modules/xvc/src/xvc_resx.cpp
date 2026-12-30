// FW: xvc (origin: FW-RESX-OBJECTS)
// Embedded .resources of the player's assemblies -> files (xvc_resx.h).
#include "xvc_resx.h"

#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <vector>

#include "../../tmf-transpiler/tools/a2/shim/pe_res.h"
#include "../../tmf-transpiler/tools/a2/shim/resx_read.h"
#include "xvc.h"
#include "xvc_source.h"

namespace {

const uint64_t kMaxAssembly = 64u << 20;

struct Log {
    void (*fn)(void*, const char*);
    void* user;
    void operator()(const std::string& s) const { if (fn) fn(user, s.c_str()); }
};

bool HasExt(const char* p, const char* ext) {
    const size_t n = strlen(p), k = strlen(ext);
    if (n < k) return false;
    for (size_t i = 0; i < k; i++) {
        char c = p[n - k + i];
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        if (c != ext[i]) return false;
    }
    return true;
}

bool MakeDirs(const std::string& file) {  // the folders of a file path
    for (size_t at = file.find('/', 1); at != std::string::npos; at = file.find('/', at + 1)) {
        const std::string d = file.substr(0, at);
        if (d.back() == ':' || d.back() == '/') continue;  // "ux0:"
        struct stat st;
        if (mkdir(d.c_str(), 0777) != 0 && errno != EEXIST && stat(d.c_str(), &st) != 0) return false;
    }
    return true;
}

bool WriteFile(const std::string& path, const uint8_t* p, size_t n) {
    if (!MakeDirs(path)) return false;
    const std::string tmp = path + ".part";
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f) return false;
    bool ok = fwrite(p, 1, n, f) == n;
    if (fclose(f) != 0) ok = false;
    if (ok) { remove(path.c_str()); ok = rename(tmp.c_str(), path.c_str()) == 0; }
    if (!ok) remove(tmp.c_str());
    return ok;
}

std::string Lower(std::string s) {
    for (char& c : s) if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
    return s;
}

// one table; false = a file could not be written
bool Table(const pe_res::Item& it, const std::string& name, const std::string& xnb_dir, const std::string& keep_dir, XvcResxStat* st, const Log& log) {
    std::vector<resx::Entry> e;
    std::string err;
    if (!resx::parse(it.data.data(), it.data.size(), e, err)) {
        st->skipped++;
        log("resx: " + name + " is damaged: " + err);
        return true;
    }
    if (!WriteFile(keep_dir + "/" + name, it.data.data(), it.data.size())) { log("resx: cannot write " + name); return false; }
    st->tables++;
    const std::string base = name.substr(0, name.size() - strlen(".resources"));
    std::set<std::string> seen;  // FAT: names that differ only in case are one file
    int nx = 0;
    for (const resx::Entry& x : e) {
        const uint8_t* p = it.data.data() + x.pos;
        if ((x.code != resx::ByteArray && x.code != resx::Stream) || x.len < 10 || memcmp(p, "XNB", 3) != 0) continue;
        const std::string f = resx::file_name(x.name);
        if (f.empty() || !seen.insert(Lower(f)).second) {
            st->skipped++;
            log("resx: " + name + ": an entry name cannot be a file name, only its raw bytes are kept");
            continue;
        }
        if (!WriteFile(xnb_dir + "/" + base + "/" + f + ".xnb", p, x.len)) { log("resx: cannot write " + base + "/" + f + ".xnb"); return false; }
        nx++;
    }
    st->xnb += nx;
    log("resx: " + name + ": " + std::to_string(e.size()) + " entries, " + std::to_string(nx) + " xnb");
    return true;
}

bool RemoveTree(const std::string& d, int depth) {
    DIR* h = depth < 16 ? opendir(d.c_str()) : nullptr;
    if (!h) return false;
    std::vector<std::string> names;
    while (dirent* e = readdir(h)) if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) names.push_back(e->d_name);
    closedir(h);
    bool ok = true;
    for (const std::string& n : names) {
        const std::string p = d + "/" + n;
        if (remove(p.c_str()) != 0 && !RemoveTree(p, depth + 1)) ok = false;  // a file or link goes itself, never what a link names
    }
    return (rmdir(d.c_str()) == 0) && ok;
}

}  // namespace

int xvc_resx_extract(const char* src, const char* xnb_dir, const char* keep_dir, XvcResxStat* st, void (*log_fn)(void*, const char*), void* user) {
    XvcResxStat local;
    if (!st) st = &local;
    memset(st, 0, sizeof *st);
    if (!src || !xnb_dir || !keep_dir || !*xnb_dir || !*keep_dir) return XVC_BADARG;
    const Log log{log_fn, user};
    char err[300] = "";
    int code = 0;
    XvcSource* s = xvc_source_open(src, &code, err, sizeof err);
    if (!s) { log(std::string("resx: cannot open the source: ") + err); return XVC_IOERR; }
    int rc = XVC_OK;
    std::set<std::string> done;
    for (uint32_t i = 0; i < xvc_source_count(s) && rc == XVC_OK; i++) {
        const XvcEntry* e = xvc_source_entry(s, i);
        if (!HasExt(e->path, ".dll") && !HasExt(e->path, ".exe")) continue;
        const std::string path = e->path;
        std::vector<uint8_t> b;
        XvcFile* f = e->size <= kMaxAssembly ? xvc_file_open(s, i, err, sizeof err) : nullptr;
        size_t got = 0;
        bool ok = f != nullptr;
        if (ok) { b.resize((size_t)e->size); ok = xvc_file_read_at(f, 0, b.data(), b.size(), &got) == XVC_SRC_OK && got == b.size(); }
        if (f) xvc_file_close(f);
        std::vector<pe_res::Item> items;
        std::string why = "not readable or over 64 MB";
        if (!ok || !pe_res::parse(std::move(b), items, why)) { st->skipped++; log("resx: " + path + ": " + why); continue; }
        if (!items.empty()) st->assemblies++;
        for (const pe_res::Item& it : items) {
            const std::string name = resx::file_name(it.name);
            if (name.size() <= strlen(".resources") || !HasExt(name.c_str(), ".resources") || name.find('/') != std::string::npos) continue;
            if (!done.insert(Lower(name)).second) { st->skipped++; log("resx: " + path + ": " + name + " was already taken from another assembly"); continue; }
            if (!Table(it, name, xnb_dir, keep_dir, st, log)) { rc = XVC_IOERR; break; }
        }
    }
    xvc_source_close(s);
    return rc;
}

int xvc_resx_clean(const char* xnb_dir) {
    const std::string d = xnb_dir ? xnb_dir : "";
    const size_t k = d.rfind('/');
    if (k == std::string::npos || d.substr(k + 1) != "resx_tmp") return -1;
    struct stat st;
    if (stat(d.c_str(), &st) != 0) return 0;
    return RemoveTree(d, 0) ? 0 : -1;
}
