// FW: core. Origin: miner-dig-deep-vita/vita/src/x360/xna/xna_null.cpp (copied; includes rewritten to <xna/...>).
#include <xna_null.h>
#include <algorithm>
#include <xna/effect.h>

namespace xna {

static NullBackend g_null;
static Backend* g_backend = nullptr;

Backend* GetBackend() { return g_backend ? g_backend : &g_null; }
void SetBackend(Backend* b) { FlushDraws(); g_backend = b; }

void NullBackend::DrawBatch(const BatchInfo& info, const Vertex* quads, int quadCount) {
    DrawRecord r;
    r.texture = info.texture;
    r.target = info.target;
    r.blend = info.blend;
    if (info.effect) r.effect = info.effect->Name();
    r.verts.assign(quads, quads + quadCount * 4);
    draws.push_back(r);
    OpRecord o;
    o.kind = 1;
    o.target = info.target;
    o.draw = (int)draws.size() - 1;
    ops.push_back(o);
}

uint32_t NullBackend::PlaySfx(const std::string& name, float vol, float pitch, float pan, bool loop) {
    SfxRecord r;
    r.name = name; r.vol = vol; r.pitch = pitch; r.pan = pan; r.loop = loop; r.voice = nextVoice_++;
    sfx.push_back(r);
    return r.voice;
}

void NullBackend::StopSfx(uint32_t voice) { stopped_.push_back(voice); }

bool NullBackend::SfxActive(uint32_t voice) {
    return voice && voice < nextVoice_ && std::find(stopped_.begin(), stopped_.end(), voice) == stopped_.end();
}

}  // namespace xna
