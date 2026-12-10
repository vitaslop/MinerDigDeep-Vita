// Particle effects (card L2g): table parser + simulation + quad batching; see particles.h. No GL (host-testable).
// Unity behaviour that is approximated (not bit-exact; Shuriken is random anyway) is listed in objectives/L2g_report.md.
#include "particles.h"
#include "pack.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <sstream>

namespace mdd_render {

// ---- curves / gradients ----

// FW: Unity AnimationCurve.Evaluate (Hermite, clamped ends, infinite tangent = stepped).
float PCurve::eval(float t) const {
    int n = (int)k.size() / 4;
    if (n <= 0) return 0;
    const float* a = &k[0];
    if (n == 1 || t <= a[0]) return a[1];
    if (t >= a[(n - 1) * 4]) return a[(n - 1) * 4 + 1];
    int i = 0;
    while (i + 1 < n - 1 && t >= a[(i + 1) * 4]) i++;
    const float* p = a + i * 4;
    const float* q = p + 4;
    float dt = q[0] - p[0];
    if (dt <= 0) return q[1];
    if (isinf(p[3]) || isinf(q[2])) return p[1];
    float s = (t - p[0]) / dt, s2 = s * s, s3 = s2 * s;
    float m0 = p[3] * dt, m1 = q[2] * dt;
    return (2 * s3 - 3 * s2 + 1) * p[1] + (s3 - 2 * s2 + s) * m0 + (-2 * s3 + 3 * s2) * q[1] + (s3 - s2) * m1;
}

float PMinMax::eval(float t, float rnd) const {
    switch (mode) {
    case CONST: return a;
    case RANDOM: return a + (b - a) * rnd;
    case CURVE: return b * c1.eval(t);
    default: { float lo = c0.eval(t), hi = c1.eval(t); return b * (lo + (hi - lo) * rnd); }
    }
}

void PGradient::eval(float t, float* o) const {
    int nc = (int)c.size() / 4, na = (int)a.size() / 2;
    // colour keys
    if (nc <= 0) { o[0] = o[1] = o[2] = 1; }
    else if (t <= c[3] || nc == 1) { o[0] = c[0]; o[1] = c[1]; o[2] = c[2]; }
    else if (t >= c[(nc - 1) * 4 + 3]) { const float* k = &c[(nc - 1) * 4]; o[0] = k[0]; o[1] = k[1]; o[2] = k[2]; }
    else {
        int i = 0;
        while (i + 1 < nc - 1 && t >= c[(i + 1) * 4 + 3]) i++;
        const float* p = &c[i * 4]; const float* q = p + 4;
        if (mode == 1) { o[0] = q[0]; o[1] = q[1]; o[2] = q[2]; }  // fixed: the key at or after t
        else {
            float f = q[3] > p[3] ? (t - p[3]) / (q[3] - p[3]) : 1;
            for (int j = 0; j < 3; j++) o[j] = p[j] + (q[j] - p[j]) * f;
        }
    }
    // alpha keys
    if (na <= 0) o[3] = 1;
    else if (t <= a[1] || na == 1) o[3] = a[0];
    else if (t >= a[(na - 1) * 2 + 1]) o[3] = a[(na - 1) * 2];
    else {
        int i = 0;
        while (i + 1 < na - 1 && t >= a[(i + 1) * 2 + 1]) i++;
        const float* p = &a[i * 2]; const float* q = p + 2;
        if (mode == 1) o[3] = q[0];
        else { float f = q[1] > p[1] ? (t - p[1]) / (q[1] - p[1]) : 1; o[3] = p[0] + (q[0] - p[0]) * f; }
    }
}

void PMinMaxGrad::eval(float t, float rnd, float* o) const {
    float x[4], y[4];
    switch (mode) {
    case COLOR: memcpy(o, c1, sizeof c1); return;
    case COLORS: for (int i = 0; i < 4; i++) o[i] = c0[i] + (c1[i] - c0[i]) * rnd; return;
    case GRAD: g0.eval(t, o); return;
    case GRADS: g0.eval(t, x); g1.eval(t, y); for (int i = 0; i < 4; i++) o[i] = x[i] + (y[i] - x[i]) * rnd; return;
    default: g0.eval(rnd, o); return;  // random colour from the gradient
    }
}

// ---- parser ----

namespace {

struct Toks {
    std::vector<std::string> v;
    size_t i = 0;
    bool bad = false;
    bool more() const { return i < v.size(); }
    const std::string& word() { static const std::string e; if (i >= v.size()) { bad = true; return e; } return v[i++]; }
    float num() {
        const std::string& w = word();
        if (bad) return 0;
        if (w == "inf") return INFINITY;
        if (w == "-inf") return -INFINITY;
        char* end = nullptr;
        float f = strtof(w.c_str(), &end);
        if (!end || *end) bad = true;
        return f;
    }
    int inum() { return (int)lrintf(num()); }
    void bar() { if (i < v.size() && v[i] == "|") i++; }
};

void curve(Toks& t, PCurve& c) {
    int n = t.inum();
    if (n < 0 || n > 64) { t.bad = true; return; }
    c.k.resize(n * 4);
    for (int j = 0; j < n * 4; j++) c.k[j] = t.num();
}

void mmc(Toks& t, PMinMax& m) {
    std::string w = t.word();
    if (w == "c") { m.mode = PMinMax::CONST; m.a = m.b = t.num(); }
    else if (w == "r") { m.mode = PMinMax::RANDOM; m.a = t.num(); m.b = t.num(); }
    else if (w == "k") { m.mode = PMinMax::CURVE; m.b = t.num(); curve(t, m.c1); }
    else if (w == "kk") { m.mode = PMinMax::CURVES; m.b = t.num(); curve(t, m.c0); curve(t, m.c1); }
    else t.bad = true;
    t.bar();
}

void grad(Toks& t, PGradient& g) {
    int nc = t.inum();
    if (nc < 0 || nc > 8) { t.bad = true; return; }
    g.c.resize(nc * 4);
    for (int j = 0; j < nc * 4; j++) g.c[j] = t.num();
    int na = t.inum();
    if (na < 0 || na > 8) { t.bad = true; return; }
    g.a.resize(na * 2);
    for (int j = 0; j < na * 2; j++) g.a[j] = t.num();
    g.mode = t.inum();
}

void mmg(Toks& t, PMinMaxGrad& m) {
    std::string w = t.word();
    if (w == "c") { m.mode = PMinMaxGrad::COLOR; for (int i = 0; i < 4; i++) m.c1[i] = m.c0[i] = t.num(); }
    else if (w == "cc") { m.mode = PMinMaxGrad::COLORS; for (int i = 0; i < 4; i++) m.c0[i] = t.num(); for (int i = 0; i < 4; i++) m.c1[i] = t.num(); }
    else if (w == "g") { m.mode = PMinMaxGrad::GRAD; grad(t, m.g0); }
    else if (w == "gg") { m.mode = PMinMaxGrad::GRADS; grad(t, m.g0); grad(t, m.g1); }
    else if (w == "rg") { m.mode = PMinMaxGrad::RANDOM_COLOR; grad(t, m.g0); }
    else t.bad = true;
}

// Rest of the line after the keyword (names may contain spaces).
std::string rest(const std::string& line, size_t kwLen) {
    size_t p = line.find_first_not_of(" \t", kwLen);
    if (p == std::string::npos) return std::string();
    size_t e = line.find_last_not_of(" \t\r");
    return line.substr(p, e + 1 - p);
}

} // namespace

const ParticleTable::Tile* ParticleTable::tile(int type) const {
    if (type >= 128) type = 128;
    for (size_t i = 0; i < tiles.size(); i++) if (tiles[i].type == type) return &tiles[i];
    return nullptr;
}

bool particles_parse(const std::string& text, ParticleTable* out, std::string* err) {
    *out = ParticleTable();
    std::istringstream in(text);
    std::string line;
    int ln = 0;
    bool version = false;
    PEffectDef* ef = nullptr;
    PSystemDef* sy = nullptr;
    auto fail = [&](const char* why) {
        if (err) { std::ostringstream o; o << "particles.txt:" << ln << ": " << why; *err = o.str(); }
        return false;
    };
    while (std::getline(in, line)) {
        ln++;
        if (!line.empty() && line[line.size() - 1] == '\r') line.erase(line.size() - 1);
        size_t p0 = line.find_first_not_of(" \t");
        if (p0 == std::string::npos || line[p0] == '#') continue;
        Toks t;
        { std::istringstream ls(line); std::string w; while (ls >> w) t.v.push_back(w); }
        std::string kw = t.word();
        if (kw == "version") { if (t.inum() != 1) return fail("unsupported version"); version = true; continue; }
        if (!version) return fail("missing version line");
        if (kw == "role") {
            std::string n = t.word(); int e = t.inum();
            static const char* names[ROLE_COUNT] = {"dig_progress", "dig_dirt", "dig_dust", "destroy_stone", "impact"};
            for (int r = 0; r < ROLE_COUNT; r++) if (n == names[r]) out->role[r] = e;
        } else if (kw == "tile") {
            ParticleTable::Tile tl; tl.type = t.inum(); tl.isDirt = t.inum(); tl.effect = t.inum();
            out->tiles.push_back(tl);
        } else if (kw == "effect") {
            if (ef) return fail("effect inside effect");
            out->effects.push_back(PEffectDef());
            ef = &out->effects.back();
            ef->name = rest(line, line.find("effect") + 6);
        } else if (kw == "end") {
            if (!ef || sy) return fail("stray end");
            ef = nullptr;
        } else if (kw == "system") {
            if (!ef || sy) return fail("system outside effect");
            ef->systems.push_back(PSystemDef());
            sy = &ef->systems.back();
            sy->name = rest(line, line.find("system") + 6);
        } else if (kw == "endsystem") {
            if (!sy) return fail("stray endsystem");
            sy = nullptr;
        } else {
            if (!sy) return fail("field outside system");
            PSystemDef& d = *sy;
            if (kw == "xf") { for (int i = 0; i < 3; i++) d.pos[i] = t.num(); for (int i = 0; i < 4; i++) d.rot[i] = t.num(); }
            else if (kw == "main") { d.duration = t.num(); d.looping = t.inum(); d.maxParticles = t.inum(); d.simSpace = t.inum(); }
            else if (kw == "lifetime") mmc(t, d.lifetime);
            else if (kw == "speed") mmc(t, d.speed);
            else if (kw == "size") mmc(t, d.size);
            else if (kw == "rotation") mmc(t, d.rotation);
            else if (kw == "gravity") mmc(t, d.gravity);
            else if (kw == "color") mmg(t, d.color);
            else if (kw == "shape") {
                d.hasShape = true; d.shapeType = t.inum(); d.angle = t.num(); d.length = t.num(); d.radius = t.num();
                d.radiusThickness = t.num(); d.arc = t.num();
                for (int i = 0; i < 3; i++) d.shPos[i] = t.num();
                for (int i = 0; i < 3; i++) d.shRot[i] = t.num();
                for (int i = 0; i < 3; i++) d.shScale[i] = t.num();
                for (int i = 0; i < 3; i++) d.boxThick[i] = t.num();
                d.randDir = t.num(); d.spherDir = t.num(); d.randPos = t.num();
            } else if (kw == "emission") { d.hasEmission = true; mmc(t, d.rate); }
            else if (kw == "burst") {
                if (d.bursts.size() >= 4) return fail("more than 4 bursts");
                PSystemDef::Burst b; b.time = t.num(); b.cycles = t.inum(); b.interval = t.num(); b.probability = t.num();
                mmc(t, b.count);
                d.bursts.push_back(b);
            } else if (kw == "sizelife") { d.hasSizeLife = true; d.sizeSep = t.inum(); mmc(t, d.sizeX); mmc(t, d.sizeY); }
            else if (kw == "rotlife") { d.hasRotLife = true; mmc(t, d.rotLife); }
            else if (kw == "colorlife") { d.hasColorLife = true; mmg(t, d.colorLife); }
            else if (kw == "limit") { d.hasLimit = true; d.limitSep = t.inum(); d.limitDampen = t.num(); mmc(t, d.limit); }
            else if (kw == "collision") {
                d.hasCollision = true; d.colType = t.inum(); d.colMode = t.inum(); d.minKill = t.num(); d.maxKill = t.num();
                d.radiusScale = t.num(); mmc(t, d.dampen); mmc(t, d.bounce); mmc(t, d.lifeLoss);
            } else if (kw == "render") { d.sortOrder = t.inum(); for (int i = 0; i < 4; i++) d.tint[i] = t.num(); }
            else if (kw == "uv") {
                d.hasUV = true; d.tilesX = t.inum(); d.tilesY = t.inum(); d.animType = t.inum(); d.rowIndex = t.inum();
                d.cycles = t.num(); mmc(t, d.frameOverTime); mmc(t, d.startFrame);
                if (d.tilesX < 1 || d.tilesY < 1 || d.tilesX * d.tilesY > 64) return fail("bad uv grid");
            } else if (kw == "texture") d.texture = rest(line, line.find("texture") + 7);
            else if (kw == "frame") {
                PFrame f;
                for (int i = 0; i < 4; i++) f.q[i] = t.num();
                for (int i = 0; i < 4; i++) f.uv[i] = t.num();
                if (t.more()) {  // sprite name = the rest of the line after the 8 numbers
                    size_t pos = 0;
                    for (int w = 0; w < 9; w++) {
                        pos = line.find_first_not_of(" \t", pos);
                        pos = line.find_first_of(" \t", pos);
                    }
                    f.sprite = rest(line, pos);
                }
                d.frames.push_back(f);
            } else return fail("unknown field");
        }
        if (t.bad) return fail("bad number or missing value");
    }
    if (ef || sy) return fail("unterminated effect");
    if (!version) return fail("empty table");
    for (int r = 0; r < ROLE_COUNT; r++)
        if (out->role[r] >= (int)out->effects.size()) return fail("role effect out of range");
    for (size_t i = 0; i < out->tiles.size(); i++)
        if (out->tiles[i].effect >= (int)out->effects.size()) return fail("tile effect out of range");
    return true;
}

int particles_resolve(ParticleTable* t, const Pack& pack) {
    int missing = 0;
    t->slots.clear();
    auto slot = [&](const std::string& file, bool atlas) {
        for (size_t i = 0; i < t->slots.size(); i++)
            if (t->slots[i].file == file && t->slots[i].atlas == atlas) return (int)i;
        t->slots.push_back(ParticleTable::Slot{file, atlas});
        return (int)t->slots.size() - 1;
    };
    for (size_t e = 0; e < t->effects.size(); e++)
        for (size_t s = 0; s < t->effects[e].systems.size(); s++) {
            PSystemDef& d = t->effects[e].systems[s];
            for (size_t f = 0; f < d.frames.size(); f++) {
                PFrame& fr = d.frames[f];
                fr.slot = -1;
                if (fr.q[0] == fr.q[2] || fr.q[1] == fr.q[3]) continue;  // empty grid cell
                if (!fr.sprite.empty()) {
                    int id = pack.find(fr.sprite.c_str());
                    if (id < 0) { missing++; continue; }
                    const SpriteInfo& sp = pack.sprites[id];
                    const AtlasInfo& at = pack.atlases[sp.atlas];
                    fr.slot = slot(at.file, true);
                    fr.tuv[0] = (sp.x + fr.uv[0] * sp.w) / at.w; fr.tuv[1] = (sp.y + fr.uv[1] * sp.h) / at.h;
                    fr.tuv[2] = (sp.x + fr.uv[2] * sp.w) / at.w; fr.tuv[3] = (sp.y + fr.uv[3] * sp.h) / at.h;
                } else if (!d.texture.empty()) {
                    fr.slot = slot(d.texture, false);
                    memcpy(fr.tuv, fr.uv, sizeof fr.uv);
                }
            }
        }
    return missing;
}

// ---- simulation ----

namespace {

const float kGravity = 9.81f;      // Physics.gravity (DynamicsManager m_Gravity y = -9.81)
const float kDeg = 0.017453292f;

void qrot(const float* q, const float* v, float* o) {  // o = q * v (unit quaternion x y z w)
    float x = q[0], y = q[1], z = q[2], w = q[3];
    float tx = 2 * (y * v[2] - z * v[1]), ty = 2 * (z * v[0] - x * v[2]), tz = 2 * (x * v[1] - y * v[0]);
    o[0] = v[0] + w * tx + (y * tz - z * ty);
    o[1] = v[1] + w * ty + (z * tx - x * tz);
    o[2] = v[2] + w * tz + (x * ty - y * tx);
}

// Unity Quaternion.Euler order: Z, then X, then Y.
void euler(const float* deg, const float* v, float* o) {
    float x = v[0], y = v[1], z = v[2];
    if (deg[2] != 0) { float c = cosf(deg[2] * kDeg), s = sinf(deg[2] * kDeg); float nx = x * c - y * s; y = x * s + y * c; x = nx; }
    if (deg[0] != 0) { float c = cosf(deg[0] * kDeg), s = sinf(deg[0] * kDeg); float ny = y * c - z * s; z = y * s + z * c; y = ny; }
    if (deg[1] != 0) { float c = cosf(deg[1] * kDeg), s = sinf(deg[1] * kDeg); float nx = x * c + z * s; z = -x * s + z * c; x = nx; }
    o[0] = x; o[1] = y; o[2] = z;
}

void normalize(float* v) {
    float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (l > 1e-12f) { v[0] /= l; v[1] /= l; v[2] /= l; }
}

float frac(float x) { return x - floorf(x); }

} // namespace

void ParticleSim::reset(uint32_t seed) {
    rng.s = seed ? seed : 0x2545F491u;
    parts.clear(); emit.clear();
    parts.reserve(MAX_PARTICLES); emit.reserve(MAX_EMITTERS);
}

bool ParticleSim::spawn(int effect, float x, float y) {
    if (!table || effect < 0 || effect >= (int)table->effects.size()) return false;
    const PEffectDef& e = table->effects[effect];
    if (emit.size() + e.systems.size() > MAX_EMITTERS) return false;
    for (size_t s = 0; s < e.systems.size(); s++) {
        const PSystemDef& d = e.systems[s];
        Emitter m;
        m.effect = (uint16_t)effect; m.system = (uint16_t)s;
        m.x = x + d.pos[0]; m.y = y + d.pos[1]; m.z = d.pos[2];  // root rotation is identity (Instantiate)
        m.t = 0; m.acc = 0;
        memset(m.burstFired, 0, sizeof m.burstFired);
        emit.push_back(m);
    }
    return true;
}

bool ParticleSim::spawn_role(int role, float x, float y) {
    if (!table || role < 0 || role >= ROLE_COUNT) return false;
    return spawn(table->role[role], x, y);
}

void ParticleSim::dig_cell(int cx, int cy, int tileType) {
    if (!table) return;
    const ParticleTable::Tile* t = table->tile(tileType);
    if (!t) return;  // C# would throw (no TilePresentation): no effect
    float x = cx + 0.5f, y = cy + 0.5f;
    if (t->effect >= 0) spawn(t->effect, x, y);
    if (t->isDirt) { spawn_role(ROLE_DIG_DIRT, x, y); spawn_role(ROLE_DIG_DUST, x, y); }
}

void ParticleSim::destroy_stone(int cx, int cy) {
    spawn_role(ROLE_DESTROY_STONE, cx + 0.5f, cy + 0.5f);
    spawn_role(ROLE_DIG_DUST, cx + 0.5f, cy + 0.5f);
}

void ParticleSim::emit_one(const Emitter& e, const PSystemDef& d, float nt) {
    if (parts.size() >= MAX_PARTICLES) return;
    int alive = 0;  // per-system maxParticles (count live particles of this emitter's system)
    for (size_t i = 0; i < parts.size(); i++)
        if (parts[i].effect == e.effect && parts[i].system == e.system) alive++;
    if (alive >= d.maxParticles) return;
    Particle p;
    memset(&p, 0, sizeof p);
    // fixed draw order of the random numbers (determinism)
    p.life = p.startLife = d.lifetime.eval(nt, rng.unit());
    float speed = d.speed.eval(nt, rng.unit());
    p.size = d.size.eval(nt, rng.unit());
    p.rot = d.rotation.eval(nt, rng.unit());
    d.color.eval(nt, rng.unit(), p.col);
    p.rndSize = rng.unit(); p.rndRot = rng.unit(); p.rndCol = rng.unit(); p.rndLimit = rng.unit();
    p.startFrame = d.hasUV ? d.startFrame.eval(nt, rng.unit()) : 0;
    float pos[3] = {0, 0, 0}, dir[3] = {0, 0, 1};
    if (d.hasShape) {
        float u = rng.unit(), w = rng.unit(), h = rng.unit();
        switch (d.shapeType) {
        case 4: case 7: case 8: case 9: {  // cone base / cone volume
            float th = d.radiusThickness < 0 ? 0 : d.radiusThickness > 1 ? 1 : d.radiusThickness;
            float in = 1 - th;  // inner radius fraction; uniform over the annulus area
            float f = sqrtf(in * in + (1 - in * in) * u);
            float r = d.radius * f, phi = d.arc * kDeg * w;
            float a = d.angle * kDeg * f;
            pos[0] = r * cosf(phi); pos[1] = r * sinf(phi);
            dir[0] = sinf(a) * cosf(phi); dir[1] = sinf(a) * sinf(phi); dir[2] = cosf(a);
            if (d.shapeType == 8 || d.shapeType == 9) {  // volume: along the direction up to `length`
                float l = d.length * h;
                for (int i = 0; i < 3; i++) pos[i] += dir[i] * l;
            }
            break;
        }
        case 5: case 15: case 16:  // box (+Z)
            pos[0] = u - 0.5f; pos[1] = w - 0.5f; pos[2] = h - 0.5f;
            break;
        default: break;  // point
        }
        if (d.randPos > 0) {
            float r[3] = {rng.unit() * 2 - 1, rng.unit() * 2 - 1, rng.unit() * 2 - 1};
            for (int i = 0; i < 3; i++) pos[i] += r[i] * d.randPos;
        }
        if (d.spherDir > 0) {
            float s[3] = {pos[0], pos[1], pos[2]};
            normalize(s);
            for (int i = 0; i < 3; i++) dir[i] += (s[i] - dir[i]) * d.spherDir;
            normalize(dir);
        }
        if (d.randDir > 0) {
            float z = rng.unit() * 2 - 1, ph = rng.unit() * 6.2831853f, rr = sqrtf(1 - z * z);
            float r[3] = {rr * cosf(ph), rr * sinf(ph), z};
            for (int i = 0; i < 3; i++) dir[i] += (r[i] - dir[i]) * d.randDir;
            normalize(dir);
        }
        // shape transform: scale, rotate (Euler), translate
        for (int i = 0; i < 3; i++) { pos[i] *= d.shScale[i]; dir[i] *= d.shScale[i]; }
        euler(d.shRot, pos, pos); euler(d.shRot, dir, dir);
        normalize(dir);
        for (int i = 0; i < 3; i++) pos[i] += d.shPos[i];
    }
    float wp[3], wd[3];
    qrot(d.rot, pos, wp); qrot(d.rot, dir, wd);
    p.p[0] = e.x + wp[0]; p.p[1] = e.y + wp[1]; p.p[2] = e.z + wp[2];
    for (int i = 0; i < 3; i++) p.v[i] = wd[i] * speed;
    p.effect = e.effect; p.system = e.system;
    parts.push_back(p);
}

void ParticleSim::update(float dt, SolidFn solid, void* user) {
    if (!table || dt <= 0) return;
    if (dt > 0.1f) dt = 0.1f;
    // 1. emission
    size_t keep = 0;
    for (size_t k = 0; k < emit.size(); k++) {
        Emitter e = emit[k];
        const PSystemDef& d = table->effects[e.effect].systems[e.system];
        float dur = d.duration > 0 ? d.duration : 1e-6f;
        float t0 = e.t, t1 = e.t + dt;
        float nt = t0 / dur; if (nt > 1) nt = 1;
        if (d.hasEmission) {
            for (size_t b = 0; b < d.bursts.size(); b++) {
                const PSystemDef::Burst& B = d.bursts[b];
                int cycles = B.cycles < 1 ? 1 : B.cycles;
                while (e.burstFired[b] < cycles) {
                    float bt = B.time + e.burstFired[b] * B.interval;
                    if (bt >= t1 || bt >= dur) break;
                    e.burstFired[b]++;
                    if (B.probability < 1 && rng.unit() >= B.probability) continue;
                    float cr = (B.count.mode == PMinMax::RANDOM || B.count.mode == PMinMax::CURVES) ? rng.unit() : 0.5f;
                    int n = (int)lrintf(B.count.eval(bt / dur, cr));
                    for (int i = 0; i < n; i++) emit_one(e, d, bt / dur);
                }
            }
            if (t0 < dur) {
                float span = (t1 < dur ? t1 : dur) - t0;
                float rr = (d.rate.mode == PMinMax::RANDOM || d.rate.mode == PMinMax::CURVES) ? rng.unit() : 0.5f;
                e.acc += d.rate.eval(nt, rr) * span;
                while (e.acc >= 1 - 1e-4f) { e.acc -= 1; emit_one(e, d, nt); }  // 12 x (10/60) must give 2
            }
        }
        e.t = t1;
        if (d.looping && e.t >= dur) { e.t -= dur; memset(e.burstFired, 0, sizeof e.burstFired); }
        if (d.looping || e.t < dur) emit[keep++] = e;
    }
    emit.resize(keep);
    // 2. particles (stable order: compaction, no swap-remove)
    keep = 0;
    for (size_t k = 0; k < parts.size(); k++) {
        Particle p = parts[k];
        const PSystemDef& d = table->effects[p.effect].systems[p.system];
        p.age += dt;
        if (p.age >= p.life) continue;
        float lt = p.age / p.life;
        float g = d.gravity.eval(lt, p.rndLimit);
        p.v[1] -= kGravity * g * dt;
        if (d.hasLimit) {
            float L = d.limit.eval(lt, p.rndLimit);
            float sp = sqrtf(p.v[0] * p.v[0] + p.v[1] * p.v[1] + p.v[2] * p.v[2]);
            if (sp > L && sp > 0) {
                // excess speed removed per frame by `dampen`, scaled to the 60 fps frame of the original
                float k60 = 1 - powf(1 - d.limitDampen, dt * 60);
                float ns = sp - (sp - L) * k60;
                for (int i = 0; i < 3; i++) p.v[i] *= ns / sp;
            }
        }
        if (d.hasRotLife) p.rot += d.rotLife.eval(lt, p.rndRot) * dt;
        float nx = p.p[0] + p.v[0] * dt, ny = p.p[1] + p.v[1] * dt;
        if (d.hasCollision && d.colType == 1 && solid &&
            !solid((int)floorf(p.p[0]), (int)floorf(p.p[1]), user)) {  // particles born inside a wall pass through
            float sz = p.size;
            if (d.hasSizeLife) sz *= d.sizeX.eval(lt, p.rndSize);
            float r = sz * 0.5f * d.radiusScale;
            bool hit = false;
            float damp = d.dampen.eval(lt, p.rndLimit), bnc = d.bounce.eval(lt, p.rndLimit);
            if (p.v[0] != 0) {
                float edge = nx + (p.v[0] > 0 ? r : -r);
                if (solid((int)floorf(edge), (int)floorf(p.p[1]), user)) {
                    p.v[0] = -p.v[0] * bnc; p.v[1] *= 1 - damp; p.v[2] *= 1 - damp;
                    nx = p.p[0]; hit = true;
                }
            }
            if (p.v[1] != 0) {
                float edge = ny + (p.v[1] > 0 ? r : -r);
                if (solid((int)floorf(nx), (int)floorf(edge), user)) {
                    p.v[1] = -p.v[1] * bnc; p.v[0] *= 1 - damp; p.v[2] *= 1 - damp;
                    ny = p.p[1]; hit = true;
                }
            }
            if (hit) {
                p.age += d.lifeLoss.eval(lt, p.rndLimit) * p.startLife;
                float sp = sqrtf(p.v[0] * p.v[0] + p.v[1] * p.v[1] + p.v[2] * p.v[2]);
                if (p.age >= p.life || sp < d.minKill || sp > d.maxKill) continue;
            }
        }
        p.p[0] = nx; p.p[1] = ny; p.p[2] += p.v[2] * dt;
        parts[keep++] = p;
    }
    parts.resize(keep);
}

int ParticleSim::quads(int minOrder, int maxOrder, std::vector<ParticleQuad>* out) const {
    out->clear();
    if (!table) return 0;
    for (size_t k = 0; k < parts.size(); k++) {
        const Particle& p = parts[k];
        const PSystemDef& d = table->effects[p.effect].systems[p.system];
        if (d.sortOrder < minOrder || d.sortOrder > maxOrder) continue;
        float lt = p.age / p.life;
        ParticleQuad q;
        q.x = p.p[0]; q.y = p.p[1];
        q.sx = q.sy = p.size;
        if (d.hasSizeLife) {
            q.sx *= d.sizeX.eval(lt, p.rndSize);
            q.sy *= d.sizeSep ? d.sizeY.eval(lt, p.rndSize) : d.sizeX.eval(lt, p.rndSize);
        }
        q.rotRad = p.rot;
        float cl[4] = {1, 1, 1, 1};
        if (d.hasColorLife) d.colorLife.eval(lt, p.rndCol, cl);
        for (int i = 0; i < 4; i++) {
            float v = p.col[i] * cl[i] * d.tint[i];
            q.rgba[i] = v < 0 ? 0 : v > 1 ? 1 : v;  // HDR tint (ox coin 1.115) clamps
        }
        q.effect = p.effect; q.system = p.system;
        q.frame = 0;
        if (d.hasUV) {
            int n = d.animType == 1 ? d.tilesX : d.tilesX * d.tilesY;
            float fo = d.frameOverTime.eval(lt, p.rndSize);
            int f = (int)floorf(frac(fo * d.cycles + p.startFrame) * n);
            if (f >= n) f = n - 1;
            if (f < 0) f = 0;
            q.frame = d.animType == 1 ? d.rowIndex * d.tilesX + f : f;
        }
        if (q.frame >= (int)d.frames.size()) q.frame = d.frames.empty() ? -1 : 0;
        if (q.frame < 0) continue;
        out->push_back(q);
    }
    return (int)out->size();
}

uint32_t ParticleSim::hash() const {
    uint32_t h = 2166136261u;
    auto mix = [&](const void* data, size_t n) {
        const uint8_t* b = (const uint8_t*)data;
        for (size_t i = 0; i < n; i++) { h ^= b[i]; h *= 16777619u; }
    };
    for (size_t k = 0; k < parts.size(); k++) {
        const Particle& p = parts[k];
        mix(p.p, sizeof p.p); mix(p.v, sizeof p.v); mix(&p.age, sizeof p.age); mix(&p.life, sizeof p.life);
        mix(&p.rot, sizeof p.rot); mix(&p.effect, sizeof p.effect); mix(&p.system, sizeof p.system);
    }
    uint32_t n = (uint32_t)parts.size();
    mix(&n, sizeof n);
    return h;
}

static uint32_t pcol(const float* c) {
    auto b = [](float v) { return (uint32_t)(v <= 0 ? 0 : v >= 1 ? 255 : v * 255.0f + 0.5f); };
    return b(c[0]) | (b(c[1]) << 8) | (b(c[2]) << 16) | (b(c[3]) << 24);
}

int particles_build(const ParticleSim& sim, int minOrder, int maxOrder, std::vector<std::vector<PVert>>* perSlot) {
    const ParticleTable* t = sim.table;
    if (!t) return 0;
    perSlot->resize(t->slots.size());
    for (size_t i = 0; i < perSlot->size(); i++) (*perSlot)[i].clear();
    std::vector<ParticleQuad> qs;
    sim.quads(minOrder, maxOrder, &qs);
    int n = 0;
    for (size_t k = 0; k < qs.size(); k++) {
        const ParticleQuad& q = qs[k];
        const PFrame& f = t->effects[q.effect].systems[q.system].frames[q.frame];
        if (f.slot < 0 || f.slot >= (int)perSlot->size()) continue;
        // quad [-size/2, size/2], frame sub-rect, rotated clockwise by the particle rotation (Unity billboards)
        float lx0 = (f.q[0] - 0.5f) * q.sx, lx1 = (f.q[2] - 0.5f) * q.sx;
        float ly0 = (f.q[1] - 0.5f) * q.sy, ly1 = (f.q[3] - 0.5f) * q.sy;
        float c = 1, s = 0;
        if (q.rotRad != 0) { c = cosf(-q.rotRad); s = sinf(-q.rotRad); }
        float lx[4] = {lx0, lx1, lx1, lx0}, ly[4] = {ly0, ly0, ly1, ly1};
        float u[4] = {f.tuv[0], f.tuv[2], f.tuv[2], f.tuv[0]}, v[4] = {f.tuv[3], f.tuv[3], f.tuv[1], f.tuv[1]};
        uint32_t col = pcol(q.rgba);
        std::vector<PVert>& l = (*perSlot)[f.slot];
        for (int i = 0; i < 4; i++) {
            PVert pv = {q.x + lx[i] * c - ly[i] * s, q.y + lx[i] * s + ly[i] * c, u[i], v[i], col};
            l.push_back(pv);
        }
        n++;
    }
    return n;
}

bool TutorialLight::mask(float* x, float* y, float* diameter, float* diameterY) const {
    if (!active) return false;
    float s = 0;
    if (shrinking) {  // Mathf.SmoothStep(0, 1, t / 2)
        float k = t / 2; k = k < 0 ? 0 : k > 1 ? 1 : k;
        s = k * k * (3 - 2 * k);
    }
    float sc = 1 - s; sc = sc < 0 ? 0 : sc > 1 ? 1 : sc;
    *x = 7.5f; *y = 724.0f + s * 3.0f;
    *diameter = 18.0f * sc; *diameterY = 16.0f * sc;
    return true;
}

} // namespace mdd_render
