// vitaGL batched sprite renderer: one vertex array per atlas, orthographic camera in world units, visible-area-only mine drawing.
// Lit/unlit split uses the stencil buffer (light circle = SpriteMask); layer order follows docs/REF_tiles.md section 3.
#include "../collection.h"
#include "render.h"
#include "pack.h"
#include "tile_logic.h"
#include "surface_logic.h"
#include "surface_data.h"
#include "render_stats.h"
#include "fast_logic.h"
#include <vitaGL.h>
#include <psp2/gxm.h>
#include <psp2/kernel/processmgr.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <vector>
#include <string>

namespace mdd_render {
namespace {
RenderStats g_stats;  // L2b counters (no behaviour change)

const int kMaxQuadsPerDraw = 8000;
const float kUnlitDirt = 0.46f, kUnlitBorder = 0.462f, kBackground = 0.369f;
const float kBlueprintLight = 5.0f;  // GameObject/Light.prefab: the Circle mask at scale 5 on every blueprint cell (World.cs)
const float kMaxDt = 1.0f / 3.0f;    // Unity Time.maximumDeltaTime default

// "Game/supersample" (disassembled from the game's D3D11 blob): 4 bilinear taps along the u-derivative, averaged, times the
// vertex colour. The game's textures have no mipmaps, so the tap bias (-1) has no effect and tex2D is exact. Atlas v runs
// downward, so the v offset is negated and scaled by atlas w/h (exact for square source textures, like the tile sprites).
const char* kSuperVs =
    "void main(float2 aPos, float2 aUv, float4 aCol, uniform float4 uXform,\n"
    "          out float4 vPos : POSITION, out float2 vUv : TEXCOORD0, out float4 vCol : COLOR) {\n"
    "    vPos = float4(aPos * uXform.xy + uXform.zw, 0.0, 1.0); vUv = aUv; vCol = aCol;\n"
    "}\n";
const char* kSuperFs =
    "float4 main(float2 vUv : TEXCOORD0, float4 vCol : COLOR, uniform sampler2D uTex, uniform float uAspect) : COLOR {\n"
    "    float dx = ddx(vUv.x), dy = ddy(vUv.x);\n"
    "    float2 k = float2(1.0, -uAspect);\n"
    "    float4 s = tex2D(uTex, vUv + (0.125 * dx + 0.375 * dy) * k) + tex2D(uTex, vUv + (0.375 * dx - 0.125 * dy) * k)\n"
    "             + tex2D(uTex, vUv - (0.125 * dx + 0.375 * dy) * k) + tex2D(uTex, vUv - (0.375 * dx - 0.125 * dy) * k);\n"
    "    return s * 0.25 * vCol;\n"
    "}\n";

struct Vert { float x, y, u, v; uint32_t c; };
typedef std::vector<Vert> VertList;

struct Ids {
    int dirtLarge, dirtBg, barrier, hardDirt, fakeDirt, fallingStone, ladder, rockRound;
    int edgeFloor, edgeWall, diagonal, convex, convexRoof, concave, concaveRoof;
    int stone[6], dmg[7], res[22], bp1[5], bp2[5];
};

struct State {
    bool ready = false;
    Pack pack;
    Ids id;
    int screenW = 960, screenH = 544;
    std::vector<GLuint> tex;
    std::vector<int> texW, texH;
    std::vector<char> texFailed;
    std::vector<VertList> batch, overlay;
    Camera cam = {0, 0, 14};
    uint16_t quadIdx[kMaxQuadsPerDraw * 6];
    int optSupersample = 1, optSurface = 1, optBpLights = 1;
    // L2k exact GPU speed-ups (1 = on; 0 = the original path): swizzled atlases, unblended opaque layers, no second
    // stencil clear. Pixel-identical by construction (see fast_logic.h and the notes at each use).
    int optSwizzle = 1, optOpaque = 1, optStClr = 1, optDirtLow = 1;
    bool stencilClean = false;         // stencil cleared to 0 by render_begin_frame, nothing written since
    std::vector<char> spriteOpaque;    // per sprite: rect + 1 texel border all alpha 255 (checked when its atlas loads)
    bool ssTried = false;
    GLuint ssProg = 0;
    GLint ssXform = -1, ssTex = -1, ssAspect = -1;
    bool surfReady = false;
    std::vector<int> surfSprite;
    std::vector<float> cloudX;  // CloudMoveEffect OriginalPosition.x per item
    std::vector<uint8_t> surfNode;  // SurfaceNode per item
    int surfCart = -1;              // item index of "sell cart"
    const SurfaceAnim* surfAnim = 0;  // this frame's WorldView.surfaceAnim
    float swayT = 0;            // "trees leaf sway" clip time, 0..4
    std::vector<LightMask> lights;
};
State g;

void note(const std::string& s) {
    FILE* f = fopen(mdd_xgc::log_path("render.log").c_str(), "a");
    if (!f) return;
    fprintf(f, "render: %s\n", s.c_str());
    fclose(f);
}

uint32_t pack_col(float r, float gg, float b, float a) {
    auto c = [](float v) { return (uint32_t)(v <= 0 ? 0 : v >= 1 ? 255 : v * 255.0f + 0.5f); };
    return c(r) | (c(gg) << 8) | (c(b) << 16) | (c(a) << 24);
}

// FW: L2k re-lays the texture bound to GL_TEXTURE_2D (just made by glTexImage2D: linear RGBA8, not drawn yet) as GXM
// swizzled. Same texels and sampler state, so every sample is bit-identical; vitaGL keeps uploads linear, which makes
// minified sampling without mipmaps (tiles drawn at 1/3-1/5 size) miss the texture cache on every row. false = left linear.
// P7: one full-size 2048 transfer is rejected (rc 0x805b0003, INVALID_VALUE), so the copy goes in square tiles of side
// min(w,h) capped by s_swzCap. Test switches (read once, first atlas): switch_steam_swzxl/swzl/swzm/swzs = cap
// 2048/1024/512/256 (default 512), switch_steam_swzprobe = try 2048/1024/512/256 on the first atlas, log each, keep the
// largest that passes. Any failure or spot-check mismatch turns the route off for the boot (no more 16 MB allocs).
int s_swzCap = -1;        // -1 = switches not read yet
bool s_swzProbe = false, s_swzDead = false;

bool data_file_exists(const char* name) {
    std::string p = std::string("ux0:data/MinerDigDeepVita/") + name;
    FILE* f = fopen(p.c_str(), "rb");
    if (!f) return false;
    fclose(f);
    return true;
}

// FW: linear RGBA8 (stride w*4) -> GXM swizzled, T x T tiles; first negative rc, or 0. *tiles = transfers issued.
int swz_copy_tiles(void* lin, void* sw, int w, int h, uint32_t T, int* tiles) {
    int n = 0, rc = 0;
    for (int ty = 0; ty < h && rc >= 0; ty += (int)T)
        for (int tx = 0; tx < w && rc >= 0; tx += (int)T) {
            uint8_t* dst = (uint8_t*)sw + (size_t)gxm_swz_index(tx, ty, w, h) * 4u;
            rc = sceGxmTransferCopy(T, T, 0, 0, SCE_GXM_TRANSFER_COLORKEY_NONE,
                                    SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR, SCE_GXM_TRANSFER_LINEAR, lin, tx, ty, w * 4,
                                    SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR, SCE_GXM_TRANSFER_SWIZZLED, dst, 0, 0, T * 4,
                                    NULL, 0, NULL);
            if (rc >= 0 && (++n & 15) == 0) sceGxmTransferFinish();   // keep the transfer queue short
        }
    sceGxmTransferFinish();
    if (tiles) *tiles = n;
    return rc < 0 ? rc : 0;
}

// FW: exactness guard: 64 texels (corners + LCG) of the swizzled copy against the linear source; returns mismatches.
int swz_mismatches(const void* sw, const void* lin, int w, int h) {
    int bad = 0;
    for (uint32_t i = 0; i < 64; i++) {
        uint32_t x, y;
        swz_check_texel(i, (uint32_t)w, (uint32_t)h, &x, &y);
        if (((const volatile uint32_t*)sw)[gxm_swz_index(x, y, w, h)] != ((const uint32_t*)lin)[(size_t)y * w + x]) bad++;
    }
    return bad;
}

bool swizzle_bound_texture(int w, int h) {
    if (s_swzCap < 0) {
        s_swzCap = data_file_exists("switch_steam_swzxl") ? 2048 : data_file_exists("switch_steam_swzl") ? 1024
                 : data_file_exists("switch_steam_swzm") ? 512 : data_file_exists("switch_steam_swzs") ? 256 : 512;
        s_swzProbe = data_file_exists("switch_steam_swzprobe");
        char m[64]; snprintf(m, sizeof m, "swizzle: tile cap=%d probe=%d", s_swzCap, (int)s_swzProbe); note(m);
    }
    if (s_swzDead) { note("swizzle: skipped (route off after an earlier failure)"); return false; }
    if (!swizzle_eligible(w, h)) { note("swizzle: not eligible (size)"); return false; }
    SceGxmTexture* gt = vglGetGxmTexture(GL_TEXTURE_2D);
    void* lin = vglGetTexDataPointer(GL_TEXTURE_2D);
    if (!gt || !lin) { note("swizzle: no gxm texture / data pointer"); return false; }
    const SceGxmTextureFormat fmt = sceGxmTextureGetFormat(gt);
    if (fmt != SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR) { char m[64]; snprintf(m, sizeof m, "swizzle: format 0x%x != ABGR", (unsigned)fmt); note(m); return false; }
    const uint32_t size = (uint32_t)w * (uint32_t)h * 4u;
    void* sw = vglAlloc(size, VGL_MEM_VRAM);
    const bool swVram = sw != 0;   // CDRAM: no CPU cache lines that could later overwrite the GPU's copy
    if (!sw) sw = vglAlloc(size, VGL_MEM_RAM);
    if (!sw) { note("swizzle: no memory, atlas left linear"); return false; }
    SceGxmTexture t;
    int ir = 0;
    if (((uintptr_t)sw & 15u) || (ir = sceGxmTextureInitSwizzled(&t, sw, fmt, w, h, 0)) < 0) { char m[80]; snprintf(m, sizeof m, "swizzle: init failed sw=%p rc=0x%x", sw, (unsigned)ir); note(m); vglFree(sw); return false; }
    if (s_swzProbe) {   // P7 probe, first eligible atlas only: every tile size on this atlas, cleared buffer each time
        s_swzProbe = false;
        const uint32_t sizes[4] = {2048, 1024, 512, 256};
        uint32_t best = 0, last = 0;
        for (int k = 0; k < 4; k++) {
            const uint32_t T = swz_tile_side(w, h, sizes[k]);
            if (T == last) continue;
            last = T;
            if (swVram) memset(sw, 0, size);   // clear so a silent no-op transfer shows as mismatches
            int tiles = 0;
            const unsigned long long t0 = sceKernelGetProcessTimeWide();
            const int rc = swz_copy_tiles(lin, sw, w, h, T, &tiles);
            const unsigned us = (unsigned)(sceKernelGetProcessTimeWide() - t0);
            const int bad = rc < 0 ? -1 : swz_mismatches(sw, lin, w, h);
            int full = -1;   // probe only: every texel (exactness evidence for the device run)
            if (rc >= 0) {
                full = 0;
                const volatile uint32_t* s = (const volatile uint32_t*)sw;
                const uint32_t* l = (const uint32_t*)lin;
                for (int y = 0; y < h; y++) for (int x = 0; x < w; x++)
                    if (s[gxm_swz_index(x, y, w, h)] != l[(size_t)y * w + x]) full++;
            }
            char m[144]; snprintf(m, sizeof m, "swizzle probe %dx%d T=%u rc=0x%x tiles=%d mismatches=%d full=%d us=%u vram=%d",
                                  w, h, (unsigned)T, (unsigned)rc, tiles, bad, full, us, (int)swVram); note(m);
            if (rc >= 0 && bad == 0 && full == 0 && T > best) best = T;
        }
        char m[64]; snprintf(m, sizeof m, "swizzle probe best T=%u", (unsigned)best); note(m);
        if (!best) { s_swzDead = true; vglFree(sw); return false; }
        s_swzCap = (int)best;
    }
    const uint32_t T = swz_tile_side(w, h, (uint32_t)s_swzCap);
    int tiles = 0;
    const unsigned long long t0 = sceKernelGetProcessTimeWide();
    const int tr = swz_copy_tiles(lin, sw, w, h, T, &tiles);
    const unsigned us = (unsigned)(sceKernelGetProcessTimeWide() - t0);
    if (tr < 0) {
        char m[112]; snprintf(m, sizeof m, "swizzle: tile transfer rc=0x%x T=%u tile=%d, route off for this boot",
                              (unsigned)tr, (unsigned)T, tiles); note(m);
        s_swzDead = true; vglFree(sw); return false;
    }
    const int bad = swz_mismatches(sw, lin, w, h);
    if (bad) {   // never ship a garbled atlas
        char m[112]; snprintf(m, sizeof m, "swizzle: spot-check %d/64 mismatches T=%u, left linear, route off for this boot",
                              bad, (unsigned)T); note(m);
        s_swzDead = true; vglFree(sw); return false;
    }
    { char m[96]; snprintf(m, sizeof m, "swizzle: ok %dx%d T=%u tiles=%d check=64/64 us=%u", w, h, (unsigned)T, tiles, us); note(m); }
    vglOverloadTexDataPointer(GL_TEXTURE_2D, sw);  // vitaGL frees sw on glDeleteTextures
    *gt = t;
    vglFree(lin);
    // InitSwizzled reset the control words: apply the sampler state again (vitaGL writes it into gxm_tex here).
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return true;
}

bool ensure_atlas(int a) {
    if (a >= (int)g.pack.atlases.size()) return g.tex[a] != 0;   // L2k2 virtual atlas: the reduced dirt texture
    if (g.tex[a]) return true;
    if (g.texFailed[a]) return false;
    Image im; std::string err;
    if (!load_png((g.pack.dir + g.pack.atlases[a].file).c_str(), &im, &err)) {
        g.texFailed[a] = 1; note(err); return false;
    }
    glGenTextures(1, &g.tex[a]);
    glBindTexture(GL_TEXTURE_2D, g.tex[a]);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, im.w, im.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, &im.rgba[0]);
    g.texW[a] = im.w; g.texH[a] = im.h;
    // GAME: L2k the layers drawn unblended when opaque (dirt pattern, cave background, barrier)
    const int opq[3] = {g.id.dirtLarge, g.id.dirtBg, g.id.barrier};
    for (int k = 0; k < 3; k++) {
        int sid = opq[k];
        if (sid < 0 || g.pack.sprites[sid].atlas != a) continue;
        const SpriteInfo& s = g.pack.sprites[sid];
        g.spriteOpaque[sid] = rect_opaque(&im.rgba[0], im.w, im.h, (int)s.x, (int)s.y, (int)s.w, (int)s.h) ? 1 : 0;
    }
    const bool swz = g.optSwizzle && swizzle_bound_texture(im.w, im.h);
    // GAME: L2k2 dirt_large (1600x1152) is drawn ~5x minified: keep a 4x4 box-reduced copy as virtual atlas #na (option dirtlow).
    if (g.id.dirtLarge >= 0 && g.pack.sprites[g.id.dirtLarge].atlas == a && g.optDirtLow) {
        const SpriteInfo& ds = g.pack.sprites[g.id.dirtLarge];
        const int dw = ds.w / 4, dh = ds.h / 4, na = (int)g.pack.atlases.size();
        std::vector<uint8_t> low((size_t)dw * dh * 4);
        for (int y = 0; y < dh; y++) for (int x = 0; x < dw; x++) {
            unsigned acc[4] = {0, 0, 0, 0};
            for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++) {
                const uint8_t* px = &im.rgba[((size_t)(ds.y + y * 4 + j) * im.w + (ds.x + x * 4 + i)) * 4];
                for (int c = 0; c < 4; c++) acc[c] += px[c];
            }
            for (int c = 0; c < 4; c++) low[((size_t)y * dw + x) * 4 + c] = (uint8_t)((acc[c] + 8) / 16);
        }
        GLuint t = 0; glGenTextures(1, &t); glBindTexture(GL_TEXTURE_2D, t);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, dw, dh, 0, GL_RGBA, GL_UNSIGNED_BYTE, &low[0]);
        g.tex[na] = t; g.texW[na] = dw; g.texH[na] = dh;
        glBindTexture(GL_TEXTURE_2D, g.tex[a]);
        note("dirtlow texture built");
    }
    char b[112];   // one line per atlas (<= 10): the texture-memory sequence of a crash log
    snprintf(b, sizeof b, "atlas %s %dx%d uploaded swz=%d", g.pack.atlases[a].file.c_str(), im.w, im.h, (int)swz);
    note(b);
    return true;
}

