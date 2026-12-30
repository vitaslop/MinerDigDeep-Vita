// VitaBackend: the XNA shim over vitaGL (fixed-function textured quads, CG programs for Effects), the audio module and the pad.
// Vita only (guarded), written against the same calls render.cpp uses; running on device since the 360 port (K-cards). Install with
// xna::SetBackend(xna::CreateVitaBackend(960, 544)) after vglInit and audio_init.
#ifdef __vita__
#include <vitaGL.h>
#include <psp2/ctrl.h>
#include <psp2/kernel/processmgr.h>
#include <stdio.h>
#include <string.h>
#include <map>
#include <set>
#include "../../audio/audio.h"
#include "../../render/pack.h"
#include <xna/effect.h>
#include <xna/gamepad.h>
#include "xna_vita.h"

namespace xna {

namespace {

const int kMaxQuads = 4096;  // 16384 vertices, fits 16-bit indices

VitaGpuStats g_stats;
void (*g_log)(const char* fmt, ...) = nullptr;
int g_logLines = 0;  // slow-call lines are capped (a stuck GPU must not fill the memory card)
// FW: perf3 item 7: per-batch GL timing + first-use sets are diagnostics, off by default (switch_360_gltiming turns them on).
bool g_glTiming = false;
// FW: perf4 item 4: GL state shadowing in DrawBatch (calls GL only on change). Default off = the original per-batch state setup.
bool g_glCache = false;
// FW: perf4 item 8: shared quad indices in one GL_ELEMENT_ARRAY_BUFFER, drawn with offset 0. Default off = client index array.
bool g_ibo = false;
// FW: draw Alpha batches that can only produce opaque pixels without blending (same picture). Default on.
bool g_opaque = true;
double nowMs() { return (double)sceKernelGetProcessTimeWide() / 1000.0; }
#define VLOG(...) do { if (g_log && g_logLines < 400) { g_logLines++; g_log(__VA_ARGS__); } } while (0)

const char* kVs =
    "void main(float2 aPos, float2 aUv, float4 aCol, uniform float4 uXform,\n"
    "          out float4 vPos : POSITION, out float2 vUv : TEXCOORD0, out float4 vCol : COLOR) {\n"
    "  vPos = float4(aPos.x * uXform.x + uXform.z, aPos.y * uXform.y + uXform.w, 0.0, 1.0); vUv = aUv; vCol = aCol; }\n";

struct RT { GLuint fbo, tex; int w, h; };
class VitaBackend;
VitaBackend* g_self = nullptr;  // for VitaInvalidateGlCache (one backend per run)

// FW: last values sent to GL (only used with g_glCache). kUnk = unknown, so the next batch sends the value.
const uint32_t kUnk = 0xffffffffu;
struct ProgShadow {
    int xw = -1, xh = -1;                              // uXform target size last sent
    bool texSet = false, tex1Set = false;              // uTex / uTex1 (constants 0 / 1) sent
    std::map<std::string, std::vector<float> > last;  // last param values sent
};
struct GlShadow {
    bool baseSet = false;                  // texture2d on, depth/cull off
    int blendEn = -1;                      // -1 unknown, 0/1
    uint32_t src = kUnk, dst = kUnk, eq = kUnk, mask = kUnk;  // mask bit 0..3 = R,G,B,A
    uint32_t tex0 = kUnk, tex1 = kUnk;
    uint32_t prog = kUnk;                  // 0 = none (fixed function)
    int attribs = -1;                      // generic attribs 0..2 enabled
    int client = -1;                       // client states vertex/texcoord/color enabled
    int pw = -1, ph = -1;                  // fixed-function ortho size last loaded
    std::map<uint32_t, ProgShadow> progs;
};

class VitaBackend : public Backend {
public:
    VitaBackend(int w, int h) : w_(w), h_(h) {
        g_self = this;
        for (int i = 0; i < kMaxQuads; i++) {
            uint16_t b = (uint16_t)(i * 4);
            uint16_t* q = &idx_[i * 6];
            q[0] = b; q[1] = b + 1; q[2] = b + 2; q[3] = b; q[4] = b + 2; q[5] = b + 3;
        }
    }

