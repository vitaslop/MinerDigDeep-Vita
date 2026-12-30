// FW: core. Origin: miner-dig-deep-vita/vita/src/x360/xna/content.cpp (copied; includes rewritten to <xna/...>).
#include <xna/content.h>
#include <cctype>
#include <cstdio>
#include <xna/json_mini.h>
#include <xna/loadtimer.h>  // FW: perf
#include "content_preload.h"
#include "lz4_block.h"

namespace xna {

static bool readFile(const std::string& p, std::string* out) {
    LoadStep step(xk::LoadTimer::kRead);  // FW: perf
    FILE* f = fopen(p.c_str(), "rb");
    if (f) setvbuf(f, nullptr, _IONBF, 0);  // whole-file read: skip stdio buffering (Artoon: 3.7 -> 12 MB/s on Vita)
    if (!f) return false;
    out->clear();
    // FW: one big fread (size from fseek/ftell); 8 KB appends cost ~290 ms per 1 MB file on the Vita (BME2). Chunk loop only if size is unknown.
    if (fseek(f, 0, SEEK_END) == 0) {
        const long sz = ftell(f);
        if (sz > 0 && fseek(f, 0, SEEK_SET) == 0) {
            out->resize((size_t)sz);
            const size_t got = fread(&(*out)[0], 1, (size_t)sz, f);
            const bool whole = got == (size_t)sz;  // FW: a short read is a failure, not a truncated asset (N3)
            if (!whole) out->clear();
            fclose(f);
            load::Files(1, got);
            return whole;
        }
        fseek(f, 0, SEEK_SET);
    }
    char buf[8192];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) out->append(buf, n);
    const bool whole = !ferror(f);  // FW: a read error is a failure, not a shortened file (READ-ERROR-SHORT)
    fclose(f);
    load::Files(1, out->size());
    if (!whole) out->clear();
    return whole;
}

static std::string baseStem(const std::string& key) {
    size_t s = key.find_last_of('/');
    std::string b = s == std::string::npos ? key : key.substr(s + 1);
    size_t d = b.find_last_of('.');
    if (d != std::string::npos) b = b.substr(0, d);
    return b;
}

std::string ContentManager::Normalize(const std::string& path) {
    std::string r;
    for (size_t i = 0; i < path.size(); i++) {
        char c = path[i];
        if (c == '\\') c = '/';
        c = (char)std::tolower((unsigned char)c);
        if (c == '/' && !r.empty() && r[r.size() - 1] == '/') continue;
        r += c;
    }
    while (r.compare(0, 2, "./") == 0) r.erase(0, 2);
    if (!r.empty() && r[0] == '/') r.erase(0, 1);
    if (r.compare(0, 8, "content/") == 0) r.erase(0, 8);
    if (r.size() > 4 && r.compare(r.size() - 4, 4, ".xnb") == 0) r.erase(r.size() - 4);
    return r;
}

ContentManager::ContentManager(const std::string& root) : root_(root) {
    if (!root_.empty() && root_[root_.size() - 1] != '/') root_ += '/';
    shaderDir_ = root_ + "shaders";
    std::string text;
    if (!readFile(root_ + "manifest.json", &text)) { error_ = "manifest.json not found in " + root_; return; }
    json::Value m;
    if (!json::Parse(text, &m)) { error_ = "manifest.json: parse error"; return; }
    const json::Value* ent = m.get("entries");
    if (!ent || ent->t != json::Value::Obj) { error_ = "manifest.json: no entries"; return; }
    for (std::map<std::string, json::Value>::const_iterator it = ent->o.begin(); it != ent->o.end(); ++it) {
        Entry e;
        const json::Value& v = it->second;
        if (const json::Value* x = v.get("kind")) e.kind = x->str();
        if (const json::Value* x = v.get("file")) e.file = x->str();
        if (const json::Value* x = v.get("png")) e.png = x->str();
        if (const json::Value* x = v.get("dxt")) e.dxt = x->str();
        if (const json::Value* x = v.get("w")) e.w = (int)x->num();
        if (const json::Value* x = v.get("h")) e.h = (int)x->num();
        if (const json::Value* x = v.get("duration_ms")) e.durationMs = (int)x->num();
        if (const json::Value* x = v.get("loop_length")) e.loop = x->num() > 0;
        entries_[Normalize(it->first)] = e;
    }
    ok_ = true;
}

