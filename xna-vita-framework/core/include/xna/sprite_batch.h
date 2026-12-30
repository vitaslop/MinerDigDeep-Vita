// FW: core. Origin: miner-dig-deep-vita/vita/src/x360/xna/sprite_batch.h (copied; includes rewritten to <xna/...>).
// SpriteBatch (XNA 3.1 semantics): deferred collection, sort modes, blend modes, source rect / rotation / origin / scale / flips.
// End() hands the backend one DrawBatch per run of consecutive sprites with the same texture (after sorting).
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <xna/backend.h>
#include <xna/texture.h>
#include <xna/xna_math3d.h>  // Matrix (full 4x4; SpriteBatch uses the 2D part)

namespace xna {

class SpriteFont;
struct SpriteLightSet;  // <xna/lit_sprite.h>

enum class SpriteSortMode { Deferred, Immediate, Texture, BackToFront, FrontToBack };
enum SpriteEffects { SpriteEffects_None = 0, SpriteEffects_FlipHorizontally = 1, SpriteEffects_FlipVertically = 2 };


class SpriteBatch {
public:
    SpriteBatch() {}
    // transform / effect are borrowed until End().
    void Begin(SpriteSortMode sort = SpriteSortMode::Deferred, BlendMode blend = BlendMode::Alpha,
               const Matrix* transform = nullptr, Effect* effect = nullptr);
    void End();
    // FW: FW-LIT-SPRITE-SHADER. After Begin: this batch's sprites are cut into cells lit by `set` (borrowed until End); use it with
    // Effect::Builtin("lit_sprite"). Begin resets it to null = plain sprites.
    void SetLights(const SpriteLightSet* set) { lights_ = set; }

    void Draw(const Texture2D* tex, Vector2 pos, Color c);
    void Draw(const Texture2D* tex, Vector2 pos, const Rectangle* src, Color c, float rot, Vector2 origin, float scale,
              SpriteEffects fx = SpriteEffects_None, float depth = 0);
    void Draw(const Texture2D* tex, Vector2 pos, const Rectangle* src, Color c, float rot, Vector2 origin, Vector2 scale,
              SpriteEffects fx = SpriteEffects_None, float depth = 0);
    void Draw(const Texture2D* tex, Rectangle dest, Color c);
    void Draw(const Texture2D* tex, Rectangle dest, const Rectangle* src, Color c, float rot = 0, Vector2 origin = Vector2(),
              SpriteEffects fx = SpriteEffects_None, float depth = 0);

    void DrawString(const SpriteFont* font, const std::string& text, Vector2 pos, Color c);
    void DrawString(const SpriteFont* font, const std::string& text, Vector2 pos, Color c, float rot, Vector2 origin,
                    float scale, SpriteEffects fx = SpriteEffects_None, float depth = 0);
    void DrawString(const SpriteFont* font, const std::string& text, Vector2 pos, Color c, float rot, Vector2 origin,
                    Vector2 scale, SpriteEffects fx = SpriteEffects_None, float depth = 0);

    // K23: the 4 vertices Draw(tex, dest, c) would queue (after the Begin matrix), not queued. false = nothing drawn.
    bool QuadFor(const Texture2D* tex, Rectangle dest, Color c, Vertex out[4]) const;
    // K23: queue a quad with ready vertices (positions after the matrix, uv of tex), in order with the other sprites.
    void DrawVertices(const Texture2D* tex, const Vertex v[4], float depth = 0);

    bool InBatch() const { return begun_; }
    int SpritesThisBatch() const { return (int)items_.size(); }

private:
    struct Item {
        uint32_t texHandle, texId;
        float depth;
        uint32_t seq;
        Vertex v[4];
    };
    // dx,dy: destination of the origin point; kx,ky: source pixel -> destination pixel; ox,oy origin in source pixels.
    void quad(const Texture2D* tex, float dx, float dy, float kx, float ky, const Rectangle& src, Color c, float rot,
              float ox, float oy, SpriteEffects fx, float depth);
    void verts(const Texture2D* tex, float dx, float dy, float kx, float ky, const Rectangle& src, Color c, float rot,
               float ox, float oy, SpriteEffects fx, Vertex out[4]) const;
    void flush();

    bool begun_ = false;
    bool nestedLogged_ = false;  // FW: FW-PASS-N17: a nested Begin was logged once for this batch object
    SpriteSortMode sort_ = SpriteSortMode::Deferred;
    BlendMode blend_ = BlendMode::Alpha;
    Matrix matrix_;
    bool hasMatrix_ = false;
    Effect* effect_ = nullptr;
    uint32_t seq_ = 0;
    std::vector<Item> items_;
    std::vector<Vertex> run_;
    const SpriteLightSet* lights_ = nullptr;
    std::vector<Vertex> lit_;
    std::vector<uint32_t> idx_;   // FW: flush sorts these indices, not the 96-byte Items
};

}  // namespace xna
