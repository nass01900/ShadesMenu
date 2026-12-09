#pragma once

#include "state.h"

#include <cstdint>
#include <string>
#include <vector>

namespace shades::features::meta_tuning {

// Live UI dropdown label vectors populated asynchronously once ShadesData\ finishes loading
extern std::vector<std::string> g_weatherCatLabels;
extern std::vector<std::string> g_weatherLabels;
extern std::vector<std::string> g_timecycleLabels;
extern std::vector<std::string> g_explosionLabels;
extern std::vector<std::string> g_radioLabels;
extern std::vector<std::string> g_interiorLabels;
extern std::vector<std::string> g_worldLocLabels;
extern std::vector<std::string> g_objGroupLabels;
extern std::vector<std::string> g_objLabels;
extern std::vector<std::string> g_scenarioLabels;

const std::vector<const char*>& wepProjModeLabels();

void tick(ShadesState& s, HudSnapshot& snap, shvi::Ped player, shvi::Vehicle veh, bool inVeh, shvi::Vec3 pPos, float ft);
bool handleAction(ActionId act, ShadesState& s, shvi::Ped player, shvi::Vehicle veh, bool inVeh, shvi::Vec3 pPos);
void shutdown();

// Helper used by Scene Studio 2.0 to restore scene-bound weather/timecycle or resolve selected MLO / Object / Scenario
void applyAtmosphereHashes(uint32_t weatherHash, uint32_t tcHash, float tcStrength);
uint32_t currentWeatherHash();
uint32_t currentTimecycleHash();
float    currentTimecycleStrength();
void     clearAtmosphereTimecycle();
bool     getSelectedInterior(int idx, std::string& outName, shvi::Vec3& outPos);
bool     getSelectedObject(int groupIdx, int objIdx, uint32_t& outHash, std::string& outName);
bool     getSelectedScenario(int idx, uint32_t& outHash, std::string& outName);

} // namespace shades::features::meta_tuning
