/* FW: PC content converter driver (origin: xna-games-collection/loader/convert_job.c, ported from Vita IO to POSIX).
 * xna_convert [--strict] <game files dir> <output dir>: mirrors the tree, writing what the transpiled engine loads:
 * XNB texture -> .xtex, SoundEffect -> .wav, SpriteFont -> .xfnt, Model -> .xmdl, avatar clip -> .xanm,
 * sprite sheet -> .xtex + .xsht, .wma -> .wav, XACT .xwb -> <name>.xwb.waves/ beside the raw .xsb.
 * Other XNB files (custom types, effects, ...) and other files are copied unchanged; assemblies are left out.
 * Songs are listed in <output dir>/songs.txt so the caller can encode them to .ogg.
 * <output dir>/CONVERT_REPORT.txt lists every input without usable output and why. Exit 1 = a conversion failed;
 * --strict also exits 1 for skipped or empty outputs and dropped audio data, which otherwise count as success. */
#include <dirent.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <zlib.h>
#include "anim.h"
#include "convert_lib.h"
#include "model.h"
#include "report.h"
#include "xsb.h"
#include "sfont.h"
#include "sfx.h"
#include "ssheet.h"
#include "wma.h"
#include "xact_export.h"
#include "xnb.h"

#define PATH_CAP 1024

static size_t file_rd(void *ud, void *dst, size_t n) { return fread(dst, 1, n, (FILE *)ud); }

typedef struct { int textures, sounds, fonts, models, anims, sheets, songs, kept, copied, failed; } Stats;
static Stats st;
static FILE *report, *songs;
/* XACT inputs, checked after the exporter ran: it can pass over a file without counting it */
static char **xact_in, **xact_out;
static size_t nxact, xact_cap;
static XcProgress g_progress;   /* FW: FW-CONVERT-LIB */
static void *g_user;
static int g_done, g_total;

static int mkdir_failed;
static void parents(const char *file) {
    char b[PATH_CAP];
    snprintf(b, sizeof b, "%s", file);
    /* FW: only folders that are missing are made (was: about 10 blind mkdir calls per output file, device root included),
     * and a folder that cannot be made is named once instead of showing up later as a bare "cannot write" */
    struct stat sb;
    for (char *p = b + 1; *p; p++)
        if (*p == '/') {
            *p = 0;
            if (p[-1] != ':' && stat(b, &sb) != 0 && mkdir(b, 0777) != 0 && stat(b, &sb) != 0 && !mkdir_failed) {
                mkdir_failed = 1;
                fprintf(stderr, "cannot make folder %s (errno %d, %u chars)\n", b, errno, (unsigned)strlen(b));
            }
            *p = '/';
        }
}

/* FW: "<dst>/convert.ok" exists only after a run that visited every file and closed its reports; it is removed first and
 * written last through a temp name, so a power cut or crash leaves no marker. The caller may delete a player's originals
 * only when it reads "failed 0 silent 0" here: every other state means some input has no (or a damaged) converted copy. */
static void marker_path(char *p, size_t cap, const char *dst, const char *ext) { snprintf(p, cap, "%s/convert.ok%s", dst, ext); }
static int marker_write(const char *dst, int failed, int silent) {
    char t[PATH_CAP], p[PATH_CAP];
    marker_path(t, sizeof t, dst, ".tmp"); marker_path(p, sizeof p, dst, "");
    FILE *f = fopen(t, "w");
    if (!f) return -1;
    int ok = fprintf(f, "failed %d silent %d\n", failed, silent) > 0;
    if (fflush(f)) ok = 0;
#ifndef _WIN32
    if (fsync(fileno(f))) ok = 0;
#endif
    if (fclose(f)) ok = 0;
    remove(p);   /* the Vita does not rename over an existing file */
    if (!ok || rename(t, p)) { remove(t); return -1; }
    return 0;
}

static int copy_file(const char *src, const char *dst) {
    FILE *i = fopen(src, "rb");
    if (!i) return -1;
    parents(dst);
    FILE *o = fopen(dst, "wb");
    if (!o) { fclose(i); return -1; }
    static char buf[1 << 16];
    size_t n;
    int rc = 0;
    while ((n = fread(buf, 1, sizeof buf, i)) > 0)
        if (fwrite(buf, 1, n, o) != n) { rc = -1; break; }
    if (ferror(i)) rc = -1;
    fclose(i);
    if (fclose(o)) rc = -1;
    return rc;
}

