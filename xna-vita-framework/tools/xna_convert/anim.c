/* FW: PC content converter (origin: xna-games-collection/convert/anim.c) */
/* XNB avatar animation reader + .xanm writer. See anim.h. */
#include <stdlib.h>
#include <string.h>
#include "xc_io.h"
#include "anim.h"

#define MAX_BODY (64u << 20)
#define MAX_KEYS 2000000u
#define MAX_BONES 256u

const char *anim_strerror(int c) {
    return c == ANIM_ERR_NOT_ANIM ? "primary asset is not an avatar animation" : c == ANIM_ERR_UNSUPPORTED ? "animation layout not supported" : xnb_strerror(c);
}

typedef struct { const uint8_t *p; size_t n, pos; int err; } Buf;
static uint32_t b_u8(Buf *b) { if (b->pos + 1 > b->n) { b->err = 1; return 0; } return b->p[b->pos++]; }
static uint32_t b_u32(Buf *b) {
    if (b->pos + 4 > b->n) { b->err = 1; b->pos = b->n; return 0; }
    const uint8_t *q = b->p + b->pos; b->pos += 4;
    return (uint32_t)q[0] | (uint32_t)q[1] << 8 | (uint32_t)q[2] << 16 | (uint32_t)q[3] << 24;
}
static int64_t b_i64(Buf *b) { uint64_t lo = b_u32(b), hi = b_u32(b); return (int64_t)(lo | hi << 32); }
static uint32_t b_v7(Buf *b) { uint32_t v = 0; for (int sh = 0; sh < 35; sh += 7) { uint32_t c = b_u8(b); v |= (c & 0x7F) << sh; if (!(c & 0x80)) break; } return v; }
static void b_mat(Buf *b, float *m) { for (int i = 0; i < 16; i++) { uint32_t u = b_u32(b); memcpy(&m[i], &u, 4); } }

static int finite_mat(const float *m) { for (int i = 0; i < 16; i++) if (!(m[i] > -1e6f && m[i] < 1e6f)) return 0; return 1; }
static int has(const char *s, const char *t) { return strstr(s, t) != NULL; }

/* KEYED: parse the primary object content. withid: each keyframe element is preceded by its type id. -1 = does not fit. */
static int parse_keyed(const uint8_t *body, size_t n, uint32_t kf_id, int withid, Anim *a) {
    Buf b = { body, n, 0, 0 };
    if (b_v7(&b) == 0) return -1;                      /* string object type id */
    uint32_t sl = b_v7(&b);
    if (b.err || sl > 4096 || b.pos + sl > n) return -1;
    size_t cp = sl < sizeof a->name - 1 ? sl : sizeof a->name - 1;
    memcpy(a->name, body + b.pos, cp); a->name[cp] = 0; b.pos += sl;
    int64_t len = b_i64(&b);
    if (b_v7(&b) == 0) return -1;                      /* List type id */
    uint32_t cnt = b_u32(&b);
    if (b.err || len < 0 || cnt > MAX_KEYS) return -1;
    size_t esz = (withid ? 1 : 0) + 4 + 8 + 64;
    if ((size_t)cnt * esz > n - b.pos) return -1;
    a->keys = (AnimKey *)malloc((cnt ? cnt : 1) * sizeof(AnimKey));
    if (!a->keys) return XNB_ERR_NOMEM;
    uint32_t maxb = 0;
    for (uint32_t i = 0; i < cnt; i++) {
        if (withid && b_v7(&b) != kf_id) goto bad;
        AnimKey *k = &a->keys[i];
        k->bone = b_u32(&b); int64_t t = b_i64(&b); b_mat(&b, k->m);
        if (k->bone >= MAX_BONES || t < 0 || !finite_mat(k->m)) goto bad;
        k->time = (double)t / 1e7;
        if (k->bone + 1 > maxb) maxb = k->bone + 1;
    }
    size_t rest = n - b.pos;
    if (rest > 1) {   /* expression keyframe list: must at least start with a type id and a count; contents are ignored */
        Buf t = b; uint32_t id = b_v7(&t); uint32_t c = b_u32(&t);
        if (t.err || id == 0 || c > MAX_KEYS) goto bad;
        a->expr_bytes = (uint32_t)rest;
    } else if (rest == 1 && body[b.pos] != 0) goto bad;
    a->kind = ANIM_KEYED; a->nkeys = cnt; a->nbones = maxb; a->length = (double)len / 1e7; a->time_kind = 0;
    return XNB_OK;
bad:
    free(a->keys); a->keys = NULL; return -1;
}

