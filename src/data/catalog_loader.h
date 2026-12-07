#pragma once

// ============================================================================
// ShadesMenu v2.0 — Lazy Zero-Stall External Catalog Loader
//
// Asynchronously parses scripts\ShadesCatalog.json off-thread (0 ms Tick #1
// impact) and exposes lock-free read-only tables for:
//   - 2,714 Peds (hash64 -> name, model, category)
//   - 327 Vehicles (hash64 -> name)
//   - 142 Weapons (hash32 -> name)
//   - 353 Outfits (hash32 -> name, gender)
//   - 113 Animations (category, name, dictHash, clipHash, looped, upperBody)
//   - 9,987 Wardrobe items across 22 slots
//   - 1,458 Tattoos across 13 body zones
//   - 145 Story Missions across Chapters 1-5
//   - 214 Stats across 4 categories
//   - 27 Body Morph expression sliders
//   - 241 Inventory Consumables & Gear Items across 15 categories
//   - 152 Curated Locations across 11 categories
// ============================================================================

#include <cstdint>
#include <string>
#include <vector>

namespace shades::catalog {

struct PedCatalogEntry {
    uint64_t    hash64 = 0;
    std::string name;
    std::string model;
    std::string category;
};

struct WeaponCatalogEntry {
    uint32_t    hash = 0;
    std::string name;
};

struct OutfitCatalogEntry {
    uint32_t    hash = 0;
    std::string name;
    char        gender = 'U'; // 'M', 'F', 'U'
};

struct AnimCatalogEntry {
    std::string category;
    std::string name;
    uint32_t    dictHash = 0;
    uint32_t    clipHash = 0;
    bool        looped = false;
    bool        upperBody = false;
};

struct WardrobeItemEntry {
    std::string slot;
    std::string name;
    uint32_t    itemHash = 0;
    uint32_t    catHash = 0;
    char        gender = 'U';
    bool        grooming = false;
};

struct TattooItemEntry {
    std::string zone;
    std::string slot;
    std::string name;
    uint32_t    itemHash = 0;
    uint32_t    catHash = 0;
    char        gender = 'U';
};

struct MissionCatalogEntry {
    std::string chapter;
    std::string name;
    std::string description;
    std::string missionId;
    uint32_t    scriptHash = 0;
};

struct StatCatalogEntry {
    uint32_t    hash = 0;
    std::string name;
    std::string category;
};

struct BodyMorphEntry {
    std::string region;
    std::string name;
    uint32_t    exprHash = 0;
    float       minVal = -1.0f;
    float       maxVal = 1.5f;
};

struct InventoryItemEntry {
    std::string category;
    std::string name;
    std::string desc;
    uint32_t    hash = 0;
    int         defaultQty = 1;
};

struct LocationCatalogEntry {
    std::string category;
    std::string name;
    std::string desc;
    float       x = 0.0f;
    float       y = 0.0f;
    float       z = 0.0f;
};

// Trigger background load once (non-blocking, safe to call multiple times)
void startAsyncLoad();

// Cleanly cancel & join background loader thread before DLL unload
void shutdown();

// True once background parse has completed
bool isLoaded();

// Human-readable summary (e.g. "Loaded (2714 peds, 9987 wardrobe, 145 missions)")
const char* statusText();

// O(1) name lookups (returns nullptr if not loaded or not found)
const char* findPedName(uint64_t hash64);
const char* findPedCategory(uint64_t hash64);
const char* findVehicleName(uint64_t hash64);
const char* findWeaponName(uint32_t hash32);

// Immutable catalog tables (empty until isLoaded() == true)
const std::vector<WeaponCatalogEntry>&   weapons();
const std::vector<OutfitCatalogEntry>&   outfits();
const std::vector<AnimCatalogEntry>&     animations();
const std::vector<WardrobeItemEntry>&    wardrobeItems();
const std::vector<TattooItemEntry>&      tattoos();
const std::vector<MissionCatalogEntry>&  missions();
const std::vector<StatCatalogEntry>&     stats();
const std::vector<BodyMorphEntry>&       bodyMorphs();
const std::vector<InventoryItemEntry>&   inventoryItems();
const std::vector<LocationCatalogEntry>& locations();

// Sorted distinct category lists for UI dropdowns
const std::vector<std::string>& wardrobeSlots();
const std::vector<std::string>& tattooZones();
const std::vector<std::string>& missionChapters();
const std::vector<std::string>& inventoryCategories();
const std::vector<std::string>& statCategories();
const std::vector<std::string>& locationCategories();
const std::vector<std::string>& animCategories();

} // namespace shades::catalog
