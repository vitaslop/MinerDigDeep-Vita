/* FW: PC content converter (origin: xna-games-collection/convert/xsb.c) */
/* XACT sound bank parser (Xbox 360 / PC, big-endian 'KBDS' on disk). Format facts only from public XACT3 docs; written from scratch. */
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "xc_io.h"
#include "xsb.h"

typedef struct { const uint8_t *b, *p, *end; int bad; } Rd;
static void seek(Rd *r, uint32_t off) { if (off > (uint32_t)(r->end - r->b)) { r->bad = 1; r->p = r->end; } else r->p = r->b + off; }
static uint32_t rn(Rd *r, int n) {
    uint32_t v = 0;
    if (r->bad || r->end - r->p < n) { r->bad = 1; return 0; }
    for (int i = 0; i < n; i++) v = (v << 8) | *r->p++;
    return v;
}
static uint32_t r8(Rd *r) { return rn(r, 1); }
static uint32_t r16(Rd *r) { return rn(r, 2); }
static uint32_t r32(Rd *r) { return rn(r, 4); }
static float rf(Rd *r) { uint32_t u = r32(r); float f; memcpy(&f, &u, 4); return isfinite(f) ? f : 0.0f; }
static void skip(Rd *r, int n) { if (r->bad || r->end - r->p < n) { r->bad = 1; return; } r->p += n; }
/* volume byte -> 1/100 dB (XACT's own curve: 0xB4 = 0 dB, 0xFF = +6.01 dB) */
static int volbyte(Rd *r) {
    uint32_t b = r8(r);
    if (!b) return XSB_CDB_SILENT;
    int v = (int)lround(3969.0 * log10(b / 28240.0) + 8715.0);
    return v < XSB_CDB_SILENT ? XSB_CDB_SILENT : v;
}

