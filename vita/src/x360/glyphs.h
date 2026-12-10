// Button prompt glyphs (card K12): the 360 code's 16 Xbox prompts, drawn either as the original Xbox texture or as a
// generated Vita symbol ("vita glyphs/<name>", see vita/tools/convert360/vita_glyphs.py). Default = Vita.
#pragma once
#include <string>

namespace xna { class ContentManager; class Texture2D; }

namespace x360 {

// Same order as Minor.buttonImages / ControllerButtons in the 360 code.
enum PromptButton {
    PB_BumperLeft, PB_BumperRight, PB_A, PB_B, PB_Start, PB_Back, PB_X, PB_Y,
    PB_DPadUp, PB_DPadDown, PB_DPadLeft, PB_DPadRight, PB_StickLeft, PB_StickRight, PB_TriggerLeft, PB_TriggerRight,
    PB_Count
};

enum GlyphStyle { GlyphVita = 0, GlyphXbox = 1 };

// Option string: "xbox" -> Xbox, anything else/null -> Vita. The test-switch file (e.g. <dataDir>/switch_glyph_xbox)
// forces Xbox when it exists, so one build covers both A/B runs.
GlyphStyle ResolveGlyphStyle(const char* option, const std::string& switchFilePath);

// Content path of the glyph texture. Vita: LT/RT share the L/R sprites with the bumpers (the Vita has no triggers).
const char* GlyphPath(PromptButton b, GlyphStyle s);

// Texture for a prompt; falls back to the Xbox texture if the Vita sprite is not in the pack. nullptr only if both missing.
xna::Texture2D* LoadGlyph(xna::ContentManager& content, PromptButton b, GlyphStyle s);

// The 360's "LT + RT" combo (drill/lantern chord) as shown prompts: Xbox {LT,RT}, Vita {Select,L,R}. Returns the count.
int ComboLTRT(GlyphStyle s, PromptButton out[3]);

}  // namespace x360