/* replaces the last extension of path */
static void with_ext(char *out, size_t cap, const char *path, const char *ext) {
    snprintf(out, cap, "%s", path);
    char *dot = strrchr(out, '.'), *slash = strrchr(out, '/');
    if (dot && (!slash || dot > slash)) *dot = 0;
    size_t n = strlen(out);
    snprintf(out + n, cap - n, "%s", ext);
}

static int write_texture(const XnbTexture *tx, const char *out) {
    parents(out);
    FILE *f = fopen(out, "wb");
    if (!f) return -1;
    uLongf cl = compressBound((uLong)tx->pixel_size);
    uint8_t *cb = malloc(cl);
    int packed = cb && compress2(cb, &cl, (const Bytef *)tx->pixels, (uLong)tx->pixel_size, 6) == Z_OK && cl < tx->pixel_size - tx->pixel_size / 10;
    int ok;
    if (packed) {
        uint32_t h[6] = { 0x315A5458u /* "XTZ1" */, tx->width, tx->height, (uint32_t)tx->format, (uint32_t)cl, (uint32_t)tx->pixel_size };
        ok = fwrite(h, 4, 6, f) == 6 && fwrite(cb, 1, cl, f) == cl;
    } else {
        uint32_t h[5] = { 0x31585458u /* "XTX1" */, tx->width, tx->height, (uint32_t)tx->format, (uint32_t)tx->pixel_size };
        ok = fwrite(h, 4, 5, f) == 5 && fwrite(tx->pixels, 1, tx->pixel_size, f) == tx->pixel_size;
    }
    free(cb);
    if (fclose(f)) ok = 0;
    return ok ? 0 : -1;
}

static void failed(const char *in, const char *what, int code) {
    st.failed++;
    fprintf(report, "FAILED %s %d %s\n", what, code, in);
}

/* the primary object's type reader (namespace and assembly names cut) and the XNB header kind */
static void xnb_kind(const char *in, char *out, size_t cap) {
    FILE *f = fopen(in, "rb");
    uint8_t h[6];
    if (!f || fread(h, 1, 6, f) != 6 || memcmp(h, "XNB", 3)) { snprintf(out, cap, "not a readable XNB"); if (f) fclose(f); return; }
    rewind(f);
    XnbStream s;
    int rc = xnb_stream_open(&s, file_rd, f);
    if (rc != XNB_OK) snprintf(out, cap, "XNB v%d platform '%c', type unknown (%s)", h[4], h[3], xnb_strerror(rc));
    else {
        const char *n = s.primary_id >= 1 && s.primary_id <= s.nrn ? s.rn[s.primary_id - 1] : NULL;
        if (!n) snprintf(out, cap, "XNB v%d platform '%c', %s", h[4], h[3], s.primary_id ? "type id outside the reader list" : "null object");
        else {
            const char *pre = "Microsoft.Xna.Framework.Content.";
            if (!strncmp(n, pre, strlen(pre))) n += strlen(pre);
            int len = (int)strcspn(n, ",");
            snprintf(out, cap, "XNB v%d platform '%c', reader %.*s%s", h[4], h[3], len, n, strstr(n, "[[") && n[len] ? "]]" : "");
        }
        xnb_stream_close(&s);
    }
    fclose(f);
}

/* FW: content. An LZX XNB rewritten uncompressed (same format) so the runtime reader for game types can load it; -1 = not one */
static int unpack_xnb(const char *in, const char *out) {
    FILE *f = fopen(in, "rb"), *o = NULL;
    uint8_t h[14];
    LzxStream *z = NULL;
    int rc = -1;
    if (f && fread(h, 1, 14, f) == 14 && !memcmp(h, "XNB", 3) && (h[5] & 0xC0) == 0x80) {
        uint32_t dsz = h[10] | (h[11] << 8) | (h[12] << 16) | ((uint32_t)h[13] << 24), total = dsz + 10, left = dsz;
        parents(out);
        if (dsz < (64u << 20) && (z = lzx_open(file_rd, f, dsz)) && (o = fopen(out, "wb"))) {
            h[5] &= 0x7F;
            for (int i = 0; i < 4; i++) h[6 + i] = (uint8_t)(total >> (8 * i));
            rc = fwrite(h, 1, 10, o) == 10 ? 0 : -1;
            static uint8_t buf[1 << 16];
            while (!rc && left) {
                size_t n = left < sizeof buf ? left : sizeof buf;
                if (lzx_read(z, buf, n) != n || fwrite(buf, 1, n, o) != n) rc = -1;
                left -= (uint32_t)n;
            }
        }
    }
    if (z) lzx_close(z);
    if (o && fclose(o)) rc = -1;
    if (o && rc) remove(out);   /* never leave a half-written asset */
    if (f) fclose(f);
    return rc;
}

