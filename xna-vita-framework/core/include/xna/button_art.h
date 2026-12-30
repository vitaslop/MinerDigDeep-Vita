// FW: button art (origin: TMF B89, route A xna_sprite.cpp). One switch for on-screen button wording and pictures:
// Vita by default, the original Xbox 360 art as the option. Only what a game passes through these calls is changed.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace xna {
class Texture2D;

enum class ButtonStyle { Vita, Xbox };
void SetButtonStyle(ButtonStyle s);
ButtonStyle GetButtonStyle();

// The 360 face button; the Vita picture is the one in the same position (A Cross, B Circle, X Square, Y Triangle).
enum class FaceButton { A, B, X, Y };

// A dark disc with the coloured Vita symbol, RGBA8 with straight (not premultiplied) alpha as BlendMode::Alpha expects, w*h*4 bytes.
void VitaButtonPixels(FaceButton b, int w, int h, std::vector<uint8_t>& out);

// Overwrites a game's 360 button picture (an RGBA8 texture, at least 8x8) with the Vita one. False, texture untouched, when the
// style is Xbox or it is too small. To switch back at run time the game reloads its own picture.
bool ApplyButtonStyle(Texture2D& t, FaceButton b);

// "Press A" -> "Press Cross", "Left Trigger" -> "L button". The input unchanged when the style is Xbox. Measure and draw the result.
std::string ButtonText(const std::string& s);
}  // namespace xna
