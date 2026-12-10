// Port of vita/tools/convert360/vita_glyphs.py (card K12): neutral 64x64 Vita button symbols drawn from simple shapes,
// added to the native pack as textures/vita glyphs/<name>.png (white, alpha = 3x3 supersampled coverage).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace x360conv {

extern const char* const kVitaGlyphNames[14];
const int kVitaGlyphSize = 64;
// RGBA 64x64, byte-equal to vita_glyphs.render(name). False for an unknown name.
bool RenderVitaGlyph(const std::string& name, std::vector<uint8_t>* rgba);

}  // namespace x360conv
