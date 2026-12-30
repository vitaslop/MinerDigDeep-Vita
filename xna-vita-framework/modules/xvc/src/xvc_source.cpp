// FW: converter input, folder and in-place STFS backends (addressing: modules/x360conv stfs.cpp)
#include "xvc_source.h"

#include <dirent.h>
#include <sys/stat.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "x360/conv/stfs.h"

namespace {

const uint32_t BLOCK = 0x1000;
const size_t IO_BUFFER = 64 * 1024;
const int MAX_DEPTH = 32;          // of a source folder (also stops link loops)
const size_t MAX_FILES = 200000;

struct Item {
    std::string path;
    uint64_t size;
    uint32_t order;
    uint32_t stfs;  // index into Stfs::Files()
};

bool byPath(const Item& a, const Item& b) { return a.path < b.path; }

void setErr(char* err, size_t n, const std::string& text) {
    if (err && n) snprintf(err, n, "%s", text.c_str());
}

std::string join(const std::string& dir, const char* name) {
    if (dir.empty() || dir[dir.size() - 1] == '/') return dir + name;
    return dir + "/" + name;
}

bool listNames(const std::string& dir, std::vector<std::string>* out) {
    DIR* d = opendir(dir.c_str());
    if (!d) return false;
    errno = 0;
    while (struct dirent* e = readdir(d)) {
        if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) out->push_back(e->d_name);
        errno = 0;
    }
    const bool ok = errno == 0;
    closedir(d);
    std::sort(out->begin(), out->end());
    return ok;
}

bool walk(const std::string& dir, const std::string& rel, int depth, std::vector<Item>* out, std::string* err) {
    std::vector<std::string> names;
    if (!listNames(dir, &names)) { *err = "cannot list " + dir; return false; }
    for (size_t i = 0; i < names.size(); i++) {
        const std::string p = join(dir, names[i].c_str());
        const std::string r = rel.empty() ? names[i] : rel + "/" + names[i];
        struct stat st;
        if (stat(p.c_str(), &st) != 0) { *err = "cannot stat " + p; return false; }
        if (S_ISDIR(st.st_mode)) {
            if (depth >= MAX_DEPTH) { *err = "folders nested too deep at " + p; return false; }
            if (!walk(p, r, depth + 1, out, err)) return false;
        } else if (S_ISREG(st.st_mode)) {
            if (out->size() >= MAX_FILES) { *err = "too many files"; return false; }
            Item it = {r, (uint64_t)st.st_size, 0, 0};
            out->push_back(it);
        }
    }
    return true;
}

char lower(char c) { return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c; }

bool sameIgnoringCase(const std::string& a, const char* b) {
    size_t i = 0;
    for (; i < a.size() && b[i]; i++)
        if (lower(a[i]) != lower(b[i])) return false;
    return i == a.size() && !b[i];
}

FILE* openRead(const std::string& path) {
    FILE* f = fopen(path.c_str(), "rb");
    if (f) setvbuf(f, nullptr, _IOFBF, IO_BUFFER);
    return f;
}

}  // namespace

struct XvcSource {
    std::string root;
    bool package = false;
    x360conv::Stfs stfs;
    std::vector<Item> items;
    std::vector<XvcEntry> entries;  // points into items
};

struct XvcFile {
    FILE* f = nullptr;
    bool package = false;
    uint64_t size = 0;
    uint64_t at = 0;                // position of f, to skip needless seeks (they drop the stdio buffer)
    uint64_t cursor = 0;            // xvc_file_read
    std::vector<uint32_t> blocks;   // package only
    int error = XVC_SRC_OK;
};