static int parse_events(Rd *r, XsbTrack *t, int ver, int *unk) {
    int n = (int)r8(r);
    if (r->bad) return XSB_ERR_FORMAT;
    t->events = calloc(n ? n : 1, sizeof(XsbEvent));
    if (!t->events) return XSB_ERR_NOMEM;
    t->nevents = n;
    for (int i = 0; i < n; i++) {
        XsbEvent *e = &t->events[i];
        uint32_t info = r32(r);
        e->random_offset = (uint16_t)r16(r);
        e->type = (uint8_t)(info & 0x1f);
        e->timestamp = (info >> 5) & 0xffff;
        e->sel = -1;
        if (r8(r) != 0xff) return XSB_ERR_FORMAT;       /* separator */
        switch (e->type) {
        case XSB_EVT_STOP: e->flags = (uint8_t)r8(r); break;
        case XSB_EVT_PLAYWAVE: case XSB_EVT_PLAYWAVE_FXVAR:
            e->flags = (uint8_t)r8(r);
            e->nwaves = 1; e->waves = calloc(1, sizeof(XsbWave)); if (!e->waves) return XSB_ERR_NOMEM;
            e->waves[0].wave = (uint16_t)r16(r); e->waves[0].bank = (uint8_t)r8(r); e->waves[0].wmin = 0; e->waves[0].wmax = 255;
            e->loop_count = (uint8_t)r8(r); e->position = (uint16_t)r16(r); e->angle = (uint16_t)r16(r);
            break;
        case XSB_EVT_PLAYWAVE_TRACKVAR: case XSB_EVT_PLAYWAVE_TRACKFXVAR:
            e->flags = (uint8_t)r8(r); e->loop_count = (uint8_t)r8(r); e->position = (uint16_t)r16(r); e->angle = (uint16_t)r16(r);
            break;
        default: break;
        }
        if (e->type == XSB_EVT_PLAYWAVE_FXVAR || e->type == XSB_EVT_PLAYWAVE_TRACKFXVAR) {
            e->has_fx = 1;
            e->pitch_min = (int16_t)r16(r); e->pitch_max = (int16_t)r16(r);
            e->vol_min_cdb = volbyte(r); e->vol_max_cdb = volbyte(r);
            if (ver > 43) {
                e->freq_min = rf(r); e->freq_max = rf(r); e->q_min = rf(r); e->q_max = rf(r); e->var_flags = (uint16_t)r16(r);
            } else {
                uint32_t o = r8(r);
                e->var_flags = (uint16_t)(((o & 1) ? 0x01 : 0) | ((o & 4) ? 0x04 : 0) | ((o & 0x10) ? 0x10 : 0) | ((o & 0x40) ? 0x40 : 0));
            }
        }
        if (e->type == XSB_EVT_PLAYWAVE_TRACKVAR || e->type == XSB_EVT_PLAYWAVE_TRACKFXVAR) {
            uint32_t vi = r32(r);
            int cnt = (int)(vi & 0xffff);
            e->sel = (int)((vi >> 16) & 7);
            e->has_variation = (vi >> 16) & 0x40 ? 1 : 0;
            if (((vi >> 19) & 7) != XSB_VT_WAVE) return XSB_ERR_UNSUPPORTED;
            skip(r, 4);
            e->nwaves = cnt;
            e->waves = calloc(cnt ? cnt : 1, sizeof(XsbWave)); if (!e->waves) return XSB_ERR_NOMEM;
            for (int j = 0; j < cnt && !r->bad; j++) {
                e->waves[j].wave = (uint16_t)r16(r); e->waves[j].bank = (uint8_t)r8(r);
                e->waves[j].wmin = (uint8_t)r8(r); e->waves[j].wmax = (uint8_t)r8(r);
            }
        }
        switch (e->type) {
        case XSB_EVT_PITCH: case XSB_EVT_VOLUME: case XSB_EVT_PITCH_REP: case XSB_EVT_VOLUME_REP:
            e->flags = (uint8_t)r8(r);
            if (e->flags & 1) { e->v[0] = rf(r); e->v[1] = rf(r); e->v[2] = rf(r); e->duration = (uint16_t)r16(r); }
            else {
                e->eq_flags = (uint8_t)r8(r); e->v[0] = rf(r); e->v[1] = rf(r); skip(r, 5);
                if (e->type == XSB_EVT_PITCH_REP || e->type == XSB_EVT_VOLUME_REP) { e->repeats = (uint16_t)r16(r); e->frequency = (uint16_t)r16(r); }
            }
            break;
        case XSB_EVT_MARKER: e->marker = r32(r); break;
        case XSB_EVT_MARKER_REP: e->marker = r32(r); e->repeats = (uint16_t)r16(r); e->frequency = (uint16_t)r16(r); break;
        case XSB_EVT_STOP: case XSB_EVT_PLAYWAVE: case XSB_EVT_PLAYWAVE_FXVAR: case XSB_EVT_PLAYWAVE_TRACKVAR: case XSB_EVT_PLAYWAVE_TRACKFXVAR: break;
        default: (*unk)++; return XSB_ERR_UNSUPPORTED;
        }
        if (r->bad) return XSB_ERR_FORMAT;
    }
    return XSB_OK;
}

/* RPC preset codes (offsets into the .xgs RPC table); the first XSB_MAX_RPC are kept, the rest skipped */
static int codes(Rd *r, uint32_t *keep) { int n = (int)r8(r); for (int i = 0; i < n; i++) { uint32_t c = r32(r); if (i < XSB_MAX_RPC) keep[i] = c; } return n; }

static int find_off(const uint32_t *offs, int n, uint32_t o) { for (int i = 0; i < n; i++) if (offs[i] == o) return i; return -1; }

