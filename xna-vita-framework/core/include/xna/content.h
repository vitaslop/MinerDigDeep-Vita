// FW: core. Origin: miner-dig-deep-vita/vita/src/x360/xna/content.h (copied; includes rewritten to <xna/...>).
// ContentManager over a pack360 --native folder (manifest.json: lowercase content path -> file/kind/size, K2).
// Paths are case-insensitive, '\' and '/' are the same, a trailing ".xnb" and a leading "content/" are ignored, so the 360
// code's own strings ("Tiles/Dirt_Weak_3") work unchanged. Loaded objects are cached and owned by the manager.
#pragma once
#include <map>
#include <memory>
#include <string>
#include <vector>
#include <xna/effect.h>
#include <xna/sound.h>
#include <xna/sprite_font.h>
#include <xna/texture.h>

namespace xna {

namespace detail { struct TexturePreloader; }  // FW: core/src/content_preload.h

class ContentManager {
public:
    // root = folder holding manifest.json. Check Ok() afterwards; Error() says why not.
    explicit ContentManager(const std::string& root);
    ~ContentManager();
    bool Ok() const { return ok_; }
    const std::string& Error() const { return error_; }
    const std::string& Root() const { return root_; }
    void SetShaderDir(const std::string& dir) { shaderDir_ = dir; }

    static std::string Normalize(const std::string& path);
    bool Exists(const std::string& path) const;
    int Count(const std::string& kind) const;  // entries of kind texture / font / sound / data

    // nullptr (and Error() set) if missing or undecodable. The pointers stay valid until the manager is destroyed.
    Texture2D* LoadTexture(const std::string& path);
    // FW: BME2-TEXTURE-PRELOAD (not in XNA). Reads and decodes the texture on a worker thread; the next LoadTexture of the
    // same path then only uploads it (and waits if the worker is still on it). The decoded data stays in RAM until that
    // LoadTexture, so preload what is about to be loaded, not everything. Call both from the main thread.
    void PreloadTexture(const std::string& path);
    bool TextureReady(const std::string& path);  // true = LoadTexture will not read the card or wait
    // FW: BME2-PRELOAD-THREADS: decode threads of PreloadTexture, 1..3 (default 1). Call before the first PreloadTexture; later calls are ignored.
    // One worker is slower than a loader that takes textures in order (the loader then waits for the decode); more threads decode in parallel.
    void SetPreloadThreads(int n) { preloadThreads_ = n < 1 ? 1 : (n > 3 ? 3 : n); }
    // FW: BME2-PRELOAD-BUDGET: workers start no new texture while this much decoded data is waiting for LoadTexture (default
    // 48 MiB, 0 = no limit; each worker may overshoot by one texture). Polling TextureReady starts that texture anyway.
    // Call before the first PreloadTexture.
    void SetPreloadBudget(size_t bytes) { preloadBudget_ = bytes; }
    size_t PreloadedBytes() const;  // decoded bytes waiting now (needs PreloadTexture linked in)
    SpriteFont* LoadFont(const std::string& path);
    SoundEffect* LoadSoundEffect(const std::string& path);
    Song* LoadSong(const std::string& path);
    Effect* LoadEffect(const std::string& name);
    bool ReadResource(const std::string& path, std::vector<uint8_t>* out) const;  // "Resources/scenery.xml"

    template <class T> T* Load(const std::string& path);

private:
    struct Entry {
        std::string kind, file, png, dxt;
        int w = 0, h = 0, durationMs = 0;
        bool loop = false;
    };
    const Entry* find(const std::string& path, const char* kind);
    std::unique_ptr<detail::TexturePreloader> preload_;
    int preloadThreads_ = 1;
    size_t preloadBudget_ = 48u << 20;
    std::string root_, shaderDir_, error_;
    bool ok_ = false;
    std::map<std::string, Entry> entries_;
    std::map<std::string, std::unique_ptr<Texture2D> > textures_;
    std::map<std::string, std::unique_ptr<SpriteFont> > fonts_;
    std::map<std::string, std::unique_ptr<SoundEffect> > sounds_;
    std::map<std::string, std::unique_ptr<Song> > songs_;
    std::map<std::string, std::unique_ptr<Effect> > effects_;
};

template <> inline Texture2D* ContentManager::Load<Texture2D>(const std::string& p) { return LoadTexture(p); }
template <> inline SpriteFont* ContentManager::Load<SpriteFont>(const std::string& p) { return LoadFont(p); }
template <> inline SoundEffect* ContentManager::Load<SoundEffect>(const std::string& p) { return LoadSoundEffect(p); }
template <> inline Song* ContentManager::Load<Song>(const std::string& p) { return LoadSong(p); }
template <> inline Effect* ContentManager::Load<Effect>(const std::string& p) { return LoadEffect(p); }

}  // namespace xna
