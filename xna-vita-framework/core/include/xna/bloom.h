// FW: core (origin: XNA Bloom sample maths, written fresh; used by sample/hello's postfx stages)
// Stock bloom helpers for the built-in effects "bloom_extract", "gaussian_blur", "bloom_combine" (effect.h): the XNA sample's six presets and the
// gaussian tap table. Pass order: scene -> extract (BloomThreshold) -> blur horizontal -> blur vertical (both on the same half-size target) ->
// combine (SetTexture1(scene, false); BloomIntensity/BaseIntensity/BloomSaturation/BaseSaturation). Header only, no backend needed.
#pragma once
#include <cmath>
#include <vector>

namespace xna {

struct BloomSettings {
    float bloomThreshold, blurAmount, bloomIntensity, baseIntensity, bloomSaturation, baseSaturation;
    // XNA Bloom sample presets, in the sample's order.
    static BloomSettings Preset(int i) {
        static const BloomSettings p[6] = {{0.25f, 4.0f, 1.25f, 1.0f, 1.0f, 1.0f},   // Default
                                           {0.0f, 3.0f, 1.0f, 1.0f, 1.0f, 1.0f},     // Soft
                                           {0.5f, 8.0f, 2.0f, 1.0f, 0.0f, 1.0f},     // Desaturated
                                           {0.25f, 4.0f, 2.0f, 1.0f, 2.0f, 0.0f},    // Saturated
                                           {0.0f, 2.0f, 1.0f, 0.1f, 1.0f, 1.0f},     // Blurry
                                           {0.5f, 2.0f, 1.0f, 1.0f, 1.0f, 1.0f}};    // Subtle
        return p[(i < 0 || i > 5) ? 0 : i];
    }
};

// 15 taps like the sample: SampleWeights (15, sum 1) and SampleOffsets (30 floats, x,y per tap) for a blur along x (horizontal) or y of a
// target w x h pixels. Pairs of texels are fetched with one bilinear tap, so the offset is (i*2+1.5) texels.
inline void BloomBlurParams(int w, int h, bool horizontal, float blurAmount, std::vector<float>* offsets, std::vector<float>* weights) {
    offsets->assign(30, 0.0f);
    weights->assign(15, 0.0f);
    const float dx = horizontal ? 1.0f / (float)w : 0.0f, dy = horizontal ? 0.0f : 1.0f / (float)h;
    auto g = [blurAmount](float n) {
        return (float)((1.0 / std::sqrt(2.0 * 3.14159265358979323846 * blurAmount)) * std::exp(-(double)(n * n) / (2.0 * blurAmount * blurAmount)));
    };
    (*weights)[0] = g(0.0f);
    float total = (*weights)[0];
    for (int i = 0; i < 7; i++) {
        const float v = g((float)(i + 1)), o = (float)i * 2.0f + 1.5f;
        (*weights)[(size_t)i * 2 + 1] = (*weights)[(size_t)i * 2 + 2] = v;
        total += v * 2.0f;
        (*offsets)[((size_t)i * 2 + 1) * 2] = dx * o;       (*offsets)[((size_t)i * 2 + 1) * 2 + 1] = dy * o;
        (*offsets)[((size_t)i * 2 + 2) * 2] = -dx * o;      (*offsets)[((size_t)i * 2 + 2) * 2 + 1] = -dy * o;
    }
    for (float& v : *weights) v /= total;
}

}  // namespace xna