void push_quad(VertList& l, const float* p /*8: x,y per corner BL,BR,TR,TL*/, float u0, float v0, float u1, float v1, uint32_t c) {
    // u0,v0 = top-left uv, u1,v1 = bottom-right uv (v grows downward in the texture)
    Vert a = {p[0], p[1], u0, v1, c}, b = {p[2], p[3], u1, v1, c}, d = {p[4], p[5], u1, v0, c}, e = {p[6], p[7], u0, v0, c};
    l.push_back(a); l.push_back(b); l.push_back(d); l.push_back(e);
}

// Whole sprite at a world position, with scale/rotation about its pivot.
void emit_sprite(VertList& l, int sid, float x, float y, float sx, float sy, float rotDeg, uint32_t c) {
    if (sid < 0) return;
    const SpriteInfo& s = g.pack.sprites[sid];
    float aw = (float)g.pack.atlases[s.atlas].w, ah = (float)g.pack.atlases[s.atlas].h;
    float w = s.w / s.ppu * sx, h = s.h / s.ppu * sy;
    float lx0 = -s.pivotX * w, lx1 = (1 - s.pivotX) * w, ly0 = -s.pivotY * h, ly1 = (1 - s.pivotY) * h;
    float cs = 1, sn = 0;
    if (rotDeg != 0) { cs = cosf(rotDeg * 0.0174532925f); sn = sinf(rotDeg * 0.0174532925f); }
    float lx[4] = {lx0, lx1, lx1, lx0}, ly[4] = {ly0, ly0, ly1, ly1}, p[8];
    for (int i = 0; i < 4; i++) { p[i * 2] = x + lx[i] * cs - ly[i] * sn; p[i * 2 + 1] = y + lx[i] * sn + ly[i] * cs; }
    push_quad(l, p, s.x / aw, s.y / ah, (s.x + s.w) / aw, (s.y + s.h) / ah, c);
}