static int parse_tracks(const uint8_t *body, size_t n, Anim *a) {
    Buf b = { body, n, 0, 0 };
    uint32_t frames = b_u32(&b), bones = b_u32(&b);
    if (b.err || frames > 100000 || bones == 0 || bones > MAX_BONES) return -1;
    size_t save = b.pos; uint64_t total = 0;      /* pass 1: validate sizes, count keys */
    for (uint32_t i = 0; i < bones; i++) {
        uint32_t c = b_u32(&b);
        if (b.err || c > frames || b.pos + (size_t)c * 64 > n) return -1;
        b.pos += (size_t)c * 64; total += c;
    }
    if (b.pos != n || total > MAX_KEYS || (total == 0 && frames != 0)) return -1;
    b.pos = save;
    a->keys = (AnimKey *)malloc((total ? (size_t)total : 1) * sizeof(AnimKey));
    if (!a->keys) return XNB_ERR_NOMEM;
    uint32_t w = 0;
    for (uint32_t i = 0; i < bones; i++) {
        uint32_t c = b_u32(&b);
        for (uint32_t f = 0; f < c; f++) {
            AnimKey *k = &a->keys[w++]; k->bone = i; k->time = (double)f / ANIM_ASSUMED_FPS; b_mat(&b, k->m);
            if (!finite_mat(k->m)) { free(a->keys); a->keys = NULL; return -1; }
        }
    }
    a->kind = ANIM_TRACKS; a->nkeys = w; a->nbones = bones; a->nframes = frames; a->length = (double)frames / ANIM_ASSUMED_FPS; a->time_kind = 1;   /* frames == 0 and no keys = bind pose placeholder */
    return XNB_OK;
}

/* DNA AnimationClip: string name, u32 fps, i64 duration (ticks), u32 nbones, per bone: u32 np + np*vec3 pos, u32 nr + nr*quat(x,y,z,w),
 * [variant B only: u32 ns + ns*vec3 scale]. Lists hold one entry per frame (or 1 = constant). Exact size fit tells variant A from B. */
static void quat_mat(float *m, const float *q, const float *sc, const float *p) {
    float x = q[0], y = q[1], z = q[2], w = q[3], l = x * x + y * y + z * z + w * w;
    if (l > 1e-12f) { l = 1.0f / (float)__builtin_sqrt((double)l); x *= l; y *= l; z *= l; w *= l; } else { x = y = z = 0; w = 1; }
    float xx = x * x, yy = y * y, zz = z * z, xy = x * y, xz = x * z, yz = y * z, wx = w * x, wy = w * y, wz = w * z;
    float r[9] = { 1 - 2 * (yy + zz), 2 * (xy + wz), 2 * (xz - wy), 2 * (xy - wz), 1 - 2 * (xx + zz), 2 * (yz + wx), 2 * (xz + wy), 2 * (yz - wx), 1 - 2 * (xx + yy) };
    for (int i = 0; i < 3; i++) { for (int j = 0; j < 3; j++) m[i * 4 + j] = r[i * 3 + j] * sc[i]; m[i * 4 + 3] = 0; }
    m[12] = p[0]; m[13] = p[1]; m[14] = p[2]; m[15] = 1.0f;
}
static float b_f(Buf *b) { uint32_t u = b_u32(b); float f; memcpy(&f, &u, 4); return f; }

