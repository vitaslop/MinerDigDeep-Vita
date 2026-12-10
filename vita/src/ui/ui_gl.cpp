// vitaGL backend of the UI: draws the DrawList of ui_core in screen pixels (fixed-function, like render.cpp).
// Sprite atlases are shared with render.cpp (render_atlas_texture); font textures are its own.
// SDF text without a shader: at upload the distance field is turned into coverage for the usual text size
// (alpha = clamp((d - 0.5) * k + 0.5), k = 2 * padding * screen px per atlas px) and mipmapped, so linear sampling
// gives anti-aliased edges at any UI size.
#include "../collection.h"
#include "ui.h"
#include "ui_core.h"
#include "ui_hud.h"
#include "../render/pack.h"
#include "../render/render.h"
#include <vitaGL.h>
#include <stdio.h>
#include <math.h>
#include <algorithm>
#include <vector>

namespace mdd_ui {

namespace {
struct Vert { float x, y, u, v; uint32_t c; };
struct GlState {
    std::vector<GLuint> atlas, font;
    std::vector<char> atlasFailed, fontFailed, atlasShared;   // atlasShared: owned by render.cpp, never deleted here
    std::vector<Vert> verts;
    std::vector<uint16_t> idx;
    float fontScaleBaked = 0;
} gs;

void note(const std::string& s) {
    FILE* f = fopen(mdd_xgc::log_path("ui.log").c_str(), "a");
    if (!f) return;
    fprintf(f, "ui: %s\n", s.c_str());
    fclose(f);
}

GLuint upload(const mdd_render::Image& im, bool mip) {
    GLuint t;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mip ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, im.w, im.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, &im.rgba[0]);
    if (mip) glGenerateMipmap(GL_TEXTURE_2D);
    return t;
}

bool bind_tex(const Ui& ui, int tex) {
    std::string err;
    if (tex >= TEX_FONT_BASE) {
        size_t f = (size_t)(tex - TEX_FONT_BASE);
        if (f >= ui.fonts.fonts.size()) return false;
        if (gs.font.size() < ui.fonts.fonts.size()) { gs.font.resize(ui.fonts.fonts.size(), 0); gs.fontFailed.resize(ui.fonts.fonts.size(), 0); }
        if (!gs.font[f] && !gs.fontFailed[f]) {
            mdd_render::Image im;
            if (!mdd_render::load_png((ui.packDir + ui.fonts.atlasFiles[f]).c_str(), &im, &err)) {
                gs.fontFailed[f] = 1; note(err); return false;
            }
            const Font& fo = ui.fonts.fonts[f];
            // typical text: 14 canvas units; coverage ramp one screen pixel wide at that size
            float pxPerAtlasPx = 14.0f * ui.cs.pxPerUnit / fo.point;
            float k = 2.0f * fo.padding * pxPerAtlasPx;
            for (size_t i = 0; i < im.rgba.size(); i += 4) {
                float d = im.rgba[i] / 255.0f;   // grey PNG -> r = g = b = distance
                float a = (d - 0.5f) * k + 0.5f;
                a = a < 0 ? 0 : a > 1 ? 1 : a;
                im.rgba[i] = im.rgba[i + 1] = im.rgba[i + 2] = 255;
                im.rgba[i + 3] = (uint8_t)(a * 255.0f + 0.5f);
            }
            note("font atlas " + ui.fonts.atlasFiles[f] + ": uploading + mipmaps");   // unverified vitaGL path
            // L3b: 2 bytes/texel luminance+alpha (L=255, A=coverage: same sampled RGBA, half the memory; saves 2.8 MB per
            // 1024x1024 atlas, screens byte-identical). Original RGBA upload: file switch_font_rgba in the data dir.
            static int la = -1;
            if (la < 0) { FILE* sf = fopen("ux0:data/MinerDigDeepVita/switch_font_rgba", "rb"); la = sf ? 0 : 1; if (sf) fclose(sf); }
            if (la) {
                std::vector<uint8_t> px(im.rgba.size() / 2);
                for (size_t i = 0, j = 0; i < im.rgba.size(); i += 4, j += 2) { px[j] = 255; px[j + 1] = im.rgba[i + 3]; }
                GLuint t;
                glGenTextures(1, &t);
                glBindTexture(GL_TEXTURE_2D, t);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE_ALPHA, im.w, im.h, 0, GL_LUMINANCE_ALPHA, GL_UNSIGNED_BYTE, &px[0]);
                glGenerateMipmap(GL_TEXTURE_2D);
                gs.font[f] = t;
                note("font atlas uploaded as LUMINANCE_ALPHA");
            } else
            gs.font[f] = upload(im, true);
            note("font atlas uploaded");
#ifdef __vita__
            // FW: free graphics memory after a texture upload, for format A/B runs (switch_font_la).
            note("font mem la=" + std::to_string(la) + " size=" + std::to_string(im.w) + "x" + std::to_string(im.h) +
                 " free_vram=" + std::to_string((unsigned)vglMemFree(VGL_MEM_VRAM)) +
                 " free_ram=" + std::to_string((unsigned)vglMemFree(VGL_MEM_RAM)));
#endif
        }
        if (!gs.font[f]) return false;
        glBindTexture(GL_TEXTURE_2D, gs.font[f]);
        return true;
    }
    size_t a = (size_t)tex;
    if (a >= ui.assets.atlasFiles.size()) return false;
    if (gs.atlas.size() < ui.assets.atlasFiles.size()) {
        gs.atlas.resize(ui.assets.atlasFiles.size(), 0);
        gs.atlasFailed.resize(ui.assets.atlasFiles.size(), 0);
        gs.atlasShared.resize(ui.assets.atlasFiles.size(), 0);
    }
    if (!gs.atlas[a] && !gs.atlasFailed[a]) {
        // Same sprites.json atlas as the world renderer: share its texture (saves 4-16 MB per atlas).
        gs.atlas[a] = mdd_render::render_atlas_texture(ui.assets.atlasFiles[a].c_str());
        if (gs.atlas[a]) gs.atlasShared[a] = 1;
    }
    if (!gs.atlas[a] && !gs.atlasFailed[a]) {
        mdd_render::Image im;
        if (!mdd_render::load_png((ui.packDir + ui.assets.atlasFiles[a]).c_str(), &im, &err)) {
            gs.atlasFailed[a] = 1; note(err); return false;
        }
        gs.atlas[a] = upload(im, false);
    }
    if (!gs.atlas[a]) return false;
    glBindTexture(GL_TEXTURE_2D, gs.atlas[a]);
    return true;
}

