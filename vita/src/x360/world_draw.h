// World.draw (D360 World.cs 663-893) + World.LoadContent + Boulder.draw: the four tile layers of the 360 renderer.
// Kept out of world.cpp (K4: pure logic, golden-tested) so drawing never touches the exact code.
#pragma once
#include "x360/sprite.h"
#include "x360/world.h"
#include <xna/content.h>
#include <xna/effect.h>
#include <xna/sprite_batch.h>

namespace x360 {

enum DrawLayer { DL_Dirt, DL_Full, DL_Empty, DL_Objects };

struct WorldGfx {
    const xna::Texture2D* tileTextures[100] = {};
    const xna::Texture2D* weakDirtTextures[13] = {};
    const xna::Texture2D* dirtEdgeTextures[9] = {};
    const xna::Texture2D* dirtFilledTextures[4] = {};
    const xna::Texture2D* damageTexture = nullptr;
    const xna::Texture2D* dirtParticleTexture = nullptr;
    const xna::Texture2D* boulderTextures[3] = {};  // Boulder.textures: rock, dirt_clump, ladder
    xna::Effect* emptyParallax = nullptr;            // Minor.emptyParallax (null or switched off: plain LightGray tiles)
    const xna::Matrix* view = nullptr;               // port: draw scale matrix for every Begin
    Sprite* swirlSprite = nullptr;                   // Minor.swirlSprite (teleporter swirl)
    // K16: draw the Dirt / Full / Empty layers grouped by (n-th sprite of a tile, texture) instead of tile by tile.
    // Exact: tiles never overlap each other and each tile keeps its own sprite order; ~15 batches instead of ~500.
    bool groupTiles = true;
    // GAME: perf2 item 1 (switch_360_tilesort): allocation-free stable order of the tile queue; false = std::stable_sort.
    bool tileSortFast = true;
    // K23 presampled dirt (buildDirtAtlas): the weak-dirt sprites of the Dirt layer and of the Full layer's first pass are
    // drawn from an atlas of the GPU's own filtered 36x36 tiles (one cell per texture x colour x quarter-pixel phase), read
    // 1:1 with nearest filtering, instead of minifying the ~420x430 textures 12:1 without mips (texture-cache thrash).
    // null = off (the original draws).
    const xna::RenderTarget2D* dirtAtlas = nullptr;
    bool dirtAtlasFlipV = false;  // the atlas is stored bottom-up (GL target): v counts from its last row
    float dirtCellW = 0.0f;       // tile size on screen (px), an integer
    bool dirtAtlasTex[13] = {};   // weak-dirt texture i is in the atlas (opaque, quad exactly cellW: see world_draw.cpp)
    int dirtAtlasTiles = 0;       // tiles drawn from the atlas (stats; never reset here)
    int skyCulled = 0;            // K24: tiles + boulders left out under drawWorld's cover (stats; never reset here)
    // Returns the number of textures that failed to load (C#: throws "Texture has not been given.").
    int LoadContent(xna::ContentManager& content);
};
extern WorldGfx worldGfx;

// ---- K23 dirt atlas ----
enum { kDirtTextures = 13, kDirtColors = 2, kDirtPhases = 4, kDirtCells = kDirtTextures * kDirtColors * kDirtPhases * kDirtPhases };
// Colour i of the atlas: 0 = the Dirt layer's (168,168,168), 1 = White (Full layer). -1 = not an atlas colour.
int dirtAtlasColorIndex(xna::Color c);
// The atlas target size for this view scale; false = the scale has no fixed quarter-pixel tile phases (atlas off).
bool dirtAtlasSize(float viewScale, int* w, int* h, float* cellW);
// Draws every cell into rt (cleared first; blend None, the original sprite's colour) and sets it nearest-filtered.
// false (nothing drawn) when a weak-dirt texture is missing or not fully opaque (only opaque ones are exact: the atlas
// holds the final pixel, and alpha 255 makes the blend a copy).
bool buildDirtAtlas(xna::RenderTarget2D* rt, float cellW);
// Atlas logical px of a cell's phase-0 point (the cell's quad starts at that + phase / 4).
void dirtAtlasCellOrigin(int cell, float cellW, int atlasW, int* ox, int* oy);
// The quad Draw(weakDirtTextures[ti], dest, colour ci) would make, sampling the atlas instead. false = not drawable from
// the atlas (no atlas, not a quarter phase): draw the original.
bool dirtAtlasQuad(const xna::SpriteBatch& sb, int ti, int ci, const xna::Rectangle& dest, xna::Vertex out[4]);
// K23 device self-check: draws a grid of tiles (every texture, colour and phase) the original way and from the atlas into
// target (0 = back buffer; scratch = that target's object or null) and compares the read-back pixels.
struct DirtAtlasCheck { bool ran = false; long px = 0, covered = 0, diff = 0; int maxDiff = 0, tiles = 0; };
DirtAtlasCheck checkDirtAtlas(xna::SpriteBatch& sb, const xna::Matrix* view, xna::RenderTarget2D* scratch);

// The SpriteBatch must be inside Begin; DL_Empty ends and restarts it around the parallax effect as the C#.
// clip (logic pixels, as the tile rects): tiles and boulders outside it are not drawn (K16: the lantern render target is
// only seen inside the lit area). nullptr = everything, as the C#.
// K23: clip may be an array of clipCount rectangles (a tile or boulder is drawn when it meets any of them).
// K24: cover (logic px): Dirt / Full layer tiles and boulders lying wholly inside it are not drawn. Minor passes the
// sky's rect when the opaque sky is drawn over them later in the frame (their pixels never reach the screen).
// Objects layer (K24): grouped by texture like the other layers when no teleporter (swirl) is in view.
void drawWorld(const World& world, xna::SpriteBatch& sb, xna::Vector2 camera, xna::Vector2 cameraSize, DrawLayer layer,
               const xna::Rectangle* clip = nullptr, int clipCount = 1, const xna::Rectangle* cover = nullptr);

}  // namespace x360
