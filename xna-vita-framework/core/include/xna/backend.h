// FW: core. Origin: miner-dig-deep-vita/vita/src/x360/xna/backend.h (copied; includes rewritten to <xna/...>).
// Platform seam of the XNA shim: every GPU / audio / pad call of the shim goes through Backend.
// Two implementations: NullBackend (xna_null.cpp, host tests, records everything) and VitaBackend (xna_vita.cpp, vitaGL + audio + pad).
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include <xna/xna_math.h>

namespace xna {

// XNA 3.1 SpriteBlendMode: Alpha = SrcAlpha/InvSrcAlpha, Additive = SrcAlpha/One.
// Port-only (K17 lantern mask, alpha channel only, rgb untouched): AlphaSet dst.a = src.a, AlphaAdd dst.a += src.a
// (One/One, saturating), AlphaMin dst.a = min(dst.a, src.a).
// AlphaRgb (K22): rgb blended as Alpha, the target's alpha channel not written (lit layer into the lantern target).
enum class BlendMode { None = 0, Alpha = 1, Additive = 2, AlphaSet = 3, AlphaAdd = 4, AlphaMin = 5, AlphaRgb = 6 };

struct Vertex {
    float x, y, u, v;  // screen position after the Begin matrix, texture coordinates 0..1
    uint32_t rgba;     // R | G << 8 | B << 16 | A << 24
};

// FW: modules/avatar (depth-tested 3D triangles; z larger = nearer, any range within about +-1000 screen units)
struct Vertex3 {
    float x, y, z, u, v;
    uint32_t rgba;
};

// FW: modules/avatar (GPU skinning: static mesh, bone palette per draw). Position is bind-pose model space; up to 4 bones per vertex.
struct SkinVertex3 {
    float x, y, z, u, v;
    uint32_t rgba;              // R | G << 8 | B << 16 | A << 24
    uint8_t bone[4], weight[4]; // bone index (< boneCount of the draw), weight 0..255 (sum 255)
};
// FW: modules/avatar. bones: boneCount * 12 floats, three rows per bone (row r = m[r], m[4+r], m[8+r], m[12+r] of a row-vector Mat4 with World folded in).
// Screen mapping like DrawTriangles3D: x = cx + X, y = groundY - Y, z = Z * zMul + zOffset (zMul includes any depth flip sign).
// cull: 0 none, 1 drop counter-clockwise-on-screen-y-up (GL_FRONT), 2 drop clockwise (GL_BACK). tint multiplies the vertex colour (R low byte).
// FW: FW-SKIN-UVCLAMP. The UV rectangle one skin vertex may sample (u0 <= u1, v0 <= v1); the 3 vertices of a triangle carry the same one.
struct SkinUvRect { float u0, v0, u1, v1; };
// FW: AVATAR-DRAWER-LOOK. Optional lit look of a skin draw (per vertex, needs SetSkinMeshNormals on the mesh; same maths as the avatar shim's XavSkinRim program).
// Directions are in the draw's world space (the space the bone rows output); lightDir points TOWARDS the light, viewDir TOWARDS the eye.
// Defaults = the shim's (ambient 0.4, light 1 x gain 0.6, rim 0.3 pow 3, wrap 0.5, hemi 1, spec 0.12 pow 32, warm 1, skintint 1).
struct SkinLook {
    float amb[3] = {0.4f, 0.4f, 0.4f};
    float lightCol[3] = {1.f, 1.f, 1.f};      // the shim's LightColor * (gain / 0.6); the diffuse term applies the 0.6 itself, rim and spec use it as is
    float lightDir[3] = {0.f, 0.7071068f, 0.7071068f};
    float viewDir[3] = {0.f, 0.f, 1.f};
    float rimStr = 0.3f, rimPow = 3.f, warm = 1.f, skintint = 1.f;
    float wrap = 0.5f, hemi = 1.f, specStr = 0.12f, specPow = 32.f;
};
struct SkinDraw {
    const float* bones = nullptr;
    int boneCount = 0;
    float cx = 0, groundY = 0;
    float zMul = 1, zOffset = 0;
    int cull = 0;
    bool clearDepth = false;
    uint32_t tint = 0xFFFFFFFFu;
    // FW: CROWD32-FILL. clearRect: with clearDepth, reset depth only inside the pixel rect [rx0,rx1) x [ry0,ry1) (top-down, must hold every pixel
    // this draw and its props touch; empty after clipping = no clear) instead of a full-target clear. fill (measurement switches, NOT exact):
    // 1 blend off, 2 no alpha discard, 4 half-precision fragment shader. Defaults = the old draw.
    bool clearRect = false;
    float rx0 = 0, ry0 = 0, rx1 = 0, ry1 = 0;
    uint8_t fill = 0;
    // FW: FW-SKIN-UVCLAMP. Clamp each fragment's UV to the mesh's SetSkinMeshUvRects rectangles (stops MSAA edge samples reading a
    // neighbouring atlas texture). Default off, and ignored for a mesh without rectangles: the old draw.
    bool uvClamp = false;
    // FW: AVATAR-DRAWER-LOOK. Non-null and the mesh has normals: lit program. nullptr (default) = the old unlit draw, byte identical.
    const SkinLook* look = nullptr;
};

class Effect;

// FW: FW-RT-DEPTH. XNA 4.0 DepthFormat (same order). None = colour-only target.
enum class DepthFormat { None, Depth16, Depth24, Depth24Stencil8 };

struct BatchInfo {
    uint32_t texture = 0;  // backend texture handle
    BlendMode blend = BlendMode::Alpha;
    const Effect* effect = nullptr;  // null = fixed textured-quad shader
    uint32_t target = 0;   // render target handle, 0 = back buffer
};

// FW: FW-H4-CORE-GFX3D. Backend form of a <xna/gfx3d.h> draw; games use GraphicsDevice3D, not these. Only valid during the call.
enum VertexSlot3D { Slot3DPosition = 0, Slot3DTexCoord = 1, Slot3DColor = 2, Slot3DNormal = 3 };
struct VertexAttrib3D {
    uint8_t slot = 0, components = 3;  // slot: VertexSlot3D
    bool color = false;                // true: 4 normalised bytes R, G, B, A; false: `components` floats
    uint16_t offset = 0;
};
struct State3D {  // values of xna31::Blend, BlendFunction, CompareFunction and CullMode; defaults = XNA's device defaults
    uint8_t srcColor = 1, dstColor = 0, srcAlpha = 1, dstAlpha = 0, funcColor = 0, funcAlpha = 0;
    uint8_t colorWrite = 15;  // R 1, G 2, B 4, A 8
    bool depthTest = true, depthWrite = true;
    uint8_t depthFunc = 3;    // LessEqual
    uint8_t cull = 2;         // 0 none, 1 clockwise, 2 counter-clockwise (as seen on screen; clockwise faces are the front)
    bool wrapU = true, wrapV = true;
};
struct BasicParams3D {  // BasicEffect constants; matrices are row-vector rows, 3-component values are padded to 4 floats
    bool lighting = false, vertexColor = false, textured = false;
    bool flipV = false;      // sample at 1 - v (render target texture on a backend that stores targets bottom-up)
    uint32_t texture = 0;
    float world[16] = {0}, worldViewProj[16] = {0};  // clip z in 0..w (Direct3D)
    float normal[12] = {0};  // inverse transpose of world, 3 rows
    float diffuse[4] = {0}, emissive[4] = {0}, specular[4] = {0};  // specular[3] = power
    float eye[4] = {0};
    float lightDir[12] = {0}, lightDiffuse[12] = {0}, lightSpecular[12] = {0};
    float fogVector[4] = {0}, fogColor[4] = {0};
};
struct Draw3D {
    uint32_t target = 0;
    uint8_t primitive = 0;  // 0 triangle list, 1 triangle strip, 2 line list, 3 line strip
    uint32_t vertexBuffer = 0, indexBuffer = 0;
    const void* userVertices = nullptr;      // used when vertexBuffer is 0
    const uint16_t* userIndices = nullptr;   // used when indexBuffer is 0; null = not indexed
    int stride = 0;
    const VertexAttrib3D* attribs = nullptr;
    int attribCount = 0;
    int baseVertex = 0, vertexCount = 0;     // vertices from baseVertex on that the draw may read
    int startIndex = 0, indexCount = 0;      // indexCount 0 = not indexed
    State3D state;
    const BasicParams3D* basic = nullptr;    // never null
};

struct PadState {
    bool connected = true;
    bool A = false, B = false, X = false, Y = false, Back = false, Start = false, LB = false, RB = false, LS = false, RS = false;
    bool Up = false, Down = false, Left = false, Right = false;
    Vector2 LeftStick, RightStick;  // -1..1, y up, deadzone applied
    float LT = 0, RT = 0;           // 0..1
};

// FW: input. Raw keyboard / mouse snapshots a platform backend can fill (Vita: none, or PS TV / BT keyboard later).
struct KeyboardRaw { uint8_t down[256] = {0}; };  // indexed by xna::Keys value
struct MouseRaw { int x = 0, y = 0, wheel = 0; bool left = false, middle = false, right = false, x1 = false, x2 = false; };

class Backend {
public:
    virtual ~Backend() {}

