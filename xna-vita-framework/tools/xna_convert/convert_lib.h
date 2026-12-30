// FW: content converter as a function, for conversion on the device (origin: tools/xna_convert/convert_main.c)
// Build the *.c files of this folder (not effect_dump.c) with -DXNA_CONVERT_NO_MAIN; needs zlib and libavcodec/libavutil.
// On the Vita: libavcodec.a + libavutil.a with decoders xma1,xma2,wmapro,wmav2 (xna-games-collection/ffmpeg_vita/build.sh, LGPL).
// Songs come out as .wav and are listed in <dst>/songs.txt: encoding them is the caller's step (convert.sh uses ffmpeg).
#ifndef XNA_CONVERT_LIB_H
#define XNA_CONVERT_LIB_H
#ifdef __cplusplus
extern "C" {
#endif

/* called before each input file, then once for the XACT banks; done counts from 0, total = files under src */
typedef void (*XcProgress)(void *user, const char *path, int done, int total);

/* Converts the tree src into dst. 0 = ok; 1 = a conversion failed (or, with strict, output was silently lost);
 * 2 = cannot write under dst. progress may be NULL. Not thread safe: one conversion at a time. */
int xna_convert_dir(const char *src, const char *dst, int strict, XcProgress progress, void *user);

/* default 0: .wma songs become .wav. 1: they are copied unchanged and not listed in songs.txt (the game must call
 * xna::vita::wma_music_install(), see engine/vita/xwav2/vita_wma_music.h). Set it before xna_convert_dir. */
extern int xc_keep_wma;

#ifdef __cplusplus
}
#endif
#endif