/* a recognised (or unreadable) XNB that did not convert; the original is kept beside the missing output (uncompressed if LZX) */
static void failed_xnb(const char *in, const char *out, const char *what, int code, const char *why) {
    char kind[256];
    xnb_kind(in, kind, sizeof kind);
    failed(in, what, code);
    int unpacked = !unpack_xnb(in, out), copied = unpacked || !copy_file(in, out);
    rep_add(REP_FAILED, in, -1, "%s converter: %s (error %d); %s; %s", what, why, code, kind,
            unpacked ? "XNB written uncompressed (readable by the game's own type reader)" : copied ? "XNB copied unchanged" : "copy failed too");
}

static void failed_write(const char *in, const char *what) {
    failed(in, what, -1);
    rep_add(REP_FAILED, in, -1, "%s failed (cannot write the output)", what);
}

static void xact_note(XcXactIssue kind, const char *input, int wave, const char *why) {
    rep_add(kind == XC_XACT_ERROR ? REP_FAILED : kind == XC_XACT_SKIPPED ? REP_NOOUTPUT : REP_DAMAGED, input, wave, "%s", why);
}

static void remember_xact(const char *in, const char *out) {
    if (nxact == xact_cap) {
        size_t nc = xact_cap ? xact_cap * 2 : 16;
        char **a = realloc(xact_in, nc * sizeof *a);
        if (a) xact_in = a;
        char **b = realloc(xact_out, nc * sizeof *b);
        if (b) xact_out = b;
        if (!a || !b) { rep_add(REP_NOOUTPUT, in, -1, "XACT file not verified (out of memory)"); return; }
        xact_cap = nc;
    }
    xact_in[nxact] = strdup(in);
    xact_out[nxact] = strdup(out);
    if (xact_in[nxact] && xact_out[nxact]) nxact++;
    else { free(xact_in[nxact]); free(xact_out[nxact]); rep_add(REP_NOOUTPUT, in, -1, "XACT file not verified (out of memory)"); }
}

static int has_ext(const char *name, const char *ext);

static void check_xact(void) {
    for (size_t i = 0; i < nxact; i++) {
        char want[PATH_CAP + 32];
        struct stat a, b;
        int bank = has_ext(xact_in[i], ".xwb"), ok;
        if (bank) { snprintf(want, sizeof want, "%s.waves/bank.txt", xact_out[i]); ok = !stat(want, &b); }
        else ok = !stat(xact_in[i], &a) && !stat(xact_out[i], &b) && a.st_size == b.st_size;
        if (!ok && !rep_has(xact_in[i]))
            rep_add(REP_NOOUTPUT, xact_in[i], -1, "XACT %s bank: the exporter wrote nothing (path too long for it?)", bank ? "wave" : "sound");
        if (ok && !bank) {   /* copied unchanged: say so if the cue parser cannot read it (Windows banks) */
            Xsb x;
            int rc = xsb_open(&x, xact_in[i]);
            if (rc != XSB_OK) rep_add(REP_NOOUTPUT, xact_in[i], -1, "XACT sound bank copied as is but not readable: %s (error %d)", xsb_strerror(rc), rc);
            else xsb_close(&x);
        }
        free(xact_in[i]); free(xact_out[i]);
    }
    free(xact_in); free(xact_out);
}

