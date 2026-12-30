/* FW: link stub for xvc_kind_sound.c. The game runs xvc with xma_passthrough (sounds stay .xma, decoded at runtime by the
 * game's own third_party/xma), so xvc never calls the libavcodec PCM path of tools/xna_convert/sfx.c. These definitions only
 * satisfy the linker (sfx.c needs the avcodec API, which would clash with third_party/xma); they fail if ever reached. */
#include "sfx.h"

int sfx_xnb_to_wav(const char* xnbPath, const char* wavPath, SfxInfo* info) {
    (void)xnbPath; (void)wavPath; (void)info;
    return SFX_ERR_UNSUPPORTED;
}

int sfx_xma2_to_wav(const uint8_t* fmt52, const uint8_t* data, size_t len, uint32_t max_samples, const char* wavPath,
                    SfxInfo* info) {
    (void)fmt52; (void)data; (void)len; (void)max_samples; (void)wavPath; (void)info;
    return SFX_ERR_UNSUPPORTED;
}

void sfx_warm(void) {}

const char* sfx_strerror(int code) {
    return code == SFX_ERR_UNSUPPORTED ? "PCM decode not built in (xma passthrough only)" : "sound conversion error";
}
