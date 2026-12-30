// FW: core. Origin: miner-dig-deep-vita/vita/src/x360/xna/xna_null.h (copied; includes rewritten to <xna/...>).
// NullBackend: no GPU, no audio, no pad. Records every call so host tests (and the PC null-backend boot of K8) can assert on it.
#pragma once
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>
#include <xna/backend.h>

namespace xna {

struct DrawRecord {
    uint32_t texture, target;
    BlendMode blend;
    std::string effect;  // "" = none
    std::vector<Vertex> verts;  // 4 per quad
    int quads() const { return (int)verts.size() / 4; }
};

// K22: clears and draws in call order (kind 0 = clear, rect w < 0 = whole target; kind 1 = draws[draw]).
struct OpRecord {
    int kind = 0; uint32_t target = 0; int x = 0, y = 0, w = -1, h = -1; int draw = -1;
    Color color;  // K23: the clear colour
    bool depth = false;  // FW: FW-RT-DEPTH: the clear also reset the target's depth/stencil
};

// FW: FW-H4-CORE-GFX3D. One 3D draw with everything it pointed at copied; verts = the raw bytes from baseVertex on, indices as drawn.
struct Draw3DRecord {
    Draw3D d;  // pointers cleared
    std::vector<VertexAttrib3D> attribs;
    BasicParams3D basic;
    std::vector<uint8_t> verts;
    std::vector<uint16_t> indices;
    size_t drawsBefore = 0;  // 2D draws made before it
};
struct DepthClearRecord { uint32_t target; float depth; size_t draws3DBefore; };

struct SfxRecord { std::string name; float vol, pitch, pan; bool loop; uint32_t voice; };

class NullBackend : public Backend {
public:
    bool IsHeadless() const override { return true; }
    uint64_t stallMicros = 0;  // tests: reported once by TakeStallMicros
    uint64_t TakeStallMicros() override { const uint64_t s = stallMicros; stallMicros = 0; return s; }
    // FW: game loop. Virtual clock: tests advance nowMicros; WaitMicros "sleeps" by advancing it. PumpEvents returns false
    // after maxPumps calls (0 = never), so Game::Run terminates headless.
    uint64_t NowMicros() override { return nowMicros; }
    void WaitMicros(uint64_t us) override { nowMicros += us; waited += us; }
    bool scriptQuit = false;
    void ScriptQuit() override { scriptQuit = true; }
    bool PumpEvents() override { pumps++; return !scriptQuit && !(maxPumps && pumps >= maxPumps); }
    void Present() override;
    // FW: perf (GPU cost map). Fake times: 1 ms per frame plus 0.01 ms per quad / triangle that is not left out.
    double costFrameMs = 0;
    uint64_t nowMicros = 0, waited = 0;
    int pumps = 0, maxPumps = 0, presents = 0;
    // FW: input. Tests fill these; hasKeyboard / hasMouse = device present.
    bool hasKeyboard = false, hasMouse = false;
    KeyboardRaw keyboard;
    MouseRaw mouse;
    bool PollKeyboard(KeyboardRaw* o) override { if (!hasKeyboard) return false; *o = keyboard; return true; }
    bool PollMouse(MouseRaw* o) override { if (!hasMouse) return false; *o = mouse; return true; }
    void SetMousePosition(int x, int y) override { mouse.x = x; mouse.y = y; }
    // FW: FW-CORE-SCRIPT-CMDS: recorded script verbs (tests read them back)
    std::vector<std::string> scriptShots, scriptLogs;
    std::vector<std::pair<std::string, int>> scriptSets;
    void ScriptShot(const char* name) override { scriptShots.push_back(name); }
    bool ScriptSet(const char* key, int v) override { scriptSets.push_back(std::make_pair(std::string(key), v)); return true; }
    void ScriptLog(const char* text) override { scriptLogs.push_back(text); }
    std::vector<std::string> logLines;  // FW: FW-PASS-N17: LogLine calls, for tests
    void LogLine(const char* text) override { logLines.push_back(text); }
    float lastSetPan = 0;  // last SetSfx pan
    int compressedCreated = 0;  // FW: CreateCompressedTexture calls seen
    uint32_t CreateCompressedTexture(int w, int h, int, const uint8_t*, size_t, int) override {
        compressedCreated++; texSize[nextTex_] = std::make_pair(w, h); return nextTex_++;
    }
    uint32_t CreateTexture(int w, int h, const uint8_t*) override {
        texSize[nextTex_] = std::make_pair(w, h);  // K23: texel/pixel ratios in the fill stats
        return nextTex_++;
    }
    void SetTextureNearest(uint32_t tex) override { nearest.insert(tex); }
    void DestroyTexture(uint32_t) override { destroyedTex++; }
    int texUpdates = 0; int lastUpdW = 0, lastUpdH = 0;  // FW: Texture2D.SetData calls seen
    void UpdateTexture(uint32_t, int, int, int w, int h, const uint8_t*) override { texUpdates++; lastUpdW = w; lastUpdH = h; }
    bool DecodeImage(const std::string&, int*, int*, std::vector<uint8_t>*) override { return false; }
    uint32_t CreateRenderTarget(int w, int h, uint32_t* tex) override {
        texSize[nextTex_] = std::make_pair(w, h);
        targetSize[nextTarget_] = std::make_pair(w, h);
        {   // FW: native clamp (user 12-18): mirrors the Vita backend's uniform clamp; internal GL size only, targetSize stays the requested size
            int gw = w, gh = h;
            if (w > 960 || h > 544) {
                const double sc = (960.0 / w < 544.0 / h) ? 960.0 / w : 544.0 / h;
                gw = (int)(w * sc + 0.5); gh = (int)(h * sc + 0.5);
                if (gw < 1) gw = 1;
                if (gh < 1) gh = 1;
                if (gw >= 952) gw = 960;   // FW: user 12-20 snap, mirrors xna_vita.cpp NativeClamp
                if (gh >= 536) gh = 544;
            }
            targetGlSize[nextTarget_] = std::make_pair(gw, gh);
        }
        targetOfTex[nextTex_] = nextTarget_;
        *tex = nextTex_++;
        return nextTarget_++;
    }
    std::map<uint32_t, std::pair<int, int> > targetGlSize;   // FW: native clamp (user 12-18): backend-internal size per target
    void DestroyRenderTarget(uint32_t h) override { targetDepth.erase(h); }
    bool failDepth = false;                        // FW: FW-RT-DEPTH tests: the attach fails
    std::map<uint32_t, DepthFormat> targetDepth;   // live targets with a depth buffer
    bool AttachRenderTargetDepth(uint32_t target, DepthFormat format) override {
        if (failDepth || format == DepthFormat::None || !targetSize.count(target)) return false;
        targetDepth[target] = format;
        return true;
    }
    uint32_t CreateEffect(const std::string&, const std::string&, const std::string&) override { return nextFx_++; }
    void DestroyEffect(uint32_t) override {}
    void Clear(uint32_t target, Color c) override {
        clears.push_back(target);
        lastClear = c;
        OpRecord o;
        o.target = target;
        o.color = c;
        o.depth = targetDepth.count(target) != 0;
        ops.push_back(o);
    }
    void ClearRect(uint32_t target, Color c, int x, int y, int w, int h) override {
        clears.push_back(target);
        lastClear = c;
        OpRecord o;
        o.target = target; o.x = x; o.y = y; o.w = w; o.h = h;
        o.depth = targetDepth.count(target) != 0;
        o.color = c;
        ops.push_back(o);
    }
    // FW: FW-SCISSOR-RECT: records every SetScissor call (state + number of draws made before it).
    struct ScissorRecord { bool on; int x, y, w, h; size_t drawsBefore; };
    std::vector<ScissorRecord> scissors;
    void SetScissor(bool on, int x, int y, int w, int h) override { ScissorRecord s = {on, x, y, w, h, draws.size()}; scissors.push_back(s); }
    void DrawBatch(const BatchInfo& info, const Vertex* quads, int quadCount) override;
    // FW: FW-H4-CORE-GFX3D: buffers keep their bytes; a draw reading outside its buffer or indexing past vertexCount is refused.
    std::map<uint32_t, std::vector<uint8_t> > buffers3D;
    std::vector<Draw3DRecord> draws3D;
    std::vector<DepthClearRecord> depthClears;
    uint32_t CreateBuffer3D(bool index, size_t bytes) override;
    bool UpdateBuffer3D(uint32_t buffer, size_t offset, const void* data, size_t bytes) override;
    void DestroyBuffer3D(uint32_t buffer) override { buffers3D.erase(buffer); }
    void ClearDepth(uint32_t target, float depth) override { DepthClearRecord r = {target, depth, draws3D.size()}; depthClears.push_back(r); }
    bool DrawPrimitives3D(const Draw3D& d) override;
    int BackBufferWidth() const override { return 960; }
    int BackBufferHeight() const override { return 544; }
    uint32_t PlaySfx(const std::string& name, float vol, float pitch, float pan, bool loop) override;
    void SetSfx(uint32_t, float, float, float pan) override { lastSetPan = pan; }
    void StopSfx(uint32_t voice) override;
    bool SfxActive(uint32_t voice) override;
    void PlayMusic(const std::string& name, bool loop) override { music = name; musicLoop = loop; musicOn = true; }
    void StopMusic(int) override { musicOn = false; }
    bool musicPaused = false;
    void PauseMusic(bool p) override { musicPaused = p; }
    void SetMusicVolume(float v) override { musicVolume = v; }
    bool MusicPlaying() override { return musicOn; }
    // FW: achievements. Sounds registered at run time and the profile folder tests point at.
    std::map<std::string, size_t> registeredSfx;  // name -> frames
    std::string profileDir = "profile";
    bool RegisterSfx(const std::string& name, const int16_t*, size_t frames, int, int) override { registeredSfx[name] = frames; return true; }
    std::string ProfileDir() override { return profileDir; }
    PadState PollPad(int) override { return pad; }
    void SetVibration(int, float l, float r) override { vibLeft = l; vibRight = r; vibCalls++; }

