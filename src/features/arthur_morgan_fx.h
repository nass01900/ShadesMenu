#pragma once

#include "state.h"
#include "natives.h"
#include <string>
#include <vector>

namespace shades::features::arthur {

// Live discovered GTA VI equine models (populated from live Animal/NPC pools, protected by g_mutex)
extern std::vector<std::string> g_horseBreedLabels;

void initDefaults();
bool isMorphedAsHorse();
void tick(ShadesState& s, HudSnapshot& snap, shvi::Ped playerPed, shvi::Vehicle veh, shvi::Vec3 pPos, float pHeadingDeg);
bool handleAction(ActionId act, ShadesState& s, shvi::Ped playerPed, shvi::Vehicle veh, shvi::Vec3 pPos, float pHeadingDeg);
void shutdown();

} // namespace shades::features::arthur
