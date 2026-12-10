// Particle drawing (card L2g, vitaGL): one draw per texture slot per sort-order range. Atlas slots share the renderer's
// GL textures (render_atlas_texture); loose textures (dust cloud, debris rock, ox coin) are uploaded on first use.
#include "particles.h"
#include "render.h"
#include "pack.h"
#include <vitaGL.h>
#include <stdio.h>
#include <string.h>

namespace mdd_render {

namespace {

// FW: particle GL state (mixed with the game's pack layout).
struct GlState {
    ParticleTable table;
    ParticleSim sim;
    std::string dir;
    std::vector<unsigned> tex;      // per slot, 0 = not loaded yet
    std::vector<uint8_t> texFailed;
    std::vector<std::vector<PVert>> batch;
    uint16_t idx[6 * 256];
    bool loaded = false, enabled = true;
} g;

const int kQuadsPerDraw = 256;

unsigned slot_texture(int s) {
    if (g.tex[s] || g.texFailed[s]) return g.tex[s];
    const ParticleTable::Slot& sl = g.table.slots[s];
    if (sl.atlas) {
        g.tex[s] = render_atlas_texture(sl.file.c_str());  // owned by the renderer
        if (!g.tex[s]) g.texFailed[s] = 1;
        return g.tex[s];
    }
    Image im; std::string err;
    if (!load_png((g.dir + sl.file).c_str(), &im, &err)) {
        g.texFailed[s] = 1;
        printf("particles: %s\n", err.c_str());
        return 0;
    }
    glGenTextures(1, &g.tex[s]);
    glBindTexture(GL_TEXTURE_2D, g.tex[s]);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, im.w, im.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, &im.rgba[0]);
    printf("particles: texture %s %dx%d uploaded\n", sl.file.c_str(), im.w, im.h);
    return g.tex[s];
}

} // namespace

bool particles_load(const char* packDir) {
    if (g.loaded) return true;
    g.dir = packDir ? packDir : "";
    if (!g.dir.empty() && g.dir[g.dir.size() - 1] != '/') g.dir += '/';
    FILE* f = fopen((g.dir + "particles.txt").c_str(), "rb");
    if (!f) { printf("particles: no particles.txt (effects off)\n"); return false; }
    std::string text;
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) text.append(buf, n);
    fclose(f);
    std::string err;
    if (!particles_parse(text, &g.table, &err)) { printf("particles: %s\n", err.c_str()); return false; }
    Pack pack;
    if (!pack.load_index(g.dir.c_str(), &err)) { printf("particles: %s\n", err.c_str()); return false; }
    int missing = particles_resolve(&g.table, pack);
    g.tex.assign(g.table.slots.size(), 0);
    g.texFailed.assign(g.table.slots.size(), 0);
    for (int i = 0; i < kQuadsPerDraw; i++) {
        uint16_t b = (uint16_t)(i * 4), *q = &g.idx[i * 6];
        q[0] = b; q[1] = b + 1; q[2] = b + 2; q[3] = b; q[4] = b + 2; q[5] = b + 3;
    }
    g.sim.reset();
    g.sim.table = &g.table;
    g.loaded = true;
    printf("particles: %d effects, %d texture slots, %d missing sprites\n", (int)g.table.effects.size(),
           (int)g.table.slots.size(), missing);
    return true;
}

ParticleSim& particles_sim() { return g.sim; }

void particles_set_enabled(bool on) {
    g.enabled = on;
    if (!on) g.sim.reset();
}

bool particles_enabled() { return g.enabled && g.loaded; }

void particles_draw(const Camera& cam, int minOrder, int maxOrder) {
    if (!g.loaded || !g.enabled || g.sim.count() == 0) return;
    if (particles_build(g.sim, minOrder, maxOrder, &g.batch) == 0) return;
    float hh = cam.height * 0.5f, hw = hh * (960.0f / 544.0f);  // the Vita screen, as render_begin_frame(960x544)
    glMatrixMode(GL_PROJECTION); glPushMatrix(); glLoadIdentity();
    glOrtho(cam.x - hw, cam.x + hw, cam.y - hh, cam.y + hh, -1, 1);  // y up, as render_begin_frame
    glMatrixMode(GL_MODELVIEW); glPushMatrix(); glLoadIdentity();
    glDisable(GL_STENCIL_TEST);  // Particle renderers: MaskInteraction none
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);  // Particles/Standard Unlit, fade
    glEnable(GL_TEXTURE_2D);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    for (size_t s = 0; s < g.batch.size(); s++) {
        std::vector<PVert>& l = g.batch[s];
        if (l.empty()) continue;
        unsigned tx = slot_texture((int)s);
        if (!tx) continue;
        glBindTexture(GL_TEXTURE_2D, tx);
        size_t quads = l.size() / 4;
        for (size_t q = 0; q < quads; q += kQuadsPerDraw) {
            size_t n = quads - q < (size_t)kQuadsPerDraw ? quads - q : kQuadsPerDraw;
            const PVert* v = &l[q * 4];
            glVertexPointer(2, GL_FLOAT, sizeof(PVert), &v->x);
            glTexCoordPointer(2, GL_FLOAT, sizeof(PVert), &v->u);
            glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(PVert), &v->c);
            glDrawElements(GL_TRIANGLES, (GLsizei)(n * 6), GL_UNSIGNED_SHORT, g.idx);
        }
    }
    glDisable(GL_TEXTURE_2D);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_COLOR_ARRAY);
    glMatrixMode(GL_PROJECTION); glPopMatrix();
    glMatrixMode(GL_MODELVIEW); glPopMatrix();
}

} // namespace mdd_render
