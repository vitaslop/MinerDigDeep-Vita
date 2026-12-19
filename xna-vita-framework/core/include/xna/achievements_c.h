/* FW: achievements. The achievement system for a program that does not use the XNA game loop or renderer (own engine, transpiled or
 * non-XNA game): plain C, only core/src/achievements.cpp + achievements_c.cpp (cmake/xna_ach.cmake, built with XNA_ACH_STANDALONE).
 * Same files, folders and collection dashboard output as the C++ route. Call from one thread. Adoption: docs/ACHIEVEMENTS.md. Not XNA. */
#ifndef XNA_ACHIEVEMENTS_C_H
#define XNA_ACHIEVEMENTS_C_H
#ifdef __cplusplus
extern "C" {
#endif

typedef struct xna_ach_setup {      /* zero it, then set what you need; NULL = default */
    const char* title_id;           /* file name: letters, digits, - _ . */
    const char* title_name;
    const char* list_file;          /* NULL = "app0:achievements.json" */
    const char* collection_id;      /* id inside the XNA Games Collection (app0:<id>.self); NULL = never */
    const char* profile_dir;        /* NULL = the shared folder (or the collection profile's) */
    int test;                       /* 1 = <folder>_test: the player's unlocks are never read or written */
    int test_reset;                 /* 1 = forget the test folder's unlocks first (implies test) */
    void (*log)(const char* line);
    const char* collection_root;    /* NULL = "ux0:data/xcc"; host tests only */
    const char* app_dir;            /* NULL = "app0:"; host tests only */
} xna_ach_setup;

int xna_ach_open(const xna_ach_setup* s);                 /* 1 = on. Every other call does nothing while off. */
void xna_ach_close(void);                                 /* writes what is pending */
int xna_ach_unlock(const char* key);                      /* 1 only when this call unlocked it; safe every frame */
int xna_ach_is_unlocked(const char* key);
int xna_ach_add_progress(const char* key, int amount);    /* list "target"; 1 when this call unlocked it */
int xna_ach_set_progress(const char* key, int value);     /* keeps the highest value */
int xna_ach_progress(const char* key);
void xna_ach_counts(int* earned, int* total, int* score);
void xna_ach_flush(void);                                 /* before the process exits */

/* The XNA Games Collection's signed-in profile, for a game's own saves (usable without xna_ach_open): writes
 * "<root>/profiles/pN" (saves go in <that>/saves/<game id>/) and returns 1; 0 = default profile, keep the standalone save paths.
 * root NULL = "ux0:data/xcc". Use it only in the collection build. */
int xna_collection_profile_dir(const char* root, char* out, int out_size);

/* The "Achievement unlocked" popup, drawn by this library into a bitmap so the game only draws one textured quad.
 * Call once per frame. NULL = nothing to show (also while a new popup is being drawn on a worker thread: it appears a frame or
 * more after the unlock). Pixels are RGBA8, straight alpha, w*h*4 bytes, valid until the next call.
 * x, y: top-left on a 960x544 screen. alpha: 0..1, multiply the quad by it. serial changes when the pixels change (re-upload). */
const unsigned char* xna_ach_popup(float dt_seconds, int* w, int* h, int* x, int* y, float* alpha, int* serial);

#ifdef __cplusplus
}
#endif
#endif
