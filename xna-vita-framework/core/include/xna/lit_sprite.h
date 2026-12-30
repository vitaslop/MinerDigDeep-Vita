// FW: core (FW-LIT-SPRITE-SHADER). Point-lit sprites without a per-pixel light loop: quads are cut into cells and the light is computed at
// the cell corners on the CPU, so the pixel shader (Effect::Builtin("lit_sprite")) is one texture read. Maths of an XBLIG "normal (0,0,1)"
// pixel light shader: rgb = texture * (ambient * tint + sum of light colour * N.L * falloff), alpha = texture * tint. Light between the corners
// is interpolated, so a cell bigger than about a quarter of a light's range shows; 8-bit light colour saturates at 2.0.
//   Effect* e = Effect::Builtin("lit_sprite");            // nullptr: compile failed, draw unlit
//   batch.Begin(sort, blend, nullptr, e); batch.SetLights(&set); ... batch.End();
// SetLights is off (null) by default, and then nothing here runs.
#pragma once
#include <vector>
#include <xna/backend.h>

namespace xna {

struct SpriteLight {
    float r = 1, g = 1, b = 1, pad0 = 0;
    float x = 0, y = 0, z = 1, pad1 = 0;      // same space as the queued vertices: screen pixels after the Begin matrix; z = height above the sprites
    float falloff = 1, invRange = 0;          // weight = (1 - distance * invRange) ^ falloff; falloff 0 = no attenuation
    float pad2 = 0, pad3 = 0;
};

struct SpriteLightSet {
    const SpriteLight* lights = nullptr;      // borrowed until SpriteBatch::End
    int count = 0;
    float ambient[3] = {1, 1, 1};
    float cell = 32;                          // longest cell edge in pixels (an edge is cut into 1 to 96 cells)
    float width = 960, height = 544;          // target size: cells wholly outside are dropped
};

// Appends the lit cells of `quadCount` quads (4 vertices each, in perimeter order as SpriteBatch makes them) to *out, in draw order.
// Vertex colour out = half the light (the shader doubles it), alpha = the quad's own.
void LightQuads(const SpriteLightSet& set, const Vertex* quads, int quadCount, std::vector<Vertex>* out);

}  // namespace xna