    void Reset() { draws.clear(); sfx.clear(); clears.clear(); ops.clear(); draws3D.clear(); depthClears.clear(); }

    std::vector<DrawRecord> draws;
    std::vector<OpRecord> ops;
    std::vector<SfxRecord> sfx;
    std::vector<uint32_t> clears;
    Color lastClear;
    PadState pad;  // tests set this
    std::string music;
    bool musicLoop = false, musicOn = false;
    float musicVolume = 1;
    int destroyedTex = 0;
    float vibLeft = 0, vibRight = 0;  // last GamePad.SetVibration
    int vibCalls = 0;
    std::map<uint32_t, std::pair<int, int> > texSize, targetSize;  // K23: handle -> size (textures incl. targets' colour)
    std::map<uint32_t, uint32_t> targetOfTex;                        // K23: a target's colour texture -> the target
    std::set<uint32_t> nearest;                                      // K23: textures set to nearest filtering
    bool flipTargets = false;  // K23 tests: report bottom-up render targets as vitaGL does
    bool RenderTargetFlipsV() const override { return flipTargets; }

private:
    uint32_t nextTex_ = 1, nextTarget_ = 1, nextFx_ = 1, nextVoice_ = 1;
    std::vector<uint32_t> stopped_;
};

}  // namespace xna
