// First boot of the 360 game (card K18): find the player's STFS package in the data folder and convert it into
// pack360/native with the on-Vita converter (K13 x360conv::ConvertPackage), in stages for a progress screen.
// Plain C++ (no Vita calls) so the host test runs the same path; main360 supplies the clock, memory probe and screen.
#pragma once
#include <string>

namespace x360 {

// GAME: the package's file name as it comes off an Xbox 360 drive; players need not rename it.
static const char* const kPackageName360 = "246447906ABC96AE73DA27729287EDBC1531E4A958";

// Package lookup in dataDir (with or without a trailing '/'): kPackageName360, then "360.live", else the first file by
// name of 5..20 MB whose first 4 bytes are "LIVE", "CON " or "PIRS". "" = none.
std::string FindPackage360(const std::string& dataDir);

// True when <nativeDir>/manifest.json exists (ConvertPackage writes it last, so it marks a finished conversion).
bool NativePackPresent(const std::string& nativeDir);

enum { FB_StageRead = 1, FB_StageConvert = 2, FB_StageCheck = 3, FB_Stages = 3 };

struct FirstBootHooks {
    // stage 1..FB_Stages; done/total = converted files in stage 2 (0/0 otherwise); what = current file or stage name.
    void (*progress)(int stage, int done, int total, const char* what, void* user) = nullptr;
    void* user = nullptr;
    double (*now)() = nullptr;          // seconds (monotonic); null = no timing
    long long (*memUsed)() = nullptr;   // heap bytes in use now; sampled at every progress step for the peak
};

struct FirstBootResult {
    bool ok = false;
    double seconds = 0;
    long long peakBytes = 0, startBytes = 0;
    int textures = 0, fonts = 0, sounds = 0, data = 0;
    long long bytesWritten = 0;
    std::string err;
};

// Converts at PNG level 6 (same pixels as level 9, ~3x faster; K13), sounds stay RIFF/XMA2 (decoded by the .xma audio
// plugin). Then checks the manifest exists and every asset kind was produced.
bool RunFirstBoot(const std::string& package, const std::string& nativeDir, const FirstBootHooks& hooks,
                  FirstBootResult* out);

}  // namespace x360
