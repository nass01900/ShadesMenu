#pragma once

// ============================================================================
// ShadesMenu / Shades Studio — External Modular Data Engine (ShadesData\)
//
// Asynchronously parses pre-compiled .spack files from scripts\ShadesData\:
//   - world.spack   : 1,357 MLO interiors, 879 locations, 168 weathers,
//                     4,564 timecycles, 68 explosions, 143 radio stations,
//                     3,487 PTFX effects, 1,536 scenarios, 120 crimes
//   - armory.spack  : 1,353 per-weapon GTA VI attachments across 43 weapons,
//                     14,212 catalog_sp items
//   - objects.spack : 26,531 props with real bounding boxes & LOD distances
//   - actors.spack  : 1,072 tagged ped kits + 62,384 animation dictionaries
//
// Zero Tick #1 stall, zero .asi bloat, lock-free read access once ready.
// ============================================================================

#include <cstdint>
#include <string>
#include <vector>

namespace shades::sdata {

struct InteriorEntry {
    uint32_t    hash = 0;
    std::string group;
    std::string displayName;
    std::string name;
    float       x = 0.0f, y = 0.0f, z = 0.0f;
    int         rooms = 0;
    int         entities = 0;
};

struct WorldLocEntry {
    uint32_t    hash = 0;
    std::string kind;
    std::string region;
    std::string displayName;
    float       x = 0.0f, y = 0.0f, z = -999.0f;
};

struct WeatherEntry {
    uint32_t    hash = 0;
    std::string category;
    std::string name;
    float       rain = 0.0f;
    float       fog = 0.0f;
    float       waveAmp = 0.0f;
};

struct TimecycleEntry {
    uint32_t    hash = 0;
    std::string group;
    std::string name;
    int         params = 0;
};

struct ExplosionEntry {
    int         index = 0;
    uint32_t    hash = 0;
    std::string tag;
    float       radius = 5.0f;
    float       damage = 100.0f;
    float       force = 10.0f;
};

struct RadioStationEntry {
    uint32_t    hash = 0;
    bool        onWheel = false;
    bool        hidden = false;
    int         trackCount = 0;
    std::string displayName;
    std::string name;
};

struct PtfxEffectEntry {
    std::string asset;
    std::string effect;
    int         loops = 0;
};

struct ScenarioEntry {
    uint32_t    hash = 0;
    std::string group;
    std::string name;
    std::string prop;
};

struct CrimeEntry {
    uint32_t    hash = 0;
    std::string name;
};

struct WeaponAttachEntry {
    uint32_t    weaponHash = 0;
    uint32_t    compHash = 0;
    std::string slot;
    std::string label;
    std::string model;
};

struct CatalogSpItem {
    uint32_t    hash = 0;
    std::string category;
    std::string displayName;
    int         price = 0;
};

struct ObjectPropEntry {
    uint32_t    hash = 0;
    std::string group;
    std::string name;
    float       minX = -0.5f, minY = -0.5f, minZ = 0.0f;
    float       maxX =  0.5f, maxY =  0.5f, maxZ = 1.0f;
    float       lodDist = 60.0f;
};

struct PedKitEntry {
    uint32_t    hash = 0;
    std::string name;
    std::string tags;
};

struct AnimDictEntry {
    uint32_t    hash = 0;
    std::string folder;
    std::string name;
    int         clipCount = 0;
};

// Launch background parser thread (non-blocking, safe to call multiple times)
void startAsyncLoad();

// Cleanly cancel & join background parser thread before DLL unload
void shutdown();

// Per-pack readiness checks (acquire semantics)
bool isWorldReady();
bool isArmoryReady();
bool isObjectsReady();
bool isActorsReady();
bool isAllReady();

// Status readout for Settings / Studio status bar
const char* statusText();

// Read-only table accessors (safe once corresponding is*Ready() is true)
const std::vector<InteriorEntry>&     interiors();
const std::vector<WorldLocEntry>&     worldLocations();
const std::vector<WeatherEntry>&      weathers();
const std::vector<TimecycleEntry>&    timecycles();
const std::vector<ExplosionEntry>&    explosions();
const std::vector<RadioStationEntry>& radioStations();
const std::vector<PtfxEffectEntry>&   ptfxEffects();
const std::vector<ScenarioEntry>&     scenarios();
const std::vector<CrimeEntry>&        crimes();

const std::vector<WeaponAttachEntry>& weaponAttachments();
const std::vector<CatalogSpItem>&     catalogItems();

const std::vector<ObjectPropEntry>&   objects();
const std::vector<std::string>&       objectGroups();

const std::vector<PedKitEntry>&       pedKits();
const std::vector<AnimDictEntry>&     animDicts();

// Fast O(1) lookups
const ObjectPropEntry* findObjectByHash(uint32_t hash);
void getAttachmentsForWeapon(uint32_t weaponHash, std::vector<const WeaponAttachEntry*>& out);

// Fast case-insensitive substring searches (bounded output)
void searchObjects(const char* query, const char* groupFilter, std::vector<int>& outIndices, int maxResults = 250);
void searchInteriors(const char* query, std::vector<int>& outIndices, int maxResults = 200);
void searchTimecycles(const char* query, std::vector<int>& outIndices, int maxResults = 200);
void searchAnimDicts(const char* query, std::vector<int>& outIndices, int maxResults = 200);
void searchScenarios(const char* query, std::vector<int>& outIndices, int maxResults = 200);

} // namespace shades::sdata