    uint32_t CreateTexture(int w, int h, const uint8_t* rgba) override {
        const double t0 = nowMs();
        GLuint t = 0;
        glGenTextures(1, &t);
        glBindTexture(GL_TEXTURE_2D, t);
        sh_.tex0 = kUnk;  // the bind above replaced unit 0's texture
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
        const double ms = nowMs() - t0;
        // FW: remember textures whose every texel has alpha 255. No pixels = render target or written later: never recorded.
        // This backend does not override UpdateTexture, so pixels never change after this; an override must erase t.
        opaque_.erase(t);
        if (rgba) {
            size_t i = 0, n = (size_t)w * (size_t)h;
            while (i < n && rgba[i * 4 + 3] == 255) i++;
            if (i == n) opaque_.insert(t);
        }
        g_stats.texUploadMs += ms;
        g_stats.texUploads++;
        if (ms > 5.0) VLOG("x360 load tex_upload ms=%.1f tex=%u %dx%d frame=%u", ms, t, w, h, g_stats.frame);
        return t;
    }
    void DestroyTexture(uint32_t h) override {
        wrapSet_.erase(h); opaque_.erase(h); GLuint t = h; glDeleteTextures(1, &t);
        sh_.tex0 = sh_.tex1 = kUnk;
    }

    bool DecodeImage(const std::string& path, int* w, int* h, std::vector<uint8_t>* rgba) override {
        const double t0 = nowMs();
        mdd_render::Image im;
        std::string err;
        if (!mdd_render::load_png(path.c_str(), &im, &err)) return false;
        *w = im.w; *h = im.h; rgba->swap(im.rgba);
        const double ms = nowMs() - t0;
        g_stats.decodeMs += ms;
        if (ms > 5.0) VLOG("x360 load png_decode ms=%.1f %dx%d %s", ms, *w, *h, path.c_str());
        return true;
    }

    uint32_t CreateRenderTarget(int w, int h, uint32_t* tex) override {
        RT r;
        r.w = w; r.h = h;
        r.tex = CreateTexture(w, h, nullptr);
        glGenFramebuffers(1, &r.fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, r.fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, r.tex, 0);
        const GLenum fbSt = glCheckFramebufferStatus(GL_FRAMEBUFFER);  // R14
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        if (fbSt != GL_FRAMEBUFFER_COMPLETE) {
            VLOG("x360 render target %dx%d incomplete (status 0x%x)", w, h, (unsigned)fbSt);
            glDeleteFramebuffers(1, &r.fbo);
            DestroyTexture(r.tex);
            bound_ = 0xffffffffu;
            InvalidateShadow();
            *tex = 0;
            return 0;
        }
        bound_ = 0xffffffffu;
        InvalidateShadow();
        uint32_t id = nextRt_++;
        rts_[id] = r;
        *tex = r.tex;
        return id;
    }
    void DestroyRenderTarget(uint32_t h) override {
        std::map<uint32_t, RT>::iterator it = rts_.find(h);
        if (it == rts_.end()) return;
        glDeleteFramebuffers(1, &it->second.fbo);
        DestroyTexture(it->second.tex);
        rts_.erase(it);
        bound_ = 0xffffffffu;
    }

