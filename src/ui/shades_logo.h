#pragma once

#include "nod_renderer.h"
#include <cstdint>

namespace shades::ui {

struct LogoRect { uint8_t x, y, w, h; uint32_t rgba; };

// Width (px) the Shades VI logo takes when drawn at height h.
float shadesLogoWidth(float h);

// Draws the Shades VI logo (Contentfolder/UI/shadeslogo.png, baked by tools/gen_logo.ps1) with its
// top-left at (x, y) and height h. alpha fades the whole logo (menu open animation). Returns the width.
float drawShadesLogo(const NodDrawApi* d, float x, float y, float h, float alpha = 1.0f);

} // namespace shades::ui