uint32_t gl_col(uint32_t argb) {   // 0xAARRGGBB -> bytes R,G,B,A
    return ((argb >> 16) & 0xff) | (argb & 0xff00) | ((argb & 0xff) << 16) | (argb & 0xff000000u);
}

void flush(const Ui& ui, int tex) {
    if (gs.verts.empty()) return;
    bool textured = tex != TEX_WHITE && bind_tex(ui, tex);
    if (tex != TEX_WHITE && !textured) { gs.verts.clear(); return; }
    if (textured) { glEnable(GL_TEXTURE_2D); glEnableClientState(GL_TEXTURE_COORD_ARRAY); }
    else { glDisable(GL_TEXTURE_2D); glDisableClientState(GL_TEXTURE_COORD_ARRAY); }
    size_t quads = gs.verts.size() / 4;
    if (gs.idx.size() < quads * 6) {
        size_t old = gs.idx.size() / 6;
        gs.idx.resize(quads * 6);
        for (size_t i = old; i < quads; i++) {
            uint16_t b = (uint16_t)(i * 4);
            uint16_t* q = &gs.idx[i * 6];
            q[0] = b; q[1] = b + 1; q[2] = b + 2; q[3] = b; q[4] = b + 2; q[5] = b + 3;
        }
    }
    const Vert* v = &gs.verts[0];
    glVertexPointer(2, GL_FLOAT, sizeof(Vert), &v->x);
    if (textured) glTexCoordPointer(2, GL_FLOAT, sizeof(Vert), &v->u);
    glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(Vert), &v->c);
    glDrawElements(GL_TRIANGLES, (GLsizei)(quads * 6), GL_UNSIGNED_SHORT, &gs.idx[0]);
    gs.verts.clear();
}
} // namespace

void ui_gl_release() {
    for (size_t i = 0; i < gs.atlas.size(); i++)
        if (gs.atlas[i] && !(i < gs.atlasShared.size() && gs.atlasShared[i])) glDeleteTextures(1, &gs.atlas[i]);
    for (size_t i = 0; i < gs.font.size(); i++) if (gs.font[i]) glDeleteTextures(1, &gs.font[i]);
    gs.atlas.clear(); gs.font.clear(); gs.atlasFailed.clear(); gs.fontFailed.clear(); gs.atlasShared.clear();
}