static int parse_dna(const uint8_t *body, size_t n, Anim *a) {
    for (int scale = 0; scale < 2; scale++) {
        Buf b = { body, n, 0, 0 };
        uint32_t sl = b_v7(&b);
        if (b.err || sl > 4096 || b.pos + sl > n) return -1;
        size_t nmpos = b.pos; b.pos += sl;
        uint32_t fps = b_u32(&b); int64_t dur = b_i64(&b); uint32_t nb = b_u32(&b);
        if (b.err || fps == 0 || fps > 1000 || dur < 0 || nb == 0 || nb > MAX_BONES) return -1;
        size_t start = b.pos; uint64_t total = 0; int okp = 1; uint32_t frames = 0;
        static const size_t sz[3] = { 12, 16, 12 };
        for (uint32_t i = 0; i < nb && okp; i++) {
            uint32_t mx = 1;
            for (int l = 0; l < (scale ? 3 : 2); l++) {
                uint32_t c = b_u32(&b);
                if (b.err || c > 100000 || b.pos + (size_t)c * sz[l] > n) { okp = 0; break; }
                b.pos += (size_t)c * sz[l]; if (c > mx) mx = c;
            }
            total += mx; if (mx > frames) frames = mx;
        }
        if (!okp || b.pos != n || total > MAX_KEYS) continue;
        size_t cp = sl < sizeof a->name - 1 ? sl : sizeof a->name - 1;
        memcpy(a->name, body + nmpos, cp); a->name[cp] = 0;
        a->keys = (AnimKey *)malloc((total ? (size_t)total : 1) * sizeof(AnimKey));
        if (!a->keys) return XNB_ERR_NOMEM;
        b.pos = start; uint32_t w = 0;
        for (uint32_t i = 0; i < nb; i++) {
            uint32_t c[3] = { 0, 1, 1 }; size_t off[3] = { 0, 0, 0 };
            for (int l = 0; l < (scale ? 3 : 2); l++) { c[l] = b_u32(&b); off[l] = b.pos; b.pos += (size_t)c[l] * sz[l]; }
            uint32_t mx = 1; for (int l = 0; l < (scale ? 3 : 2); l++) if (c[l] > mx) mx = c[l];
            for (uint32_t f = 0; f < mx; f++) {
                float v[3][4] = { { 0, 0, 0, 0 }, { 0, 0, 0, 1 }, { 1, 1, 1, 0 } };
                for (int l = 0; l < (scale ? 3 : 2); l++) {
                    if (c[l] == 0) continue;
                    Buf t = { body, n, off[l] + (size_t)(f < c[l] ? f : c[l] - 1) * sz[l], 0 };
                    for (size_t e = 0; e < sz[l] / 4; e++) v[l][e] = b_f(&t);
                }
                AnimKey *k = &a->keys[w++]; k->bone = i; k->time = (double)f / fps;
                quat_mat(k->m, v[1], v[2], v[0]);
                if (!finite_mat(k->m)) { free(a->keys); a->keys = NULL; return -1; }
            }
        }
        a->kind = ANIM_DNA; a->nkeys = w; a->nbones = nb; a->nframes = frames; a->length = (double)dur / 1e7; a->time_kind = 1;
        return XNB_OK;
    }
    return -1;
}