extern "C" {

XvcSource* xvc_source_open(const char* path, int* code, char* err, size_t errn) {
    int dummy;
    if (!code) code = &dummy;
    *code = XVC_SRC_IOERR;
    struct stat st;
    if (!path || !*path || stat(path, &st) != 0) { setErr(err, errn, std::string("cannot open ") + (path ? path : "")); return nullptr; }
    XvcSource* s = new XvcSource;
    s->root = path;
    std::string why;
    if (S_ISDIR(st.st_mode)) {
        if (!walk(s->root, "", 0, &s->items, &why)) { setErr(err, errn, why); delete s; return nullptr; }
        std::sort(s->items.begin(), s->items.end(), byPath);
        for (size_t i = 0; i < s->items.size(); i++) s->items[i].order = (uint32_t)i;
    } else {
        s->package = true;
        if (!s->stfs.OpenFile(s->root, &why)) {
            *code = why.compare(0, 6, "cannot") == 0 ? XVC_SRC_IOERR : XVC_SRC_BADPKG;
            setErr(err, errn, why);
            delete s;
            return nullptr;
        }
        FILE* t = openRead(s->root);
        const bool whole = t && s->stfs.CheckTable(t, &why);
        if (t) fclose(t);
        if (!whole) {
            *code = t ? XVC_SRC_BADPKG : XVC_SRC_IOERR;
            setErr(err, errn, t ? why : "cannot open " + s->root);
            delete s;
            return nullptr;
        }
        const std::vector<x360conv::StfsEntry>& files = s->stfs.Files();
        std::vector<Item> all;
        for (size_t i = 0; i < files.size(); i++) {
            if (files[i].dir) continue;
            Item it = {files[i].path, files[i].size, files[i].start, (uint32_t)i};
            all.push_back(it);
        }
        // a repeated path keeps the last entry, as unpacking to a folder would
        std::stable_sort(all.begin(), all.end(), byPath);
        for (size_t i = 0; i < all.size(); i++)
            if (i + 1 == all.size() || all[i + 1].path != all[i].path) s->items.push_back(all[i]);
    }
    s->entries.resize(s->items.size());
    for (size_t i = 0; i < s->items.size(); i++) {
        XvcEntry e = {s->items[i].path.c_str(), s->items[i].size, s->items[i].order};
        s->entries[i] = e;
    }
    *code = XVC_SRC_OK;
    return s;
}

void xvc_source_close(XvcSource* s) { delete s; }
int xvc_source_is_package(const XvcSource* s) { return s->package ? 1 : 0; }
uint32_t xvc_source_count(const XvcSource* s) { return (uint32_t)s->entries.size(); }

const XvcEntry* xvc_source_entry(const XvcSource* s, uint32_t i) {
    return i < s->entries.size() ? &s->entries[i] : nullptr;
}

int64_t xvc_source_find(const XvcSource* s, const char* path) {
    Item key = {path, 0, 0, 0};
    std::vector<Item>::const_iterator it = std::lower_bound(s->items.begin(), s->items.end(), key, byPath);
    if (it != s->items.end() && it->path == key.path) return it - s->items.begin();
    for (size_t i = 0; i < s->items.size(); i++)
        if (sameIgnoringCase(s->items[i].path, path)) return (int64_t)i;
    return -1;
}

XvcFile* xvc_file_open(const XvcSource* s, uint32_t i, char* err, size_t errn) {
    if (i >= s->items.size()) { setErr(err, errn, "no such file"); return nullptr; }
    const Item& it = s->items[i];
    const std::string real = s->package ? s->root : join(s->root, it.path.c_str());
    XvcFile* f = new XvcFile;
    f->package = s->package;
    f->size = it.size;
    f->f = openRead(real);
    std::string why;
    if (!f->f) why = "cannot open " + real;
    else if (s->package) s->stfs.MapBlocks(s->stfs.Files()[it.stfs], f->f, &f->blocks, &why);
    else {
        struct stat st;
        if (stat(real.c_str(), &st) != 0 || (uint64_t)st.st_size != it.size) why = "file changed or cut short: " + it.path;
    }
    if (!why.empty()) {
        setErr(err, errn, why);
        xvc_file_close(f);
        return nullptr;
    }
    f->at = ~(uint64_t)0;  // MapBlocks moved it
    return f;
}

void xvc_file_close(XvcFile* f) {
    if (!f) return;
    if (f->f) fclose(f->f);
    delete f;
}

uint64_t xvc_file_size(const XvcFile* f) { return f->size; }

int xvc_file_read_at(XvcFile* f, uint64_t off, void* dst, size_t n, size_t* got) {
    size_t done = 0;
    int rc = XVC_SRC_OK;
    if (off >= f->size) n = 0;
    else if (n > f->size - off) n = (size_t)(f->size - off);
    while (done < n) {
        const uint64_t pos = off + done;
        uint64_t src = pos;
        size_t run = n - done;
        if (f->package) {  // one fread per stretch of blocks that sit next to each other in the package
            size_t b = (size_t)(pos / BLOCK);
            const uint32_t in = (uint32_t)(pos % BLOCK);
            src = (uint64_t)f->blocks[b] * BLOCK + in;
            size_t avail = BLOCK - in;
            while (avail < run && b + 1 < f->blocks.size() && f->blocks[b + 1] == f->blocks[b] + 1) { avail += BLOCK; b++; }
            if (run > avail) run = avail;
        }
        if (f->at != src && fseek(f->f, (long)src, SEEK_SET) != 0) { f->at = ~(uint64_t)0; rc = XVC_SRC_IOERR; break; }
        const size_t r = fread((uint8_t*)dst + done, 1, run, f->f);
        done += r;
        f->at = src + r;
        if (r != run) {
            clearerr(f->f);
            f->at = ~(uint64_t)0;
            rc = XVC_SRC_IOERR;
            break;
        }
    }
    if (got) *got = done;
    if (rc != XVC_SRC_OK && f->error == XVC_SRC_OK) f->error = rc;
    return rc;
}

size_t xvc_file_read(void* file, void* dst, size_t n) {
    XvcFile* f = (XvcFile*)file;
    if (f->error != XVC_SRC_OK) return 0;
    size_t got = 0;
    xvc_file_read_at(f, f->cursor, dst, n, &got);
    f->cursor += got;
    return got;
}

void xvc_file_rewind(XvcFile* f) {
    f->cursor = 0;
    f->error = XVC_SRC_OK;
}

int xvc_file_error(const XvcFile* f) { return f->error; }

}  // extern "C"

