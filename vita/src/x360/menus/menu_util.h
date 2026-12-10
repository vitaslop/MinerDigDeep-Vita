// Small helpers shared by the K11 in-game screens (null-safe sound and font calls, as the C# wraps Play in try/catch).
#pragma once
#include <string>
#include "x360/minor.h"

namespace x360 {

inline void menuPlay(const xna::SoundEffect* s, float vol = 1.0f, float pitch = 0.0f, float pan = 0.0f) {
    if (s) s->Play(vol, pitch, pan);
}

// spriteBatch.DrawString(Minor.guiFonts[Minor.getFontSize(size)], text, pos, colour)
inline void menuText(Minor& g, xna::SpriteBatch& sb, int size, const std::string& text, xna::Vector2 pos, xna::Color c) {
    const xna::SpriteFont* f = g.guiFonts[g.getFontSize(size)];
    if (f) sb.DrawString(f, text, pos, c);
}

inline std::string menuInt(int v) { return std::to_string(v); }  // ToString(CultureInfo.InvariantCulture)

}  // namespace x360
