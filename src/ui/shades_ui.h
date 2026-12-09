#pragma once

#include "nod_renderer.h"
#include "state.h"

namespace shades::ui {

void initMenuTree();
void onRenderFrame(const NodDrawApi* draw, const NodInput* input, void* user);

// Menu label of the option bound to this ShadesState flag / action (caller holds g_mutex).
// Falls back to a generic name when the option is not in the menu.
const char* labelForStateFlag(const bool* flag);
const char* labelForAction(ActionId id);

} // namespace shades::ui
