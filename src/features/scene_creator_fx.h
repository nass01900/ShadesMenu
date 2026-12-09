#pragma once

#include "state.h"
#include <string>
#include <vector>

namespace shades::features::scene_creator {

// Dynamic UI dropdown lists (protected by g_mutex)
extern std::vector<std::string> g_outlinerLabels;
extern std::vector<std::string> g_diskSceneLabels;
extern std::vector<std::string> g_actorSpeechLabels;
extern std::vector<std::string> g_actorScenarioLabels;
extern std::vector<std::string> g_sceneVehPartLabels;
extern std::vector<std::string> g_sceneVehLookLabels;

// Static option lists for Scene Creator UI
const std::vector<const char*>& scenarioLabels();
const std::vector<const char*>& placeKindLabels();
const std::vector<const char*>& actorFactionLabels();
const std::vector<const char*>& actorRoleLabels();
const std::vector<const char*>& camBookmarkLabels();
const std::vector<std::string>& envPresetLabels();
// Scene FX volumes (BETA): preset lists for fxType 1 = Point Light, 2 = Fog Volume
int fxPresetCount(int fxType);
const char* fxPresetLabel(int fxType, int idx);

// Initializes default dropdown entries and scans ShadesScenes\ directory
void initDefaults();

// Runs every script tick
void tick(ShadesState& s, HudSnapshot& snap, shvi::Ped playerPed, shvi::Vehicle veh, shvi::Vec3 pPos, float pHeading);

// Handles Scene Creator ActionIds; returns true if handled.
bool handleAction(ActionId act, ShadesState& s, shvi::Ped playerPed, shvi::Vehicle veh, shvi::Vec3 pPos, float pHeading);

// Cleanly stops studio cam, clears focus, and removes active scene FX on unload.
void shutdown();

} // namespace shades::features::scene_creator
