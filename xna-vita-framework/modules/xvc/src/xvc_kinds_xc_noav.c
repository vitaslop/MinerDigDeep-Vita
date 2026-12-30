// FW: FW-XVC-LIB-ENTRY. xvc_kinds_xc without the kinds that need libavcodec (sound, song, xact): songs and sounds are
// copied as they are. Own file so naming it never links those kinds (or libav). Used with XVC_PORT_NO_AV.
#include <stddef.h>
#include "xvc.h"

const XvcKind* const xvc_kinds_xc_noav[] = { &xvc_kind_texture, &xvc_kind_font, &xvc_kind_model, &xvc_kind_anim,
                                             &xvc_kind_sheet, NULL };