/* One XNB: try each reader until one accepts the primary asset. */
static void convert_xnb(const char *in, const char *out) {
    char to[PATH_CAP];
    XnbTexture t;
    int rc = xnb_load_texture_file(in, XNB_PASS_DXT, &t);
    if (rc == XNB_OK) {
        with_ext(to, sizeof to, out, ".xtex");
        if (write_texture(&t, to)) failed_write(in, "texture write"); else st.textures++;
        if (t.src_format == XNB_FMT_NBYTE4) rep_add(REP_LOSS, in, -1, "Texture2D: NormalizedByte4 stored as Color (a shader must read it as 2 * value - 1)");
        xnb_free_texture(&t);
        return;
    }
    if (rc != XNB_ERR_NOT_TEXTURE) { failed_xnb(in, out, "texture", rc, xnb_strerror(rc)); return; }

    with_ext(to, sizeof to, out, ".wav");
    parents(to);
    SfxInfo si;
    rc = sfx_xnb_to_wav(in, to, &si);
    if (rc == SFX_OK) { st.sounds++; if (!si.samples) rep_add(REP_NOOUTPUT, in, -1, "SoundEffect: WAV with no samples"); return; }
    /* this converter checks platform and version before the type, so other XNB kinds can end up here too: the reader name tells */
    if (rc != SFX_ERR_NOT_SFX) { failed_xnb(in, out, "sound", rc, sfx_strerror(rc)); return; }

    SpriteFont sf;
    rc = sfont_load_file(in, XNB_PASS_DXT, &sf);
    if (rc == XNB_OK) {
        with_ext(to, sizeof to, out, ".xfnt");
        parents(to);
        if (sfont_write_xfnt_file(&sf, to)) failed_write(in, "font write"); else st.fonts++;
        sfont_free(&sf);
        return;
    }
    if (rc != SFONT_ERR_NOT_FONT) { failed_xnb(in, out, "font", rc, sfont_strerror(rc)); return; }

    Model md;
    rc = model_load_file(in, &md);
    if (rc == 0) {
        with_ext(to, sizeof to, out, ".xmdl");
        parents(to);
        if (model_write_xmdl_file(&md, to)) failed_write(in, "model write");
        else {
            st.models++;
            if (md.tagxnb) {   /* FW: Model.Tag for the runtime (xna::model_tag) */
                char tg[PATH_CAP];
                with_ext(tg, sizeof tg, out, ".xtag");
                FILE *tf = fopen(tg, "wb");
                int bad_tag = !tf || fwrite(md.tagxnb, 1, md.ntagxnb, tf) != md.ntagxnb;
                if (tf && fclose(tf)) bad_tag = 1;
                if (bad_tag) failed_write(in, "model tag write");
            }
            if (md.tagdropped) rep_add(REP_LOSS, in, -1, "Model: Model.Tag not kept (%s)", md.tagdropped);
            if (md.tagslost) rep_add(REP_LOSS, in, -1, "Model: mesh and part tags not kept (more than 32 readers)");
            if (md.partial) rep_add(REP_LOSS, in, -1, "Model: shared resources after an unreadable effect not parsed (default materials)");
            if (md.skipped) rep_add(REP_LOSS, in, -1, "Model: parts without vertices or primitives left out");
        }
        model_free(&md);
        return;
    }
    if (rc == MODEL_KEEP) {   /* FW: the game's own reader loads it */
        if (unpack_xnb(in, out) && copy_file(in, out)) { failed_write(in, "model keep"); return; }
        st.kept++;
        rep_add(REP_KEPT, in, -1, "Model: %s; XNB kept, uncompressed", model_why());
        return;
    }
    if (rc != MODEL_ERR_NOT_MODEL) { failed_xnb(in, out, "model", rc, model_why()); return; }

    Anim an;
    rc = anim_load_file(in, &an);
    if (rc == 0) {
        with_ext(to, sizeof to, out, ".xanm");
        parents(to);
        if (anim_write_xanm_file(&an, to)) failed_write(in, "animation write"); else st.anims++;
        anim_free(&an);
        // FW: AFO-BOOT: games with their own animation ContentTypeReader load the .xnb itself, so keep it (uncompressed) too
        if (unpack_xnb(in, out) && copy_file(in, out)) failed_write(in, "animation xnb copy");
        return;
    }
    if (rc != ANIM_ERR_NOT_ANIM) { failed_xnb(in, out, "animation", rc, anim_strerror(rc)); return; }

    SpriteSheetXnb ss;
    rc = ssheet_load_file(in, XNB_PASS_DXT, &ss);
    if (rc == XNB_OK) {
        char sheet[PATH_CAP];
        with_ext(to, sizeof to, out, ".xtex");
        with_ext(sheet, sizeof sheet, out, ".xsht");
        if (write_texture(&ss.tex, to) || ssheet_write_xsht_file(&ss, sheet)) failed_write(in, "sprite sheet write"); else st.sheets++;
        ssheet_free(&ss);
        return;
    }
    if (rc != SSHEET_ERR_NOT_SHEET) { failed_xnb(in, out, "sprite sheet", rc, xnb_strerror(rc)); return; }

    /* a type no converter knows: the game's own type reader loads the XNB (uncompressed if it was LZX) */
    int unpacked = !unpack_xnb(in, out);
    if (!unpacked && copy_file(in, out)) { failed(in, "copy", -1); rep_add(REP_FAILED, in, -1, "copy failed"); }
    else {
        char kind[256];
        xnb_kind(in, kind, sizeof kind);
        st.kept++; fprintf(report, "KEPT %s\n", in);
        rep_add(REP_KEPT, in, -1, "unsupported type: %s%s", kind, unpacked ? "; written uncompressed" : "");
    }
}

