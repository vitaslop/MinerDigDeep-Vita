#include "x360/glyphs.h"
#include <cstdio>
#include <xna/content.h>
#include <xna/texture.h>

namespace x360 {

static const char* kXbox[PB_Count] = {
    "Controller Buttons/bumper_left", "Controller Buttons/bumper_right", "Controller Buttons/button_a",
    "Controller Buttons/button_b", "Controller Buttons/button_start", "Controller Buttons/button_back",
    "Controller Buttons/button_x", "Controller Buttons/button_y", "Controller Buttons/dpad_up",
    "Controller Buttons/dpad_down", "Controller Buttons/dpad_left", "Controller Buttons/dpad_right",
    "Controller Buttons/stick_left", "Controller Buttons/stick_right", "Controller Buttons/trigger_left",
    "Controller Buttons/trigger_right"};

static const char* kVita[PB_Count] = {
    "vita glyphs/l", "vita glyphs/r", "vita glyphs/cross", "vita glyphs/circle", "vita glyphs/start", "vita glyphs/select",
    "vita glyphs/square", "vita glyphs/triangle", "vita glyphs/dpad_up", "vita glyphs/dpad_down", "vita glyphs/dpad_left",
    "vita glyphs/dpad_right", "vita glyphs/stick_left", "vita glyphs/stick_right", "vita glyphs/l", "vita glyphs/r"};

GlyphStyle ResolveGlyphStyle(const char* option, const std::string& switchFilePath) {
    if (!switchFilePath.empty()) {
        if (FILE* f = std::fopen(switchFilePath.c_str(), "rb")) { std::fclose(f); return GlyphXbox; }
    }
    if (option && option[0] == 'x') return GlyphXbox;
    return GlyphVita;
}

const char* GlyphPath(PromptButton b, GlyphStyle s) {
    if ((int)b < 0 || (int)b >= PB_Count) return nullptr;
    return s == GlyphXbox ? kXbox[b] : kVita[b];
}

xna::Texture2D* LoadGlyph(xna::ContentManager& content, PromptButton b, GlyphStyle s) {
    const char* p = GlyphPath(b, s);
    if (!p) return nullptr;
    if (s == GlyphVita) {
        if (content.Exists(p)) return content.LoadTexture(p);
        p = kXbox[b];
    }
    return content.LoadTexture(p);
}

int ComboLTRT(GlyphStyle s, PromptButton out[3]) {
    if (s == GlyphXbox) { out[0] = PB_TriggerLeft; out[1] = PB_TriggerRight; return 2; }
    out[0] = PB_Back; out[1] = PB_BumperLeft; out[2] = PB_BumperRight;
    return 3;
}

}  // namespace x360
