#pragma once

// ============================================================================
// Scene Studio "Water FX" kit (implemented in scene_creator_fx.cpp).
//
// These are water EFFECTS: fountain / tub props and looped water particle emitters,
// plus a scene sea-level / wave override. Real swimmable water is baked into the
// map as water quads and cannot be created or moved, so nothing here does that.
// The label functions return static strings and are safe to call from the UI thread.
// ============================================================================

namespace shades::features::scene_creator {

// Tiles of the Content Drawer "Water FX" folder: props first, then looped emitters.
int         waterKitCount();
const char* waterKitLabel(int idx);      // display name
const char* waterKitSubLabel(int idx);   // short description line ("Prop", "Looped water FX", ...)
bool        waterKitIsEmitter(int idx);  // true = looped particle emitter, false = prop model

// Looped water emitters only (Details panel preset picker of a placed water emitter).
// A placed water emitter is an FX item with fxType 2 whose preset index is fxPresetCount(2) + e.
int         waterEmitterCount();
const char* waterEmitterLabel(int e);

} // namespace shades::features::scene_creator
