// First-boot converter: the player's 360 STFS package -> the native pack (same layout and bytes as
// `pack360.py --native`, except sounds: see SoundMode). Pure C++ + zlib; no Python, no PC step.
#pragma once
#include <string>

namespace x360conv {

enum class SoundMode {
    XmaRiff,   // sound/<name>.xma = RIFF/XMA2 (decode.py xma2_riff), decoded at load time / by a later step
    PcmWav,    // sound/<name>.wav = s16 PCM at the source rate (needs the XMA2 decoder, MDD_HAVE_FFMPEG_XMA)
};

struct ConvOptions {
    int png_level = 9;                 // 9 = byte-equal with pack360.py; 1..6 = same pixels, faster deflate
    SoundMode sound = SoundMode::XmaRiff;
    // Manifest fields for sounds. Defaults describe the files written; the host test sets "ogg" + 44100 to compare
    // manifest.json byte for byte with pack360.py --native (which writes 44.1 kHz Vorbis).
    std::string manifest_sound_ext;    // "" = extension of the written file
    int manifest_rate = 0;             // 0 = the source rate
    // Progress for the first-boot screen: done/total XNB files (called before each file and once at the end).
    void (*progress)(int done, int total, const char* key, void* user) = nullptr;
    void* user = nullptr;
};

struct ConvStats { int textures = 0, fonts = 0, sounds = 0, data = 0; long long bytes_written = 0; };

// out_dir is created if needed (existing files are overwritten). manifest.json is written last (via a .tmp + rename),
// so its presence means the conversion finished.
bool ConvertPackage(const std::string& package_path, const std::string& out_dir, const ConvOptions& opt,
                    ConvStats* stats, std::string* err);

}  // namespace x360conv