    uint32_t CreateEffect(const std::string& name, const std::string& vsrc, const std::string& fsrc) override {
        // CG source needs the CG shader types (card E5: plain GL_*_SHADER = GLSL, which crashed the link).
        const double t0 = nowMs();
        GLuint vs = glCreateShader(GL_CG_VERTEX_SHADER_EXT), fs = glCreateShader(GL_CG_FRAGMENT_SHADER_EXT);
        const char* v = vsrc.c_str();
        const char* f = fsrc.c_str();
        glShaderSource(vs, 1, &v, NULL); glCompileShader(vs);
        glShaderSource(fs, 1, &f, NULL); glCompileShader(fs);
        if (!ok(vs, false, name) || !ok(fs, false, name)) { glDeleteShader(vs); glDeleteShader(fs); return 0; }  // R13
        GLuint p = glCreateProgram();
        glAttachShader(p, vs); glAttachShader(p, fs);
        glBindAttribLocation(p, 0, "aPos"); glBindAttribLocation(p, 1, "aUv"); glBindAttribLocation(p, 2, "aCol");
        glLinkProgram(p);
        const bool linked = ok(p, true, name);
        // R13: vitaGL declares no glDetachShader; deleting while attached just flags them.
        glDeleteShader(vs); glDeleteShader(fs);
        if (!linked) glDeleteProgram(p);
        VLOG("x360 load effect %s ms=%.1f ok=%d", name.c_str(), nowMs() - t0, (int)linked);
        return linked ? p : 0;
    }
    void DestroyEffect(uint32_t h) override {
        locs_.erase(h); glDeleteProgram(h);
        sh_.progs.erase(h); sh_.prog = kUnk; sh_.attribs = -1;
    }
    // FW: forget the shadowed GL state (call after any GL use outside this backend); the next batch re-sends everything.
    void InvalidateShadow() { GlShadow n; sh_ = n; }

