#include "features/wardrobe_morphs_fx.h"
#include "data/catalog_loader.h"
#include "engine/rage_engine.h"
#include "engine/script_ctx.h"
#include "natives.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace shvi;
namespace N = shvi::natives;
namespace R = shades::engine::rage;

namespace shades::features::wardrobe_morphs {

std::vector<std::string> g_wardrobeSlotLabels = { "(Loading 22 slots...)" };
std::vector<std::string> g_wardrobeItemLabels = { "(Loading 9,987 items...)" };
std::vector<std::string> g_outfitLabels       = { "(Loading 353 outfits...)" };
std::vector<std::string> g_tattooZoneLabels   = { "(Loading 13 zones...)" };
std::vector<std::string> g_tattooItemLabels   = { "(Loading 1,458 tattoos...)" };
std::vector<std::string> g_morphLabels        = { "(Loading 27 body morphs...)" };
std::vector<std::string> g_animCatLabels      = { "All" };
std::vector<std::string> g_animLabels         = { "(Loading 113 animations...)" };

const std::vector<const char*>& genderFilterLabels() {
    static const std::vector<const char*> k = { "Auto (Match Ped)", "All Genders", "Male (M)", "Female (F)" };
    return k;
}

struct BagDef {
    const char* label;
    uint32_t    itemHash;
};

static const BagDef kCarryBags[] = {
    { "Backpack (3D)",        R::hashes::kBagBackpack   },
    { "Duffel Bag (3D)",      R::hashes::kBagDuffel     },
    { "Stash Bag (3D)",       R::hashes::kBagStash      },
    { "Explosives Bag (3D)",  R::hashes::kBagExplosives },
    { "Tote Bag (3D)",        R::hashes::kBagTote       },
    { "Briefcase (3D)",       R::hashes::kBagBriefcase  },
    { "Cooler Box (3D)",      R::hashes::kBagCooler     },
    { "Supply Crate (3D)",    R::hashes::kBagCrate      },
    { "Wallet Prop (3D)",     R::hashes::kBagWallet     }
};

const std::vector<const char*>& carryBagLabels() {
    static std::vector<const char*> k;
    if (k.empty()) {
        for (const auto& b : kCarryBags) k.push_back(b.label);
    }
    return k;
}

struct MoveStyleDef {
    const char* label;
    uint32_t    hash;
};

static const MoveStyleDef kMoveStyles[] = {
    { "Default Locomotion", 0u },
    { "Stairs / Careful",   R::hashes::kLocoStairs },
    { "Loco Style A",       R::hashes::kLocoStyleA },
    { "Loco Style B",       R::hashes::kLocoStyleB },
    { "Loco Style C",       R::hashes::kLocoStyleC },
    { "Loco Style D",       R::hashes::kLocoStyleD }
};

const std::vector<const char*>& moveStyleLabels() {
    static std::vector<const char*> k;
    if (k.empty()) {
        for (const auto& m : kMoveStyles) k.push_back(m.label);
    }
    return k;
}

struct AnimalVocalDef {
    const char* label;
    uint32_t    hash;
};

static const AnimalVocalDef kAnimalVocals[] = {
    { "Bark",     0xD34E35C6u },
    { "Growl",    0xA8DC20C1u },
    { "Roar",     0x530EB520u },
    { "Hiss",     0xDD01E784u },
    { "Attack",   0xC2A65A23u },
    { "Call",     0x6273D2EDu },
    { "Warning",  0xE91F183Cu },
    { "Squawk",   0xB695B5B5u },
    { "Purr",     0xD8AC1E3Au },
    { "Scream",   0xD1956683u },
    { "Snort",    0x891F66F7u },
    { "Idle",     0x71C21326u },
    { "Pain",     0x61F50DC0u }
};

const std::vector<const char*>& animalVocalLabels() {
    static std::vector<const char*> k;
    if (k.empty()) {
        for (const auto& v : kAnimalVocals) k.push_back(v.label);
    }
    return k;
}

namespace {

static bool g_synced = false;
static int  g_curSlot = -1;
static int  g_curGender = -1;
static char g_curAutoGender = 'M';
static int  g_curTattooZone = -1;
static int  g_curAnimCat = -1;
static int  g_prevMorphIdx = -1;

static std::vector<size_t> g_filtWardrobe;
static std::vector<size_t> g_filtOutfits;
static std::vector<size_t> g_filtTattoos;
static std::vector<size_t> g_filtAnims;

// Track recently applied item hashes for custom outfit Save/Load
static std::vector<uint32_t> g_appliedWardrobeHashes;

// Pending catalog animation stream state
static uint32_t g_pendingAnimDict = 0;
static uint32_t g_pendingAnimClip = 0;
static bool     g_pendingAnimLoop = false;
static bool     g_pendingAnimUpper = false;
static int      g_pendingAnimTries = 0;
static uint32_t g_activeAnimDict = 0;

static char detectPedGender(void* localPed) {
    if (!localPed) return 'M';
    return R::isPedFemale(localPed) ? 'F' : 'M';
}

static bool genderMatches(char itemG, int filterIdx, char autoG) {
    if (filterIdx == 1) return true; // All
    char want = (filterIdx == 2) ? 'M' : ((filterIdx == 3) ? 'F' : autoG);
    return (itemG == 'U' || itemG == want);
}

static void rebuildWardrobeFilter(int slotIdx, int genderIdx, char autoG, int& itemIdxRef) {
    g_filtWardrobe.clear();
    const auto& slots = catalog::wardrobeSlots();
    const auto& items = catalog::wardrobeItems();
    if (slots.empty() || items.empty()) return;

    int si = std::clamp(slotIdx, 0, (int)slots.size() - 1);
    const std::string& wantSlot = slots[si];
    std::vector<std::string> labels;
    for (size_t i = 0; i < items.size(); ++i) {
        if (items[i].slot == wantSlot && genderMatches(items[i].gender, genderIdx, autoG)) {
            g_filtWardrobe.push_back(i);
            labels.push_back(items[i].name);
        }
    }
    if (labels.empty()) labels.push_back("(No items for slot/gender)");
    if (itemIdxRef >= (int)labels.size()) itemIdxRef = 0;
    {
        std::lock_guard<std::mutex> lk(g_mutex);
        g_wardrobeItemLabels = std::move(labels);
    }
    g_curSlot = si;
    g_curGender = genderIdx;
    g_curAutoGender = autoG;
}

static void rebuildOutfitFilter(int genderIdx, char autoG, int& outfitIdxRef) {
    g_filtOutfits.clear();
    const auto& outs = catalog::outfits();
    if (outs.empty()) return;
    std::vector<std::string> labels;
    for (size_t i = 0; i < outs.size(); ++i) {
        if (genderMatches(outs[i].gender, genderIdx, autoG)) {
            g_filtOutfits.push_back(i);
            labels.push_back(outs[i].name);
        }
    }
    if (labels.empty()) labels.push_back("(No outfits for gender)");
    if (outfitIdxRef >= (int)labels.size()) outfitIdxRef = 0;
    {
        std::lock_guard<std::mutex> lk(g_mutex);
        g_outfitLabels = std::move(labels);
    }
}

static void rebuildTattooFilter(int zoneIdx, int& itemIdxRef) {
    g_filtTattoos.clear();
    const auto& zones = catalog::tattooZones();
    const auto& items = catalog::tattoos();
    if (zones.empty() || items.empty()) return;

    int zi = std::clamp(zoneIdx, 0, (int)zones.size() - 1);
    const std::string& wantZone = zones[zi];
    std::vector<std::string> labels;
    for (size_t i = 0; i < items.size(); ++i) {
        if (items[i].zone == wantZone) {
            g_filtTattoos.push_back(i);
            labels.push_back(items[i].name);
        }
    }
    if (labels.empty()) labels.push_back("(No tattoos in zone)");
    if (itemIdxRef >= (int)labels.size()) itemIdxRef = 0;
    {
        std::lock_guard<std::mutex> lk(g_mutex);
        g_tattooItemLabels = std::move(labels);
    }
    g_curTattooZone = zi;
}

static void rebuildAnimFilter(int catIdx, int& animIdxRef) {
    g_filtAnims.clear();
    const auto& cats  = catalog::animCategories();
    const auto& anims = catalog::animations();
    if (anims.empty()) return;

    int ci = std::clamp(catIdx, 0, std::max(0, (int)cats.size() - 1));
    std::string wantCat = (!cats.empty()) ? cats[ci] : "All";
    std::vector<std::string> labels;
    for (size_t i = 0; i < anims.size(); ++i) {
        if (ci == 0 || wantCat == "All" || anims[i].category == wantCat) {
            g_filtAnims.push_back(i);
            labels.push_back(anims[i].name);
        }
    }
    if (labels.empty()) labels.push_back("(No animations)");
    if (animIdxRef >= (int)labels.size()) animIdxRef = 0;
    {
        std::lock_guard<std::mutex> lk(g_mutex);
        g_animLabels = std::move(labels);
    }
    g_curAnimCat = ci;
}

static std::string getOutfitsDir() {
    HMODULE hm = nullptr;
    if (GetModuleHandleExA(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCSTR>(&getOutfitsDir), &hm) && hm)
    {
        char path[MAX_PATH]{};
        if (GetModuleFileNameA(hm, path, MAX_PATH) > 0) {
            std::string dir(path);
            size_t slash = dir.find_last_of("\\/");
            if (slash != std::string::npos) {
                dir.resize(slash + 1);
                dir += "ShadesOutfits";
                CreateDirectoryA(dir.c_str(), nullptr);
                return dir;
            }
        }
    }
    CreateDirectoryA("scripts\\ShadesOutfits", nullptr);
    return "scripts\\ShadesOutfits";
}

static void syncCatalogOnce(ShadesState& s, char autoG) {
    if (g_synced || !catalog::isLoaded()) return;
    g_synced = true;

    std::vector<std::string> slots = catalog::wardrobeSlots();
    std::vector<std::string> zones = catalog::tattooZones();
    std::vector<std::string> acats = catalog::animCategories();
    std::vector<std::string> morphs;
    for (const auto& m : catalog::bodyMorphs()) {
        morphs.push_back("[" + m.region + "] " + m.name);
    }
    if (slots.empty())  slots.push_back("(None)");
    if (zones.empty())  zones.push_back("(None)");
    if (acats.empty())  acats.push_back("All");
    if (morphs.empty()) morphs.push_back("(None)");

    {
        std::lock_guard<std::mutex> lk(g_mutex);
        g_wardrobeSlotLabels = std::move(slots);
        g_tattooZoneLabels   = std::move(zones);
        g_morphLabels        = std::move(morphs);
        g_animCatLabels      = std::move(acats);
    }
    rebuildWardrobeFilter(s.v2WardrobeSlotIdx, s.v2WardrobeGenderIdx, autoG, s.v2WardrobeItemIdx);
    rebuildOutfitFilter(s.v2WardrobeGenderIdx, autoG, s.v2OutfitIdx);
    rebuildTattooFilter(s.v2TattooZoneIdx, s.v2TattooItemIdx);
    rebuildAnimFilter(s.v2AnimCatIdx, s.v2AnimIdx);
}

static void applyAllStoredMorphs(void* localPed, const ShadesState& s) {
    if (!localPed) return;
    const auto& morphs = catalog::bodyMorphs();
    for (size_t i = 0; i < morphs.size() && i < s.v2MorphValues.size(); ++i) {
        R::setPedBodyMorph(localPed, morphs[i].exprHash, s.v2MorphValues[i]);
    }
    R::applyPedBodyMorphs(localPed);
}

} // namespace

void tick(ShadesState& s, HudSnapshot& snap, Ped player) {
    (void)snap;
    void* localPed = R::getLocalPlayerPed();
    char autoG = detectPedGender(localPed);
    syncCatalogOnce(s, autoG);

    if (g_synced) {
        bool genderChanged = (s.v2WardrobeGenderIdx != g_curGender) ||
                             (s.v2WardrobeGenderIdx == 0 && autoG != g_curAutoGender);
        if (s.v2WardrobeSlotIdx != g_curSlot || genderChanged) {
            rebuildWardrobeFilter(s.v2WardrobeSlotIdx, s.v2WardrobeGenderIdx, autoG, s.v2WardrobeItemIdx);
        }
        if (genderChanged) {
            rebuildOutfitFilter(s.v2WardrobeGenderIdx, autoG, s.v2OutfitIdx);
        }
        if (s.v2TattooZoneIdx != g_curTattooZone) {
            rebuildTattooFilter(s.v2TattooZoneIdx, s.v2TattooItemIdx);
        }
        if (s.v2AnimCatIdx != g_curAnimCat) {
            rebuildAnimFilter(s.v2AnimCatIdx, s.v2AnimIdx);
        }

        // Sync displayed morph slider value when switching which morph is selected
        int mi = std::clamp(s.v2MorphIdx, 0, (int)s.v2MorphValues.size() - 1);
        if (mi != g_prevMorphIdx) {
            g_prevMorphIdx = mi;
            std::lock_guard<std::mutex> lk(g_mutex);
            g_state.v2MorphValue = s.v2MorphValues[mi];
        }
    }

    // Async streaming for 113 catalog animations
    if (g_pendingAnimDict != 0) {
        shades::engine::ScriptCtxGuard ctx;
        if (ctx.active()) {
            if (N::STREAMING::HAS_ANIM_DICT_LOADED(g_pendingAnimDict)) {
                if (!g_pendingAnimUpper) N::PED::CLEAR_PED_TASKS(player, false);
                uint64_t flags = (g_pendingAnimLoop ? 1ULL : 0ULL) | (g_pendingAnimUpper ? 48ULL : 0ULL);
                N::PED::TASK_PLAY_ANIM(player, g_pendingAnimDict, g_pendingAnimClip, 0.25f, 0.25f, -1, flags, 0.0f, 1.0f);
                if (g_activeAnimDict != 0 && g_activeAnimDict != g_pendingAnimDict) {
                    N::STREAMING::REMOVE_ANIM_DICT(g_activeAnimDict);
                }
                g_activeAnimDict = g_pendingAnimDict;
                g_pendingAnimDict = 0;
                pushToast("Animation playing!");
            } else if (++g_pendingAnimTries >= 180) {
                g_pendingAnimDict = 0;
                pushToast("Animation stream timed out");
            } else if ((g_pendingAnimTries % 30) == 0) {
                N::STREAMING::REQUEST_ANIM_DICT(g_pendingAnimDict);
            }
        }
    }
}

bool handleAction(ActionId act, ShadesState& s, Ped player) {
    void* localPed = R::getLocalPlayerPed();
    switch (act) {
        case ActionId::V2WardrobeApplyItem: {
            if (g_filtWardrobe.empty() || !localPed) { pushToast("Wardrobe catalog loading..."); return true; }
            int idx = std::clamp(s.v2WardrobeItemIdx, 0, (int)g_filtWardrobe.size() - 1);
            const auto& item = catalog::wardrobeItems()[g_filtWardrobe[idx]];
            bool ok = R::streamAndApplyMetapedItem(localPed, item.itemHash, 0u, true);
            if (ok) {
                g_appliedWardrobeHashes.push_back(item.itemHash);
                if (g_appliedWardrobeHashes.size() > 32) g_appliedWardrobeHashes.erase(g_appliedWardrobeHashes.begin());
            }
            pushToast(std::string(ok ? "Streaming & Equipping: " : "Wardrobe apply skipped: ") + item.name);
            return true;
        }
        case ActionId::V2WardrobeRemoveSlot: {
            if (g_filtWardrobe.empty()) { pushToast("Select a slot first"); return true; }
            const auto& item = catalog::wardrobeItems()[g_filtWardrobe[0]];
            bool ok = R::removeMetapedCategory(ShviGuid{ player.lo, player.hi }, item.catHash);
            pushToast(std::string(ok ? "Removed slot: " : "Could not remove slot: ") + item.slot);
            return true;
        }
        case ActionId::V2WardrobeRandomize: {
            if (!localPed || !catalog::isLoaded()) { pushToast("Catalog still loading..."); return true; }
            static const char* kRandSlots[] = { "hair", "hats", "shades", "jackets", "shirts", "pants", "shoes" };
            char autoG = detectPedGender(localPed);
            const auto& all = catalog::wardrobeItems();
            int applied = 0;
            g_appliedWardrobeHashes.clear();
            for (const char* sl : kRandSlots) {
                std::vector<uint32_t> cands;
                for (const auto& it : all) {
                    if (it.slot == sl && genderMatches(it.gender, s.v2WardrobeGenderIdx, autoG)) {
                        cands.push_back(it.itemHash);
                    }
                }
                if (!cands.empty()) {
                    uint32_t pick = cands[static_cast<size_t>(std::rand()) % cands.size()];
                    if (R::streamAndApplyMetapedItem(localPed, pick, 0u, true)) {
                        g_appliedWardrobeHashes.push_back(pick);
                        ++applied;
                    }
                }
            }
            pushToast("Randomized outfit (" + std::to_string(applied) + " pieces streaming)!");
            return true;
        }
        case ActionId::V2OutfitApply: {
            if (g_filtOutfits.empty() || !localPed) { pushToast("Outfit catalog loading..."); return true; }
            int idx = std::clamp(s.v2OutfitIdx, 0, (int)g_filtOutfits.size() - 1);
            const auto& o = catalog::outfits()[g_filtOutfits[idx]];
            bool ok = R::streamAndApplyMetapedItem(localPed, o.hash, 0u, false);
            pushToast(std::string(ok ? "Applying Outfit: " : "Outfit skipped: ") + o.name);
            return true;
        }
        case ActionId::V2OutfitStripBase: {
            if (localPed) R::streamAndApplyMetapedItem(localPed, R::hashes::kOutfitStripBase, 0u, false);
            pushToast("Applied base body outfit");
            return true;
        }
        case ActionId::V2OutfitStripUnderwear: {
            if (localPed) R::streamAndApplyMetapedItem(localPed, R::hashes::kOutfitStripUnderwear, 0u, false);
            pushToast("Stripped to underwear");
            return true;
        }
        case ActionId::V2OutfitRestoreDefault: {
            if (localPed) R::streamAndApplyMetapedItem(localPed, R::hashes::kOutfitDefault, 0u, false);
            pushToast("Restored default outfit");
            return true;
        }
        case ActionId::V2OutfitSaveCustom: {
            int slot = std::clamp(s.v2CustomOutfitSlot, 1, 10);
            std::string path = getOutfitsDir() + "\\outfit_" + std::to_string(slot) + ".txt";
            std::ofstream ofs(path);
            if (!ofs.is_open()) { pushToast("Failed to save outfit slot " + std::to_string(slot)); return true; }
            for (uint32_t h : g_appliedWardrobeHashes) ofs << "item " << std::hex << h << "\n";
            const auto& morphs = catalog::bodyMorphs();
            for (size_t i = 0; i < morphs.size() && i < s.v2MorphValues.size(); ++i) {
                if (std::fabs(s.v2MorphValues[i]) > 0.001f) {
                    ofs << "morph " << std::dec << i << " " << s.v2MorphValues[i] << "\n";
                }
            }
            ofs << "scale " << std::dec << s.v2PedScale << "\n";
            pushToast("Saved custom outfit to Slot #" + std::to_string(slot));
            return true;
        }
        case ActionId::V2OutfitLoadCustom: {
            if (!localPed) return true;
            int slot = std::clamp(s.v2CustomOutfitSlot, 1, 10);
            std::string path = getOutfitsDir() + "\\outfit_" + std::to_string(slot) + ".txt";
            std::ifstream ifs(path);
            if (!ifs.is_open()) { pushToast("No saved outfit in Slot #" + std::to_string(slot)); return true; }
            std::string line;
            int itemsLoaded = 0;
            g_appliedWardrobeHashes.clear();
            s.v2MorphValues.fill(0.0f);
            const auto& morphs = catalog::bodyMorphs();
            while (std::getline(ifs, line)) {
                std::istringstream iss(line);
                std::string kind;
                iss >> kind;
                if (kind == "item") {
                    uint32_t h = 0;
                    if ((iss >> std::hex >> h) && h != 0 && itemsLoaded < 32) {
                        R::streamAndApplyMetapedItem(localPed, h, 0u, true);
                        g_appliedWardrobeHashes.push_back(h);
                        ++itemsLoaded;
                    }
                } else if (kind == "morph") {
                    size_t idx = 0; float val = 0.0f;
                    if ((iss >> idx >> val) && std::isfinite(val) && idx < s.v2MorphValues.size()) {
                        float lo = -1.0f, hi = 1.0f;
                        if (idx < morphs.size()) { lo = morphs[idx].minVal; hi = morphs[idx].maxVal; }
                        s.v2MorphValues[idx] = std::clamp(val, lo, hi);
                    }
                } else if (kind == "scale") {
                    float sc = 1.0f;
                    if ((iss >> sc) && std::isfinite(sc)) {
                        s.v2PedScale = std::clamp(sc, 0.5f, 2.0f);
                        R::setPedMetabolismScale(localPed, s.v2PedScale);
                    }
                }
            }
            applyAllStoredMorphs(localPed, s);
            g_prevMorphIdx = -1;
            {
                std::lock_guard<std::mutex> lk(g_mutex);
                g_state.v2MorphValues = s.v2MorphValues;
                g_state.v2PedScale = s.v2PedScale;
            }
            pushToast("Loaded Outfit Slot #" + std::to_string(slot) + " (" + std::to_string(itemsLoaded) + " items)");
            return true;
        }
        case ActionId::V2EquipCarryBag: {
            if (!localPed) return true;
            constexpr int n = (int)(sizeof(kCarryBags) / sizeof(kCarryBags[0]));
            const auto& b = kCarryBags[std::clamp(s.v2CarryBagIdx, 0, n - 1)];
            bool ok = R::invEquipCarryBag(localPed, b.itemHash);
            pushToast(std::string(ok ? "Equipped 3D Bag: " : "Bag equip attempt: ") + b.label);
            return true;
        }
        case ActionId::V2RemoveCarryBag: {
            R::removeMetapedCategory(ShviGuid{ player.lo, player.hi }, R::hashes::kCatDuffelBag);
            R::removeMetapedCategory(ShviGuid{ player.lo, player.hi }, R::hashes::kCatBackpack);
            R::removeMetapedCategory(ShviGuid{ player.lo, player.hi }, R::hashes::kCatBags3D);
            R::removeMetapedCategory(ShviGuid{ player.lo, player.hi }, R::hashes::kCatBackGear);
            pushToast("Removed equipped carry bags");
            return true;
        }
        case ActionId::V2TattooApply: {
            if (g_filtTattoos.empty() || !localPed) { pushToast("Tattoo catalog loading..."); return true; }
            int idx = std::clamp(s.v2TattooItemIdx, 0, (int)g_filtTattoos.size() - 1);
            const auto& t = catalog::tattoos()[g_filtTattoos[idx]];
            bool ok = R::streamAndApplyMetapedItem(localPed, t.itemHash, 0u, true);
            pushToast(std::string(ok ? "Applying Tattoo: " : "Tattoo skipped: ") + t.name);
            return true;
        }
        case ActionId::V2TattooRemoveZone: {
            if (g_filtTattoos.empty()) { pushToast("Select a tattoo zone first"); return true; }
            const auto& t = catalog::tattoos()[g_filtTattoos[0]];
            bool ok = R::removeMetapedCategory(ShviGuid{ player.lo, player.hi }, t.catHash);
            pushToast(std::string(ok ? "Cleared tattoos in zone: " : "Could not clear zone: ") + t.zone);
            return true;
        }
        case ActionId::V2MorphApplyCurrent: {
            const auto& morphs = catalog::bodyMorphs();
            if (morphs.empty() || !localPed) { pushToast("Body morphs loading..."); return true; }
            int idx = std::clamp(s.v2MorphIdx, 0, (int)morphs.size() - 1);
            float val = std::clamp(s.v2MorphValue, morphs[idx].minVal, morphs[idx].maxVal);
            if (idx < (int)s.v2MorphValues.size()) s.v2MorphValues[idx] = val;
            {
                std::lock_guard<std::mutex> lk(g_mutex);
                g_state.v2MorphValues = s.v2MorphValues;
            }
            R::setPedBodyMorph(localPed, morphs[idx].exprHash, val);
            R::applyPedBodyMorphs(localPed);
            char msg[96]{};
            std::snprintf(msg, sizeof(msg), "Morph: %s = %.2f", morphs[idx].name.c_str(), val);
            pushToast(msg);
            return true;
        }
        case ActionId::V2MorphResetAll: {
            s.v2MorphValues.fill(0.0f);
            s.v2MorphValue = 0.0f;
            s.v2PedScale = 1.0f;
            {
                std::lock_guard<std::mutex> lk(g_mutex);
                g_state.v2MorphValues = s.v2MorphValues;
                g_state.v2MorphValue = 0.0f;
                g_state.v2PedScale = 1.0f;
            }
            if (localPed) {
                applyAllStoredMorphs(localPed, s);
                R::setPedMetabolismScale(localPed, 1.0f);
            }
            pushToast("Reset all 27 body morphs & scale to default");
            return true;
        }
        case ActionId::V2MorphPresetAthletic:
        case ActionId::V2MorphPresetHulk:
        case ActionId::V2MorphPresetCurvy: {
            const auto& morphs = catalog::bodyMorphs();
            if (morphs.empty() || !localPed) return true;
            s.v2MorphValues.fill(0.0f);
            for (size_t i = 0; i < morphs.size() && i < s.v2MorphValues.size(); ++i) {
                const std::string& nm = morphs[i].name;
                if (act == ActionId::V2MorphPresetAthletic) {
                    if (nm.find("Abs") != std::string::npos || nm.find("Shoulders") != std::string::npos ||
                        nm.find("Chest") != std::string::npos || nm.find("Bicep") != std::string::npos ||
                        nm.find("Back") != std::string::npos) s.v2MorphValues[i] = 0.75f;
                    else if (nm.find("Waist") != std::string::npos || nm.find("Belly") != std::string::npos) s.v2MorphValues[i] = -0.35f;
                } else if (act == ActionId::V2MorphPresetHulk) {
                    if (nm.find("Waist") != std::string::npos || nm.find("Belly") != std::string::npos) s.v2MorphValues[i] = 0.25f;
                    else s.v2MorphValues[i] = std::min(1.35f, morphs[i].maxVal);
                } else if (act == ActionId::V2MorphPresetCurvy) {
                    if (nm.find("Hip") != std::string::npos || nm.find("Thigh") != std::string::npos ||
                        nm.find("Butt") != std::string::npos || nm.find("Chest") != std::string::npos ||
                        nm.find("Breast") != std::string::npos) s.v2MorphValues[i] = 1.0f;
                    else if (nm.find("Waist") != std::string::npos) s.v2MorphValues[i] = -0.55f;
                }
            }
            applyAllStoredMorphs(localPed, s);
            {
                std::lock_guard<std::mutex> lk(g_mutex);
                g_state.v2MorphValues = s.v2MorphValues;
            }
            pushToast(act == ActionId::V2MorphPresetHulk ? "Applied Bodybuilder / Hulk Morph Preset!"
                    : (act == ActionId::V2MorphPresetCurvy ? "Applied Curvy Morph Preset!" : "Applied Athletic Morph Preset!"));
            return true;
        }
        case ActionId::V2ApplyPedScale: {
            if (!localPed) return true;
            float sc = std::clamp(s.v2PedScale, 0.5f, 2.0f);
            bool ok = R::setPedMetabolismScale(localPed, sc);
            if (s.playerHeightCm >= 120 && s.playerHeightCm <= 250) {
                R::setPedHeightCm(ShviGuid{ player.lo, player.hi }, static_cast<uint32_t>(s.playerHeightCm));
            }
            char msg[64]{};
            std::snprintf(msg, sizeof(msg), ok ? "Applied Ped Scale: %.2fx" : "Scale applied (%.2fx)", sc);
            pushToast(msg);
            return true;
        }
        case ActionId::V2PlayCatalogAnim: {
            if (g_filtAnims.empty()) { pushToast("Animations catalog loading..."); return true; }
            int idx = std::clamp(s.v2AnimIdx, 0, (int)g_filtAnims.size() - 1);
            const auto& a = catalog::animations()[g_filtAnims[idx]];
            g_pendingAnimDict  = a.dictHash;
            g_pendingAnimClip  = a.clipHash;
            g_pendingAnimLoop  = a.looped || s.loopEmote;
            g_pendingAnimUpper = a.upperBody || s.upperBodyOnly;
            g_pendingAnimTries = 0;
            {
                shades::engine::ScriptCtxGuard ctx;
                N::STREAMING::REQUEST_ANIM_DICT(g_pendingAnimDict);
            }
            pushToast("Streaming anim: " + a.name);
            return true;
        }
        case ActionId::V2StopCatalogAnim: {
            g_pendingAnimDict = 0;
            N::PED::CLEAR_PED_TASKS(player, false);
            if (g_activeAnimDict) {
                N::STREAMING::REMOVE_ANIM_DICT(g_activeAnimDict);
                g_activeAnimDict = 0;
            }
            pushToast("Stopped animation");
            return true;
        }
        case ActionId::V2ApplyMoveStyle: {
            if (!localPed) return true;
            constexpr int n = (int)(sizeof(kMoveStyles) / sizeof(kMoveStyles[0]));
            const auto& m = kMoveStyles[std::clamp(s.v2MoveStyleIdx, 0, n - 1)];
            if (m.hash == 0u) R::resetPedMovementStyle(localPed);
            else              R::setPedMovementStyle(localPed, m.hash);
            pushToast(std::string("Movement Style: ") + m.label);
            return true;
        }
        case ActionId::V2ResetMoveStyle: {
            if (localPed) R::resetPedMovementStyle(localPed);
            pushToast("Movement style reset to default");
            return true;
        }
        case ActionId::V2PlayAnimalVocal: {
            if (!localPed) return true;
            constexpr int n = (int)(sizeof(kAnimalVocals) / sizeof(kAnimalVocals[0]));
            const auto& v = kAnimalVocals[std::clamp(s.v2AnimalVocalIdx, 0, n - 1)];
            bool ok = R::playAnimalVocalization(localPed, v.hash);
            pushToast(std::string(ok ? "Animal Vocal: " : "Morph into an animal first for: ") + v.label);
            return true;
        }
        default:
            return false;
    }
}

void shutdown() {
    g_pendingAnimDict = 0;
    if (g_activeAnimDict) {
        N::STREAMING::REMOVE_ANIM_DICT(g_activeAnimDict);
        g_activeAnimDict = 0;
    }
}

} // namespace shades::features::wardrobe_morphs