// Fills the world rect [rx0,rx1]x[ry0,ry1] with a sprite repeated on a grid whose tile lower-left corners sit at (ox + i*tw, oy + j*th).
// tw/th > 0 override the repeat size (default: the sprite's own size w/ppu x h/ppu).
void emit_tiled_core(VertList& l, const SpriteInfo& s, float aw, float ah, float rx0, float ry0, float rx1, float ry1, float ox, float oy,
                     uint32_t c, float tw, float th);
void emit_tiled(VertList& l, int sid, float rx0, float ry0, float rx1, float ry1, float ox, float oy, uint32_t c,
                float tw = 0, float th = 0) {
    if (sid < 0 || rx1 <= rx0 || ry1 <= ry0) return;
    const SpriteInfo& s = g.pack.sprites[sid];
    emit_tiled_core(l, s, (float)g.pack.atlases[s.atlas].w, (float)g.pack.atlases[s.atlas].h, rx0, ry0, rx1, ry1, ox, oy, c, tw, th);
}
void emit_tiled_core(VertList& l, const SpriteInfo& s, float aw, float ah, float rx0, float ry0, float rx1, float ry1, float ox, float oy,
                     uint32_t c, float tw, float th) {
    if (tw <= 0) tw = s.w / s.ppu;
    if (th <= 0) th = s.h / s.ppu;
    int i0 = (int)floorf((rx0 - ox) / tw), i1 = (int)ceilf((rx1 - ox) / tw);
    int j0 = (int)floorf((ry0 - oy) / th), j1 = (int)ceilf((ry1 - oy) / th);
    for (int j = j0; j < j1; j++) for (int i = i0; i < i1; i++) {
        float tx0 = ox + i * tw, ty0 = oy + j * th, tx1 = tx0 + tw, ty1 = ty0 + th;
        float px0 = tx0 > rx0 ? tx0 : rx0, py0 = ty0 > ry0 ? ty0 : ry0, px1 = tx1 < rx1 ? tx1 : rx1, py1 = ty1 < ry1 ? ty1 : ry1;
        if (px1 <= px0 || py1 <= py0) continue;
        float u0 = (s.x + (px0 - tx0) / tw * s.w) / aw, u1 = (s.x + (px1 - tx0) / tw * s.w) / aw;
        float v0 = (s.y + (ty1 - py1) / th * s.h) / ah, v1 = (s.y + (ty1 - py0) / th * s.h) / ah;
        float p[8] = {px0, py0, px1, py0, px1, py1, px0, py1};
        push_quad(l, p, u0, v0, u1, v1, c);
    }
}

bool shader_ok(GLuint obj, bool program) {
    GLint ok = 0;
    if (program) glGetProgramiv(obj, GL_LINK_STATUS, &ok); else glGetShaderiv(obj, GL_COMPILE_STATUS, &ok);
    if (ok) return true;
    char log[512] = {0};
    if (!program) glGetShaderInfoLog(obj, sizeof log - 1, NULL, log);
    note(std::string("supersample shader failed, 1-tap fallback: ") + log);
    return false;
}

// Compiles the supersample program once (runtime CG compiler, libshacccg); false = use the fixed-function path.
bool ensure_supersample() {
    if (g.ssTried) return g.ssProg != 0;
    g.ssTried = true;
    // CG source needs the CG shader types: GL_VERTEX/FRAGMENT_SHADER mark it GLSL, vitaGL then postpones the compile
    // to glLinkProgram, reports COMPILE_STATUS true, and the failed translation crashed the link (card E5).
    note("supersample shader: compiling");
    GLuint vs = glCreateShader(GL_CG_VERTEX_SHADER_EXT), fs = glCreateShader(GL_CG_FRAGMENT_SHADER_EXT);
    if (!vs || !fs) { note("supersample shader: no shader handles, 1-tap fallback"); return false; }
    glShaderSource(vs, 1, &kSuperVs, NULL); glCompileShader(vs);
    glShaderSource(fs, 1, &kSuperFs, NULL); glCompileShader(fs);
    if (!shader_ok(vs, false) || !shader_ok(fs, false)) return false;
    note("supersample shader: compiled, linking");
    GLuint p = glCreateProgram();
    glAttachShader(p, vs); glAttachShader(p, fs);
    glBindAttribLocation(p, 0, "aPos"); glBindAttribLocation(p, 1, "aUv"); glBindAttribLocation(p, 2, "aCol");
    glLinkProgram(p);
    if (!shader_ok(p, true)) return false;
    g.ssProg = p;
    g.ssXform = glGetUniformLocation(p, "uXform"); g.ssTex = glGetUniformLocation(p, "uTex");
    g.ssAspect = glGetUniformLocation(p, "uAspect");
    note("supersample shader ready");
    return true;
}