    void Clear(uint32_t target, Color c) override {
        const double t0 = g_glTiming ? nowMs() : 0.0;
        bind(target);
        glClearColor(c.R / 255.0f, c.G / 255.0f, c.B / 255.0f, c.A / 255.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        if (!g_glTiming) return;
        const double ms = nowMs() - t0;
        g_stats.clearMs += ms;
        if (ms > 5.0) VLOG("x360 gpu slow_clear ms=%.1f target=%u frame=%u", ms, target, g_stats.frame);
    }
    // K22: scissored clear (GL scissor y is bottom-up; Minor passes a rect symmetric in y, so either orientation fits).
    void ClearRect(uint32_t target, Color c, int x, int y, int w, int h) override {
        const double t0 = g_glTiming ? nowMs() : 0.0;
        int tw = 0, th = 0;
        bind(target, &tw, &th);
        if (x <= 0 && y <= 0 && x + w >= tw && y + h >= th) {
            glClearColor(c.R / 255.0f, c.G / 255.0f, c.B / 255.0f, c.A / 255.0f);
            glClear(GL_COLOR_BUFFER_BIT);
        } else if (w > 0 && h > 0) {
            glEnable(GL_SCISSOR_TEST);
            glScissor(x, th - y - h, w, h);
            glClearColor(c.R / 255.0f, c.G / 255.0f, c.B / 255.0f, c.A / 255.0f);
            glClear(GL_COLOR_BUFFER_BIT);
            glDisable(GL_SCISSOR_TEST);
        }
        if (!g_glTiming) return;
        const double ms = nowMs() - t0;
        g_stats.clearMs += ms;
        if (ms > 5.0) VLOG("x360 gpu slow_clear ms=%.1f target=%u rect=%d,%d,%dx%d frame=%u", ms, target, x, y, w, h,
                           g_stats.frame);
    }

    void DrawBatch(const BatchInfo& info, const Vertex* quads, int quadCount) override {
        const bool tm = g_glTiming;
        const double t0 = tm ? nowMs() : 0.0;
        int tw = 0, th = 0;
        bind(info.target, &tw, &th);
        const double t1 = tm ? nowMs() : 0.0;
        const bool alphaOnly = info.blend == BlendMode::AlphaSet || info.blend == BlendMode::AlphaAdd ||
                               info.blend == BlendMode::AlphaMin;
        uint32_t prog = info.effect ? info.effect->Handle() : 0;
        // FW: opaque texture + every vertex alpha 255 + no effect: SRC_ALPHA blending would write the source unchanged
        // (colour and target alpha), so draw unblended and spare the GPU the read-back.
        BatchInfo eff = info;
        if (g_opaque && info.blend == BlendMode::Alpha && !info.effect && opaque_.count(info.texture) &&
            vertexAlphaFull(quads, quadCount))
            eff.blend = BlendMode::None;
        if (g_glCache) SetupCached(eff, tw, th, prog, alphaOnly);
        else SetupOriginal(eff, tw, th, prog, alphaOnly);
        const double t2 = tm ? nowMs() : 0.0;
        const void* indices = idx_;
        if (g_ibo && useIbo()) indices = nullptr;  // offset 0 into the bound element buffer
        else if (iboBound_) { glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0); iboBound_ = false; }
        for (int q = 0; q < quadCount; q += kMaxQuads) {
            int n = quadCount - q < kMaxQuads ? quadCount - q : kMaxQuads;
            const Vertex* v = quads + q * 4;
            if (prog) {
                glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), &v->x);
                glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), &v->u);
                glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(Vertex), &v->rgba);
            } else {
                glVertexPointer(2, GL_FLOAT, sizeof(Vertex), &v->x);
                glTexCoordPointer(2, GL_FLOAT, sizeof(Vertex), &v->u);
                glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(Vertex), &v->rgba);
            }
            glDrawElements(GL_TRIANGLES, n * 6, GL_UNSIGNED_SHORT, indices);
        }
        if (alphaOnly) {
            glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
            if (info.blend == BlendMode::AlphaMin) glBlendEquation(GL_FUNC_ADD);
        } else if (info.blend == BlendMode::AlphaRgb) glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        if (g_glCache) {  // the restores above are part of the shadow (Clear needs a full mask, the equation is ADD)
            if (alphaOnly || info.blend == BlendMode::AlphaRgb) sh_.mask = 15;
            if (info.blend == BlendMode::AlphaMin) sh_.eq = GL_FUNC_ADD;
        } else if (prog) {
            glDisableVertexAttribArray(0); glDisableVertexAttribArray(1); glDisableVertexAttribArray(2);
            glUseProgram(0);
        }
        // K19: where the start-up seconds go. A state combination (program, blend, target kind) drawn for the first
        // time may make vitaGL build a shader / patch a program; the line says whether this was such a first use.
        if (!tm) { g_stats.batches++; return; }
        const double t3 = nowMs();
        const uint32_t combo = (prog << 8) ^ ((uint32_t)info.blend << 1) ^ (info.target ? 1u : 0u);
        const bool newCombo = combos_.insert(combo).second, newTex = texSeen_.insert(info.texture).second;
        g_stats.bindMs += t1 - t0;
        g_stats.setupMs += t2 - t1;
        g_stats.drawMs += t3 - t2;
        g_stats.batches++;
        if (newCombo) g_stats.newCombos++;
        if (t3 - t0 > g_stats.maxBatchMs) g_stats.maxBatchMs = t3 - t0;
        if (t3 - t0 > 5.0) {
            g_stats.slowBatches++;
            VLOG("x360 gpu slow_batch ms=%.1f bind=%.1f setup=%.1f draw=%.1f fx=%s blend=%d tex=%u target=%u quads=%d "
                 "new_combo=%d new_tex=%d frame=%u",
                 t3 - t0, t1 - t0, t2 - t1, t3 - t2, info.effect ? info.effect->Name().c_str() : "-", (int)info.blend,
                 info.texture, info.target, quadCount, (int)newCombo, (int)newTex, g_stats.frame);
        }
    }
    int BackBufferWidth() const override { return w_; }
    int BackBufferHeight() const override { return h_; }
    bool RenderTargetFlipsV() const override { return true; }  // GL FBO row 0 = bottom (device shot 2026-11-27-003911)
    void SetTextureNearest(uint32_t tex) override {
        glBindTexture(GL_TEXTURE_2D, tex);
        sh_.tex0 = kUnk;
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    }
    // K23 self-check readback (GL rows are bottom-up in window space: flipped to y down, as the draws' logical y).
    bool ReadTargetPixels(uint32_t target, int x, int y, int w, int h, std::vector<uint8_t>* rgba) override {
        int tw = 0, th = 0;
        bind(target, &tw, &th);
        InvalidateShadow();
        if (w <= 0 || h <= 0 || x < 0 || y < 0 || x + w > tw || y + h > th) return false;
        std::vector<uint8_t> tmp((size_t)w * h * 4);
        for (int i = 0; i < 16 && glGetError() != GL_NO_ERROR; i++) {}  // older errors are not this read's
        glFinish();
        glReadPixels(x, th - y - h, w, h, GL_RGBA, GL_UNSIGNED_BYTE, &tmp[0]);
        rgba->resize(tmp.size());
        for (int r = 0; r < h; r++)
            memcpy(&(*rgba)[(size_t)r * w * 4], &tmp[(size_t)(h - 1 - r) * w * 4], (size_t)w * 4);
        return glGetError() == GL_NO_ERROR;
    }

    // FW: IMP 26 XNA Pan goes to the mixer voice; heard only with switch_360_sfxpan (default: centred, as before).
    uint32_t PlaySfx(const std::string& name, float vol, float pitch, float pan, bool loop) override {
        return audio_play_sfx_pan(name.c_str(), vol, pitch, pan, loop ? 1 : 0);
    }
    void SetSfx(uint32_t v, float vol, float pitch, float pan) override { audio_set_sfx_pan(v, vol, pitch, pan); }
    void StopSfx(uint32_t v) override { audio_stop_sfx(v); }
    bool SfxActive(uint32_t v) override { return audio_sfx_active(v) != 0; }
    void PlayMusic(const std::string& name, bool loop) override { audio_play_music(name.c_str(), loop ? 1 : 0); }
    void StopMusic(int fadeMs) override { audio_stop_music(fadeMs); }
    void SetMusicVolume(float v) override { audio_set_music_volume((int)(v * 10.0f + 0.5f)); }
    bool MusicPlaying() override { return audio_music_playing() != 0; }
    void SetMusicPitch(float r) override { audio_set_music_pitch(r); }

    PadState PollPad(int index) override {
        if (index != 0) { PadState p; p.connected = false; return p; }
        SceCtrlData d;
        memset(&d, 0, sizeof d);
        if (sceCtrlPeekBufferPositive(0, &d, 1) < 0) {  // R10: a failed read must not look like full up-left sticks
            memset(&d, 0, sizeof d);
            d.lx = d.ly = d.rx = d.ry = 128;
        }
        return MapVitaPad(d.buttons, d.lx, d.ly, d.rx, d.ry);
    }

    // XNA left (low-frequency) = DualShock large motor, right = small. The handheld has no motor: only a PS TV pad on
    // port 1..4 vibrates. Sent only on change (Minor calls this every frame).
    void SetVibration(int index, float left, float right) override {
        if (index != 0) return;
        auto byte = [](float v) { return (unsigned char)(v <= 0.0f ? 0 : v >= 1.0f ? 255 : (int)(v * 255.0f + 0.5f)); };
        const unsigned char large = byte(left), small = byte(right);
        if (large == vibLarge_ && small == vibSmall_) return;
        const bool starts = !(vibLarge_ | vibSmall_);
        vibLarge_ = large;
        vibSmall_ = small;
        if (vibPort_ < 0 || starts) {  // look the pad up again when a rumble starts (pads come and go)
            SceCtrlPortInfo pi;
            memset(&pi, 0, sizeof pi);
            vibPort_ = 0;
            if (sceCtrlGetControllerPortInfo(&pi) >= 0)
                for (int p = 1; p < 5 && !vibPort_; p++)
                    if (pi.port[p] == SCE_CTRL_TYPE_DS3 || pi.port[p] == SCE_CTRL_TYPE_DS4) vibPort_ = p;
        }
        if (!vibPort_) return;
        SceCtrlActuator a;
        memset(&a, 0, sizeof a);
        a.small = small;
        a.large = large;
        sceCtrlSetActuator(vibPort_, &a);
    }

