// Hand port of D360 Scenery.cs. scenery.xml is parsed once into a table (same values the C# re-reads per object).
#include "x360/scenery.h"
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <vector>
#include "x360/random360.h"
#include <xna/sprite_batch.h>

namespace x360 {

SceneryEnv sceneryEnv;

namespace {

const char* kTypeNames[ST_Count] = {"Shop", "Tree", "Grass", "Cloud", "SavePoint", "Steel", "Light", "Mist", "Crystal",
                                    "Mountains", "Hills"};

struct XmlEntry {
    bool present = false;
    bool hasFrameTime = false, hasLooping = false, hasFrameWidth = false;
    int frameTime = 500;
    bool looping = true;
    int frameWidth = 0;
    xna::Vector2 minSpeed, maxSpeed;
    bool hasDarken = false, darken = false, hasParallax = false, hasScale = false;
    float parallax = 1.0f, scale = 1.0f;
};
XmlEntry g_xml[ST_Count];
bool g_xmlLoaded = false;

std::vector<xna::Vector2> g_leafPositions;  // static List<Vector2> leafPositions

// .NET bool.Parse: "true"/"false", case-insensitive.
bool parseBool(const std::string& s) { return s.size() == 4 && (s[0] == 't' || s[0] == 'T'); }

}  // namespace

bool Scenery::LoadXml(const std::string& xml, std::string* err) {
    for (int i = 0; i < ST_Count; i++) g_xml[i] = XmlEntry();
    // Element per type: <Name attr = "value" ...>. The first element named like the type wins (the C# stops there).
    size_t p = 0;
    while ((p = xml.find('<', p)) != std::string::npos) {
        p++;
        if (p < xml.size() && (xml[p] == '/' || xml[p] == '?' || xml[p] == '!')) continue;
        size_t e = p;
        while (e < xml.size() && (isalnum((unsigned char)xml[e]) || xml[e] == '_')) e++;
        std::string name = xml.substr(p, e - p);
        size_t close = xml.find('>', e);
        if (close == std::string::npos) break;
        int t = -1;
        for (int i = 0; i < ST_Count; i++)
            if (name == kTypeNames[i]) t = i;
        if (t >= 0 && !g_xml[t].present) {
            XmlEntry& x = g_xml[t];
            x.present = true;
            size_t a = e;
            while (a < close) {
                while (a < close && isspace((unsigned char)xml[a])) a++;
                size_t ne = a;
                while (ne < close && (isalnum((unsigned char)xml[ne]) || xml[ne] == '_')) ne++;
                if (ne == a) break;
                std::string an = xml.substr(a, ne - a);
                size_t q1 = xml.find('"', ne);
                if (q1 == std::string::npos || q1 > close) break;
                size_t q2 = xml.find('"', q1 + 1);
                if (q2 == std::string::npos || q2 > close) break;
                std::string v = xml.substr(q1 + 1, q2 - q1 - 1);
                a = q2 + 1;
                float f = (float)std::strtod(v.c_str(), nullptr);
                if (an == "frameTime") { x.frameTime = std::atoi(v.c_str()); x.hasFrameTime = true; }
                else if (an == "looping") { x.looping = parseBool(v); x.hasLooping = true; }
                else if (an == "frameWidth") { x.frameWidth = std::atoi(v.c_str()); x.hasFrameWidth = true; }
                else if (an == "minimumSpeedX") x.minSpeed.X = f;
                else if (an == "maximumSpeedX") x.maxSpeed.X = f;
                else if (an == "minimumSpeedY") x.minSpeed.Y = f;
                else if (an == "maximumSpeedY") x.maxSpeed.Y = f;
                else if (an == "darkenBackground") { x.darken = parseBool(v); x.hasDarken = true; }
                else if (an == "parallaxValue") { x.parallax = f; x.hasParallax = true; }
                else if (an == "scale") { x.scale = f; x.hasScale = true; }
            }
        }
        p = close + 1;
    }
    g_xmlLoaded = true;
    int n = 0;
    for (int i = 0; i < ST_Count; i++) n += g_xml[i].present ? 1 : 0;
    if (n == 0 && err) *err = "scenery.xml: no scenery types";
    return n > 0;
}

void Scenery::ResetLeaves() { g_leafPositions.clear(); }
// GAME: the 40 leaf offsets are a shared static list (Random(998), the same every time). A game loaded from a save builds its
// trees through the reader constructor, so it must fill the list too, or those trees draw no leaves (12-13 regression).
static void fillLeafPositions() {
    if (!g_leafPositions.empty()) return;
    Random360 random(998);
    for (int i = 0; i < 40; i++) {
        float num = (float)(random.NextDouble() * 240.0);
        float num2 = (float)(random.NextDouble() * 3.14159 * 2.0);
        g_leafPositions.push_back(xna::Vector2((float)(std::sin((double)num2) * (double)num),
                                               (float)(std::cos((double)num2) * (double)num)));
    }
}

Scenery::Scenery(SceneryType type, bool inFront) {
    type_ = type;
    drawInFront_ = inFront;
    fillLeafPositions();
    setup();
}

Scenery::Scenery(xna::BinaryReader& r) {
    loadData(r);
    fillLeafPositions();
    setup();
}

void Scenery::setup() {
    const xna::Texture2D* tex = (type_ >= 0 && type_ < ST_Count) ? sceneryEnv.textures[type_] : nullptr;
    int num = 500;
    bool loop = true;
    int num2 = tex ? tex->Width() : 1;
    darkenBackground_ = false;
    parallaxValue_ = 1.0f;
    scale_ = 1.0f;
    xna::Vector2 val, val2;
    ok_ = type_ >= 0 && type_ < ST_Count && g_xml[type_].present;
    if (ok_) {
        const XmlEntry& x = g_xml[type_];
        if (x.hasFrameTime) num = x.frameTime;
        if (x.hasLooping) loop = x.looping;
        if (x.hasFrameWidth) num2 = x.frameWidth;
        val = x.minSpeed;
        val2 = x.maxSpeed;
        if (x.hasDarken) darkenBackground_ = x.darken;
        if (x.hasParallax) parallaxValue_ = x.parallax;
        if (x.hasScale) scale_ = x.scale;
    }
    // C#: "Type not found in xml file." throws before the draws; here the object stays inert (ok() false).
    velocity.X = (float)rnd.NextDouble() * (val2.X - val.X) + val.X;
    velocity.Y = (float)rnd.NextDouble() * (val2.Y - val.Y) + val.Y;
    if (drawInFront_) parallaxValue_ = 1.0f;
    size.X = (float)num2;
    size.Y = (float)(tex ? tex->Height() : 0);
    if (num2 <= 0) num2 = 1;
    animation_ = Animation(tex, (float)num, loop, num2);
    sprite_ = Sprite();
    sprite_.setColour(xna::Color::White());
    if (!drawInFront_ && darkenBackground_) sprite_.setColour(xna::Color::Gray());
    if (type_ == ST_Light) sprite_.setColour(xna::Color(50, 50, 255, 200));
    sprite_.play(&animation_);
}

void Scenery::saveData(xna::BinaryWriter& w) const {
    saveObjData(w);
    w.Write(drawInFront_);
    w.WriteInt32((int32_t)type_);
    w.WriteDouble((double)gravity_.X);
    w.WriteDouble((double)gravity_.Y);
}

void Scenery::loadData(xna::BinaryReader& r) {
    loadObjData(r);
    drawInFront_ = r.ReadBoolean();
    type_ = (SceneryType)r.ReadInt32();
    gravity_.X = (float)r.ReadDouble();
    gravity_.Y = (float)r.ReadDouble();
}

void Scenery::update(float deltaTime) {
    position.X += velocity.X * deltaTime;
    position.Y += velocity.Y * deltaTime;
    velocity.Y += gravity_.Y * deltaTime;
    sprite_.update(deltaTime * 1000.0f);
}

namespace treefade {
float kRadius = 98.0f;  // GAME: runtime (Options slider, setRadiusScale); 98 = the approved default
float kEdge = 49.0f;
void setRadiusScale(float s) { kRadius = 98.0f * s; kEdge = kRadius * 0.5f; }
float smooth(float e0, float e1, float x) {
    if (x <= e0) return 0.0f;
    if (x >= e1) return 1.0f;
    const float t = (x - e0) / (e1 - e0);
    return t * t * (3.0f - 2.0f * t);
}
float distToRect(xna::Vector2 p, float x, float y, float w, float h) {
    const float dx = p.X < x ? x - p.X : p.X > x + w ? p.X - (x + w) : 0.0f;
    const float dy = p.Y < y ? y - p.Y : p.Y > y + h ? p.Y - (y + h) : 0.0f;
    return std::sqrt(dx * dx + dy * dy);
}
float revealFactor(float px, float py, float cx, float cy, float r, float edge, float strength) {
    const float dx = px - cx, dy = py - cy;
    float t = (std::sqrt(dx * dx + dy * dy) - (r - edge)) / edge;
    t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
    t = t * t * (3.0f - 2.0f * t);
    return 1.0f - strength * (1.0f - t);
}
// FW: shader source built into the binary (a pack/VPK file override cannot miss it); must equal the .cg files (test).
const char* const kVertSrc = R"CG(// tree_reveal (port's own, K27): plain sprite transform; vPix = the vertex in target pixels for the reveal circle.
void main(float2 aPos, float2 aUv, float4 aCol,
          uniform float4 uXform,
          out float4 vPos : POSITION, out float2 vUv : TEXCOORD0, out float4 vCol : COLOR,
          out float2 vPix : TEXCOORD1) {
    float2 ndc = aPos * uXform.xy + uXform.zw;
    vPos = float4(ndc.x, ndc.y, 0.0, 1.0);
    vUv = aUv;
    vCol = aCol;
    vPix = aPos;
}
)CG";
const char* const kFragSrc = R"CG(// tree_reveal (port's own, K27): front trees see-through inside a fixed circle around the player. reveal = (centre x,
// y, radius, soft rim) in target pixels; revealOn = 0..1 alpha of the effect (0 = the plain sprite). clipA / clipB =
// the same four numbers for the circles around the tent and the shop: nothing is see-through outside them.
// Perf (treeperf): from the radius out the factor is exactly 1, so those pixels (most of a tree) skip the circle math.
float4 main(float2 vUv : TEXCOORD0, float4 vCol : COLOR, float2 vPix : TEXCOORD1,
            uniform sampler2D uTex, uniform float4 reveal, uniform float revealOn,
            uniform float4 clipA, uniform float4 clipB) : COLOR {
    float4 c = tex2D(uTex, vUv) * vCol;
    float dx = vPix.x - reveal.x;
    float dy = vPix.y - reveal.y;
    float d2 = dx * dx + dy * dy;
    if (d2 < reveal.z * reveal.z) {
        float t = saturate((sqrt(d2) - (reveal.z - reveal.w)) / reveal.w);
        t = t * t * (3.0 - 2.0 * t);
        float ax = vPix.x - clipA.x;
        float ay = vPix.y - clipA.y;
        float a = saturate((sqrt(ax * ax + ay * ay) - (clipA.z - clipA.w)) / clipA.w);
        a = a * a * (3.0 - 2.0 * a);
        float bx = vPix.x - clipB.x;
        float by = vPix.y - clipB.y;
        float b = saturate((sqrt(bx * bx + by * by) - (clipB.z - clipB.w)) / clipB.w);
        b = b * b * (3.0 - 2.0 * b);
        float inside = max(1.0 - a, 1.0 - b);
        c.w = c.w * (1.0 - revealOn * inside * (1.0 - t));
    }
    return c;
}
)CG";
}  // namespace treefade

