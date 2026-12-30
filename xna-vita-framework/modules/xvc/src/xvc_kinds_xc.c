// FW: every built-in kind, in the order xna_convert tries them. Naming this table links all decoders.
#include <stddef.h>
#include "xvc.h"

const XvcKind* const xvc_kinds_xc[] = { &xvc_kind_texture, &xvc_kind_sound, &xvc_kind_font, &xvc_kind_model, &xvc_kind_anim,
                                        &xvc_kind_sheet, &xvc_kind_song, &xvc_kind_xact, NULL };
