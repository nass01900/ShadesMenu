#pragma once

#include "state.h"
#include "nod_renderer.h"

namespace shades::ui::studio {

// Renders the 3D Viewport Studio Overlays (3D Ground Ring + Heading Arrow,
// 3D World-Space XYZ Axis Gizmo, 3D FX Emitter Beacons, and compact Flight Bar).
// Called every frame even when the menu/workspace docks are hidden (e.g., while flying Studio FreeCam).
void renderViewportOverlays(const NodDrawApi* d, const NodInput* in, const HudSnapshot& hud, float dt, float animTime);

// Renders the full bespoke 4-Zone SHADES DIRECTOR STUDIO Workspace (Top Transport Bar,
// Left Visual Asset/Scenario Palette, Right Live Outliner + Smart Context Inspector).
// Returns true if the user requested to exit back to the standard Shades menu.
bool renderStudioWorkspace(const NodDrawApi* d, const NodInput* in, const HudSnapshot& hud, float dt, float animTime,
                           bool padConnected, bool padXPressed, bool padYPressed);

// Resets transient dropdown / drag states when the menu or Studio closes.
void onClose();

} // namespace shades::ui::studio
