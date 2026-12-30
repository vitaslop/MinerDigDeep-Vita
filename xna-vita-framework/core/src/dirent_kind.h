// FW: storage (origin: FW-PASS-N6). File or folder from the directory entry itself, so a listing needs no stat per entry.
#pragma once
#include <dirent.h>
#include <sys/stat.h>

namespace xna {

enum class EntryKind { Unknown, File, Dir };  // Unknown: ask stat

// st_mode as sceIoDread fills it. Not newlib's S_IF* values: Sony's "regular file" is newlib's "character device", so S_ISREG is wrong here.
constexpr EntryKind EntryKindOfSceMode(unsigned mode) {
    return (mode & 0xF000u) == 0x2000u ? EntryKind::File : (mode & 0xF000u) == 0x1000u ? EntryKind::Dir : EntryKind::Unknown;
}

inline EntryKind EntryKindOf(const dirent& e) {
#if defined(__vita__)
    // newlib's readdir hands sceIoDread's record out unchanged; its stat() tests the same bits of the same field
    static_assert(SCE_S_IFMT == 0xF000 && SCE_S_IFREG == 0x2000 && SCE_S_IFDIR == 0x1000, "SceIoStat mode bits");
    return EntryKindOfSceMode((unsigned)e.d_stat.st_mode);
#elif defined(DT_REG) && defined(DT_DIR)
    return e.d_type == DT_REG ? EntryKind::File : e.d_type == DT_DIR ? EntryKind::Dir : EntryKind::Unknown;  // links: stat follows them
#else
    (void)e;
    return EntryKind::Unknown;
#endif
}

}  // namespace xna
