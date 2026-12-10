// Layout maths of the UI (host-testable): canvas scale (CanvasScalerCustom), Unity sliced-image geometry, automatic
// selectable navigation (Selectable.FindSelectable) and scroll-into-view.
#pragma once
#include <vector>

namespace mdd_ui {

struct Rect {
    float x = 0, y = 0, w = 0, h = 0;  // canvas units, y down
    Rect() {}
    Rect(float x_, float y_, float w_, float h_) : x(x_), y(y_), w(w_), h(h_) {}
    float cx() const { return x + w * 0.5f; }
    float cy() const { return y + h * 0.5f; }
    bool contains(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; }
};

// CanvasScalerCustom.HandleConstantPhysicalSize, ported exactly: scale = max(1, dpi/72) * min(content, maxContent),
// maxContent = CalculateMaxScaleForScreen(screen / dpi * 72) against MinimumScreenSizePoints 670x360.
// Vita: 5" 960x544 = 220 dpi, so maxContent = 0.49 < 1 and the scale is always 960/670 = 1.433 px per unit (the UI
// fills the 670-unit minimum width; the original's "Display size" slider then changes nothing, as on any small
// high-dpi screen). A smaller dpi argument is the setting for a larger-than-original UI.
struct CanvasScale {
    float pxPerUnit;      // screen px per canvas unit
    float unitsW, unitsH; // canvas size in units
};
const float VITA_DPI = 220.0f;
float canvas_max_content_scale(float screenW, float screenH, float dpi);
CanvasScale canvas_scale(float screenW, float screenH, float dpi, float contentScale);

// Unity Image.Type.Sliced: border (L,B,R,T in sprite px) drawn at border * refPPU / spritePPU / ppuMultiplier units,
// scaled down together when the rect is smaller than the two borders (Image.GetAdjustedBorders).
struct Slice9 {
    float x[4], y[4];     // quad edges in canvas units (x left->right, y top->bottom)
    float u[4], v[4];     // texture coordinates 0..1 inside the sprite rect (u left->right, v top->bottom)
};
// border: L, B, R, T as in sprites.json; refPPU = 75 (100 * 72 / 96, CanvasScalerCustom.HandleConstantPhysicalSize).
Slice9 slice9(const Rect& r, float spriteW, float spriteH, const float border[4], float spritePPU, float ppuMultiplier,
              float refPPU = 75.0f);

enum NavDir { NAV_UP, NAV_DOWN, NAV_LEFT, NAV_RIGHT };
// Selectable.FindSelectable: from the edge point of `from` in the direction, the candidate with the largest
// dot / sqrMagnitude whose centre lies ahead (dot > 0). -1 if none. `ok[i]` false = not selectable.
int nav_find(const std::vector<Rect>& rects, const std::vector<bool>& ok, int from, NavDir d);

// ShowSelectionInScrollView-like: new scroll offset so that [itemTop, itemTop+itemH) fits in a viewport of viewH
// (content coordinates; scroll = content y at the top of the viewport), clamped to [0, contentH - viewH].
float scroll_to_show(float scroll, float viewH, float contentH, float itemTop, float itemH);
// FW: ShowSelectionInScrollView.SnapTo: the item's centre in the middle of the view, clamped to the content
float scroll_to_centre(float viewH, float contentH, float itemTop, float itemH);

} // namespace mdd_ui