// FW: precompressed DXT, 20-byte header (see docs/DXT_TEXTURES.md)
void detail::ReadDxt(const std::string& path, Prepared* p) {
    std::string raw;
    if (!readFile(path, &raw) || raw.size() <= 20) return;
    const uint8_t* b = (const uint8_t*)raw.data();
    auto u32 = [&](int o) { return (uint32_t)b[o] | ((uint32_t)b[o + 1] << 8) | ((uint32_t)b[o + 2] << 16) | ((uint32_t)b[o + 3] << 24); };
    if (u32(0) == 0x54584458u) {  // "XDXT"
        p->blocks.assign(b + 20, b + raw.size());
    } else if (u32(0) == 0x4C584458u && raw.size() > 24) {  // "XDXL": u32 raw size, then one LZ4 block
        const uint32_t size = u32(20);
        if (size > 0 && size <= (32u << 20)) {  // larger than any 4096x4096 DXT5 chain: corrupt
            p->blocks.resize(size);
            LoadStep step(xk::LoadTimer::kUnpack);  // FW: perf
            if (!detail::Lz4DecodeBlock(b + 24, raw.size() - 24, p->blocks.data(), size)) p->blocks.clear();
        }
    }
    p->dw = (int)u32(4); p->dh = (int)u32(8); p->fmt = (int)u32(12); p->mips = (int)u32(16);
}

void detail::DecodeFile(Backend* be, const std::string& path, Prepared* p) {
    LoadStep step(xk::LoadTimer::kUnpack);  // FW: perf. image read and decode are one backend call
    if (!be->DecodeImage(path, &p->w, &p->h, &p->px)) { p->px.clear(); return; }
    p->opaque = p->w > 0 && p->h > 0;  // same scan as Texture2D(w, h, rgba)
    for (size_t i = 3, n = (size_t)p->w * p->h * 4; i < n && p->opaque; i += 4) p->opaque = p->px[i] == 255;
}

ContentManager::~ContentManager() {}

bool ContentManager::Exists(const std::string& path) const { return entries_.count(Normalize(path)) != 0; }

int ContentManager::Count(const std::string& kind) const {
    int n = 0;
    for (std::map<std::string, Entry>::const_iterator it = entries_.begin(); it != entries_.end(); ++it)
        if (it->second.kind == kind) n++;
    return n;
}

const ContentManager::Entry* ContentManager::find(const std::string& path, const char* kind) {
    std::map<std::string, Entry>::const_iterator it = entries_.find(Normalize(path));
    if (it == entries_.end()) { error_ = "content not found: " + path; return nullptr; }
    if (it->second.kind != kind) { error_ = "content '" + path + "' is a " + it->second.kind + ", not a " + kind; return nullptr; }
    return &it->second;
}

Texture2D* ContentManager::LoadTexture(const std::string& path) {
    std::string key = Normalize(path);
    std::map<std::string, std::unique_ptr<Texture2D> >::iterator c = textures_.find(key);
    if (c != textures_.end()) return c->second.get();
    const Entry* e = find(path, "texture");
    if (!e) return nullptr;
    LoadAsset asset(key.c_str());  // FW: perf
    detail::Prepared p;
    const bool preloaded = preload_ && preload_->take(key, &p);
    std::unique_ptr<Texture2D> t;
    if (!e->dxt.empty()) {  // FW: precompressed DXT; falls back to e->file when unsupported
        if (!preloaded) detail::ReadDxt(root_ + e->dxt, &p);
        if (!p.blocks.empty()) {
            // FW: TEX-BUDGET-DXT: the 64 KB floor is the 256x256 floor of the RGBA path below; budget 0 = old synchronous upload
            const bool defer = Texture2D::UploadBudgetMs() > 0 && p.blocks.size() >= 64 * 1024;
            std::unique_ptr<Texture2D> c(defer ? Texture2D::CreateDeferredCompressed(p.dw, p.dh, p.fmt, p.blocks.data(), p.blocks.size(), p.mips)
                                               : new Texture2D(p.dw, p.dh, p.fmt, p.blocks.data(), p.blocks.size(), p.mips));
            if (c->Handle()) { Texture2D* r = c.get(); textures_[key] = std::move(c); return r; }
        }
        if (e->file.empty()) { error_ = "cannot load dxt " + root_ + e->dxt; return nullptr; }
    }
    if (p.px.empty()) detail::DecodeFile(GetBackend(), root_ + e->file, &p);
    if (!p.px.empty()) {
        // FW: tex-upload-budget. Big textures upload in bands when the budget is on (default off = old synchronous path).
        if (Texture2D::UploadBudgetMs() > 0 && (size_t)p.w * p.h * 4 >= 256 * 1024) t.reset(Texture2D::CreateDeferred(p.w, p.h, p.px.data(), p.opaque));  // FW: tex-upload-budget
        else t.reset(new Texture2D(p.w, p.h, p.px.data(), p.opaque));
    } else if (GetBackend()->IsHeadless() && e->w > 0 && e->h > 0) {
        t.reset(new Texture2D(e->w, e->h, nullptr));  // host tests: size from the manifest, no pixels
    } else {
        error_ = "cannot decode " + root_ + e->file;
        return nullptr;
    }
    Texture2D* r = t.get();
    textures_[key] = std::move(t);
    return r;
}

