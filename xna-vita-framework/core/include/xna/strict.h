// FW: core. Runtime switch for exact XNA 4.0 results where the shim's older behaviour differs (found with tests/oracle).
#pragma once

namespace xna {
inline bool strict_xna = false;   // false = previous framework behaviour; true: Rectangle::Intersect, Curve tangents/segments/loops, SpriteFont::MeasureString match XNA 4.0
}