static int parse(Xsb *x, const uint8_t *d, size_t len) {
    Rd r = { d, d, d + len, 0 };
    int rc = XSB_OK;
    if (len < 0x4a || memcmp(d, "KBDS", 4) != 0) return XSB_ERR_FORMAT;
    skip(&r, 4);
    x->content_version = (int)r16(&r);
    x->tool_version = (int)r16(&r);
    if (x->content_version < 43 || x->content_version > 46 || x->tool_version != 43) return XSB_ERR_UNSUPPORTED;
    skip(&r, 2 + 8);                                   /* crc, last modified */
    x->platform = (int)r8(&r);
    int nsimple = (int)r16(&r), ncomplex = (int)r16(&r); skip(&r, 4);   /* unknown u16, total cues (not reliable) */
    x->nbanks = (int)r8(&r);
    x->nsounds = (int)r16(&r);
    skip(&r, 4);                                       /* name table size / unknown */
    uint32_t o_simple = r32(&r), o_complex = r32(&r), o_names = r32(&r); skip(&r, 4);
    uint32_t o_var = r32(&r); skip(&r, 4);             /* transition tables offset not used */
    uint32_t o_wb = r32(&r), o_hash = r32(&r), o_nameidx = r32(&r), o_sound = r32(&r);
    (void)o_hash;
    if (r.bad || len < (size_t)(r.p - d) + 64) return XSB_ERR_FORMAT;
    memcpy(x->name, r.p, 64); x->name[64] = 0;
    x->ncues = nsimple + ncomplex;

    x->wavebank = calloc(x->nbanks ? x->nbanks : 1, 65);
    x->cues = calloc(x->ncues ? x->ncues : 1, sizeof(XsbCue));
    x->sounds = calloc(x->nsounds ? x->nsounds : 1, sizeof(XsbSound));
    if (!x->wavebank || !x->cues || !x->sounds) return XSB_ERR_NOMEM;
    for (int i = 0; i < x->nbanks; i++) {
        if ((uint64_t)o_wb + 64u * (i + 1) > len) return XSB_ERR_FORMAT;
        memcpy(x->wavebank[i], d + o_wb + 64 * i, 64); x->wavebank[i][64] = 0;
    }

    /* sounds: contiguous entries starting at o_sound, each carrying its own length */
    uint32_t *soffs = calloc(x->nsounds ? x->nsounds : 1, 4);
    if (!soffs) return XSB_ERR_NOMEM;
    uint32_t pos = o_sound;
    for (int i = 0; i < x->nsounds && rc == XSB_OK; i++) {
        XsbSound *s = &x->sounds[i];
        seek(&r, pos);
        s->offset = pos; soffs[i] = pos;
        s->flags = (uint8_t)r8(&r); s->category = (uint16_t)r16(&r); s->volume_cdb = volbyte(&r);
        s->pitch = (int16_t)r16(&r); s->priority = (uint8_t)r8(&r);
        uint32_t esize = r16(&r);
        if (r.bad || esize < 9) { rc = XSB_ERR_FORMAT; break; }
        pos += esize;
        if (s->flags & XSB_SOUND_COMPLEX) s->ntracks = (int)r8(&r); else s->ntracks = 1;
        s->tracks = calloc(s->ntracks ? s->ntracks : 1, sizeof(XsbTrack));
        if (!s->tracks) { rc = XSB_ERR_NOMEM; break; }
        if (!(s->flags & XSB_SOUND_COMPLEX)) {
            XsbTrack *t = &s->tracks[0];
            t->events = calloc(1, sizeof(XsbEvent)); if (!t->events) { rc = XSB_ERR_NOMEM; break; }
            XsbEvent *e = &t->events[0];
            t->nevents = 1; e->type = XSB_EVT_PLAYWAVE; e->sel = -1; e->nwaves = 1;
            e->waves = calloc(1, sizeof(XsbWave)); if (!e->waves) { rc = XSB_ERR_NOMEM; break; }
            e->waves[0].wave = (uint16_t)r16(&r); e->waves[0].bank = (uint8_t)r8(&r); e->waves[0].wmax = 255;
        }
        if (s->flags & 0x0e) {
            skip(&r, 2);                                /* RPC data length */
            if (s->flags & 0x02) s->nrpc = codes(&r, s->rpc_code);
            if (s->flags & 0x04) for (int j = 0; j < s->ntracks; j++) s->tracks[j].nrpc = codes(&r, s->tracks[j].rpc_code);
        }
        if (s->flags & 0x10) { skip(&r, 2); s->ndsp = (int)r8(&r); skip(&r, s->ndsp * 4); }
        if (s->flags & XSB_SOUND_COMPLEX) {
            for (int j = 0; j < s->ntracks; j++) {
                XsbTrack *t = &s->tracks[j];
                t->volume_cdb = volbyte(&r); t->code = r32(&r);
                if (x->content_version > 43) { t->filter = (uint16_t)r16(&r); t->freq = (uint16_t)r16(&r); }
            }
            if (r.bad) { rc = XSB_ERR_FORMAT; break; }
            for (int j = 0; j < s->ntracks && rc == XSB_OK; j++) {
                seek(&r, s->tracks[j].code);
                rc = parse_events(&r, &s->tracks[j], x->content_version, &x->unknown_events);
            }
        }
        if (rc == XSB_OK && r.bad) rc = XSB_ERR_FORMAT;
    }
    if (rc != XSB_OK) { free(soffs); return rc; }

    /* cues: simple ones first, then complex ones (the order the name table follows) */
    int cur = 0, nvarcue = 0;
    if (nsimple) seek(&r, o_simple);
    for (int i = 0; i < nsimple; i++, cur++) {
        XsbCue *c = &x->cues[cur];
        c->flags = (uint8_t)r8(&r); c->code = r32(&r); c->instance_limit = 0xff;
    }
    if (ncomplex) seek(&r, o_complex);
    for (int i = 0; i < ncomplex; i++, cur++) {
        XsbCue *c = &x->cues[cur];
        c->is_complex = 1;
        c->flags = (uint8_t)r8(&r); c->code = r32(&r); c->transition_offset = r32(&r);
        if (c->transition_offset == 0xffffffffu) c->transition_offset = 0;
        c->instance_limit = (uint8_t)r8(&r); c->fade_in_ms = (uint16_t)r16(&r); c->fade_out_ms = (uint16_t)r16(&r);
        c->max_instance_behavior = (uint8_t)(r8(&r) >> 3);
        if (!(c->flags & XSB_CUE_SINGLE_SOUND)) nvarcue++;
    }
    if (r.bad) { free(soffs); return XSB_ERR_FORMAT; }

    /* variation tables (sequential, one per complex cue that is not a single sound) */
    x->vars = calloc(nvarcue ? nvarcue : 1, sizeof(XsbVar));
    if (!x->vars) { free(soffs); return XSB_ERR_NOMEM; }
    x->nvars = nvarcue;
    if (nvarcue) seek(&r, o_var);
    for (int i = 0; i < nvarcue && rc == XSB_OK; i++) {
        XsbVar *v = &x->vars[i];
        v->offset = (uint32_t)(r.p - d);
        v->raw = r32(&r);
        v->nentries = (int)(v->raw & 0xffff);
        v->sel = (int)((v->raw >> 16) & 7);
        v->kind = (int)((v->raw >> 19) & 7);
        skip(&r, 2); v->variable = (int16_t)r16(&r);
        v->entries = calloc(v->nentries ? v->nentries : 1, sizeof(XsbVarEntry));
        if (!v->entries) { rc = XSB_ERR_NOMEM; break; }
        for (int j = 0; j < v->nentries && !r.bad; j++) {
            XsbVarEntry *e = &v->entries[j];
            e->sound = -1; e->wmax = 255;
            switch (v->kind) {
            case XSB_VT_WAVE: e->wave = (uint16_t)r16(&r); e->bank = (uint8_t)r8(&r); e->wmin = (uint8_t)r8(&r); e->wmax = (uint8_t)r8(&r); break;
            case XSB_VT_SOUND: e->sound_offset = r32(&r); e->wmin = (uint8_t)r8(&r); e->wmax = (uint8_t)r8(&r); break;
            case XSB_VT_INTERACTIVE: e->sound_offset = r32(&r); e->var_min = rf(&r); e->var_max = rf(&r); e->linger = r32(&r); break;
            case XSB_VT_COMPACT_WAVE: e->wave = (uint16_t)r16(&r); e->bank = (uint8_t)r8(&r); break;
            default: rc = XSB_ERR_UNSUPPORTED; break;
            }
            if (rc != XSB_OK) break;
            if (v->kind == XSB_VT_SOUND || v->kind == XSB_VT_INTERACTIVE) {
                e->sound = find_off(soffs, x->nsounds, e->sound_offset);
                if (e->sound < 0) { rc = XSB_ERR_RANGE; break; }
            }
        }
        if (rc == XSB_OK && r.bad) rc = XSB_ERR_FORMAT;
    }
    if (rc != XSB_OK) { free(soffs); return rc; }

    /* link cues to sounds / variation tables */
    for (int i = 0; i < x->ncues; i++) {
        XsbCue *c = &x->cues[i];
        c->sound = -1; c->var = -1;
        if (c->flags & XSB_CUE_SINGLE_SOUND) {
            c->sound = find_off(soffs, x->nsounds, c->code);
            if (c->sound < 0) { free(soffs); return XSB_ERR_RANGE; }
        } else {
            for (int j = 0; j < x->nvars; j++) if (x->vars[j].offset == c->code) { c->var = j; break; }
            if (c->var < 0) { free(soffs); return XSB_ERR_RANGE; }
        }
    }
    free(soffs);

    /* names: i-th 6-byte record (u32 name offset, u16 unknown) */
    if (o_names != 0xffffffffu && o_nameidx != 0xffffffffu) {
        for (int i = 0; i < x->ncues; i++) {
            seek(&r, o_nameidx + 6u * i);
            uint32_t no = r32(&r);
            if (r.bad || no >= len) return XSB_ERR_FORMAT;
            size_t l = strnlen((const char *)d + no, len - no);
            if (no + l >= len) return XSB_ERR_FORMAT;
            x->cues[i].name = malloc(l + 1); if (!x->cues[i].name) return XSB_ERR_NOMEM;
            memcpy(x->cues[i].name, d + no, l); x->cues[i].name[l] = 0;
        }
    }
    return XSB_OK;
}