SpriteFont* ContentManager::LoadFont(const std::string& path) {
    std::string key = Normalize(path);
    std::map<std::string, std::unique_ptr<SpriteFont> >::iterator c = fonts_.find(key);
    if (c != fonts_.end()) return c->second.get();
    const Entry* e = find(path, "font");
    if (!e) return nullptr;
    std::string text;
    if (!readFile(root_ + e->file, &text)) { error_ = "cannot read " + root_ + e->file; return nullptr; }
    int w = 0, h = 0;
    std::vector<uint8_t> px;
    Texture2D* page = nullptr;
    if (GetBackend()->DecodeImage(root_ + e->png, &w, &h, &px)) page = new Texture2D(w, h, &px[0]);
    else if (GetBackend()->IsHeadless() && e->w > 0 && e->h > 0) page = new Texture2D(e->w, e->h, nullptr);
    else { error_ = "cannot decode " + root_ + e->png; return nullptr; }
    std::unique_ptr<SpriteFont> f(new SpriteFont(page, true, 0, 0, -1));
    std::string err;
    if (!SpriteFont::ParseJson(text, f.get(), &err)) { error_ = err; return nullptr; }
    SpriteFont* r = f.get();
    fonts_[key] = std::move(f);
    return r;
}

SoundEffect* ContentManager::LoadSoundEffect(const std::string& path) {
    std::string key = Normalize(path);
    std::map<std::string, std::unique_ptr<SoundEffect> >::iterator c = sounds_.find(key);
    if (c != sounds_.end()) return c->second.get();
    const Entry* e = find(path, "sound");
    if (!e) return nullptr;
    LoadAsset asset(key.c_str());  // FW: perf
    LoadStep step(xk::LoadTimer::kSound);
    std::unique_ptr<SoundEffect> s(new SoundEffect(baseStem(e->file), e->durationMs, e->loop));
    SoundEffect* r = s.get();
    sounds_[key] = std::move(s);
    return r;
}

Song* ContentManager::LoadSong(const std::string& path) {
    std::string key = Normalize(path);
    std::map<std::string, std::unique_ptr<Song> >::iterator c = songs_.find(key);
    if (c != songs_.end()) return c->second.get();
    const Entry* e = find(path, "sound");
    if (!e) return nullptr;
    LoadAsset asset(key.c_str());  // FW: perf
    LoadStep step(xk::LoadTimer::kSound);
    std::unique_ptr<Song> s(new Song(baseStem(e->file)));
    Song* r = s.get();
    songs_[key] = std::move(s);
    return r;
}

Effect* ContentManager::LoadEffect(const std::string& name) {
    std::string key = Normalize(name);
    std::map<std::string, std::unique_ptr<Effect> >::iterator c = effects_.find(key);
    if (c != effects_.end()) return c->second.get();
    LoadAsset asset(key.c_str());  // FW: perf
    std::unique_ptr<Effect> e(Effect::FromFiles(shaderDir_, baseStem(key)));
    if (!e) { error_ = "shader pair not found: " + shaderDir_ + "/" + baseStem(key) + ".vert.cg/.frag.cg"; return nullptr; }
    Effect* r = e.get();
    effects_[key] = std::move(e);
    return r;
}

bool ContentManager::ReadResource(const std::string& path, std::vector<uint8_t>* out) const {
    std::map<std::string, Entry>::const_iterator it = entries_.find(Normalize(path));
    if (it == entries_.end() || it->second.kind != "data") return false;
    std::string s;
    if (!readFile(root_ + it->second.file, &s)) return false;
    out->assign(s.begin(), s.end());
    return true;
}

}  // namespace xna