    // FW: game loop. The Game loop is driven through these so it runs on any backend (NullBackend: virtual clock).
    virtual uint64_t NowMicros();                       // monotonic clock (default: std::chrono::steady_clock)
    virtual uint64_t WallMicros() { return NowMicros(); }  // FW: suspend. clock that keeps running while the app is suspended (default: NowMicros)
    virtual uint64_t ProcessMicros() { return 0; }         // FW: perf. time since the process started, for the launch load (0 = unknown)
    virtual void WaitMicros(uint64_t us) { (void)us; }  // sleep when a frame came early (default: busy loop in Game::Run)
    virtual uint64_t TakeStallMicros() { return 0; }    // FW: FW-FRAMEPAIR. time a test capture stopped the loop; Game does not catch it up
    virtual bool HasFocus() { return true; }            // FW: suspend-resume. false = app suspended / not focused (Game::IsActive follows)
    virtual bool PumpEvents() { return true; }          // false = the window / app asked to quit
    virtual void Present() {}                           // end of frame (swap)
    // FW: perf. Where StartCostMap(nullptr) writes its table (Vita: the app's data folder).
    virtual std::string CostMapPath() { return "costmap.txt"; }
    virtual void SetPresentInterval(int vblanks) { (void)vblanks; }  // FW: pacing. 1 = every vblank (60 fps), 2 = every second (30 fps); default ignored
    // FW: input. Return false = no such device (state stays default).
    virtual bool PollKeyboard(KeyboardRaw* out) { (void)out; return false; }
    virtual bool PollMouse(MouseRaw* out) { (void)out; return false; }
    virtual void SetMousePosition(int x, int y) { (void)x; (void)y; }
    virtual bool IsHeadless() const { return false; }  // true: textures need no pixels (host tests)