int xsb_open_mem(Xsb *x, const uint8_t *data, size_t len) {
    memset(x, 0, sizeof *x);
    int rc = parse(x, data, len);
    if (rc != XSB_OK) xsb_close(x);
    return rc;
}

int xsb_open(Xsb *x, const char *path) {
    memset(x, 0, sizeof *x);
    FILE *f = xc_fopen_in(path);
    if (!f) return XSB_ERR_IO;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    if (n <= 0 || n > (64L << 20)) { fclose(f); return XSB_ERR_FORMAT; }
    uint8_t *buf = malloc((size_t)n);
    if (!buf) { fclose(f); return XSB_ERR_NOMEM; }
    size_t got = fread(buf, 1, (size_t)n, f); fclose(f);
    int rc = got == (size_t)n ? xsb_open_mem(x, buf, (size_t)n) : XSB_ERR_IO;
    free(buf);
    return rc;
}

void xsb_close(Xsb *x) {
    if (x->sounds) for (int i = 0; i < x->nsounds; i++) {
        XsbSound *s = &x->sounds[i];
        if (s->tracks) for (int j = 0; j < s->ntracks; j++) {
            XsbTrack *t = &s->tracks[j];
            if (t->events) for (int k = 0; k < t->nevents; k++) free(t->events[k].waves);
            free(t->events);
        }
        free(s->tracks);
    }
    if (x->vars) for (int i = 0; i < x->nvars; i++) free(x->vars[i].entries);
    if (x->cues) for (int i = 0; i < x->ncues; i++) free(x->cues[i].name);
    free(x->sounds); free(x->vars); free(x->cues); free(x->wavebank);
    memset(x, 0, sizeof *x);
}