namespace {

bool isPackage(const std::string& path, uint32_t titleId) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    uint8_t h[0x364];
    const size_t n = fread(h, 1, sizeof h, f);
    fclose(f);
    if (n < 4 || (memcmp(h, "LIVE", 4) && memcmp(h, "CON ", 4) && memcmp(h, "PIRS", 4))) return false;
    if (!titleId) return true;
    if (n < sizeof h) return false;
    const uint32_t id = ((uint32_t)h[0x360] << 24) | ((uint32_t)h[0x361] << 16) | ((uint32_t)h[0x362] << 8) | h[0x363];
    return id == titleId;
}

int search(const std::string& dir, int left, uint32_t titleId, void (*found)(void*, const char*), void* user) {
    std::vector<std::string> names;
    if (!listNames(dir, &names)) return XVC_SRC_IOERR;
    int count = 0;
    for (size_t i = 0; i < names.size(); i++) {
        const std::string p = join(dir, names[i].c_str());
        struct stat st;
        if (stat(p.c_str(), &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) {
            if (left <= 0) continue;
            const int n = search(p, left - 1, titleId, found, user);
            if (n > 0) count += n;
        } else if (S_ISREG(st.st_mode) && isPackage(p, titleId)) {
            if (found) found(user, p.c_str());
            count++;
        }
    }
    return count;
}

}  // namespace

extern "C" int xvc_find_packages(const char* root, int max_depth, uint32_t title_id,
                                 void (*found)(void* user, const char* path), void* user) {
    return search(root, max_depth > MAX_DEPTH ? MAX_DEPTH : max_depth, title_id, found, user);
}
