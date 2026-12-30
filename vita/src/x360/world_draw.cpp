// Hand port of World.draw / World.LoadContent / Boulder.draw (D360 World.cs, Boulder.cs).
#include "x360/world_draw.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "x360/tile_order.h"
#include "x360/devtune.h"

namespace x360 {

WorldGfx worldGfx;

int WorldGfx::LoadContent(xna::ContentManager& c) {
    struct P { int i; const char* path; };
    static const P tiles[] = {
        {1, "tiles/empty"}, {3, "tiles/dirt_strong"}, {2, "tiles/dirt_weak_0"}, {19, "resources/gem_large"},
        {6, "resources/gem_small"}, {7, "resources/gem_emerald_small"}, {8, "resources/gem_ruby_Medium"},
        {9, "resources/gem_Saphire_Large"}, {10, "resources/gem_Diamond_Large"}, {11, "resources/copper_ore"},
        {12, "resources/tin_ore"}, {13, "resources/iron_ore"}, {14, "resources/cobalt_ore"}, {15, "resources/silver_ore"},
        {16, "resources/titanium_ore"}, {17, "resources/auroralite_ore"}, {18, "resources/incediolite_ore"},
        {38, "resources/horrorlite_ore"}, {40, "resources/mytholite_ore"}, {42, "resources/royalite_ore"},
        {43, "resources/deathium_ore"}, {39, "resources/toxium_ore"}, {41, "resources/infernalite_ore"},
        {20, "resources/gold_small"}, {21, "resources/gold_small"}, {4, "tiles/grass_roots"}, {24, "tiles/grass"},
        {25, "tiles/empty"}, {22, "items/ladder"}, {5, "tiles/rock"}, {0, "tiles/empty"}, {23, "tiles/empty"},
        {26, "items/blueprint"}, {27, "items/blueprint"}, {28, "items/blueprint"}, {29, "items/blueprint"},
        {30, "items/blueprint"}, {31, "items/blueprint"}, {32, "items/blueprint"}, {33, "items/blueprint"},
        {34, "items/blueprint"}, {35, "items/blueprint"}, {36, "tiles/barrier"}, {37, "tiles/barrier"},
        {44, "scenery/teleporter"}};
    int missing = 0;
    for (const P& p : tiles) tileTextures[p.i] = c.LoadTexture(p.path);
    for (int i = 0; i < 45; i++) missing += tileTextures[i] ? 0 : 1;
    char buf[64];
    for (int i = 0; i < 13; i++) {
        snprintf(buf, sizeof buf, "tiles/dirt_weak_%d", i);
        weakDirtTextures[i] = c.LoadTexture(buf);
        missing += weakDirtTextures[i] ? 0 : 1;
    }
    static const P filled[] = {{0, "tiles/dirt_weak_trfilled"}, {1, "tiles/dirt_weak_tlfilled"},
                               {2, "tiles/dirt_weak_brfilled"}, {3, "tiles/dirt_weak_blfilled"}};
    for (const P& p : filled) missing += (dirtFilledTextures[p.i] = c.LoadTexture(p.path)) ? 0 : 1;
    static const P edges[] = {{6, "tiles/dirt_weak_trconcave"}, {5, "tiles/dirt_weak_tlconcave"},
                              {8, "tiles/dirt_weak_brconcave"}, {7, "tiles/dirt_weak_blconcave"},
                              {2, "tiles/dirt_weak_trconvex"},  {1, "tiles/dirt_weak_tlconvex"},
                              {4, "tiles/dirt_weak_brconvex"},  {3, "tiles/dirt_weak_blconvex"}};
    for (const P& p : edges) missing += (dirtEdgeTextures[p.i] = c.LoadTexture(p.path)) ? 0 : 1;
    missing += (damageTexture = c.LoadTexture("tiles/damage")) ? 0 : 1;
    missing += (dirtParticleTexture = c.LoadTexture("scenery/dirt_part")) ? 0 : 1;
    missing += (boulderTextures[0] = c.LoadTexture("tiles/rock")) ? 0 : 1;
    missing += (boulderTextures[1] = c.LoadTexture("tiles/dirt_clump")) ? 0 : 1;
    missing += (boulderTextures[2] = c.LoadTexture("items/ladder")) ? 0 : 1;
    return missing;
}

// ---- K23 dirt atlas ----
// Exactness: a GPU's pixel = f(the quad's corners relative to the pixel centre, its uv) when the rasteriser is
// translation-invariant. A cell holds the sprite drawn with the same corners (moved by whole pixels in the GPU's own
// memory orientation) and the same uv, so each cell pixel is the pixel the original draw makes; the tile then reads it
// 1:1 with nearest filtering and blends it at alpha 255 (a copy). Hence:
//  - only textures whose quad is exactly cellW wide and high (SpriteBatch's sw * (48 / sw) == 48 in float: 11 of 13)
//    and tiles whose corners are quarter-pixel phases with exactly that size (checked per tile, else the original);
//  - memory orientation: vitaGL targets are bottom-up, the back buffer top-down. Colour 0 (the Dirt layer, drawn on the
//    back buffer) is drawn mirrored into the atlas so its memory geometry is the back buffer's; colour 1 (the Full layer,
//    drawn into the lantern target) is drawn as is. A tile is taken from the atlas only on a target of its colour's
//    orientation (dirtAtlasQuad checks the current target).
// The device self-check (checkDirtAtlas) proves it on the real GPU before the atlas is used.
// Cell layout: C = cellW + 4 px per cell. Index = ((colour * 13 + texture) * 4 + phase y) * 4 + phase x.
int dirtAtlasColorIndex(xna::Color c) {
    if (c.A != 255 || c.R != c.G || c.G != c.B) return -1;
    return c.R == 168 ? 0 : c.R == 255 ? 1 : -1;
}

static xna::Color dirtAtlasColor(int ci) { return ci == 0 ? xna::Color(168, 168, 168, 255) : xna::Color::White(); }
static const int kAtlasCols = 24;

bool dirtAtlasSize(float viewScale, int* w, int* h, float* cellW) {
    // Tile corners are int logic px times viewScale: quarter-pixel phases only when 4 * scale is a whole number, and the
    // cell must be a whole number of px.
    const float q = viewScale * 4.0f, cw = (float)tileSize * viewScale;
    if (!(viewScale > 0.0f) || q != std::floor(q) || cw != std::floor(cw) || cw < 4.0f || cw > 128.0f) return false;
    const int C = (int)cw + 4;
    *w = kAtlasCols * C;
    *h = ((kDirtCells + kAtlasCols - 1) / kAtlasCols) * C;
    *cellW = cw;
    return true;
}

void dirtAtlasCellOrigin(int cell, float cellW, int atlasW, int* ox, int* oy) {
    (void)atlasW;
    const int C = (int)cellW + 4;
    *ox = (cell % kAtlasCols) * C + 2;
    *oy = (cell / kAtlasCols) * C + 2;
}

static void packColor(xna::Vertex& v, xna::Color c) {
    v.rgba = (uint32_t)c.R | ((uint32_t)c.G << 8) | ((uint32_t)c.B << 16) | ((uint32_t)c.A << 24);
}

// The cell is stored mirrored (memory rows = the back buffer's) for colour 0 on a bottom-up backend.
static bool cellMirrored(int ci) { return ci == 0 && worldGfx.dirtAtlasFlipV; }
// A mirrored cell's phase-0 memory row: the cell's logical rectangle [oy - 2, oy - 2 + C) is memory rows
// [AH - oy + 2 - C, AH - oy + 2); the quad (rows + 0..0.75 phase + cellW) starts 2 px inside it.
static int mirrorOrigin(int oy, float cellW, int AH) { return AH - oy - (int)cellW; }

bool buildDirtAtlas(xna::RenderTarget2D* rt, float cellW) {
    WorldGfx& g = worldGfx;
    if (!rt) return false;
    int usable = 0;
    for (int i = 0; i < kDirtTextures; i++) {
        const xna::Texture2D* t = g.weakDirtTextures[i];
        g.dirtAtlasTex[i] = false;
        if (!t || !t->Opaque() || t->Width() <= 0 || t->Height() <= 0) continue;
        // SpriteBatch's dest-rect scale (kx = dest / src) times src: exactly tileSize, or tiles differ in the last bit.
        const float kx = (float)tileSize / (float)t->Width(), ky = (float)tileSize / (float)t->Height();
        const float sx = (float)t->Width() * kx, sy = (float)t->Height() * ky;
        g.dirtAtlasTex[i] = sx == (float)tileSize && sy == (float)tileSize;
        usable += g.dirtAtlasTex[i] ? 1 : 0;
    }
    if (!usable) return false;
    xna::FlushDraws();
    g.dirtAtlasFlipV = xna::GetBackend()->RenderTargetFlipsV();
    g.dirtCellW = cellW;
    xna::RenderTarget2D* prev = xna::GraphicsDevice::GetRenderTarget();
    xna::GraphicsDevice::SetRenderTarget(rt);
    xna::GraphicsDevice::Clear(xna::Color::Transparent());
    xna::BatchInfo bi;
    bi.blend = xna::BlendMode::None;  // opaque texels: the pixel an Alpha-blended draw would leave, written as is
    bi.effect = nullptr;
    bi.target = rt->TargetHandle();
    const float AH = (float)rt->Height();
    for (int cell = 0; cell < kDirtCells; cell++) {
        const int px = cell % 4, py = (cell / 4) % 4, ti = (cell / 16) % kDirtTextures, ci = cell / (16 * kDirtTextures);
        if (!g.dirtAtlasTex[ti]) continue;
        const xna::Texture2D* tex = g.weakDirtTextures[ti];
        int ox, oy;
        dirtAtlasCellOrigin(cell, cellW, rt->Width(), &ox, &oy);
        // The sprite's quad at this phase: corners phase + {0, cellW}, uv 0..u1 as SpriteBatch computes them.
        const float sw = (float)tex->Width(), sh = (float)tex->Height();
        const float us[2] = {0.0f, (0.0f + 1.0f * sw) * (1.0f / sw)}, vs[2] = {0.0f, (0.0f + 1.0f * sh) * (1.0f / sh)};
        const float xs[2] = {(float)ox + 0.25f * (float)px, (float)ox + 0.25f * (float)px + cellW};
        const bool mir = cellMirrored(ci);
        // Mirrored: the quad's memory rows start at mirrorOrigin (inside the cell's own memory rectangle).
        const float y0 = mir ? (float)mirrorOrigin(oy, cellW, rt->Height()) : (float)oy;
        const float ys[2] = {y0 + 0.25f * (float)py, y0 + 0.25f * (float)py + cellW};
        xna::Vertex q[4];
        for (int k = 0; k < 4; k++) {
            const int cx = (k == 1 || k == 2) ? 1 : 0, cy = k >= 2 ? 1 : 0;
            q[k].x = xs[cx];
            q[k].y = mir ? AH - ys[cy] : ys[cy];  // mirrored: memory row = ys (the back buffer's geometry)
            q[k].u = us[cx];
            q[k].v = vs[cy];
            packColor(q[k], dirtAtlasColor(ci));
        }
        bi.texture = tex->Handle();
        xna::SubmitQuads(bi, q, 1);
    }
    xna::GraphicsDevice::SetRenderTarget(prev);
    xna::GetBackend()->SetTextureNearest(rt->Handle());
    g.dirtAtlas = rt;
    return true;
}

bool dirtAtlasQuad(const xna::SpriteBatch& sb, int ti, int ci, const xna::Rectangle& dest, xna::Vertex out[4]) {
    const WorldGfx& g = worldGfx;
    if (!g.dirtAtlas || ti < 0 || ti >= kDirtTextures || ci < 0 || ci >= kDirtColors || !g.dirtAtlasTex[ti]) return false;
    // The target must have the orientation the cell was drawn for (bottom-up backend: colour 0 = back buffer only,
    // colour 1 = render targets only).
    const bool targetFlipped = g.dirtAtlasFlipV && xna::GraphicsDevice::CurrentTargetHandle() != 0;
    if (g.dirtAtlasFlipV && targetFlipped != (ci == 1)) return false;
    if (!sb.QuadFor(g.weakDirtTextures[ti], dest, dirtAtlasColor(ci), out)) return false;
    const float fx0 = std::floor(out[0].x), fy0 = std::floor(out[0].y);
    const float qx = (out[0].x - fx0) * 4.0f, qy = (out[0].y - fy0) * 4.0f;
    if (qx != std::floor(qx) || qy != std::floor(qy)) return false;  // not a quarter phase (e.g. a moved view)
    const float cw = g.dirtCellW;
    if (out[1].x - out[0].x != cw || out[2].x - out[3].x != cw || out[3].y - out[0].y != cw || out[2].y - out[1].y != cw ||
        out[1].y != out[0].y || out[3].x != out[0].x)
        return false;  // not the cell's exact quad
    const int cell = ((ci * kDirtTextures + ti) * 4 + (int)qy) * 4 + (int)qx;
    const float AW = (float)g.dirtAtlas->Width(), AH = (float)g.dirtAtlas->Height();
    int ox, oy;
    dirtAtlasCellOrigin(cell, cw, g.dirtAtlas->Width(), &ox, &oy);
    const bool mir = cellMirrored(ci);
    // Pixel centre c of the tile -> cell origin + (c - floor(corner)): the same offset from the quad's corner as in the
    // cell, so the read lands on that cell pixel's centre (nearest: half a texel of margin either way). v addresses
    // memory rows: mirrored cells are stored the back buffer's way up, the others as drawn (bottom-up when flipped).
    for (int k = 0; k < 4; k++) {
        const float ax = (float)ox + (out[k].x - fx0), ay = (float)oy + (out[k].y - fy0);
        out[k].u = ax / AW;
        const float my = (float)mirrorOrigin(oy, cw, g.dirtAtlas->Height()) + (out[k].y - fy0);
        out[k].v = mir ? my / AH : g.dirtAtlasFlipV ? (AH - ay) / AH : ay / AH;
        out[k].rgba = 0xffffffffu;
    }
    return true;
}

DirtAtlasCheck checkDirtAtlas(xna::SpriteBatch& sb, const xna::Matrix* view, xna::RenderTarget2D* scratch) {
    DirtAtlasCheck r;
    const WorldGfx& g = worldGfx;
    if (!g.dirtAtlas) return r;
    const int W = scratch ? scratch->Width() : xna::GraphicsDevice::BackBufferWidth();
    const int H = scratch ? scratch->Height() : xna::GraphicsDevice::BackBufferHeight();
    const uint32_t target = scratch ? scratch->TargetHandle() : 0;
    std::vector<uint8_t> pix[2];
    xna::RenderTarget2D* prev = xna::GraphicsDevice::GetRenderTarget();
    for (int pass = 0; pass < 2 && (pass == 0 || !pix[0].empty()); pass++) {
        xna::GraphicsDevice::SetRenderTarget(scratch);
        xna::GraphicsDevice::Clear(xna::Color::Transparent());
        sb.Begin(xna::SpriteSortMode::Deferred, xna::BlendMode::Alpha, view);
        int tiles = 0;
        // Tiles 52 logic px apart (no overlap), logic x / y offsets 0..3: every quarter phase at many positions.
        for (int row = 0; row < 64; row++)
            for (int col = 0; col < 64; col++) {
                const xna::Rectangle dest(52 * col + (col & 3), 52 * row + (row & 3), tileSize, tileSize);
                const int ti = (col + row * 5) % kDirtTextures;
                const int ci = !g.dirtAtlasFlipV ? (((col >> 2) + row) & 1) : scratch ? 1 : 0;  // the target's colour
                xna::Vertex v[4];
                if (!sb.QuadFor(g.weakDirtTextures[ti], dest, dirtAtlasColor(ci), v)) continue;
                if (v[2].x > (float)(W - 1) || v[2].y > (float)(H - 1)) continue;  // whole tiles only
                if (pass == 0) {
                    sb.Draw(g.weakDirtTextures[ti], dest, dirtAtlasColor(ci));
                } else if (dirtAtlasQuad(sb, ti, ci, dest, v)) {
                    sb.DrawVertices(g.dirtAtlas, v);
                } else {
                    sb.Draw(g.weakDirtTextures[ti], dest, dirtAtlasColor(ci));  // not from the atlas: the original
                }
                tiles++;
            }
        sb.End();
        xna::FlushDraws();
        r.tiles = tiles;
        if (!xna::GetBackend()->ReadTargetPixels(target, 0, 0, W, H, &pix[pass])) pix[pass].clear();
    }
    xna::GraphicsDevice::SetRenderTarget(prev);
    if (pix[0].empty() || pix[1].size() != pix[0].size()) return r;
    r.ran = true;
    for (size_t i = 0; i < pix[0].size(); i += 4) {
        r.px++;
        if (pix[0][i + 3]) r.covered++;
        int d = 0;
        for (int k = 0; k < 4; k++) d = std::max(d, std::abs((int)pix[0][i + k] - (int)pix[1][i + k]));
        if (d) r.diff++;
        r.maxDiff = std::max(r.maxDiff, d);
    }
    return r;
}

namespace {
// One tile sprite, queued for the grouped draw (pass = its index among its tile's sprites).
struct TileSprite {
    uint32_t key;  // pass << 24 | texture id (ids are creation order, < 2^24)
    const xna::Texture2D* tex;
    xna::Rectangle dest, src;
    bool hasSrc;
    bool raw;         // K23: ready vertices (atlas quad)
    xna::Vertex v[4];
    xna::Color c;
    xna::SpriteEffects fx;
};
std::vector<TileSprite> g_queue;
std::vector<uint32_t> g_keys;  // perf2: keys of g_queue for stableKeyOrder
KeyOrderScratch g_ord;
}  // namespace

void drawWorld(const World& world, xna::SpriteBatch& sb, xna::Vector2 camera, xna::Vector2 cameraSize, DrawLayer layer,
               const xna::Rectangle* clip, int clipCount, const xna::Rectangle* cover) {
    WorldGfx& g = worldGfx;
    bool group = g.groupTiles && layer != DL_Objects;
    if (layer != DL_Dirt && layer != DL_Full) cover = nullptr;  // only these layers are drawn before the sky
    g_queue.clear();
    int pass = 0;  // sprite index within the current tile
    auto clipped = [&](const xna::Rectangle& r) {
        if (!clip) return false;
        for (int k = 0; k < clipCount; k++)
            if (r.Intersects(clip[k])) return false;
        return true;
    };
    // Same quad as the C#'s Draw(tex, rect, colour) / Draw(tex, rect, &src, colour, 0, origin 0, fx, 0).
    // K23: a weak-dirt sprite (texture index ti) of the Dirt layer or the Full layer's first pass comes from the atlas.
    auto put = [&](const xna::Texture2D* tex, const xna::Rectangle& dest, const xna::Rectangle* src, xna::Color c,
                   xna::SpriteEffects fx, int ti = -1) {
        if (!tex) return;
        xna::Vertex av[4];
        const bool atlas = g.dirtAtlas && ti >= 0 && pass == 0 && !src && fx == xna::SpriteEffects_None &&
                           tex == g.weakDirtTextures[ti] && dirtAtlasQuad(sb, ti, dirtAtlasColorIndex(c), dest, av);
        if (atlas) g.dirtAtlasTiles++;
        if (!group) {
            if (atlas) sb.DrawVertices(g.dirtAtlas, av);
            else sb.Draw(tex, dest, src, c, 0.0f, xna::Vector2(0.0f, 0.0f), fx, 0.0f);
            return;
        }
        TileSprite s;
        const xna::Texture2D* keyTex = atlas ? g.dirtAtlas : tex;
        s.key = ((uint32_t)pass << 24) | (keyTex->Id() & 0xffffffu);
        s.tex = keyTex; s.dest = dest; s.hasSrc = src != nullptr;
        s.raw = atlas;
        if (atlas) for (int k = 0; k < 4; k++) s.v[k] = av[k];
        if (src) s.src = *src;
        s.c = c; s.fx = fx;
        g_queue.push_back(s);
        pass++;
    };
    const int mapWidth = world.width(), mapHeight = world.height();
    const Tile* tiles = world.tiles();
    int num = (int)camera.X / tileSize;
    num--;
    int num2 = (int)camera.Y / tileSize;
    if (num < 0) num = 0;
    if (num2 < 0) num2 = 0;
    int num3 = num + (int)cameraSize.X / tileSize + 2;
    int num4 = num2 + (int)cameraSize.Y / tileSize + 2;
    if (num3 >= mapWidth) num3 = mapWidth - 1;
    if (num4 >= mapHeight) num4 = mapHeight - 1;
    if (x360::g_dev.cull < 1.0f) {  // GAME: dev draw extent: drop the outer tile rings, same share each side (1 = original)
        const float keep = (1.0f - x360::g_dev.cull) * 0.5f;
        const int cx = (int)((num3 - num) * keep), cy = (int)((num4 - num2) * keep);
        num += cx; num3 -= cx; num2 += cy; num4 -= cy;
    }
    if (layer == DL_Objects && g.groupTiles) {
        // K24: every Objects sprite fills exactly its own tile (grass, ladder), so drawing them grouped by texture gives
        // the same pixels; the teleporter's swirl is a sprite of its own, so a teleporter in view keeps tile order.
        group = true;
        for (int i = num; i <= num3 && group; i++)
            for (int j = num2; j <= num4; j++)
                if (tiles[world.tileIndex(i, j)].type == TELEPORTER) { group = false; break; }
    }
    xna::Rectangle val;
    if (layer == DL_Empty) {
        sb.End();
        xna::Vector2 val2(0.0f - camera.X, 0.0f - camera.Y);
        val2 /= (float)tileSize;
        val2 += camera / (float)tileSize * 0.93f;
        if (g.emptyParallax) g.emptyParallax->SetValue("offset", val2);
        sb.Begin(xna::SpriteSortMode::Deferred, xna::BlendMode::Alpha, g.view, g.emptyParallax);
    }
    xna::Rectangle value, value2;
    const xna::Color lightGray = xna::Color::LightGray();
    for (int i = num; i <= num3; i++) {
        val.X = i * tileSize - (int)camera.X;
        val.Width = tileSize;
        for (int j = num2; j <= num4; j++) {
            val.Y = j * tileSize - (int)camera.Y;
            val.Height = tileSize;
            if (clipped(val)) continue;
            if (cover && cover->Contains(val)) { g.skyCulled++; continue; }
            const Tile& t = tiles[world.tileIndex(i, j)];
            pass = 0;
            switch (layer) {
            case DL_Objects:
                if (t.type == GRASS_TALL || t.type == GRASS) {
                    put(g.tileTextures[t.type], val, nullptr, xna::Color::White(), xna::SpriteEffects_None);
                } else if (group && t.type == LADDER) {
                    put(g.tileTextures[t.type], val, nullptr, xna::Color::White(), xna::SpriteEffects_None);
                } else if (t.type == LADDER || t.type == TELEPORTER) {
                    if (t.type == TELEPORTER && g.swirlSprite) {
                        float scale = Sprite::scale;
                        Sprite::scale = 0.75f;
                        g.swirlSprite->draw(sb, xna::Vector2((float)val.X, (float)val.Y), xna::SpriteEffects_None);
                        Sprite::scale = scale;
                    }
                    sb.Draw(g.tileTextures[t.type], val, xna::Color::White());
                }
                break;
            case DL_Dirt:
                put(g.weakDirtTextures[t.random], val, nullptr, xna::Color(168, 168, 168, 255), xna::SpriteEffects_None,
                    t.random);
                break;
            case DL_Empty: {
                if (t.type == SKY || t.type == EMPTY_UNKNOWN || t.type == GRASS_TALL) break;
                const bool filled = world.isTileFilled(i, j);
                if (t.edges == 0 && !filled) put(g.tileTextures[1], val, nullptr, lightGray, xna::SpriteEffects_None);
                if (t.edges == 0) break;
                if (!filled) {
                    put((t.edges & 0x20) ? g.dirtEdgeTextures[6] : g.dirtFilledTextures[0], val, nullptr, lightGray, xna::SpriteEffects_None);
                    put((t.edges & 0x10) ? g.dirtEdgeTextures[5] : g.dirtFilledTextures[1], val, nullptr, lightGray, xna::SpriteEffects_None);
                    put((t.edges & 0x40) ? g.dirtEdgeTextures[7] : g.dirtFilledTextures[3], val, nullptr, lightGray, xna::SpriteEffects_None);
                    put((t.edges & 0x80) ? g.dirtEdgeTextures[8] : g.dirtFilledTextures[2], val, nullptr, lightGray, xna::SpriteEffects_None);
                } else {
                    if (t.edges & 2) put(g.dirtEdgeTextures[2], val, nullptr, lightGray, xna::SpriteEffects_None);
                    if (t.edges & 1) put(g.dirtEdgeTextures[1], val, nullptr, lightGray, xna::SpriteEffects_None);
                    if (t.edges & 4) put(g.dirtEdgeTextures[3], val, nullptr, lightGray, xna::SpriteEffects_None);
                    if (t.edges & 8) put(g.dirtEdgeTextures[4], val, nullptr, lightGray, xna::SpriteEffects_None);
                }
                break;
            }
            case DL_Full: {
                if (t.type != SKY && t.type != GRASS_TALL) {
                    xna::Color val3 = t.type == EMPTY_UNKNOWN ? xna::Color::Gray() : xna::Color::White();
                    put(g.weakDirtTextures[t.random], val, nullptr, val3, xna::SpriteEffects_None, t.random);
                    val.Width = tileSize;
                    val.Height = tileSize;
                    xna::SpriteEffects fx = xna::SpriteEffects_None;
                    TILE_TYPE type = (TILE_TYPE)t.type;
                    if (type != EMPTY && type != EMPTY_UNKNOWN && type != GRASS_TALL && type != SKY && type != DIRT_WEAK &&
                        type != START) {
                        const xna::Texture2D* tex = g.tileTextures[t.type];
                        if (tex) {
                            value = xna::Rectangle(0, 0, tex->Width(), tex->Height());
                            if (t.random > 5 && t.type != GRASS) {
                                fx = xna::SpriteEffects_FlipHorizontally;
                                if (t.random > 8 && t.type == ROCK) {
                                    fx = xna::SpriteEffects_FlipVertically;  // XNA 3.1 value 256
                                    if (t.random > 10)
                                        fx = (xna::SpriteEffects)(xna::SpriteEffects_FlipHorizontally |
                                                                  xna::SpriteEffects_FlipVertically);  // 257
                                }
                            }
                            put(tex, val, &value, xna::Color::White(), fx);
                        }
                    }
                    if (t.damage > 0.0f && tileData[t.type].isDrillable && g.damageTexture) {
                        value2 = xna::Rectangle(0, 0, g.damageTexture->Width(), g.damageTexture->Height());
                        xna::Color white2 = xna::Color::White();
                        float num6 = t.damage / tileData[t.type].maxDamage;
                        num6 *= 0.85f;
                        num6 += 0.15f;
                        white2.A = (uint8_t)(int)(255.0f * num6);
                        put(g.damageTexture, val, &value2, white2, fx);
                        put(g.damageTexture, val, &value2, white2, fx);
                    }
                }
                if (t.type == BARRIER_1 || t.type == BARRIER_2) put(g.tileTextures[t.type], val, nullptr, xna::Color::White(), xna::SpriteEffects_None);
                break;
            }
            }
        }
    }
    if (group && !g_queue.empty()) {
        auto emit = [&](const TileSprite& q) {
            if (q.raw) sb.DrawVertices(q.tex, q.v);
            else sb.Draw(q.tex, q.dest, q.hasSrc ? &q.src : nullptr, q.c, 0.0f, xna::Vector2(0.0f, 0.0f), q.fx, 0.0f);
        };
        int mode = -1;
        if (g.tileSortFast) {  // perf2: same order as the stable_sort below, no allocation, no struct moves
            const int n = (int)g_queue.size();
            g_keys.resize((size_t)n);
            for (int i = 0; i < n; i++) g_keys[(size_t)i] = g_queue[(size_t)i].key;
            mode = stableKeyOrder(g_keys.data(), n, g_ord);
            if (mode == 1) for (const TileSprite& q : g_queue) emit(q);
            else if (mode == 0) for (int i = 0; i < n; i++) emit(g_queue[(size_t)g_ord.order[(size_t)i]]);
        }
        if (mode < 0) {
            std::stable_sort(g_queue.begin(), g_queue.end(),
                             [](const TileSprite& x, const TileSprite& y) { return x.key < y.key; });
            for (const TileSprite& q : g_queue) emit(q);
        }
        g_queue.clear();
    }
    if (layer == DL_Empty) {
        sb.End();
        sb.Begin(xna::SpriteSortMode::Deferred, xna::BlendMode::Alpha, g.view);
    }
    const std::vector<Boulder>& boulders = world.getBoulders();
    for (size_t k = 0; k < boulders.size(); k++) {  // Boulder.draw
        const Boulder& b = boulders[k];
        if (b.deleteMe || (int)b.type < 0 || (int)b.type > 2 || !g.boulderTextures[b.type]) continue;
        xna::Rectangle r((int)b.position.X - (int)camera.X, (int)b.position.Y - (int)camera.Y, (int)b.size.X, (int)b.size.Y);
        if (clipped(r)) continue;
        if (cover && cover->Contains(r)) { g.skyCulled++; continue; }
        sb.Draw(g.boulderTextures[b.type], r, xna::Color::White());
    }
}

}  // namespace x360
