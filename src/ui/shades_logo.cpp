#include "ui/shades_logo.h"

namespace shades::ui {

namespace {
#include "data/shades_logo.inc"
}

float shadesLogoWidth(float h) {
    return h * static_cast<float>(kLogoW) / static_cast<float>(kLogoH);
}

float drawShadesLogo(const NodDrawApi* d, float x, float y, float h, float alpha) {
    if (!d || !d->fillRect || h <= 1.0f || alpha <= 0.01f) return shadesLogoWidth(h);
    const float s = h / static_cast<float>(kLogoH);
    // Each logo pixel becomes s x s screen px; overlap by a fraction of a pixel so no seams show
    // between neighbouring rectangles when s is not an integer.
    const float pad = 0.45f;
    for (const LogoRect& r : kLogoRects) {
        NodColor c{
            static_cast<float>((r.rgba >> 24) & 0xFFu) / 255.0f,
            static_cast<float>((r.rgba >> 16) & 0xFFu) / 255.0f,
            static_cast<float>((r.rgba >> 8) & 0xFFu) / 255.0f,
            static_cast<float>(r.rgba & 0xFFu) / 255.0f * alpha
        };
        d->fillRect(d->user, x + r.x * s, y + r.y * s, r.w * s + pad, r.h * s + pad, c, 0.0f);
    }
    return shadesLogoWidth(h);
}

} // namespace shades::ui
