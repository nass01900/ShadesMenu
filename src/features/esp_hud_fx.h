#pragma once

// Thread-safe HUD telemetry snapshot builder, Aimed Entity Inspector, Proximity Keypad HUD,
// Tactical Radar dots, DX12 ESP projection & OOTB Sprite ESP.

#include "state.h"
#include "natives.h"
#include "data/entity_tables.h"

namespace shades::features::esp_hud {

const char* resolveEntityDisplayName(shvi::Entity ent, int entType, uint64_t modelHash, data::AnimalRarity* outRarity = nullptr);

void buildHudSnapshot(const ShadesState& s, HudSnapshot& snap,
                      shvi::Ped player, shvi::Vehicle veh, shvi::Entity moveEnt,
                      bool inVeh, shvi::Vec3 pPos, float pHeadNow,
                      bool padConnected, bool poolsReady,
                      const ShviGuid* pedBuf, int pedN,
                      const ShviGuid* vehBuf, int vehN,
                      const ShviGuid* objBuf, int objN);

} // namespace shades::features::esp_hud
