// FW: conversion - vertex element / index decode with the Xbox 360 endian swap (origin: tools/xna_convert/model.c)
/* Header only (C99 and C++), no link dependency: for port converter kinds that read their own model blobs. XNB scalar fields
 * stay little endian on 360; only the vertex and index blobs are big endian. be = 1 for those (XnbStream.platform == 'x'),
 * 0 for Windows/Phone data. fmt = XNA 4.0 VertexElementFormat (0..11); a 3.1 file's numbers must be mapped first.
 * No bounds checks: the caller checks offset + model_elem_size(fmt) <= stride. model.c uses these same functions. */
#ifndef MODEL_ELEM_H
#define MODEL_ELEM_H
#include <math.h>
#include <stdint.h>
#include <string.h>

enum { XNA_VF_SINGLE, XNA_VF_VECTOR2, XNA_VF_VECTOR3, XNA_VF_VECTOR4, XNA_VF_COLOR, XNA_VF_BYTE4, XNA_VF_SHORT2, XNA_VF_SHORT4,
       XNA_VF_NSHORT2, XNA_VF_NSHORT4, XNA_VF_HALF2, XNA_VF_HALF4 };

/* one 32 / 16 bit word of a vertex or index blob (indices: the whole swap) */
static inline uint32_t model_rd32(const uint8_t *p, int be) {
    return be ? ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]
              : ((uint32_t)p[3] << 24) | ((uint32_t)p[2] << 16) | ((uint32_t)p[1] << 8) | p[0];
}
static inline uint32_t model_rd16(const uint8_t *p, int be) { return be ? (uint32_t)((p[0] << 8) | p[1]) : (uint32_t)((p[1] << 8) | p[0]); }

/* bytes one element takes in the vertex; 0 = unknown format */
static inline uint32_t model_elem_size(int fmt) {
    static const uint8_t n[12] = { 4, 8, 12, 16, 4, 4, 4, 8, 4, 8, 4, 8 };
    return fmt >= 0 && fmt < 12 ? n[fmt] : 0;
}

static inline float model_half_f(uint32_t h) {
    uint32_t s = (h >> 15) & 1, e = (h >> 10) & 31, m = h & 1023; float v;
    if (e == 0) v = ldexpf((float)m, -24); else if (e == 31) v = m ? NAN : INFINITY; else v = ldexpf((float)(m | 1024), (int)e - 25);
    return s ? -v : v;
}

/* numeric formats -> o[0..n-1], returns n. Color and Byte4 (model_elem_bytes4) and unknown formats: -1, o untouched. */
static inline int model_decode_elem(int fmt, const uint8_t *b, int be, float *o) {
    int n = 0, i;
    switch (fmt) {
    case XNA_VF_SINGLE: case XNA_VF_VECTOR2: case XNA_VF_VECTOR3: case XNA_VF_VECTOR4:
        n = fmt + 1; for (i = 0; i < n; i++) { uint32_t u = model_rd32(b + 4 * i, be); memcpy(&o[i], &u, 4); } return n;
    case XNA_VF_SHORT2: case XNA_VF_SHORT4:
        n = fmt == XNA_VF_SHORT2 ? 2 : 4; for (i = 0; i < n; i++) o[i] = (float)(int16_t)model_rd16(b + 2 * i, be); return n;
    case XNA_VF_NSHORT2: case XNA_VF_NSHORT4:
        n = fmt == XNA_VF_NSHORT2 ? 2 : 4;
        for (i = 0; i < n; i++) { double x = (double)(int16_t)model_rd16(b + 2 * i, be) / 32767.0; o[i] = (float)(x < -1.0 ? -1.0 : x); }
        return n;
    case XNA_VF_HALF2: case XNA_VF_HALF4:
        n = fmt == XNA_VF_HALF2 ? 2 : 4; for (i = 0; i < n; i++) o[i] = model_half_f(model_rd16(b + 2 * i, be)); return n;
    }
    return -1;
}

/* Color -> R,G,B,A; Byte4 -> x,y,z,w. Both are one 32 bit word in the blob. -1 for any other format.
 * Color is read as XNA 3.1's D3DCOLOR (ARGB); XNA 4 files store ABGR, so the model reader swaps R and B for those. */
static inline int model_elem_bytes4(int fmt, const uint8_t *src, int be, uint8_t out[4]) {
    uint32_t v;
    if (fmt != XNA_VF_COLOR && fmt != XNA_VF_BYTE4) return -1;
    v = model_rd32(src, be);
    out[0] = (uint8_t)(fmt == XNA_VF_COLOR ? v >> 16 : v); out[1] = (uint8_t)(v >> 8);
    out[2] = (uint8_t)(fmt == XNA_VF_COLOR ? v : v >> 16); out[3] = (uint8_t)(v >> 24);
    return 4;
}

#endif
