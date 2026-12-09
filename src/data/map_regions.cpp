#include "data/map_regions.h"

#include <cstdint>
#include <cstdio>
#include <cstring>

namespace shades::data {
namespace {

struct MapRegion {
    const char* name;
    uint8_t     rank;    // 0 sub-neighbourhood, 1 neighbourhood, 2 city/rural, 3 district, 4 region, 5 water, 6 county, 7 state
    uint8_t     water;
    float       minX, maxX, minY, maxY;
    uint16_t    first, count;   // outline points in kPoints (x, y pairs)
};

const MapRegion kRegions[] = {
#define SHADES_MAP_REGION_ROWS
#include "data/map_regions.inc"
#undef SHADES_MAP_REGION_ROWS
};

const float kPoints[] = {
#define SHADES_MAP_REGION_POINTS
#include "data/map_regions.inc"
#undef SHADES_MAP_REGION_POINTS
};

constexpr int kRegionCount = static_cast<int>(sizeof(kRegions) / sizeof(kRegions[0]));
constexpr int kPointCount  = static_cast<int>(sizeof(kPoints) / sizeof(kPoints[0])) / 2;

bool inside(const MapRegion& r, float x, float y) {
    if (x < r.minX || x > r.maxX || y < r.minY || y > r.maxY) return false;
    if (r.first + r.count > kPointCount || r.count < 3) return false;
    const float* p = kPoints + static_cast<size_t>(r.first) * 2;
    bool in = false;
    for (int i = 0, j = r.count - 1; i < r.count; j = i++) {
        const float xi = p[i * 2], yi = p[i * 2 + 1];
        const float xj = p[j * 2], yj = p[j * 2 + 1];
        if ((yi > y) != (yj > y) && x < (xj - xi) * (y - yi) / (yj - yi) + xi) in = !in;
    }
    return in;
}

float area(const MapRegion& r) { return (r.maxX - r.minX) * (r.maxY - r.minY); }

// Smaller rank first, then the smaller area.
bool before(const MapRegion& a, const MapRegion& b) {
    if (a.rank != b.rank) return a.rank < b.rank;
    return area(a) < area(b);
}

} // namespace

bool describeMapPosition(float x, float y, char* out, size_t outSize) {
    if (!out || outSize == 0) return false;
    constexpr int kMaxHits = 24;
    int hits[kMaxHits];
    int n = 0;
    for (int i = 0; i < kRegionCount && n < kMaxHits; ++i)
        if (inside(kRegions[i], x, y)) hits[n++] = i;
    for (int i = 1; i < n; ++i) {   // insertion sort: a handful of hits at most
        const int h = hits[i];
        int j = i - 1;
        while (j >= 0 && before(kRegions[h], kRegions[hits[j]])) { hits[j + 1] = hits[j]; --j; }
        hits[j + 1] = h;
    }
    int primary = -1;
    for (int i = 0; i < n && primary < 0; ++i) if (!kRegions[hits[i]].water) primary = i;
    if (primary < 0 && n > 0) primary = 0;   // out on the water
    if (primary < 0) {
        std::snprintf(out, outSize, "Unknown area");
        return false;
    }
    const MapRegion& a = kRegions[hits[primary]];
    const MapRegion* b = nullptr;
    for (int i = primary + 1; i < n && !b; ++i) {   // the town / district / county around it
        const MapRegion& c = kRegions[hits[i]];
        if (c.water || c.rank <= a.rank || std::strcmp(c.name, a.name) == 0) continue;
        if (c.rank == 2 || c.rank == 3 || c.rank == 6) b = &c;
    }
    if (b) std::snprintf(out, outSize, "%s, %s", a.name, b->name);
    else   std::snprintf(out, outSize, "%s", a.name);
    return true;
}

} // namespace shades::data
