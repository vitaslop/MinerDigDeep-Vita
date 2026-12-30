// FW: the Ogg Vorbis encoder shared by xvc_kind_song_ogg.c and xvc_xact_ogg.c (needs libvorbisenc). A header with a static
// function: only a file that includes it needs the vorbis headers and libraries, so no source list has to name a new file.
#ifndef XVC_OGG_ENC_H
#define XVC_OGG_ENC_H
#include <stdint.h>
#include <stdio.h>
#include <vorbis/vorbisenc.h>

#define XVC_OGG_CHUNK 1024
#define XVC_OGG_QUALITY 0.5f /* as tools/xna_convert/convert.sh (-q 5) */

/* up to `frames` frames of interleaved PCM16 (at most XVC_OGG_CHUNK); 0 or less = end of the input */
typedef int (*XvcOggRead)(void* user, int16_t* pcm, int frames);

static int xvc_ogg_page(FILE* f, const ogg_page* pg) {
    return fwrite(pg->header, 1, (size_t)pg->header_len, f) == (size_t)pg->header_len &&
           fwrite(pg->body, 1, (size_t)pg->body_len, f) == (size_t)pg->body_len;
}

/* channels 1 or 2. tags: NULL, or "NAME=value" comments ending with NULL. 0 = written, -1 = write or encoder error;
 * *frames = PCM frames encoded. The same input gives the same bytes. */
static int xvc_ogg_encode(XvcOggRead rd, void* user, int channels, int rate, const char* const* tags, FILE* f, uint64_t* frames) {
    vorbis_info vi;
    vorbis_comment vc;
    vorbis_dsp_state vd;
    vorbis_block vb;
    ogg_stream_state os;
    ogg_page pg;
    ogg_packet op, comm, code;
    int rc = -1;
    *frames = 0;
    vorbis_info_init(&vi);
    if (vorbis_encode_init_vbr(&vi, channels, rate, XVC_OGG_QUALITY)) { vorbis_info_clear(&vi); return -1; }
    vorbis_comment_init(&vc);
    for (; tags && *tags; tags++) vorbis_comment_add(&vc, *tags);
    vorbis_analysis_init(&vd, &vi);
    vorbis_block_init(&vd, &vb);
    ogg_stream_init(&os, 1); /* a fixed serial: the same input gives the same bytes */
    vorbis_analysis_headerout(&vd, &vc, &op, &comm, &code);
    ogg_stream_packetin(&os, &op);
    ogg_stream_packetin(&os, &comm);
    ogg_stream_packetin(&os, &code);
    while (ogg_stream_flush(&os, &pg))
        if (!xvc_ogg_page(f, &pg)) goto done;
    for (;;) {
        int16_t pcm[XVC_OGG_CHUNK * 2];
        int n = rd(user, pcm, XVC_OGG_CHUNK);
        if (n > 0) {
            float** b = vorbis_analysis_buffer(&vd, n);
            for (int i = 0; i < n; i++)
                for (int k = 0; k < channels; k++) b[k][i] = pcm[i * channels + k] / 32768.0f;
            *frames += (uint64_t)n;
        } else
            n = 0; /* 0 samples = end of stream */
        vorbis_analysis_wrote(&vd, n);
        while (vorbis_analysis_blockout(&vd, &vb) == 1) {
            vorbis_analysis(&vb, NULL);
            vorbis_bitrate_addblock(&vb);
            while (vorbis_bitrate_flushpacket(&vd, &op)) {
                ogg_stream_packetin(&os, &op);
                while (ogg_stream_pageout(&os, &pg))
                    if (!xvc_ogg_page(f, &pg)) goto done;
            }
        }
        if (!n) break;
    }
    while (ogg_stream_flush(&os, &pg))
        if (!xvc_ogg_page(f, &pg)) goto done;
    rc = 0;
done:
    ogg_stream_clear(&os);
    vorbis_block_clear(&vb);
    vorbis_dsp_clear(&vd);
    vorbis_comment_clear(&vc);
    vorbis_info_clear(&vi);
    return rc;
}
#endif
