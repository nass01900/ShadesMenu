#pragma once
// Named areas of the map (neighbourhoods, cities, rural areas, water, counties) with their outlines,
// generated from rage.tools vi-data. Pure math on a position: no game calls, safe on any thread.
#include <cstddef>

namespace shades::data {

// Writes the area at world position (x, y) as "Area, Bigger Area" (e.g. "Little Cuba, Vice City").
// Returns false (and writes "Unknown area") when the position is outside every known area.
bool describeMapPosition(float x, float y, char* out, size_t outSize);

} // namespace shades::data
