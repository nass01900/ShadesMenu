#pragma once

#include "state.h"
#include <cstdint>
#include <string>
#include <vector>

namespace shades::features::spawner {

// Live dynamic dropdown option lists (filtered by active category, protected by g_mutex)
extern std::vector<std::string> g_vehLabels;
extern std::vector<std::string> g_npcLabels;
extern std::vector<std::string> g_animalLabels;
extern std::vector<std::string> g_propLabels;
// Full unfiltered live pools for Character Swap (ALL 2,453 NPCs + ALL 261 Animals!)
extern std::vector<std::string> g_allNpcLabels;
extern std::vector<std::string> g_allAnimalLabels;

// Category label lists for UI dropdowns
const std::vector<const char*>& vehicleCategoryLabels();
const std::vector<const char*>& npcCategoryLabels();
const std::vector<const char*>& animalCategoryLabels();
const std::vector<const char*>& propCategoryLabels();

// Looks up a ped model from the live enumerated Ped ModelInfo pool (helper for CharSwap).
bool findPedByHash32(uint32_t hash32, uint64_t& outKey64, uint32_t& outPacked);
bool findPedByKey64(uint64_t key64, uint32_t& outHash32, uint32_t& outPacked, std::string& outLabel);
bool getFullPoolModel(int kind /*1=npc, 2=animal*/, int idx, uint32_t& outHash32, uint64_t& outKey64, uint32_t& outPacked, std::string& outLabel);

// Drops a real live engine WEAPONKIT pickup directly at the player's feet (fallback for protagonist loadouts).
int dropWeaponKitAtPlayer(int kitIdx, shvi::Vec3 pPos, float pHeading);
// Drops a specific weapon pickup (by weapon hash or class fallback) directly at the player's feet.
int dropWeaponByHashAtPlayer(uint32_t weaponHash, uint8_t classIdx, shvi::Vec3 pPos, float pHeading);

// Scene Creator bridge API (reuses Spawner's live pools & safe sequential streaming queue)
using SceneSpawnCb = void(*)(int tag, shvi::Entity ent, bool ok, uint32_t hash32, const std::string& label);
bool isPoolsEnumerated();
bool getSelectedSpawnerModel(int kind /*0=veh,1=npc,2=animal,3=prop*/, const ShadesState& s, uint32_t& outHash32, std::string& outLabel);
bool hasModelHash(int kind /*0=veh,1=npc,2=animal,3=prop*/, uint32_t hash32, std::string& outLabel);
int  collectModelsByKeywords(int kind /*0=veh,1=npc,2=animal,3=prop*/, const char* const* keywords, int kwCount,
                             const char* excludeKw, std::vector<std::pair<uint32_t, std::string>>& out);
bool findModelByKeywords(int kind /*0=veh,1=npc,2=animal,3=prop*/, const char* const* keywords, int kwCount, int fallbackCat, int variantIdx, uint32_t& outHash32, std::string& outLabel);
bool enqueueSceneSpawn(int kind /*0=veh,1=npc,2=animal,3=prop*/, uint32_t hash32, shvi::Vec3 pos, float headingDeg, int tag, SceneSpawnCb cb);
bool enqueuePedSpawnByKey64(uint64_t key64, const std::string& label, shvi::Vec3 pos, float headingDeg, int tag, SceneSpawnCb cb);
int  getSceneSpawnQueueCount();
void clearSceneSpawnQueue();
void cancelSceneSpawnByTag(int tag);
void cancelQueuedByCallback(SceneSpawnCb cb);
void cancelPendingSpawns();

// Initializes default placeholder labels before the first in-game pool scan runs.
void initDefaults();

// Runs every script tick (enumerates model pools once world is live, syncs category filters, drives async spawn jobs).
void tick(ShadesState& s, HudSnapshot& snap, shvi::Ped playerPed, shvi::Vehicle veh, shvi::Vec3 pPos, float pHeading);

// Handles Spawner actions; returns true if handled.
bool handleAction(ActionId act, ShadesState& s, shvi::Ped playerPed, shvi::Vehicle veh, shvi::Vec3 pPos, float pHeading);

// Cleanly releases any active stream refs on unload.
void shutdown();

} // namespace shades::features::spawner