    // Textures. Handles are nonzero; rgba may be null (contents undefined / transparent).
    virtual uint32_t CreateTexture(int w, int h, const uint8_t* rgba) = 0;
    // FW: WEAR-ALLOC. RGBA8 texture whose texels are UNDEFINED (no zero fill); the caller must write every texel (UpdateTexture) before it is
    // sampled. Same filter/wrap as CreateTexture. Default: CreateTexture(w, h, nullptr), i.e. the old behaviour.
    virtual uint32_t CreateTextureUninit(int w, int h) { return CreateTexture(w, h, nullptr); }
    virtual void DestroyTexture(uint32_t h) = 0;
    // FW: precompressed texture (fmt 1 = DXT1, 5 = DXT5; data = mips 0..mips-1 tightly packed, largest first). 0 = unsupported.
    virtual uint32_t CreateCompressedTexture(int w, int h, int fmt, const uint8_t* data, size_t bytes, int mips) { (void)w; (void)h; (void)fmt; (void)data; (void)bytes; (void)mips; return 0; }
    // FW: TEX-BUDGET-DXT. The same texture one mip level per call, so the upload can be spread over frames. Begin: *levels = mips wanted in,
    // mips the backend keeps out; the texture is transparent until level 0 arrives. 0 = unsupported (the caller uses CreateCompressedTexture).
    virtual uint32_t BeginCompressedTexture(int w, int h, int fmt, int* levels) { (void)w; (void)h; (void)fmt; (void)levels; return 0; }
    // w, hgt = size of this level; levels arrive in order, 0 first.
    virtual void UploadCompressedLevel(uint32_t h, int fmt, int level, int w, int hgt, const uint8_t* data, size_t bytes) { (void)h; (void)fmt; (void)level; (void)w; (void)hgt; (void)data; (void)bytes; }
    // FW: Texture2D.SetData. Overwrite a sub-rectangle with tightly packed RGBA8 (w*h*4 bytes). Default: ignored.
    virtual void UpdateTexture(uint32_t h, int x, int y, int w, int hgt, const uint8_t* rgba) { (void)h; (void)x; (void)y; (void)w; (void)hgt; (void)rgba; }
    virtual bool DecodeImage(const std::string& path, int* w, int* h, std::vector<uint8_t>* rgba) = 0;
    // Render target: returns the target handle and its colour texture handle in *tex.
    virtual uint32_t CreateRenderTarget(int w, int h, uint32_t* tex) = 0;
    virtual void DestroyRenderTarget(uint32_t h) = 0;
    // FW: FW-RT-DEPTH. Give a new target a depth (and stencil) buffer, released by DestroyRenderTarget. Clear/ClearRect of such a
    // target then reset depth and stencil too; contents are only kept while it stays bound (XNA DiscardContents).
    // false = unsupported or failed: the target stays colour only.
    virtual bool AttachRenderTargetDepth(uint32_t target, DepthFormat format) { (void)target; (void)format; return false; }

