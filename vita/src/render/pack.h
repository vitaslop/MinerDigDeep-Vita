// Asset pack loader (format: vita/tools/convert/convert.py docstring): sprites.json index + atlas_N.png.
// No GL here, so it also compiles on the host (PNG decoding needs libpng: define MDD_HAVE_PNG).
#pragma once
#include <stdint.h>
#include <string>
#include <vector>
#include <map>

namespace mdd_render {

struct AtlasInfo { std::string file; int w, h; };

// x,y,w,h: top-left pixel rect inside the atlas. pivot: 0..1 of the rect, y from the BOTTOM (Unity).
struct SpriteInfo {
    std::string name;
    int atlas, x, y, w, h;
    float pivotX, pivotY, ppu, offX, offY;
    float border[4];  // 9-slice borders in pixels: left, bottom, right, top (Unity m_Border)
};

struct Image { int w = 0, h = 0; std::vector<uint8_t> rgba; };

struct Pack {
    std::string dir;  // with trailing slash
    std::vector<AtlasInfo> atlases;
    std::vector<SpriteInfo> sprites;
    std::map<std::string, int> byName;

    // Parses <dir>/sprites.json. Returns false and fills *err on failure.
    bool load_index(const char* packDir, std::string* err);
    // Sprite id by name, -1 if absent.
    int find(const char* name) const;
};

// Parses the sprites.json text (split out for host tests).
bool parse_index(const std::string& json, Pack* out, std::string* err);

// Decodes an 8/16-bit PNG of any colour type to RGBA8. Needs MDD_HAVE_PNG, else returns false.
bool load_png(const char* path, Image* out, std::string* err);

} // namespace mdd_render