namespace {
void draw_list(Ui& ui, const DrawList& dl) {
    if (dl.quads.empty()) return;
    int sw = (int)(ui.cs.unitsW * ui.cs.pxPerUnit + 0.5f), sh = (int)(ui.cs.unitsH * ui.cs.pxPerUnit + 0.5f);
    glViewport(0, 0, sw, sh);
    glMatrixMode(GL_PROJECTION); glLoadIdentity();
    glOrtho(0, sw, sh, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    int curTex = dl.quads[0].tex, curClip = -2;
    const size_t kMaxQuads = 8000;   // 16-bit indices
    size_t nextRot = 0;
    for (size_t i = 0; i < dl.quads.size(); i++) {
        const DrawQuad& q = dl.quads[i];
        if (q.tex != curTex || q.clip != curClip || gs.verts.size() / 4 >= kMaxQuads) {
            flush(ui, curTex);
            curTex = q.tex;
            if (q.clip != curClip) {
                curClip = q.clip;
                if (curClip < 0) glDisable(GL_SCISSOR_TEST);
                else {
                    const Rect& c = dl.clips[curClip];
                    glEnable(GL_SCISSOR_TEST);
                    glScissor((GLint)c.x, (GLint)(sh - (c.y + c.h)), (GLsizei)c.w, (GLsizei)c.h);
                }
            }
        }
        uint32_t c = gl_col(q.color);
        Vert a = {q.x0, q.y0, q.u0, q.v0, c}, b = {q.x1, q.y0, q.u1, q.v0, c};
        Vert d = {q.x1, q.y1, q.u1, q.v1, c}, e = {q.x0, q.y1, q.u0, q.v1, c};
        // FW: rotated UI quads (DrawList::rots, sorted by quad index)
        while (nextRot < dl.rots.size() && dl.rots[nextRot].quad < (int)i) nextRot++;
        if (nextRot < dl.rots.size() && dl.rots[nextRot].quad == (int)i) {
            const DrawRot& r = dl.rots[nextRot];
            rotate_point(r, &a.x, &a.y); rotate_point(r, &b.x, &b.y);
            rotate_point(r, &d.x, &d.y); rotate_point(r, &e.x, &e.y);
        }
        gs.verts.push_back(a); gs.verts.push_back(b); gs.verts.push_back(d); gs.verts.push_back(e);
    }
    flush(ui, curTex);
    glDisable(GL_SCISSOR_TEST);
    glEnable(GL_TEXTURE_2D);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
}
} // namespace

void ui_draw() {
    Ui& ui = ui_instance();
    if (!ui.active()) return;
    static DrawList dl;
    ui.draw(dl);
    draw_list(ui, dl);
}

// FW: L2f: any canvas DrawList (splash, loading fade) through the same backend
void ui_draw_list(const DrawList& dl) { draw_list(ui_instance(), dl); }

// In-game HUD (G10): drawn every game frame before the menus, also while a menu is open (the original keeps it).
void ui_draw_hud() {
    Ui& ui = ui_instance();
    static DrawList dl;
    dl.clear();
    ui_hud().draw(ui, dl);
    if (!ui.screen) fade_quads(dl, 0, ui.root_alpha());   // GAME: H7 the GameScreen view fades in
    draw_list(ui, dl);
}

// FW: bind (= decode + upload on first use) every texture the HUD's draw list uses, plus the digits' font, behind the
// loading screen; the first game frame otherwise uploads the SDF font atlas in the hud stage (~0.5 s, P4b). Draws nothing.
int ui_prewarm_hud() {
    Ui& ui = ui_instance();
    DrawList dl;
    ui_hud().draw(ui, dl);   // const: layout only
    std::vector<int> texs;
    for (size_t i = 0; i < dl.quads.size(); i++) texs.push_back(dl.quads[i].tex);
    for (const char* p = "0123456789$"; *p; p++) {
        int f = -1, s = -1;
        if (ui.fonts.find((uint32_t)(unsigned char)*p, &f, &s)) texs.push_back(TEX_FONT_BASE + f);
    }
    std::sort(texs.begin(), texs.end());
    texs.erase(std::unique(texs.begin(), texs.end()), texs.end());
    int n = 0;
    for (size_t i = 0; i < texs.size(); i++) if (texs[i] != TEX_WHITE && bind_tex(ui, texs[i])) n++;
    glBindTexture(GL_TEXTURE_2D, 0);
    return n;
}

} // namespace mdd_ui