void flush_supersample(std::vector<VertList>& lists) {
    float hh = g.cam.height * 0.5f, hw = hh * (float)g.screenW / (float)g.screenH;
    glUseProgram(g.ssProg);
    glUniform4f(g.ssXform, 1.0f / hw, 1.0f / hh, -g.cam.x / hw, -g.cam.y / hh);
    glUniform1i(g.ssTex, 0);
    glEnableVertexAttribArray(0); glEnableVertexAttribArray(1); glEnableVertexAttribArray(2);
    for (size_t a = 0; a < lists.size(); a++) {
        VertList& l = lists[a];
        if (l.empty()) continue;
        if (ensure_atlas((int)a)) {
            glBindTexture(GL_TEXTURE_2D, g.tex[a]);
            glUniform1f(g.ssAspect, (float)g.texW[a] / (float)g.texH[a]);
            size_t quads = l.size() / 4;
            for (size_t q = 0; q < quads; q += kMaxQuadsPerDraw) {
                size_t n = quads - q < (size_t)kMaxQuadsPerDraw ? quads - q : kMaxQuadsPerDraw;
                const Vert* v = &l[q * 4];
                glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(Vert), &v->x);
                glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vert), &v->u);
                glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(Vert), &v->c);
                glDrawElements(GL_TRIANGLES, (GLsizei)(n * 6), GL_UNSIGNED_SHORT, g.quadIdx);
                stats_draw(g_stats, (uint32_t)n);
            }
        }
        l.clear();
    }
    glDisableVertexAttribArray(0); glDisableVertexAttribArray(1); glDisableVertexAttribArray(2);
    glUseProgram(0);
}

// opaqueSid >= 0: the lists hold only that sprite with vertex alpha 1 (dirt pattern, background, barrier); when its texels
// are verified opaque it is drawn unblended, the same pixels, and the GPU's hidden-surface removal then skips what the next
// opaque layer covers (the sky clear under the dirt, the dirt under the cave background).
void flush(std::vector<VertList>& lists, bool supersample = false, int opaqueSid = -1) {
    if (supersample && g.optSupersample && ensure_supersample()) { flush_supersample(lists); return; }
    bool noBlend = false;
    glEnable(GL_TEXTURE_2D);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    for (size_t a = 0; a < lists.size(); a++) {
        VertList& l = lists[a];
        if (l.empty()) continue;
        if (ensure_atlas((int)a)) {
            glBindTexture(GL_TEXTURE_2D, g.tex[a]);
            const bool nb = opaqueSid >= 0 && g.optOpaque && g.spriteOpaque[opaqueSid];
            if (nb != noBlend) { if (nb) glDisable(GL_BLEND); else glEnable(GL_BLEND); noBlend = nb; }
            size_t quads = l.size() / 4;
            for (size_t q = 0; q < quads; q += kMaxQuadsPerDraw) {
                size_t n = quads - q < (size_t)kMaxQuadsPerDraw ? quads - q : kMaxQuadsPerDraw;
                const Vert* v = &l[q * 4];
                glVertexPointer(2, GL_FLOAT, sizeof(Vert), &v->x);
                glTexCoordPointer(2, GL_FLOAT, sizeof(Vert), &v->u);
                glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(Vert), &v->c);
                glDrawElements(GL_TRIANGLES, (GLsizei)(n * 6), GL_UNSIGNED_SHORT, g.quadIdx);
                stats_draw(g_stats, (uint32_t)n);
            }
        }
        l.clear();
    }
    if (noBlend) glEnable(GL_BLEND);
}

// GAME: L2k2 probe (option "layertime"): glFinish around every layer flush, mean ms per layer call over 300 frames, logged via note().
static int s_lt = 0, s_ltCall = 0, s_ltFrames = 0; static double s_ltMs[32][2];
static inline double lt_now() { return (double)sceKernelGetProcessTimeWide() / 1000.0; }

enum Vis { ALWAYS, BOTH, LIT };  // BOTH = dark outside the light, normal inside; LIT = only inside the light

// opaqueSid: see flush (only for layers that emit that one sprite with alpha 1).
template <class F> void layer(Vis vis, float dark, F build, bool supersample = false, int opaqueSid = -1) {
    const int ci = s_ltCall < 32 ? s_ltCall : 31; s_ltCall++;
    double t0 = 0;
    if (vis == ALWAYS) {
        glDisable(GL_STENCIL_TEST);
        build(1.0f); if (s_lt) { glFinish(); t0 = lt_now(); }
        flush(g.batch, supersample, opaqueSid);
        if (s_lt) { glFinish(); s_ltMs[ci][0] += lt_now() - t0; }
        return;
    }
    glEnable(GL_STENCIL_TEST);
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    if (vis == BOTH) {
        glStencilFunc(GL_NOTEQUAL, 1, 0xFF);
        build(dark); if (s_lt) { glFinish(); t0 = lt_now(); }
        flush(g.batch, false, opaqueSid);
        if (s_lt) { glFinish(); s_ltMs[ci][0] += lt_now() - t0; }
    }
    glStencilFunc(GL_EQUAL, 1, 0xFF);
    build(1.0f); if (s_lt) { glFinish(); t0 = lt_now(); }
    flush(g.batch, supersample, opaqueSid);
    if (s_lt) { glFinish(); s_ltMs[ci][1] += lt_now() - t0; }
}

// All masks of the frame (player light, blueprint lights, extra lights) write stencil 1.
void draw_light_masks(const std::vector<LightMask>& ms) {
    // L2k: render_begin_frame's clear already left stencil 0 and nothing wrote it since: the second clear is a no-op.
    if (!(g.optStClr && g.stencilClean)) {
        glClearStencil(0);
        glClear(GL_STENCIL_BUFFER_BIT);
    }
    g.stencilClean = false;
    const int N = 40;
    static std::vector<GLfloat> tri;
    tri.clear();
    for (size_t k = 0; k < ms.size(); k++) {
        const LightMask& m = ms[k];
        if (m.diameter <= 0) continue;
        float rx = m.diameter * 0.5f, ry = (m.diameterY > 0 ? m.diameterY : m.diameter) * 0.5f;
        for (int i = 0; i < N; i++) {  // independent triangles, so every mask goes in one draw
            float a0 = 6.2831853f * i / N, a1 = 6.2831853f * (i + 1) / N;
            GLfloat t[6] = {m.x, m.y, m.x + cosf(a0) * rx, m.y + sinf(a0) * ry, m.x + cosf(a1) * rx, m.y + sinf(a1) * ry};
            tri.insert(tri.end(), t, t + 6);
        }
    }
    if (tri.empty()) return;
    glEnable(GL_STENCIL_TEST);
    glStencilFunc(GL_ALWAYS, 1, 0xFF);
    glStencilOp(GL_REPLACE, GL_REPLACE, GL_REPLACE);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glDisable(GL_TEXTURE_2D);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_COLOR_ARRAY);
    glEnableClientState(GL_VERTEX_ARRAY);
    glColor4f(1, 1, 1, 1);
    glVertexPointer(2, GL_FLOAT, 0, &tri[0]);
    glDrawArrays(GL_TRIANGLES, 0, (GLsizei)(tri.size() / 2));
    stats_draw(g_stats, 0);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
}

int find_or(const char* n) { return g.pack.find(n); }

// ---- Above-ground scene (world.unity AboveGroundScene, surface_data.h) ----

struct Xf { float x, y, sx, sy, cs, sn; };  // local -> world: scale, rotate, translate

void emit_xf(VertList& l, const Xf& t, float lx0, float ly0, float lx1, float ly1, float u0, float v0, float u1, float v1, uint32_t c) {
    float lx[4] = {lx0, lx1, lx1, lx0}, ly[4] = {ly0, ly0, ly1, ly1}, p[8];
    for (int i = 0; i < 4; i++) {
        float x = lx[i] * t.sx, y = ly[i] * t.sy;
        p[i * 2] = t.x + x * t.cs - y * t.sn; p[i * 2 + 1] = t.y + x * t.sn + y * t.cs;
    }
    push_quad(l, p, u0, v0, u1, v1, c);
}

