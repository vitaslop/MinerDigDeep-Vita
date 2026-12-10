// render_demo(): synthetic 64x1450 mine drawn from the pack, camera drifting down a shaft, light circle pulsing around the camera.
#include "render.h"
#include "tile_logic.h"
#include <math.h>
#include <string.h>

namespace mdd_render {
namespace {

const char* kPackDir = "ux0:data/MinerDigDeepVita/pack/";

uint8_t g_tiles[GRID_N];
uint8_t g_damage[GRID_N];
bool g_built = false, g_failed = false;

uint32_t hash(uint32_t v) { v ^= v >> 16; v *= 0x7feb352dU; v ^= v >> 15; v *= 0x846ca68bU; v ^= v >> 16; return v; }

void build_mine() {
    memset(g_damage, 0, sizeof g_damage);
    for (int r = 0; r < GRID_H; r++) for (int c = 0; c < GRID_W; c++) {
        int i = c + r * GRID_W;
        uint32_t h = hash((uint32_t)i);
        uint8_t b = 2;
        if (h % 41 == 0) b = 0;
        else if (h % 11 == 0) b = (uint8_t)(128 + (h >> 8) % 22);
        else if (h % 47 == 0) b = 6;
        else if (h % 53 == 0) b = 5;
        else if (h % 29 == 0) b = 4;
        if (b == 2 && (h >> 12) % 23 == 0) g_damage[i] = (uint8_t)(40 + (h >> 4) % 200);
        g_tiles[i] = b;
    }
    // Caves: empty blocks with ladders, and a ladder shaft at x = 0 (column 32) for the camera path.
    for (int r = 1250; r < 1440; r += 9) for (int c = 8; c < 56; c += 11) {
        int w = 3 + (int)(hash(r * 64 + c) % 4), h = 2 + (int)(hash(c * 977 + r) % 3);
        for (int dy = 0; dy < h; dy++) for (int dx = 0; dx < w; dx++) g_tiles[(c + dx) + (r + dy) * GRID_W] = 0;
    }
    for (int r = 1250; r < 1449; r++) { g_tiles[32 + r * GRID_W] = 7; g_tiles[33 + r * GRID_W] = 0; g_tiles[31 + r * GRID_W] = 0; }
    for (int c = 0; c < GRID_W; c++) { g_tiles[c] = 1; g_tiles[c + 1299 * GRID_W] = 10; g_tiles[c + 949 * GRID_W] = 11; g_tiles[c + 1 * GRID_W] = 3; g_tiles[c + 1449 * GRID_W] = 3; }
    for (int r = 0; r < GRID_H; r++) { g_tiles[r * GRID_W] = 1; g_tiles[63 + r * GRID_W] = 1; }
    for (int c = 6; c < 20; c++) { g_tiles[c + 1400 * GRID_W] = 3; g_tiles[c + 1401 * GRID_W] = 3; }  // stone strip (variants)
    g_built = true;
}

} // namespace

void render_demo(unsigned frame) {
    if (g_failed) return;
    if (!g_built) {
        if (!render_init(kPackDir, 960, 544)) { g_failed = true; return; }
        build_mine();
    }
    float t = frame / 60.0f;
    // Slide down the shaft between cell y 710 and 575 (past the depth-150 barrier), swaying sideways.
    float y = 710.0f - fmodf(t * 4.0f, 135.0f);
    Camera cam = {1.5f * sinf(t * 0.7f) + 4.0f, y, 14.0f};
    LightMask light = {cam.x, cam.y, 7.0f + 3.0f * sinf(t * 1.3f)};
    WorldView w = {g_tiles, g_damage, nullptr, nullptr, 12345};
    render_begin_frame(cam);
    render_world(w, light);
    int body = render_find_sprite("player body");
    if (body >= 0) { SpriteDraw d = {body, cam.x, cam.y, 1, 1, 0, 1, 1, 1, 1}; render_sprite(d); }
    render_end_frame();
}

} // namespace mdd_render
