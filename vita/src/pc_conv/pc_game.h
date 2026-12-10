// Object readers for the RAW Miner Dig Deep build (Unity 2019.4, no type trees in player files), card L2j4.
// C++ port of vita/tools/convert/raw_game.py on top of unity_fs. Error-return style (no exceptions on the Vita).
#ifndef PC_CONV_PC_GAME_H
#define PC_CONV_PC_GAME_H

#include <stdint.h>
#include <map>
#include <string>
#include <utility>
#include <vector>
#include "pc_read.h"
#include "unity_fs.h"

namespace pcconv {

enum { CID_GAMEOBJECT = 1, CID_TRANSFORM = 4, CID_MATERIAL = 21, CID_TEXTURE2D = 28, CID_TEXTASSET = 49,
       CID_AUDIOCLIP = 83, CID_FONT = 128, CID_MONOBEHAVIOUR = 114, CID_SPRITE = 213, CID_PS = 198, CID_PSR = 199 };

struct Ref {
    unityfs::SerializedFile* sf;
    const unityfs::Object* o;
    Ref() : sf(NULL), o(NULL) {}
    Ref(unityfs::SerializedFile* s, const unityfs::Object* ob) : sf(s), o(ob) {}
    bool ok() const { return o != NULL; }
};
typedef std::pair<const unityfs::SerializedFile*, int64_t> Key;
inline Key KeyOf(const Ref& r) { return Key(r.sf, r.o ? r.o->path_id : 0); }

struct TexInfo {
    std::string name;
    int w, h, fmt, mips;
    uint32_t n;         // inline byte count (0 = streamed)
    uint32_t data_rel;  // offset of the inline data inside the object
    uint64_t soff;
    uint32_t ssz;
    std::string spath;
    TexInfo() : w(0), h(0), fmt(0), mips(0), n(0), data_rel(0), soff(0), ssz(0) {}
};

struct SpriteData {  // Player Sprite as stored (f32s'd where the Python does)
    std::string name;
    double rect[4], offset[2], border[4], ppu, pivot[2];
    double texture_rect[4], texture_rect_offset[2];
    Ref tex;
};

// Sprite as AssetRipper exports it (what the pack is built from).
struct SpriteRec {
    std::string name, file;
    double rect[4], pivot[2], offset[2], border[4], ppu;
    Ref tex, self;
};

struct GoData {
    std::string name;
    std::vector<Ref> comps;
    bool active;
};
struct TrData {
    Ref go;
    double rot[4], pos[3];
    std::vector<Ref> children;
    unityfs::PPtr father;
};

class Game {
public:
    Game() : env_(NULL), mono_built_(false) {}
    ~Game();
    // game_dir = install folder (one *_Data inside) or the *_Data folder itself.
    bool Open(const std::string& game_dir, std::string* err);

    std::string root, data_dir;
    std::vector<unityfs::SerializedFile*> files, bundles;
    unityfs::Env* env() { return env_; }

    std::vector<Ref> Objects(int cid, bool in_bundles) const;
    Ref ResolveRef(unityfs::SerializedFile* from, const unityfs::PPtr& p) const;

    bool ReadTexInfo(const Ref& t, TexInfo* out, std::string* err);
    // Decode mip 0 to RGBA8 top-down rows (w*h*4 bytes).
    bool LoadTexRgba(const Ref& t, const TexInfo& info, std::vector<uint8_t>* rgba, std::string* err);
    bool ReadSprite(const Ref& o, SpriteData* s, std::string* err);
    static SpriteRec ExportSprite(const SpriteData& s);
    bool ReadAudio(const Ref& o, std::string* name, std::vector<uint8_t>* fsb, std::string* err);
    bool ReadFont(const Ref& o, std::string* name, std::vector<uint8_t>* data, std::string* err);
    bool ReadTextAsset(const Ref& o, std::string* name, std::vector<uint8_t>* data, std::string* err);

    std::string ScriptName(const Ref& mono);
    std::vector<Ref> Monos(const std::string& cls);  // player-file MonoBehaviours of that script class
    // MonoBehaviour: reads the object into *buf and positions *r at the first script field; *name = m_Name.
    bool OpenMono(const Ref& o, std::vector<uint8_t>* buf, Rd* r, std::string* name, std::string* err);

    bool ReadGameObject(const Ref& o, GoData* g, std::string* err);
    bool ReadTransform(const Ref& o, TrData* t, std::string* err);
    bool ReadParticleSystem(const Ref& o, Val* v, std::string* err);
    // Renderer prefix: m_Materials resolved into `materials`, m_SortingOrder in *sorting.
    bool ReadParticleRenderer(const Ref& o, std::vector<Ref>* materials, int* sorting, std::string* err);
    struct MatData {
        std::string name;
        std::map<std::string, Ref> tex;
        std::map<std::string, std::vector<double> > col;
    };
    bool ReadMaterial(const Ref& o, MatData* m, std::string* err);

private:
    unityfs::Env* env_;
    bool mono_built_;
    std::map<std::string, std::vector<Ref> > mono_;
    std::map<std::pair<const unityfs::SerializedFile*, std::pair<int32_t, int64_t> >, std::string> scripts_;
};

// AssetRipper export file name: <>:"/\|?*, and control characters become '_'.
std::string FileName(const std::string& name);

// Particle table text (particles.txt) from the player's ParticleSystem prefabs. sprites = exported sprites (sorted),
// names = sprite object key -> pack sprite name. Defined in pc_particles.cpp.
bool BuildParticles(Game& g, const std::vector<SpriteRec>& sprites, const std::map<Key, std::string>& names,
                    std::string* out, std::string* err);

// Python float32 -> shortest repr text (convert_raw._num).
std::string NumText(double x);

}  // namespace pcconv

#endif
