#include "features/spawner_fx.h"
#include "engine/crash_shield.h"
#include "engine/rage_engine.h"
#include "engine/sig_scan.h"
#include "engine/world_pools.h"
#include "natives.h"
#include "data/catalog_loader.h"
#include "data/entity_tables.h"
#include "data/gta6_tables.h"
#include "data/codename_tables.h"
#include "data/nod_presets_extra.h"
#include "data/extra_natives.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <unordered_map>
#include <unordered_set>
#include <vector>

using namespace shvi;
namespace N = shvi::natives;
namespace E = shades::engine;

namespace shades::features::spawner {

std::vector<std::string> g_vehLabels    = { "(Scanning live vehicle pool...)" };
std::vector<std::string> g_npcLabels    = { "(Scanning live NPC pool...)" };
std::vector<std::string> g_animalLabels = { "(Scanning live animal pool...)" };
std::vector<std::string> g_propLabels   = { "(Scanning live prop pool...)" };
std::vector<std::string> g_allNpcLabels    = { "(Scanning 2,400+ live NPCs...)" };
std::vector<std::string> g_allAnimalLabels = { "(Scanning 260+ live Animals...)" };

const std::vector<const char*>& vehicleCategoryLabels() {
    static const std::vector<const char*> kCats = {
        "All Vehicles",
        "Super",
        "Sports",
        "Sports Classics",
        "Muscle",
        "Coupes",
        "Sedans",
        "SUVs",
        "Compacts",
        "Off-Road",
        "Motorcycles",
        "Cycles",
        "Vans",
        "Commercial",
        "Industrial",
        "Utility",
        "Service",
        "Emergency",
        "Military",
        "Boats",
        "Helicopters",
        "Planes"
    };
    return kCats;
}

const std::vector<const char*>& npcCategoryLabels() {
    static const std::vector<const char*> kCats = {
        "All NPCs",
        "Story & Cutscene (cs_*)",
        "Police, SWAT & Military",
        "Security & Emergency",
        "Gangs, Cartel & Bikers",
        "Beach, Swim & Tourists",
        "Club, Nightlife & Sport",
        "Workers, Staff & Services",
        "Male Civilians",
        "Female Civilians",
        "Other World NPCs"
    };
    return kCats;
}

const std::vector<const char*>& animalCategoryLabels() {
    static const std::vector<const char*> kCats = {
        "All Animals",
        "Legendary & Mutated",
        "Alligators & Reptiles",
        "Big Cats, Bears & Predators",
        "Sharks, Whales & Marine",
        "Fish & Crustaceans",
        "Dogs & Domestic",
        "Deer, Boar & Land Mammals",
        "Birds & Raptors"
    };
    return kCats;
}

const std::vector<const char*>& propCategoryLabels() {
    static const std::vector<const char*> kCats = {
        "All Props",
        "Interactable & Pickups",
        "Cash, Gold & Valuables",
        "Weapons, Ammo & Crates",
        "Explosives & Barrels",
        "Doors, Safes & Terminals",
        "Stunt Ramps & Barriers",
        "Neon, Signs & Screens",
        "Beach, Club & Party",
        "Furniture, Street & Misc"
    };
    return kCats;
}

namespace {

constexpr float kDeg2Rad = 3.14159265358979323846f / 180.0f;

// Map UI category index (1..21) -> RAGE CVehicleModelInfo class ID (0..20 from mi+0x3DA & 0x1F)
static constexpr uint8_t kUiCatToVehClass[22] = {
    255, // 0: All Vehicles
    7,   // 1: Super
    6,   // 2: Sports
    5,   // 3: Sports Classics
    4,   // 4: Muscle
    3,   // 5: Coupes
    1,   // 6: Sedans
    2,   // 7: SUVs
    0,   // 8: Compacts
    9,   // 9: Off-Road
    8,   // 10: Motorcycles
    13,  // 11: Cycles
    12,  // 12: Vans
    20,  // 13: Commercial
    10,  // 14: Industrial
    11,  // 15: Utility
    17,  // 16: Service
    18,  // 17: Emergency
    19,  // 18: Military
    14,  // 19: Boats
    15,  // 20: Helicopters
    16   // 21: Planes
};

static const char* vehClassShortName(uint8_t cls) {
    switch (cls) {
        case 0:  return "Compact";
        case 1:  return "Sedan";
        case 2:  return "SUV";
        case 3:  return "Coupe";
        case 4:  return "Muscle";
        case 5:  return "Classic";
        case 6:  return "Sports";
        case 7:  return "Super";
        case 8:  return "Moto";
        case 9:  return "Off-Road";
        case 10: return "Industrial";
        case 11: return "Utility";
        case 12: return "Van";
        case 13: return "Cycle";
        case 14: return "Boat";
        case 15: return "Heli";
        case 16: return "Plane";
        case 17: return "Service";
        case 18: return "Emergency";
        case 19: return "Military";
        case 20: return "Commercial";
        default: return "Other";
    }
}

// Verified GTA6.exe RVAs & Preflight Byte Patterns extracted from GTA6.dll Spawner::s_sites
struct SiteDef {
    const char* name;
    uintptr_t   rva;
    const char* pattern;
};

constexpr uintptr_t kNativeLockObjRva  = 0xAAD44E0;
constexpr uintptr_t kCheatCarSlotRva   = 0x6A93230;
constexpr uintptr_t kStreamBucketCnt   = 0x76D5CD4;
constexpr uintptr_t kStreamBucketArr   = 0x76D5CD8;
constexpr uintptr_t kVehPoolRva        = 0xA4B9C40;
constexpr uintptr_t kPedPoolRva        = 0xA9E90E0;
constexpr uintptr_t kObjPoolRva        = 0x98F14D0;
constexpr uintptr_t kPickupDataMgrRva  = 0xABB75A0;
constexpr uintptr_t kPickupMgrRva      = 0xAAD4508;
constexpr uintptr_t kCreatePickupRva   = 0x3341CA0;
constexpr uintptr_t kRemovePickupRva   = 0x333FED0;

static constexpr SiteDef kSiteLock        = { "native lock",         0x0004B40, "41 57 41 56 56 57 55 53 48 83 EC 28 8B 69 1C 48 8B 19" };
static constexpr SiteDef kSiteUnlock      = { "native unlock",       0x4D9DAB0, "48 8B 01 FF 49 10 75 2A 49 B8 00 00 00 00 FF FF FF FF" };
static constexpr SiteDef kSiteStreamReq   = { "stream request",      0x3B25440, "56 48 83 EC 60 89 54 24 48 48 89 CE F7 D2 66 C7 01 00 00" };
static constexpr SiteDef kSiteStreamReady = { "stream loaded test",  0x51E7FF0, "56 48 83 EC 20 48 89 CE E8 ?? ?? ?? ?? 84 C0 74 0D 48 89 F1" };
static constexpr SiteDef kSiteStreamRel   = { "stream release",      0x52D56F0, "56 48 83 EC 20 0F B7 01 A9 FF 3F 00 00 75 06 48 83 C4 20 5E C3" };
static constexpr SiteDef kSiteCheatCar    = { "cheat veh spawner",   0x3011D30, "56 48 81 EC E0 07 00 00 C5 F8 29 B4 24 D0 07 00 00" };
static constexpr SiteDef kSitePedInit     = { "ped desc init",       0x09AC2E0, "56 57 48 83 EC 38 C5 F8 29 74 24 20 31 FF 48 89 CE 66 89 39" };
static constexpr SiteDef kSitePedQueue    = { "ped creation queue",  0x0C4FF40, "41 57 41 56 41 55 41 54 56 57 55 53 48 81 EC 78 02 00 00" };
static constexpr SiteDef kSiteObjInit     = { "obj desc init",       0x086E840, "56 57 48 83 EC 28 48 89 D6 BA FF FF 3F 00 48 89 CF E8" };
static constexpr SiteDef kSiteObjQueue    = { "obj creation queue",  0x1276FA0, "48 81 EC B8 00 00 00 4C 8B 94 24 E0 00 00 00 48 89 C8" };
static constexpr SiteDef kSiteObjReq      = { "obj stream req",      0x0C528F0, "56 57 55 53 48 83 EC 28 44 89 CB 44 89 C5 48 89 D7 48 89 CE E8" };
static constexpr SiteDef kSiteObjReady    = { "obj stream ready",    0x4FC59D0, "41 56 56 57 53 48 83 EC 28 48 8B 31 48 85 F6 74 65 0F B6 41 09" };
static constexpr SiteDef kSiteObjRel      = { "obj stream release",  0x501E9E0, "56 57 48 83 EC 28 48 8B 31 48 85 F6 75 07 48 83 C4 28 5F 5E C3" };

struct ResolvedSites {
    bool checked = false;
    bool lockOk = false;
    bool vehOk  = false;
    bool pedOk  = false;
    bool objOk  = false;
    uintptr_t lockFn = 0, unlockFn = 0;
    uintptr_t streamReqFn = 0, streamReadyFn = 0, streamRelFn = 0;
    uintptr_t cheatCarFn = 0;
    uintptr_t pedInitFn = 0, pedQueueFn = 0;
    uintptr_t objInitFn = 0, objQueueFn = 0;
    uintptr_t objReqFn = 0, objReadyFn = 0, objRelFn = 0;
};

static ResolvedSites g_sites;

static uintptr_t verifySite(const SiteDef& s) {
    uintptr_t base = E::mainModule().base;
    if (!base) return 0;
    uintptr_t addr = base + s.rva;
    if (E::matchPatternAt(addr, s.pattern)) return addr;
    // Fallback pattern scan in .text if RVA shifted slightly
    uintptr_t found = E::scanText(s.pattern);
    if (found) {
        char logBuf[192]{};
        std::snprintf(logBuf, sizeof(logBuf), "[ShadesMenu] Spawner site '%s' resolved via fallback scan at +0x%llX",
            s.name, (unsigned long long)(found - base));
        shviLog(logBuf);
        return found;
    }
    {
        char logBuf[192]{};
        std::snprintf(logBuf, sizeof(logBuf), "[ShadesMenu] Spawner site '%s' FAILED match at +0x%llX",
            s.name, (unsigned long long)s.rva);
        shviLog(logBuf);
    }
    return 0;
}

static void ensureSitesChecked() {
    if (g_sites.checked) return;
    if (!E::mainModule().base) return; // Wait until game_scarlett_master.exe image is mapped
    g_sites.checked = true;
    g_sites.lockFn        = verifySite(kSiteLock);
    g_sites.unlockFn      = verifySite(kSiteUnlock);
    g_sites.streamReqFn   = verifySite(kSiteStreamReq);
    g_sites.streamReadyFn = verifySite(kSiteStreamReady);
    g_sites.streamRelFn   = verifySite(kSiteStreamRel);
    g_sites.cheatCarFn    = verifySite(kSiteCheatCar);
    g_sites.pedInitFn     = verifySite(kSitePedInit);
    g_sites.pedQueueFn    = verifySite(kSitePedQueue);
    g_sites.objInitFn     = verifySite(kSiteObjInit);
    g_sites.objQueueFn    = verifySite(kSiteObjQueue);
    g_sites.objReqFn      = verifySite(kSiteObjReq);
    g_sites.objReadyFn    = verifySite(kSiteObjReady);
    g_sites.objRelFn      = verifySite(kSiteObjRel);

    g_sites.lockOk = (g_sites.lockFn != 0 && g_sites.unlockFn != 0);
    g_sites.vehOk  = g_sites.lockOk && g_sites.streamReqFn && g_sites.streamReadyFn && g_sites.streamRelFn && g_sites.cheatCarFn;
    g_sites.pedOk  = g_sites.lockOk && g_sites.streamReqFn && g_sites.streamReadyFn && g_sites.streamRelFn && g_sites.pedInitFn && g_sites.pedQueueFn;
    g_sites.objOk  = g_sites.lockOk && g_sites.objReqFn && g_sites.objReadyFn && g_sites.objRelFn && g_sites.objInitFn && g_sites.objQueueFn;

    {
        char logBuf[128]{};
        std::snprintf(logBuf, sizeof(logBuf), "[ShadesMenu] Spawner sites: lock=%d veh=%d ped=%d obj=%d",
            g_sites.lockOk ? 1 : 0, g_sites.vehOk ? 1 : 0, g_sites.pedOk ? 1 : 0, g_sites.objOk ? 1 : 0);
        shviLog(logBuf);
    }
}

struct ModelRec {
    uint64_t    key64       = 0;
    uint32_t    hash32      = 0;
    uint32_t    packed      = 0;
    uint8_t     cat         = 0;
    uint8_t     interactTag = 0; // Prop interactable property: 0=none, 1=[PICKUP], 2=[LOOT], 3=[EXPLOSIVE], 4=[DOOR/SAFE], 5=[INTERACT]
    std::string label;
};

static std::vector<ModelRec> g_allVehs, g_allNpcs, g_allAnimals, g_allProps;
static std::vector<ModelRec> g_filtVehs, g_filtNpcs, g_filtAnimals, g_filtProps;
static std::unordered_map<uint32_t, std::pair<uint64_t, uint32_t>> g_allObjHashToKey; // hash32 -> {key64, packed} for all 26k live objects
static std::unordered_set<uint32_t> g_pickupModelHashes;
static std::unordered_set<uint32_t> g_allPickupHashes;
static std::vector<uint32_t>        g_weaponPickupHashes;
struct TrackedPickup {
    uintptr_t placement = 0;
    uintptr_t vtable    = 0;
};
static std::vector<TrackedPickup>   g_spawnedPickups;

static void trackSpawnedPickup(uintptr_t placement) {
    if (placement < 0x10000ULL) return;
    uintptr_t vt = 0;
    E::safeRead<uintptr_t>(placement, vt);
    g_spawnedPickups.push_back(TrackedPickup{ placement, vt });
}

static bool isTrackedPickupStillLive(const TrackedPickup& tp) {
    if (tp.placement < 0x10000ULL || tp.vtable < 0x10000ULL) return false;
    const auto& gm = E::mainModule();
    if (!gm.base || tp.vtable < gm.base || tp.vtable >= gm.base + gm.size) return false;
    uintptr_t curVt = 0;
    if (!E::safeRead<uintptr_t>(tp.placement, curVt)) return false;
    return curVt == tp.vtable;
}

static bool g_enumerated = false;
static bool g_catalogRelabeled = false;
static int  g_enumRetryTicks = 42; // Stagger pool scan ~0.3s after boot so Tick #1 never stalls GTA VI!
static int  g_enumAttempts = 0;
static int  g_curVehCat = -1, g_curNpcCat = -1, g_curAnimalCat = -1, g_curPropCat = -1;

static std::unordered_map<uint32_t, const char*> g_propNameMap;
static std::unordered_map<uint32_t, const char*> g_charNameMap;

static bool strContainsCI(const std::string& hay, const char* needle) {
    if (!needle || !*needle) return false;
    size_t nlen = std::strlen(needle);
    if (nlen > hay.size()) return false;
    for (size_t i = 0; i + nlen <= hay.size(); ++i) {
        bool ok = true;
        for (size_t j = 0; j < nlen; ++j) {
            if (std::tolower((unsigned char)hay[i + j]) != std::tolower((unsigned char)needle[j])) { ok = false; break; }
        }
        if (ok) return true;
    }
    return false;
}

static void buildStaticNameMaps() {
    if (!g_propNameMap.empty()) return;
    for (const char* nm : data::kPropObjectNames) {
        g_propNameMap[E::joaat(nm)] = nm;
    }
    for (const auto& cs : data::kCharSwapPresets) {
        g_charNameMap[cs.hash32] = cs.label;
    }
}

static bool lookupStreamPackedId(uint64_t key64, uint32_t& outPacked) {
    uintptr_t base = E::mainModule().base;
    if (!base || key64 == 0) return false;
    uint32_t nBuckets = 0;
    if (!E::safeRead<uint32_t>(base + kStreamBucketCnt, nBuckets) || nBuckets == 0 || nBuckets > 0xFFFFFu) return false;
    uint64_t bi = key64 % static_cast<uint64_t>(nBuckets);
    uintptr_t b = base + kStreamBucketArr + static_cast<uintptr_t>(bi * 0x58ULL);
    uint32_t cnt = 0;
    uintptr_t keysPtr = 0, valsPtr = 0;
    if (!E::safeRead<uint32_t>(b + 0x04, cnt) || cnt == 0 || cnt > 0xFFFFu) return false;
    if (!E::safeRead<uintptr_t>(b + 0x08, keysPtr) || keysPtr < 0x10000ULL) return false;
    if (!E::safeRead<uintptr_t>(b + 0x18, valsPtr) || valsPtr < 0x10000ULL) return false;
    for (uint32_t i = 0; i < cnt; ++i) {
        uint64_t k = 0;
        if (!E::safeRead<uint64_t>(keysPtr + i * 8, k)) break;
        if (k == key64) {
            return E::safeRead<uint32_t>(valsPtr + i * 4, outPacked);
        }
    }
    return false;
}

static bool isBlacklistedVehHash(uint32_t h) {
    return h == 0x4C3FFF49u || h == 0x070DA056u || h == 0x2BD3B846u ||
           h == 0x457926D1u || h == 0x59B35F0Cu || h == 0xFE6D9E0Bu;
}

static bool anyCI(const std::string& hay, std::initializer_list<const char*> needles) {
    for (const char* n : needles) {
        if (strContainsCI(hay, n)) return true;
    }
    return false;
}

static uint8_t classifyNpcSubcat(const std::string& label, bool isStory) {
    if (isStory || label.rfind("cs_", 0) == 0 || strContainsCI(label, "[Story]"))
        return 1; // Story & Cutscene (cs_*)
    if (anyCI(label, { "cop", "police", "swat", "noose", "sheriff", "deputy", "trooper", "marshal",
                       "ranger", "patrol", "detective", "fbi", "fib", "cia", "iaa", "army",
                       "marine", "military", "soldier", "national_guard", "tactical", "s_m_y_cop",
                       "s_f_y_cop", "s_m_m_armoured", "s_m_y_army", "s_m_y_swat", "s_m_y_ranger",
                       "s_m_y_sheriff", "coastguard", "coast_guard", "border" }))
        return 2; // Police, SWAT & Military
    if (anyCI(label, { "security", "guard", "bouncer", "paramedic", "medic", "ems", "fireman",
                       "firefighter", "doctor", "nurse", "lifeguard", "baywatch", "prison",
                       "parole", "corrections", "s_m_m_security", "s_m_y_fireman", "s_m_m_paramedic" }))
        return 3; // Security & Emergency
    if (anyCI(label, { "gang", "cartel", "biker", "lost", "vagos", "ballas", "mafia", "mob",
                       "thug", "dealer", "hitman", "merc", "smuggl", "robber", "criminal",
                       "inmate", "convict", "g_m_", "g_f_", "kingfisher", "san4san", "gravelli",
                       "guardia", "polilla", "youngin", "pill", "jackal", "outlaw", "bandit" }))
        return 4; // Gangs, Cartel & Bikers
    if (anyCI(label, { "beach", "swim", "bikini", "surf", "tourist", "resort", "sunbath",
                       "jet_ski", "jetski", "pool", "yacht", "cruise", "vacation", "springbreak",
                       "diver", "scuba", "boater" }))
        return 5; // Beach, Swim & Tourists
    if (anyCI(label, { "club", "nightlife", "party", "dj", "dancer", "stripper", "bartender",
                       "vip", "hiphop", "rapper", "rave", "activewear", "sport", "golfer",
                       "runner", "jogger", "cyclist", "skater", "fitness", "gym", "yoga",
                       "hiker", "tennis", "bball", "boxer", "wrestler", "musician", "singer" }))
        return 6; // Club, Nightlife & Sport
    if (anyCI(label, { "worker", "construct", "mechanic", "dock", "trucker", "driver", "pilot",
                       "captain", "chef", "cook", "waiter", "waitress", "server", "barista",
                       "clerk", "cashier", "janitor", "cleaner", "gardener", "farmer", "rancher",
                       "fisher", "logger", "miner", "mail", "postal", "delivery", "valet",
                       "maid", "housekeep", "bellhop", "concierge", "pilot", "steward",
                       "s_m_", "s_f_", "shopkeep", "vendor", "technician", "engineer", "scientist",
                       "lawyer", "business", "exec", "banker", "realtor", "reporter", "camera" }))
        return 7; // Workers, Staff & Services
    if (label.rfind("a_m_", 0) == 0 || label.rfind("u_m_", 0) == 0 ||
        anyCI(label, { "_m_", "male", "man", "guy", "dude", "boy", "bro" }))
        return 8; // Male Civilians
    if (label.rfind("a_f_", 0) == 0 || label.rfind("u_f_", 0) == 0 ||
        anyCI(label, { "_f_", "female", "woman", "girl", "lady" }))
        return 9; // Female Civilians
    return 10; // Other World NPCs
}

static uint8_t classifyAnimalSubcat(const std::string& label, bool isRare) {
    if (isRare) return 1; // Legendary & Mutated
    if (anyCI(label, { "gator", "alligator", "croc", "caiman", "iguana", "lizard", "gecko",
                       "anole", "skink", "snake", "python", "boa", "viper", "rattler", "moccasin",
                       "cottonmouth", "cobra", "tortoise", "terrapin", "frog", "toad", "salamander",
                       "newt", "chameleon", "tegu", "komodo", "crr_" }))
        return 2; // Alligators & Reptiles
    if (anyCI(label, { "panther", "cougar", "puma", "jaguar", "leopard", "lion", "tiger",
                       "bobcat", "lynx", "bear", "wolf", "coyote", "fox", "hyena", "badger",
                       "wolverine", "weasel", "mink", "otter" }))
        return 3; // Big Cats, Bears & Predators
    if (anyCI(label, { "shark", "whale", "orca", "dolphin", "porpoise", "manatee", "seal",
                       "sea_lion", "sealion", "walrus", "stingray", "manta", "ray", "sea_turtle",
                       "seaturtle", "turtle", "jellyfish", "octopus", "squid", "cuttlefish" }))
        return 4; // Sharks, Whales & Marine
    if (anyCI(label, { "fish", "bass", "snapper", "grouper", "tarpon", "snook", "marlin",
                       "sailfish", "tuna", "mahi", "barracuda", "gar", "catfish", "trout",
                       "salmon", "pike", "perch", "bream", "carp", "mullet", "flounder", "eel",
                       "moray", "piranha", "crab", "lobster", "shrimp", "crayfish", "clam",
                       "oyster", "starfish", "urchin", "conch", "crf_", "cra_" }))
        return 5; // Fish & Crustaceans
    if (anyCI(label, { "dog", "hound", "pug", "poodle", "retriever", "shepherd", "rottweiler",
                       "husky", "terrier", "bulldog", "chihuahua", "pitbull", "doberman",
                       "beagle", "collie", "spaniel", "dachshund", "corgi", "labrador", "mutt",
                       "cat", "kitten", "horse", "pony", "donkey", "mule", "cow", "bull", "calf",
                       "pig", "hog", "sheep", "ram", "goat", "chicken", "rooster", "hen" }))
        return 6; // Dogs & Domestic
    if (anyCI(label, { "deer", "buck", "doe", "fawn", "elk", "moose", "boar", "peccary",
                       "raccoon", "opossum", "possum", "skunk", "armadillo", "squirrel",
                       "chipmunk", "rabbit", "hare", "beaver", "muskrat", "rat", "mouse",
                       "bat", "monkey", "chimp", "ape", "capybara", "tapir", "sloth", "crm_" }))
        return 7; // Deer, Boar & Land Mammals
    if (anyCI(label, { "bird", "eagle", "hawk", "falcon", "osprey", "vulture", "condor", "owl",
                       "flamingo", "pelican", "heron", "egret", "ibis", "spoonbill", "stork",
                       "crane", "seagull", "gull", "tern", "albatross", "cormorant", "duck",
                       "goose", "swan", "turkey", "quail", "pheasant", "pigeon", "dove", "crow",
                       "raven", "jay", "cardinal", "robin", "sparrow", "finch", "parrot",
                       "macaw", "cockatoo", "toucan", "peacock", "woodpecker", "kingfisher",
                       "hummingbird", "crb_" }))
        return 8; // Birds & Raptors
    return 7; // Default land wildlife
}

static uint8_t classifyPropInteractTag(const std::string& name, bool isEnginePickup, bool isLoot) {
    if (isEnginePickup || anyCI(name, { "pickup", "medkit", "med_kit", "firstaid", "first_aid",
                                        "health", "armour", "armor", "vest", "ammo", "magazine",
                                        "pistol", "rifle", "shotgun", "smg", "sniper", "knife",
                                        "machete", "bat_", "crowbar", "grenade", "molotov",
                                        "briefcase", "duffel", "backpack", "keycard", "key_card",
                                        "carkey", "phone", "smartphone", "pill_bottle", "syringe",
                                        "cash_pile", "cash_stack", "money_bag", "gold_bar",
                                        "cocaine", "weed_brick", "meth_", "drug_" }))
        return 1; // [PICKUP]
    if (isLoot)
        return 2; // [LOOT]
    if (anyCI(name, { "barrel_exp", "exp_barrel", "propane", "gas_tank", "gastank", "gas_can",
                      "gascan", "jerrycan", "fuel_tank", "fuel_drum", "tnt", "c4_", "bomb",
                      "explos", "firework", "mine_", "canister", "cylinder_gas", "oiltank",
                      "gas_pump", "petrol" }))
        return 3; // [EXPLOSIVE]
    if (anyCI(name, { "door", "gate", "safe", "vault", "keypad", "key_pad", "lock", "padlock",
                      "shutter", "hatch", "atm_", "_atm", "cash_reg", "register", "turnstile",
                      "barrier_arm", "elevator" }))
        return 4; // [DOOR/SAFE]
    if (anyCI(name, { "arcade", "vending", "vend_", "jukebox", "dj_deck", "turntable", "pool_table",
                      "billiard", "slot_machine", "roulette", "blackjack", "poker", "chair",
                      "stool", "couch", "sofa", "bench", "bed_", "lounger", "hammock", "ladder",
                      "computer", "laptop", "terminal", "monitor", "tv_", "_tv", "television",
                      "radio", "boombox", "speaker", "switch", "lever", "button", "chest",
                      "crate", "box_wood", "cooler", "grill", "bbq", "fridge", "microwave",
                      "coffee_mach", "toilet", "sink", "shower", "telescope", "camera", "guitar",
                      "piano", "drumkit", "mic_", "microphone", "bong", "bottle", "beer", "wine",
                      "cocktail", "drink", "cup_", "food", "burger", "pizza", "donut", "snack",
                      "bag", "suitcase", "luggage", "toolbox", "trolley", "cart", "wheelbarrow",
                      "cone", "bin", "trash", "dumpster", "hydrant" }))
        return 5; // [INTERACT]
    return 0;
}

static const char* interactTagBadge(uint8_t tag) {
    switch (tag) {
        case 1: return "[PICKUP] ";
        case 2: return "[LOOT] ";
        case 3: return "[EXPLOSIVE] ";
        case 4: return "[DOOR/SAFE] ";
        case 5: return "[INTERACT] ";
        default: return "";
    }
}

static uint8_t classifyPropSubcat(const std::string& label, uint8_t interactTag) {
    if (anyCI(label, { "cash", "money", "gold", "jewel", "diamond", "watch", "ring", "necklace",
                       "art_", "painting", "statue", "trophy", "bullion", "bond", "chip", "poker",
                       "drug", "coke", "cocaine", "weed", "meth", "pill", "briefcase", "duffel" }))
        return 2; // Cash, Gold & Valuables
    if (anyCI(label, { "weapon", "gun", "pistol", "rifle", "shotgun", "smg", "sniper", "ammo",
                       "bullet", "shell", "holster", "crate", "mil_", "military", "army", "armor",
                       "armour", "vest", "helmet", "medkit", "firstaid", "health", "pickup" }))
        return 3; // Weapons, Ammo & Crates
    if (interactTag == 3 || anyCI(label, { "barrel", "propane", "gas_", "fuel", "jerrycan",
                                           "bomb", "c4", "explos", "firework", "tnt", "canister",
                                           "cylinder", "petrol", "oil_drum" }))
        return 4; // Explosives & Barrels
    if (interactTag == 4 || anyCI(label, { "door", "gate", "safe", "vault", "keypad", "lock",
                                           "shutter", "hatch", "atm", "register", "terminal",
                                           "computer", "laptop", "server", "panel", "switch" }))
        return 5; // Doors, Safes & Terminals
    if (anyCI(label, { "ramp", "jump", "stunt", "loop", "tube", "barrier", "bollard", "cone",
                       "jersey", "barricade", "fence", "wall", "bridge", "scaffold", "platform",
                       "container", "shipping", "tire_wall", "tyre_wall" }))
        return 6; // Stunt Ramps & Barriers
    if (anyCI(label, { "neon", "sign", "screen", "billboard", "poster", "banner", "display",
                       "tv_", "_tv", "monitor", "led_", "light", "lamp", "spotlight", "stage",
                       "marquee", "le_screen" }))
        return 7; // Neon, Signs & Screens
    if (anyCI(label, { "beach", "surf", "umbrella", "parasol", "palm", "towel", "cooler",
                       "lounger", "pool", "float", "flamingo", "club", "bar_", "dj", "speaker",
                       "boombox", "jukebox", "bottle", "beer", "wine", "drink", "cocktail",
                       "party", "disco", "arcade", "slot", "guitar", "grill", "bbq" }))
        return 8; // Beach, Club & Party
    return 9; // Furniture, Street & Misc
}

static void scanPickupDataManager() {
    g_pickupModelHashes.clear();
    g_allPickupHashes.clear();
    g_weaponPickupHashes.clear();

    uintptr_t base = E::mainModule().base;
    if (!base) return;
    uintptr_t mgr = 0;
    if (!E::safeRead<uintptr_t>(base + kPickupDataMgrRva, mgr) || mgr < 0x10000ULL) {
        shviLog("[ShadesMenu] PickupData scan: mgr ptr not ready yet");
        return;
    }
    uintptr_t arr = 0;
    uint16_t count = 0;
    if (!E::safeRead<uintptr_t>(mgr + 0x58, arr) || arr < 0x10000ULL) {
        shviLog("[ShadesMenu] PickupData scan: arr ptr not ready yet");
        return;
    }
    if (!E::safeRead<uint16_t>(mgr + 0x60, count) || count == 0 || count > 32768u) {
        char buf[128]{};
        std::snprintf(buf, sizeof(buf), "[ShadesMenu] PickupData scan: unexpected count=%u", (unsigned)count);
        shviLog(buf);
        return;
    }

    const uint32_t defaultPistolKit = E::joaat("WEAPONKIT_PISTOL_SERVICE_001");
    bool hasDefaultPistol = false;

    for (uint16_t i = 0; i < count; ++i) {
        uintptr_t entry = arr + static_cast<uintptr_t>(i) * 0x68ULL;
        uint32_t pickupHash = 0;
        uintptr_t dataPtr = 0;
        uint32_t typeTag = 0;
        if (!E::safeRead<uint32_t>(entry + 0x00, pickupHash) || pickupHash == 0) continue;
        if (!E::safeRead<uintptr_t>(entry + 0x08, dataPtr) || dataPtr < 0x10000ULL) continue;
        if (!E::safeRead<uint32_t>(entry + 0x18, typeTag)) continue;

        if (typeTag != 0xC38FD3EFu && typeTag != 0x2740FCEBu) continue;
        g_allPickupHashes.insert(pickupHash);

        // Extract weapon pickups (typeTag == 0xC38FD3EF with weapon reward array at dataPtr + 0x18 / count +0x20)
        if (typeTag == 0xC38FD3EFu) {
            uintptr_t wArr = 0;
            uint16_t wCnt = 0;
            if (E::safeRead<uintptr_t>(dataPtr + 0x18, wArr) && wArr >= 0x10000ULL &&
                E::safeRead<uint16_t>(dataPtr + 0x20, wCnt) && wCnt > 0 && wCnt <= 64u) {
                if (pickupHash == defaultPistolKit) hasDefaultPistol = true;
                else g_weaponPickupHashes.push_back(pickupHash);
            }
        }

        // Extract associated prop model hashes (dataPtr + 0x28 ptr, +0x30 count) -> marks props [PICKUP]!
        uintptr_t mArr = 0;
        uint16_t mCnt = 0;
        if (E::safeRead<uintptr_t>(dataPtr + 0x28, mArr) && mArr >= 0x10000ULL &&
            E::safeRead<uint16_t>(dataPtr + 0x30, mCnt) && mCnt > 0 && mCnt <= 16u) {
            uint16_t cap = std::min<uint16_t>(mCnt, 8u);
            for (uint16_t m = 0; m < cap; ++m) {
                uint32_t mh = 0;
                if (E::safeRead<uint32_t>(mArr + static_cast<uintptr_t>(m) * 4ULL, mh) && mh != 0) {
                    g_pickupModelHashes.insert(mh);
                }
            }
        }
    }
    if (hasDefaultPistol) {
        g_weaponPickupHashes.insert(g_weaponPickupHashes.begin(), defaultPistolKit);
    }

    char logBuf[160]{};
    std::snprintf(logBuf, sizeof(logBuf), "[ShadesMenu] PickupData scan: total=%zu weaponPickups=%zu pickupPropModels=%zu",
        g_allPickupHashes.size(), g_weaponPickupHashes.size(), g_pickupModelHashes.size());
    shviLog(logBuf);
}

static bool walkModelPoolSlice(uintptr_t poolRva, uint32_t expectedElemSz, uint8_t expectedType, int mode,
                               uint32_t& cursor, uint32_t maxSlots) {
    uintptr_t base = E::mainModule().base;
    if (!base) return true;
    uintptr_t pool = 0;
    if (!E::safeRead<uintptr_t>(base + poolRva, pool) || pool < 0x10000ULL) return true;
    uintptr_t elements = 0, flagsArr = 0;
    uint32_t elemSize = 0, capacity = 0, validMask = 0;
    if (!E::safeRead<uintptr_t>(pool + 0x00, elements) || elements < 0x10000ULL) return true;
    if (!E::safeRead<uint32_t>(pool + 0x08, elemSize) || elemSize != expectedElemSz) return true;
    if (!E::safeRead<uint32_t>(pool + 0x0C, capacity) || capacity == 0 || capacity > 0x40000u) return true;
    if (!E::safeRead<uintptr_t>(pool + 0x28, flagsArr) || flagsArr < 0x10000ULL) return true;
    if (!E::safeRead<uint32_t>(pool + 0x30, validMask) || validMask == 0) return true;

    const uint32_t endIdx = (maxSlots == 0u || cursor > capacity - std::min(capacity, maxSlots))
                                ? capacity
                                : (cursor + maxSlots);
    for (uint32_t i = cursor; i < endIdx; ++i) {
        uint32_t fl = 0;
        if (!E::safeRead<uint32_t>(flagsArr + i * 4, fl)) { cursor = capacity; return true; }
        if ((fl & validMask) != validMask) continue;

        uintptr_t mi = elements + static_cast<uintptr_t>(i) * static_cast<uintptr_t>(elemSize);
        uint32_t packed = 0, hash32 = 0;
        uint64_t key64 = 0;
        uint8_t  mtype = 0;
        if (!E::safeRead<uint32_t>(mi + 0x5C, packed)) continue;
        if (!E::safeRead<uint64_t>(mi + 0x60, key64) || key64 == 0) continue;
        if (!E::safeRead<uint32_t>(mi + 0x68, hash32) || hash32 == 0) continue;
        if (!E::safeRead<uint8_t>(mi + 0x99, mtype)) continue;
        // CRITICAL: GTA6 CBaseModelInfo::m_type lives in the low 3 bits (mtype & 0x07)!
        if ((mtype & 0x07u) != expectedType) continue;
        if ((packed & 0x3FFFFFu) == 0x3FFFFFu) continue;

        ModelRec rec{ key64, hash32, packed, 0, 0, {} };
        char hexBuf[48];

        if (mode == 0) {
            // Vehicle: filter unspawnable train/trailer types & blacklisted hashes, extract real vehicle class
            if (isBlacklistedVehHash(hash32)) continue;
            uint8_t rawCls = 0;
            uint32_t vType = 0;
            if (!E::safeRead<uint8_t>(mi + 0x3DA, rawCls)) continue;
            if (!E::safeRead<uint32_t>(mi + 0x1DC, vType)) continue;
            uint8_t vCls = rawCls & 0x1Fu;
            if (vType == 12u || vType == 13u || vCls == 21u) continue;
            rec.cat = vCls;

            const char* nm = catalog::findVehicleName(key64);
            if (!nm) nm = data::lookupVehicleByModel(key64);
            if (!nm) nm = data::lookupVehicleByModel(static_cast<uint64_t>(hash32));
            if (!nm) nm = data::lookupVehicleByDisplay(hash32);
            if (!nm) {
                Hash disp = N::VEHICLE::GET_DISPLAY_NAME_FROM_VEHICLE_MODEL(key64);
                if (disp != 0) nm = data::lookupVehicleByDisplay(disp);
            }
            if (!nm) {
                std::snprintf(hexBuf, sizeof(hexBuf), "%s 0x%08X", vehClassShortName(vCls), hash32);
                rec.label = hexBuf;
            } else {
                rec.label = nm;
            }
            g_allVehs.push_back(std::move(rec));
        } else if (mode == 1) {
            // Ped vs Animal: check external 2,714-ped catalog first, then entity_tables, 509 species, and 610 codenames
            uint32_t speciesHash = 0;
            E::safeRead<uint32_t>(mi + 0x264, speciesHash);
            const char* catPedName = catalog::findPedName(key64);
            const char* catPedKind = catalog::findPedCategory(key64);
            const auto* an = data::lookupAnimal(hash32);
            if (!an) an = data::lookupAnimal(key64);
            const char* spName = (speciesHash != 0u && speciesHash != 0xF6A70676u)
                ? data::lookupAnimalSpecies(speciesHash) : nullptr;
            const char* codeNm = data::lookupPedCodename(hash32);
            bool isAnimal = (an != nullptr) || (spName != nullptr) ||
                (catPedKind && std::strcmp(catPedKind, "animal") == 0) ||
                (speciesHash != 0u && speciesHash != 0xF6A70676u);

            if (isAnimal) {
                bool isRare = false;
                if (an) {
                    if (an->rarity == data::AnimalRarity::Legendary) { rec.label = std::string("[LEG] ") + an->name; isRare = true; }
                    else if (an->rarity == data::AnimalRarity::Mutated) { rec.label = std::string("[MUT] ") + an->name; isRare = true; }
                    else rec.label = an->name;
                } else if (catPedName && catPedName[0]) {
                    rec.label = catPedName;
                } else if (spName && codeNm) {
                    rec.label = std::string(spName) + " (" + codeNm + ")";
                } else if (spName) {
                    std::snprintf(hexBuf, sizeof(hexBuf), "%s (%04X)", spName, hash32 & 0xFFFFu);
                    rec.label = hexBuf;
                } else if (codeNm) {
                    rec.label = codeNm;
                } else {
                    std::snprintf(hexBuf, sizeof(hexBuf), "Animal 0x%08X", hash32);
                    rec.label = hexBuf;
                }
                rec.cat = classifyAnimalSubcat(rec.label, isRare);
                g_allAnimals.push_back(std::move(rec));
            } else {
                auto itC = g_charNameMap.find(hash32);
                if (itC != g_charNameMap.end()) {
                    rec.label = std::string("[Story] ") + itC->second;
                    rec.cat = 1;
                } else if (catPedName && catPedName[0]) {
                    rec.label = catPedName;
                    rec.cat = classifyNpcSubcat(rec.label, false);
                } else {
                    const char* npcNm = data::lookupNpcByModel(key64);
                    if (!npcNm) npcNm = data::lookupNpcByModel(static_cast<uint64_t>(hash32));
                    if (npcNm) {
                        rec.label = npcNm;
                        rec.cat = classifyNpcSubcat(rec.label, false);
                    } else if (codeNm) {
                        rec.label = codeNm;
                        rec.cat = classifyNpcSubcat(rec.label, false);
                    } else {
                        std::snprintf(hexBuf, sizeof(hexBuf), "NPC 0x%08X", hash32);
                        rec.label = hexBuf;
                        rec.cat = 10;
                    }
                }
                g_allNpcs.push_back(std::move(rec));
            }
        } else if (mode == 2) {
            // Index EVERY live CBaseModelInfo object (hash32 -> key64, packed) so Scene Studio's 26k Props browser spawns exact models!
            g_allObjHashToKey[hash32] = { key64, packed };
            // Prop / Object: resolve via prop table, loot table, AND live engine CPickupDataManager!
            auto itP = g_propNameMap.find(hash32);
            const char* lootNm = data::lookupLootByModel(hash32);
            const bool isEnginePickup = (g_pickupModelHashes.find(hash32) != g_pickupModelHashes.end());
            if (itP != g_propNameMap.end() || lootNm != nullptr || isEnginePickup) {
                std::string rawName;
                if (lootNm && itP != g_propNameMap.end()) {
                    rawName = std::string(lootNm) + " (" + itP->second + ")";
                } else if (lootNm) {
                    rawName = lootNm;
                } else if (itP != g_propNameMap.end()) {
                    rawName = itP->second;
                } else {
                    std::snprintf(hexBuf, sizeof(hexBuf), "Pickup Prop 0x%08X", hash32);
                    rawName = hexBuf;
                }
                rec.interactTag = classifyPropInteractTag(rawName, isEnginePickup, lootNm != nullptr);
                rec.cat = classifyPropSubcat(rawName, rec.interactTag);
                rec.label = std::string(interactTagBadge(rec.interactTag)) + rawName;
                g_allProps.push_back(std::move(rec));
            }
        }
    }
    cursor = endIdx;
    return cursor >= capacity;
}

static void walkModelPool(uintptr_t poolRva, uint32_t expectedElemSz, uint8_t expectedType, int mode) {
    uint32_t cursor = 0;
    walkModelPoolSlice(poolRva, expectedElemSz, expectedType, mode, cursor, 0u);
}

static bool isHexFallbackLabel(const std::string& s) {
    return s.find(" 0x") != std::string::npos;
}

static void sortAllPools() {
    auto cmpNamedFirst = [](const ModelRec& a, const ModelRec& b) {
        bool aHex = isHexFallbackLabel(a.label);
        bool bHex = isHexFallbackLabel(b.label);
        if (aHex != bHex) return !aHex;
        return a.label < b.label;
    };
    std::sort(g_allVehs.begin(), g_allVehs.end(), cmpNamedFirst);
    std::sort(g_allNpcs.begin(), g_allNpcs.end(), cmpNamedFirst);
    std::sort(g_allAnimals.begin(), g_allAnimals.end(), cmpNamedFirst);
    std::sort(g_allProps.begin(), g_allProps.end(), cmpNamedFirst);
}

static void rebuildFilteredCategory(int which, int catIdx, int& modelIdxRef) {
    if (which == 0) {
        g_filtVehs.clear();
        std::vector<std::string> tmp;
        int ci = std::clamp(catIdx, 0, 21);
        uint8_t wantCls = kUiCatToVehClass[ci];
        for (const auto& r : g_allVehs) {
            if (ci == 0 || r.cat == wantCls) {
                g_filtVehs.push_back(r);
                if (ci == 0) tmp.push_back(r.label + " [" + vehClassShortName(r.cat) + "]");
                else         tmp.push_back(r.label);
            }
        }
        if (tmp.empty()) tmp.push_back("(No vehicles in this category)");
        if (modelIdxRef >= (int)tmp.size()) modelIdxRef = 0;
        { std::lock_guard<std::mutex> lk(g_mutex); g_vehLabels = std::move(tmp); }
        g_curVehCat = ci;
    } else if (which == 1) {
        g_filtNpcs.clear();
        std::vector<std::string> tmp;
        int ci = std::clamp(catIdx, 0, (int)npcCategoryLabels().size() - 1);
        for (const auto& r : g_allNpcs) {
            if (ci == 0 || r.cat == static_cast<uint8_t>(ci)) {
                g_filtNpcs.push_back(r);
                tmp.push_back(r.label);
            }
        }
        if (tmp.empty()) tmp.push_back("(No NPCs in this category)");
        if (modelIdxRef >= (int)tmp.size()) modelIdxRef = 0;
        { std::lock_guard<std::mutex> lk(g_mutex); g_npcLabels = std::move(tmp); }
        g_curNpcCat = ci;
    } else if (which == 2) {
        g_filtAnimals.clear();
        std::vector<std::string> tmp;
        int ci = std::clamp(catIdx, 0, (int)animalCategoryLabels().size() - 1);
        for (const auto& r : g_allAnimals) {
            if (ci == 0 || r.cat == static_cast<uint8_t>(ci)) {
                g_filtAnimals.push_back(r);
                tmp.push_back(r.label);
            }
        }
        if (tmp.empty()) tmp.push_back("(No animals in this category)");
        if (modelIdxRef >= (int)tmp.size()) modelIdxRef = 0;
        { std::lock_guard<std::mutex> lk(g_mutex); g_animalLabels = std::move(tmp); }
        g_curAnimalCat = ci;
    } else if (which == 3) {
        g_filtProps.clear();
        std::vector<std::string> tmp;
        int ci = std::clamp(catIdx, 0, (int)propCategoryLabels().size() - 1);
        for (const auto& r : g_allProps) {
            bool keep = (ci == 0) ||
                        (ci == 1 && r.interactTag != 0) ||
                        (ci >= 2 && r.cat == static_cast<uint8_t>(ci));
            if (keep) {
                g_filtProps.push_back(r);
                tmp.push_back(r.label);
            }
        }
        if (tmp.empty()) tmp.push_back("(No props in this category)");
        if (modelIdxRef >= (int)tmp.size()) modelIdxRef = 0;
        { std::lock_guard<std::mutex> lk(g_mutex); g_propLabels = std::move(tmp); }
        g_curPropCat = ci;
    }
}

static bool enumeratePools(ShadesState& s) {
    buildStaticNameMaps();
    scanPickupDataManager();
    g_allVehs.clear(); g_allNpcs.clear(); g_allAnimals.clear(); g_allProps.clear(); g_allObjHashToKey.clear();
    walkModelPool(kVehPoolRva, 0x430, 5, 0);
    walkModelPool(kPedPoolRva, 0x2A0, 6, 1);
    walkModelPool(kObjPoolRva, 0x0C0, 1, 2);
    sortAllPools();

    rebuildFilteredCategory(0, s.spawnerVehCatIdx, s.spawnerVehIdx);
    rebuildFilteredCategory(1, s.spawnerNpcCatIdx, s.spawnerNpcIdx);
    rebuildFilteredCategory(2, s.spawnerAnimalCatIdx, s.spawnerAnimalIdx);
    rebuildFilteredCategory(3, s.spawnerPropCatIdx, s.spawnerPropIdx);

    {
        std::vector<std::string> fullNpc, fullAni;
        fullNpc.reserve(g_allNpcs.size());
        for (const auto& r : g_allNpcs) fullNpc.push_back(r.label);
        fullAni.reserve(g_allAnimals.size());
        for (const auto& r : g_allAnimals) fullAni.push_back(r.label);
        std::lock_guard<std::mutex> lk(g_mutex);
        if (!fullNpc.empty()) g_allNpcLabels = std::move(fullNpc);
        if (!fullAni.empty()) g_allAnimalLabels = std::move(fullAni);
    }
    {
        char logBuf[160]{};
        std::snprintf(logBuf, sizeof(logBuf), "[ShadesMenu] ModelInfo scan: Veh=%zu NPC=%zu Animal=%zu Prop=%zu",
            g_allVehs.size(), g_allNpcs.size(), g_allAnimals.size(), g_allProps.size());
        shviLog(logBuf);
    }
    return (!g_allVehs.empty() || !g_allNpcs.empty() || !g_allAnimals.empty() || !g_allProps.empty());
}

// Incremental zero-spike ModelInfo pool scanner (spreads 4,800+ entries across ~12 frames, <3 ms/tick!)
struct IncEnumState {
    bool     active = false;
    int      stage  = 0;
    uint32_t cursor = 0;
};
static IncEnumState g_incEnum;

static void startIncrementalEnumeratePools() {
    g_incEnum.active = true;
    g_incEnum.stage  = 0;
    g_incEnum.cursor = 0;
}

// Returns true when a full scan finishes (outHasModels indicates whether pools were populated).
static bool stepIncrementalEnumeratePools(ShadesState& s, bool& outHasModels) {
    outHasModels = false;
    if (!g_incEnum.active) return false;
    switch (g_incEnum.stage) {
        case 0:
            g_enumerated = false;
            buildStaticNameMaps();
            scanPickupDataManager();
            g_allVehs.clear(); g_allNpcs.clear(); g_allAnimals.clear(); g_allProps.clear(); g_allObjHashToKey.clear();
            g_incEnum.stage = 1;
            g_incEnum.cursor = 0;
            return false;
        case 1:
            if (walkModelPoolSlice(kVehPoolRva, 0x430, 5, 0, g_incEnum.cursor, 2048u)) {
                g_incEnum.stage = 2;
                g_incEnum.cursor = 0;
            }
            return false;
        case 2:
            if (walkModelPoolSlice(kPedPoolRva, 0x2A0, 6, 1, g_incEnum.cursor, 1024u)) {
                g_incEnum.stage = 3;
                g_incEnum.cursor = 0;
            }
            return false;
        case 3:
            if (walkModelPoolSlice(kObjPoolRva, 0x0C0, 1, 2, g_incEnum.cursor, 4096u)) {
                g_incEnum.stage = 4;
                g_incEnum.cursor = 0;
            }
            return false;
        case 4:
            sortAllPools();
            g_incEnum.stage = 5;
            return false;
        case 5: {
            rebuildFilteredCategory(0, s.spawnerVehCatIdx, s.spawnerVehIdx);
            rebuildFilteredCategory(1, s.spawnerNpcCatIdx, s.spawnerNpcIdx);
            rebuildFilteredCategory(2, s.spawnerAnimalCatIdx, s.spawnerAnimalIdx);
            rebuildFilteredCategory(3, s.spawnerPropCatIdx, s.spawnerPropIdx);
            {
                std::vector<std::string> fullNpc, fullAni;
                fullNpc.reserve(g_allNpcs.size());
                for (const auto& r : g_allNpcs) fullNpc.push_back(r.label);
                fullAni.reserve(g_allAnimals.size());
                for (const auto& r : g_allAnimals) fullAni.push_back(r.label);
                std::lock_guard<std::mutex> lk(g_mutex);
                if (!fullNpc.empty()) g_allNpcLabels = std::move(fullNpc);
                if (!fullAni.empty()) g_allAnimalLabels = std::move(fullAni);
            }
            {
                char logBuf[160]{};
                std::snprintf(logBuf, sizeof(logBuf), "[ShadesMenu] ModelInfo scan: Veh=%zu NPC=%zu Animal=%zu Prop=%zu",
                    g_allVehs.size(), g_allNpcs.size(), g_allAnimals.size(), g_allProps.size());
                shviLog(logBuf);
            }
            g_incEnum.active = false;
            g_incEnum.stage  = 0;
            g_incEnum.cursor = 0;
            outHasModels = (!g_allVehs.empty() || !g_allNpcs.empty() || !g_allAnimals.empty() || !g_allProps.empty());
            return true;
        }
        default:
            g_incEnum.active = false;
            return false;
    }
}

// ---- Async Spawn Job State Machine (STATIC buffers so async engine queues never read dangling stack!) ----
enum class SpawnKind : int { None = 0, Vehicle = 1, Ped = 2, Animal = 3, Prop = 4, Bodyguard = 5 };
enum class JobPhase  : int { Idle = 0, Streaming = 1, WaitingEntity = 2 };

struct SpawnJob {
    SpawnKind kind = SpawnKind::None;
    JobPhase  phase = JobPhase::Idle;
    ModelRec  rec{};
    uint32_t  streamPacked = 0;
    uint16_t  streamReqBuf[16]{};
    uint8_t   objRefBuf[32]{};
    int       ticks = 0;
    bool      spawnInside = true;
    bool      spawnUnlocked = true;
    int       bgRemaining = 0;
    int       bgWeaponKitIdx = 0;
    bool      bgInvincible = true;
    bool      isSceneSpawn = false;
    Vec3      customPos{};
    float     customHeading = 0.0f;
    int       sceneTag = 0;
    SceneSpawnCb sceneCb = nullptr;
    Vec3      expectedPos{};
    std::vector<ShviGuid>  beforeSnapshot;
    std::vector<uintptr_t> beforeObjPtrs;
};

struct SceneSpawnRequest {
    int          kind = 0; // 0=veh, 1=npc, 2=animal, 3=prop
    ModelRec     rec{};
    Vec3         pos{};
    float        heading = 0.0f;
    int          tag = 0;
    SceneSpawnCb cb = nullptr;
};

static SpawnJob g_job;
static std::deque<SceneSpawnRequest> g_sceneQueue;
// 64-slot ring buffers so GTA VI's async ped/object factory NEVER reads overwritten descriptors during rapid/queued spawns!
static alignas(16) uint8_t s_pedDescRing[64][0x200]{};
static alignas(16) uint8_t s_objDescRing[64][0x100]{};
static uint32_t s_pedDescSlot = 0;
static uint32_t s_objDescSlot = 0;
static alignas(16) uint8_t s_noCb[32]{};
static std::vector<Entity> g_spawnedEntities;
static std::vector<Ped>    g_spawnedBodyguards;

// Deferred stream release queue: on spawn timeout, NEVER release stream handles immediately while
// GTA VI's async CPedPopulation / CObject worker may still be reading them (prevents use-after-free CTD!).
struct DeferredStreamRelease {
    bool     isObj = false;
    uint16_t streamReqBuf[16]{};
    uint8_t  objRefBuf[32]{};
    int      ticksLeft = 180; // ~3.0s safety window before freeing stream ref
};
static std::vector<DeferredStreamRelease> g_deferredStreams;

template <typename Fn>
static bool withGameLockSafe(Fn&& fn) {
    uintptr_t base = E::mainModule().base;
    if (!g_sites.lockFn || !g_sites.unlockFn || !base) return false;
    return E::crash_shield::runLocked(base + kNativeLockObjRva, g_sites.lockFn, g_sites.unlockFn, std::forward<Fn>(fn));
}

static void releaseActiveStream(bool deferForSafety = false) {
    if (!g_sites.lockOk) return;
    if (g_job.kind == SpawnKind::Prop) {
        if (g_sites.objRelFn && *reinterpret_cast<uint64_t*>(g_job.objRefBuf) != 0) {
            if (deferForSafety) {
                DeferredStreamRelease d{};
                d.isObj = true;
                std::memcpy(d.objRefBuf, g_job.objRefBuf, sizeof(d.objRefBuf));
                d.ticksLeft = 180;
                g_deferredStreams.push_back(d);
            } else {
                withGameLockSafe([&]() {
                    reinterpret_cast<void(*)(void*)>(g_sites.objRelFn)(g_job.objRefBuf);
                });
            }
            std::memset(g_job.objRefBuf, 0, sizeof(g_job.objRefBuf));
        }
    } else if (g_sites.streamRelFn && (g_job.streamReqBuf[0] & 0x3FFFu) != 0) {
        if (deferForSafety) {
            DeferredStreamRelease d{};
            d.isObj = false;
            std::memcpy(d.streamReqBuf, g_job.streamReqBuf, sizeof(d.streamReqBuf));
            d.ticksLeft = 180;
            g_deferredStreams.push_back(d);
        } else {
            withGameLockSafe([&]() {
                reinterpret_cast<void(*)(void*)>(g_sites.streamRelFn)(g_job.streamReqBuf);
            });
        }
        std::memset(g_job.streamReqBuf, 0, sizeof(g_job.streamReqBuf));
    }
}

static void tickDeferredStreamReleases(bool flushAll = false) {
    if (g_deferredStreams.empty() || !g_sites.lockOk) return;
    for (int i = static_cast<int>(g_deferredStreams.size()) - 1; i >= 0; --i) {
        auto& d = g_deferredStreams[i];
        if (!flushAll && --d.ticksLeft > 0) continue;
        if (d.isObj) {
            if (g_sites.objRelFn && *reinterpret_cast<uint64_t*>(d.objRefBuf) != 0) {
                withGameLockSafe([&]() {
                    reinterpret_cast<void(*)(void*)>(g_sites.objRelFn)(d.objRefBuf);
                });
            }
        } else {
            if (g_sites.streamRelFn && (d.streamReqBuf[0] & 0x3FFFu) != 0) {
                withGameLockSafe([&]() {
                    reinterpret_cast<void(*)(void*)>(g_sites.streamRelFn)(d.streamReqBuf);
                });
            }
        }
        g_deferredStreams.erase(g_deferredStreams.begin() + i);
    }
}

static bool beginSpawnJobEx(SpawnKind kind, const ModelRec& rec, const ShadesState& s,
                              bool isScene, Vec3 customPos, float customHeading,
                              int sceneTag, SceneSpawnCb sceneCb) {
    ensureSitesChecked();
    if (kind == SpawnKind::Vehicle && !g_sites.vehOk) {
        if (!isScene) pushToast("Spawner refused: vehicle engine sig mismatch (see ScriptHookVI.log)");
        return false;
    }
    if ((kind == SpawnKind::Ped || kind == SpawnKind::Animal || kind == SpawnKind::Bodyguard) && !g_sites.pedOk) {
        if (!isScene) pushToast("Spawner refused: ped engine sig mismatch (see ScriptHookVI.log)");
        return false;
    }
    if (kind == SpawnKind::Prop && !g_sites.objOk) {
        if (!isScene) pushToast("Spawner refused: object engine sig mismatch (see ScriptHookVI.log)");
        return false;
    }
    // NEVER rip out an in-flight WaitingEntity stream ref while GTA VI's async ped/obj factory is creating it!
    if (g_job.phase == JobPhase::WaitingEntity) {
        if (!isScene) pushToast("Wait a moment — finishing previous spawn...");
        return false;
    }
    if (g_job.phase != JobPhase::Idle) {
        releaseActiveStream();
        g_job.phase = JobPhase::Idle;
    }

    g_job.kind = kind;
    g_job.rec = rec;
    g_job.ticks = 0;
    g_job.spawnInside = isScene ? false : s.spawnerVehInside;
    g_job.spawnUnlocked = isScene ? true : s.spawnerVehUnlocked;
    g_job.bgWeaponKitIdx = s.spawnerBgKitIdx;
    g_job.bgInvincible = s.spawnerBgInvincible;
    g_job.isSceneSpawn = isScene;
    g_job.customPos = customPos;
    g_job.customHeading = customHeading;
    g_job.sceneTag = sceneTag;
    g_job.sceneCb = sceneCb;
    std::memset(g_job.streamReqBuf, 0, sizeof(g_job.streamReqBuf));
    std::memset(g_job.objRefBuf, 0, sizeof(g_job.objRefBuf));

    // Resolve stream packed ID (or fall back to ModelInfo packed field)
    uint32_t sp = rec.packed;
    lookupStreamPackedId(rec.key64, sp);
    g_job.streamPacked = sp;

    // Begin streaming request (SEH lock-protected so game lock can NEVER leak!)
    if (kind == SpawnKind::Prop) {
        bool ok = false;
        withGameLockSafe([&]() {
            using ObjReqFn = bool(*)(void*, uint64_t, uint32_t, bool);
            ok = reinterpret_cast<ObjReqFn>(g_sites.objReqFn)(g_job.objRefBuf, rec.key64, 0x28u, true);
        });
        if (!ok) {
            if (!isScene) pushToast("Object stream request refused for " + rec.label);
            return false;
        }
    } else {
        if (rec.hash32 != 0u) xnat::requestModel(rec.hash32);
        withGameLockSafe([&]() {
            using StreamReqFn = void(*)(void*, uint32_t);
            reinterpret_cast<StreamReqFn>(g_sites.streamReqFn)(g_job.streamReqBuf, sp);
        });
        if ((g_job.streamReqBuf[0] & 0x3FFFu) == 0) {
            char lbuf[180]{};
            std::snprintf(lbuf, sizeof(lbuf), "[ShadesMenu] Spawner: streamReq refused '%s' key=0x%llX sp=0x%X buf0=0x%X",
                rec.label.c_str(), static_cast<unsigned long long>(rec.key64), sp, (unsigned)g_job.streamReqBuf[0]);
            shviLog(lbuf);
            if (!isScene) pushToast("Stream request refused for " + rec.label);
            return false;
        }
    }

    // Snapshot existing entities right before creation inside executeCreateNow() too (clear here)
    g_job.beforeSnapshot.clear();
    g_job.beforeObjPtrs.clear();
    g_job.phase = JobPhase::Streaming;
    return true;
}

static bool beginSpawnJob(SpawnKind kind, const ModelRec& rec, const ShadesState& s) {
    return beginSpawnJobEx(kind, rec, s, false, Vec3{}, 0.0f, 0, nullptr);
}

static void configureBodyguard(Ped ped, Ped playerPed, int kitIdx, bool invinc);

static void finishSpawnedEntity(Entity bestMatch, Ped playerPed, ShadesState& s) {
    // CRITICAL: If spawn timed out (!bestMatch.valid()), DEFER stream release by 3 seconds so GTA VI's async
    // CPedPopulation / CObject worker NEVER hits a freed stream handle if it completes late!
    releaseActiveStream(!bestMatch.valid());
    const bool isScene = g_job.isSceneSpawn;
    const int scTag = g_job.sceneTag;
    SceneSpawnCb scCb = g_job.sceneCb;
    const Vec3 scPos = g_job.customPos;
    const float scHeadRad = g_job.customHeading * kDeg2Rad;
    const uint32_t recHash = g_job.rec.hash32;
    const std::string recLbl = g_job.rec.label;

    if (bestMatch.valid()) {
        if (isScene) {
            // Mark Scene Props & Vehicles as mission-persistent immediately; Peds/Animals are marked after settleTicks == 0
            // (and ALL Scene entities are properly freed via DELETE_ENTITY / SET_ENTITY_AS_NO_LONGER_NEEDED on delete!).
            if (g_job.kind == SpawnKind::Prop || g_job.kind == SpawnKind::Vehicle) {
                xnat::setEntityAsMissionEntity(bestMatch, true, true);
            }
            if (g_job.kind == SpawnKind::Vehicle) {
                N::VEHICLE::SET_VEHICLE_DOORS_LOCKED(bestMatch, 1);
                N::ENTITY::SET_ENTITY_COORDS(bestMatch, Vec3{ scPos.x, scPos.y, scPos.z + 0.55f });
                N::ENTITY::SET_ENTITY_HEADING(bestMatch, scHeadRad);
                N::VEHICLE::SET_VEHICLE_ON_GROUND_PROPERLY(bestMatch);
            } else if (g_job.kind == SpawnKind::Prop) {
                N::ENTITY::SET_ENTITY_COORDS_NO_OFFSET(bestMatch, Vec3{ scPos.x, scPos.y, scPos.z + 0.10f });
                N::ENTITY::SET_ENTITY_HEADING(bestMatch, scHeadRad);
            } else {
                N::ENTITY::SET_ENTITY_COORDS(bestMatch, Vec3{ scPos.x, scPos.y, scPos.z + 0.15f });
                N::ENTITY::SET_ENTITY_HEADING(bestMatch, scHeadRad);
            }
            if (scCb) scCb(scTag, bestMatch, true, recHash, recLbl);
        } else {
            if (g_job.kind == SpawnKind::Prop) {
                xnat::setEntityAsMissionEntity(bestMatch, true, true);
            }
            g_spawnedEntities.push_back(bestMatch);
            if (g_job.kind == SpawnKind::Vehicle) {
                if (g_job.spawnUnlocked) N::VEHICLE::SET_VEHICLE_DOORS_LOCKED(bestMatch, 1);
                if (g_job.spawnInside)   N::PED::SET_PED_INTO_VEHICLE(playerPed, bestMatch, -1);
            } else if (g_job.kind == SpawnKind::Bodyguard) {
                configureBodyguard(bestMatch, playerPed, g_job.bgWeaponKitIdx, g_job.bgInvincible);
            }
            pushToast("Spawned: " + recLbl);
        }
    } else {
        if (isScene) {
            char lbuf[200]{};
            std::snprintf(lbuf, sizeof(lbuf), "[ShadesMenu] Spawner: entity wait TIMEOUT '%s' key=0x%llX sp=0x%X at (%.1f,%.1f,%.1f)",
                recLbl.c_str(), static_cast<unsigned long long>(g_job.rec.key64), g_job.streamPacked,
                scPos.x, scPos.y, scPos.z);
            shviLog(lbuf);
            if (scCb) scCb(scTag, Entity{}, false, recHash, recLbl);
        } else {
            pushToast("Spawn queued: " + recLbl);
        }
    }
    g_job.phase = JobPhase::Idle;
    g_job.isSceneSpawn = false;
    g_job.sceneCb = nullptr;

    if (!isScene && g_job.kind == SpawnKind::Bodyguard && g_job.bgRemaining > 0 && !g_filtNpcs.empty()) {
        --g_job.bgRemaining;
        int idx = std::clamp(s.spawnerNpcIdx, 0, (int)g_filtNpcs.size() - 1);
        beginSpawnJob(SpawnKind::Bodyguard, g_filtNpcs[idx], s);
    }
}

static void executeCreateNow(Ped playerPed, Vec3 pPos, float pHeading, ShadesState& s) {
    uintptr_t base = E::mainModule().base;
    float useHeading = g_job.isSceneSpawn ? g_job.customHeading : pHeading;
    float rad = useHeading * kDeg2Rad;
    float fx = -std::sin(rad), fy = std::cos(rad);
    float dist = (g_job.kind == SpawnKind::Vehicle) ? 5.5f : ((g_job.kind == SpawnKind::Prop) ? 3.2f : 3.6f);
    float tx = g_job.isSceneSpawn ? g_job.customPos.x : (pPos.x + fx * dist);
    float ty = g_job.isSceneSpawn ? g_job.customPos.y : (pPos.y + fy * dist);
    float tz = g_job.isSceneSpawn ? g_job.customPos.z : pPos.z;
    if (g_job.isSceneSpawn && g_job.kind == SpawnKind::Vehicle) {
        float prad = pHeading * kDeg2Rad;
        g_job.expectedPos = Vec3{ pPos.x - std::sin(prad) * 5.5f, pPos.y + std::cos(prad) * 5.5f, pPos.z };
    } else {
        g_job.expectedPos = Vec3{ tx, ty, tz };
    }

    // Always use GTA VI's native async entity factories (CPedPopulation 0x0C4FF40, CObject 0x1276FA0, CheatVeh 0x3011D30).
    // UNIVERSAL ZERO-GUID RAW POOL DIFFING for ALL 4 entity types (Peds A+B 600, Vehs 700, Objects 27,500):
    // Filters by exact model hash BEFORE writing to snapshot -> NEVER overflows cap, ZERO fwScriptGuid churn!
    g_job.beforeSnapshot.clear();
    g_job.beforeObjPtrs.clear();
    {
        const int poolKind = (g_job.kind == SpawnKind::Prop) ? 2
                           : (g_job.kind == SpawnKind::Vehicle) ? 1
                                                                : 0;
        static E::pools::RawEntityInfo s_rawSnap[256];
        int rn = E::pools::scanRawEntitiesByModel(poolKind, g_job.rec.key64, g_job.rec.hash32,
                                                  g_job.expectedPos.x, g_job.expectedPos.y, g_job.expectedPos.z,
                                                  160.0f, s_rawSnap, 256);
        g_job.beforeObjPtrs.reserve(static_cast<size_t>(rn));
        for (int i = 0; i < rn; ++i) g_job.beforeObjPtrs.push_back(s_rawSnap[i].ptr);
    }

    int queueRet = 0;
    if (g_job.kind == SpawnKind::Vehicle) {
        uint32_t prevSlot = 0;
        if (E::safeRead<uint32_t>(base + kCheatCarSlotRva, prevSlot)) {
            uint32_t cleared = prevSlot | 0x1FFFFu;
            E::safeWrite<uint32_t>(base + kCheatCarSlotRva, cleared);
        }
        withGameLockSafe([&]() {
            reinterpret_cast<void(*)(uint64_t)>(g_sites.cheatCarFn)(g_job.rec.key64);
        });
    } else if (g_job.kind == SpawnKind::Prop) {
        uint8_t* objDesc = s_objDescRing[(s_objDescSlot++) & 63u];
        std::memset(objDesc, 0, 0x100);
        withGameLockSafe([&]() {
            reinterpret_cast<void(*)(void*, uint64_t, uint32_t)>(g_sites.objInitFn)(objDesc, g_job.rec.key64, 5u);
            objDesc[0x40] = 2;
            *reinterpret_cast<uint32_t*>(objDesc + 0x6C) = 0;
            objDesc[0x91] |= 0x01;
            objDesc[0x92] = static_cast<uint8_t>((objDesc[0x92] & ~0x01u) | 0x08u);
            *reinterpret_cast<float*>(objDesc + 0x30) = tx;
            *reinterpret_cast<float*>(objDesc + 0x34) = ty;
            *reinterpret_cast<float*>(objDesc + 0x38) = g_job.isSceneSpawn ? tz : (tz - 0.5f);
            *reinterpret_cast<float*>(objDesc + 0x3C) = tx;
            using ObjQueueFn = int(*)(void*, void*, void*, void*, void*);
            queueRet = reinterpret_cast<ObjQueueFn>(g_sites.objQueueFn)(objDesc, s_noCb, s_noCb, s_noCb, s_noCb);
        });
    } else {
        alignas(16) float mat[16] = {
            -fy,  fx, 0.0f,  fx,
            -fx, -fy, 0.0f, -fy,
             0.0f, 0.0f, 1.0f, 0.0f,
             tx,   ty,   tz,   0.0f
        };
        uint8_t* pedDesc = s_pedDescRing[(s_pedDescSlot++) & 63u];
        std::memset(pedDesc, 0, 0x200);
        uint32_t packedId = g_job.streamPacked;
        withGameLockSafe([&]() {
            reinterpret_cast<void(*)(void*, const uint32_t*, const float*)>(g_sites.pedInitFn)(pedDesc, &packedId, mat);
            *reinterpret_cast<uint16_t*>(pedDesc + 0x00) = 1;
            *reinterpret_cast<uint32_t*>(pedDesc + 0x04) = 7;
            pedDesc[0x08] = 6;
            *reinterpret_cast<uint32_t*>(pedDesc + 0x60) = 0x01010100u;
            pedDesc[0x64] = 1;
            pedDesc[0x6D] = 1;
            pedDesc[0x73] = 1;
            *reinterpret_cast<uint32_t*>(pedDesc + 0x154) = 0;
            pedDesc[0x158] = 0;
            using PedQueueFn = int(*)(void*, void*, void*, void*, uint16_t, void*);
            queueRet = reinterpret_cast<PedQueueFn>(g_sites.pedQueueFn)(s_noCb, s_noCb, s_noCb, pedDesc, static_cast<uint16_t>(1), s_noCb);
        });
    }

    if (queueRet < 0) {
        char lbuf[200]{};
        std::snprintf(lbuf, sizeof(lbuf), "[ShadesMenu] Spawner: async queue REJECTED '%s' (ret=%d) at (%.1f,%.1f,%.1f)",
            g_job.rec.label.c_str(), queueRet, tx, ty, tz);
        shviLog(lbuf);
        finishSpawnedEntity(Entity{}, playerPed, s);
        return;
    }

    (void)playerPed;
    g_job.phase = JobPhase::WaitingEntity;
    g_job.ticks = 0;
}

static void deleteTrackedEntity(Entity e) {
    if (!e.valid() || !N::ENTITY::DOES_ENTITY_EXIST(e)) return;
    N::ENTITY::DETACH_ENTITY(e, true, true);
    N::ENTITY::SET_ENTITY_VISIBLE(e, false);
    N::ENTITY::SET_ENTITY_COMPLETELY_DISABLE_COLLISION(e, false, false);
    N::ENTITY::FREEZE_ENTITY_POSITION(e, true);
    // Properly destroy entity & release CGameScriptHandler mission resource slot so pools never leak!
    Entity copy = e;
    xnat::deleteEntity(copy);
    if (copy.valid() && N::ENTITY::DOES_ENTITY_EXIST(copy)) {
        xnat::setEntityAsNoLongerNeeded(copy);
        if (copy.valid() && N::ENTITY::DOES_ENTITY_EXIST(copy)) {
            N::ENTITY::SET_ENTITY_COORDS(copy, Vec3{ 0.0f, 0.0f, -500.0f });
        }
    }
}

static void configureBodyguard(Ped ped, Ped playerPed, int kitIdx, bool invinc) {
    if (!ped.valid() || !N::ENTITY::DOES_ENTITY_EXIST(ped)) return;
    E::ScriptCtxGuard ctx;
    Hash pGrp = N::PED::GET_PED_RELATIONSHIP_GROUP_HASH(playerPed);
    N::PED::SET_PED_RELATIONSHIP_GROUP_HASH(ped, pGrp);
    Guid grp = N::PED::GET_PED_GROUP_INDEX(playerPed);
    if (grp.valid()) N::PED::SET_PED_AS_GROUP_MEMBER(ped, grp);
    if (ctx.active()) {
        N::PED::SET_PED_COMBAT_ABILITY(ped, 2);
        N::PED::SET_PED_ACCURACY(ped, 85);
    }
    N::ENTITY::SET_ENTITY_INVINCIBLE(ped, invinc);
    constexpr int kKitCount = (int)(sizeof(data::kLoadoutKits) / sizeof(data::kLoadoutKits[0]));
    const auto& kit = data::kLoadoutKits[std::clamp(kitIdx, 0, kKitCount - 1)];
    if (ctx.active()) {
        N::WEAPON::GIVE_WEAPON_COLLECTION_TO_PED(ped, kit.hash);
        N::WEAPON::SET_PED_INFINITE_AMMO_ALL(ped, true);
    }
    g_spawnedBodyguards.push_back(ped);
}

} // anonymous namespace

bool findPedByHash32(uint32_t hash32, uint64_t& outKey64, uint32_t& outPacked) {
    for (const auto& r : g_allNpcs) {
        if (r.hash32 == hash32) { outKey64 = r.key64; outPacked = r.packed; return true; }
    }
    for (const auto& r : g_allAnimals) {
        if (r.hash32 == hash32) { outKey64 = r.key64; outPacked = r.packed; return true; }
    }
    return false;
}

bool findPedByKey64(uint64_t key64, uint32_t& outHash32, uint32_t& outPacked, std::string& outLabel) {
    for (const auto& r : g_allNpcs) {
        if (r.key64 == key64) { outHash32 = r.hash32; outPacked = r.packed; outLabel = r.label; return true; }
    }
    for (const auto& r : g_allAnimals) {
        if (r.key64 == key64) { outHash32 = r.hash32; outPacked = r.packed; outLabel = r.label; return true; }
    }
    return false;
}

bool getFullPoolModel(int kind, int idx, uint32_t& outHash32, uint64_t& outKey64, uint32_t& outPacked, std::string& outLabel) {
    const auto& pool = (kind == 2) ? g_allAnimals : g_allNpcs;
    if (pool.empty()) return false;
    int i = std::clamp(idx, 0, (int)pool.size() - 1);
    outHash32 = pool[i].hash32;
    outKey64  = pool[i].key64;
    outPacked = pool[i].packed;
    outLabel  = pool[i].label;
    return true;
}

void initDefaults() {
    buildStaticNameMaps();
}

void tick(ShadesState& s, HudSnapshot& snap, Ped playerPed, Vehicle veh, Vec3 pPos, float pHeading) {
    (void)veh;
    ensureSitesChecked();
    tickDeferredStreamReleases(false);

    // Auto-enumerate live ModelInfo pools incrementally (<3 ms/tick, ZERO boot spikes!)
    if (g_incEnum.active) {
        bool hasModels = false;
        if (stepIncrementalEnumeratePools(s, hasModels)) {
            if (hasModels) g_enumerated = true;
        }
    } else if (!g_enumerated && g_enumAttempts < 5 && E::pools::isReady() && E::mainModule().base != 0) {
        if (++g_enumRetryTicks >= 60) {
            g_enumRetryTicks = 0;
            ++g_enumAttempts;
            startIncrementalEnumeratePools();
        }
    } else if (g_enumerated && !g_catalogRelabeled && catalog::isLoaded()) {
        // Re-label all scanned vehicles/peds/animals once the 2,714-ped external catalog finishes loading off-thread!
        g_catalogRelabeled = true;
        startIncrementalEnumeratePools();
    } else if (g_enumerated && g_allProps.size() < 400) {
        // Early boot (loading screen) often only has ~86 props and unready PickupData — auto-rescan once map streams in!
        static int s_lateRescanTicks = 0;
        static int s_lateRescanTries = 0;
        if (s_lateRescanTries < 4 && ++s_lateRescanTicks >= 300) {
            s_lateRescanTicks = 0;
            ++s_lateRescanTries;
            startIncrementalEnumeratePools();
        }
    }

    // React immediately to category dropdown changes
    if (g_enumerated) {
        if (s.spawnerVehCatIdx != g_curVehCat)       rebuildFilteredCategory(0, s.spawnerVehCatIdx, s.spawnerVehIdx);
        if (s.spawnerNpcCatIdx != g_curNpcCat)       rebuildFilteredCategory(1, s.spawnerNpcCatIdx, s.spawnerNpcIdx);
        if (s.spawnerAnimalCatIdx != g_curAnimalCat) rebuildFilteredCategory(2, s.spawnerAnimalCatIdx, s.spawnerAnimalIdx);
        if (s.spawnerPropCatIdx != g_curPropCat)     rebuildFilteredCategory(3, s.spawnerPropCatIdx, s.spawnerPropIdx);
    }

    // Prune dead tracked entities
    for (int i = (int)g_spawnedEntities.size() - 1; i >= 0; --i) {
        if (!g_spawnedEntities[i].valid() || !N::ENTITY::DOES_ENTITY_EXIST(g_spawnedEntities[i])) {
            g_spawnedEntities.erase(g_spawnedEntities.begin() + i);
        }
    }
    for (int i = (int)g_spawnedBodyguards.size() - 1; i >= 0; --i) {
        if (!g_spawnedBodyguards[i].valid() || !N::ENTITY::DOES_ENTITY_EXIST(g_spawnedBodyguards[i])) {
            g_spawnedBodyguards.erase(g_spawnedBodyguards.begin() + i);
        }
    }

    // Drive active async spawn job (or pop next Scene Creator spawn request when Idle!)
    if (g_job.phase == JobPhase::Idle && !g_sceneQueue.empty()) {
        SceneSpawnRequest req = std::move(g_sceneQueue.front());
        g_sceneQueue.pop_front();
        SpawnKind sk = (req.kind == 0) ? SpawnKind::Vehicle
                     : (req.kind == 1) ? SpawnKind::Ped
                     : (req.kind == 2) ? SpawnKind::Animal
                                       : SpawnKind::Prop;
        if (!beginSpawnJobEx(sk, req.rec, s, true, req.pos, req.heading, req.tag, req.cb)) {
            if (req.cb) req.cb(req.tag, Entity{}, false, req.rec.hash32, req.rec.label);
        }
    }

    if (g_job.phase == JobPhase::Streaming) {
        ++g_job.ticks;
        bool ready = false;
        withGameLockSafe([&]() {
            if (g_job.kind == SpawnKind::Prop) {
                ready = reinterpret_cast<bool(*)(void*)>(g_sites.objReadyFn)(g_job.objRefBuf);
            } else {
                ready = reinterpret_cast<bool(*)(void*)>(g_sites.streamReadyFn)(g_job.streamReqBuf);
            }
        });

        if (ready) {
            executeCreateNow(playerPed, pPos, pHeading, s);
        } else if (g_job.ticks > 160) {
            char lbuf[180]{};
            std::snprintf(lbuf, sizeof(lbuf), "[ShadesMenu] Spawner: stream TIMEOUT '%s' key=0x%llX sp=0x%X buf0=0x%X",
                g_job.rec.label.c_str(), static_cast<unsigned long long>(g_job.rec.key64), g_job.streamPacked, (unsigned)g_job.streamReqBuf[0]);
            shviLog(lbuf);
            releaseActiveStream();
            if (g_job.isSceneSpawn) {
                if (g_job.sceneCb) g_job.sceneCb(g_job.sceneTag, Entity{}, false, g_job.rec.hash32, g_job.rec.label);
            } else {
                pushToast("Stream timeout: " + g_job.rec.label);
            }
            g_job.phase = JobPhase::Idle;
        }
    } else if (g_job.phase == JobPhase::WaitingEntity) {
        ++g_job.ticks;
        Entity bestMatch{};
        float bestScore = 1e12f;

        // UNIVERSAL Zero-GUID model-filtered raw pool scan across ALL slots (PedA+B 600, Veh 700, Obj 27,500)!
        // Mints ONLY ONE fwScriptGuid when the new entity actually spawns (eliminates GUID pool churn & V>512 truncation!).
        const int poolKind = (g_job.kind == SpawnKind::Prop) ? 2
                           : (g_job.kind == SpawnKind::Vehicle) ? 1
                                                                : 0;
        static E::pools::RawEntityInfo s_rawNow[256];
        int rn = E::pools::scanRawEntitiesByModel(
            poolKind, g_job.rec.key64, g_job.rec.hash32,
            g_job.expectedPos.x, g_job.expectedPos.y, g_job.expectedPos.z,
            160.0f, s_rawNow, 256);

        uintptr_t playerPtr = (poolKind == 0) ? reinterpret_cast<uintptr_t>(E::rage::getLocalPlayerPed()) : 0ULL;
        uintptr_t bestPtr = 0;
        for (int i = 0; i < rn; ++i) {
            const auto& r = s_rawNow[i];
            if (r.ptr == 0 || r.ptr == playerPtr) continue;
            bool existed = false;
            for (uintptr_t bp : g_job.beforeObjPtrs) {
                if (bp == r.ptr) { existed = true; break; }
            }
            if (existed) continue;
            float dx = r.x - g_job.expectedPos.x;
            float dy = r.y - g_job.expectedPos.y;
            float d2 = dx * dx + dy * dy;
            float score = d2 * 0.01f;
            if (score < bestScore) { bestScore = score; bestPtr = r.ptr; }
        }
        if (bestPtr != 0) {
            ShviGuid g{ 0, 0 };
            if (E::pools::buildEntityGuid(bestPtr, g)) {
                Entity cand(g);
                if (cand.valid() && cand != playerPed && N::ENTITY::DOES_ENTITY_EXIST(cand)) {
                    bestMatch = cand;
                }
            }
        }

        const int waitLimit = (g_job.kind == SpawnKind::Ped || g_job.kind == SpawnKind::Animal) ? 115 : 100;
        if (bestMatch.valid() || g_job.ticks > waitLimit) {
            finishSpawnedEntity(bestMatch, playerPed, s);
        }
    }

    std::snprintf(snap.spawnerStatus, sizeof(snap.spawnerStatus), "V:%zu N:%zu A:%zu O:%zu | Track:%zu",
        g_allVehs.size(), g_allNpcs.size(), g_allAnimals.size(), g_allProps.size(), g_spawnedEntities.size());
    snap.spawnerRoutesReady = (g_sites.vehOk || g_sites.pedOk || g_sites.objOk);
}

// Public helper: drops a live WEAPONKIT pickup directly at player's feet (used by Jason Loadout Kits fallback)
int dropWeaponKitAtPlayer(int kitIdx, Vec3 pPos, float pHeading) {
    constexpr int kCount = (int)(sizeof(data::kLoadoutKits) / sizeof(data::kLoadoutKits[0]));
    int idx = std::clamp(kitIdx, 0, kCount - 1);
    const auto& kit = data::kLoadoutKits[idx];

    uintptr_t base = E::mainModule().base;
    uintptr_t pickupMgr = 0;
    bool engineReady = base && g_sites.lockOk &&
                       E::isInMainText(base + kCreatePickupRva) &&
                       E::safeRead<uintptr_t>(base + kPickupMgrRva, pickupMgr) &&
                       pickupMgr >= 0x10000ULL;
    if (!engineReady) return 0;
    if (g_weaponPickupHashes.empty()) scanPickupDataManager();

    uint32_t pickupHash = 0;
    if (g_allPickupHashes.find(kit.hash) != g_allPickupHashes.end()) {
        pickupHash = kit.hash;
    } else if (!g_weaponPickupHashes.empty()) {
        pickupHash = g_weaponPickupHashes[static_cast<size_t>(idx) % g_weaponPickupHashes.size()];
    } else {
        pickupHash = E::joaat("WEAPONKIT_PISTOL_SERVICE_001");
    }
    if (pickupHash == 0) return 0;

    using CreatePickupFn = uintptr_t(__fastcall*)(
        uintptr_t, uint32_t, const float*, const float*, uint64_t, uint64_t, void*);
    auto createFn = reinterpret_cast<CreatePickupFn>(base + kCreatePickupRva);
    float rad = pHeading * kDeg2Rad;
    float fx = -std::sin(rad), fy = std::cos(rad);
    float px = pPos.x + fx * 0.75f;
    float py = pPos.y + fy * 0.75f;
    float pz = pPos.z;
    float gz = pz;
    if (N::WORLD::GET_GROUND_Z_FOR_3D_COORD(Vec3{ px, py, pz + 2.0f, 0.0f }, 0, &gz) != 0) {
        pz = gz + 0.12f;
    }
    alignas(16) float pos4[4] = { px, py, pz, 0.0f };
    alignas(16) float rot4[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    alignas(16) uint8_t extBuf[48]{};
    extBuf[0x20] = 0xFFu;

    uintptr_t placement = 0;
    withGameLockSafe([&]() {
        placement = createFn(pickupMgr, pickupHash, pos4, rot4, 0x1000000ULL, 0ULL, extBuf);
    });

    if (placement != 0) {
        trackSpawnedPickup(placement);
        char logBuf[160]{};
        std::snprintf(logBuf, sizeof(logBuf), "[ShadesMenu] LoadoutFallbackPickup: kit='%s' pickupHash=0x%08X", kit.label, pickupHash);
        shviLog(logBuf);
        return 1;
    }
    return 0;
}

int dropWeaponByHashAtPlayer(uint32_t weaponHash, uint8_t classIdx, Vec3 pPos, float pHeading) {
    uintptr_t base = E::mainModule().base;
    uintptr_t pickupMgr = 0;
    bool engineReady = base && g_sites.lockOk &&
                       E::isInMainText(base + kCreatePickupRva) &&
                       E::safeRead<uintptr_t>(base + kPickupMgrRva, pickupMgr) &&
                       pickupMgr >= 0x10000ULL;
    if (!engineReady) return 0;
    if (g_weaponPickupHashes.empty()) scanPickupDataManager();

    // Map individual weapon classIdx (0..13) to the closest verified GTA VI Loadout Kit index
    static constexpr int kClassToKit[14] = {
        7,  // 0 Pistol   -> Military Pistol
        7,  // 1 Revolver -> Military Pistol
        12, // 2 SMG      -> NOOSE SMG Kit
        2,  // 3 Shotgun  -> Cop Shotgun
        8,  // 4 Rifle    -> Military Rifle
        6,  // 5 Marksman -> Heavy Sniper Kit
        13, // 6 Sniper   -> NOOSE Sniper Kit
        5,  // 7 LMG      -> Heavy LMG Kit
        14, // 8 Heavy    -> RPG + Rifle Kit
        1,  // 9 Throwable-> Compact Grenade Launcher
        9,  // 10 Special -> Moto Cop (Taser + Pistol)
        3,  // 11 Melee   -> Gang Knives Kit
        0,  // 12 Sport   -> Baseball Bats Kit
        20  // 13 Tool    -> Workshop Tools Melee
    };
    uint32_t pickupHash = 0;
    if (g_allPickupHashes.find(weaponHash) != g_allPickupHashes.end()) {
        pickupHash = weaponHash;
    } else {
        int kitIdx = kClassToKit[std::min<int>(classIdx, 13)];
        return dropWeaponKitAtPlayer(kitIdx, pPos, pHeading);
    }

    using CreatePickupFn = uintptr_t(__fastcall*)(
        uintptr_t, uint32_t, const float*, const float*, uint64_t, uint64_t, void*);
    auto createFn = reinterpret_cast<CreatePickupFn>(base + kCreatePickupRva);
    float rad = pHeading * kDeg2Rad;
    float px = pPos.x - std::sin(rad) * 0.65f;
    float py = pPos.y + std::cos(rad) * 0.65f;
    float pz = pPos.z;
    float gz = pz;
    if (N::WORLD::GET_GROUND_Z_FOR_3D_COORD(Vec3{ px, py, pz + 2.0f, 0.0f }, 0, &gz) != 0) pz = gz + 0.12f;
    alignas(16) float pos4[4] = { px, py, pz, 0.0f };
    alignas(16) float rot4[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    alignas(16) uint8_t extBuf[48]{};
    extBuf[0x20] = 0xFFu;

    uintptr_t placement = 0;
    withGameLockSafe([&]() {
        placement = createFn(pickupMgr, pickupHash, pos4, rot4, 0x1000000ULL, 0ULL, extBuf);
    });
    if (placement != 0) {
        trackSpawnedPickup(placement);
        return 1;
    }
    return 0;
}

bool handleAction(ActionId act, ShadesState& s, Ped playerPed, Vehicle veh, Vec3 pPos, float pHeading) {
    (void)veh;
    switch (act) {
        case ActionId::SpawnerRescanPools: {
            g_incEnum.active = false;
            g_enumerated = enumeratePools(s);
            char msg[112];
            std::snprintf(msg, sizeof(msg), "Scanned: %zu Veh, %zu NPC, %zu Anim, %zu Props",
                g_allVehs.size(), g_allNpcs.size(), g_allAnimals.size(), g_allProps.size());
            pushToast(msg);
            return true;
        }
        case ActionId::SpawnerSpawnVehicle: {
            if (g_filtVehs.empty()) { pushToast("No vehicles in category — switch category or Rescan"); return true; }
            int idx = std::clamp(s.spawnerVehIdx, 0, (int)g_filtVehs.size() - 1);
            beginSpawnJob(SpawnKind::Vehicle, g_filtVehs[idx], s);
            return true;
        }
        case ActionId::SpawnerSpawnNpc: {
            if (g_filtNpcs.empty()) { pushToast("No NPCs in category — switch category or Rescan"); return true; }
            int idx = std::clamp(s.spawnerNpcIdx, 0, (int)g_filtNpcs.size() - 1);
            beginSpawnJob(SpawnKind::Ped, g_filtNpcs[idx], s);
            return true;
        }
        case ActionId::SpawnerSpawnAnimal: {
            if (g_filtAnimals.empty()) { pushToast("No animals in category — switch category or Rescan"); return true; }
            int idx = std::clamp(s.spawnerAnimalIdx, 0, (int)g_filtAnimals.size() - 1);
            beginSpawnJob(SpawnKind::Animal, g_filtAnimals[idx], s);
            return true;
        }
        case ActionId::SpawnerSpawnProp: {
            if (g_filtProps.empty()) { pushToast("No props in category — switch category or Rescan"); return true; }
            int idx = std::clamp(s.spawnerPropIdx, 0, (int)g_filtProps.size() - 1);
            beginSpawnJob(SpawnKind::Prop, g_filtProps[idx], s);
            return true;
        }
        case ActionId::SpawnerSpawnBodyguards: {
            if (g_filtNpcs.empty()) { pushToast("No NPCs in category — switch category or Rescan"); return true; }
            int idx = std::clamp(s.spawnerNpcIdx, 0, (int)g_filtNpcs.size() - 1);
            int cnt = std::clamp(s.spawnerBgCount, 1, 7);
            g_job.bgRemaining = cnt - 1;
            beginSpawnJob(SpawnKind::Bodyguard, g_filtNpcs[idx], s);
            pushToast("Spawning " + std::to_string(cnt) + " armed bodyguard(s)...");
            return true;
        }
        case ActionId::SpawnerCallBodyguards: {
            int moved = 0;
            float rad = pHeading * kDeg2Rad;
            Vec3 fwd{ -std::sin(rad), std::cos(rad), 0.0f };
            for (size_t i = 0; i < g_spawnedBodyguards.size(); ++i) {
                Ped bp = g_spawnedBodyguards[i];
                if (!bp.valid() || !N::ENTITY::DOES_ENTITY_EXIST(bp)) continue;
                float ang = (float)i * 1.1f;
                Vec3 dst{ pPos.x + fwd.x * 2.5f + std::cos(ang) * 1.8f,
                          pPos.y + fwd.y * 2.5f + std::sin(ang) * 1.8f, pPos.z };
                N::ENTITY::SET_ENTITY_COORDS(bp, dst);
                ++moved;
            }
            pushToast("Called " + std::to_string(moved) + " spawned bodyguard(s)");
            return true;
        }
        case ActionId::SpawnerDismissBodyguards: {
            int n = (int)g_spawnedBodyguards.size();
            for (Ped bp : g_spawnedBodyguards) deleteTrackedEntity(bp);
            g_spawnedBodyguards.clear();
            pushToast("Dismissed " + std::to_string(n) + " spawned bodyguard(s)");
            return true;
        }
        case ActionId::SpawnerDropWeaponKit: {
            constexpr int kKitCount = (int)(sizeof(data::kLoadoutKits) / sizeof(data::kLoadoutKits[0]));
            int kitIdx = std::clamp(s.spawnerDropKitIdx, 0, kKitCount - 1);
            const auto& kit = data::kLoadoutKits[kitIdx];

            // Primary path: spawn real pickable ground weapon pickups via GTA6.exe CPickupManager (DropFx verified!)
            uintptr_t base = E::mainModule().base;
            uintptr_t pickupMgr = 0;
            bool engineReady = base && g_sites.lockOk &&
                               E::isInMainText(base + kCreatePickupRva) &&
                               E::safeRead<uintptr_t>(base + kPickupMgrRva, pickupMgr) &&
                               pickupMgr >= 0x10000ULL;

            if (engineReady && g_weaponPickupHashes.empty()) {
                scanPickupDataManager();
            }

            uint32_t pickupHash = 0;
            if (g_allPickupHashes.find(kit.hash) != g_allPickupHashes.end()) {
                pickupHash = kit.hash;
            } else if (!g_weaponPickupHashes.empty()) {
                pickupHash = g_weaponPickupHashes[static_cast<size_t>(kitIdx) % g_weaponPickupHashes.size()];
            } else {
                pickupHash = E::joaat("WEAPONKIT_PISTOL_SERVICE_001");
            }

            if (engineReady && pickupHash != 0) {
                using CreatePickupFn = uintptr_t(__fastcall*)(
                    uintptr_t, uint32_t, const float*, const float*, uint64_t, uint64_t, void*);
                auto createFn = reinterpret_cast<CreatePickupFn>(base + kCreatePickupRva);
                float rad = pHeading * kDeg2Rad;
                float fx = -std::sin(rad), fy = std::cos(rad);
                float rx = fy, ry = -fx;

                int placed = 0;
                for (int k = -1; k <= 1; ++k) {
                    float px = pPos.x + fx * 2.3f + rx * (k * 0.85f);
                    float py = pPos.y + fy * 2.3f + ry * (k * 0.85f);
                    float pz = pPos.z;
                    float gz = pz;
                    if (N::WORLD::GET_GROUND_Z_FOR_3D_COORD(Vec3{ px, py, pz + 2.0f, 0.0f }, 0, &gz) != 0) {
                        pz = gz + 0.15f;
                    }
                    alignas(16) float pos4[4] = { px, py, pz, 0.0f };
                    alignas(16) float rot4[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
                    alignas(16) uint8_t extBuf[48]{};
                    extBuf[0x20] = 0xFFu;

                    uintptr_t placement = 0;
                    withGameLockSafe([&]() {
                        placement = createFn(pickupMgr, pickupHash, pos4, rot4, 0x1000000ULL, 0ULL, extBuf);
                    });

                    if (placement != 0) {
                        trackSpawnedPickup(placement);
                        ++placed;
                    }
                }
                {
                    char logBuf[160]{};
                    std::snprintf(logBuf, sizeof(logBuf), "[ShadesMenu] DropWeaponKit: kit='%s' pickupHash=0x%08X placed=%d (poolCount=%zu)",
                        kit.label, pickupHash, placed, g_weaponPickupHashes.size());
                    shviLog(logBuf);
                }
                if (placed > 0) {
                    // Also grant the weapon kit & ammo cleanly to player so weapons are immediately accessible
                    shades::engine::ScriptCtxGuard ctx;
                    N::WEAPON::GIVE_WEAPON_COLLECTION_TO_PED(playerPed, kit.hash);
                    pushToast("Dropped " + std::to_string(placed) + " pickup(s) & granted " + kit.label);
                    return true;
                }
            }

            // Fallback: equip loadout & refill ammo directly (inside ScriptCtxGuard)
            {
                shades::engine::ScriptCtxGuard ctx;
                N::WEAPON::GIVE_WEAPON_COLLECTION_TO_PED(playerPed, kit.hash);
                for (uint32_t ah : data::kAllAmmoTypeHashes) N::WEAPON::SET_PED_AMMO_BY_TYPE(playerPed, ah, 999);
                N::WEAPON::REFILL_AMMO_IN_CURRENT_PED_WEAPON(playerPed);
            }
            pushToast(std::string("Equipped weapon kit directly: ") + kit.label);
            return true;
        }
        case ActionId::SpawnerDeleteLast: {
            if (!g_spawnedPickups.empty()) {
                uintptr_t base = E::mainModule().base;
                uintptr_t pickupMgr = 0;
                TrackedPickup tp = g_spawnedPickups.back();
                g_spawnedPickups.pop_back();
                if (isTrackedPickupStillLive(tp) && base && g_sites.lockOk &&
                    E::isInMainText(base + kRemovePickupRva) &&
                    E::safeRead<uintptr_t>(base + kPickupMgrRva, pickupMgr) && pickupMgr >= 0x10000ULL) {
                    using RemovePickupFn = void(__fastcall*)(uintptr_t, uintptr_t);
                    withGameLockSafe([&]() {
                        reinterpret_cast<RemovePickupFn>(base + kRemovePickupRva)(pickupMgr, tp.placement);
                    });
                }
                pushToast("Removed last dropped weapon pickup");
                return true;
            }
            if (g_spawnedEntities.empty()) {
                pushToast("No spawned entities tracked");
                return true;
            }
            Entity last = g_spawnedEntities.back();
            g_spawnedEntities.pop_back();
            deleteTrackedEntity(last);
            pushToast("Deleted last spawned entity");
            return true;
        }
        case ActionId::SpawnerDeleteAll: {
            int n = (int)g_spawnedEntities.size();
            for (Entity e : g_spawnedEntities) deleteTrackedEntity(e);
            g_spawnedEntities.clear();
            g_spawnedBodyguards.clear();
            g_job.bgRemaining = 0;
            int np = (int)g_spawnedPickups.size();
            if (np > 0) {
                uintptr_t base = E::mainModule().base;
                uintptr_t pickupMgr = 0;
                if (base && g_sites.lockOk && E::isInMainText(base + kRemovePickupRva) &&
                    E::safeRead<uintptr_t>(base + kPickupMgrRva, pickupMgr) && pickupMgr >= 0x10000ULL) {
                    using RemovePickupFn = void(__fastcall*)(uintptr_t, uintptr_t);
                    auto remFn = reinterpret_cast<RemovePickupFn>(base + kRemovePickupRva);
                    for (const TrackedPickup& tp : g_spawnedPickups) {
                        if (!isTrackedPickupStillLive(tp)) continue;
                        withGameLockSafe([&]() {
                            remFn(pickupMgr, tp.placement);
                        });
                    }
                }
                g_spawnedPickups.clear();
            }
            pushToast("Deleted " + std::to_string(n) + " entities & " + std::to_string(np) + " pickups");
            return true;
        }
        default:
            return false;
    }
}

bool isPoolsEnumerated() {
    return g_enumerated && (!g_allVehs.empty() || !g_allNpcs.empty() || !g_allAnimals.empty() || !g_allProps.empty());
}

bool getSelectedSpawnerModel(int kind, const ShadesState& s, uint32_t& outHash32, std::string& outLabel) {
    if (kind == 0 && !g_filtVehs.empty()) {
        int i = std::clamp(s.spawnerVehIdx, 0, (int)g_filtVehs.size() - 1);
        outHash32 = g_filtVehs[i].hash32; outLabel = g_filtVehs[i].label; return true;
    }
    if (kind == 1 && !g_filtNpcs.empty()) {
        int i = std::clamp(s.spawnerNpcIdx, 0, (int)g_filtNpcs.size() - 1);
        outHash32 = g_filtNpcs[i].hash32; outLabel = g_filtNpcs[i].label; return true;
    }
    if (kind == 2 && !g_filtAnimals.empty()) {
        int i = std::clamp(s.spawnerAnimalIdx, 0, (int)g_filtAnimals.size() - 1);
        outHash32 = g_filtAnimals[i].hash32; outLabel = g_filtAnimals[i].label; return true;
    }
    if (kind == 3 && !g_filtProps.empty()) {
        int i = std::clamp(s.spawnerPropIdx, 0, (int)g_filtProps.size() - 1);
        outHash32 = g_filtProps[i].hash32; outLabel = g_filtProps[i].label; return true;
    }
    return false;
}

bool findModelByKeywords(int kind, const char* const* keywords, int kwCount, int fallbackCat, int variantIdx,
                         uint32_t& outHash32, std::string& outLabel)
{
    const auto& pool = (kind == 0) ? g_allVehs
                     : (kind == 1) ? g_allNpcs
                     : (kind == 2) ? g_allAnimals
                                   : g_allProps;
    if (pool.empty()) return false;

    std::vector<const ModelRec*> matches;
    if (keywords && kwCount > 0) {
        for (const auto& r : pool) {
            for (int k = 0; k < kwCount; ++k) {
                if (keywords[k] && strContainsCI(r.label, keywords[k])) {
                    matches.push_back(&r);
                    break;
                }
            }
            if (matches.size() >= 32) break;
        }
    }
    if (matches.empty() && fallbackCat > 0) {
        for (const auto& r : pool) {
            bool ok = false;
            if (kind == 0) {
                uint8_t wantCls = (fallbackCat < 22) ? kUiCatToVehClass[fallbackCat] : 255;
                ok = (wantCls == 255 || r.cat == wantCls);
            } else {
                ok = (r.cat == (uint8_t)fallbackCat);
            }
            if (ok) {
                matches.push_back(&r);
                if (matches.size() >= 32) break;
            }
        }
    }
    const ModelRec* chosen = !matches.empty()
        ? matches[static_cast<size_t>(std::max(0, variantIdx)) % matches.size()]
        : &pool[static_cast<size_t>(std::max(0, variantIdx)) % pool.size()];
    outHash32 = chosen->hash32;
    outLabel  = chosen->label;
    return true;
}

bool hasModelHash(int kind, uint32_t hash32, std::string& outLabel) {
    const auto& pool = (kind == 0) ? g_allVehs
                     : (kind == 1) ? g_allNpcs
                     : (kind == 2) ? g_allAnimals
                                   : g_allProps;
    for (const auto& r : pool) {
        if (r.hash32 == hash32) {
            outLabel = r.label;
            return true;
        }
    }
    return false;
}

int collectModelsByKeywords(int kind, const char* const* keywords, int kwCount,
                            const char* excludeKw, std::vector<std::pair<uint32_t, std::string>>& out)
{
    const auto& pool = (kind == 0) ? g_allVehs
                     : (kind == 1) ? g_allNpcs
                     : (kind == 2) ? g_allAnimals
                                   : g_allProps;
    int added = 0;
    for (const auto& r : pool) {
        if (excludeKw && excludeKw[0] && strContainsCI(r.label, excludeKw)) continue;
        bool matched = false;
        for (int k = 0; k < kwCount; ++k) {
            if (keywords[k] && strContainsCI(r.label, keywords[k])) { matched = true; break; }
        }
        if (!matched) continue;
        bool dup = false;
        for (const auto& ex : out) {
            if (ex.first == r.hash32) { dup = true; break; }
        }
        if (!dup) {
            out.emplace_back(r.hash32, r.label);
            ++added;
        }
    }
    return added;
}

bool enqueueSceneSpawn(int kind, uint32_t hash32, Vec3 pos, float headingDeg, int tag, SceneSpawnCb cb) {
    if (g_sceneQueue.size() >= 64) return false;
    const auto& pool = (kind == 0) ? g_allVehs
                     : (kind == 1) ? g_allNpcs
                     : (kind == 2) ? g_allAnimals
                                   : g_allProps;
    for (const auto& r : pool) {
        if (r.hash32 == hash32) {
            g_sceneQueue.push_back(SceneSpawnRequest{ kind, r, pos, headingDeg, tag, cb });
            return true;
        }
    }
    // For Scene Studio's 26,531-object browser, resolve exact key64 + packed from the full live CBaseModelInfo index!
    if (kind == 3) {
        auto itObj = g_allObjHashToKey.find(hash32);
        if (itObj != g_allObjHashToKey.end()) {
            ModelRec rec{};
            rec.key64  = itObj->second.first;
            rec.hash32 = hash32;
            rec.packed = itObj->second.second;
            char hexBuf[32];
            std::snprintf(hexBuf, sizeof(hexBuf), "Prop 0x%08X", hash32);
            rec.label = hexBuf;
            g_sceneQueue.push_back(SceneSpawnRequest{ kind, std::move(rec), pos, headingDeg, tag, cb });
            return true;
        }
        // Do NOT silently spawn a random unrelated prop (pool[0]) if this interior/region .ytyp isn't resident!
        return false;
    }
    // Do NOT silently fall back to pool[0] — callers (like CharSwapCloneSelf) rely on false to try other pools!
    return false;
}

bool enqueuePedSpawnByKey64(uint64_t key64, const std::string& label, Vec3 pos, float headingDeg, int tag, SceneSpawnCb cb) {
    if (key64 == 0ULL || g_sceneQueue.size() >= 64) return false;
    ModelRec rec{};
    bool foundInPool = false;
    for (const auto& r : g_allNpcs) {
        if (r.key64 == key64) { rec = r; foundInPool = true; break; }
    }
    if (!foundInPool) {
        for (const auto& r : g_allAnimals) {
            if (r.key64 == key64) { rec = r; foundInPool = true; break; }
        }
    }
    if (!foundInPool) {
        uint32_t sp = 0;
        if (!lookupStreamPackedId(key64, sp) || sp == 0) {
            char lbuf[160]{};
            std::snprintf(lbuf, sizeof(lbuf), "[ShadesMenu] Spawner: enqueuePedSpawnByKey64 NOT FOUND key=0x%llX ('%s')",
                static_cast<unsigned long long>(key64), label.c_str());
            shviLog(lbuf);
            return false;
        }
        rec.key64 = key64;
        rec.hash32 = static_cast<uint32_t>(key64 & 0xFFFFFFFFULL);
        rec.packed = sp;
        rec.label = label;
    } else if (!label.empty()) {
        rec.label = label;
    }
    g_sceneQueue.push_back(SceneSpawnRequest{ 1, rec, pos, headingDeg, tag, cb });
    return true;
}

int getSceneSpawnQueueCount() {
    return (int)g_sceneQueue.size() + ((g_job.phase != JobPhase::Idle && g_job.isSceneSpawn) ? 1 : 0);
}

void clearSceneSpawnQueue() {
    auto pending = std::move(g_sceneQueue);
    g_sceneQueue.clear();
    for (const auto& req : pending) {
        if (req.cb) req.cb(req.tag, Entity{}, false, req.rec.hash32, req.rec.label);
    }
}

void cancelSceneSpawnByTag(int tag) {
    if (tag <= 0) return;
    for (auto it = g_sceneQueue.begin(); it != g_sceneQueue.end(); ) {
        if (it->tag == tag) it = g_sceneQueue.erase(it);
        else ++it;
    }
    if (g_job.phase == JobPhase::Streaming && g_job.isSceneSpawn && g_job.sceneTag == tag) {
        releaseActiveStream();
        g_job.phase = JobPhase::Idle;
        g_job.isSceneSpawn = false;
        g_job.sceneCb = nullptr;
    }
}

void cancelQueuedByCallback(SceneSpawnCb cb) {
    if (!cb) return;
    std::vector<SceneSpawnRequest> cancelled;
    for (auto it = g_sceneQueue.begin(); it != g_sceneQueue.end(); ) {
        if (it->cb == cb) {
            cancelled.push_back(std::move(*it));
            it = g_sceneQueue.erase(it);
        } else {
            ++it;
        }
    }
    for (const auto& req : cancelled) {
        if (req.cb) req.cb(req.tag, Entity{}, false, req.rec.hash32, req.rec.label);
    }
    // Also cancel an in-flight Streaming job (safe before ped/obj factory queue) owned by this callback
    if (g_job.phase == JobPhase::Streaming && g_job.isSceneSpawn && g_job.sceneCb == cb) {
        SceneSpawnCb doneCb = g_job.sceneCb;
        int tag = g_job.sceneTag;
        uint32_t h32 = g_job.rec.hash32;
        std::string lbl = g_job.rec.label;
        releaseActiveStream();
        g_job.phase = JobPhase::Idle;
        g_job.isSceneSpawn = false;
        g_job.sceneCb = nullptr;
        if (doneCb) doneCb(tag, Entity{}, false, h32, lbl);
    }
}

void cancelPendingSpawns() {
    clearSceneSpawnQueue();
    g_job.bgRemaining = 0;
    if (g_job.phase == JobPhase::Streaming) {
        SceneSpawnCb doneCb = g_job.isSceneSpawn ? g_job.sceneCb : nullptr;
        int tag = g_job.sceneTag;
        uint32_t h32 = g_job.rec.hash32;
        std::string lbl = g_job.rec.label;
        releaseActiveStream();
        g_job.phase = JobPhase::Idle;
        g_job.isSceneSpawn = false;
        g_job.sceneCb = nullptr;
        if (doneCb) doneCb(tag, Entity{}, false, h32, lbl);
    }
}

void shutdown() {
    g_sceneQueue.clear();
    releaseActiveStream(false);
    tickDeferredStreamReleases(true);
    g_job.phase = JobPhase::Idle;
    g_job.bgRemaining = 0;
    g_job.isSceneSpawn = false;
    g_job.sceneCb = nullptr;
}

} // namespace shades::features::spawner
