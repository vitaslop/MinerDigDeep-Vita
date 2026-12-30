// FW: achievements (origin: framework). Skin folder for the achievement pop-up and list: pictures, fonts, sound, layout and keyframes
// read from skin.txt (docs/ACHIEVEMENTS_360.md "Skin folder"). Reader, timeline and layout only, plain C++ without Backend, shared by
// AchievementsUI and the C library. Build() gives textured quads in back buffer pixels; the caller draws them.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace xna {

struct AchSkinPicture {
    int w = 0, h = 0;
    std::vector<uint8_t> rgba;  // straight alpha, top row first
};

enum { kAchSkinIcon = -1 };  // AchSkinQuad::sheet of an image that names {icon}: the achievement's own picture

struct AchSkinQuad {
    int sheet = 0;              // index for Sheet(), or kAchSkinIcon
    int row = -1;               // list row it belongs to (index into Build's rows), -1 = none
    float x[4], y[4];           // top left, top right, bottom right, bottom left before rotation
    float u0, v0, u1, v1;       // 0..1 on the sheet
    uint32_t rgba = 0;          // R | G << 8 | B << 16 | A << 24
};

// What the {fields} of a text and the words of "when" stand for.
struct AchSkinFields {
    enum { Normal = 1, Locked = 2, Secret = 4 };  // 8 is taken by "selected"
    enum { NoPicture = 16, Above = 32, Below = 64, Empty = 128 };  // beside those: earned without a picture; more entries above / below; no entries
    std::string name, score, description, date, earned, total, title, line, gamerscore, gamertotal;
    int state = 0;  // one of the first line, 0 = no achievement; the second line's are added
    void SetTotals(int earnedCount, int count, int points, int allPoints) {
        earned = std::to_string(earnedCount);
        total = std::to_string(count);
        gamerscore = std::to_string(points);
        gamertotal = std::to_string(allPoints);
    }
};

// What the console's files (dashboard 17559) do not say. ESTIMATE = chosen by us, not measured; a line in skin.txt replaces each of them.
const int kAchSkinFps = 60;                                // ESTIMATE: key frames per second ("fps")
const int kAchSkinHoldLoops = 2;                           // ESTIMATE: rounds of the pop-up's loop when "loop" names no count
const float kAchSkinAnchorX = 0, kAchSkinAnchorY = 0;      // ESTIMATE: pop-up moved from its place in the scene when "anchor" is missing

class AchSkin {
public:
    enum Scene { Popup, List };

    // The one place that decides which skin is wanted, for both routes: the named folder, else "<root>/ach360/<era>" where <era> is
    // the first line of "<root>/ach360/active.txt" (letters, digits, - _; missing or bad = "default"). "" = no skin wanted: nothing
    // named and no default folder with a skin.txt. A named skin that is missing is still returned, so Load can say so.
    static std::string Folder(const std::string& named, const std::string& root);

    // Reads and decodes everything. false = nothing loaded, *error says why (one line). popupOnly: a list scene written after the pop-up is
    // passed over with its sheets and fonts.
    bool Load(const std::string& dir, std::string* error, bool popupOnly = false);
    void Clear();
    void DropPixels();  // after the upload
    void DropSound();

    bool Has(Scene s) const { return scenes_[s].present; }
    const std::string& Notes() const { return notes_; }  // ignored unknown keys, "" = none

    int SheetCount() const { return (int)sheets_.size(); }
    const AchSkinPicture& Sheet(int i) const { return sheets_[(size_t)i]; }
    bool UsesIcon() const { return usesIcon_; }

    const std::vector<int16_t>& Sound() const { return pcm_; }  // interleaved, empty = none
    int SoundChannels() const { return channels_; }
    int SoundRate() const { return rate_; }

    int RowCount() const { return scenes_[List].rows; }  // 0 = the list has no row template
    int Columns() const { return scenes_[List].cols; }   // 1 = a plain list ("row"), more = "grid"
    // One step of the selection in a list of count entries shown columns x rows: dx, dy entries, pages screens. Stops at the edges, keeps
    // the column where it can, scrolls by whole rows; with one column dx does nothing. All 0 = only puts the values in range.
    static void Move(int columns, int rows, int count, int dx, int dy, int pages, int* selected, int* first);
    float PopupSeconds() const;  // whole life, loop included
    float StillSeconds() const;  // the moment a still picture of the pop-up shows: mark "still", else half way
    double FrameAt(Scene s, double seconds) const;  // the keyframe time shown after that many seconds