int xsb_cue_count(const Xsb *x) { return x->ncues; }
int xsb_sound_count(const Xsb *x) { return x->nsounds; }
int xsb_bank_count(const Xsb *x) { return x->nbanks; }
int xsb_cue(const Xsb *x, int i, XsbCue *out) { if (i < 0 || i >= x->ncues) return XSB_ERR_RANGE; *out = x->cues[i]; return XSB_OK; }
const XsbSound *xsb_sound(const Xsb *x, int i) { return (i < 0 || i >= x->nsounds) ? NULL : &x->sounds[i]; }

static int add_wave(XsbWave w, XsbWave *out, int max, int n) { if (n < max) out[n] = w; return n + 1; }
static int sound_waves(const Xsb *x, int i, XsbWave *out, int max, int n) {
    const XsbSound *s = xsb_sound(x, i);
    if (!s) return n;
    for (int t = 0; t < s->ntracks; t++)
        for (int e = 0; e < s->tracks[t].nevents; e++) {
            const XsbEvent *ev = &s->tracks[t].events[e];
            for (int w = 0; w < ev->nwaves; w++) n = add_wave(ev->waves[w], out, max, n);
        }
    return n;
}
int xsb_cue_waves(const Xsb *x, int i, XsbWave *out, int max) {
    if (i < 0 || i >= x->ncues) return XSB_ERR_RANGE;
    const XsbCue *c = &x->cues[i];
    if (c->sound >= 0) return sound_waves(x, c->sound, out, max, 0);
    int n = 0;
    if (c->var < 0 || c->var >= x->nvars) return 0;
    const XsbVar *v = &x->vars[c->var];
    for (int j = 0; j < v->nentries; j++) {
        const XsbVarEntry *e = &v->entries[j];
        if (v->kind == XSB_VT_WAVE || v->kind == XSB_VT_COMPACT_WAVE) {
            XsbWave w = { e->wave, e->bank, e->wmin, e->wmax };
            n = add_wave(w, out, max, n);
        } else n = sound_waves(x, e->sound, out, max, n);
    }
    return n;
}
int xsb_find_cue(const Xsb *x, const char *name) {
    for (int i = 0; i < x->ncues; i++) if (x->cues[i].name && !strcmp(x->cues[i].name, name)) return i;
    return -1;
}

