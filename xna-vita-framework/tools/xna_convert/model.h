/* FW: PC content converter (origin: xna-games-collection/convert/model.h) */
/* XNB Model reader (XNA 2.0/3.1 v2/v4 and XNA 4.0 v5, Xbox 360 big-endian or Windows, optional LZX) and .xmdl writer. C99, uses xnb.c/lzx.c.
 *
 * Parsed: bones (name, local matrix, parent), meshes -> flat list of parts, shared VertexBuffer + VertexDeclaration (element formats
 * byte-swapped per type) and IndexBuffer (16/32 bit), materials (BasicEffect, EffectMaterial dictionary, SkinnedEffect: colors, power,
 * alpha, texture asset names; compiled Effect objects are skipped, kind = MDL_MAT_EFFECT).
 *
 * Part geometry = vertices VB[base .. base+numVertices) converted to the layout below, indices IB[start .. start+3*primitiveCount)
 * unchanged (relative to the part's first vertex, like XNA's baseVertex). Every index must be < numVertices, else XNB_ERR_FORMAT.
 * Per-vertex output, little endian, in this order:
 *   position f32 x3 | [flags&1] normal f32 x3 | [flags&2] texcoord0 f32 x2 | [flags&32] tangent f32 x3 |
 *   [flags&64] binormal f32 x3 | [flags&4] color u8 x4 RGBA | [flags&8] blend indices u8 x4 + weights f32 x4
 * (a blend pair is only emitted when both BlendIndices0 and BlendWeight0 exist; 32|64 only when both Tangent0 and Binormal0 exist and
 * model_keep_tangents is set). Other elements (tangents and binormals otherwise, second UV sets etc.) are dropped
 * (usage bits are recorded in Model.dropped). Vertex formats: Single/Vector2-4, Color, Byte4, Short2/4, NormalizedShort2/4, HalfVector2/4
 * are converted; anything else (Rg32, Rgba64, UInt101010) is XNB_ERR_UNSUPPORTED.
 *
 * .xmdl layout (all little endian):
 *   header 32 bytes: "XMD1" u32 nbones u32 nparts u32 ntex u32 parts_off u32 tex_off u32 data_off u32 file_size
 *   bones (offset 32), nbones * 100: i32 parent (-1 = root), f32 local matrix[16] (XNA row-major), char name[32] (NUL padded, cut at 31 bytes)
 *   parts (parts_off), nparts * 128: i32 bone (parent bone of the mesh, -1 none), u32 nverts, u32 nindices, u32 vstride, u32 flags
 *       (bits 0-3, 5 and 6 vertex layout above, bit 4 = indices are u32 instead of u16), i32 tex (index into texture list of the primary
 *       texture, -1 none), u32 voff, u32 ioff (absolute file offsets), f32 diffuse[3], f32 emissive[3], f32 specular[3], f32 specular_power,
 *       f32 alpha, f32 sphere[4] (mesh bounding sphere center xyz + radius), char name[32] (mesh name), u32 material kind (MDL_MAT_*)
 *   textures (tex_off), ntex * 128: char name[128] NUL padded; asset names exactly as in the file, in order of first use
 *   data (data_off): per part its vertices (nverts*vstride), then its indices padded to a multiple of 4 bytes
 *   FW: mesh tags, only when a ModelMesh.Tag or ModelMeshPart.Tag is not null (other files are unchanged; a reader that does not know
 *   the section skips it: everything else is found by offset and file_size covers it). The last 8 bytes of the file are
 *   u32 section offset, "XMTG". The section:
 *     20 bytes: "XMTG" u32 version (1) u32 nmeshes u32 nparts (= header nparts) u32 xnb_size
 *     nmeshes * 64, the file's own meshes in their order (also those without parts, or sharing a bone): i32 bone (-1 none), u32 first part,
 *       u32 part count (into the parts above; left-out parts are not counted), u32 0, f32 sphere[4], char name[32]
 *     xnb_size bytes: an uncompressed XNB (version 5, 'w') with the file's whole reader table and no shared resources; in place of one
 *       primary object it holds nmeshes mesh tags, then nparts part tags, each as ReadObject<object> reads it (type id, 0 = null, content);
 *       then zeros up to a multiple of 4 bytes
 */
#ifndef MODEL_H
#define MODEL_H
#include <stdio.h>
#include "xnb.h"

