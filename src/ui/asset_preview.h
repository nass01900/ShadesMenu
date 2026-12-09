#pragma once

// ============================================================================
// Asset preview pictures (scripts\ShadesData\previews.spack)
//
// Small vehicle / ped / weapon renders (from rage.tools, baked offline by
// tools\build_preview_pack.ps1) drawn as merged fillRects, because the
// overlay has no texture API. Loaded lazily on a background thread.
// Pack v2: up to 255 px grid, rgba rects with soft alpha edges; v1 (40 px rgb444 runs) still loads.
// ============================================================================

#include "nod_renderer.h"
#include <cstdint>

namespace shades::ui::preview {

// kind: 'V' vehicle, 'P' ped/animal, 'W' weapon
void ensureLoading();
bool ready();
bool has(char kind, uint32_t hash);

// Draws the picture into a size x size box at (x, y). Returns false (draws nothing) if there is none.
bool draw(const NodDrawApi* d, float x, float y, float size, char kind, uint32_t hash, float alpha = 1.0f);

void shutdown();

} // namespace shades::ui::preview