// One axis of a 9-slice: pieces (local start, local end, source pixel start, source pixel end). The centre piece is
// stretched (sliced) or repeated from the low edge (tiled; tile anchor assumed bottom-left as for the dirt pattern).
struct Piece { float a, b, sa, sb; };
int slice_axis(float lo, float hi, float src0, float src1, float bLo, float bHi, float ppu, bool tiled, Piece* out, int maxN) {
    float len = hi - lo, ulo = bLo / ppu, uhi = bHi / ppu;
    if (ulo + uhi > len && ulo + uhi > 0) { float k = len / (ulo + uhi); ulo *= k; uhi *= k; }  // Unity shrinks the borders
    int n = 0;
    if (bLo > 0 && n < maxN) out[n++] = {lo, lo + ulo, src0, src0 + bLo};
    float c0 = lo + ulo, c1 = hi - uhi, s0 = src0 + bLo, s1 = src1 - bHi;
    if (c1 > c0 && s1 > s0) {
        if (!tiled) { if (n < maxN) out[n++] = {c0, c1, s0, s1}; }
        else {
            float step = (s1 - s0) / ppu;
            for (float a = c0; a < c1 - 1e-5f && n < maxN - 1; a += step) {
                float b = a + step < c1 ? a + step : c1;
                out[n++] = {a, b, s0, s0 + (b - a) / step * (s1 - s0)};
            }
        }
    }
    if (bHi > 0 && n < maxN) out[n++] = {hi - uhi, hi, src1 - bHi, src1};
    return n;
}

void surface_init() {
    if (g.surfReady) return;
    g.surfReady = true;
    g.surfSprite.resize(surface::kItemCount);
    g.cloudX.resize(surface::kItemCount);
    g.surfNode.assign(surface::kItemCount, SN_NONE);
    for (int i = 0; i < surface::kItemCount; i++) {
        g.surfSprite[i] = find_or(surface::kItems[i].sprite);
        g.cloudX[i] = surface::kItems[i].ax;
        g.surfNode[i] = (uint8_t)surface_node_for(surface::kItems[i].sprite);
        if (g.surfNode[i] == SN_CART) g.surfCart = i;
    }
}

void surface_update(float dt) {
    if (dt <= 0) return;
    if (dt > kMaxDt) dt = kMaxDt;
    g.swayT = fmodf(g.swayT + dt, surface::kSwayLength);
    for (int i = 0; i < surface::kItemCount; i++)
        if (surface::kItems[i].cloudSpeed > 0) g.cloudX[i] = cloud_advance(g.cloudX[i], surface::kItems[i].cloudSpeed, dt);
}

float sway(int curve) {
    const surface::Curve& c = surface::kCurves[curve];
    return curve_eval(&surface::kKeys[c.first], c.count, g.swayT);
}

// Emits item i into its atlas list; returns the atlas or -1 when not drawn (culled / missing sprite).
int surface_emit(int i, float vx0, float vy0, float vx1, float vy1) {
    const surface::Item& it = surface::kItems[i];
    int sid = g.surfSprite[i];
    if (sid < 0) return -1;
    const SpriteInfo& s = g.pack.sprites[sid];
    float rootX = parallax_x(g.cam.x, it.cloudSpeed > 0 ? g.cloudX[i] : it.ax, it.z);
    float ox = it.ox, oy = it.y - it.rootY, rot = it.rot;
    if (it.rootCurve >= 0) {  // tree root sway carries the leaves (scene root rotation is 0)
        float ra = sway(it.rootCurve), c = cosf(ra * 0.0174532925f), n = sinf(ra * 0.0174532925f);
        float x = ox * c - oy * n, y = ox * n + oy * c; ox = x; oy = y; rot += ra;
    }
    if (it.curve >= 0) rot += sway(it.curve);
    float nodeSy = 1;
    if (g.surfAnim && g.surfNode[i] != SN_NONE) g.surfAnim->retarget(g.surfAnim->user, g.surfNode[i], &ox, &oy, &rot, &nodeSy);
    Xf t;
    t.x = rootX + ox; t.y = it.rootY + oy;
    t.sx = it.sx * (it.flipX ? -1.0f : 1.0f); t.sy = it.sy * (it.flipY ? -1.0f : 1.0f) * nodeSy;
    t.cs = cosf(rot * 0.0174532925f); t.sn = sinf(rot * 0.0174532925f);
    float w = it.drawMode ? it.w : s.w / s.ppu, h = it.drawMode ? it.h : s.h / s.ppu;
    float r = sqrtf(w * w * it.sx * it.sx + h * h * it.sy * it.sy);
    if (t.x + r < vx0 || t.x - r > vx1 || t.y + r < vy0 || t.y - r > vy1) return -1;
    float aw = (float)g.pack.atlases[s.atlas].w, ah = (float)g.pack.atlases[s.atlas].h;
    VertList& l = g.batch[s.atlas];
    uint32_t c = pack_col(it.r, it.g, it.b, it.a);
    float lx0 = -s.pivotX * w, lx1 = (1 - s.pivotX) * w, ly0 = -s.pivotY * h, ly1 = (1 - s.pivotY) * h;
    if (!it.drawMode) {
        emit_xf(l, t, lx0, ly0, lx1, ly1, s.x / aw, s.y / ah, (s.x + s.w) / aw, (s.y + s.h) / ah, c);
        return s.atlas;
    }
    // x: source pixels left -> right; y: local bottom -> top = atlas rows (s.y + s.h) -> s.y (atlas y grows downward)
    Piece px[160], py[64];
    bool tiled = it.drawMode == 2;
    int nx = slice_axis(lx0, lx1, (float)s.x, (float)(s.x + s.w), s.border[0], s.border[2], s.ppu, tiled, px, 160);
    int ny = slice_axis(ly0, ly1, 0.0f, (float)s.h, s.border[1], s.border[3], s.ppu, tiled, py, 64);
    for (int j = 0; j < ny; j++) for (int k = 0; k < nx; k++) {
        float vTop = (s.y + s.h - py[j].sb) / ah, vBot = (s.y + s.h - py[j].sa) / ah;
        emit_xf(l, t, px[k].a, py[j].a, px[k].b, py[j].b, px[k].sa / aw, vTop, px[k].sb / aw, vBot, c);
    }
    return s.atlas;
}

// Emits item i after flushing when its atlas differs from the last one (keeps the sort order across atlases).
void surface_item(int i, int* last, float vx0, float vy0, float vx1, float vy1) {
    int a = g.surfSprite[i] >= 0 ? g.pack.sprites[g.surfSprite[i]].atlas : -1;
    if (a >= 0 && *last >= 0 && a != *last) flush(g.batch);
    int e = surface_emit(i, vx0, vy0, vx1, vy1);
    if (e >= 0) *last = e;
}

// GAME: SellcartPresentation's sold ores, in the place of the authored res (n) items (item i: their root).
void surface_cart_ores(int i, int* last) {
    const surface::Item& it = surface::kItems[i];
    for (int k = 0; k < g.surfAnim->resCount; k++) {
        const CartResource& r = g.surfAnim->res[k];
        if (r.sprite < 0 || r.sprite >= (int)g.pack.sprites.size()) continue;
        int a = g.pack.sprites[r.sprite].atlas;
        if (*last >= 0 && a != *last) flush(g.batch);
        emit_sprite(g.batch[a], r.sprite, it.ax + r.x, it.rootY + r.y, 1, r.scaleY, r.rotDeg, 0xFFFFFFFFu);
        *last = a;
    }
}

