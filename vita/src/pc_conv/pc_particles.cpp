// particles.txt writer (port of convert_raw.py particles_table/_system/_frames, card L2j4).
// GAME: which effects the game spawns and the text format (vita/src/render/particles.h).
#include <ctype.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <cmath>
#include <algorithm>
#include "../x360/conv/pyjson.h"
#include "pc_game.h"

namespace pcconv {

namespace {

std::string Fmt(const char* f, ...) __attribute__((format(printf, 1, 2)));
std::string Fmt(const char* f, ...) {
    char b[256];
    va_list ap;
    va_start(ap, f);
    vsnprintf(b, sizeof b, f, ap);
    va_end(ap);
    return b;
}

std::string N(double x) { return NumText(x); }

std::string Join(const std::vector<std::string>& v, const char* sep = " ") {
    std::string s;
    for (size_t i = 0; i < v.size(); i++) { if (i) s += sep; s += v[i]; }
    return s;
}

std::string Nums(const Val& l) {
    std::vector<std::string> v;
    for (size_t i = 0; i < l.size(); i++) v.push_back(N(l[i].num()));
    return Join(v);
}

std::string Curve(const Val& cv) {
    const Val& k = cv.at("m_Curve");
    std::vector<std::string> v;
    v.push_back(Fmt("%d", (int)k.size()));
    for (size_t i = 0; i < k.size(); i++)
        v.push_back(N(k[i].at("time").num()) + " " + N(k[i].at("value").num()) + " " + N(k[i].at("inSlope").num()) +
                    " " + N(k[i].at("outSlope").num()));
    return Join(v);
}

std::string Mmc(const Val& c) {
    int64_t st = c.at("minMaxState").integer();
    if (st == 0) return "c " + N(c.at("scalar").num());
    if (st == 3) return "r " + N(c.at("minScalar").num()) + " " + N(c.at("scalar").num());
    if (st == 1) return "k " + N(c.at("scalar").num()) + " " + Curve(c.at("maxCurve"));
    return "kk " + N(c.at("scalar").num()) + " " + Curve(c.at("minCurve")) + " " + Curve(c.at("maxCurve"));
}

std::string Grad(const Val& g) {
    std::vector<std::string> cs, al, out;
    int nc = (int)g.at("m_NumColorKeys").integer(), na = (int)g.at("m_NumAlphaKeys").integer();
    for (int i = 0; i < nc && i < 8; i++) {
        const Val& k = g.at(Fmt("key%d", i).c_str());
        cs.push_back(N(k[0].num()) + " " + N(k[1].num()) + " " + N(k[2].num()) + " " +
                     N((double)g.at(Fmt("ctime%d", i).c_str()).integer() / 65535.0));
    }
    for (int i = 0; i < na && i < 8; i++) {
        const Val& k = g.at(Fmt("key%d", i).c_str());
        al.push_back(N(k[3].num()) + " " + N((double)g.at(Fmt("atime%d", i).c_str()).integer() / 65535.0));
    }
    out.push_back(Fmt("%d", (int)cs.size()));
    out.insert(out.end(), cs.begin(), cs.end());
    out.push_back(Fmt("%d", (int)al.size()));
    out.insert(out.end(), al.begin(), al.end());
    out.push_back(Fmt("%d", (int)g.at("m_Mode").integer()));
    return Join(out);
}

std::string Mmg(const Val& m) {
    int64_t st = m.at("minMaxState").integer();
    if (st == 0) return "c " + Nums(m.at("maxColor"));
    if (st == 2) return "cc " + Nums(m.at("minColor")) + " " + Nums(m.at("maxColor"));
    if (st == 1) return "g " + Grad(m.at("maxGradient"));
    if (st == 3) return "gg " + Grad(m.at("minGradient")) + " " + Grad(m.at("maxGradient"));
    return "rg " + Grad(m.at("maxGradient"));
}

// Quaternion maths in double on float32-valued inputs, same op order as Python.
void QMul(const double* a, const double* b, double* o) {
    double ax = a[0], ay = a[1], az = a[2], aw = a[3], bx = b[0], by = b[1], bz = b[2], bw = b[3];
    o[0] = aw * bx + ax * bw + ay * bz - az * by;
    o[1] = aw * by - ax * bz + ay * bw + az * bx;
    o[2] = aw * bz + ax * by - ay * bx + az * bw;
    o[3] = aw * bw - ax * bx - ay * by - az * bz;
}
void QRot(const double* q, const double* v, double* o3) {
    double a[4] = {v[0], v[1], v[2], 0.0}, c[4], conj[4] = {-q[0], -q[1], -q[2], q[3]}, p[4];
    QMul(q, a, c);
    QMul(c, conj, p);
    o3[0] = p[0]; o3[1] = p[1]; o3[2] = p[2];
}

typedef std::map<Key, std::vector<const SpriteRec*> > ByTex;

bool Bad(std::string* err, const std::string& m) {
    if (err) *err = m;
    return false;
}

void Frames(Game& g, const Ref& tex, int tx, int ty, const std::vector<const SpriteRec*>& spr,
            const std::map<Key, std::string>& names, std::vector<std::string>* L, bool* ok, std::string* err) {
    TexInfo ti;
    if (!g.ReadTexInfo(tex, &ti, err)) { *ok = false; return; }
    double W = ti.w, H = ti.h, cw = W / tx, ch = H / ty;
    for (int j = 0; j < ty; j++) {
        for (int i = 0; i < tx; i++) {
            double cx0 = i * cw, cy0 = H - (j + 1) * ch;
            if (spr.empty()) {
                L->push_back("frame 0 0 1 1 " + N((double)i / tx) + " " + N((double)j / ty) + " " + N((double)(i + 1) / tx) +
                             " " + N((double)(j + 1) / ty));
                continue;
            }
            const SpriteRec* hit = NULL;
            for (size_t k = 0; k < spr.size() && !hit; k++) {
                double x = spr[k]->rect[0], y = spr[k]->rect[1], w = spr[k]->rect[2], h = spr[k]->rect[3];
                if (cx0 - 0.5 <= x && x + w <= cx0 + cw + 0.5 && cy0 - 0.5 <= y && y + h <= cy0 + ch + 0.5) hit = spr[k];
            }
            if (!hit) { L->push_back("frame 0 0 0 0 0 0 0 0"); continue; }
            double x = hit->rect[0], y = hit->rect[1], w = hit->rect[2], h = hit->rect[3];
            std::map<Key, std::string>::const_iterator nm = names.find(KeyOf(hit->self));
            if (nm == names.end()) { *ok = false; Bad(err, "particles: sprite name missing"); return; }
            L->push_back("frame " + N((x - cx0) / cw) + " " + N((y - cy0) / ch) + " " + N((x + w - cx0) / cw) + " " +
                         N((y + h - cy0) / ch) + " 0 0 1 1 " + nm->second);
        }
    }
}

bool System(Game& g, const std::string& gname, const Val& d, const std::vector<Ref>& mats, int sorting, const double* pos,
            const double* rot, const ByTex& by_tex, const std::map<Key, std::string>& names, std::vector<std::string>* L,
            std::string* err) {
    const Val& m = d.at("InitialModule");
    const Val& sh = d.at("ShapeModule");
    const Val& em = d.at("EmissionModule");
    L->push_back("system " + gname);
    std::vector<std::string> xf;
    for (int i = 0; i < 3; i++) xf.push_back(N(pos[i]));
    for (int i = 0; i < 4; i++) xf.push_back(N(rot[i]));
    L->push_back("xf " + Join(xf));
    L->push_back(Fmt("main %s %d %d %d", N(d.at("lengthInSec").num()).c_str(), (int)d.at("looping").integer(),
                     (int)m.at("maxNumParticles").integer(), (int)d.at("moveWithTransform").integer()));
    L->push_back("lifetime " + Mmc(m.at("startLifetime")));
    L->push_back("speed " + Mmc(m.at("startSpeed")));
    L->push_back("size " + Mmc(m.at("startSize")));
    L->push_back("rotation " + Mmc(m.at("startRotation")));
    L->push_back("gravity " + Mmc(m.at("gravityModifier")));
    L->push_back("color " + Mmg(m.at("startColor")));
    if (sh.at("enabled").integer()) {
        L->push_back(Fmt("shape %d ", (int)sh.at("type").integer()) + N(sh.at("angle").num()) + " " + N(sh.at("length").num()) +
                     " " + N(sh.at("radius").at("value").num()) + " " + N(sh.at("radiusThickness").num()) + " " +
                     N(sh.at("arc").at("value").num()) + " " + Nums(sh.at("m_Position")) + " " + Nums(sh.at("m_Rotation")) +
                     " " + Nums(sh.at("m_Scale")) + " " + Nums(sh.at("boxThickness")) + " " +
                     N(sh.at("randomDirectionAmount").num()) + " " + N(sh.at("sphericalDirectionAmount").num()) + " " +
                     N(sh.at("randomPositionAmount").num()));
    }
    if (em.at("enabled").integer()) {
        L->push_back("emission " + Mmc(em.at("rateOverTime")));
        const Val& bs = em.at("m_Bursts");
        size_t nb = (size_t)em.at("m_BurstCount").integer();
        for (size_t i = 0; i < bs.size() && i < nb; i++) {
            const Val& b = bs[i];
            L->push_back("burst " + N(b.at("time").num()) + Fmt(" %d ", (int)b.at("cycleCount").integer()) +
                         N(b.at("repeatInterval").num()) + " " + N(b.at("probability").num()) + " " + Mmc(b.at("countCurve")));
        }
    }
    const Val& sz = d.at("SizeModule");
    if (sz.at("enabled").integer())
        L->push_back(Fmt("sizelife %d ", (int)sz.at("separateAxes").integer()) + Mmc(sz.at("curve")) + " | " + Mmc(sz.at("y")));
    const Val& ro = d.at("RotationModule");
    if (ro.at("enabled").integer()) L->push_back("rotlife " + Mmc(ro.at("curve")));
    const Val& co = d.at("ColorModule");
    if (co.at("enabled").integer()) L->push_back("colorlife " + Mmg(co.at("gradient")));
    const Val& cl = d.at("ClampVelocityModule");
    if (cl.at("enabled").integer())
        L->push_back(Fmt("limit %d ", (int)cl.at("separateAxis").integer()) + N(cl.at("dampen").num()) + " " + Mmc(cl.at("magnitude")));
    const Val& col = d.at("CollisionModule");
    if (col.at("enabled").integer())
        L->push_back(Fmt("collision %d %d ", (int)col.at("type").integer(), (int)col.at("collisionMode").integer()) +
                     N(col.at("minKillSpeed").num()) + " " + N(col.at("maxKillSpeed").num()) + " " + N(col.at("radiusScale").num()) +
                     " " + Mmc(col.at("m_Dampen")) + " | " + Mmc(col.at("m_Bounce")) + " | " + Mmc(col.at("m_EnergyLossOnCollision")));
    std::vector<double> tint(4, 1.0);
    Ref tex;
    if (!mats.empty() && mats[0].ok()) {
        Game::MatData md;
        if (!g.ReadMaterial(mats[0], &md, err)) return false;
        std::map<std::string, std::vector<double> >::iterator c = md.col.find("_Color");
        if (c != md.col.end()) tint = c->second;
        std::map<std::string, Ref>::iterator t = md.tex.find("_MainTex");
        if (t != md.tex.end()) tex = t->second;
    }
    std::vector<std::string> tv;
    for (size_t i = 0; i < tint.size(); i++) tv.push_back(N(tint[i]));
    L->push_back(Fmt("render %d ", sorting) + Join(tv));
    const Val& uv = d.at("UVModule");
    int tx = 1, ty = 1;
    if (uv.at("enabled").integer()) {
        if (uv.at("mode").integer() != 0) return Bad(err, "particles " + gname + ": only grid texture-sheet animation is supported");
        tx = (int)uv.at("tilesX").integer();
        ty = (int)uv.at("tilesY").integer();
        L->push_back(Fmt("uv %d %d %d %d ", tx, ty, (int)uv.at("animationType").integer(), (int)uv.at("rowIndex").integer()) +
                     N(uv.at("cycles").num()) + " " + Mmc(uv.at("frameOverTime")) + " | " + Mmc(uv.at("startFrame")));
    }
    if (tex.ok()) {
        ByTex::const_iterator it = by_tex.find(KeyOf(tex));
        std::vector<const SpriteRec*> none;
        const std::vector<const SpriteRec*>& spr = it == by_tex.end() ? none : it->second;
        if (spr.empty()) {
            TexInfo ti;
            if (!g.ReadTexInfo(tex, &ti, err)) return false;
            L->push_back("texture textures/" + FileName(ti.name) + ".png");
        }
        bool ok = true;
        Frames(g, tex, tx, ty, spr, names, L, &ok, err);
        if (!ok) return false;
    }
    L->push_back("endsystem");
    return true;
}

}  // namespace

std::string NumText(double x) {
    double v = F32s(x);
    if (v != v) return "nan";
    if (std::isinf(v)) return v > 0 ? "inf" : "-inf";
    if (v != floor(v) || fabs(v) >= 1e15) {
        std::string s = x360conv::PyFloatRepr(v), o;
        for (size_t i = 0; i < s.size(); i++) {  // .replace('.0e', 'e')
            if (s.compare(i, 3, ".0e") == 0) { o += 'e'; i += 2; }
            else o += s[i];
        }
        return o;
    }
    return Fmt("%lld", (long long)v);
}

bool BuildParticles(Game& g, const std::vector<SpriteRec>& sprites, const std::map<Key, std::string>& names,
                    std::string* out, std::string* err) {
    static const char* roles[5][2] = {{"dig_progress", "DigProgressParticles"}, {"dig_dirt", "DugTileParticles"},
                                      {"dig_dust", "dust particles"}, {"destroy_stone", "DestroyStoneParticles"},
                                      {"impact", "dust particles"}};
    std::map<std::string, std::vector<Ref> > gos;
    for (size_t fi = 0; fi < g.files.size(); fi++) {
        unityfs::SerializedFile* sf = g.files[fi];
        for (size_t k = 0; k < sf->objects.size(); k++) {
            if (sf->objects[k].class_id != CID_GAMEOBJECT) continue;
            Ref o(sf, &sf->objects[k]);
            GoData gd;
            if (!g.ReadGameObject(o, &gd, err)) return false;
            Ref tr;
            bool has_ps = false;
            for (size_t c = 0; c < gd.comps.size(); c++) {
                if (!gd.comps[c].ok()) continue;
                if (!tr.ok() && gd.comps[c].o->class_id == CID_TRANSFORM) tr = gd.comps[c];
                if (gd.comps[c].o->class_id == CID_PS) has_ps = true;
            }
            if (!tr.ok() || !has_ps) continue;
            TrData td;
            if (!g.ReadTransform(tr, &td, err)) return false;
            if (td.father.path_id == 0) gos[gd.name].push_back(o);
        }
    }
    ByTex by_tex;
    for (size_t i = 0; i < sprites.size(); i++) by_tex[KeyOf(sprites[i].tex)].push_back(&sprites[i]);
    std::vector<std::string> lines;
    lines.push_back("# Miner Dig Deep particle table (card L2g), written by convert_raw.py from the ParticleSystem prefabs.");
    lines.push_back("version 1");
    std::vector<std::pair<std::string, Ref> > effects;
    struct Local {
        static int Index(Game& g, std::vector<std::pair<std::string, Ref> >& eff, const Ref& go, std::string* err) {
            for (size_t i = 0; i < eff.size(); i++)
                if (eff[i].second.o == go.o && eff[i].second.sf == go.sf) return (int)i;
            GoData gd;
            if (!g.ReadGameObject(go, &gd, err)) return -2;
            eff.push_back(std::make_pair(gd.name, go));
            return (int)eff.size() - 1;
        }
    };
    for (int i = 0; i < 5; i++) {
        std::map<std::string, std::vector<Ref> >::iterator it = gos.find(roles[i][1]);
        size_t n = it == gos.end() ? 0 : it->second.size();
        if (n != 1) return Bad(err, Fmt("particles: %d root prefabs named '%s' (expected 1)", (int)n, roles[i][1]));
        int e = Local::Index(g, effects, it->second[0], err);
        if (e < 0) return false;
        lines.push_back(Fmt("role %s %d", roles[i][0], e));
    }
    std::vector<Ref> tpd = g.Monos("TilePresentationData");
    for (size_t mi = 0; mi < tpd.size(); mi++) {
        std::vector<uint8_t> buf;
        Rd r;
        std::string nm;
        if (!g.OpenMono(tpd[mi], &buf, &r, &nm, err)) return false;
        size_t nkeys = 0;
        const uint8_t* keys = r.span(&nkeys);
        int32_t n = r.i32();
        if (!r.ok || n < 0 || (size_t)n < nkeys) return Bad(err, "TilePresentationData: bad key/presentation counts");
        for (int32_t i = 0; i < n; i++) {
            r.pptr();
            bool dirt = r.b();
            r.align();
            Ref pf = g.ResolveRef(tpd[mi].sf, r.pptr());
            if (!r.ok) return Bad(err, "TilePresentationData: short");
            if ((size_t)i < nkeys) {
                int e = -1;
                if (pf.ok()) { e = Local::Index(g, effects, pf, err); if (e < 0) return false; }
                lines.push_back(Fmt("tile %d %d %d", (int)keys[i], dirt ? 1 : 0, e));
            }
        }
    }
    for (size_t ei = 0; ei < effects.size(); ei++) {  // Index() may append while we write
        std::string ename = effects[ei].first;
        Ref root = effects[ei].second;
        lines.push_back("effect " + ename);
        struct Item { Ref go; double pos[3], rot[4]; bool is_root; };
        std::vector<Item> queue;
        Item first;
        first.go = root;
        first.pos[0] = first.pos[1] = first.pos[2] = 0.0;
        first.rot[0] = first.rot[1] = first.rot[2] = 0.0;
        first.rot[3] = 1.0;
        first.is_root = true;
        queue.push_back(first);
        for (size_t qi = 0; qi < queue.size(); qi++) {
            Item it = queue[qi];
            if (!it.go.ok()) return Bad(err, "particles: missing game object");
            GoData gd;
            if (!g.ReadGameObject(it.go, &gd, err)) return false;
            if (!gd.active) continue;
            Ref trf, ps, rd;
            for (size_t c = 0; c < gd.comps.size(); c++) {
                if (!gd.comps[c].ok()) continue;
                int cid = gd.comps[c].o->class_id;
                if (cid == CID_TRANSFORM && !trf.ok()) trf = gd.comps[c];
                if (cid == CID_PS && !ps.ok()) ps = gd.comps[c];
                if (cid == CID_PSR && !rd.ok()) rd = gd.comps[c];
            }
            if (!trf.ok()) return Bad(err, "particles: game object without transform");
            TrData td;
            if (!g.ReadTransform(trf, &td, err)) return false;
            double pos[3] = {it.pos[0], it.pos[1], it.pos[2]}, rot[4] = {it.rot[0], it.rot[1], it.rot[2], it.rot[3]};
            if (!it.is_root) {
                double p[3], nr[4], tp[3] = {td.pos[0], td.pos[1], td.pos[2]}, tr4[4] = {td.rot[0], td.rot[1], td.rot[2], td.rot[3]};
                QRot(it.rot, tp, p);
                for (int k = 0; k < 3; k++) pos[k] = it.pos[k] + p[k];
                QMul(it.rot, tr4, nr);
                for (int k = 0; k < 4; k++) rot[k] = nr[k];
            }
            if (ps.ok() && rd.ok()) {
                Val pv;
                std::vector<Ref> mats;
                int sorting = 0;
                if (!g.ReadParticleSystem(ps, &pv, err) || !g.ReadParticleRenderer(rd, &mats, &sorting, err)) return false;
                if (!System(g, gd.name, pv, mats, sorting, pos, rot, by_tex, names, &lines, err)) return false;
            }
            for (size_t c = 0; c < td.children.size(); c++) {
                if (!td.children[c].ok()) continue;
                TrData ct;
                if (!g.ReadTransform(td.children[c], &ct, err)) return false;
                Item ch;
                ch.go = ct.go;
                for (int k = 0; k < 3; k++) ch.pos[k] = pos[k];
                for (int k = 0; k < 4; k++) ch.rot[k] = rot[k];
                ch.is_root = false;
                queue.push_back(ch);
            }
        }
        lines.push_back("end");
    }
    std::string s;
    for (size_t i = 0; i < lines.size(); i++) { s += lines[i]; s += '\n'; }
    *out = s;
    return true;
}

}  // namespace pcconv
