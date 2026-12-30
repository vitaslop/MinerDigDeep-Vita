/* FW: PC content converter (origin: xna-games-collection/convert/anim.h) */
/* XNB avatar-animation reader (XNA 3.1 v4 / 4.0 v5, Xbox 360, optional LZX) and .xanm writer. C99, uses xnb.c/lzx.c.
 * XNB content is little-endian (only 360 vertex/texture payloads are byte swapped), so no swapping here.
 *
 * Supported readers (296 files in work/):
 *   KEYED  ReflectiveReader<*.CustomAvatarAnimationData>: string name, TimeSpan length, List<AvatarKeyFrame{i32 bone, TimeSpan time,
 *          Matrix transform}> [, null/ignored List<AvatarExpressionKeyFrame>]  (the keyframe is a class (type id byte per element) or a
 *          struct (none) depending on the game; detected by exact size fit).
 *   TRACKS *.AvatarAnimationReader / *.AvatarColladaAnimationReader: u32 frames, u32 bones(71), then per bone u32 n (0 or frames) +
 *          n * Matrix. No time or name stored: key time = frame index, fps assumed (ANIM_ASSUMED_FPS).
 *   DNA    DNA.Drawing.Animation.AnimationClip+Reader (104): string name, u32 fps(30), TimeSpan duration, u32 bones(71), per bone
 *          u32 np + np*vec3 position, u32 nr + nr*quat(xyzw) [, u32 ns + ns*vec3 scale in 79 of 104 files]; lists are per frame or length 1.
 *          Converted to one matrix key per (bone, frame) = S*R*T, time = frame / fps.
 *   EMPTY  Quasar/Barrage *.AnimationDataReader (186): the content is zero bytes (name only in file name); loads as 0 keys, 0 bones.
 * Not handled: other avatar animation readers (ANIM_ERR_UNSUPPORTED). A game's own non-avatar animation type (2D sprite animation lists
 * and the like) is ANIM_ERR_NOT_ANIM: the converter keeps the XNB, uncompressed, for the game's type reader.
 *
 * .xanm layout (little endian):
 *   "XAN1" u32 nbones(max bone+1) u32 nkeys u32 time_kind(0 = real time in the file, 1 = frame index / ANIM_ASSUMED_FPS)
 *   f32 length_seconds u32 name_len  name bytes padded with zeros to a multiple of 4   (header = 24 bytes + name)
 *   nkeys * 72 bytes: u32 bone, f32 time_seconds, f32 matrix[16] (XNA row major, translation in m[12..14]); keys are in file order
 *   (do not assume global time order; per bone they are in time order).
 */
#ifndef ANIM_H
#define ANIM_H
#include <stdio.h>
#include "xnb.h"

#define ANIM_ASSUMED_FPS 30
enum { ANIM_ERR_NOT_ANIM = -30, ANIM_ERR_UNSUPPORTED = -31 };   /* other codes are XNB_ERR_* */
enum { ANIM_KEYED = 1, ANIM_TRACKS = 2, ANIM_DNA = 3, ANIM_EMPTY = 4 };

typedef struct { uint32_t bone; double time; float m[16]; } AnimKey;   /* time in seconds */

typedef struct {
    int kind;                 /* ANIM_KEYED / ANIM_TRACKS / ANIM_DNA / ANIM_EMPTY (metadata-only, no keys) */
    int version;              /* XNB version */
    char name[128];           /* take name (KEYED) or empty */
    double length;            /* seconds (KEYED: stored; TRACKS: frames / ANIM_ASSUMED_FPS) */
    uint32_t nbones;          /* max bone index + 1 (TRACKS: stored bone count, 71) */
    uint32_t nframes;         /* TRACKS: frame count; KEYED: 0 */
    uint32_t nkeys; AnimKey *keys;
    int time_kind;            /* 0 real time, 1 derived from frame index */
    uint32_t expr_bytes;      /* KEYED: bytes of the trailing expression-keyframe list (ignored), 0 if absent/null */
} Anim;

int anim_load(XnbReadFn rd, void *ud, Anim *out);       /* XNB_OK or XNB_ERR_* / ANIM_ERR_* */
int anim_load_file(const char *path, Anim *out);
void anim_free(Anim *a);
int anim_write_xanm(const Anim *a, FILE *fp);           /* 0 on success */
int anim_write_xanm_file(const Anim *a, const char *path);
const char *anim_strerror(int code);

#endif
