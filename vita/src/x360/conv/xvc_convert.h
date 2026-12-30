// FW: first-boot conversion of the player's 360 package through the framework converter xvc (modules/xvc), producing the
// same "pack360-native-1" tree the old x360conv::ConvertPackage wrote. Replaces pack_native.{h,cpp}.
// Plain C++ over xvc.h: the host test (tests/x360_xvc) runs the same function.
#pragma once
#include <string>

namespace x360conv {

struct XvcConvStats { int textures = 0, fonts = 0, sounds = 0, data = 0; long long bytes_written = 0; };

struct XvcConvOptions {
    // done/total source files of the convert stage (called when the file changes, and once at the end with key "").
    void (*progress)(int done, int total, const char* key, void* user) = nullptr;
    int (*cancelled)(void* user) = nullptr;  // non-zero stops the job (reported as a failure)
    void* user = nullptr;
};

// The work tree goes to "<outDir>.work" (removed again); textures/ fonts/ sound/ data/ Resources/ are then moved into
// outDir and manifest.json last (rename), so its presence marks a finished conversion. false: err says why, no manifest.
bool ConvertPackageXvc(const std::string& package, const std::string& outDir, const XvcConvOptions& opt,
                       XvcConvStats* stats, std::string* err);

}  // namespace x360conv