xna::Rectangle Scenery::screenRect(xna::Vector2 camera) const {
    const float s = kGameScale * scale_;
    return xna::Rectangle((int)position.X - (int)(camera.X * parallaxValue_), (int)position.Y - (int)camera.Y,
                          (int)(size.X * s), (int)(size.Y * s));
}

void Scenery::draw(xna::SpriteBatch& sb, xna::Vector2 camera, xna::Vector2 cameraSize) {
    (void)cameraSize;
    if (!ok_) return;
    float num = Sprite::scale;
    Sprite::scale *= scale_;
    xna::Vector2 val((float)((int)position.X - (int)(camera.X * parallaxValue_)), (float)((int)position.Y - (int)camera.Y));
    if (type_ == ST_Light) {
        val.Y -= (float)kTileSize * 1.5f;
        val.X -= (float)kTileSize * 1.5f;
    }
    if (type_ == ST_Grass) {
        val.Y += size.Y * scale_ * kGameScale;
        sb.End();
        xna::Effect* fx = sceneryEnv.grassEffect ? sceneryEnv.grassSway : nullptr;
        sb.Begin(xna::SpriteSortMode::Deferred, xna::BlendMode::Alpha, sceneryEnv.view, fx);
        sprite_.draw(sb, val, xna::SpriteEffects_None);
        sb.End();
        sb.Begin(xna::SpriteSortMode::Deferred, xna::BlendMode::Alpha, sceneryEnv.view);
    } else if (type_ == ST_Tree) {
        const xna::Texture2D* trunk = sceneryEnv.treeTrunk;
        const xna::Texture2D* leaves = sceneryEnv.treeLeaves;
        // GAME: K27 a front tree touching the reveal circle draws in its own batch with the tree_reveal effect; every
        // other tree (and every tree with the reveal off) goes through the unchanged original path.
        const TreeFade& tf = sceneryEnv.treeFade;
        bool reveal = false;
        if (trunk && tf.on && tf.effect && drawInFront_) {
            const float lw = leaves ? (float)(leaves->Width() + leaves->Height()) : 0.0f;  // rotated leaf reach
            const float x0 = val.X + (float)(trunk->Width() / 2) - 240.0f - lw, x1 = val.X + (float)(trunk->Width() / 2) + 240.0f + lw;
            const float y0 = val.Y - 240.0f - lw, y1 = val.Y + (float)trunk->Height();
            reveal = treefade::distToRect(tf.center, x0, y0, x1 - x0, y1 - y0) < treefade::kRadius;
        }
        if (trunk) {
            const bool drawLeaves = leaves && val.Y + (float)trunk->Height() >= 0.0f;
            const float num2 = ((float)std::sin((double)((float)sceneryEnv.totalTimeMS * 0.0007f)) + 0.7853975f) * 0.2f - 0.5f;
            const int nLeaves = drawLeaves ? (int)g_leafPositions.size() : 0;
            const float lx0 = val.X + (float)(trunk->Width() / 2);  // the leaves' pivot base (val.X below)
            // GAME: treeperf: only the run of draws (trunk = 0, then the leaves in draw order) whose quad comes within the
            // reveal circle AND a building circle goes through the effect; outside both its factor is exactly 1, so
            // the rest draws plain with the same pixels, in the same order and the same number of batch switches.
            int first = -1, last = -1;
            if (reveal) {
                const float m = 4.0f;  // logic px of slack for vertex rounding / pixel centres
                const xna::Vector2 c = tf.center;
                auto needs = [&](float dr, float da, float db) {
                    return dr < treefade::kRadius + m && (da < tf.clip[0][2] + m || db < tf.clip[1][2] + m);
                };
                const xna::Vector2 ca(tf.clip[0][0], tf.clip[0][1]), cb(tf.clip[1][0], tf.clip[1][1]);
                const float tw = (float)trunk->Width(), th = (float)trunk->Height();
                if (needs(treefade::distToRect(c, val.X, val.Y, tw, th), treefade::distToRect(ca, val.X, val.Y, tw, th),
                          treefade::distToRect(cb, val.X, val.Y, tw, th))) first = last = 0;
                if (nLeaves > 0) {
                    float cs = 1.0f, sn = 0.0f;  // as SpriteBatch::verts
                    if (num2 != 0.0f) { cs = (float)std::cos((double)num2); sn = (float)std::sin((double)num2); }
                    const float w = (float)leaves->Width(), h = (float)leaves->Height();
                    const float ox = (float)(leaves->Width() / 2), oy = 10.0f;
                    for (int i = nLeaves - 1, k = 1; i >= 0; i--, k++) {
                        const float px = (float)((int)lx0 + (int)g_leafPositions[i].X);
                        const float py = (float)((int)val.Y + (int)g_leafPositions[i].Y);
                        auto d = [&](xna::Vector2 p) {  // p in the leaf's unrotated frame vs its source rect
                            const float dx = p.X - px, dy = p.Y - py;
                            return treefade::distToRect(xna::Vector2(dx * cs + dy * sn + ox, -dx * sn + dy * cs + oy), 0.0f,
                                                        0.0f, w, h);
                        };
                        if (needs(d(c), d(ca), d(cb))) {
                            if (first < 0) first = k;
                            last = k;
                        }
                    }
                }
            }
            auto toEffect = [&](int k) {
                if (k != first) return;
                sb.End();
                sb.Begin(xna::SpriteSortMode::Deferred, xna::BlendMode::Alpha, sceneryEnv.view, tf.effect);
            };
            auto toPlain = [&](int k) {
                if (k != last) return;
                sb.End();
                sb.Begin(xna::SpriteSortMode::Deferred, xna::BlendMode::Alpha, sceneryEnv.view);
            };
            toEffect(0);
            sb.Draw(trunk, val, sprite_.getColour());
            toPlain(0);
            if (drawLeaves) {
                xna::Rectangle value(0, 0, leaves->Width(), leaves->Height());
                xna::Rectangle val2(0, 0, leaves->Width(), leaves->Height());
                val.X = lx0;
                for (int i = nLeaves - 1, k = 1; i >= 0; i--, k++) {
                    xna::SpriteEffects fx = i > (int)g_leafPositions.size() / 2 ? xna::SpriteEffects_FlipHorizontally
                                                                                 : xna::SpriteEffects_None;
                    val2.X = (int)val.X + (int)g_leafPositions[i].X;
                    val2.Y = (int)val.Y + (int)g_leafPositions[i].Y;
                    toEffect(k);
                    sb.Draw(leaves, val2, &value, sprite_.getColour(), num2,
                            xna::Vector2((float)(leaves->Width() / 2), 10.0f), fx, 0.0f);
                    toPlain(k);
                }
            }
        }
    } else {
        sprite_.draw(sb, val, xna::SpriteEffects_None);
    }
    Sprite::scale = num;
}

}  // namespace x360