    // Effects (CG vertex + fragment source). Returns 0 on failure.
    virtual uint32_t CreateEffect(const std::string& name, const std::string& vsrc, const std::string& fsrc) = 0;
    virtual void DestroyEffect(uint32_t h) = 0;

    // Frame. Clear applies to the given target (0 = back buffer).
    virtual void Clear(uint32_t target, Color c) = 0;
    // K22: clear only the rectangle (x, y, w, h; target px, y down). Callers pass a rectangle symmetric in y about the
    // target's centre when the orientation must not matter. Default: the whole target.
    virtual void ClearRect(uint32_t target, Color c, int x, int y, int w, int h) {
        (void)x; (void)y; (void)w; (void)h;
        Clear(target, c);
    }
    // FW: FW-SCISSOR-RECT. XNA ScissorTestEnable + ScissorRectangle: while enabled, DrawBatch is clipped to (x, y, w, h) in
    // target px, y down (same space as ClearRect). Callers flush pending draws first. Default: ignored (no scissor).
    virtual void SetScissor(bool enabled, int x, int y, int w, int h) { (void)enabled; (void)x; (void)y; (void)w; (void)h; }
    virtual void DrawBatch(const BatchInfo& info, const Vertex* quads, int quadCount) = 0;  // 4 vertices per quad
    // Optional: textured triangles (3 vertices each) drawn with a depth test, so no sorting is needed. clearDepth clears the depth
    // buffer first. info.texture/blend/target as DrawBatch; info.effect is ignored. Returns false if unsupported (caller sorts and uses DrawBatch).
    virtual bool DrawTriangles3D(const BatchInfo& info, const Vertex3* verts, int triCount, bool clearDepth) { (void)info; (void)verts; (void)triCount; (void)clearDepth; return false; }
    // FW: modules/avatar. GPU skinning: upload a static mesh once (0 = not supported or failed), draw it with a bone palette (false = not drawn, use the CPU path).
    virtual uint32_t CreateSkinMesh(const SkinVertex3* verts, int vertCount, const uint16_t* idx, int idxCount) { (void)verts; (void)vertCount; (void)idx; (void)idxCount; return 0; }
    virtual void DestroySkinMesh(uint32_t mesh) { (void)mesh; }
    // FW: FW-SKIN-UVCLAMP. One rectangle per vertex of the mesh (vertCount as given to CreateSkinMesh; see <xna/skin_uv.h>), used by draws
    // with SkinDraw::uvClamp. false = not supported or rejected (draws stay unclamped).
    virtual bool SetSkinMeshUvRects(uint32_t mesh, const SkinUvRect* rects, int vertCount) { (void)mesh; (void)rects; (void)vertCount; return false; }
    // FW: AVATAR-DRAWER-LOOK. One unit outward normal (3 floats) per vertex, bind-pose model space (vertCount as given to CreateSkinMesh). Default: refused (draws stay unlit).
    virtual bool SetSkinMeshNormals(uint32_t mesh, const float* n3, int vertCount) { (void)mesh; (void)n3; (void)vertCount; return false; }
    virtual bool DrawSkinMesh(const BatchInfo& info, uint32_t mesh, const SkinDraw& d) { (void)info; (void)mesh; (void)d; return false; }
    // FW: FW-H4-CORE-GFX3D. Vertex / index buffers (0 = unsupported), depth clear of a target (depth 0..1; ignored without a depth buffer) and
    // one 3D draw (false = not drawn). Draws obey SetScissor. The backend leaves its 2D state as it found it.
    virtual uint32_t CreateBuffer3D(bool index, size_t bytes) { (void)index; (void)bytes; return 0; }
    virtual bool UpdateBuffer3D(uint32_t buffer, size_t offset, const void* data, size_t bytes) { (void)buffer; (void)offset; (void)data; (void)bytes; return false; }
    virtual void DestroyBuffer3D(uint32_t buffer) { (void)buffer; }
    virtual void ClearDepth(uint32_t target, float depth) { (void)target; (void)depth; }
    virtual bool DrawPrimitives3D(const Draw3D& d) { (void)d; return false; }
    virtual int BackBufferWidth() const = 0;
    virtual int BackBufferHeight() const = 0;

