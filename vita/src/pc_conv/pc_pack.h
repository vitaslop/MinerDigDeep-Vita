// On-Vita PC (Steam) game converter: raw Miner Dig Deep game folder -> pack folder (card L2j4).
// C++ port of vita/tools/convert/convert_raw.py (+ convert.py / convert_ui.py cores). No exceptions, one texture decoded
// at a time (32-bit Vita). The caller owns out_dir (created if missing, never deleted here).
#ifndef PC_CONV_PC_PACK_H
#define PC_CONV_PC_PACK_H

#include <string>

typedef void (*ProgressCb)(const char* stage, int done, int total, void* user);

// game_dir = the install folder (one *_Data inside, UnityPlayer.dll beside it) or the *_Data folder itself.
// Returns false and fills *err (when non-NULL) on failure. cb may be NULL.
bool convert_pc_game(const char* game_dir, const char* out_dir, ProgressCb cb, void* user, std::string* err);

#endif