int anim_load(XnbReadFn rd, void *ud, Anim *out) {
    XnbStream s; int rc;
    memset(out, 0, sizeof *out);
    rc = xnb_stream_open(&s, rd, ud);
    if (rc) return rc;
    out->version = s.version;
    const char *r0 = s.nrn ? s.rn[s.primary_id ? s.primary_id - 1 : 0] : s.reader0;
    int keyed = has(r0, "ReflectiveReader") && has(r0, "CustomAvatarAnimationData");
    int tracks = !keyed && (has(r0, "AvatarAnimationReader") || has(r0, "AvatarColladaAnimationReader"));
    int dna = !keyed && !tracks && has(r0, "AnimationClip");
    int empty = !keyed && !tracks && !dna && has(r0, "AnimationDataReader");
    if (!keyed && !tracks && !dna && !empty) {
        /* FW: ANIM-GAME-TYPE: only an avatar animation in an unknown layout is an error. Any other "...Animation..." type is the game's
         * own data (DLC Quest: List<DLCDataTypes.AnimationData>, sprite frame names): its own type reader loads the kept XNB. */
        rc = has(r0, "nimation") && has(r0, "Avatar") ? ANIM_ERR_UNSUPPORTED : ANIM_ERR_NOT_ANIM;
        xnb_stream_close(&s); return rc;
    }
    size_t cap = 1 << 16, n = 0; uint8_t *body = (uint8_t *)malloc(cap);
    if (!body) { xnb_stream_close(&s); return XNB_ERR_NOMEM; }
    for (;;) {
        if (n == cap) { if (cap >= MAX_BODY) { rc = XNB_ERR_FORMAT; goto done; } cap *= 2; uint8_t *nb = (uint8_t *)realloc(body, cap); if (!nb) { rc = XNB_ERR_NOMEM; goto done; } body = nb; }
        size_t got = xnb_stream_read(&s, body + n, cap - n);
        if (got == 0) break;
        n += got;
    }
    rc = xnb_stream_status(&s); if (rc == XNB_ERR_IO) rc = XNB_OK;   /* the read-to-EOF loop ends with a short read */
    if (rc) goto done;
    if (keyed) {
        uint32_t kf_id = 0;
        for (uint32_t i = 0; i < s.nrn; i++) if (has(s.rn[i], "ReflectiveReader") && has(s.rn[i], "KeyFrame") && !has(s.rn[i], "Expression")) { kf_id = i + 1; break; }
        rc = kf_id ? parse_keyed(body, n, kf_id, 1, out) : -1;
        if (rc == -1) { memset(out, 0, sizeof *out); out->version = s.version; rc = parse_keyed(body, n, kf_id, 0, out); }
    } else if (dna) rc = parse_dna(body, n, out);
    else if (empty) {   /* Quasar/Barrage AnimationDataReader: reader writes/reads nothing, body must be empty (clip data lives in code) */
        if (n == 0) { out->kind = ANIM_EMPTY; out->nbones = 0; out->nkeys = 0; out->time_kind = 0; rc = XNB_OK; } else rc = -1;
    } else rc = parse_tracks(body, n, out);
    if (rc == -1) rc = XNB_ERR_FORMAT;
done:
    free(body); xnb_stream_close(&s);
    if (rc) anim_free(out);
    return rc;
}

static size_t file_rd(void *ud, void *dst, size_t n) { return fread(dst, 1, n, (FILE *)ud); }
int anim_load_file(const char *path, Anim *out) {
    FILE *f = xc_fopen_in(path); if (!f) return XNB_ERR_IO;
    int rc = anim_load(file_rd, f, out); fclose(f); return rc;
}
void anim_free(Anim *a) { free(a->keys); a->keys = NULL; a->nkeys = 0; }

static void p32(uint8_t *d, uint32_t v) { d[0] = (uint8_t)v; d[1] = (uint8_t)(v >> 8); d[2] = (uint8_t)(v >> 16); d[3] = (uint8_t)(v >> 24); }
static void pf(uint8_t *d, float v) { uint32_t u; memcpy(&u, &v, 4); p32(d, u); }

/* Builds the whole file in one buffer and writes it with a single fwrite (the on-device import stalled in ~120k 4-byte fwrites). */
int anim_write_xanm(const Anim *a, FILE *fp) {
    uint32_t nl = (uint32_t)strlen(a->name), pad = (4 - (nl & 3)) & 3;
    size_t total = 24 + (size_t)nl + pad + (size_t)a->nkeys * 72;
    uint8_t *buf = (uint8_t *)malloc(total), *d; int rc;
    if (!buf) return 1;
    memcpy(buf, "XAN1", 4); p32(buf + 4, a->nbones); p32(buf + 8, a->nkeys); p32(buf + 12, (uint32_t)a->time_kind);
    pf(buf + 16, (float)a->length); p32(buf + 20, nl);
    d = buf + 24; memcpy(d, a->name, nl); d += nl; memset(d, 0, pad); d += pad;
    for (uint32_t i = 0; i < a->nkeys; i++) {
        const AnimKey *k = &a->keys[i];
        p32(d, k->bone); pf(d + 4, (float)k->time);
        for (int j = 0; j < 16; j++) pf(d + 8 + j * 4, k->m[j]);
        d += 72;
    }
    rc = fwrite(buf, 1, total, fp) == total ? 0 : 1;
    free(buf);
    return (rc || ferror(fp)) ? 1 : 0;
}
int anim_write_xanm_file(const Anim *a, const char *path) {
    FILE *f = xc_fopen_out(path); if (!f) return 1;
    int rc = anim_write_xanm(a, f); if (fclose(f)) rc = 1; return rc;
}