private:
    // FW: perf4 item 8: uploads the shared quad indices once and binds them; false = use the client array (also if GL refused).
    bool useIbo() {
        if (iboFailed_) return false;
        if (!ibo_) {
            for (int i = 0; i < 16 && glGetError() != GL_NO_ERROR; i++) {}
            glGenBuffers(1, &ibo_);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo_);
            glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof idx_, idx_, GL_STATIC_DRAW);
            if (!ibo_ || glGetError() != GL_NO_ERROR) {
                glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
                iboFailed_ = true; iboBound_ = false;
                return false;
            }
            iboBound_ = true;
        } else if (!iboBound_) { glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo_); iboBound_ = true; }
        return true;
    }
    // The original per-batch state setup (default).
    void SetupOriginal(const BatchInfo& info, int tw, int th, uint32_t prog, bool alphaOnly) {
        glEnable(GL_TEXTURE_2D);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        if (alphaOnly) {  // K17 lantern mask: alpha channel only, rgb kept
            glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_TRUE);
            if (info.blend == BlendMode::AlphaSet) glDisable(GL_BLEND);
            else {
                glEnable(GL_BLEND);
                glBlendFunc(GL_ONE, GL_ONE);  // MIN ignores the factors in GL; One/One keeps GXM's MIN the same
                if (info.blend == BlendMode::AlphaMin) glBlendEquation(GL_MIN);
            }
        } else if (info.blend == BlendMode::None) glDisable(GL_BLEND);
        else if (info.blend == BlendMode::AlphaRgb) {  // K22: lit layer into the lantern target, its alpha kept at 0
            glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        } else {
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, info.blend == BlendMode::Additive ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA);
        }
        glBindTexture(GL_TEXTURE_2D, info.texture);
        if (prog) {
            glUseProgram(prog);
            glUniform4f(loc(prog, "uXform"), 2.0f / tw, -2.0f / th, -1.0f, 1.0f);
            glUniform1i(loc(prog, "uTex"), 0);
            if (info.effect->Texture1()) {  // empty_parallax's second sampler, wrap (K7)
                glActiveTexture(GL_TEXTURE1);
                glBindTexture(GL_TEXTURE_2D, info.effect->Texture1());
                if (wrapSet_.insert(info.effect->Texture1()).second) {  // sampler state lives in the texture: once
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
                }
                glActiveTexture(GL_TEXTURE0);
                glUniform1i(loc(prog, "uTex1"), 1);
            }
            const std::map<std::string, std::vector<float> >& ps = info.effect->Params();
            for (std::map<std::string, std::vector<float> >::const_iterator it = ps.begin(); it != ps.end(); ++it) {
                GLint loc = this->loc(prog, it->first);
                if (loc == -1) continue;  // GL: -1 = no such uniform (other negative values can be valid in vitaGL)
                const float* d = &it->second[0];
                switch (it->second.size()) {
                case 1: glUniform1fv(loc, 1, d); break;
                case 2: glUniform2fv(loc, 1, d); break;
                case 3: glUniform3fv(loc, 1, d); break;
                case 4: glUniform4fv(loc, 1, d); break;
                default: glUniform4fv(loc, (GLsizei)(it->second.size() / 4), d); break;
                }
            }
            glEnableVertexAttribArray(0); glEnableVertexAttribArray(1); glEnableVertexAttribArray(2);
        } else {
            glMatrixMode(GL_PROJECTION); glLoadIdentity();
            glOrtho(0, tw, th, 0, -1, 1);
            glMatrixMode(GL_MODELVIEW); glLoadIdentity();
            glEnableClientState(GL_VERTEX_ARRAY);
            glEnableClientState(GL_TEXTURE_COORD_ARRAY);
            glEnableClientState(GL_COLOR_ARRAY);
        }
    }

    // FW: perf4 item 4: the same GL state at every draw as SetupOriginal, but each call only when the value changed.
    // Mask and blend equation are restored after the draw exactly as before (Clear relies on a full colour mask).
    // The program stays bound between effect batches; it is left (attribs off, program 0) when a fixed-function batch needs it.
    void SetupCached(const BatchInfo& info, int tw, int th, uint32_t prog, bool alphaOnly) {
        GlShadow& s = sh_;
        if (!s.baseSet) {
            glEnable(GL_TEXTURE_2D);
            glDisable(GL_DEPTH_TEST);
            glDisable(GL_CULL_FACE);
            s.baseSet = true;
        }
        bool en = true;
        GLenum src = GL_SRC_ALPHA, dst = GL_ONE_MINUS_SRC_ALPHA, eq = GL_FUNC_ADD;
        uint32_t mask = 15;
        if (alphaOnly) {
            mask = 8;
            if (info.blend == BlendMode::AlphaSet) en = false;
            else {
                src = GL_ONE; dst = GL_ONE;
                if (info.blend == BlendMode::AlphaMin) eq = GL_MIN;
            }
        } else if (info.blend == BlendMode::None) en = false;
        else if (info.blend == BlendMode::AlphaRgb) mask = 7;
        else if (info.blend == BlendMode::Additive) dst = GL_ONE;
        if (mask != s.mask) { glColorMask((mask & 1) != 0, (mask & 2) != 0, (mask & 4) != 0, (mask & 8) != 0); s.mask = mask; }
        if ((int)en != s.blendEn) { if (en) glEnable(GL_BLEND); else glDisable(GL_BLEND); s.blendEn = (int)en; }
        if (en) {
            if (src != s.src || dst != s.dst) { glBlendFunc(src, dst); s.src = src; s.dst = dst; }
            if (eq != s.eq) { glBlendEquation(eq); s.eq = eq; }
        }
        if (info.texture != s.tex0) { glBindTexture(GL_TEXTURE_2D, info.texture); s.tex0 = info.texture; }
        if (prog) {
            if (s.prog != prog) { glUseProgram(prog); s.prog = prog; }
            if (s.attribs != 1) {
                glEnableVertexAttribArray(0); glEnableVertexAttribArray(1); glEnableVertexAttribArray(2);
                s.attribs = 1;
            }
            ProgShadow& ps = s.progs[prog];
            if (ps.xw != tw || ps.xh != th) {
                glUniform4f(loc(prog, "uXform"), 2.0f / tw, -2.0f / th, -1.0f, 1.0f);
                ps.xw = tw; ps.xh = th;
            }
            if (!ps.texSet) { glUniform1i(loc(prog, "uTex"), 0); ps.texSet = true; }
            if (info.effect->Texture1()) {
                const uint32_t t1 = info.effect->Texture1();
                if (s.tex1 != t1) {
                    glActiveTexture(GL_TEXTURE1);
                    glBindTexture(GL_TEXTURE_2D, t1);
                    if (wrapSet_.insert(t1).second) {
                        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
                        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
                    }
                    glActiveTexture(GL_TEXTURE0);
                    s.tex1 = t1;
                }
                if (!ps.tex1Set) { glUniform1i(loc(prog, "uTex1"), 1); ps.tex1Set = true; }
            }
            const std::map<std::string, std::vector<float> >& pm = info.effect->Params();
            for (std::map<std::string, std::vector<float> >::const_iterator it = pm.begin(); it != pm.end(); ++it) {
                GLint l = this->loc(prog, it->first);
                if (l == -1) continue;
                std::vector<float>& last = ps.last[it->first];
                if (last == it->second) continue;
                last = it->second;
                const float* d = &it->second[0];
                switch (it->second.size()) {
                case 1: glUniform1fv(l, 1, d); break;
                case 2: glUniform2fv(l, 1, d); break;
                case 3: glUniform3fv(l, 1, d); break;
                case 4: glUniform4fv(l, 1, d); break;
                default: glUniform4fv(l, (GLsizei)(it->second.size() / 4), d); break;
                }
            }
        } else {
            if (s.prog != 0) {
                if (s.attribs != 0) {
                    glDisableVertexAttribArray(0); glDisableVertexAttribArray(1); glDisableVertexAttribArray(2);
                    s.attribs = 0;
                }
                glUseProgram(0);
                s.prog = 0;
            }
            if (s.pw != tw || s.ph != th) {
                glMatrixMode(GL_PROJECTION); glLoadIdentity();
                glOrtho(0, tw, th, 0, -1, 1);
                glMatrixMode(GL_MODELVIEW); glLoadIdentity();
                s.pw = tw; s.ph = th;
            }
            if (s.client != 1) {
                glEnableClientState(GL_VERTEX_ARRAY);
                glEnableClientState(GL_TEXTURE_COORD_ARRAY);
                glEnableClientState(GL_COLOR_ARRAY);
                s.client = 1;
            }
        }
    }
    bool ok(GLuint obj, bool program, const std::string& name) {
        GLint s = 0;
        if (program) glGetProgramiv(obj, GL_LINK_STATUS, &s); else glGetShaderiv(obj, GL_COMPILE_STATUS, &s);
        if (s) return true;
        char log[512] = {0};
        if (program) glGetProgramInfoLog(obj, sizeof log - 1, NULL, log); else glGetShaderInfoLog(obj, sizeof log - 1, NULL, log);
        fprintf(stderr, "xna effect %s failed: %s\n", name.c_str(), log);
        if (g_log) g_log("x360 effect %s %s FAILED: %s", name.c_str(), program ? "link" : "compile", log);  // R8: stderr goes nowhere on the Vita
        return false;
    }
    // Uniform locations by name, looked up once per program (glGetUniformLocation walks the program's list).
    GLint loc(uint32_t prog, const std::string& name) {
        std::map<std::string, GLint>& m = locs_[prog];
        std::map<std::string, GLint>::iterator it = m.find(name);
        if (it != m.end()) return it->second;
        GLint l = glGetUniformLocation(prog, name.c_str());
        m[name] = l;
        return l;
    }
    // Binds the target only when it changes (bound_ = 0xffffffff: unknown, e.g. after a delete).
    void bind(uint32_t target, int* w = nullptr, int* h = nullptr) {
        std::map<uint32_t, RT>::iterator it = rts_.find(target);
        const bool rt = target && it != rts_.end();
        const uint32_t want = rt ? target : 0;
        if (want != bound_) {
            glBindFramebuffer(GL_FRAMEBUFFER, rt ? it->second.fbo : 0);
            glViewport(0, 0, rt ? it->second.w : w_, rt ? it->second.h : h_);
            bound_ = want;
        }
        if (w) { *w = rt ? it->second.w : w_; *h = rt ? it->second.h : h_; }
    }
    uint32_t bound_ = 0xffffffffu;
    GlShadow sh_;
    GLuint ibo_ = 0;
    bool iboBound_ = false, iboFailed_ = false;
    std::map<uint32_t, std::map<std::string, GLint> > locs_;
    std::set<uint32_t> wrapSet_;
    std::set<uint32_t> opaque_;  // FW: textures with alpha 255 everywhere
    static bool vertexAlphaFull(const Vertex* v, int quadCount) {
        for (int i = 0; i < quadCount * 4; i++)
            if ((v[i].rgba >> 24) != 255u) return false;
        return true;
    }
    std::set<uint32_t> combos_, texSeen_;  // K19 first-use tracking (diagnostics only)
    int vibPort_ = -1;                     // -1 = not looked up, 0 = no DualShock
    unsigned char vibLarge_ = 0, vibSmall_ = 0;
    int w_, h_;
    uint32_t nextRt_ = 1;
    std::map<uint32_t, RT> rts_;
    uint16_t idx_[kMaxQuads * 6];
};

}  // namespace

Backend* CreateVitaBackend(int w, int h) { return new VitaBackend(w, h); }
VitaGpuStats& VitaStats() { return g_stats; }
void SetVitaLog(void (*log)(const char* fmt, ...)) { g_log = log; }
void SetVitaGlTiming(bool on) { g_glTiming = on; }
void SetVitaGlCache(bool on) { g_glCache = on; }
void SetVitaIbo(bool on) { g_ibo = on; }
void SetVitaOpaque(bool on) { g_opaque = on; }
void VitaInvalidateGlCache() { if (g_self) g_self->InvalidateShadow(); }

}  // namespace xna
#endif  // __vita__