// Draws surface items from *cursor on while they sort before a mine layer of sorting order `order` (Unity: lower order
// first; same order: farther z first, so parallax items go before the z=0 tilemaps). order INT_MAX = all the rest.
void surface_until(int* cursor, int order, float vx0, float vy0, float vx1, float vy1) {
    if (!g.optSurface || !g.surfReady) return;
    glDisable(GL_STENCIL_TEST);
    int last = -1;
    while (*cursor < surface::kItemCount) {
        const surface::Item& it = surface::kItems[*cursor];
        if (!(it.order < order || (it.order == order && it.z > 0))) break;
        const int i = *cursor, node = g.surfAnim ? g.surfNode[i] : (int)SN_NONE;
        const bool behind = g.surfAnim && g.surfAnim->cartBehind && g.surfCart >= 0;
        // cart z > 0: before the first z = 0 sprite of its own order instead of at its authored place
        if (behind && it.order == surface::kItems[g.surfCart].order && it.z == 0 &&
            (i == 0 || surface::kItems[i - 1].order != it.order || surface::kItems[i - 1].z > 0))
            surface_item(g.surfCart, &last, vx0, vy0, vx1, vy1);
        if (node == SN_ORE) {  // the authored ores are inactive in the original; the sold ones are drawn once
            if (i == 0 || g.surfNode[i - 1] != SN_ORE) surface_cart_ores(i, &last);
        } else if (!(behind && i == g.surfCart))
            surface_item(i, &last, vx0, vy0, vx1, vy1);
        (*cursor)++;
    }
    flush(g.batch);
}

void resolve_ids() {
    Ids& d = g.id;
    d.dirtLarge = find_or("dirt_large"); d.dirtBg = find_or("dirt background"); d.barrier = find_or("barrier");
    d.hardDirt = find_or("Hard Dirt"); d.fakeDirt = find_or("fake dirt"); d.fallingStone = find_or("falling stone");
    d.ladder = find_or("ladder"); d.rockRound = find_or("rock round");
    d.edgeFloor = find_or("dirt edge floor"); d.edgeWall = find_or("dirt edge wall"); d.diagonal = find_or("dirt edge diagonal");
    d.convex = find_or("dirt edge convex floor"); d.convexRoof = find_or("dirt edge convex roof");
    d.concave = find_or("dirt edge concave floor"); d.concaveRoof = find_or("dirt edge concave roof");
    const char* st[6] = {"under rocks_0", "under rocks_1", "under rocks_2", "stone", "stonealt", "stone"};
    for (int i = 0; i < 6; i++) d.stone[i] = find_or(st[i]);
    char buf[64];
    for (int i = 0; i < 7; i++) { snprintf(buf, sizeof buf, "tile damage_%d", i); d.dmg[i] = find_or(buf); }
    for (int i = 0; i < 5; i++) {
        snprintf(buf, sizeof buf, "blueprints pickaxe_%d", i); d.bp1[i] = find_or(buf);
        snprintf(buf, sizeof buf, "blueprints drill_%d", i); d.bp2[i] = find_or(buf);
    }
    // Resource ids 0..21 (Resources enum order, REF_tiles.md section 3). Horrorlite has no sprite in the pack yet (-1 = not drawn).
    const char* rn[22] = {"citrine", "rhodolite", "copper", "tin", "emerald", "iron", "cobalt", "silver", "ruby", "jade", "titanium",
                          "sapphire", "auroralite", "gold", "diamond", "incrediolite", "", "mytholite", "hexium", "royalite", "infernalite", ""};
    for (int i = 0; i < 22; i++) {
        if (!rn[i][0]) { d.res[i] = -1; continue; }
        snprintf(buf, sizeof buf, "resources rev 4 %s", rn[i]); d.res[i] = find_or(buf);
    }
    d.res[21] = find_or("Fire Resources Death_0");
    d.res[16] = find_or("Horrorlite");
}

void set_pixel_projection() {
    glMatrixMode(GL_PROJECTION); glLoadIdentity();
    glOrtho(0, g.screenW, g.screenH, 0, -1, 1);  // what main.cpp's skeleton expects
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
}

} // namespace

bool render_init(const char* packDir, int w, int h) {
    if (g.ready) return true;
    std::string err;
    if (!g.pack.load_index(packDir, &err)) { note(err); return false; }
    g.screenW = w; g.screenH = h;
    size_t na = g.pack.atlases.size();
    g.tex.assign(na + 1, 0); g.texW.assign(na + 1, 0); g.texH.assign(na + 1, 0); g.texFailed.assign(na + 1, 0);
    g.batch.assign(na + 1, VertList()); g.overlay.assign(na + 1, VertList());
    for (int i = 0; i < kMaxQuadsPerDraw; i++) {
        uint16_t b = (uint16_t)(i * 4), *q = &g.quadIdx[i * 6];
        q[0] = b; q[1] = b + 1; q[2] = b + 2; q[3] = b; q[4] = b + 2; q[5] = b + 3;
    }
    resolve_ids();
    g.spriteOpaque.assign(g.pack.sprites.size(), 0);
    g.ready = true;
    return true;
}

void render_shutdown() {
    for (size_t i = 0; i < g.tex.size(); i++) if (g.tex[i]) glDeleteTextures(1, &g.tex[i]);
    g.tex.clear(); g.ready = false;
    if (g.ssProg) glDeleteProgram(g.ssProg);
    g.ssProg = 0; g.ssTried = false; g.surfReady = false;
}

int render_find_sprite(const char* name) { return g.ready ? g.pack.find(name) : -1; }

// FW: decode + upload the surface atlases behind the splash (a session loaded underground otherwise stalls the first
// surface view 300-800 ms per atlas) (mixed with game logic). Returns how many atlases this call loaded.
int render_preload_surface() {
    if (!g.ready) return 0;
    surface_init();
    int n = 0;
    for (int i = 0; i < surface::kItemCount; i++) {
        const int sid = g.surfSprite[i];
        if (sid < 0) continue;
        const int a = g.pack.sprites[sid].atlas;
        if (a < (int)g.pack.atlases.size() && !g.tex[a] && ensure_atlas(a)) n++;
    }
    return n;
}

// FW: upload what the first mine frame needs (the dirt atlas + its dirtlow copy, any other tile atlas, the supersample
// program) behind the loading screen; frame 0 after a load otherwise spends 1.2-1.3 s in render_world (P4b) (mixed with game logic).
int render_preload_world(double* atlasMs, double* shaderMs) {
    if (atlasMs) *atlasMs = 0;
    if (shaderMs) *shaderMs = 0;
    if (!g.ready) return 0;
    const unsigned long long t0 = sceKernelGetProcessTimeWide();
    int n = 0;
    const int* ids = &g.id.dirtLarge;   // Ids is all ints: every sprite render_world draws
    for (size_t k = 0; k < sizeof(Ids) / sizeof(int); k++) {
        const int sid = ids[k];
        if (sid < 0 || sid >= (int)g.pack.sprites.size()) continue;
        const int a = g.pack.sprites[sid].atlas;
        if (a < (int)g.pack.atlases.size() && !g.tex[a] && ensure_atlas(a)) n++;
    }
    const unsigned long long t1 = sceKernelGetProcessTimeWide();
    if (g.optSupersample) ensure_supersample();
    const unsigned long long t2 = sceKernelGetProcessTimeWide();
    glBindTexture(GL_TEXTURE_2D, 0);
    if (atlasMs) *atlasMs = (t1 - t0) / 1000.0;
    if (shaderMs) *shaderMs = (t2 - t1) / 1000.0;
    return n;
}

unsigned render_atlas_texture(const char* file) {
    if (!g.ready || !file) return 0;
    for (size_t a = 0; a < g.pack.atlases.size(); a++)
        if (g.pack.atlases[a].file == file) return ensure_atlas((int)a) ? g.tex[a] : 0;
    return 0;
}