enum { MODEL_ERR_NOT_MODEL = -30 };       /* primary asset is not a Model (other codes are XNB_ERR_*); see model_why() for details */
/* FW: not convertible but not damaged (buffers behind a shared effect only the game can read): keep the XNB for the game's reader.
 * model_load_file checks the file is complete first; a caller of model_load must do that itself. */
enum { MODEL_KEEP = -31 };
enum { MDL_MAT_NONE = 0, MDL_MAT_BASIC = 1, MDL_MAT_EFFECTMATERIAL = 2, MDL_MAT_EFFECT = 3, MDL_MAT_SKINNED = 4, MDL_MAT_DUAL = 5, MDL_MAT_ALPHATEST = 6, MDL_MAT_UNKNOWN = 7 /* effect reader we cannot parse (SunBurn, DNA ...) */ };
enum { MDL_NORMAL = 1, MDL_UV = 2, MDL_COLOR = 4, MDL_BLEND = 8, MDL_IDX32 = 16, MDL_TANGENT = 32, MDL_BINORMAL = 64 };

typedef struct { int32_t parent; float m[16]; char name[32]; } MdlBone;
typedef struct {
    int32_t bone;                         /* parent bone of the mesh or -1 */
    uint32_t nverts, nidx, stride, flags;
    int32_t tex;                          /* primary texture index into Model.tex or -1 */
    float diffuse[3], emissive[3], specular[3], power, alpha, sphere[4];
    char name[32];
    uint32_t kind;                        /* MDL_MAT_* */
    uint8_t *verts;                       /* nverts * stride */
    uint8_t *idx;                         /* nidx u16 (or u32 with MDL_IDX32), not padded */
} MdlPart;
typedef struct {
    int version, platform;                /* XNB version (2/4/5), 'x' = Xbox 360, 'w' = Windows */
    uint32_t nbones, nparts, ntex;
    MdlBone *bones;
    MdlPart *parts;
    char (*tex)[128];
    uint32_t skipped;                     /* parts without vertices or primitives that were left out */
    int partial;                          /* 1 = shared resources after an unreadable shared effect were not parsed (their parts use MDL_MAT_UNKNOWN) */
    int resync;                           /* 1 = the model's tag object was unknown and the shared resources were located by trial */
    uint32_t dropped;                     /* bit u set = some part had an unused vertex element with normalized usage u (see model.c) */
    uint8_t *tagxnb; size_t ntagxnb;      /* FW: custom model tag as an XNB (written as <asset>.xtag), or NULL */
    const char *tagdropped;               /* FW: why a custom model tag is not in tagxnb (a report line), or NULL */
    uint8_t *meshtags; size_t nmeshtags;  /* FW: the "XMTG" section (mesh and part tags), or NULL */
    int tagslost;                         /* FW: 1 = there are mesh or part tags, but the reader table is too long to keep them */
} Model;

/* FW: FW-XVC-KODU-UIMESH: NULL-terminated pairs { game reader class, built-in reader with the same bytes }, so that a tag of a game type
 * can be stepped over; the tag is written with the game's own reader name. Default: a built-in table. NULL = none (such files fail). */
extern const char *const *model_reader_alias;

/* FW: ZG-VB-GETDATA: nonzero = keep Tangent0 + Binormal0 (both or neither) as MDL_TANGENT | MDL_BINORMAL. Default 0: files as before.
 * Needs an engine that knows flags 32 and 64 (an older one fails the load with "XMD1 vertex stride mismatch"). */
extern int model_keep_tangents;
/* 1: a model whose custom Model.Tag lies behind a shared effect only the game can read gives MODEL_KEEP. 0 (default): the
 * .xmdl without the tag, as before; the report names the loss. */
extern int model_keep_tag;

int model_load(XnbReadFn rd, void *ud, Model *out);   /* XNB_OK or XNB_ERR_* / MODEL_ERR_NOT_MODEL */
int model_load_file(const char *path, Model *out);
void model_free(Model *m);
int model_write_xmdl(const Model *m, FILE *fp);       /* 0 on success */
int model_write_xmdl_file(const Model *m, const char *path);
const char *model_strerror(int code);
const char *model_why(void);                          /* detail of the last failure (reader name, bad reference ...), static buffer */

#endif