    // position: NotificationPosition as an int (pop-up only). rows: what the visible list rows show; selected: index into them, -1 = none.
    void Build(Scene s, double seconds, float screenW, float screenH, int position, const AchSkinFields& fields,
               const AchSkinFields* rows, int rowCount, int selected, std::vector<AchSkinQuad>* out) const;
    static bool Bounds(const std::vector<AchSkinQuad>& q, float* x, float* y, float* w, float* h);  // false = empty

    // The eased way from 0 to 1 (easeIn, easeOut -100..100, scale 0..100); 0 and 1 stay exact.
    static float Ease(float t, float easeIn, float easeOut, float scale);

private:
    enum Property { Position, Scale, Rotation, Turn, Opacity, Colour, Show, kProperties };
    enum Kind { Group, Image, Text };
    enum Easing { Linear, Step, Eased };
    struct Key {
        int frame = 0;
        float v[2] = {0, 0};
        uint32_t colour = 0;
        int easing = Linear;
        float easeIn = 0, easeOut = 0, easeScale = 0;
    };
    struct Element {
        std::string id, text;
        int kind = Group, parent = -1, source = 0, align = 0;  // source: sheet or font
        float sx = 0, sy = 0, sw = 0, sh = 0, x = 0, y = 0, w = 0, h = 0, size = 0, pivotX = 0, pivotY = 0;
        uint32_t colour = 0xFFFFFFFFu;  // 0xAARRGGBB
        int edgeV = 1, edgeH = 1, when = 0;
        bool fill = false, inRow = false, clip = false;
        std::vector<int> fitTo;      // texts whose widest line, times fitX / fitW, moves / widens this element
        float fitX = 0, fitW = 0;
        std::vector<Key> keys[kProperties];
    };
    struct Mark { std::string name; int frame; };
    struct Anchor { bool set = false; float x = kAchSkinAnchorX, y = kAchSkinAnchorY; };
    struct SceneData {
        bool present = false;
        std::vector<Element> elements;
        std::vector<Mark> marks;
        Anchor anchors[9];
        int end = 0, loopFrom = 0, loopTo = 0, loopCount = 1;  // loopTo 0 = no loop; loopCount 0 = for ever
        int row = -1, rows = 0, cols = 1;
        float rowStep = 0, colStep = 0;
        float width = 1280, height = 720;
    };
    struct Glyph { int cp; float x, y, w, h, xo, yo, adv; };
    struct Font {
        std::string name;
        int sheet = 0;
        float size = 0, line = 0;
        std::vector<Glyph> glyphs;  // sorted by cp
    };
    struct Matrix { float a = 1, b = 0, c = 0, d = 1, x = 0, y = 0, opacity = 1; bool show = true, cut = false; float cx0 = 0, cy0 = 0, cx1 = 0, cy1 = 0; };
    struct Parser;

    static const Key* Find(const std::vector<Key>& k, double frame, float* t);
    static void Value(const std::vector<Key>& k, double frame, float* v, int n);
    static uint32_t ColourAt(const std::vector<Key>& k, double frame);
    static Matrix Place(const Element& e, const Matrix& parent, double frame, float dx, float dy);
    static const Glyph* FindGlyph(const Font& f, int cp);
    static float Width(const Font& f, const std::string& s);
    static std::string Fit(const Font& f, const std::string& s, float maxW);
    static void Emit(const Matrix& m, float x, float y, float w, float h, AchSkinQuad q, std::vector<AchSkinQuad>* out);
    std::vector<std::string> Lines(const Element& e, const AchSkinFields& f) const;
    float FitWidth(const SceneData& c, const Element& e, const AchSkinFields& f, float scale) const;
    void EmitElement(const Element& e, const Matrix& m, double frame, const AchSkinFields& f, int row, float wider, std::vector<AchSkinQuad>* out) const;
    void EmitText(const Element& e, const Matrix& m, uint32_t rgba, const AchSkinFields& f, int row, std::vector<AchSkinQuad>* out) const;

    int fps_ = kAchSkinFps;
    SceneData scenes_[2];
    std::vector<AchSkinPicture> sheets_;
    std::vector<std::string> sheetNames_;  // "" = a font's sheet
    std::vector<Font> fonts_;
    std::vector<int16_t> pcm_;
    int channels_ = 0, rate_ = 0;
    bool usesIcon_ = false;
    std::string notes_;
};

}  // namespace xna