void render_begin_frame(const Camera& cam) {
    g.cam = cam;
    float hh = cam.height * 0.5f, hw = hh * (float)g.screenW / (float)g.screenH;
    glViewport(0, 0, g.screenW, g.screenH);
    glClearColor(0.192f, 0.302f, 0.475f, 1.0f);  // sky colour = camera clear colour
    glClearStencil(0);                           // L2k: the light masks rely on this 0 (draw_light_masks)
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    g.stencilClean = true;
    glMatrixMode(GL_PROJECTION); glLoadIdentity();
    glOrtho(cam.x - hw, cam.x + hw, cam.y - hh, cam.y + hh, -1, 1);  // y up
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

// GAME: H11a draws the WorldView objects from *cursor on while their sorting order <= maxOrder, stencil off (always
// visible); flushes on an atlas change so the list order holds across atlases. Same order as a tilemap: after it (Unity: undefined).
static void objects_until(const WorldView& w, int* cursor, int maxOrder, float vx0, float vy0, float vx1, float vy1) {
    if (!w.objects || *cursor >= w.objectCount || w.objects[*cursor].order > maxOrder) return;
    glDisable(GL_STENCIL_TEST);
    int last = -1;
    for (; *cursor < w.objectCount && w.objects[*cursor].order <= maxOrder; (*cursor)++) {
        const SpriteDraw& d = w.objects[*cursor].d;
        if (d.sprite < 0 || d.sprite >= (int)g.pack.sprites.size() || d.a <= 0 || d.scaleX == 0 || d.scaleY == 0) continue;
        const SpriteInfo& s = g.pack.sprites[d.sprite];
        const float r = 0.75f * (s.w / s.ppu * fabsf(d.scaleX) + s.h / s.ppu * fabsf(d.scaleY));   // >= half diagonal
        if (d.x + r < vx0 || d.x - r > vx1 || d.y + r < vy0 || d.y - r > vy1) continue;
        if (last >= 0 && s.atlas != last) flush(g.batch);
        const uint32_t c = pack_col(d.r, d.g, d.b, d.a);
        if (w.objects[*cursor].disc) {   // 32 wedges (quads with a repeated corner), uv = the middle of the white stub
            const float aw = (float)g.pack.atlases[s.atlas].w, ah = (float)g.pack.atlases[s.atlas].h;
            const float u = (s.x + s.w * 0.5f) / aw, v = (s.y + s.h * 0.5f) / ah;
            const float rx = 0.5f * s.w / s.ppu * fabsf(d.scaleX), ry = 0.5f * s.h / s.ppu * fabsf(d.scaleY);
            for (int k = 0; k < 32; k++) {
                const float a0 = k * 0.19634954f, a1 = (k + 1) * 0.19634954f;
                const float p[8] = {d.x, d.y, d.x + cosf(a0) * rx, d.y + sinf(a0) * ry, d.x + cosf(a1) * rx, d.y + sinf(a1) * ry,
                                    d.x + cosf(a1) * rx, d.y + sinf(a1) * ry};
                push_quad(g.batch[s.atlas], p, u, v, u, v, c);
            }
        } else
            emit_sprite(g.batch[s.atlas], d.sprite, d.x, d.y, d.scaleX, d.scaleY, d.rotDeg, c);
        last = s.atlas;
    }
    flush(g.batch);
}

void render_world(const WorldView& w, const LightMask& light) {
    if (!g.ready) return;  // tiles null = surface only (e.g. the NewMine screen over the sky before a world exists)
    const uint8_t* t = w.tiles;
    float hh = g.cam.height * 0.5f, hw = hh * (float)g.screenW / (float)g.screenH;
    // Visible cell window (+1 margin; borders sit on cell corners, so +1 more at the top/right).
    int cx0 = (int)floorf(g.cam.x - hw) - 1, cx1 = (int)floorf(g.cam.x + hw) + 1;
    int cy0 = (int)floorf(g.cam.y - hh) - 1, cy1 = (int)floorf(g.cam.y + hh) + 1;
    if (cx0 < -32) cx0 = -32;
    if (cx1 > 31) cx1 = 31;
    if (cy0 < -725) cy0 = -725;
    if (cy1 > 724) cy1 = 724;
    const float vx0 = g.cam.x - hw, vx1 = g.cam.x + hw, vy0 = g.cam.y - hh, vy1 = g.cam.y + hh;
    surface_init();
    g.surfAnim = w.surfaceAnim;
    surface_update(w.dt);
    int sc = 0, oc = 0;  // surface cursor, objects cursor
    if (!t || cx0 > cx1 || cy0 > cy1) { surface_until(&sc, 0x7FFFFFFF, vx0, vy0, vx1, vy1); return; }
    const Ids& id = g.id;
    auto idxOf = [](int x, int y) { return (x + 32) + (y + 725) * 64; };
    auto vl = [](int sid) -> VertList& { return g.batch[sid >= 0 ? g.pack.sprites[sid].atlas : 0]; };
    auto white = [](float k) { return pack_col(k, k, k, 1); };

    g.lights.clear();
    g.lights.push_back(light);
    for (int i = 0; w.extraLights && i < w.extraLightCount; i++) g.lights.push_back(w.extraLights[i]);
    if (g.optBpLights) {  // World.NewWorld: a Light per blueprint cell, removed when it is dug (cell no longer 8/9)
        int m = (int)(kBlueprintLight * 0.5f) + 1;
        for (int y = cy0 - m; y <= cy1 + m; y++) for (int x = cx0 - m; x <= cx1 + m; x++) {
            if (x < -32 || x > 31 || y < -725 || y > 724) continue;
            uint8_t b = t[idxOf(x, y)];
            if (b == 8 || b == 9) { LightMask lm = {x + 0.5f, y + 0.5f, kBlueprintLight, 0}; g.lights.push_back(lm); }
        }
    }
    draw_light_masks(g.lights);

    // 1. Dirt pattern: dirt_large tiled over the whole mine (visible part), lit + unlit (0.46).
    surface_until(&sc, -13, vx0, vy0, vx1, vy1);
    layer(BOTH, kUnlitDirt, [&](float k) {
        if (id.dirtLarge < 0) return;
        const int na = (int)g.pack.atlases.size();
        if (g.optDirtLow && g.tex[na]) {   // reduced copy: same world size (ppu / 4), uv in the small texture
            SpriteInfo ls = g.pack.sprites[id.dirtLarge]; ls.x = 0; ls.y = 0; ls.w /= 4; ls.h /= 4; ls.ppu /= 4;
            emit_tiled_core(g.batch[na], ls, (float)g.texW[na], (float)g.texH[na], (float)cx0, (float)cy0, (float)cx1 + 1, (float)cy1 + 1,
                            0.2f - 32.0f, -25.04f - 750.0f, white(k), 0, 0);
        } else
        emit_tiled(vl(id.dirtLarge), id.dirtLarge, (float)cx0, (float)cy0, (float)cx1 + 1, (float)cy1 + 1, 0.2f - 32.0f, -25.04f - 750.0f, white(k));
    }, false, id.dirtLarge);
    // 2. Cave background on non-dirt cells (horizontal runs), then barrier strips (depth 150 and 500). The Background dirt
    // shader maps dirt background.png in world space: one repeat = 4 x 2.88 units, grid origin = camera * 0.1 (parallax).
    surface_until(&sc, -12, vx0, vy0, vx1, vy1);
    float bgx, bgy;
    background_origin(g.cam.x, g.cam.y, &bgx, &bgy);
    layer(ALWAYS, 1.0f, [&](float) {
        if (id.dirtBg >= 0) for (int y = cy0; y <= cy1; y++) {
            int x = cx0;
            while (x <= cx1) {
                if (!tile_draws_background(t[idxOf(x, y)])) { x++; continue; }
                int s = x;
                while (x <= cx1 && tile_draws_background(t[idxOf(x, y)])) x++;
                emit_tiled(vl(id.dirtBg), id.dirtBg, (float)s, (float)y, (float)x, (float)y + 1, bgx, bgy, white(kBackground),
                           kBgRepeatW, kBgRepeatH);
            }
        }
    }, false, id.dirtBg);
    layer(BOTH, kUnlitDirt, [&](float k) {
        if (id.barrier < 0) return;
        const float ys[2] = {224.0f, 574.0f};
        for (int i = 0; i < 2; i++)
            if (ys[i] + 1 > cy0 && ys[i] < cy1 + 1) emit_tiled(vl(id.barrier), id.barrier, (float)cx0, ys[i], (float)cx1 + 1, ys[i] + 1, -32.0f, ys[i], white(k));
    }, false, id.barrier);
    // 3. Dirt edge borders (marching squares, sprite pivot on the shared 2x2 corner = cell + (1,1)).
    surface_until(&sc, -11, vx0, vy0, vx1, vy1);
    layer(BOTH, kUnlitBorder, [&](float k) {
        for (int y = cy0; y <= cy1; y++) for (int x = cx0; x <= cx1; x++) {
            bool flip; Border b = border_for(t, idxOf(x, y), &flip);
            if (b == B_NONE) continue;
            int sid = -1; float sy = 1;
            switch (b) {
            case B_CONVEX: sid = id.convex; break;
            case B_CONVEX_ROOF: sid = id.convexRoof; break;
            case B_CONCAVE: sid = id.concave; break;
            case B_CONCAVE_ROOF: sid = id.concaveRoof; break;
            case B_FLOOR: sid = id.edgeFloor; break;
            case B_ROOF: sid = id.edgeFloor; sy = -1; break;  // roof reuses the floor sprite, flipped (assumed)
            case B_WALL_LEFT: sid = id.edgeWall; break;
            case B_WALL_RIGHT: sid = id.edgeWall; flip = true; break;
            case B_DIAGONAL: sid = id.diagonal; break;
            default: break;
            }
            emit_sprite(vl(sid), sid, (float)x + 1, (float)y + 1, flip ? -1.0f : 1.0f, sy, 0, white(k));
        }
    });
    // 4. Always-visible objects: ladder, rolling rock, blueprints.
    layer(ALWAYS, 1.0f, [&](float) {
        for (int y = cy0; y <= cy1; y++) for (int x = cx0; x <= cx1; x++) {
            int i = idxOf(x, y); uint8_t b = t[i]; int sid = -1;
            if (b == 7) sid = id.ladder;
            else if (b == 35) sid = id.rockRound;
            else if (b == 8 || b == 9) {
                const int32_t* bp = b == 8 ? w.blueprint1 : w.blueprint2;
                int v = 0;
                if (bp) { for (int j = 0; j < 5; j++) if (bp[j] == i) { v = j; break; } }
                sid = b == 8 ? id.bp1[v] : id.bp2[v];
            }
            if (sid >= 0) emit_sprite(vl(sid), sid, x + 0.5f, y + 0.5f, 1, 1, 0, 0xFFFFFFFFu);
        }
    });
    // H11a prefab sprites of order <= -11 (teleporter Circle), then -10 / -9 (effects, diamond; frame, crystal).
    objects_until(w, &oc, -11, vx0, vy0, vx1, vy1);
    surface_until(&sc, -10, vx0, vy0, vx1, vy1);
    objects_until(w, &oc, -10, vx0, vy0, vx1, vy1);
    surface_until(&sc, -9, vx0, vy0, vx1, vy1);
    objects_until(w, &oc, -9, vx0, vy0, vx1, vy1);
    // 5. Objects, lit only: resources, hard dirt, fake dirt, rock, stone (Grass). Material supersample.mat.
    surface_until(&sc, -8, vx0, vy0, vx1, vy1);
    layer(LIT, 1.0f, [&](float) {
        for (int y = cy0; y <= cy1; y++) for (int x = cx0; x <= cx1; x++) {
            int i = idxOf(x, y); uint8_t b = t[i]; int sid = -1;
            if (b & 0x80) { int r = b - 128; if (r < 22) sid = id.res[r]; }
            else if (b == 4) sid = id.hardDirt;
            else if (b == 5) sid = id.fakeDirt;
            else if (b == 6) sid = id.fallingStone;
            else if (b == 3 && i >= 128 && i < GRID_N - 64) sid = id.stone[stone_variant(t, i)];
            if (sid >= 0) emit_sprite(vl(sid), sid, x + 0.5f, y + 0.5f, 1, 1, 0, b == 5 ? pack_col(0.915f, 0.915f, 0.915f, 0.5f) : 0xFFFFFFFFu);
        }
    }, true);
    objects_until(w, &oc, -8, vx0, vy0, vx1, vy1);   // teleporter glow
    // 6. Damage cracks, lit only; alpha = damage / max damage.
    surface_until(&sc, -7, vx0, vy0, vx1, vy1);
    if (w.damage) layer(LIT, 1.0f, [&](float) {
        for (int y = cy0; y <= cy1; y++) for (int x = cx0; x <= cx1; x++) {
            int i = idxOf(x, y); uint8_t d = w.damage[i];
            if (!d) continue;
            int sid = id.dmg[damage_variant(w.damageSeed, i)];
            emit_sprite(vl(sid), sid, x + 0.5f, y + 0.5f, 1, 1, 0, pack_col(1, 1, 1, d / 255.0f));
        }
    });
    objects_until(w, &oc, 0x7FFFFFFF, vx0, vy0, vx1, vy1);
    surface_until(&sc, 0x7FFFFFFF, vx0, vy0, vx1, vy1);
    glDisable(GL_STENCIL_TEST);
}

void render_set_option(const char* name, int value) {
    if (!name) return;
    if (!strcmp(name, "supersample")) g.optSupersample = value;
    else if (!strcmp(name, "surface")) g.optSurface = value;
    else if (!strcmp(name, "bplights")) g.optBpLights = value;
    else if (!strcmp(name, "swizzle")) g.optSwizzle = value;   // affects atlases loaded after the call
    else if (!strcmp(name, "opaque")) g.optOpaque = value;
    else if (!strcmp(name, "stclr")) g.optStClr = value;
    else if (!strcmp(name, "layertime")) s_lt = value;
    else if (!strcmp(name, "dirtlow")) g.optDirtLow = value;
    else return;
    note(std::string("option ") + name + "=" + (value ? "1" : "0"));
}

int render_get_option(const char* name) {
    if (!name) return -1;
    if (!strcmp(name, "supersample")) return g.optSupersample;
    if (!strcmp(name, "surface")) return g.optSurface;
    if (!strcmp(name, "bplights")) return g.optBpLights;
    if (!strcmp(name, "swizzle")) return g.optSwizzle;
    if (!strcmp(name, "opaque")) return g.optOpaque;
    if (!strcmp(name, "stclr")) return g.optStClr;
    if (!strcmp(name, "dirtlow")) return g.optDirtLow;
    return -1;
}

void render_sprite(const SpriteDraw& s) {
    if (!g.ready || s.sprite < 0 || s.sprite >= (int)g.pack.sprites.size()) return;
    emit_sprite(g.overlay[g.pack.sprites[s.sprite].atlas], s.sprite, s.x, s.y, s.scaleX, s.scaleY, s.rotDeg, pack_col(s.r, s.g, s.b, s.a));
}

void render_end_frame() {
    if (!g.ready) return;
    if (s_lt) {
        s_ltCall = 0;
        if (++s_ltFrames >= 300) {
            std::string m = "layertime ms/frame (unlit/lit per layer call):";
            for (int i = 0; i < 32; i++) if (s_ltMs[i][0] + s_ltMs[i][1] > 0) {
                char b[64]; snprintf(b, sizeof b, " L%d=%.2f/%.2f", i, s_ltMs[i][0] / s_ltFrames, s_ltMs[i][1] / s_ltFrames); m += b;
                s_ltMs[i][0] = s_ltMs[i][1] = 0;
            }
            note(m); s_ltFrames = 0;
        }
    }
    glDisable(GL_STENCIL_TEST);
    flush(g.overlay);
    glDisable(GL_TEXTURE_2D);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_COLOR_ARRAY);
    set_pixel_projection();
}

} // namespace mdd_render

namespace mdd_render {
RenderStats render_stats() { return g_stats; }
}  // namespace mdd_render