static int has_ext(const char *name, const char *ext) {
    size_t n = strlen(name), e = strlen(ext);
    return n > e && !strcasecmp(name + n - e, ext);
}

/* files under src, for the progress total */
static int count_files(const char *src) {
    DIR *d = opendir(src);
    if (!d) return 0;
    struct dirent *e;
    int n = 0;
    while ((e = readdir(d)) != NULL) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char s[PATH_CAP];
        struct stat sb;
        if (snprintf(s, sizeof s, "%s/%s", src, e->d_name) >= (int)sizeof s || stat(s, &sb)) continue;
        n += S_ISDIR(sb.st_mode) ? count_files(s) : 1;
    }
    closedir(d);
    return n;
}

/* FW: CONV-WMA-SONG: copy .wma songs as they are, for games that play them directly */
int xc_keep_wma = 0;

static void walk(const char *src, const char *dst) {
    DIR *d = opendir(src);
    if (!d) { failed(src, "open folder", -1); rep_add(REP_FAILED, src, -1, "cannot open folder (nothing inside it was converted)"); return; }
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char s[PATH_CAP], o[PATH_CAP];
        if (snprintf(s, sizeof s, "%s/%s", src, e->d_name) >= (int)sizeof s ||
            snprintf(o, sizeof o, "%s/%s", dst, e->d_name) >= (int)sizeof o) { failed(src, "path too long", -1); rep_add(REP_FAILED, src, -1, "an entry in this folder has a path too long"); continue; }
        struct stat sb;
        if (stat(s, &sb)) { failed(s, "stat", -1); rep_add(REP_FAILED, s, -1, "cannot stat"); continue; }
        if (S_ISDIR(sb.st_mode)) { walk(s, o); continue; }
        if (g_progress) g_progress(g_user, s, g_done, g_total);
        g_done++;
        if (has_ext(e->d_name, ".xnb")) convert_xnb(s, o);
        else if (has_ext(e->d_name, ".wma") && !xc_keep_wma) {
            char to[PATH_CAP];
            with_ext(to, sizeof to, o, ".wav");
            parents(to);
            WmaInfo wi;
            int rc = wma_asf_to_wav(s, to, &wi);
            if (rc) { failed(s, "song", rc); rep_add(REP_FAILED, s, -1, "song (.wma): %s (error %d, codec tag 0x%x)", wma_strerror(rc), rc, (unsigned)wi.codec_tag); }
            else {
                st.songs++; fprintf(songs, "%s\n", to);
                if (!wi.samples) rep_add(REP_NOOUTPUT, s, -1, "song (.wma): WAV with no samples");
                else if (wi.bad) rep_add(REP_DAMAGED, s, -1, "song (.wma): damaged or missing data skipped");
            }
        }
        else if (has_ext(e->d_name, ".xwb") || has_ext(e->d_name, ".xsb")) remember_xact(s, o);   /* xc_xact_export below */
        else if (has_ext(e->d_name, ".exe") || has_ext(e->d_name, ".dll")) rep_add(REP_LEFTOUT, s, -1, ".NET assembly or program (compiled into the port)");
        else if (copy_file(s, o)) { failed(s, "copy", -1); rep_add(REP_FAILED, s, -1, "copy failed"); }
        else {
            const char *dot = strrchr(e->d_name, '.');
            st.copied++;
            rep_add(REP_COPIED, s, -1, "%s%s", dot ? "file type " : "file without extension", dot ? dot : "");
        }
    }
    closedir(d);
}

