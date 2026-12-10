// Vita renderer interface (vitaGL). Plain structs only: the game side fills these, no dependency on vita/src/game.
// Coordinates are world units = cells, y up (REF_tiles.md): cell (x,y) covers [x,x+1) x [y,y+1), x -32..31, y -725..724.
#pragma once
#include <stdint.h>
#include "render_stats.h"

namespace mdd_render {

struct Camera {
    float x, y;      // view centre in world units
    float height;    // visible height in units (original: 10 above ground, 14 below); width = height * 960/544
};

// Light circle (the SpriteMask): inside it tiles are lit, outside they are drawn dark. diameter 0 = no light.
// diameterY 0 = circle; else an ellipse (the tutorial light is 18 x 16 at (7.5, 724), World.CreateTutorialLight).
struct LightMask { float x, y, diameter, diameterY; };

// GAME: (cards H4/H5) the animated above-ground nodes. Positions are relative to the "Shop and cart" object.
struct CartResource { int sprite; float x, y, rotDeg, scaleY; };
struct SurfaceAnim {
    // Moves a static item of node (surface_logic.h SurfaceNode) to its animated pose.
    void (*retarget)(const void* user, int node, float* x, float* y, float* rotDeg, float* scaleY);
    const void* user;
    bool cartBehind;              // the cart sorts behind the other sprites of its order (shop)
    const CartResource* res;      // sold ores on the cart, in slot order
    int resCount;
};

struct WorldSprite;

// What the game hands over each frame. Pointers must stay valid until render_end_frame.
struct WorldView {
    const uint8_t* tiles;     // 64*1450 tile bytes (row 0 = bottom, bit 7 = resource, id = b - 128)
    const uint8_t* damage;    // optional, same layout: 0..255 = damage / maxDamage; null = no cracks
    const int32_t* blueprint1;  // optional: 5 grid indexes (blueprint_1 pickaxe variants); null = variant 0
    const int32_t* blueprint2;  // optional: 5 grid indexes (blueprint_2 drill variants)
    int32_t damageSeed;       // World damage-variant seed
    const LightMask* extraLights;  // optional extra masks (tutorial light); blueprint lights are added by the renderer
    int extraLightCount;
    float dt;                 // seconds since the last frame for cloud drift and leaf sway; 0 = frozen (paused / menus)
    const SurfaceAnim* surfaceAnim;  // optional: null = the static scene as authored (switch_pc_nosurfaceanim)
    // GAME: H11a prefab sprites between the tilemaps (teleporters, giant crystal), sorted by order (world_objects.h).
    // Always visible (SpriteRenderer mask interaction none), so drawn without the light stencil.
    const WorldSprite* objects;
    int objectCount;
};

struct SpriteDraw {
    int sprite;               // id from render_find_sprite
    float x, y;               // world position of the sprite pivot
    float scaleX, scaleY;     // 1 = native size (w/ppu); negative scaleX mirrors
    float rotDeg;             // counter-clockwise
    float r, g, b, a;         // tint 0..1
};

// GAME: H11a a world sprite with its Unity sorting order (sorting layer Default for all of them).
// disc 1: a filled circle of the sprite's size (Unity's built-in "Circle" sprite; the export only holds a 4x4 white stub).
struct WorldSprite { SpriteDraw d; int order; int disc; };

// Loads sprites.json (atlases are loaded lazily on first use). packDir e.g. "ux0:data/MinerDigDeepVita/pack/".
bool render_init(const char* packDir, int screenW, int screenH);
void render_shutdown();
int render_find_sprite(const char* name);  // -1 if missing
// GL texture name of the atlas with this pack-relative file (as in sprites.json), loaded on first use; 0 if unknown or
// unloadable. Lets the UI share the renderer's atlases instead of uploading a second copy. Owned by the renderer.
int render_preload_surface();   // load the surface atlases now; returns the number loaded
int render_preload_world(double* atlasMs, double* shaderMs);   // P4b: mine atlases + supersample program now
unsigned render_atlas_texture(const char* file);

void render_begin_frame(const Camera& cam);                         // sets projection, clears colour to the sky colour
void render_world(const WorldView& w, const LightMask& light);      // visible area only
void render_sprite(const SpriteDraw& s);                            // queued, drawn at render_end_frame over the world
void render_end_frame();

// Test switches (names without digits). Defaults = the original look.
//   "supersample" 1: ObjectsTilemap drawn with the original 4-tap shader (falls back to 0 if it does not compile); 0 = 1 tap
//   "surface"     1: draw the above-ground scene (sky, hills, clouds, trees, path, shop); 0 = sky colour only (old port)
//   "bplights"    1: a light mask of diameter 5 on every blueprint cell (World Light prefab); 0 = off (old port)
//   L2k exact GPU speed-ups, 1 = on (default), 0 = the original path; pixel-identical either way:
//   "swizzle"     atlases (power-of-two sides) re-laid as GXM swizzled after upload; set before the first atlas loads
//   "opaque"      dirt pattern / cave background / barrier drawn unblended when their texels are verified alpha 255
//   "stclr"       skip draw_light_masks' second stencil clear (render_begin_frame already cleared it to 0)
void render_set_option(const char* name, int value);
int render_get_option(const char* name);  // -1 if unknown

// Test scene from the pack (synthetic mine, moving camera and light). Initialises lazily; call between glClear and vglSwapBuffers.
void render_demo(unsigned frame);

// L2b: cumulative draw calls / quads since start (take per-frame deltas); counters only.
RenderStats render_stats();

} // namespace mdd_render
