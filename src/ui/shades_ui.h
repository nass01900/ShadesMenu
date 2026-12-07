#pragma once

#include "nod_renderer.h"

namespace shades::ui {

void initMenuTree();
void onRenderFrame(const NodDrawApi* draw, const NodInput* input, void* user);

} // namespace shades::ui