    // Audio. name = stem of the ogg (path basename without extension). Voice ids are nonzero.
    virtual uint32_t PlaySfx(const std::string& name, float vol, float pitch, float pan, bool loop) = 0;
    virtual void SetSfx(uint32_t voice, float vol, float pitch, float pan) = 0;
    virtual void StopSfx(uint32_t voice) = 0;
    virtual bool SfxActive(uint32_t voice) = 0;
    virtual void PlayMusic(const std::string& name, bool loop) = 0;
    virtual void StopMusic(int fadeMs) = 0;
    virtual void SetMusicVolume(float v) = 0;  // 0..1
    virtual bool MusicPlaying() = 0;
    virtual void PauseMusic(bool paused) { (void)paused; }  // FW: stop/continue feeding the current song (default: no-op)
    virtual void SetMusicPitch(float ratio) { (void)ratio; }  // playback ratio (360: above-ground track at 2^0.25)

    // FW: achievements. Add a sound made at run time under `name` (PlaySfx then finds it). false = unsupported.
    virtual bool RegisterSfx(const std::string& name, const int16_t* pcm, size_t frames, int channels, int rate) {
        (void)name; (void)pcm; (void)frames; (void)channels; (void)rate;
        return false;
    }
    // FW: achievements. Folder for the local gamer profile, shared by every game on the device.
    virtual std::string ProfileDir() { return "profile"; }
    // FW: achievements. Local date in the console's date format; empty = the caller's default (M/D/YYYY).
    virtual std::string FormatDate(int64_t unixSeconds) { (void)unixSeconds; return std::string(); }

    // Input
    virtual PadState PollPad(int index) = 0;
    // FW: FW-PAD-LATCH. Game calls it before every Update: a game may poll the pad several times per Update, and all of those
    // must see the same latched press. Default: nothing.
    virtual void InputTick() {}
    // GamePad.SetVibration (K19): left = large motor, right = small, 0..1. Default: no motor.
    virtual void SetVibration(int index, float left, float right) { (void)index; (void)left; (void)right; }

    // FW: FW-CORE-SCRIPT-CMDS. Hooks for the SHOT / SET / LOG verbs of an InputScript; defaults do nothing (SetScriptValue: false = key unknown).
    virtual void ScriptShot(const char* name) { (void)name; }
    virtual bool ScriptSet(const char* key, int value) { (void)key; (void)value; return false; }
    virtual void ScriptLog(const char* text) { (void)text; }
    // FW: FW-PASS-N17. One log line from core code (no newline); default drops it, NullBackend records it, the Vita backend writes it to its log.
    virtual void LogLine(const char* text) { (void)text; }
    // FW: O198. Free bytes on the device that holds <path>; -1 = unknown (default). Any thread; may be a card access.
    virtual int64_t FreeBytes(const char* path) { (void)path; return -1; }
    virtual void ScriptQuit() {}   // FW: the QUIT verb: from now on PumpEvents returns false

    // GL render targets store row 0 at the bottom: sampling one with XNA's top-left uv shows it upside down (vitaGL: true).
    virtual bool RenderTargetFlipsV() const { return false; }
    // K23: sample this texture with nearest filtering (the presampled dirt atlas is read 1:1 at texel centres).
    virtual void SetTextureNearest(uint32_t tex) { (void)tex; }
    // K23 self-check: read back a rectangle of a target (0 = back buffer; target px, y down, rows top to bottom, RGBA8).
    // false = not supported (host null backend).
    virtual bool ReadTargetPixels(uint32_t target, int x, int y, int w, int h, std::vector<uint8_t>* rgba) {
        (void)target; (void)x; (void)y; (void)w; (void)h; (void)rgba;
        return false;
    }
};

Backend* GetBackend();        // never null: the NullBackend until SetBackend is called
void SetBackend(Backend* b);  // not owned; nullptr restores the NullBackend

// Batch merging (K16): with it on, consecutive DrawBatch calls with the same texture / blend / effect / target are
// joined into one backend draw (same order, same state: exact). Pending quads go out on FlushDraws(), which the shim
// calls before anything that could change what they draw (Clear, SetRenderTarget, Effect setters, texture delete);
// the game calls it at the end of its Draw. Off by default (tests of single SpriteBatches see End() draw at once).
void SetBatchMerge(bool on);
bool BatchMergeOn();
void FlushDraws();
// Raw quads (4 vertices each, any shape) through the same merge path as SpriteBatch (K17 lantern mask geometry).
void SubmitQuads(const BatchInfo& info, const Vertex* quads, int quadCount);
// FW: SpriteBatch::flush timing split (diagnostic, default off). Microseconds summed since the last Take; Take resets.
struct SpriteBatchProfData { uint64_t sortUs, copyUs, submitUs; uint32_t flushes, runs, quads; };
void SetSpriteBatchProf(bool on);
SpriteBatchProfData TakeSpriteBatchProf();

}  // namespace xna