const char *xsb_strerror(int c) {
    switch (c) {
    case XSB_OK: return "ok"; case XSB_ERR_IO: return "i/o error"; case XSB_ERR_FORMAT: return "bad format";
    case XSB_ERR_UNSUPPORTED: return "unsupported"; case XSB_ERR_NOMEM: return "out of memory"; case XSB_ERR_RANGE: return "index out of range";
    }
    return "?";
}

/* JSON manifest. Schema (volumes in 1/100 dB, pitch in cents, times in ms; wave refs [bank, wave, wmin, wmax], bank indexes "banks"):
   {"name","cv","banks":[names],"cues":[{"n","f","snd"|"var","il","fi","fo","mib","tr"?}],
    "sounds":[{"fl","cat","vol","pit","pri","rpc","dsp","tracks":[{"vol","flt","fq","ev":[{"t","ts","ro",...}]}]}],
    "vars":[{"kind","sel","var","e":[{"w":[bank,wave,wmin,wmax]} | {"s":soundIdx,"wmin","wmax"|"vmin","vmax","ling"}]}]} */
static void jstr(FILE *f, const char *s) {
    fputc('"', f);
    for (; s && *s; s++) { unsigned char c = (unsigned char)*s; if (c == '"' || c == '\\') { fputc('\\', f); fputc(c, f); } else if (c < 0x20) fprintf(f, "\\u%04x", c); else fputc(c, f); }
    fputc('"', f);
}
static void jf(FILE *f, float v) { fprintf(f, "%.7g", (double)v); }