int xna_convert_dir(const char *src, const char *dst, int strict, XcProgress progress, void *user) {
    memset(&st, 0, sizeof st);
    xact_in = xact_out = NULL; nxact = xact_cap = 0;
    rep_reset();
    g_progress = progress; g_user = user; g_done = 0;
    g_total = progress ? count_files(src) : 0;
    char p[PATH_CAP];
    mkdir_failed = 0;
    snprintf(p, sizeof p, "%s/convert.txt", dst);
    parents(p);
    marker_path(p, sizeof p, dst, ""); remove(p);   /* FW: a rerun starts unfinished */
    snprintf(p, sizeof p, "%s/convert.txt", dst);
    report = fopen(p, "w");
    snprintf(p, sizeof p, "%s/songs.txt", dst);
    songs = fopen(p, "w");
    snprintf(p, sizeof p, "%s/CONVERT_REPORT.txt", dst);
    FILE *summary = fopen(p, "w");
    if (!report || !songs || !summary) {
        fprintf(stderr, "cannot write under %s\n", dst);
        if (report) fclose(report);
        if (songs) fclose(songs);
        if (summary) fclose(summary);
        return 2;
    }
    rep_root(src);
    walk(src, dst);
    if (progress) progress(user, "XACT banks", g_done, g_total);
    XcXactStats xs;
    xc_xact_note = xact_note;
    xc_xact_export(src, dst, &xs);
    check_xact();
    char line[512];
    snprintf(line, sizeof line,
             "textures %d, sounds %d, fonts %d, models %d, animations %d, sprite sheets %d, songs %d, XACT banks %d (waves %d, sound banks %d, "
             "too long %d, failed %d), XNB kept as is %d, other files copied %d, failed %d",
             st.textures, st.sounds, st.fonts, st.models, st.anims, st.sheets, st.songs, xs.banks, xs.waves, xs.xsb, xs.long_skipped, xs.fail,
             st.kept, st.copied, st.failed);
    puts(line);
    fprintf(report, "%s\n", line);
    int silent = rep_count(REP_NOOUTPUT) + rep_count(REP_DAMAGED);
    int bad = fclose(report) | fclose(songs);
    fprintf(summary, "XNA content conversion report\nsource: %s\n%s\n", src, line);
    fprintf(summary, "strict mode: %s; problems only --strict fails on: %d\n", strict ? "on" : "off", silent);
    rep_write(summary, 0);
    if (fclose(summary)) bad = 1;
    rep_write(stdout, 5);
    if (mkdir_failed) bad = 1;
    if (marker_write(dst, st.failed + xs.fail + (bad ? 1 : 0), silent)) bad = 1;
    return (st.failed || xs.fail || bad || (strict && silent)) ? 1 : 0;
}

#ifndef XNA_CONVERT_NO_MAIN
int main(int argc, char **argv) {
    int strict = 0;
    for (; argc > 1 && !strncmp(argv[1], "--", 2); argv++, argc--) {
        if (!strcmp(argv[1], "--strict")) strict = 1;
        else if (!strcmp(argv[1], "--keep-wma")) xc_keep_wma = 1;
        else if (!strcmp(argv[1], "--model-tangents")) model_keep_tangents = 1;   /* FW: ZG-VB-GETDATA */
        else if (!strcmp(argv[1], "--model-keep-tag")) model_keep_tag = 1;
        else break;
    }
    if (argc != 3) { fprintf(stderr, "usage: xna_convert [--strict] [--keep-wma] [--model-tangents] [--model-keep-tag] <game files dir> <output dir>\n"); return 2; }
    return xna_convert_dir(argv[1], argv[2], strict, NULL, NULL);
}
#endif
