// World generation layer tables (decomp Granite/MineLayers.cs, FetchTile / FetchTileOriginal) as data.
// Order matters: the first layer whose depth test passes is used, then its first matching rule; no match -> Dirt (2).
// Thresholds are compared as (double)(float)NextDouble() like the original; dead rules (e.g. 0.021 after 0.0265)
// and the unreachable second "y < 200" layer of the original table are kept as they are.
#include "mine_layers.h"

namespace mdd {

namespace {
enum Op { LT, LE, CAVES_GE };
struct Rule { Op op; double threshold; uint8_t tile; };
struct Layer { bool lessOrEqual; int yLimit; const Rule* rules; int count; };

static const Rule kLayers_0[] = {{LE, 0.1, 128}, {LT, 0.15, 129}, {LT, 0.21, 130}, {LT, 0.24, 4}};
static const Rule kLayers_1[] = {{LT, 0.0025, 132}, {LT, 0.05, 130}, {LT, 0.07, 131}, {LT, 0.08, 4}, {LT, 0.13, 6}, {CAVES_GE, 0.998, 67}};
static const Rule kLayers_2[] = {{LT, 0.0035, 132}, {LT, 0.04, 130}, {LT, 0.06, 131}, {LT, 0.1, 4}, {LT, 0.15, 6}, {LT, 0.158, 133}};
static const Rule kLayers_3[] = {{LT, 0.0045, 132}, {LT, 0.015, 134}, {LT, 0.03, 131}, {LT, 0.05, 4}, {LT, 0.1, 6}, {LT, 0.11, 133}, {LT, 0.14, 130}, {LT, 0.142, 64}};
static const Rule kLayers_4[] = {{LT, 0.0025, 136}, {LT, 0.015, 134}, {LT, 0.02, 138}, {LT, 0.023, 4}, {LT, 0.075, 6}, {LT, 0.078, 135}, {LT, 0.085, 130}, {LT, 0.09, 131}, {LT, 0.091, 64}};
static const Rule kLayers_5[] = {{LT, 0.0035, 136}, {LT, 0.01, 138}, {LT, 0.02, 4}, {LT, 0.04, 6}, {LT, 0.05, 135}, {LT, 0.055, 137}, {LT, 0.075, 130}, {LT, 0.085, 131}, {LT, 0.1, 134}, {LT, 0.102, 65}, {CAVES_GE, 0.998, 67}};
static const Rule kLayers_6[] = {{LT, 0.005, 140}, {LT, 0.025, 138}, {LT, 0.035, 137}, {LT, 0.036, 139}, {LT, 0.06, 6}, {LT, 0.0608, 135}, {LT, 0.065, 130}, {LT, 0.07, 131}, {LT, 0.09, 134}};
static const Rule kLayers_7[] = {{LT, 0.02, 140}, {LT, 0.0245, 137}, {LT, 0.0265, 139}, {LT, 0.021, 4}, {LT, 0.058, 6}, {LT, 0.063, 138}, {LT, 0.073, 131}, {LT, 0.083, 134}, {LT, 0.086, 65}};
static const Rule kLayers_8[] = {{LT, 0.004, 143}, {LT, 0.014, 142}, {LT, 0.14, 6}, {LT, 0.15, 138}, {LT, 0.16, 140}, {LT, 0.17, 134}, {LT, 0.171, 64}, {CAVES_GE, 0.999, 67}};
static const Rule kLayers_9[] = {{LT, 0.004, 143}, {LT, 0.014, 142}, {LT, 0.14, 6}, {LT, 0.15, 138}, {LT, 0.16, 140}, {LT, 0.17, 134}, {LT, 0.175, 144}, {LT, 0.176, 64}};
static const Rule kLayers_10[] = {{LT, 0.004, 143}, {LT, 0.014, 142}, {LT, 0.14, 6}, {LT, 0.15, 138}, {LT, 0.16, 140}, {LT, 0.17, 134}, {LT, 0.18, 144}, {LT, 0.185, 145}, {LT, 0.187, 65}, {CAVES_GE, 0.998, 67}};
static const Rule kLayers_11[] = {{LT, 0.004, 143}, {LT, 0.014, 142}, {LT, 0.14, 6}, {LT, 0.16, 134}, {LT, 0.17, 144}, {LT, 0.18, 145}, {LT, 0.183, 146}, {LT, 0.1831, 65}, {CAVES_GE, 0.996, 67}};
static const Rule kLayers_12[] = {{LT, 0.014, 142}, {LT, 0.14, 6}, {LT, 0.16, 138}, {LT, 0.163, 144}, {LT, 0.18, 145}, {LT, 0.183, 146}, {LT, 0.1831, 65}};
static const Rule kLayers_13[] = {{LT, 0.014, 142}, {LT, 0.14, 6}, {LT, 0.16, 138}, {LT, 0.163, 144}, {LT, 0.18, 145}, {LT, 0.189, 146}, {LT, 0.192, 147}, {LT, 0.1921, 65}};
static const Rule kLayers_14[] = {{LT, 0.14, 6}, {LT, 0.16, 138}, {LT, 0.163, 144}, {LT, 0.165, 145}, {LT, 0.17, 146}, {LT, 0.175, 147}, {LT, 0.1751, 65}, {CAVES_GE, 0.996, 67}};
static const Rule kLayers_15[] = {{LT, 0.14, 6}, {LT, 0.16, 138}, {LT, 0.163, 148}, {LT, 0.165, 145}, {LT, 0.17, 146}, {LT, 0.175, 147}, {LT, 0.1751, 65}};
static const Rule kLayers_16[] = {{LT, 0.14, 6}, {LT, 0.183, 148}, {LT, 0.195, 147}};
static const Layer kLayers[] = {
    {true, 16, kLayers_0, 4},
    {false, 100, kLayers_1, 6},
    {false, 170, kLayers_2, 6},
    {false, 200, kLayers_3, 8},
    {false, 300, kLayers_4, 9},
    {false, 400, kLayers_5, 11},
    {false, 500, kLayers_6, 9},
    {false, 600, kLayers_7, 9},
    {false, 700, kLayers_8, 8},
    {false, 800, kLayers_9, 8},
    {false, 900, kLayers_10, 10},
    {false, 1000, kLayers_11, 9},
    {false, 1100, kLayers_12, 7},
    {false, 1200, kLayers_13, 8},
    {false, 1300, kLayers_14, 8},
    {false, 1400, kLayers_15, 7},
    {false, 1500, kLayers_16, 3},
};
static const Rule kLayersOriginal_0[] = {{LT, 0.0025, 132}, {LT, 0.05, 130}, {LT, 0.07, 131}, {LT, 0.08, 4}, {LT, 0.13, 6}};
static const Rule kLayersOriginal_1[] = {{LT, 0.0035, 132}, {LT, 0.04, 130}, {LT, 0.06, 131}, {LT, 0.1, 4}, {LT, 0.15, 6}, {LT, 0.158, 133}};
static const Rule kLayersOriginal_2[] = {{LT, 0.0045, 132}, {LT, 0.015, 134}, {LT, 0.03, 131}, {LT, 0.05, 4}, {LT, 0.1, 6}, {LT, 0.11, 133}, {LT, 0.14, 130}, {LT, 0.142, 64}};
static const Rule kLayersOriginal_3[] = {{LT, 0.0025, 136}, {LT, 0.015, 134}, {LT, 0.02, 138}, {LT, 0.023, 4}, {LT, 0.075, 6}, {LT, 0.078, 135}, {LT, 0.085, 130}, {LT, 0.09, 131}, {LT, 0.091, 64}};
static const Rule kLayersOriginal_4[] = {{LT, 0.0035, 136}, {LT, 0.01, 138}, {LT, 0.02, 4}, {LT, 0.04, 6}, {LT, 0.05, 135}, {LT, 0.055, 137}, {LT, 0.075, 130}, {LT, 0.085, 131}, {LT, 0.1, 134}, {LT, 0.102, 65}};
static const Rule kLayersOriginal_5[] = {{LT, 0.005, 140}, {LT, 0.025, 138}, {LT, 0.035, 137}, {LT, 0.036, 139}, {LT, 0.06, 6}, {LT, 0.0608, 135}, {LT, 0.065, 130}, {LT, 0.07, 131}, {LT, 0.09, 134}};
static const Rule kLayersOriginal_6[] = {{LT, 0.02, 140}, {LT, 0.0245, 137}, {LT, 0.0265, 139}, {LT, 0.021, 4}, {LT, 0.058, 6}, {LT, 0.063, 138}, {LT, 0.073, 131}, {LT, 0.083, 134}, {LT, 0.086, 65}};
static const Rule kLayersOriginal_7[] = {{LT, 0.004, 143}, {LT, 0.014, 142}, {LT, 0.14, 6}, {LT, 0.15, 138}, {LT, 0.16, 140}, {LT, 0.17, 134}, {LT, 0.171, 64}};
static const Rule kLayersOriginal_8[] = {{LT, 0.004, 143}, {LT, 0.014, 142}, {LT, 0.14, 6}, {LT, 0.15, 138}, {LT, 0.16, 140}, {LT, 0.17, 134}, {LT, 0.175, 144}, {LT, 0.176, 64}};
static const Rule kLayersOriginal_9[] = {{LT, 0.004, 143}, {LT, 0.014, 142}, {LT, 0.14, 6}, {LT, 0.15, 138}, {LT, 0.16, 140}, {LT, 0.17, 134}, {LT, 0.18, 144}, {LT, 0.185, 145}, {LT, 0.187, 65}};
static const Rule kLayersOriginal_10[] = {{LT, 0.004, 143}, {LT, 0.014, 142}, {LT, 0.14, 6}, {LT, 0.16, 134}, {LT, 0.17, 144}, {LT, 0.18, 145}, {LT, 0.183, 146}, {LT, 0.1831, 65}};
static const Rule kLayersOriginal_11[] = {{LT, 0.014, 142}, {LT, 0.14, 6}, {LT, 0.16, 138}, {LT, 0.163, 144}, {LT, 0.18, 145}, {LT, 0.183, 146}, {LT, 0.1831, 65}};
static const Rule kLayersOriginal_12[] = {{LT, 0.014, 142}, {LT, 0.14, 6}, {LT, 0.16, 138}, {LT, 0.163, 144}, {LT, 0.18, 145}, {LT, 0.189, 146}, {LT, 0.192, 147}, {LT, 0.1921, 65}};
static const Rule kLayersOriginal_13[] = {{LT, 0.14, 6}, {LT, 0.16, 138}, {LT, 0.163, 144}, {LT, 0.165, 145}, {LT, 0.17, 146}, {LT, 0.175, 147}, {LT, 0.1751, 65}};
static const Rule kLayersOriginal_14[] = {{LT, 0.14, 6}, {LT, 0.16, 138}, {LT, 0.163, 148}, {LT, 0.165, 145}, {LT, 0.17, 146}, {LT, 0.175, 147}, {LT, 0.1751, 65}};
static const Rule kLayersOriginal_15[] = {{LT, 0.14, 6}, {LT, 0.183, 148}, {LT, 0.195, 147}};
static const Layer kLayersOriginal[] = {
    {false, 100, kLayersOriginal_0, 5},
    {false, 200, kLayersOriginal_1, 6},
    {false, 200, kLayersOriginal_2, 8},
    {false, 300, kLayersOriginal_3, 9},
    {false, 400, kLayersOriginal_4, 10},
    {false, 500, kLayersOriginal_5, 9},
    {false, 600, kLayersOriginal_6, 9},
    {false, 700, kLayersOriginal_7, 7},
    {false, 800, kLayersOriginal_8, 8},
    {false, 900, kLayersOriginal_9, 9},
    {false, 1000, kLayersOriginal_10, 8},
    {false, 1100, kLayersOriginal_11, 7},
    {false, 1200, kLayersOriginal_12, 8},
    {false, 1300, kLayersOriginal_13, 7},
    {false, 1400, kLayersOriginal_14, 7},
    {false, 1500, kLayersOriginal_15, 3},
};

uint8_t fetch(const Layer* layers, int nLayers, int y, float random, bool generateCaves) {
    y--;
    double r = (double)random;
    for (int i = 0; i < nLayers; i++) {
        const Layer& L = layers[i];
        if (L.lessOrEqual ? !(y <= L.yLimit) : !(y < L.yLimit)) continue;
        for (int k = 0; k < L.count; k++) {
            const Rule& R = L.rules[k];
            bool hit = R.op == LT ? r < R.threshold : R.op == LE ? r <= R.threshold : (generateCaves && r >= R.threshold);
            if (hit) return R.tile;
        }
        break;
    }
    return 2;
}
} // namespace

uint8_t mine_layers_fetch_tile(int y, float random, bool generateCaves) {
    return fetch(kLayers, (int)(sizeof kLayers / sizeof kLayers[0]), y, random, generateCaves);
}

uint8_t mine_layers_fetch_tile_original(int y, float random) {
    return fetch(kLayersOriginal, (int)(sizeof kLayersOriginal / sizeof kLayersOriginal[0]), y, random, false);
}

} // namespace mdd