int xsb_dump_json(const Xsb *x, FILE *f) {
    fprintf(f, "{\"name\":"); jstr(f, x->name);
    fprintf(f, ",\"cv\":%d,\"banks\":[", x->content_version);
    for (int i = 0; i < x->nbanks; i++) { if (i) fputc(',', f); jstr(f, x->wavebank[i]); }
    fprintf(f, "],\"cues\":[");
    for (int i = 0; i < x->ncues; i++) {
        const XsbCue *c = &x->cues[i];
        if (i) fputc(',', f);
        fprintf(f, "{\"n\":"); jstr(f, c->name ? c->name : "");
        fprintf(f, ",\"f\":%d,%s:%d,\"il\":%d,\"fi\":%d,\"fo\":%d,\"mib\":%d", c->flags, c->sound >= 0 ? "\"snd\"" : "\"var\"", c->sound >= 0 ? c->sound : c->var,
                c->instance_limit, c->fade_in_ms, c->fade_out_ms, c->max_instance_behavior);
        if (c->transition_offset) fprintf(f, ",\"tr\":%u", c->transition_offset);
        fputc('}', f);
    }
    fprintf(f, "],\"sounds\":[");
    for (int i = 0; i < x->nsounds; i++) {
        const XsbSound *s = &x->sounds[i];
        if (i) fputc(',', f);
        fprintf(f, "{\"fl\":%d,\"cat\":%d,\"vol\":%d,\"pit\":%d,\"pri\":%d,\"rpc\":%d,\"dsp\":%d,\"tracks\":[", s->flags, s->category, s->volume_cdb, s->pitch, s->priority, s->nrpc, s->ndsp);
        for (int j = 0; j < s->ntracks; j++) {
            const XsbTrack *t = &s->tracks[j];
            if (j) fputc(',', f);
            fprintf(f, "{\"vol\":%d,\"flt\":%d,\"fq\":%d,\"ev\":[", t->volume_cdb, t->filter, t->freq);
            for (int k = 0; k < t->nevents; k++) {
                const XsbEvent *e = &t->events[k];
                if (k) fputc(',', f);
                fprintf(f, "{\"t\":%d,\"ts\":%u,\"ro\":%d", e->type, e->timestamp, e->random_offset);
                if (e->nwaves || e->type == XSB_EVT_PLAYWAVE_TRACKVAR || e->type == XSB_EVT_PLAYWAVE_TRACKFXVAR) {
                    fprintf(f, ",\"loop\":%d,\"sel\":%d,\"w\":[", e->loop_count, e->sel);
                    for (int m = 0; m < e->nwaves; m++) { if (m) fputc(',', f); fprintf(f, "[%d,%d,%d,%d]", e->waves[m].bank, e->waves[m].wave, e->waves[m].wmin, e->waves[m].wmax); }
                    fputc(']', f);
                    if (e->has_fx) {
                        fprintf(f, ",\"pit\":[%d,%d],\"vol\":[%d,%d],\"fq\":[", e->pitch_min, e->pitch_max, e->vol_min_cdb, e->vol_max_cdb);
                        jf(f, e->freq_min); fputc(',', f); jf(f, e->freq_max); fprintf(f, "],\"q\":["); jf(f, e->q_min); fputc(',', f); jf(f, e->q_max);
                        fprintf(f, "],\"vf\":%d", e->var_flags);
                    }
                } else if (e->type == XSB_EVT_MARKER || e->type == XSB_EVT_MARKER_REP) {
                    fprintf(f, ",\"mk\":%u,\"rep\":%d,\"fr\":%d", e->marker, e->repeats, e->frequency);
                } else if (e->type == XSB_EVT_STOP) {
                    fprintf(f, ",\"sf\":%d", e->flags);
                } else {
                    fprintf(f, ",\"set\":%d,\"eq\":%d,\"v\":[", e->flags, e->eq_flags);
                    jf(f, e->v[0]); fputc(',', f); jf(f, e->v[1]); fputc(',', f); jf(f, e->v[2]);
                    fprintf(f, "],\"dur\":%d,\"rep\":%d,\"fr\":%d", e->duration, e->repeats, e->frequency);
                }
                fputc('}', f);
            }
            fprintf(f, "]}");
        }
        fprintf(f, "]}");
    }
    fprintf(f, "],\"vars\":[");
    for (int i = 0; i < x->nvars; i++) {
        const XsbVar *v = &x->vars[i];
        if (i) fputc(',', f);
        fprintf(f, "{\"kind\":%d,\"sel\":%d,\"var\":%d,\"e\":[", v->kind, v->sel, v->variable);
        for (int j = 0; j < v->nentries; j++) {
            const XsbVarEntry *e = &v->entries[j];
            if (j) fputc(',', f);
            if (v->kind == XSB_VT_WAVE || v->kind == XSB_VT_COMPACT_WAVE) fprintf(f, "{\"w\":[%d,%d,%d,%d]}", e->bank, e->wave, e->wmin, e->wmax);
            else if (v->kind == XSB_VT_SOUND) fprintf(f, "{\"s\":%d,\"wmin\":%d,\"wmax\":%d}", e->sound, e->wmin, e->wmax);
            else { fprintf(f, "{\"s\":%d,\"vmin\":", e->sound); jf(f, e->var_min); fprintf(f, ",\"vmax\":"); jf(f, e->var_max); fprintf(f, ",\"ling\":%u}", e->linger); }
        }
        fprintf(f, "]}");
    }
    fprintf(f, "]}\n");
    return ferror(f) ? XSB_ERR_IO : XSB_OK;
}
