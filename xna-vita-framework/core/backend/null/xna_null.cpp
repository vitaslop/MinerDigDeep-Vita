// FW: core. Origin: miner-dig-deep-vita/vita/src/x360/xna/xna_null.cpp (copied; includes rewritten to <xna/...>).
#include <xna_null.h>
#include <algorithm>
#include <xna/effect.h>
#include <xna/costmap.h>

namespace xna {

static NullBackend g_null;
static Backend* g_backend = nullptr;

Backend* GetBackend() { return g_backend ? g_backend : &g_null; }
void SetBackend(Backend* b) { FlushDraws(); g_backend = b; }

// FW: perf. The GPU cost map's hooks, as the Vita backend calls them.
static double CostFake(uint32_t target, const char* shader, uint32_t texture, int64_t prims, bool blend) {
    if (!CostMapRunning()) return 0;
    xk::CostDraw d;
    d.shader = shader; d.texture = texture; d.prims = prims; d.blend = blend;
    return CostMapDraw(target, 0, 0, d) == xk::CostMap::kSkip ? 0.0 : 0.01 * (double)prims;
}

void NullBackend::Present() {
    presents++;
    if (!CostMapRunning()) return;
    CostMapFrameEnd(costFrameMs, 1.0 + costFrameMs);
    costFrameMs = 0;
    if (CostMapRunning()) CostMapFrameBegin();
}

void NullBackend::DrawBatch(const BatchInfo& info, const Vertex* quads, int quadCount) {
    DrawRecord r;
    r.texture = info.texture;
    r.target = info.target;
    r.blend = info.blend;
    if (info.effect) r.effect = info.effect->Name();
    r.verts.assign(quads, quads + quadCount * 4);
    draws.push_back(r);
    costFrameMs += CostFake(info.target, info.effect ? info.effect->Name().c_str() : "sprite", info.texture, (int64_t)quadCount * 2,
                            info.blend != BlendMode::None);
    OpRecord o;
    o.kind = 1;
    o.target = info.target;
    o.draw = (int)draws.size() - 1;
    ops.push_back(o);
}

// FW: FW-H4-CORE-GFX3D
uint32_t NullBackend::CreateBuffer3D(bool, size_t bytes) {
    static uint32_t next = 1;  // never reused: a stale handle is caught
    buffers3D[next].assign(bytes, 0);
    return next++;
}

bool NullBackend::UpdateBuffer3D(uint32_t buffer, size_t offset, const void* data, size_t bytes) {
    std::map<uint32_t, std::vector<uint8_t> >::iterator it = buffers3D.find(buffer);
    if (it == buffers3D.end() || !data || offset > it->second.size() || bytes > it->second.size() - offset) return false;
    const uint8_t* p = static_cast<const uint8_t*>(data);
    std::copy(p, p + bytes, it->second.begin() + (std::ptrdiff_t)offset);
    return true;
}

bool NullBackend::DrawPrimitives3D(const Draw3D& d) {
    costFrameMs += CostFake(d.target, "basic3d", d.basic->textured ? d.basic->texture : 0, (d.indexCount ? d.indexCount : d.vertexCount) / 3, false);
    Draw3DRecord r;
    r.d = d;
    r.basic = *d.basic;
    r.attribs.assign(d.attribs, d.attribs + d.attribCount);
    const size_t at = (size_t)d.baseVertex * (size_t)d.stride, bytes = (size_t)d.vertexCount * (size_t)d.stride;
    const uint8_t* v = static_cast<const uint8_t*>(d.userVertices);
    if (d.vertexBuffer) {
        const std::vector<uint8_t>& b = buffers3D[d.vertexBuffer];
        if (at + bytes > b.size()) return false;
        v = b.data();
    }
    r.verts.assign(v + at, v + at + bytes);
    for (int i = 0; i < d.indexCount; i++) {
        uint16_t x = 0;
        const size_t n = (size_t)d.startIndex + (size_t)i;
        if (d.indexBuffer) {
            const std::vector<uint8_t>& b = buffers3D[d.indexBuffer];
            if (n * 2 + 2 > b.size()) return false;
            x = (uint16_t)(b[n * 2] | (b[n * 2 + 1] << 8));
        } else x = d.userIndices[n];
        if (x >= d.vertexCount) return false;
        r.indices.push_back(x);
    }
    r.d.userVertices = nullptr; r.d.userIndices = nullptr; r.d.attribs = nullptr; r.d.basic = nullptr;
    r.drawsBefore = draws.size();
    draws3D.push_back(r);
    return true;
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
