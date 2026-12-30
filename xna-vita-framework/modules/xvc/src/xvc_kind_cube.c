// FW: xvc (origin: Artoon tools/conv_cube.py, gen/make_cube_tex.py): conversion kind TextureCube XNB -> .tex
/* Opt-in (port.json "first_boot_amesh"): level 0 of the six faces as an uncompressed RGBA .tex, what Artoon's
 * load_texture_cube reads: 'XTEX', i32 1, 0 (Color), w, h, 1 (levels), 6 (faces); per face u32 length + RGBA8 (R first).
 * Faces in XNA order +X -X +Y -Y +Z -Z. Other mip levels are read and dropped (DXT levels are not decoded).
 * Streams one face level at a time (a 256x256 cube holds 256 KB at once). Take only what the reader understands: anything
 * else is left for the next kind. No static state. */
#include <stdio.h>
#include "xvc_kind.h"

static size_t file_rd(void* ud, void* dst, size_t n) { return fread(dst, 1, n, (FILE*)ud); }

static int match(const char* reader, const char* path) {
    return reader && *reader && strstr(reader, "TextureCubeReader") && xvc_amesh_path_ok(path);
}

static void put32(uint8_t* p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

static int convert(XvcCtx* c) {
    FILE* in = xvc_open(c);
    if (!in) return XVC_NOT_MINE;
    XnbStream s;
    XnbTexture top;
    if (xnb_stream_open(&s, file_rd, in) != XNB_OK) { fclose(in); return XVC_NOT_MINE; }
    if (s.primary_id != 1 || !strstr(s.reader0, "TextureCubeReader") || xnb_read_surface_desc(&s, 1, &top) != XNB_OK ||
        top.width != top.height || top.width > 4096) {
        xnb_stream_close(&s);
        fclose(in);
        return XVC_NOT_MINE;
    }
    const char* to = xvc_out(c, ".tex");
    FILE* out = to ? xvc_fopen_out(to, "wb") : NULL;
    int bad = !out, why = 0;   /* why: 1 = read or decode failed */
    uint8_t h[28] = { 'X', 'T', 'E', 'X' };
    put32(h + 4, 1); put32(h + 8, 0); put32(h + 12, top.width); put32(h + 16, top.height); put32(h + 20, 1); put32(h + 24, 6);
    if (out && fwrite(h, 1, sizeof h, out) != sizeof h) bad = 1;
    for (int face = 0; face < 6 && !bad && !why; face++)
        for (uint32_t m = 0; m < top.mips && !bad && !why; m++) {
            XnbTexture img;
            if (xnb_read_texture_level(&s, m ? XNB_PASS_DXT : 0, &top, m, &img) != XNB_OK) { why = 1; break; }
            if (!m) {
                uint8_t l[4];
                if (!img.pixels || img.format != XNB_FMT_COLOR || img.pixel_size != (size_t)top.width * top.height * 4) why = 1;
                else {
                    put32(l, (uint32_t)img.pixel_size);
                    if (fwrite(l, 1, 4, out) != 4 || fwrite(img.pixels, 1, img.pixel_size, out) != img.pixel_size) bad = 1;
                }
            }
            xnb_free_texture(&img);
        }
    if (out && fclose(out)) bad = 1;
    xnb_stream_close(&s);
    fclose(in);
    if (bad) xvc_fail_write(c, "cube write");
    else if (why) { xvc_discard(c); xvc_fail_xnb(c, "cube", why, "TextureCube level unreadable"); }
    else xvc_count(c, XVC_N_TEXTURE, 1);
    return XVC_DONE;
}

const XvcKind xvc_kind_cube_xtex = { "cube-tex", 1, match, convert, 0, 0 };
