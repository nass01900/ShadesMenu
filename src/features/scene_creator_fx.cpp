#include "features/scene_creator_fx.h"
#include "features/shades_features.h"
#include "features/spawner_fx.h"
#include "features/ptfx_spooner_fx.h"
#include "features/meta_tuning_fx.h"
#include "features/wardrobe_morphs_fx.h"
#include "data/catalog_loader.h"
#include "data/shades_data.h"
#include "engine/gamepad.h"
#include "engine/rage_engine.h"
#include "engine/world_pools.h"
#include "natives.h"
#include "data/extra_natives.h"
#include "data/gta6_tables.h"
#include "data/leonida_extracted.h"
#include "data/nod_presets_extra.h"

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
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

using namespace shvi;
namespace N = shvi::natives;
namespace X = shades::xnat;
namespace E = shades::engine;

namespace shades::features::scene_creator {

std::vector<std::string> g_outlinerLabels      = { "(Empty Scene — Place an Entity)" };
std::vector<std::string> g_diskSceneLabels     = { "Slot 1 (scene_1.scene)", "Slot 2 (scene_2.scene)", "Slot 3 (scene_3.scene)",
                                                   "Slot 4 (scene_4.scene)", "Slot 5 (scene_5.scene)", "Slot 6 (scene_6.scene)" };
std::vector<std::string> g_actorSpeechLabels   = { "Curse (High)" };
std::vector<std::string> g_actorScenarioLabels = { "Loading scenarios..." };
std::vector<std::string> g_sceneVehPartLabels  = { "(Click Scan Asset)" };
std::vector<std::string> g_sceneVehLookLabels  = { "(Click Scan Asset)" };

const std::vector<const char*>& scenarioLabels() {
    static const std::vector<const char*> kList = {
        "1. Vice City Bank Heist Stand-Off",
        "2. Highway Convoy Ambush",
        "3. Beach Party & Dance Floor",
        "4. Alligator Swamp Safari",
        "5. 3-Way Gang Turf War",
        "6. Stunt Arena & Flaming Rings",
        "7. Downtown Riot Chaos",
        "8. VIP Motorcade & Bodyguards",
        "9. Demolition Derby Pit",
        "10. Ghost Rider Hellgate",
        "11. Movie Car Chase Setup",
        "12. Super Punch Bowling Alley"
    };
    return kList;
}

const std::vector<const char*>& placeKindLabels() {
    static const std::vector<const char*> kList = {
        "Vehicle (Spawner Pick)",
        "NPC / Actor (Spawner Pick)",
        "Animal (Spawner Pick)",
        "Prop / Object (Spawner Pick)",
        "PTFX Pyro Emitter (Current FX)"
    };
    return kList;
}

const std::vector<const char*>& actorFactionLabels() {
    static const std::vector<const char*> kList = {
        "Neutral Civilian",
        "Player Ally / Bodyguard",
        "Faction A (Blue Team)",
        "Faction B (Red Team)",
        "Police / SWAT Law",
        "Hostile Enemy"
    };
    return kList;
}

const std::vector<const char*>& actorRoleLabels() {
    static const std::vector<const char*> kList = {
        "Stand Guard",
        "Patrol / Wander Area",
        "Attack Player",
        "Faction A vs B Shootout",
        "Flee in Panic",
        "Follow Player",
        "Drive Assigned Vehicle",
        "Dance / Perform Emote"
    };
    return kList;
}

const std::vector<const char*>& camBookmarkLabels() {
    static const std::vector<const char*> kList = {
        "Camera Slot 1",
        "Camera Slot 2",
        "Camera Slot 3",
        "Camera Slot 4",
        "Camera Slot 5",
        "Camera Slot 6"
    };
    return kList;
}

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kDeg2Rad = kPi / 180.0f;

inline Vec3 vAdd(Vec3 a, Vec3 b) { return Vec3{ a.x + b.x, a.y + b.y, a.z + b.z }; }
inline Vec3 vSub(Vec3 a, Vec3 b) { return Vec3{ a.x - b.x, a.y - b.y, a.z - b.z }; }
inline Vec3 vMul(Vec3 a, float s) { return Vec3{ a.x * s, a.y * s, a.z * s }; }
inline float vLenSq(Vec3 a) { return a.x * a.x + a.y * a.y + a.z * a.z; }
inline float vLen(Vec3 a) { return std::sqrt(vLenSq(a)); }

inline Vec3 camForwardRad() {
    Vec3 rot = N::CAMERA::GET_GAMEPLAY_CAM_ROT(2);
    float rx = rot.x, rz = rot.z, cx = std::cos(rx);
    return Vec3{ -std::sin(rz) * cx, std::cos(rz) * cx, std::sin(rx) };
}

inline bool worldToScreenNorm(const float vp[16], Vec3 p, float& outNx, float& outNy) {
    float cx = vp[0] * p.x + vp[4] * p.y + vp[8]  * p.z + vp[12];
    float cy = vp[1] * p.x + vp[5] * p.y + vp[9]  * p.z + vp[13];
    float cw = vp[3] * p.x + vp[7] * p.y + vp[11] * p.z + vp[15];
    if (cw < 0.05f) return false;
    float nx = cx / cw;
    float ny = cy / cw;
    if (nx < -1.15f || nx > 1.15f || ny < -1.15f || ny > 1.15f) return false;
    outNx = nx * 0.5f + 0.5f;
    outNy = 0.5f - ny * 0.5f;
    return true;
}

// ---- Scene Entity Record ----
struct SceneItem {
    int         uid = 0;
    int         kind = 0; // 0=Veh, 1=NPC, 2=Animal, 3=Prop, 4=FX Emitter
    uint32_t    hash32 = 0;
    std::string label;
    Entity      ent{};
    bool        spawnPending = false;
    Vec3        anchorPos{};   // Base anchor for precision X/Y/Z offset sliders
    Vec3        stagedPos{};
    Vec3        stagedRot{};   // pitch, roll, yaw (deg)
    bool        frozen = true;
    bool        invincible = false;
    int         settleTicks = 0;       // wait 4 ticks for ground-snap & CPedIntelligence init before freezing/AI setup!
    bool        actorSetupPending = false;

    // Actor Director properties (NPCs / Animals)
    int         kitIdx = -1;     // -1 = unarmed / default
    int         animIdx = -1;    // -1 = none
    int         factionIdx = 0;  // 0..5
    int         roleIdx = 0;     // 0..7
    int         speechIdx = 0;
    int         driveVehUid = 0; // optional vehicle uid for Drive role
    bool        animPending = false;
    int         animWaitTicks = 0;

    // PTFX Emitter properties (kind == 4)
    int         fxPresetIdx = 0;
    float       fxScale = 1.5f;
    float       fxPulseSec = 0.65f;
    float       fxAccum = 0.0f;

    // Scene Studio 2.0 / 2.3: Blueprint Mode Parent/Child Attachment Hierarchy & Native Entity Resizer
    int         parentUid = 0;
    bool        isBlueprintRoot = false;
    int         attachBoneIdx = 0;      // 0=Entity Root, 1=Head, 2=RHand, 3=LHand, 4=Pelvis, 5=Spine, 6=Feet
    bool        attachCollision = false;// Default false so attached props don't ragdoll/launch NPCs
    bool        attachPending = false;  // Deferred auto-attach once both parent & child finish streaming
    bool        entAttached = false;    // Local mirror of live RAGE attachment state (avoids untested IS_ENTITY_ATTACHED native)
    Vec3        attachOff{};
    Vec3        attachRot{};
    float       scaleXY = 1.0f;
    float       scaleZ  = 1.0f;

    // Scene Studio 2.2: Scanned Per-Asset Material, Visual, Physics & Fragment state
    bool        fragBroken = false;     // Guard: never write fwEntity::SetMatrix scale on shattered fragInst!
    bool        visible = true;
    bool        collision = true;
    bool        dynamicPhys = false;
    bool        gravity = true;
    bool        kickable = false;
    int         alpha = 255;
    int         tintIdx = 0;
    float       burnLevel = 0.0f;
    float       matFill = 0.0f;
    int         lodDist = 300;
    float       breakScale = 1.0f;
    float       vehDirt = 0.0f;
    int         vehLivery = 0;
    bool        vehNeonOn = false;
    int         vehPaintIdx = 0;
    int         vehSecIdx = 0;
    int         vehNeonIdx = 1;
};

struct TransformUndoEntry {
    int   uid = 0;
    Vec3  pos{};
    Vec3  rot{};
    Vec3  anchor{};
    Vec3  attachOff{};
    Vec3  attachRot{};
    float scaleXY = 1.0f;
    float scaleZ  = 1.0f;
};

struct SeqKeyframe {
    Vec3  pos{};
    float yawRad = 0.0f;
    float pitchRad = 0.0f;
};

static std::vector<TransformUndoEntry> g_undoStack;
static std::vector<TransformUndoEntry> g_redoStack;
static std::vector<SeqKeyframe>        g_seqKeyframes;
static bool  g_seqPlaying = false;
static float g_seqPlayTime = 0.0f;

struct CamBookmark {
    bool  valid = false;
    Vec3  pos{};
    float yawRad = 0.0f;
    float pitchRad = 0.0f;
};

static std::vector<SceneItem> g_items;
static int         g_nextUid = 1;
static int         g_activeBpRootUid = 0;
static bool        g_outlinerSnapDirty = true;
static int         g_outlinerRefreshTick = 0;
static int         g_scaleCheckTick = 0;
static std::vector<SceneOutlinerRow> g_cachedOutlinerRows;
static int         g_cachedCounts[4]{}; // veh, act, prp, fx
static std::string g_sceneName = "Untitled Scene";
static bool        g_actionLive = false;
static CamBookmark g_camSlots[6]{};

// Smooth Camera Bookmark glide state
static bool  g_camGliding = false;
static Vec3  g_camGlideTarget{};
static float g_camGlideYaw = 0.0f;
static float g_camGlidePitch = 0.0f;
static int   g_camGlideTicks = 0;

// Studio FreeCam state
static bool  g_prevStudioCam = false;
static Vec3  g_studioCamPos{};
static Vec3  g_savedPlayerPos{};
static bool  g_hasSavedPlayerPos = false;
static float g_prevSlowMo = 1.0f;
static E::gamepad::PadTracker g_studioPad;

// Async 3D Reticle Raycast state
static int   g_reticleProbeHandle = 0;
static int   g_reticleProbeAge = 0;
static int   g_reticleCastCooldown = 0;
static Vec3  g_reticleWorldPos{};
static bool  g_reticleValid = false;
static float g_reticleDist = 14.0f;

// Outliner sync state
static int   g_lastSelectedUid = -1;
static float g_lastEditOffX = 0.0f, g_lastEditOffY = 0.0f, g_lastEditOffZ = 0.0f;
static float g_lastEditPitch = 0.0f, g_lastEditRoll = 0.0f, g_lastEditYaw = 0.0f;
static bool  g_lastEditFrozen = true, g_lastEditInvinc = false;
static float g_lastEditScale = 1.0f, g_lastEditScaleXY = 1.0f, g_lastEditScaleZ = 1.0f;
static bool  g_lastEditVisible = true, g_lastEditCollision = true, g_lastEditDynamic = false, g_lastEditGravity = true, g_lastEditKickable = false;
static float g_lastEditAlpha = 255.0f, g_lastEditTintIdx = 0.0f, g_lastEditBurn = 0.0f, g_lastEditMatFill = 0.0f, g_lastEditLod = 300.0f;
static float g_lastEditBreakScale = 1.0f, g_lastEditVehDirt = 0.0f, g_lastEditVehLivery = 0.0f;
static int   g_lastEditAttachBone = 0;
static bool  g_lastEditAttachCol  = false;
static std::vector<uint32_t> g_sceneVehPartHashes;
static std::vector<int>      g_sceneVehLookIndices;
static int                   g_sceneVehScannedUid = -1;
static int   g_lastEditFxPreset = 0;
static float g_lastEditFxScale = 2.0f, g_lastEditFxPulse = 0.65f;
static int   g_idleCamTickDiv = 0;
static Vec3  g_lastQuickPlacePos{};
static int   g_quickPlaceStackIdx = 0;
static int   g_scenarioCooldownTicks = 0;
static int   g_speakCooldownTicks = 0;
static std::unordered_map<uint32_t, std::vector<int>> g_npcVoiceCache; // hash32 -> verified working kAmbientSpeechLines indices

// ---- Per-Asset Capability Scanner Cache (cached per model hash32 -> 0 per-frame overhead!) ----
struct CachedAssetCaps {
    uint32_t capMask = 0u; // bit0=DrawData/Alpha, 1=Tint, 2=Fragment, 3=Physics, 4=Burn, 5=MatFill, 6=VehShader, 7=Metabolism
    int      maxTint = 16;
    char     summary[96]{};
};
static std::unordered_map<uint32_t, CachedAssetCaps> g_assetCapCache;

// ---- Per-Actor Scenario Compatibility Scanner (paced async probe, cached per ped hash32!) ----
static std::unordered_map<uint32_t, std::vector<int>> g_actorScenCache; // hash32 -> verified meta_tuning scenario indices
static std::vector<int> g_actorScenUiMap; // Maps g_actorScenarioLabels[uiIdx] -> meta_tuning::g_scenarioLabels[realIdx]
static uint32_t    g_lastScenListHash = 0xFFFFFFFFu;
static size_t      g_lastScenListValidCnt = 0;
static size_t      g_lastScenTotalCnt = 0;
static std::string g_lastScenFilterStr;

struct ScenarioScanJob {
    bool             active = false;
    int              uid = 0;
    uint32_t         hash32 = 0;
    int              kind = 1;
    std::string      label;
    bool             wasFrozen = false;
    std::vector<int> candidates;
    int              curPos = 0;
    int              waitTicks = 0; // 0 = start next candidate, >0 = wait for RAGE to engage then verify
    uint32_t         activeScHash = 0;
    int              activeRealIdx = -1;
    std::vector<int> found;
};
static ScenarioScanJob g_scenScan;

struct VehPaintSwatch { const char* name; uint8_t r, g, b; };
static constexpr VehPaintSwatch kSceneVehPaints[16] = {
    { "Vice Neon Pink",    255,  45, 165 },
    { "Miami Cyan",          0, 225, 255 },
    { "Midnight Obsidian",  14,  16,  22 },
    { "Pearl White",       242, 245, 250 },
    { "Ferrari Corsa Red", 220,  22,  32 },
    { "Sunset Orange",     255, 110,  18 },
    { "Solar Gold",        255, 200,  28 },
    { "Emerald Viper",      24, 210,  95 },
    { "Cobalt Hyperblue",   20,  95, 255 },
    { "Ultraviolet",       145,  45, 255 },
    { "Crimson Wine",      125,  14,  38 },
    { "Military Olive",     84,  98,  66 },
    { "Desert Sand",       196, 172, 128 },
    { "Graphite Steel",     72,  78,  88 },
    { "Acid Lime",         165, 255,  24 },
    { "Chrome Silver",     210, 218, 228 }
};

static bool strContainsCI(const std::string& hay, const char* needle) {
    if (!needle || !needle[0]) return true;
    size_t nLen = std::strlen(needle);
    if (nLen > hay.size()) return false;
    for (size_t i = 0; i + nLen <= hay.size(); ++i) {
        bool ok = true;
        for (size_t j = 0; j < nLen; ++j) {
            char a = hay[i + j]; if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
            char b = needle[j];  if (b >= 'A' && b <= 'Z') b = static_cast<char>(b - 'A' + 'a');
            if (a != b) { ok = false; break; }
        }
        if (ok) return true;
    }
    return false;
}

static bool isAnimalScenarioName(const std::string& s) {
    static constexpr const char* kAniKeys[] = {
        "animal", "dog", "cat", "bird", "gator", "croc", "alligator", "deer", "boar",
        "pig", "horse", "cow", "bull", "shark", "fish", "dolphin", "whale", "seagull",
        "pelican", "heron", "crow", "pigeon", "chicken", "rooster", "rat", "raccoon",
        "squirrel", "rabbit", "coyote", "fox", "bear", "panther", "cougar", "iguana",
        "lizard", "snake", "frog", "turtle", "crab", "flamingo", "parrot", "duck", "owl", "hawk"
    };
    for (const char* k : kAniKeys) {
        if (strContainsCI(s, k)) return true;
    }
    return false;
}

static void syncActorScenarioLabelsLocked(uint32_t hash32, const char* searchFilter) {
    const auto& allScens = meta_tuning::g_scenarioLabels;
    const size_t totalCnt = allScens.size();
    if (totalCnt == 0) return;

    auto it = g_actorScenCache.find(hash32);
    const bool hasScanned = (it != g_actorScenCache.end() && !it->second.empty());
    const size_t validCnt = hasScanned ? it->second.size() : 0;
    const char* flt = searchFilter ? searchFilter : "";

    if (hash32 == g_lastScenListHash && validCnt == g_lastScenListValidCnt &&
        totalCnt == g_lastScenTotalCnt && g_lastScenFilterStr == flt && !g_actorScenarioLabels.empty()) {
        return;
    }
    g_lastScenListHash     = hash32;
    g_lastScenListValidCnt = validCnt;
    g_lastScenTotalCnt     = totalCnt;
    g_lastScenFilterStr    = flt;

    std::vector<std::string> labels;
    std::vector<int>         idxMap;
    labels.reserve(hasScanned ? validCnt : std::min<size_t>(totalCnt, 256));
    idxMap.reserve(hasScanned ? validCnt : std::min<size_t>(totalCnt, 256));

    if (hasScanned) {
        for (int ri : it->second) {
            if (ri >= 0 && ri < static_cast<int>(totalCnt) && strContainsCI(allScens[ri], flt)) {
                labels.emplace_back(std::string("[OK] ") + allScens[ri]);
                idxMap.push_back(ri);
            }
        }
        // If user typed a search term that isn't in the scanned subset, also show matching unscanned scenarios below!
        if (flt[0] != '\0') {
            for (int i = 0; i < static_cast<int>(totalCnt); ++i) {
                if (!strContainsCI(allScens[i], flt)) continue;
                bool dup = false;
                for (int ri : it->second) if (ri == i) { dup = true; break; }
                if (!dup) {
                    labels.emplace_back(allScens[i]);
                    idxMap.push_back(i);
                }
            }
        }
    } else {
        for (int i = 0; i < static_cast<int>(totalCnt); ++i) {
            if (strContainsCI(allScens[i], flt)) {
                labels.emplace_back(allScens[i]);
                idxMap.push_back(i);
            }
        }
    }
    if (labels.empty()) {
        labels.emplace_back(flt[0] ? "(No matching scenarios)" : "Loading scenarios...");
        idxMap.push_back(-1);
    }

    g_actorScenUiMap = std::move(idxMap);
    std::lock_guard<std::mutex> lk(g_mutex);
    g_actorScenarioLabels = std::move(labels);
}

static int resolveActorScenarioRealIdx(int uiIdx) {
    if (g_actorScenUiMap.empty()) return -1;
    int ci = std::clamp(uiIdx, 0, static_cast<int>(g_actorScenUiMap.size()) - 1);
    return g_actorScenUiMap[ci];
}

// Builds a smart, fast, species-aware candidate list for live per-actor scenario probing!
static void buildScenarioCandidatesForActor(const SceneItem& it, const char* searchFilter, std::vector<int>& outCands) {
    outCands.clear();
    const auto& allScens = meta_tuning::g_scenarioLabels;
    const int n = static_cast<int>(allScens.size());
    if (n == 0) return;

    // 1. If user typed a search filter, probe ALL scenarios matching that filter (up to 220)!
    if (searchFilter && searchFilter[0] != '\0') {
        for (int i = 0; i < n && static_cast<int>(outCands.size()) < 220; ++i) {
            if (strContainsCI(allScens[i], searchFilter)) outCands.push_back(i);
        }
        return;
    }

    // 2. Animals (kind == 2): prioritize species-matching scenarios + all animal scenarios!
    if (it.kind == 2) {
        static constexpr const char* kSpeciesMap[][4] = {
            { "gator", "croc", "alligator", "reptile" },
            { "dog", "hound", "shepherd", "husky" },
            { "retriever", "rott", "poodle", "pug" },
            { "cat", "cougar", "panther", "lion" },
            { "bird", "gull", "pelican", "heron" },
            { "crow", "pigeon", "flamingo", "parrot" },
            { "duck", "chicken", "rooster", "owl" },
            { "deer", "elk", "boar", "pig" },
            { "horse", "cow", "bull", "goat" },
            { "shark", "dolphin", "whale", "fish" },
            { "rat", "raccoon", "squirrel", "rabbit" },
            { "iguana", "lizard", "snake", "turtle" },
            { "coyote", "fox", "bear", "skunk" }
        };
        std::vector<const char*> speciesKw;
        for (const auto& grp : kSpeciesMap) {
            bool hit = false;
            for (const char* k : grp) if (strContainsCI(it.label, k)) { hit = true; break; }
            if (hit) { for (const char* k : grp) speciesKw.push_back(k); }
        }
        // First pass: exact species matches
        for (int i = 0; i < n && static_cast<int>(outCands.size()) < 160; ++i) {
            for (const char* k : speciesKw) {
                if (strContainsCI(allScens[i], k)) { outCands.push_back(i); break; }
            }
        }
        // Second pass: generic animal scenarios
        for (int i = 0; i < n && static_cast<int>(outCands.size()) < 200; ++i) {
            if (!isAnimalScenarioName(allScens[i])) continue;
            if (std::find(outCands.begin(), outCands.end(), i) == outCands.end()) outCands.push_back(i);
        }
        // Third pass: universal ambient idle/graze/sleep/rest/wander if very few found
        if (outCands.size() < 40) {
            static constexpr const char* kAniFallback[] = { "idle", "graze", "sleep", "rest", "sit", "lie", "sunbath", "swim" };
            for (int i = 0; i < n && static_cast<int>(outCands.size()) < 120; ++i) {
                for (const char* k : kAniFallback) {
                    if (strContainsCI(allScens[i], k)) {
                        if (std::find(outCands.begin(), outCands.end(), i) == outCands.end()) outCands.push_back(i);
                        break;
                    }
                }
            }
        }
        return;
    }

    // 3. Human NPCs (kind == 1): skip animal scenarios & probe a diverse 160-scenario human set (~4s)!
    static constexpr const char* kHumanPriority[] = {
        "lean", "sit", "smoke", "drink", "phone", "guard", "cop", "dance", "music",
        "beach", "bench", "bar", "bbq", "yoga", "gym", "fish", "clipboard", "bino",
        "janitor", "mechanic", "cheer", "clap", "selfie", "photo", "talk", "chat",
        "coffee", "eat", "guitar", "dj", "security", "patrol", "hangout", "chill", "sunbath"
    };
    for (int i = 0; i < n && static_cast<int>(outCands.size()) < 160; ++i) {
        if (isAnimalScenarioName(allScens[i])) continue;
        for (const char* k : kHumanPriority) {
            if (strContainsCI(allScens[i], k)) { outCands.push_back(i); break; }
        }
    }
}

// Per-Vehicle Chopshop Mod & Look Preset Scanner (cached per vModel -> 0ms on repeat scans!)
static std::unordered_map<uint64_t, std::vector<int>> g_sceneVehCompatCache;

static void scanSceneVehicleMods(Vehicle veh, int itemUid, int& outCompatCnt, int& outLookCnt) {
    outCompatCnt = 0;
    outLookCnt = 0;
    if (!veh.valid() || !N::ENTITY::DOES_ENTITY_EXIST(veh)) return;
    g_sceneVehScannedUid = itemUid;
    uint64_t vModel = N::ENTITY::GET_ENTITY_MODEL(veh);

    std::vector<std::string> pLabels;
    std::vector<uint32_t>    pHashes;
    constexpr int rn = static_cast<int>(sizeof(data::kVehicleRecipes) / sizeof(data::kVehicleRecipes[0]));
    auto cachedIt = g_sceneVehCompatCache.find(vModel);
    if (cachedIt == g_sceneVehCompatCache.end()) {
        std::vector<int> compatIndices;
        for (int i = 0; i < rn; ++i) {
            if (N::VEHICLE::IS_RECIPE_AVAILABLE_FOR_VEHICLE(veh, data::kVehicleRecipes[i].hash)) {
                compatIndices.push_back(i);
            }
        }
        cachedIt = g_sceneVehCompatCache.emplace(vModel, std::move(compatIndices)).first;
    }
    for (int idx : cachedIt->second) {
        bool fitted = N::VEHICLE::IS_VEHICLE_RECIPE_SET(veh, data::kVehicleRecipes[idx].hash);
        pLabels.push_back((fitted ? "[ON] " : "") + std::string(data::kVehicleRecipes[idx].label));
        pHashes.push_back(data::kVehicleRecipes[idx].hash);
        ++outCompatCnt;
    }
    for (int i = 0; i < rn; ++i) {
        if (std::find(pHashes.begin(), pHashes.end(), data::kVehicleRecipes[i].hash) == pHashes.end()) {
            pLabels.push_back(std::string("[TRY] ") + data::kVehicleRecipes[i].label);
            pHashes.push_back(data::kVehicleRecipes[i].hash);
        }
    }
    if (pLabels.empty()) { pLabels.push_back("(No recipes)"); pHashes.push_back(0u); }

    std::vector<std::string> lLabels;
    std::vector<int>         lIndices;
    constexpr int pn = static_cast<int>(sizeof(data::kVehicleLookPresets) / sizeof(data::kVehicleLookPresets[0]));
    for (int i = 0; i < pn; ++i) {
        if (data::kVehicleLookPresets[i].modelHash == vModel) {
            lLabels.push_back(std::string("[MATCH] ") + data::kVehicleLookPresets[i].label);
            lIndices.push_back(i);
            ++outLookCnt;
        }
    }
    for (int i = 0; i < pn; ++i) {
        if (data::kVehicleLookPresets[i].modelHash != vModel) {
            lLabels.push_back(data::kVehicleLookPresets[i].label);
            lIndices.push_back(i);
        }
    }
    if (lLabels.empty()) { lLabels.push_back("(No presets)"); lIndices.push_back(-1); }

    g_sceneVehPartHashes  = std::move(pHashes);
    g_sceneVehLookIndices = std::move(lIndices);
    std::lock_guard<std::mutex> lk(g_mutex);
    g_sceneVehPartLabels  = std::move(pLabels);
    g_sceneVehLookLabels  = std::move(lLabels);
}

// Per-Asset Capability Scanner — probes live RAGE entity pointers & natives ONCE, caches per hash32!
static const CachedAssetCaps& scanAndCacheAssetCaps(const SceneItem& it, bool forceRescan = false) {
    if (!forceRescan) {
        auto existing = g_assetCapCache.find(it.hash32);
        if (existing != g_assetCapCache.end()) {
            if (it.kind == 0 && g_sceneVehScannedUid != it.uid && it.ent.valid() && N::ENTITY::DOES_ENTITY_EXIST(it.ent)) {
                int mc = 0, lc = 0;
                scanSceneVehicleMods(Vehicle(it.ent), it.uid, mc, lc);
            }
            return existing->second;
        }
    }

    CachedAssetCaps c{};
    E::rage::EntityCaps rc{};
    int vehModCnt = 0, vehLookCnt = 0;
    uint32_t mpType = 0u;
    if (it.kind != 4 && it.ent.valid() && N::ENTITY::DOES_ENTITY_EXIST(it.ent)) {
        E::rage::inspectEntityCapabilities(it.ent, rc);
        if (rc.hasDrawData) {
            c.capMask |= (1u << 0); // Alpha / Visible
            c.capMask |= (1u << 5); // Material Fill
            if (it.kind == 3) c.capMask |= (1u << 4); // Burn level
        }
        if (it.kind == 3 && rc.hasTintShader) {
            c.capMask |= (1u << 1); // Material/Tint palette
            c.maxTint = std::clamp(rc.maxTintCount, 4, 64);
        }
        if (it.kind == 3) {
            float fh = X::getObjectFragmentDamageHealth(it.ent, false, false);
            if (fh >= 0.0f) c.capMask |= (1u << 2); // Breakable Fragment!
        }
        if (rc.hasPhysics || it.kind == 0 || it.kind == 3) {
            c.capMask |= (1u << 3); // Collision / Dynamic / Gravity / Kickable
        }
        if (it.kind == 0) {
            if (rc.hasVehShader) c.capMask |= (1u << 6); // Vehicle Direct RGB Shader (Primary/Sec/Neon)
            scanSceneVehicleMods(Vehicle(it.ent), it.uid, vehModCnt, vehLookCnt);
        }
        if (it.kind == 1) {
            if (void* pPtr = E::rage::resolveEntityPtr(it.ent)) {
                mpType = E::rage::getMetapedType(E::rage::getEntityModelHash64(pPtr));
            }
        }
        if ((it.kind == 1 || it.kind == 2) && rc.hasMetabolism) {
            c.capMask |= (1u << 7); // Ped Metabolism/Skeleton scale
        }
    }

    if (it.kind == 0) {
        std::snprintf(c.summary, sizeof(c.summary), "%d Mods | %d Looks | %s%s",
            vehModCnt, vehLookCnt,
            (c.capMask & (1u << 6)) ? "[RGB/NEON] " : "",
            (c.capMask & (1u << 3)) ? "[LIV/DIRT/DOORS]" : "[BASIC]");
    } else if (it.kind == 1) {
        std::snprintf(c.summary, sizeof(c.summary), "%s%s| Outfits, Bags, Morphs, Walk",
            mpType == 1u ? "[METAPED-F] " : "[METAPED-M] ",
            (c.capMask & (1u << 7)) ? "[METAB] " : "");
    } else if (it.kind == 2) {
        std::snprintf(c.summary, sizeof(c.summary), "[ANIMAL]%s | 261 Breeds, 7 Vocals, Scenarios",
            (c.capMask & (1u << 7)) ? " [METAB]" : "");
    } else {
        std::string tags;
        if (c.capMask & (1u << 1)) tags += "[TINT] ";
        if (c.capMask & (1u << 2)) tags += "[FRAG] ";
        if (c.capMask & (1u << 0)) tags += "[ALPHA] ";
        if (c.capMask & (1u << 4)) tags += "[BURN] ";
        if (c.capMask & (1u << 3)) tags += "[PHYS] ";
        if (tags.empty()) tags = "Static Prop (Transform/Scale)";
        else if (tags.back() == ' ') tags.pop_back();
        std::snprintf(c.summary, sizeof(c.summary), "%s", tags.c_str());
    }

    g_assetCapCache[it.hash32] = c;
    return g_assetCapCache[it.hash32];
}

// Paced async voice scanner — NEVER allocates >1 audio speech slot at a time so audSpeechAudioEntity never floods!
struct VoiceScanJob {
    bool             active = false;
    int              uid = 0;
    uint32_t         hash32 = 0;
    std::string      label;
    int              curIdx = 0;
    int              drainTicks = 0;
    std::vector<int> found;
};
static VoiceScanJob g_voiceScan;

static constexpr const char* kSpeechStyleNames[7] = {
    "Force", "Allow Repeat", "Shouted", "Shout Max", "Close Mic", "Megaphone", "Natural"
};
static constexpr const char* kSpeechStyleParams[7] = {
    "SPEECH_PARAMS_FORCE",
    "SPEECH_PARAMS_ALLOW_REPEAT",
    "SPEECH_PARAMS_FORCE_SHOUTED",
    "SPEECH_PARAMS_FORCE_SHOUTED_CRITICAL",
    "SPEECH_PARAMS_FORCE_FRONTEND",
    "SPEECH_PARAMS_MEGAPHONE",
    "SPEECH_PARAMS_STANDARD"
};

// ---- Blueprint Hierarchy Safety Helpers (Cycle-proof, Bone-aware, Crash-safe!) ----
static bool isFiniteVec3(const Vec3& v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

static bool wouldCreateAttachCycle(int childUid, int candidateParentUid) {
    if (childUid <= 0 || candidateParentUid <= 0 || childUid == candidateParentUid) return true;
    int cur = candidateParentUid;
    for (int depth = 0; depth < 16 && cur > 0; ++depth) {
        if (cur == childUid) return true;
        int next = 0;
        for (const auto& it : g_items) {
            if (it.uid == cur) { next = it.parentUid; break; }
        }
        cur = next;
    }
    return false;
}

static int countBlueprintChildren(int parentUid) {
    if (parentUid <= 0) return 0;
    int n = 0;
    for (const auto& it : g_items) if (it.parentUid == parentUid) ++n;
    return n;
}

static int resolveAttachBoneIdx(const SceneItem& parent, int bonePresetIdx) {
    if (bonePresetIdx <= 0 || (parent.kind != 1 && parent.kind != 2)) return 0;
    if (!parent.ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(parent.ent)) return 0;
    // bonePresetIdx 1..6 maps directly onto verified GTA VI kSpoonerBones[0..5] (Head, RHand, LHand, Pelvis, Spine, Feet)!
    int ki = bonePresetIdx - 1;
    if (ki < 0 || ki >= 6) return 0;
    const auto& bp = data::kSpoonerBones[ki];
    int idx = -1;
    if (bp.primaryHash != 0u)  idx = N::ENTITY::GET_ENTITY_BONE_INDEX_BY_NAME(parent.ent, bp.primaryHash);
    if (idx < 0 && bp.fallbackHash != 0u) idx = N::ENTITY::GET_ENTITY_BONE_INDEX_BY_NAME(parent.ent, bp.fallbackHash);
    return (idx >= 0) ? idx : 0;
}

// Pure-math world -> parent-local coordinate transform (ZERO native calls, 100% crash-proof!)
static Vec3 worldToParentLocal(const Vec3& childWorld, const Vec3& parWorld, const Vec3& parRotDeg) {
    Vec3 d{ childWorld.x - parWorld.x, childWorld.y - parWorld.y, childWorld.z - parWorld.z };
    // Inverse yaw rotation (Z-up RAGE heading)
    float yaw = parRotDeg.z * kDeg2Rad;
    float c = std::cos(yaw), s = std::sin(yaw);
    return Vec3{
         d.x * c + d.y * s,
        -d.x * s + d.y * c,
         d.z
    };
}

// Helper: apply exact position and/or rotation in RADIANS using verified SDK natives!
static void applyEntityTransform(SceneItem& it, bool applyPos, bool applyRot) {
    if (it.kind == 4 || it.spawnPending || !it.ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(it.ent)) return;
    if (it.parentUid > 0) {
        if (wouldCreateAttachCycle(it.uid, it.parentUid)) return;
        for (const auto& par : g_items) {
            if (par.uid == it.parentUid && par.kind != 4 && !par.spawnPending &&
                par.ent.valid() && N::ENTITY::DOES_ENTITY_EXIST(par.ent))
            {
                if (it.ent == par.ent) return;
                Vec3 safeOff{
                    std::isfinite(it.attachOff.x) ? std::clamp(it.attachOff.x, -40.0f, 40.0f) : 0.0f,
                    std::isfinite(it.attachOff.y) ? std::clamp(it.attachOff.y, -40.0f, 40.0f) : 0.0f,
                    std::isfinite(it.attachOff.z) ? std::clamp(it.attachOff.z, -25.0f, 35.0f) : 0.0f
                };
                Vec3 safeRotRad{
                    (std::isfinite(it.attachRot.x) ? it.attachRot.x : 0.0f) * kDeg2Rad,
                    (std::isfinite(it.attachRot.y) ? it.attachRot.y : 0.0f) * kDeg2Rad,
                    (std::isfinite(it.attachRot.z) ? it.attachRot.z : 0.0f) * kDeg2Rad
                };
                // Cleanly detach previous link if already attached before re-attaching
                if (it.entAttached) {
                    N::ENTITY::DETACH_ENTITY(it.ent, false, false);
                    it.entAttached = false;
                }
                int boneIdx = resolveAttachBoneIdx(par, it.attachBoneIdx);
                const bool childIsPed = (it.kind == 1 || it.kind == 2);
                // Exact natives.h order: (ent, parent, boneIdx, offset, rotRad, softPin, collision, isPed, fixedRot, rotOrder)
                N::ENTITY::ATTACH_ENTITY_TO_ENTITY(it.ent, par.ent, boneIdx,
                    safeOff, safeRotRad,
                    false, it.attachCollision, childIsPed, true, 2);
                it.entAttached = true;
                if (!it.fragBroken && (std::fabs(it.scaleXY - 1.0f) > 0.005f || std::fabs(it.scaleZ - 1.0f) > 0.005f)) {
                    E::rage::setEntityScaleNative(it.ent, it.scaleXY, it.scaleZ, childIsPed);
                }
                return;
            }
        }
        return;
    }
    if (applyPos) {
        if (isFiniteVec3(it.stagedPos)) {
            N::ENTITY::SET_ENTITY_COORDS_NO_OFFSET(it.ent, it.stagedPos);
        }
    }
    if (applyRot) {
        if (isFiniteVec3(it.stagedRot)) {
            Vec3 rotRad{
                it.stagedRot.x * kDeg2Rad,
                it.stagedRot.y * kDeg2Rad,
                it.stagedRot.z * kDeg2Rad
            };
            N::ENTITY::SET_ENTITY_ROTATION(it.ent, rotRad, 2, true);
            // For NPCs/Animals with level pitch/roll, also sync ped locomotion heading (in RADIANS!)
            if ((it.kind == 1 || it.kind == 2) && std::fabs(it.stagedRot.x) < 0.5f && std::fabs(it.stagedRot.y) < 0.5f) {
                N::ENTITY::SET_ENTITY_HEADING(it.ent, it.stagedRot.z * kDeg2Rad);
            }
        }
    }
    // Preserve native entity scale after any position/rotation matrix update (NEVER on shattered fragInst!)
    if (!it.fragBroken && (std::fabs(it.scaleXY - 1.0f) > 0.005f || std::fabs(it.scaleZ - 1.0f) > 0.005f)) {
        E::rage::setEntityScaleNative(it.ent, it.scaleXY, it.scaleZ, (it.kind == 1 || it.kind == 2));
    }
}

// Helper: start an emote cleanly on a scene NPC inside ScriptCtxGuard (auto-unfreezing ped so anim plays!)
static bool startActorEmote(SceneItem& it) {
    if (it.kind != 1 || !it.ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(it.ent)) return false;
    constexpr int kEmCnt = (int)(sizeof(data::kEmotePresets) / sizeof(data::kEmotePresets[0]));
    int ei = std::clamp(it.animIdx >= 0 ? it.animIdx : 0, 0, kEmCnt - 1);
    const auto& em = data::kEmotePresets[ei];
    Ped ped(it.ent);
    // Unfreeze ped so GTA VI's locomotion/anim mixer plays full-body dance/emote smoothly!
    it.frozen = false;
    N::ENTITY::FREEZE_ENTITY_POSITION(ped, false);
    E::ScriptCtxGuard ctx;
    if (!ctx.active()) return false;
    if (!N::STREAMING::DOES_ANIM_DICT_EXIST(em.dictHash)) return false;
    if (N::STREAMING::HAS_ANIM_DICT_LOADED(em.dictHash)) {
        N::PED::CLEAR_PED_TASKS(ped, false);
        N::PED::TASK_PLAY_ANIM(ped, em.dictHash, em.clipHash, 0.25f, 0.25f, -1, 1ull, 0.0f, 1.0f);
        it.animPending = false;
        return true;
    }
    N::STREAMING::REQUEST_ANIM_DICT(em.dictHash);
    it.animPending = true;
    it.animWaitTicks = 0;
    return true;
}

static uint32_t g_lastSpeechListHash = 0xFFFFFFFFu;
static size_t   g_lastSpeechListCount = 0;

static void syncActorSpeechLabelsLocked(uint32_t hash32) {
    constexpr int kSpCnt = (int)(sizeof(data::kAmbientSpeechLines) / sizeof(data::kAmbientSpeechLines[0]));
    auto it = g_npcVoiceCache.find(hash32);
    const size_t cnt = (it != g_npcVoiceCache.end() && !it->second.empty()) ? it->second.size() : (size_t)kSpCnt;
    if (hash32 == g_lastSpeechListHash && cnt == g_lastSpeechListCount && !g_actorSpeechLabels.empty()) return;
    g_lastSpeechListHash = hash32;
    g_lastSpeechListCount = cnt;

    std::vector<std::string> labels;
    labels.reserve(cnt);
    if (it != g_npcVoiceCache.end() && !it->second.empty()) {
        for (int idx : it->second) {
            if (idx >= 0 && idx < kSpCnt) labels.emplace_back(data::kAmbientSpeechLines[idx].label);
        }
    } else {
        for (int i = 0; i < kSpCnt; ++i) labels.emplace_back(data::kAmbientSpeechLines[i].label);
    }
    if (labels.empty()) labels.emplace_back("Curse (High)");
    std::lock_guard<std::mutex> lk(g_mutex);
    g_actorSpeechLabels = std::move(labels);
}

// Helper: resolve the real kAmbientSpeechLines index for a selected NPC (using per-model voice scan cache if available)
static int resolveActorSpeechBankIdx(uint32_t hash32, int uiSpeechIdx, int* outValidCount = nullptr) {
    constexpr int kSpCnt = (int)(sizeof(data::kAmbientSpeechLines) / sizeof(data::kAmbientSpeechLines[0]));
    auto it = g_npcVoiceCache.find(hash32);
    if (it != g_npcVoiceCache.end() && !it->second.empty()) {
        if (outValidCount) *outValidCount = (int)it->second.size();
        int idx = ((uiSpeechIdx % (int)it->second.size()) + (int)it->second.size()) % (int)it->second.size();
        return std::clamp(it->second[idx], 0, kSpCnt - 1);
    }
    if (outValidCount) *outValidCount = 0;
    return ((uiSpeechIdx % kSpCnt) + kSpCnt) % kSpCnt;
}

// Keyboard edge tracking for studio quick hotkeys (when menu closed + Studio FreeCam ON)
static bool  g_prevKeyE = false, g_prevKeyF = false, g_prevKeyG = false;

static std::string getScenesDir() {
    char modPath[MAX_PATH]{};
    HMODULE hm = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCSTR>(&getScenesDir), &hm);
    GetModuleFileNameA(hm, modPath, MAX_PATH);
    std::string dir(modPath);
    size_t sl = dir.find_last_of("\\/");
    if (sl != std::string::npos) dir.resize(sl);
    // If inside \scripts, step up one level to ScriptHookVI root
    if (dir.size() > 8) {
        std::string tail = dir.substr(dir.size() - 8);
        for (char& c : tail) c = (char)std::tolower((unsigned char)c);
        if (tail == "\\scripts" || tail == "/scripts") {
            dir.resize(dir.size() - 8);
        }
    }
    dir += "\\ShadesScenes";
    CreateDirectoryA(dir.c_str(), nullptr);
    return dir;
}

static void refreshDiskSceneList() {
    std::string dir = getScenesDir();
    std::vector<std::string> found;
    // Always provide 6 quick slots first so saving is always 1 click
    for (int i = 1; i <= 6; ++i) {
        char path[MAX_PATH]{};
        std::snprintf(path, sizeof(path), "%s\\scene_%d.scene", dir.c_str(), i);
        DWORD attr = GetFileAttributesA(path);
        char lbl[96]{};
        if (attr != INVALID_FILE_ATTRIBUTES) {
            std::snprintf(lbl, sizeof(lbl), "Slot %d [SAVED] (scene_%d.scene)", i, i);
        } else {
            std::snprintf(lbl, sizeof(lbl), "Slot %d [Empty] (scene_%d.scene)", i, i);
        }
        found.push_back(lbl);
    }
    // Also discover any extra user-created *.scene files in ShadesScenes folder
    std::string pat = dir + "\\*.scene";
    WIN32_FIND_DATAA fd{};
    HANDLE hFind = FindFirstFileA(pat.c_str(), &fd);
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            std::string fn = fd.cFileName;
            bool isQuickSlot = false;
            for (int i = 1; i <= 6; ++i) {
                char qn[32]; std::snprintf(qn, sizeof(qn), "scene_%d.scene", i);
                if (_stricmp(fn.c_str(), qn) == 0) { isQuickSlot = true; break; }
            }
            if (!isQuickSlot) found.push_back(fn);
        } while (FindNextFileA(hFind, &fd));
        FindClose(hFind);
    }
    std::lock_guard<std::mutex> lk(g_mutex);
    g_diskSceneLabels = std::move(found);
}

static std::string resolveDiskSlotPath(int slotIdx) {
    std::string dir = getScenesDir();
    if (slotIdx < 6) {
        char path[MAX_PATH]{};
        std::snprintf(path, sizeof(path), "%s\\scene_%d.scene", dir.c_str(), std::clamp(slotIdx, 0, 5) + 1);
        return path;
    }
    std::lock_guard<std::mutex> lk(g_mutex);
    if (slotIdx >= 0 && slotIdx < (int)g_diskSceneLabels.size()) {
        return dir + "\\" + g_diskSceneLabels[slotIdx];
    }
    return dir + "\\scene_1.scene";
}

static void rebuildOutlinerLocked() {
    g_outlinerSnapDirty = true;
    std::vector<std::string> labels;
    labels.reserve(g_items.size() + 1);
    for (size_t i = 0; i < g_items.size(); ++i) {
        const auto& it = g_items[i];
        const char* tag = (it.kind == 0) ? "VEH"
                        : (it.kind == 1) ? "NPC"
                        : (it.kind == 2) ? "ANM"
                        : (it.kind == 3) ? "PRP" : "FX";
        char buf[128]{};
        std::snprintf(buf, sizeof(buf), "#%zu [%s]%s %s%s",
            i + 1, tag, it.isBlueprintRoot ? "[BP]" : (it.parentUid > 0 ? " >" : ""),
            it.label.c_str(),
            it.spawnPending ? " (spawning...)" : (it.frozen ? " [FRZ]" : ""));
        labels.push_back(buf);
    }
    if (labels.empty()) labels.push_back("(Empty Scene — Place an Entity)");
    std::lock_guard<std::mutex> lk(g_mutex);
    g_outlinerLabels = std::move(labels);
}

static SceneItem* findItemByUid(int uid) {
    for (auto& it : g_items) if (it.uid == uid) return &it;
    return nullptr;
}

static SceneItem* getSelectedItem(const ShadesState& s) {
    if (g_items.empty()) return nullptr;
    int idx = std::clamp(s.sceneSelectedIdx, 0, (int)g_items.size() - 1);
    return &g_items[idx];
}

static void syncSelectedToUiState(ShadesState& s) {
    SceneItem* sel = getSelectedItem(s);
    if (!sel) {
        g_lastSelectedUid = -1;
        return;
    }
    if (sel->uid != g_lastSelectedUid) {
        g_lastSelectedUid = sel->uid;
        if (sel->parentUid > 0) {
            // Attached Blueprint child: sliders always reflect local parent/bone offset & rotation!
            s.sceneEditOffX  = std::clamp(sel->attachOff.x, -20.0f, 20.0f);
            s.sceneEditOffY  = std::clamp(sel->attachOff.y, -20.0f, 20.0f);
            s.sceneEditOffZ  = std::clamp(sel->attachOff.z, -10.0f, 25.0f);
            s.sceneEditPitch = sel->attachRot.x;
            s.sceneEditRoll  = sel->attachRot.y;
            s.sceneEditYaw   = sel->attachRot.z;
            s.sceneEditAttachBoneIdx = std::clamp(sel->attachBoneIdx, 0, 6);
            s.sceneEditAttachCol     = sel->attachCollision;
        } else {
            if (sel->kind != 4 && sel->ent.valid() && N::ENTITY::DOES_ENTITY_EXIST(sel->ent)) {
                sel->stagedPos = N::ENTITY::GET_ENTITY_COORDS(sel->ent, true);
            }
            // Keep anchor synced if entity drifted far from anchor (>19m)
            if (vLen(vSub(sel->stagedPos, sel->anchorPos)) > 19.0f) {
                sel->anchorPos = sel->stagedPos;
            }
            s.sceneEditOffX  = std::clamp(sel->stagedPos.x - sel->anchorPos.x, -20.0f, 20.0f);
            s.sceneEditOffY  = std::clamp(sel->stagedPos.y - sel->anchorPos.y, -20.0f, 20.0f);
            s.sceneEditOffZ  = std::clamp(sel->stagedPos.z - sel->anchorPos.z, -10.0f, 25.0f);
            s.sceneEditPitch = sel->stagedRot.x;
            s.sceneEditRoll  = sel->stagedRot.y;
            s.sceneEditYaw   = sel->stagedRot.z;
            s.sceneEditAttachBoneIdx = 0;
            s.sceneEditAttachCol     = false;
        }
        g_lastEditAttachBone = s.sceneEditAttachBoneIdx;
        g_lastEditAttachCol  = s.sceneEditAttachCol;
        s.sceneEditFrozen = sel->frozen;
        s.sceneEditInvincible = sel->invincible;
        s.sceneEditScaleXY = std::clamp(sel->scaleXY, 0.20f, 5.00f);
        s.sceneEditScaleZ  = std::clamp(sel->scaleZ,  0.20f, 5.00f);
        s.sceneEditScale   = (s.sceneEditScaleXY + s.sceneEditScaleZ) * 0.5f;
        s.sceneEditVisible     = sel->visible;
        s.sceneEditCollision   = sel->collision;
        s.sceneEditDynamic     = sel->dynamicPhys;
        s.sceneEditGravity     = sel->gravity;
        s.sceneEditKickable    = sel->kickable;
        s.sceneEditAlpha       = static_cast<float>(std::clamp(sel->alpha, 0, 255));
        s.sceneEditTintIdx     = static_cast<float>(std::clamp(sel->tintIdx, 0, 63));
        s.sceneEditBurnLevel   = std::clamp(sel->burnLevel, 0.0f, 1.0f);
        s.sceneEditMatFill     = std::clamp(sel->matFill, 0.0f, 1.0f);
        s.sceneEditLodDist     = static_cast<float>(std::clamp(sel->lodDist, 50, 2000));
        s.sceneEditBreakScale  = std::clamp(sel->breakScale, 0.20f, 5.00f);
        s.sceneEditVehDirt     = std::clamp(sel->vehDirt, 0.0f, 1.0f);
        s.sceneEditVehLivery   = static_cast<float>(std::clamp(sel->vehLivery, 0, 24));
        s.sceneEditVehNeonOn   = sel->vehNeonOn;
        s.sceneEditVehPaintIdx = std::clamp(sel->vehPaintIdx, 0, 15);
        s.sceneEditVehSecIdx   = std::clamp(sel->vehSecIdx, 0, 15);
        s.sceneEditVehNeonIdx  = std::clamp(sel->vehNeonIdx, 0, 15);
        if (sel->kind == 0 && g_assetCapCache.count(sel->hash32) && g_sceneVehScannedUid != sel->uid &&
            sel->ent.valid() && N::ENTITY::DOES_ENTITY_EXIST(sel->ent)) {
            int mc = 0, lc = 0;
            scanSceneVehicleMods(Vehicle(sel->ent), sel->uid, mc, lc);
        }
        if (sel->kind == 4) {
            s.sceneEditFxPresetIdx = sel->fxPresetIdx;
            s.sceneEditFxScale     = sel->fxScale;
            s.sceneEditFxPulse     = sel->fxPulseSec;
        }
        if (sel->kitIdx >= 0) s.sceneActorKitIdx = sel->kitIdx;
        if (sel->animIdx >= 0) s.sceneActorAnimIdx = sel->animIdx;
        s.sceneActorFactionIdx = sel->factionIdx;
        s.sceneActorRoleIdx = sel->roleIdx;
        s.sceneActorSpeechIdx = sel->speechIdx;
        g_lastEditOffX = s.sceneEditOffX;
        g_lastEditOffY = s.sceneEditOffY;
        g_lastEditOffZ = s.sceneEditOffZ;
        g_lastEditPitch = s.sceneEditPitch;
        g_lastEditRoll  = s.sceneEditRoll;
        g_lastEditYaw   = s.sceneEditYaw;
        g_lastEditFrozen = s.sceneEditFrozen;
        g_lastEditInvinc = s.sceneEditInvincible;
        g_lastEditScale   = s.sceneEditScale;
        g_lastEditScaleXY = s.sceneEditScaleXY;
        g_lastEditScaleZ  = s.sceneEditScaleZ;
        g_lastEditVisible   = s.sceneEditVisible;
        g_lastEditCollision = s.sceneEditCollision;
        g_lastEditDynamic   = s.sceneEditDynamic;
        g_lastEditGravity   = s.sceneEditGravity;
        g_lastEditKickable  = s.sceneEditKickable;
        g_lastEditAlpha     = s.sceneEditAlpha;
        g_lastEditTintIdx   = s.sceneEditTintIdx;
        g_lastEditBurn      = s.sceneEditBurnLevel;
        g_lastEditMatFill   = s.sceneEditMatFill;
        g_lastEditLod       = s.sceneEditLodDist;
        g_lastEditBreakScale = s.sceneEditBreakScale;
        g_lastEditVehDirt    = s.sceneEditVehDirt;
        g_lastEditVehLivery  = s.sceneEditVehLivery;
        g_lastEditFxPreset = s.sceneEditFxPresetIdx;
        g_lastEditFxScale  = s.sceneEditFxScale;
        g_lastEditFxPulse  = s.sceneEditFxPulse;
    }
}

static void deleteEntitySafe(Entity e) {
    if (!e.valid() || !N::ENTITY::DOES_ENTITY_EXIST(e)) return;
    N::ENTITY::DETACH_ENTITY(e, true, true);
    N::ENTITY::SET_ENTITY_VISIBLE(e, false);
    N::ENTITY::SET_ENTITY_COMPLETELY_DISABLE_COLLISION(e, false, false);
    N::ENTITY::FREEZE_ENTITY_POSITION(e, true);
    // CRITICAL: Actually destroy the entity & unregister its CGameScriptHandler mission resource so cloning/deleting
    // 80+ items NEVER exhausts GTA VI's script mission entity resource pool or stacks orphaned props at (0,0,-500)!
    Entity copy = e;
    X::deleteEntity(copy);
    if (copy.valid() && N::ENTITY::DOES_ENTITY_EXIST(copy)) {
        X::setEntityAsNoLongerNeeded(copy);
        if (copy.valid() && N::ENTITY::DOES_ENTITY_EXIST(copy)) {
            N::ENTITY::SET_ENTITY_COORDS(copy, Vec3{ 0.0f, 0.0f, -500.0f });
        }
    }
}

static Hash factionGroupHash(int factionIdx, Ped playerPed) {
    switch (factionIdx) {
        case 1: return N::PED::GET_PED_RELATIONSHIP_GROUP_HASH(playerPed); // Player Ally
        case 2: return data::kFactions[7].hash;  // Faction A (Kingfishers)
        case 3: return data::kFactions[9].hash;  // Faction B (La Polilla Negra)
        case 4: return data::kFactions[13].hash; // Police / Law
        case 5: return data::kFactions[5].hash;  // Hostile (Gravelli Group)
        default: return data::kFactions[2].hash; // Civilian Neutral
    }
}

static void configureFactionRelationships(Ped playerPed) {
    Hash pGrp = N::PED::GET_PED_RELATIONSHIP_GROUP_HASH(playerPed);
    Hash gA   = data::kFactions[7].hash;
    Hash gB   = data::kFactions[9].hash;
    Hash gCop = data::kFactions[13].hash;
    Hash gHos = data::kFactions[5].hash;
    // Faction A vs Faction B hate each other!
    N::PED::SET_RELATIONSHIP_BETWEEN_GROUPS(5, gA, gB);
    N::PED::SET_RELATIONSHIP_BETWEEN_GROUPS(5, gB, gA);
    // Police vs Faction A & B (for 3-way turf war / bank heist!)
    N::PED::SET_RELATIONSHIP_BETWEEN_GROUPS(5, gCop, gB);
    N::PED::SET_RELATIONSHIP_BETWEEN_GROUPS(5, gB, gCop);
    // Hostile hates player
    N::PED::SET_RELATIONSHIP_BETWEEN_GROUPS(5, gHos, pGrp);
    N::PED::SET_RELATIONSHIP_BETWEEN_GROUPS(5, pGrp, gHos);
}

static void applyActorSetup(SceneItem& it, Ped playerPed, bool executeLiveRole) {
    if ((it.kind != 1 && it.kind != 2) || !it.ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(it.ent)) return;
    Ped ped(it.ent);
    N::ENTITY::SET_ENTITY_INVINCIBLE(ped, it.invincible);
    N::ENTITY::FREEZE_ENTITY_POSITION(ped, it.frozen);

    if (it.kind == 1) {
        E::ScriptCtxGuard ctx;
        // Assign faction
        Hash grp = factionGroupHash(it.factionIdx, playerPed);
        N::PED::SET_PED_RELATIONSHIP_GROUP_HASH(ped, grp);
        if (it.factionIdx == 1) {
            Guid pg = N::PED::GET_PED_GROUP_INDEX(playerPed);
            if (pg.valid()) N::PED::SET_PED_AS_GROUP_MEMBER(ped, pg);
        }
        // Equip loadout kit if assigned (requires active script thread context!)
        if (it.kitIdx >= 0 && ctx.active()) {
            constexpr int kKitCnt = (int)(sizeof(data::kLoadoutKits) / sizeof(data::kLoadoutKits[0]));
            const auto& kit = data::kLoadoutKits[std::clamp(it.kitIdx, 0, kKitCnt - 1)];
            N::WEAPON::GIVE_WEAPON_COLLECTION_TO_PED(ped, kit.hash);
            N::WEAPON::SET_PED_INFINITE_AMMO_ALL(ped, true);
        }
        if (ctx.active()) {
            N::PED::SET_PED_COMBAT_ABILITY(ped, 2);
            N::PED::SET_PED_ACCURACY(ped, 75);
        }
    }

    if (it.roleIdx == 7 && it.kind == 1) {
        // Dance / Emote always unfreezes & starts immediately via ScriptCtxGuard!
        startActorEmote(it);
        return;
    }

    if (!executeLiveRole || it.frozen) {
        return;
    }

    // Live ACTION! Role execution
    N::PED::CLEAR_PED_TASKS(ped);
    Vec3 myPos = N::ENTITY::GET_ENTITY_COORDS(ped, true);

    if (it.kind == 2) {
        // Animal roles
        if (it.roleIdx == 2) {
            N::PED::TASK_COMBAT_PED(ped, playerPed, 0, 16);
        } else if (it.roleIdx == 4) {
            N::PED::TASK_FLEE_PED(ped, playerPed);
        } else if (it.roleIdx == 5) {
            N::PED::TASK_GO_TO_ENTITY(ped, playerPed, -1, 3.0f, 2.5f);
        } else {
            N::PED::TASK_WANDER_STANDARD(ped, 10.0f, 10);
        }
        return;
    }

    switch (it.roleIdx) {
        case 0: // Stand Guard
            N::PED::TASK_STAND_STILL(ped, -1);
            break;
        case 1: // Patrol / Wander
            N::PED::TASK_WANDER_STANDARD(ped, 10.0f, 10);
            break;
        case 2: // Attack Player
            N::PED::TASK_COMBAT_PED(ped, playerPed, 0, 16);
            break;
        case 3: // Faction A vs B Shootout
            N::PED::TASK_COMBAT_HATED_TARGETS(ped, myPos, 90.0f);
            break;
        case 4: // Flee in Panic
            N::PED::TASK_FLEE_PED(ped, playerPed);
            break;
        case 5: // Follow Player
            N::PED::TASK_GO_TO_ENTITY(ped, playerPed, -1, 2.5f, 2.5f);
            break;
        case 6: { // Drive Assigned Vehicle (or nearest scene vehicle)
            Vehicle targetVeh{};
            if (it.driveVehUid > 0) {
                if (SceneItem* vi = findItemByUid(it.driveVehUid)) {
                    if (vi->ent.valid() && N::ENTITY::DOES_ENTITY_EXIST(vi->ent)) targetVeh = Vehicle(vi->ent);
                }
            }
            if (!targetVeh.valid()) {
                float bestD2 = 40.0f * 40.0f;
                for (const auto& other : g_items) {
                    if (other.kind != 0 || !other.ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(other.ent)) continue;
                    float d2 = vLenSq(vSub(N::ENTITY::GET_ENTITY_COORDS(other.ent, false), myPos));
                    if (d2 < bestD2) { bestD2 = d2; targetVeh = Vehicle(other.ent); }
                }
            }
            if (targetVeh.valid()) {
                N::ENTITY::FREEZE_ENTITY_POSITION(targetVeh, false);
                N::PED::SET_PED_INTO_VEHICLE(ped, targetVeh, -1);
                N::PED::TASK_VEHICLE_DRIVE_WANDER(ped, targetVeh, 24.0f, 786603);
            } else {
                N::PED::TASK_WANDER_STANDARD(ped, 10.0f, 10);
            }
            break;
        }
        case 7: { // Dance / Perform Emote
            startActorEmote(it);
            break;
        }
        default: break;
    }
}

// Callback fired by spawner_fx when a queued Scene entity finishes streaming and spawns!
static void onSceneSpawnComplete(int uid, Entity ent, bool ok, uint32_t hash32, const std::string& label) {
    SceneItem* it = findItemByUid(uid);
    if (!it) {
        if (ok && ent.valid()) deleteEntitySafe(ent);
        return;
    }
    it->spawnPending = false;
    if (!ok || !ent.valid()) {
        // Remove failed spawn placeholder
        for (size_t i = 0; i < g_items.size(); ++i) {
            if (g_items[i].uid == uid) { g_items.erase(g_items.begin() + i); break; }
        }
        rebuildOutlinerLocked();
        return;
    }
    it->ent = ent;
    it->hash32 = hash32;
    if (it->label.empty()) it->label = label;

    // Place entity cleanly on ground & set rotation in RADIANS (verified N::ENTITY::SET_ENTITY_ROTATION!)
    // Note: spawner_fx already placed vehicles via SET_VEHICLE_ON_GROUND_PROPERLY; avoid redundant physics rebuilds!
    if (it->kind == 0) {
        applyEntityTransform(*it, false, true);
    } else if (it->kind == 3) {
        N::ENTITY::SET_ENTITY_COORDS_NO_OFFSET(ent, Vec3{ it->stagedPos.x, it->stagedPos.y, it->stagedPos.z + 0.12f });
        applyEntityTransform(*it, false, true);
    } else {
        // Ped / Animal: SET_ENTITY_COORDS places FEET on groundZ cleanly!
        N::ENTITY::SET_ENTITY_COORDS(ent, Vec3{ it->stagedPos.x, it->stagedPos.y, it->stagedPos.z + 0.12f });
        applyEntityTransform(*it, false, true);
    }
    it->anchorPos = it->stagedPos;
    N::ENTITY::SET_ENTITY_INVINCIBLE(ent, it->invincible);
    // Defer freezing & Actor AI/weapon setup by 4 ticks so GTA VI finishes initializing CPedIntelligence, MetaPed & ground physics!
    if (it->kind == 1 || it->kind == 2) {
        N::ENTITY::FREEZE_ENTITY_POSITION(ent, false);
        it->settleTicks = 4;
        it->actorSetupPending = true;
    } else if (it->frozen && it->kind != 3) {
        N::ENTITY::FREEZE_ENTITY_POSITION(ent, false);
        it->settleTicks = 4;
        it->actorSetupPending = false;
    } else {
        N::ENTITY::FREEZE_ENTITY_POSITION(ent, it->frozen);
        it->settleTicks = 0;
        it->actorSetupPending = false;
    }
    rebuildOutlinerLocked();
}

static int queueSceneItem(int kind, uint32_t hash32, const std::string& label,
                          Vec3 pos, Vec3 rotDeg, bool frozen, bool invinc,
                          int kitIdx = -1, int animIdx = -1, int factionIdx = 0, int roleIdx = 0, int speechIdx = 0,
                          int driveVehUid = 0)
{
    SceneItem it{};
    it.uid = g_nextUid++;
    it.kind = kind;
    it.hash32 = hash32;
    it.label = label;
    it.anchorPos = pos;
    it.stagedPos = pos;
    it.stagedRot = rotDeg;
    it.frozen = frozen;
    it.invincible = invinc;
    it.kitIdx = kitIdx;
    it.animIdx = animIdx;
    it.factionIdx = factionIdx;
    it.roleIdx = roleIdx;
    it.speechIdx = speechIdx;
    it.driveVehUid = driveVehUid;
    it.spawnPending = (kind != 4);

    if (kind == 4) {
        // Anchored PTFX Pyro Emitter (no entity spawn needed!)
        it.fxPresetIdx = (int)hash32;
        it.fxScale = 1.6f;
        it.fxPulseSec = 0.55f;
        it.fxAccum = 0.55f;
        g_items.push_back(std::move(it));
        rebuildOutlinerLocked();
        return g_items.back().uid;
    }

    int uid = it.uid;
    g_items.push_back(std::move(it));
    if (!spawner::enqueueSceneSpawn(kind, hash32, pos, rotDeg.z, uid, &onSceneSpawnComplete)) {
        g_items.pop_back();
        return 0;
    }
    rebuildOutlinerLocked();
    return uid;
}

// Safe ground resolver: NEVER traps spawns 15-35m in mid-air when flying in Studio FreeCam,
// while still guarding against ocean/void drops (gz <= 0.15m)!
static Vec3 snapToGroundSafe(Vec3 pos, float refZ, bool isFreeCam = false) {
    float gz = pos.z;
    float probeZ = std::max(pos.z, refZ) + 4.0f;
    bool got = (N::WORLD::GET_GROUND_Z_FOR_3D_COORD(Vec3{ pos.x, pos.y, probeZ, 0.0f }, 0, &gz) != 0);
    if (!got) {
        got = (N::WORLD::GET_GROUND_Z_FOR_3D_COORD(Vec3{ pos.x, pos.y, probeZ + 60.0f, 0.0f }, 0, &gz) != 0);
    }
    if (got) {
        bool oceanDrop = (refZ > 2.0f && gz <= 0.15f);
        bool tooFarOnFoot = (!isFreeCam) && ((gz < refZ - 4.5f) || (gz > refZ + 8.0f));
        bool absurdDrop = (gz < -50.0f);
        pos.z = (oceanDrop || tooFarOnFoot || absurdDrop) ? pos.z : (gz + 0.06f);
    } else if (!isFreeCam) {
        pos.z = refZ;
    }
    return pos;
}

static Vec3 snapToGround(Vec3 pos) {
    return snapToGroundSafe(pos, pos.z, true);
}

// Upgraded "Lower to Ground" (works on Props, Vehicles, NPCs & Animals — supports interiors, tables, rooftops & terrain!)
static bool lowerEntityToGround(SceneItem& sel, ShadesState& s, std::string& outMsg) {
    if (sel.kind == 4) { outMsg = "FX Emitters don't snap to ground"; return false; }
    if (sel.spawnPending || !sel.ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(sel.ent)) {
        outMsg = "Entity is still spawning or invalid";
        return false;
    }
    if (sel.parentUid > 0) {
        outMsg = "Detach from Blueprint first to snap to ground";
        return false;
    }

    Vec3 cur = N::ENTITY::GET_ENTITY_COORDS(sel.ent, true);
    if (!isFiniteVec3(cur)) cur = sel.stagedPos;

    // Probe straight down starting JUST above entity first (finds interior floors, balconies & rooftops
    // instead of snapping UP onto a ceiling/roof above!), then falls back to wider sweeps.
    float gz = cur.z;
    bool gotGz = false;
    static constexpr float kProbeOffsets[4] = { 0.35f, 2.5f, 15.0f, 60.0f };
    for (float off : kProbeOffsets) {
        float cand = 0.0f;
        if (N::WORLD::GET_GROUND_Z_FOR_3D_COORD(Vec3{ cur.x, cur.y, cur.z + off, 0.0f }, 0, &cand) != 0) {
            if (std::isfinite(cand) && cand > -50.0f && !(cur.z > 2.0f && cand <= 0.15f)) {
                gz = cand;
                gotGz = true;
                break;
            }
        }
    }

    if (sel.kind == 3) {
        // Prop: 100% verified GET_GROUND_Z_FOR_3D_COORD + ShadesData BBox bottom offset (never calls crashing PLACE_OBJECT_ON_GROUND_PROPERLY!)
        if (!gotGz) {
            outMsg = "No ground surface found beneath " + sel.label;
            return false;
        }
        float zOff = 0.0f;
        if (const auto* info = shades::sdata::findObjectByHash(sel.hash32)) {
            if (std::isfinite(info->minZ)) {
                zOff = -info->minZ * std::clamp(sel.scaleZ, 0.20f, 5.0f);
            }
        }
        sel.stagedPos = Vec3{ cur.x, cur.y, gz + zOff };
        applyEntityTransform(sel, true, true);
        if (sel.frozen) N::ENTITY::FREEZE_ENTITY_POSITION(sel.ent, true);
    } else if (sel.kind == 0) {
        if (gotGz) N::ENTITY::SET_ENTITY_COORDS_NO_OFFSET(sel.ent, Vec3{ cur.x, cur.y, gz + 0.25f });
        if (sel.frozen) N::ENTITY::FREEZE_ENTITY_POSITION(sel.ent, false);
        N::VEHICLE::SET_VEHICLE_ON_GROUND_PROPERLY(Vehicle(sel.ent));
        Vec3 vAfter = N::ENTITY::GET_ENTITY_COORDS(sel.ent, true);
        sel.stagedPos = isFiniteVec3(vAfter) ? vAfter : Vec3{ cur.x, cur.y, gz + 0.25f };
        applyEntityTransform(sel, false, true);
        if (sel.frozen) N::ENTITY::FREEZE_ENTITY_POSITION(sel.ent, true);
    } else {
        // NPC / Animal: SET_ENTITY_COORDS places feet flush on groundZ
        if (!gotGz) { outMsg = "No ground surface found beneath " + sel.label; return false; }
        sel.stagedPos = Vec3{ cur.x, cur.y, gz + 0.04f };
        N::ENTITY::SET_ENTITY_COORDS(sel.ent, sel.stagedPos);
        applyEntityTransform(sel, false, true);
    }

    sel.anchorPos = sel.stagedPos;
    s.sceneEditOffX = s.sceneEditOffY = s.sceneEditOffZ = 0.0f;
    g_lastEditOffX = g_lastEditOffY = g_lastEditOffZ = 0.0f;
    g_outlinerSnapDirty = true;
    outMsg = "Lowered " + sel.label + " flush to ground";
    return true;
}

// ---- Blueprint Mode Attach / Detach Helpers ----
static bool detachItemClean(SceneItem& item, ShadesState* sOpt = nullptr) {
    if (item.parentUid == 0 && !item.attachPending && !item.entAttached) return false;
    if (item.kind != 4 && item.ent.valid() && N::ENTITY::DOES_ENTITY_EXIST(item.ent)) {
        if (item.entAttached || item.parentUid > 0) {
            N::ENTITY::DETACH_ENTITY(item.ent, true, true);
        }
        Vec3 liveP = N::ENTITY::GET_ENTITY_COORDS(item.ent, true);
        if (isFiniteVec3(liveP)) {
            item.stagedPos = liveP;
            item.anchorPos = liveP;
        }
        N::ENTITY::FREEZE_ENTITY_POSITION(item.ent, item.frozen);
    }
    item.parentUid = 0;
    item.attachPending = false;
    item.entAttached = false;
    item.attachBoneIdx = 0;
    item.attachOff = Vec3{ 0, 0, 0 };
    item.attachRot = Vec3{ 0, 0, 0 };
    if (sOpt) {
        sOpt->sceneEditOffX = sOpt->sceneEditOffY = sOpt->sceneEditOffZ = 0.0f;
        sOpt->sceneEditPitch = item.stagedRot.x;
        sOpt->sceneEditRoll  = item.stagedRot.y;
        sOpt->sceneEditYaw   = item.stagedRot.z;
        sOpt->sceneEditAttachBoneIdx = 0;
        sOpt->sceneEditAttachCol = false;
        g_lastEditOffX = g_lastEditOffY = g_lastEditOffZ = 0.0f;
        g_lastEditPitch = item.stagedRot.x; g_lastEditRoll = item.stagedRot.y; g_lastEditYaw = item.stagedRot.z;
        g_lastEditAttachBone = 0; g_lastEditAttachCol = false;
    }
    g_outlinerSnapDirty = true;
    return true;
}

static void detachAllChildrenOf(int parentUid) {
    if (parentUid <= 0) return;
    for (auto& ch : g_items) {
        if (ch.parentUid == parentUid) {
            detachItemClean(ch, nullptr);
        }
    }
}

static bool attachItemToParent(int childUid, int parentUid, ShadesState& s, std::string& outMsg, bool snapToOrigin = false) {
    SceneItem* child = findItemByUid(childUid);
    SceneItem* par   = findItemByUid(parentUid);
    if (!child || !par) { outMsg = "Parent or child entity not found"; return false; }
    if (child->uid == par->uid) { outMsg = "Cannot attach an entity to itself"; return false; }
    if (child->kind == 4 || par->kind == 4) { outMsg = "FX Emitters cannot be Blueprint attached"; return false; }
    if (child->spawnPending || par->spawnPending || !child->ent.valid() || !par->ent.valid() ||
        !N::ENTITY::DOES_ENTITY_EXIST(child->ent) || !N::ENTITY::DOES_ENTITY_EXIST(par->ent))
    {
        outMsg = "Both Blueprint parent & child must be live spawned entities";
        return false;
    }
    if (wouldCreateAttachCycle(child->uid, par->uid)) {
        outMsg = "Blocked circular Blueprint attachment!";
        return false;
    }

    // Preserve exact world placement using pure-math inverse parent rotation (ZERO risky native calls!)
    Vec3 localOff{ 0.0f, 0.0f, 0.0f };
    Vec3 localRot{ 0.0f, 0.0f, 0.0f };
    if (!snapToOrigin) {
        Vec3 cPos  = N::ENTITY::GET_ENTITY_COORDS(child->ent, true);
        Vec3 pPosE = N::ENTITY::GET_ENTITY_COORDS(par->ent, true);
        Vec3 lo    = worldToParentLocal(cPos, pPosE, par->stagedRot);
        if (isFiniteVec3(lo)) {
            localOff = Vec3{
                std::clamp(lo.x, -20.0f, 20.0f),
                std::clamp(lo.y, -20.0f, 20.0f),
                std::clamp(lo.z, -10.0f, 25.0f)
            };
        }
        localRot = Vec3{
            child->stagedRot.x - par->stagedRot.x,
            child->stagedRot.y - par->stagedRot.y,
            std::fmod(child->stagedRot.z - par->stagedRot.z + 720.0f, 360.0f)
        };
    }

    par->isBlueprintRoot = true;
    g_activeBpRootUid = par->uid;
    child->parentUid = par->uid;
    child->attachBoneIdx = 0; // Root/Entity space so preserved world offset matches 1:1!
    child->attachCollision = false;
    child->attachPending = false;
    child->attachOff = localOff;
    child->attachRot = localRot;

    applyEntityTransform(*child, true, true);

    // Sync sliders if child is currently selected
    if (SceneItem* sel = getSelectedItem(s)) {
        if (sel->uid == child->uid) {
            g_lastSelectedUid = -1;
            syncSelectedToUiState(s);
        }
    }
    rebuildOutlinerLocked();
    outMsg = "Blueprint: Attached " + child->label + " -> " + par->label;
    return true;
}

static void clearEntireScene() {
    spawner::clearSceneSpawnQueue();
    for (auto& it : g_items) {
        if (it.kind != 4 && it.ent.valid()) {
            deleteEntitySafe(it.ent);
        }
    }
    g_items.clear();
    g_activeBpRootUid = 0;
    g_outlinerSnapDirty = true;
    g_cachedOutlinerRows.clear();
    g_undoStack.clear();
    g_redoStack.clear();
    g_seqKeyframes.clear();
    g_seqPlaying = false;
    g_seqPlayTime = 0.0f;
    g_voiceScan.active = false;
    g_scenScan.active = false;
    g_actionLive = false;
    g_lastSelectedUid = -1;
    g_sceneName = "Untitled Scene";
    rebuildOutlinerLocked();
}

static void pushUndoSnapshot(const SceneItem& it) {
    TransformUndoEntry e{ it.uid, it.stagedPos, it.stagedRot, it.anchorPos, it.attachOff, it.attachRot, it.scaleXY, it.scaleZ };
    if (!g_undoStack.empty()) {
        const auto& top = g_undoStack.back();
        if (top.uid == e.uid &&
            vLenSq(vSub(top.pos, e.pos)) < 0.00001f &&
            vLenSq(vSub(top.rot, e.rot)) < 0.001f &&
            vLenSq(vSub(top.attachOff, e.attachOff)) < 0.00001f &&
            vLenSq(vSub(top.attachRot, e.attachRot)) < 0.001f &&
            std::fabs(top.scaleXY - e.scaleXY) < 0.005f &&
            std::fabs(top.scaleZ - e.scaleZ) < 0.005f) {
            return;
        }
    }
    g_undoStack.push_back(e);
    if (g_undoStack.size() > 50) g_undoStack.erase(g_undoStack.begin());
    g_redoStack.clear();
}

static float catmullRom1D(float p0, float p1, float p2, float p3, float t) {
    float t2 = t * t;
    float t3 = t2 * t;
    return 0.5f * ((2.0f * p1) +
                   (-p0 + p2) * t +
                   (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t2 +
                   (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * t3);
}

static float lerpAngleRad(float a, float b, float t) {
    float diff = std::fmod(b - a + kPi * 3.0f, kPi * 2.0f) - kPi;
    return a + diff * t;
}

static bool evalSeqSpline(float playT, float segDur, Vec3& outPos, float& outYaw, float& outPitch) {
    int n = static_cast<int>(g_seqKeyframes.size());
    if (n < 2 || segDur <= 0.05f) return false;
    float total = segDur * static_cast<float>(n - 1);
    float ct = std::clamp(playT, 0.0f, total);
    int seg = std::clamp(static_cast<int>(ct / segDur), 0, n - 2);
    float u = std::clamp((ct - seg * segDur) / segDur, 0.0f, 1.0f);
    const auto& k0 = g_seqKeyframes[std::max(0, seg - 1)];
    const auto& k1 = g_seqKeyframes[seg];
    const auto& k2 = g_seqKeyframes[seg + 1];
    const auto& k3 = g_seqKeyframes[std::min(n - 1, seg + 2)];
    outPos.x = catmullRom1D(k0.pos.x, k1.pos.x, k2.pos.x, k3.pos.x, u);
    outPos.y = catmullRom1D(k0.pos.y, k1.pos.y, k2.pos.y, k3.pos.y, u);
    outPos.z = catmullRom1D(k0.pos.z, k1.pos.z, k2.pos.z, k3.pos.z, u);
    outYaw   = lerpAngleRad(k1.yawRad, k2.yawRad, u);
    outPitch = k1.pitchRad + (k2.pitchRad - k1.pitchRad) * u;
    return true;
}

static std::string jsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        if (c == '"' || c == '\\') { out.push_back('\\'); out.push_back(c); }
        else if (c == '\n' || c == '\r' || c == '\t') out.push_back(' ');
        else out.push_back(c);
    }
    return out;
}

static bool saveJsonProject(const ShadesState& s, const std::string& path) {
    std::ofstream f(path);
    if (!f) return false;
    char wh[16], th[16];
    std::snprintf(wh, sizeof(wh), "%08X", meta_tuning::currentWeatherHash());
    std::snprintf(th, sizeof(th), "%08X", meta_tuning::currentTimecycleHash());
    f << "{\n"
      << "  \"format\": \"shades_studio_v2\",\n"
      << "  \"name\": \"" << jsonEscape(g_sceneName) << "\",\n"
      << "  \"atmosphere\": { \"weather\": \"" << wh << "\", \"timecycle\": \"" << th
      << "\", \"tcStrength\": " << meta_tuning::currentTimecycleStrength()
      << ", \"waterOffset\": " << s.v2WaterOffset << " },\n"
      << "  \"keyframes\": [\n";
    for (size_t i = 0; i < g_seqKeyframes.size(); ++i) {
        const auto& k = g_seqKeyframes[i];
        f << "    {\"x\":" << k.pos.x << ",\"y\":" << k.pos.y << ",\"z\":" << k.pos.z
          << ",\"yaw\":" << k.yawRad << ",\"pitch\":" << k.pitchRad << "}"
          << (i + 1 < g_seqKeyframes.size() ? ",\n" : "\n");
    }
    f << "  ],\n  \"entities\": [\n";
    for (size_t i = 0; i < g_items.size(); ++i) {
        const auto& it = g_items[i];
        Vec3 pos = it.stagedPos;
        if (it.kind != 4 && it.ent.valid() && N::ENTITY::DOES_ENTITY_EXIST(it.ent)) {
            pos = N::ENTITY::GET_ENTITY_COORDS(it.ent, true);
        }
        char hbuf[16]; std::snprintf(hbuf, sizeof(hbuf), "%08X", it.hash32);
        f << "    {\"uid\":" << it.uid << ",\"parent\":" << it.parentUid << ",\"bpRoot\":" << (it.isBlueprintRoot ? 1 : 0)
          << ",\"abone\":" << it.attachBoneIdx << ",\"acol\":" << (it.attachCollision ? 1 : 0)
          << ",\"kind\":" << it.kind
          << ",\"hash\":\"" << hbuf << "\",\"label\":\"" << jsonEscape(it.label) << "\""
          << ",\"x\":" << pos.x << ",\"y\":" << pos.y << ",\"z\":" << pos.z
          << ",\"rx\":" << it.stagedRot.x << ",\"ry\":" << it.stagedRot.y << ",\"rz\":" << it.stagedRot.z
          << ",\"ax\":" << it.attachOff.x << ",\"ay\":" << it.attachOff.y << ",\"az\":" << it.attachOff.z
          << ",\"arx\":" << it.attachRot.x << ",\"ary\":" << it.attachRot.y << ",\"arz\":" << it.attachRot.z
          << ",\"frz\":" << (it.frozen ? 1 : 0) << ",\"inv\":" << (it.invincible ? 1 : 0)
          << ",\"kit\":" << it.kitIdx << ",\"anim\":" << it.animIdx
          << ",\"fac\":" << it.factionIdx << ",\"role\":" << it.roleIdx
          << ",\"sxy\":" << it.scaleXY << ",\"sz\":" << it.scaleZ
          << ",\"fxScale\":" << it.fxScale << ",\"fxPulse\":" << it.fxPulseSec << "}"
          << (i + 1 < g_items.size() ? ",\n" : "\n");
    }
    f << "  ]\n}\n";
    return true;
}

static bool extractJsonFieldStr(const std::string& line, const char* key, std::string& out) {
    std::string pat = std::string("\"") + key + "\"";
    size_t p = line.find(pat);
    if (p == std::string::npos) return false;
    p = line.find(':', p + pat.size());
    if (p == std::string::npos) return false;
    ++p;
    while (p < line.size() && (line[p] == ' ' || line[p] == '\t')) ++p;
    if (p >= line.size() || line[p] != '"') return false;
    ++p;
    out.clear();
    while (p < line.size()) {
        char c = line[p++];
        if (c == '\\' && p < line.size()) {
            char esc = line[p++];
            if (esc == '"' || esc == '\\' || esc == '/') out.push_back(esc);
            else if (esc == 'n') out.push_back('\n');
            else if (esc == 'r') out.push_back('\r');
            else if (esc == 't') out.push_back('\t');
            else out.push_back(esc);
        } else if (c == '"') {
            return true;
        } else {
            out.push_back(c);
        }
    }
    return false;
}

static float extractJsonFieldF(const std::string& line, const char* key, float defVal = 0.0f) {
    std::string pat = std::string("\"") + key + "\":";
    size_t p = line.find(pat);
    if (p == std::string::npos) return defVal;
    p += pat.size();
    while (p < line.size() && (line[p] == ' ' || line[p] == '\t')) ++p;
    char* end = nullptr;
    float v = std::strtof(line.c_str() + p, &end);
    return (end == line.c_str() + p || !std::isfinite(v)) ? defVal : v;
}

static bool loadJsonProject(const std::string& path, ShadesState& s, Ped playerPed) {
    std::ifstream f(path);
    if (!f) return false;
    clearEntireScene();
    configureFactionRelationships(playerPed);
    std::string line;
    enum Sec { Root, Keyframes, Entities };
    Sec sec = Root;
    std::unordered_map<int, int> oldToNewUid;
    std::vector<std::pair<int, int>> pendingParents;

    while (std::getline(f, line)) {
        if (line.find("\"keyframes\"") != std::string::npos) { sec = Keyframes; continue; }
        if (line.find("\"entities\"")  != std::string::npos) { sec = Entities;  continue; }
        if (line.find("\"atmosphere\"") != std::string::npos) {
            std::string wh, th;
            extractJsonFieldStr(line, "weather", wh);
            extractJsonFieldStr(line, "timecycle", th);
            float tcs = extractJsonFieldF(line, "tcStrength", 1.0f);
            float wo  = extractJsonFieldF(line, "waterOffset", 0.0f);
            uint32_t wHash = wh.empty() ? 0u : static_cast<uint32_t>(std::strtoul(wh.c_str(), nullptr, 16));
            uint32_t tHash = th.empty() ? 0u : static_cast<uint32_t>(std::strtoul(th.c_str(), nullptr, 16));
            meta_tuning::applyAtmosphereHashes(wHash, tHash, tcs);
            s.v2WaterOffset = std::clamp(wo, -50.0f, 100.0f);
            {
                std::lock_guard<std::mutex> lk(g_mutex);
                g_state.v2WaterOffset = s.v2WaterOffset;
            }
            continue;
        }
        if (sec == Root) {
            std::string nm;
            if (extractJsonFieldStr(line, "name", nm) && !nm.empty()) g_sceneName = nm;
            continue;
        }
        if (sec == Keyframes && line.find("\"yaw\"") != std::string::npos) {
            SeqKeyframe kf;
            kf.pos.x = extractJsonFieldF(line, "x");
            kf.pos.y = extractJsonFieldF(line, "y");
            kf.pos.z = extractJsonFieldF(line, "z");
            kf.yawRad = extractJsonFieldF(line, "yaw");
            kf.pitchRad = extractJsonFieldF(line, "pitch");
            g_seqKeyframes.push_back(kf);
        } else if (sec == Entities && line.find("\"kind\"") != std::string::npos) {
            int oldUid = static_cast<int>(extractJsonFieldF(line, "uid", 0));
            int parUid = static_cast<int>(extractJsonFieldF(line, "parent", 0));
            int kind   = static_cast<int>(extractJsonFieldF(line, "kind", 3));
            std::string hStr, lbl;
            extractJsonFieldStr(line, "hash", hStr);
            extractJsonFieldStr(line, "label", lbl);
            uint32_t h32 = hStr.empty() ? 0u : static_cast<uint32_t>(std::strtoul(hStr.c_str(), nullptr, 16));
            Vec3 pos{ extractJsonFieldF(line, "x"), extractJsonFieldF(line, "y"), extractJsonFieldF(line, "z") };
            Vec3 rot{ extractJsonFieldF(line, "rx"), extractJsonFieldF(line, "ry"), extractJsonFieldF(line, "rz") };
            bool frz = extractJsonFieldF(line, "frz", 1) > 0.5f;
            bool inv = extractJsonFieldF(line, "inv", 0) > 0.5f;
            int kit  = static_cast<int>(extractJsonFieldF(line, "kit", -1));
            int anim = static_cast<int>(extractJsonFieldF(line, "anim", -1));
            int fac  = static_cast<int>(extractJsonFieldF(line, "fac", 0));
            int role = static_cast<int>(extractJsonFieldF(line, "role", 0));
            int newUid = queueSceneItem(kind, h32, lbl.empty() ? "Entity" : lbl, pos, rot, frz, inv, kit, anim, fac, role);
            if (SceneItem* it = findItemByUid(newUid)) {
                it->fxScale    = extractJsonFieldF(line, "fxScale", 1.5f);
                it->fxPulseSec = extractJsonFieldF(line, "fxPulse", 0.65f);
                it->isBlueprintRoot = (extractJsonFieldF(line, "bpRoot", 0) > 0.5f);
                it->attachBoneIdx   = std::clamp(static_cast<int>(extractJsonFieldF(line, "abone", 0)), 0, 6);
                it->attachCollision = (extractJsonFieldF(line, "acol", 0) > 0.5f);
                it->attachOff  = Vec3{ extractJsonFieldF(line, "ax"), extractJsonFieldF(line, "ay"), extractJsonFieldF(line, "az") };
                it->attachRot  = Vec3{
                    extractJsonFieldF(line, "arx", rot.x),
                    extractJsonFieldF(line, "ary", rot.y),
                    extractJsonFieldF(line, "arz", rot.z)
                };
                it->scaleXY    = std::clamp(extractJsonFieldF(line, "sxy", 1.0f), 0.20f, 5.00f);
                it->scaleZ     = std::clamp(extractJsonFieldF(line, "sz",  1.0f), 0.20f, 5.00f);
                if (it->isBlueprintRoot && g_activeBpRootUid == 0) g_activeBpRootUid = newUid;
            }
            if (oldUid > 0) oldToNewUid[oldUid] = newUid;
            if (parUid > 0) pendingParents.emplace_back(newUid, parUid);
        }
    }
    for (const auto& pp : pendingParents) {
        auto itP = oldToNewUid.find(pp.second);
        if (itP != oldToNewUid.end()) {
            if (SceneItem* ch = findItemByUid(pp.first)) {
                ch->parentUid = itP->second;
                ch->attachPending = true; // Auto-attach cleanly as soon as both parent & child stream in!
            }
            if (SceneItem* par = findItemByUid(itP->second)) {
                par->isBlueprintRoot = true;
                if (g_activeBpRootUid == 0) g_activeBpRootUid = par->uid;
            }
        }
    }
    rebuildOutlinerLocked();
    return !g_items.empty() || !g_seqKeyframes.empty();
}

static void triggerAllPyroCues() {
    int fired = 0;
    constexpr int kOsCount = (int)(sizeof(data::kPtfxOneShots) / sizeof(data::kPtfxOneShots[0]));
    for (auto& it : g_items) {
        if (it.kind == 4) {
            const auto& os = data::kPtfxOneShots[std::clamp(it.fxPresetIdx, 0, kOsCount - 1)];
            ptfx_spooner::triggerBurstAtCoord(os.assetHash, os.effectHash, it.stagedPos, it.fxScale, 2, 0.6f);
            ++fired;
        }
    }
    pushToast(fired > 0 ? ("Fired " + std::to_string(fired) + " scene pyro cue(s)!") : "No PTFX emitters placed in scene");
}

// ============================================================================
// 12 Built-In 1-Click Cinematic Scenarios (100% live-spawned around player/reticle!)
// ============================================================================
static void buildScenario(int idx, ShadesState& s, Ped playerPed, Vec3 origin, float headingDeg) {
    if (!spawner::isPoolsEnumerated()) {
        pushToast("Waiting for Spawner model pools (open Spawner -> Rescan if needed)");
        return;
    }
    if (g_scenarioCooldownTicks > 0) {
        pushToast("Scenario is already staging — wait a moment...");
        return;
    }
    g_scenarioCooldownTicks = 75; // 1.2s double-click guard!
    clearEntireScene();
    configureFactionRelationships(playerPed);

    float rad = headingDeg * kDeg2Rad;
    Vec3 fwd{ -std::sin(rad), std::cos(rad), 0.0f };
    Vec3 right{ fwd.y, -fwd.x, 0.0f };

    auto pt = [&](float fOff, float rOff, float zOff = 0.0f) -> Vec3 {
        Vec3 p{
            origin.x + fwd.x * fOff + right.x * rOff,
            origin.y + fwd.y * fOff + right.y * rOff,
            origin.z
        };
        Vec3 grounded = snapToGroundSafe(p, origin.z);
        grounded.z += zOff;
        return grounded;
    };

    auto spawnK = [&](int kind, std::initializer_list<const char*> kws, int fallbackCat, int variant,
                      Vec3 pos, float yawOff, bool frozen, bool invinc,
                      int kitIdx = -1, int animIdx = -1, int factionIdx = 0, int roleIdx = 0, int driveUid = 0) -> int
    {
        std::vector<const char*> kv(kws);
        uint32_t h32 = 0; std::string lbl;
        if (!spawner::findModelByKeywords(kind, kv.data(), (int)kv.size(), fallbackCat, variant, h32, lbl)) return 0;
        return queueSceneItem(kind, h32, lbl, pos, Vec3{ 0.0f, 0.0f, std::fmod(headingDeg + yawOff + 360.0f, 360.0f) },
                              frozen, invinc, kitIdx, animIdx, factionIdx, roleIdx, 0, driveUid);
    };

    auto spawnFx = [&](int oneShotIdx, const char* name, Vec3 pos, float sc, float pulseSec) {
        int uid = queueSceneItem(4, (uint32_t)oneShotIdx, name, pos, Vec3{ 0, 0, 0 }, true, true);
        if (SceneItem* it = findItemByUid(uid)) {
            it->fxScale = sc;
            it->fxPulseSec = pulseSec;
        }
    };

    const bool stgFrz = s.sceneFrozen;

    switch (std::clamp(idx, 0, 11)) {
        case 0: { // 1. Vice City Bank Heist Stand-Off
            g_sceneName = "Vice City Bank Heist";
            spawnK(0, { "police", "cruiser", "swat", "sheriff" }, 17, 0, pt(16.0f, -4.0f), 145.0f, stgFrz, false);
            spawnK(0, { "police", "cruiser", "swat", "suv" }, 17, 1, pt(16.0f,  4.0f), 215.0f, stgFrz, false);
            spawnK(0, { "van", "speedo", "rumpo", "muscle" }, 12, 0, pt(6.0f, 0.0f), 90.0f, stgFrz, false);
            spawnK(3, { "barrier", "cone", "crate" }, 6, 0, pt(11.0f, -2.5f), 0.0f, true, false);
            spawnK(3, { "barrier", "cone", "crate" }, 6, 1, pt(11.0f,  2.5f), 0.0f, true, false);
            for (int i = 0; i < 4; ++i) {
                spawnK(1, { "swat", "cop", "police", "sheriff" }, 2, i, pt(18.5f, -4.5f + i * 3.0f), 180.0f, stgFrz, false, 19, -1, 4, 3);
            }
            for (int i = 0; i < 4; ++i) {
                spawnK(1, { "gang", "robber", "cartel", "thug" }, 4, i, pt(8.5f, -4.5f + i * 3.0f), 0.0f, stgFrz, false, 18, -1, 3, 3);
            }
            spawnFx(21, "Smoke Screen", pt(12.0f, 0.0f, 0.5f), 2.2f, 1.4f);
            break;
        }
        case 1: { // 2. Highway Convoy Ambush
            g_sceneName = "Highway Convoy Ambush";
            int v1 = spawnK(0, { "suv", "granger", "cavalcade", "ball" }, 7, 0, pt(10.0f, 0.0f), 0.0f, stgFrz, false);
            int v2 = spawnK(0, { "sedan", "suv", "armour", "kuruma" }, 6, 1, pt(18.0f, 0.0f), 0.0f, stgFrz, false);
            int v3 = spawnK(0, { "suv", "granger", "truck", "van" }, 7, 2, pt(26.0f, 0.0f), 0.0f, stgFrz, false);
            spawnK(1, { "security", "guard", "swat" }, 3, 0, pt(10.0f, -3.0f), 90.0f, stgFrz, false, 19, -1, 2, 3, v1);
            spawnK(1, { "security", "guard", "swat" }, 3, 1, pt(18.0f, -3.0f), 90.0f, stgFrz, false, 19, -1, 2, 3, v2);
            spawnK(1, { "security", "guard", "swat" }, 3, 2, pt(26.0f, -3.0f), 90.0f, stgFrz, false, 19, -1, 2, 3, v3);
            for (int i = 0; i < 4; ++i) {
                spawnK(1, { "cartel", "gang", "merc", "biker" }, 4, i, pt(12.0f + i * 4.5f, 8.0f), 270.0f, stgFrz, false, 17, -1, 3, 3);
            }
            spawnFx(23, "Road Flare", pt(14.0f, 3.5f, 0.2f), 1.8f, 0.9f);
            spawnFx(18, "Ambush Fire", pt(22.0f, 3.5f, 0.2f), 2.0f, 0.8f);
            break;
        }
        case 2: { // 3. Beach Party & Dance Floor
            g_sceneName = "Beach Party & Dance Floor";
            spawnK(3, { "dj", "speaker", "boombox", "table", "bar" }, 8, 0, pt(11.0f, 0.0f), 180.0f, true, true);
            spawnK(3, { "umbrella", "chair", "cooler", "beach" }, 8, 1, pt(10.0f, -4.5f), 45.0f, true, false);
            spawnK(3, { "umbrella", "chair", "cooler", "beach" }, 8, 2, pt(10.0f,  4.5f), -45.0f, true, false);
            for (int i = 0; i < 6; ++i) {
                float a = (float)i * (kPi * 2.0f / 6.0f);
                Vec3 dp = pt(7.5f + std::sin(a) * 3.0f, std::cos(a) * 3.5f);
                spawnK(1, { "beach", "club", "party", "bikini", "dancer" }, 5, i, dp, 180.0f, false, true, -1, i % 6, 0, 7);
            }
            spawnFx(2, "Party Fireworks", pt(11.0f, 0.0f, 4.5f), 2.4f, 1.6f);
            spawnFx(27, "Firefly Glow", pt(7.5f, 0.0f, 1.2f), 2.5f, 1.2f);
            break;
        }
        case 3: { // 4. Alligator Swamp Safari
            g_sceneName = "Alligator Swamp Safari";
            spawnK(0, { "offroad", "mesa", "kamacho", "rancher", "suv" }, 9, 0, pt(6.0f, -3.5f), 15.0f, stgFrz, false);
            spawnK(1, { "ranger", "worker", "hunter", "farmer" }, 7, 0, pt(6.5f, 0.0f), 0.0f, stgFrz, true, 16, -1, 1, 5);
            for (int i = 0; i < 5; ++i) {
                spawnK(2, { "gator", "alligator", "croc", "panther", "boar" }, 2, i, pt(14.0f + (i % 2) * 3.5f, -5.0f + i * 2.5f), 180.0f, stgFrz, false, -1, -1, 5, 2);
            }
            spawnFx(25, "Swamp Mist", pt(14.0f, 0.0f, 0.2f), 2.8f, 1.3f);
            break;
        }
        case 4: { // 5. 3-Way Gang Turf War
            g_sceneName = "3-Way Gang Turf War";
            spawnK(0, { "muscle", "lowrider", "sabre", "dominator" }, 4, 0, pt(16.0f, -8.0f), 60.0f, stgFrz, false);
            spawnK(0, { "sports", "coupe", "sultan", "elegy" }, 2, 0, pt(16.0f,  8.0f), 300.0f, stgFrz, false);
            spawnK(0, { "police", "cruiser", "sheriff" }, 17, 0, pt(24.0f, 0.0f), 180.0f, stgFrz, false);
            for (int i = 0; i < 3; ++i) {
                spawnK(1, { "gang", "biker", "lost", "kingfisher" }, 4, i, pt(14.0f + i * 1.6f, -6.5f), 90.0f, stgFrz, false, 18, -1, 2, 3);
                spawnK(1, { "cartel", "thug", "polilla", "san4san" }, 4, i + 4, pt(14.0f + i * 1.6f,  6.5f), 270.0f, stgFrz, false, 17, -1, 3, 3);
                spawnK(1, { "cop", "swat", "police" }, 2, i, pt(22.0f, -3.0f + i * 3.0f), 180.0f, stgFrz, false, 19, -1, 4, 3);
            }
            break;
        }
        case 5: { // 6. Stunt Arena & Flaming Rings
            g_sceneName = "Stunt Arena & Flaming Rings";
            spawnK(0, { "super", "adder", "zentorno", "cheetah", "sports" }, 1, 0, pt(5.0f, 0.0f), 0.0f, false, true);
            spawnK(3, { "ramp", "stunt", "container", "barrier" }, 6, 0, pt(16.0f, 0.0f), 0.0f, true, true);
            spawnK(3, { "barrel", "cone", "barrier" }, 4, 0, pt(12.0f, -3.5f), 0.0f, false, false);
            spawnK(3, { "barrel", "cone", "barrier" }, 4, 1, pt(12.0f,  3.5f), 0.0f, false, false);
            for (int i = 0; i < 6; ++i) {
                float ang = (float)i * (kPi * 2.0f / 6.0f);
                Vec3 fp = pt(22.0f, std::cos(ang) * 3.5f, 2.2f + std::sin(ang) * 2.4f);
                spawnFx(18, "Flaming Ring", fp, 2.2f, 0.45f);
            }
            break;
        }
        case 6: { // 7. Downtown Riot Chaos
            g_sceneName = "Downtown Riot Chaos";
            spawnK(0, { "police", "cruiser", "van" }, 17, 0, pt(14.0f, -3.5f), 75.0f, stgFrz, false);
            spawnK(0, { "sedan", "taxi", "compact" }, 6, 0, pt(14.0f,  4.0f), 295.0f, stgFrz, false);
            for (int i = 0; i < 4; ++i) {
                spawnK(1, { "gang", "thug", "a_m_", "club" }, 8, i, pt(10.0f, -5.0f + i * 3.3f), 0.0f, stgFrz, false, 15, -1, 3, 3);
                spawnK(1, { "cop", "swat", "security", "a_f_" }, 2, i, pt(18.0f, -5.0f + i * 3.3f), 180.0f, stgFrz, false, 19, -1, 2, 3);
            }
            spawnFx(19, "Riot Bonfire", pt(14.0f, 0.0f, 0.3f), 2.5f, 0.7f);
            spawnFx(21, "Tear Gas Smoke", pt(14.0f, 0.5f, 0.6f), 2.8f, 1.1f);
            break;
        }
        case 7: { // 8. VIP Motorcade & Bodyguards
            g_sceneName = "VIP Motorcade & Bodyguards";
            spawnK(0, { "suv", "granger", "jubilee", "baller" }, 7, 0, pt(7.0f, 0.0f), 0.0f, stgFrz, true);
            spawnK(0, { "sedan", "schafter", "cognoscenti", "super" }, 6, 0, pt(14.0f, 0.0f), 0.0f, stgFrz, true);
            spawnK(0, { "suv", "granger", "cavalcade" }, 7, 1, pt(21.0f, 0.0f), 0.0f, stgFrz, true);
            for (int i = 0; i < 5; ++i) {
                spawnK(1, { "security", "guard", "bodyguard", "swat" }, 3, i, pt(11.0f + (i % 3) * 3.0f, (i % 2 == 0) ? -3.0f : 3.0f), 0.0f, stgFrz, true, 19, -1, 1, 5);
            }
            break;
        }
        case 8: { // 9. Demolition Derby Pit
            g_sceneName = "Demolition Derby Pit";
            for (int i = 0; i < 6; ++i) {
                float a = (float)i * (kPi * 2.0f / 6.0f);
                Vec3 vp = pt(16.0f + std::sin(a) * 11.0f, std::cos(a) * 11.0f);
                float inwardYaw = std::atan2(origin.x + fwd.x * 16.0f - vp.x, -(origin.y + fwd.y * 16.0f - vp.y)) * (180.0f / kPi);
                int vUid = spawnK(0, { "muscle", "dominator", "gauntlet", "offroad", "truck" }, 4, i, vp, inwardYaw - headingDeg + 90.0f, stgFrz, false);
                spawnK(1, { "biker", "gang", "a_m_" }, 4, i, pt(16.0f + std::sin(a) * 12.5f, std::cos(a) * 12.5f), 0.0f, stgFrz, false, -1, -1, 0, 6, vUid);
            }
            for (int b = 0; b < 4; ++b) {
                float ba = (float)b * (kPi * 0.5f);
                spawnK(3, { "barrel", "propane", "gas" }, 4, b, pt(16.0f + std::sin(ba) * 2.0f, std::cos(ba) * 2.0f), 0.0f, false, false);
            }
            break;
        }
        case 9: { // 10. Ghost Rider Hellgate
            g_sceneName = "Ghost Rider Hellgate";
            spawnK(0, { "bike", "moto", "bati", "chopper", "muscle" }, 10, 0, pt(6.5f, 0.0f), 0.0f, false, true);
            for (int i = 0; i < 6; ++i) {
                float a = (float)i * (kPi * 2.0f / 6.0f);
                spawnFx(19, "Hellgate Flame", pt(15.0f + std::sin(a) * 5.0f, std::cos(a) * 5.0f, 0.2f), 2.8f, 0.5f);
            }
            spawnFx(20, "Hellgate Lightning", pt(15.0f, 0.0f, 1.5f), 3.0f, 0.9f);
            for (int i = 0; i < 4; ++i) {
                spawnK(1, { "biker", "gang", "outlaw", "thug" }, 4, i, pt(15.0f, -4.5f + i * 3.0f), 180.0f, stgFrz, false, 18, -1, 5, 2);
            }
            break;
        }
        case 10: { // 11. Movie Car Chase Setup
            g_sceneName = "Movie Car Chase Setup";
            int lead = spawnK(0, { "super", "sports", "cheetah", "comet" }, 1, 0, pt(22.0f, 0.0f), 0.0f, stgFrz, false);
            int p1   = spawnK(0, { "police", "cruiser", "interceptor" }, 17, 0, pt(13.0f, -2.8f), 0.0f, stgFrz, false);
            int p2   = spawnK(0, { "police", "cruiser", "sheriff" }, 17, 1, pt(13.0f,  2.8f), 0.0f, stgFrz, false);
            int p3   = spawnK(0, { "police", "suv", "swat" }, 17, 2, pt(6.0f, 0.0f), 0.0f, stgFrz, false);
            spawnK(1, { "robber", "gang", "a_m_" }, 4, 0, pt(22.0f, -2.5f), 0.0f, stgFrz, false, 17, -1, 3, 6, lead);
            spawnK(1, { "cop", "police" }, 2, 0, pt(13.0f, -5.0f), 0.0f, stgFrz, false, 19, -1, 4, 6, p1);
            spawnK(1, { "cop", "police" }, 2, 1, pt(13.0f,  5.0f), 0.0f, stgFrz, false, 19, -1, 4, 6, p2);
            spawnK(1, { "swat", "cop" }, 2, 2, pt(6.0f,  -2.5f), 0.0f, stgFrz, false, 19, -1, 4, 6, p3);
            spawnFx(10, "Chase Sparks", pt(17.5f, 0.0f, 0.4f), 2.0f, 0.65f);
            break;
        }
        case 11: { // 12. Super Punch Bowling Alley!
            g_sceneName = "Super Punch Bowling Alley";
            // Classic 1-2-3-4 triangular bowling pin rack of 10 targets + barrels + a compact car "bowling ball"!
            spawnK(0, { "compact", "panto", "brioso", "golf", "bike" }, 8, 0, pt(4.5f, 0.0f), 0.0f, false, false);
            int rows[4] = { 1, 2, 3, 4 };
            int pinIdx = 0;
            for (int row = 0; row < 4; ++row) {
                float distF = 9.0f + row * 1.6f;
                for (int c = 0; c < rows[row]; ++c) {
                    float lat = ((float)c - (float)(rows[row] - 1) * 0.5f) * 1.45f;
                    spawnK(1, { "a_m_", "a_f_", "tourist", "beach" }, 8, pinIdx++, pt(distF, lat), 180.0f, false, false, -1, -1, 0, 0);
                }
            }
            spawnFx(2, "Strike Fireworks", pt(14.5f, 0.0f, 2.0f), 2.2f, 2.0f);
            break;
        }
    }

    s.sceneSelectedIdx = 0;
    pushToast("Staging Scenario: " + g_sceneName + " (" + std::to_string(g_items.size()) + " items)");
}

// ============================================================================
// Save / Load Custom .scene Files on Disk
// ============================================================================
static bool saveSceneToDisk(const std::string& path) {
    std::ofstream out(path, std::ios::trunc);
    if (!out.is_open()) return false;
    out << "SCENE_V1\n";
    out << "NAME|" << g_sceneName << "\n";
    for (int i = 0; i < 6; ++i) {
        if (g_camSlots[i].valid) {
            out << "CAM|" << i << "|" << g_camSlots[i].pos.x << "|" << g_camSlots[i].pos.y << "|"
                << g_camSlots[i].pos.z << "|" << g_camSlots[i].yawRad << "|" << g_camSlots[i].pitchRad << "\n";
        }
    }
    for (const auto& it : g_items) {
        Vec3 pos = it.stagedPos;
        if (it.kind != 4 && it.ent.valid() && N::ENTITY::DOES_ENTITY_EXIST(it.ent)) {
            pos = N::ENTITY::GET_ENTITY_COORDS(it.ent, true);
        }
        std::string safeLbl = it.label;
        for (char& c : safeLbl) if (c == '|' || c == '\n' || c == '\r') c = ' ';
        out << "ENT|" << it.kind << "|" << it.hash32 << "|"
            << pos.x << "|" << pos.y << "|" << pos.z << "|"
            << it.stagedRot.x << "|" << it.stagedRot.y << "|" << it.stagedRot.z << "|"
            << (it.frozen ? 1 : 0) << "|" << (it.invincible ? 1 : 0) << "|"
            << it.kitIdx << "|" << it.animIdx << "|" << it.factionIdx << "|"
            << it.roleIdx << "|" << it.speechIdx << "|"
            << it.fxPresetIdx << "|" << it.fxScale << "|" << it.fxPulseSec << "|"
            << safeLbl << "\n";
    }
    out.close();
    refreshDiskSceneList();
    return true;
}

static bool loadSceneFromDisk(const std::string& path, ShadesState& s, Ped playerPed) {
    std::ifstream in(path);
    if (!in.is_open()) return false;
    std::string line;
    if (!std::getline(in, line) || line.rfind("SCENE_V1", 0) != 0) return false;

    clearEntireScene();
    configureFactionRelationships(playerPed);
    for (int i = 0; i < 6; ++i) g_camSlots[i].valid = false;

    int queued = 0;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        std::vector<std::string> tok;
        std::stringstream ss(line);
        std::string part;
        while (std::getline(ss, part, '|')) tok.push_back(part);
        if (tok.empty()) continue;

        if (tok[0] == "NAME" && tok.size() >= 2) {
            g_sceneName = tok[1];
        } else if (tok[0] == "CAM" && tok.size() >= 7) {
            int ci = std::clamp(std::atoi(tok[1].c_str()), 0, 5);
            g_camSlots[ci].valid = true;
            g_camSlots[ci].pos = Vec3{ (float)std::atof(tok[2].c_str()), (float)std::atof(tok[3].c_str()), (float)std::atof(tok[4].c_str()) };
            g_camSlots[ci].yawRad = (float)std::atof(tok[5].c_str());
            g_camSlots[ci].pitchRad = (float)std::atof(tok[6].c_str());
        } else if (tok[0] == "ENT" && tok.size() >= 20) {
            int kind = std::atoi(tok[1].c_str());
            uint32_t h32 = (uint32_t)std::strtoul(tok[2].c_str(), nullptr, 10);
            Vec3 pos{ (float)std::atof(tok[3].c_str()), (float)std::atof(tok[4].c_str()), (float)std::atof(tok[5].c_str()) };
            Vec3 rot{ (float)std::atof(tok[6].c_str()), (float)std::atof(tok[7].c_str()), (float)std::atof(tok[8].c_str()) };
            bool frz = (std::atoi(tok[9].c_str()) != 0);
            bool inv = (std::atoi(tok[10].c_str()) != 0);
            int kit  = std::atoi(tok[11].c_str());
            int anim = std::atoi(tok[12].c_str());
            int fac  = std::atoi(tok[13].c_str());
            int role = std::atoi(tok[14].c_str());
            int spch = std::atoi(tok[15].c_str());
            int fxId = std::atoi(tok[16].c_str());
            float fxSc = (float)std::atof(tok[17].c_str());
            float fxPs = (float)std::atof(tok[18].c_str());
            std::string lbl = tok[19];

            int uid = queueSceneItem(kind, (kind == 4) ? (uint32_t)fxId : h32, lbl, pos, rot, frz, inv, kit, anim, fac, role, spch);
            if (uid > 0) {
                if (kind == 4) {
                    if (SceneItem* it = findItemByUid(uid)) { it->fxScale = fxSc; it->fxPulseSec = fxPs; }
                }
                ++queued;
            }
        }
    }
    s.sceneSelectedIdx = 0;
    return queued > 0;
}

static void quickPlaceCurrentAsset(ShadesState& s, Vec3 pPos, float pHeading) {
    float rad = pHeading * kDeg2Rad;
    Vec3 fwd{ -std::sin(rad), std::cos(rad), 0.0f };
    Vec3 right{ fwd.y, -fwd.x, 0.0f };
    // CRITICAL: When 3D reticle raycast hit a surface, use g_reticleWorldPos directly instead of clamping up to FreeCam altitude!
    Vec3 targetPos = g_reticleValid
        ? Vec3{ g_reticleWorldPos.x, g_reticleWorldPos.y, g_reticleWorldPos.z + 0.06f }
        : snapToGroundSafe(vAdd(pPos, vMul(fwd, 6.5f)), pPos.z, s.sceneStudioCam);

    int kind = std::clamp(s.scenePlaceKindIdx, 0, 4);

    // Anti-stacking nudge: rapidly placing multiple assets at the exact same spot fans them out cleanly!
    if (vLen(vSub(targetPos, g_lastQuickPlacePos)) < 1.2f) {
        ++g_quickPlaceStackIdx;
        float spacing = (kind == 0) ? 3.4f : 1.35f;
        int ringStep = (g_quickPlaceStackIdx + 1) / 2;
        float side = (g_quickPlaceStackIdx % 2 == 1) ? 1.0f : -1.0f;
        targetPos.x += right.x * (side * spacing * (float)ringStep);
        targetPos.y += right.y * (side * spacing * (float)ringStep);
        targetPos = snapToGroundSafe(targetPos, targetPos.z, true);
    } else {
        g_lastQuickPlacePos = targetPos;
        g_quickPlaceStackIdx = 0;
    }

    if (kind == 4) {
        constexpr int kOsCnt = (int)(sizeof(data::kPtfxOneShots) / sizeof(data::kPtfxOneShots[0]));
        int fi = std::clamp(s.ptfxOneShotIdx, 0, kOsCnt - 1);
        targetPos.z += 0.35f;
        int uid = queueSceneItem(4, (uint32_t)fi, data::kPtfxOneShots[fi].label, targetPos, Vec3{ 0, 0, 0 }, true, true);
        if (SceneItem* it = findItemByUid(uid)) {
            it->fxScale = std::clamp(s.ptfxScale > 0.2f ? s.ptfxScale : 2.0f, 0.2f, 25.0f);
            it->fxPulseSec = (s.ptfxAutoPulseFreq >= 0.1f) ? s.ptfxAutoPulseFreq : 0.75f;
            // Fire an immediate visible preview burst so you see the emitter right away!
            const auto& os = data::kPtfxOneShots[fi];
            ptfx_spooner::triggerBurstAtCoord(os.assetHash, os.effectHash, it->stagedPos, it->fxScale, 2, 0.35f);
        }
        s.sceneSelectedIdx = std::max(0, (int)g_items.size() - 1);
        g_lastSelectedUid = -1;
        pushToast(std::string("Placed FX Emitter: ") + data::kPtfxOneShots[fi].label);
        return;
    }

    if (!spawner::isPoolsEnumerated()) {
        pushToast("Model pools still scanning — try again in a second");
        return;
    }
    uint32_t h32 = 0; std::string lbl;
    if (!spawner::getSelectedSpawnerModel(kind, s, h32, lbl)) {
        pushToast("No model selected in Spawner category");
        return;
    }
    bool frz = s.scenePlaceFrozen || s.sceneFrozen;
    int kit = (kind == 1) ? s.sceneActorKitIdx : -1;
    int fac = (kind == 1 || kind == 2) ? s.sceneActorFactionIdx : 0;
    int rol = (kind == 1 || kind == 2) ? s.sceneActorRoleIdx : 0;
    int uid = queueSceneItem(kind, h32, lbl, targetPos, Vec3{ 0.0f, 0.0f, s.scenePlaceHeading }, frz, s.scenePlaceInvincible, kit, -1, fac, rol, s.sceneActorSpeechIdx);
    if (uid > 0) {
        if (s.sceneBlueprintMode && s.sceneBpAutoAttachPlace && g_activeBpRootUid > 0) {
            if (SceneItem* par = findItemByUid(g_activeBpRootUid)) {
                if (par->kind != 4 && par->uid != uid) {
                    if (SceneItem* ch = findItemByUid(uid)) {
                        ch->parentUid = par->uid;
                        ch->attachBoneIdx = 0;
                        ch->attachCollision = false;
                        ch->attachOff = Vec3{ 0.0f, 0.0f, 0.0f };
                        ch->attachRot = Vec3{ 0.0f, 0.0f, 0.0f };
                        ch->attachPending = true;
                        par->isBlueprintRoot = true;
                    }
                }
            }
        }
        s.sceneSelectedIdx = std::max(0, (int)g_items.size() - 1);
        g_lastSelectedUid = -1;
        pushToast("Placed: " + lbl);
    } else {
        pushToast("Could not queue scene spawn");
    }
}

static void selectSceneEntityNearCrosshair(ShadesState& s) {
    Vec3 camPos = N::CAMERA::GET_GAMEPLAY_CAM_COORD();
    Vec3 fwd = camForwardRad();
    int bestIdx = -1;
    float bestScore = 1e9f;
    for (int i = 0; i < (int)g_items.size(); ++i) {
        const auto& it = g_items[i];
        Vec3 p = it.stagedPos;
        if (it.kind != 4 && it.ent.valid() && N::ENTITY::DOES_ENTITY_EXIST(it.ent)) {
            p = N::ENTITY::GET_ENTITY_COORDS(it.ent, true);
        }
        Vec3 diff = vSub(p, camPos);
        float dist = vLen(diff);
        if (dist < 0.4f || dist > 180.0f) continue;
        float dot = (diff.x * fwd.x + diff.y * fwd.y + diff.z * fwd.z) / dist;
        if (dot >= 0.72f) {
            float score = (1.0f - dot) * 45.0f + dist * 0.04f;
            if (score < bestScore) { bestScore = score; bestIdx = i; }
        }
    }
    // Fallback 1: pick closest scene item within 8m of the 3D placement reticle
    if (bestIdx < 0 && g_reticleValid && !g_items.empty()) {
        float bestD2 = 8.0f * 8.0f;
        for (int i = 0; i < (int)g_items.size(); ++i) {
            const auto& it = g_items[i];
            Vec3 p = (it.kind != 4 && it.ent.valid() && N::ENTITY::DOES_ENTITY_EXIST(it.ent))
                   ? N::ENTITY::GET_ENTITY_COORDS(it.ent, true) : it.stagedPos;
            float d2 = vLenSq(vSub(p, g_reticleWorldPos));
            if (d2 < bestD2) { bestD2 = d2; bestIdx = i; }
        }
    }
    if (bestIdx >= 0) {
        s.sceneSelectedIdx = bestIdx;
        g_lastSelectedUid = -1;
        syncSelectedToUiState(s);
        pushToast("Selected: " + g_items[bestIdx].label);
        return;
    }

    // Fallback 2: adopt a live world NPC or Vehicle directly under crosshair into the Scene Outliner!
    Ped playerPed = N::PLAYER::PLAYER_PED_ID();
    static ShviGuid s_pickBuf[256];
    Entity adoptEnt{};
    int adoptKind = -1;
    float adoptBest = 1e9f;
    auto scanPool = [&](int n, int kind) {
        for (int i = 0; i < n; ++i) {
            Entity e(s_pickBuf[i]);
            if (!e.valid() || e == playerPed || !N::ENTITY::DOES_ENTITY_EXIST(e)) continue;
            Vec3 p = N::ENTITY::GET_ENTITY_COORDS(e, false);
            Vec3 diff = vSub(p, camPos);
            float dist = vLen(diff);
            if (dist < 0.8f || dist > 45.0f) continue;
            float dot = (diff.x * fwd.x + diff.y * fwd.y + diff.z * fwd.z) / dist;
            if (dot >= 0.88f) {
                float sc = (1.0f - dot) * 40.0f + dist * 0.05f;
                if (sc < adoptBest) { adoptBest = sc; adoptEnt = e; adoptKind = kind; }
            }
        }
    };
    scanPool(E::pools::getAllPeds(s_pickBuf, 256), 1);
    scanPool(E::pools::getAllVehicles(s_pickBuf, 256), 0);
    if (adoptEnt.valid() && adoptKind >= 0) {
        SceneItem it{};
        it.uid = g_nextUid++;
        it.kind = adoptKind;
        uint64_t mh = N::ENTITY::GET_ENTITY_MODEL(adoptEnt);
        it.hash32 = static_cast<uint32_t>(mh);
        char lb[64]{};
        std::snprintf(lb, sizeof(lb), "%s_%08X", adoptKind == 0 ? "WorldVeh" : "WorldNPC", it.hash32);
        it.label = lb;
        it.ent = adoptEnt;
        it.spawnPending = false;
        it.stagedPos = N::ENTITY::GET_ENTITY_COORDS(adoptEnt, true);
        it.anchorPos = it.stagedPos;
        float hdgDeg = std::fmod(N::ENTITY::GET_ENTITY_HEADING(adoptEnt) * (180.0f / kPi) + 360.0f, 360.0f);
        it.stagedRot = Vec3{ 0.0f, 0.0f, hdgDeg };
        it.frozen = false;
        g_items.push_back(std::move(it));
        s.sceneSelectedIdx = (int)g_items.size() - 1;
        g_lastSelectedUid = -1;
        syncSelectedToUiState(s);
        rebuildOutlinerLocked();
        pushToast("Adopted into Scene: " + g_items.back().label);
        return;
    }

    pushToast(g_items.empty() ? "No scene or world NPC/Vehicle under crosshair" : "No scene item under crosshair");
}

static void toggleFreezeScene(ShadesState& s, Ped playerPed) {
    s.sceneFrozen = !s.sceneFrozen;
    if (s.sceneFrozen) g_actionLive = false;
    for (auto& it : g_items) {
        it.frozen = s.sceneFrozen;
        if (it.kind != 4 && it.ent.valid() && N::ENTITY::DOES_ENTITY_EXIST(it.ent)) {
            N::ENTITY::FREEZE_ENTITY_POSITION(it.ent, it.frozen);
            if (!it.frozen && (it.kind == 1 || it.kind == 2) && g_actionLive) {
                applyActorSetup(it, playerPed, true);
            }
        }
    }
    rebuildOutlinerLocked();
    pushToast(s.sceneFrozen ? "Scene STAGING [FROZEN]" : "Scene UNFROZEN [LIVE]");
}

static void triggerSceneAction(ShadesState& s, Ped playerPed) {
    s.sceneFrozen = false;
    g_actionLive = true;
    configureFactionRelationships(playerPed);
    int activated = 0;
    for (auto& it : g_items) {
        it.frozen = false;
        if (it.kind != 4 && it.ent.valid() && N::ENTITY::DOES_ENTITY_EXIST(it.ent)) {
            N::ENTITY::FREEZE_ENTITY_POSITION(it.ent, false);
            if (it.kind == 1 || it.kind == 2) {
                applyActorSetup(it, playerPed, true);
                ++activated;
            }
        }
    }
    rebuildOutlinerLocked();
    pushToast("ACTION! Activated " + std::to_string(activated) + " actor(s) & live physics!");
}

} // anonymous namespace

void initDefaults() {
    refreshDiskSceneList();
}

void tick(ShadesState& s, HudSnapshot& snap, Ped playerPed, Vehicle veh, Vec3 pPos, float pHeading) {
    (void)veh;
    if (!playerPed.valid()) return;

    const float dt = 0.016f;
    if (g_scenarioCooldownTicks > 0) --g_scenarioCooldownTicks;
    if (g_speakCooldownTicks > 0)    --g_speakCooldownTicks;

    // Zero-overhead fast early-out when Scene Studio is completely closed and empty!
    if (g_items.empty() && !s.sceneWorkspaceOpen && !s.sceneStudioCam && !g_prevStudioCam &&
        !g_voiceScan.active && !g_scenScan.active && !g_seqPlaying &&
        spawner::getSceneSpawnQueueCount() == 0 &&
        std::fabs(s.sceneSlowMo - 1.0f) <= 0.02f && std::fabs(g_prevSlowMo - 1.0f) <= 0.02f &&
        !s.sceneWeatherLock)
    {
        snap.sceneActive = false;
        snap.sceneActorCount = 0;
        snap.sceneVehCount = 0;
        snap.scenePropCount = 0;
        snap.sceneFxCount = 0;
        snap.scenePendingSpawns = 0;
        snap.sceneOutliner.clear();
        return;
    }

    const auto& pad = g_studioPad.poll(dt);
    const bool menuOpen = g_menuOpen.load();

    // 0. Idle Cinematic Camera Prevention while Scene Studio is enabled!
    if (s.sceneDisableIdleCam && (s.sceneWorkspaceOpen || s.sceneStudioCam)) {
        const bool idleCamNow = X::isCinematicIdleCamRendering();
        if (idleCamNow || (++g_idleCamTickDiv >= 15)) {
            g_idleCamTickDiv = 0;
            X::invalidateIdleCamVi();
            if (idleCamNow) {
                X::triggerCinematicCamExit();
                X::forceCinematicCamRendering(false, false);
            }
        }
    }

    // 1. Prune deleted/despawned live entities, complete 4-tick ground-settle & process deferred Blueprint attachments!
    bool outlinerDirty = false;
    const bool doScaleDriftCheck = (++g_scaleCheckTick >= 15);
    if (doScaleDriftCheck) g_scaleCheckTick = 0;

    for (int i = (int)g_items.size() - 1; i >= 0; --i) {
        auto& it = g_items[i];
        if (it.kind != 4 && !it.spawnPending) {
            if (!it.ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(it.ent)) {
                int deadUid = it.uid;
                if (g_activeBpRootUid == deadUid) g_activeBpRootUid = 0;
                if (g_voiceScan.active && g_voiceScan.uid == deadUid) g_voiceScan.active = false;
                if (g_scenScan.active  && g_scenScan.uid  == deadUid) g_scenScan.active  = false;
                g_items.erase(g_items.begin() + i);
                // CRASH FIX: Detach any children referencing the despawned parent so no dangling parentUid remains!
                detachAllChildrenOf(deadUid);
                g_undoStack.erase(std::remove_if(g_undoStack.begin(), g_undoStack.end(),
                    [deadUid](const TransformUndoEntry& u) { return u.uid == deadUid; }), g_undoStack.end());
                g_redoStack.erase(std::remove_if(g_redoStack.begin(), g_redoStack.end(),
                    [deadUid](const TransformUndoEntry& u) { return u.uid == deadUid; }), g_redoStack.end());
                outlinerDirty = true;
                continue;
            }
            if (it.settleTicks > 0) {
                --it.settleTicks;
                if (it.settleTicks == 0) {
                    if (it.kind == 0 && it.parentUid == 0) N::VEHICLE::SET_VEHICLE_ON_GROUND_PROPERLY(Vehicle(it.ent));
                    if (it.kind == 1 || it.kind == 2) {
                        // Mark settled NPC/Animal as mission-persistent safely after CPedIntelligence finishes init!
                        X::setEntityAsMissionEntity(it.ent, true, true);
                    }
                    it.stagedPos = N::ENTITY::GET_ENTITY_COORDS(it.ent, true);
                    it.anchorPos = it.stagedPos;
                    if (it.parentUid == 0) {
                        applyEntityTransform(it, false, true);
                        if (it.frozen) N::ENTITY::FREEZE_ENTITY_POSITION(it.ent, true);
                    }
                    if (it.actorSetupPending && (it.kind == 1 || it.kind == 2)) {
                        it.actorSetupPending = false;
                        applyActorSetup(it, playerPed, g_actionLive && !it.frozen);
                    }
                    if (!it.fragBroken && (std::fabs(it.scaleXY - 1.0f) > 0.005f || std::fabs(it.scaleZ - 1.0f) > 0.005f)) {
                        E::rage::setEntityScaleNative(it.ent, it.scaleXY, it.scaleZ, (it.kind == 1 || it.kind == 2));
                    }
                    outlinerDirty = true;
                }
            } else if (doScaleDriftCheck && !it.fragBroken &&
                       (std::fabs(it.scaleXY - 1.0f) > 0.005f || std::fabs(it.scaleZ - 1.0f) > 0.005f)) {
                // Keep native scale intact if vehicle/prop physics rebuilt its transform matrix (throttled every 15 ticks!)
                float curXY = 1.0f, curZ = 1.0f;
                if (E::rage::getEntityScaleNative(it.ent, curXY, curZ)) {
                    if (std::fabs(curXY - it.scaleXY) > 0.02f || std::fabs(curZ - it.scaleZ) > 0.02f) {
                        E::rage::setEntityScaleNative(it.ent, it.scaleXY, it.scaleZ, (it.kind == 1 || it.kind == 2));
                    }
                }
            }
        }
    }

    // 1b. Process deferred Blueprint attachments (from Auto-Attach on Place, Blueprint Clone & .shades.json Load!)
    for (auto& it : g_items) {
        if (!it.attachPending || it.parentUid <= 0) continue;
        if (it.kind == 4 || it.spawnPending || it.settleTicks > 0 || !it.ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(it.ent)) continue;
        SceneItem* par = findItemByUid(it.parentUid);
        if (!par) {
            it.parentUid = 0;
            it.attachPending = false;
            outlinerDirty = true;
            continue;
        }
        if (par->kind == 4 || par->spawnPending || par->settleTicks > 0 || !par->ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(par->ent)) continue;
        if (wouldCreateAttachCycle(it.uid, par->uid)) {
            it.parentUid = 0;
            it.attachPending = false;
            outlinerDirty = true;
            continue;
        }
        // If auto-attached on placement with zero offset, compute live local offset via pure-math transform
        if (vLenSq(it.attachOff) < 0.0001f && it.attachBoneIdx == 0) {
            Vec3 cPos  = N::ENTITY::GET_ENTITY_COORDS(it.ent, true);
            Vec3 pPosE = N::ENTITY::GET_ENTITY_COORDS(par->ent, true);
            Vec3 lo    = worldToParentLocal(cPos, pPosE, par->stagedRot);
            if (isFiniteVec3(lo) && vLen(lo) < 20.0f) {
                it.attachOff = lo;
            }
        }
        it.attachPending = false;
        par->isBlueprintRoot = true;
        applyEntityTransform(it, true, true);
        if (SceneItem* sel = getSelectedItem(s)) {
            if (sel->uid == it.uid) g_lastSelectedUid = -1;
        }
        outlinerDirty = true;
    }

    if (outlinerDirty) {
        if (!g_items.empty() && s.sceneSelectedIdx >= (int)g_items.size()) {
            s.sceneSelectedIdx = (int)g_items.size() - 1;
        }
        rebuildOutlinerLocked();
    }

    // 2. Drive pending emote animations on scene actors (INSIDE ScriptCtxGuard so anim dict loads & plays!)
    constexpr int kEmCnt = (int)(sizeof(data::kEmotePresets) / sizeof(data::kEmotePresets[0]));
    bool anyPendingAnim = false;
    for (const auto& it : g_items) if (it.animPending) { anyPendingAnim = true; break; }
    if (anyPendingAnim) {
        E::ScriptCtxGuard ctx;
        if (ctx.active()) {
            for (auto& it : g_items) {
                if (it.animPending && it.ent.valid() && N::ENTITY::DOES_ENTITY_EXIST(it.ent)) {
                    int ei = std::clamp(it.animIdx >= 0 ? it.animIdx : 0, 0, kEmCnt - 1);
                    const auto& em = data::kEmotePresets[ei];
                    if (N::STREAMING::HAS_ANIM_DICT_LOADED(em.dictHash)) {
                        Ped ped(it.ent);
                        it.frozen = false;
                        N::ENTITY::FREEZE_ENTITY_POSITION(ped, false);
                        N::PED::CLEAR_PED_TASKS(ped, false);
                        N::PED::TASK_PLAY_ANIM(ped, em.dictHash, em.clipHash, 0.25f, 0.25f, -1, 1ull, 0.0f, 1.0f);
                        it.animPending = false;
                        pushToast(it.label + " performing: " + em.label);
                    } else {
                        ++it.animWaitTicks;
                        if (it.animWaitTicks >= 180) {
                            it.animPending = false;
                            pushToast("Emote stream timed out for " + it.label);
                        } else if ((it.animWaitTicks % 25) == 0) {
                            N::STREAMING::REQUEST_ANIM_DICT(em.dictHash);
                        }
                    }
                }
            }
        }
    }

    // 2b. Paced async per-NPC voice scanner (max 4 misses/tick, 4-tick audio-thread drain after every hit!)
    if (g_voiceScan.active) {
        constexpr int kSpCnt = (int)(sizeof(data::kAmbientSpeechLines) / sizeof(data::kAmbientSpeechLines[0]));
        SceneItem* target = findItemByUid(g_voiceScan.uid);
        if (!target || target->kind != 1 || !target->ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(target->ent)) {
            g_voiceScan.active = false;
        } else if (g_voiceScan.drainTicks > 0) {
            --g_voiceScan.drainTicks;
        } else {
            Ped ped(target->ent);
            E::ScriptCtxGuard ctx;
            if (ctx.active()) {
                int missesThisTick = 0;
                while (g_voiceScan.curIdx < kSpCnt && missesThisTick < 8) {
                    int i = g_voiceScan.curIdx++;
                    N::AUDIO::AmbientSpeechParams params{};
                    params.speechNameHash = joaat(data::kAmbientSpeechLines[i].value);
                    params.variation = 0;
                    params.speechParamsHash = joaat("SPEECH_PARAMS_FORCE");
                    params.priority = 1;
                    params.flags[4] = 2;
                    params.field40 = 0x102;
                    bool ok = N::AUDIO::PLAY_PED_AMBIENT_SPEECH_NATIVE(ped, &params);
                    if (ok) {
                        if (g_voiceScan.found.empty()) {
                            // Read-only SEH snapshot right while a verified speech line is active on this ped!
                            if (void* pPtr = E::rage::resolveEntityPtr(target->ent)) {
                                E::rage::PedSpeechProbe sp{};
                                if (E::rage::probePedSpeechEntity(pPtr, sp)) {
                                    char pBuf[320]{};
                                    E::rage::formatPedSpeechProbe(sp, pBuf, sizeof(pBuf));
                                    char logBuf[420]{};
                                    std::snprintf(logBuf, sizeof(logBuf),
                                        "[ShadesMenu] SpeechProbe (active hit=0x%08X '%s' on '%s'): %s",
                                        params.speechNameHash, data::kAmbientSpeechLines[i].value,
                                        g_voiceScan.label.c_str(), pBuf);
                                    shviLog(logBuf);
                                }
                            }
                        }
                        g_voiceScan.found.push_back(i);
                        N::AUDIO::STOP_CURRENT_PLAYING_AMBIENT_SPEECH(ped, 0);
                        g_voiceScan.drainTicks = 4; // Wait 4 ticks (~65ms) so audio thread frees wave slot cleanly!
                        break;
                    }
                    ++missesThisTick;
                }
            }
            if (g_voiceScan.curIdx >= kSpCnt && g_voiceScan.drainTicks == 0) {
                g_npcVoiceCache[g_voiceScan.hash32] = g_voiceScan.found;
                g_lastSpeechListHash = 0xFFFFFFFFu;
                syncActorSpeechLabelsLocked(g_voiceScan.hash32);
                g_voiceScan.active = false;
                s.sceneActorSpeechIdx = 0;
                target->speechIdx = 0;
                if (!g_voiceScan.found.empty()) {
                    pushToast("Voice Scan: " + std::to_string(g_voiceScan.found.size()) + "/" + std::to_string(kSpCnt) + " lines work on " + g_voiceScan.label + "!");
                } else {
                    pushToast("Voice Scan: 0/" + std::to_string(kSpCnt) + " ambient lines on " + g_voiceScan.label + " (silent/story-only ped)");
                }
            }
        }
    }

    // 2c. Paced async Per-Actor Scenario Compatibility Scanner (tests 1 scenario every 3 ticks -> zero frame lag!)
    if (g_scenScan.active) {
        SceneItem* target = findItemByUid(g_scenScan.uid);
        if (!target || (target->kind != 1 && target->kind != 2) || !target->ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(target->ent)) {
            g_scenScan.active = false;
        } else if (g_scenScan.waitTicks > 0) {
            --g_scenScan.waitTicks;
            if (g_scenScan.waitTicks == 0) {
                Ped ped(target->ent);
                bool accepted = X::isPedUsingScenarioHash(ped, g_scenScan.activeScHash) ||
                                X::isPedUsingAnyScenario(ped, false) ||
                                X::isPedActiveInScenario(ped, false);
                if (accepted && g_scenScan.activeRealIdx >= 0) {
                    if (std::find(g_scenScan.found.begin(), g_scenScan.found.end(), g_scenScan.activeRealIdx) == g_scenScan.found.end()) {
                        g_scenScan.found.push_back(g_scenScan.activeRealIdx);
                    }
                }
                {
                    E::ScriptCtxGuard ctx;
                    N::PED::CLEAR_PED_TASKS_IMMEDIATELY(ped);
                }
                g_scenScan.activeRealIdx = -1;
                g_scenScan.activeScHash = 0u;
            }
        } else if (g_scenScan.curPos < static_cast<int>(g_scenScan.candidates.size())) {
            int realIdx = g_scenScan.candidates[g_scenScan.curPos++];
            uint32_t scHash = 0u;
            std::string scName;
            if (meta_tuning::getSelectedScenario(realIdx, scHash, scName) && scHash != 0u) {
                Ped ped(target->ent);
                N::ENTITY::FREEZE_ENTITY_POSITION(ped, false);
                {
                    E::ScriptCtxGuard ctx;
                    N::PED::CLEAR_PED_TASKS_IMMEDIATELY(ped);
                    if (ctx.active()) {
                        N::PED::TASK_START_SCENARIO_IN_PLACE(ped, scHash, -1, false);
                    }
                }
                g_scenScan.activeRealIdx = realIdx;
                g_scenScan.activeScHash  = scHash;
                g_scenScan.waitTicks     = 3; // Wait 3 ticks (~48ms) for RAGE task tree to accept or reject!
            }
        } else {
            // Scan complete — merge verified results into hash32 cache & restore actor freeze state!
            auto& cached = g_actorScenCache[g_scenScan.hash32];
            for (int ri : g_scenScan.found) {
                if (std::find(cached.begin(), cached.end(), ri) == cached.end()) cached.push_back(ri);
            }
            if (g_scenScan.wasFrozen) {
                target->frozen = true;
                N::ENTITY::FREEZE_ENTITY_POSITION(target->ent, true);
            }
            g_lastScenListHash = 0xFFFFFFFFu;
            syncActorScenarioLabelsLocked(g_scenScan.hash32, s.sceneScenSearch);
            s.sceneActorScenIdx = 0;
            g_scenScan.active = false;
            pushToast("Scenario Scan: " + std::to_string(g_scenScan.found.size()) + "/" +
                      std::to_string(g_scenScan.candidates.size()) + " compatible on " + g_scenScan.label + "!");
        }
    }

    // 3. Drive anchored PTFX Pyro Emitters (kind == 4)
    constexpr int kOsCnt = (int)(sizeof(data::kPtfxOneShots) / sizeof(data::kPtfxOneShots[0]));
    for (auto& it : g_items) {
        if (it.kind == 4) {
            const auto& os = data::kPtfxOneShots[std::clamp(it.fxPresetIdx, 0, kOsCnt - 1)];
            X::requestNamedPtfxAsset(os.assetHash);
            it.fxAccum += dt;
            if (it.fxAccum >= std::max(0.15f, it.fxPulseSec)) {
                it.fxAccum = 0.0f;
                ptfx_spooner::triggerBurstAtCoord(os.assetHash, os.effectHash, it.stagedPos, it.fxScale, 1, 0.0f);
            }
        }
    }

    // 4. Studio Slow-Mo Preview (yield cleanly if user sets it back to 1.0x)
    if (std::fabs(s.sceneSlowMo - 1.0f) > 0.02f) {
        N::WORLD::SET_TIME_SCALE(std::clamp(s.sceneSlowMo, 0.1f, 1.0f));
        g_prevSlowMo = s.sceneSlowMo;
    } else if (std::fabs(g_prevSlowMo - 1.0f) > 0.02f) {
        N::WORLD::SET_TIME_SCALE(s.worldTimeScale);
        g_prevSlowMo = 1.0f;
    }
    static bool s_prevWeatherLock = false;
    if (s.sceneWeatherLock) {
        N::WEATHER::SET_WEATHER_LOCK(true);
        s_prevWeatherLock = true;
    } else if (s_prevWeatherLock) {
        N::WEATHER::SET_WEATHER_LOCK(false);
        s_prevWeatherLock = false;
    }

    // 5. Studio FreeCam (KB + Full XInput Controller + Quick-Place / Select / Freeze shortcuts!)
    if (s.sceneStudioCam) {
        if (!g_prevStudioCam) {
            g_savedPlayerPos = pPos;
            g_hasSavedPlayerPos = true;
            g_studioCamPos = N::CAMERA::GET_GAMEPLAY_CAM_COORD();
            if (vLenSq(g_studioCamPos) < 0.01f) g_studioCamPos = Vec3{ pPos.x, pPos.y, pPos.z + 2.5f };
            N::ENTITY::FREEZE_ENTITY_POSITION(playerPed, true);
            g_prevStudioCam = true;
        }

        // Smooth camera bookmark glide if active
        if (g_camGliding) {
            float lerp = std::min(1.0f, dt * 8.0f);
            g_studioCamPos.x += (g_camGlideTarget.x - g_studioCamPos.x) * lerp;
            g_studioCamPos.y += (g_camGlideTarget.y - g_studioCamPos.y) * lerp;
            g_studioCamPos.z += (g_camGlideTarget.z - g_studioCamPos.z) * lerp;
            N::CAMERA::REQUEST_CAM_AIM(g_camGlideYaw, g_camGlidePitch, 0.25f, false);
            if (vLen(vSub(g_camGlideTarget, g_studioCamPos)) < 0.15f || ++g_camGlideTicks > 90) {
                g_studioCamPos = g_camGlideTarget;
                g_camGliding = false;
            }
        } else {
            Vec3 fwd = camForwardRad();
            Vec3 right{ fwd.y, -fwd.x, 0.0f };
            float rLen = std::sqrt(right.x * right.x + right.y * right.y);
            if (rLen > 0.001f) { right.x /= rLen; right.y /= rLen; }

            const bool padFly = pad.connected && !menuOpen;
            const bool boost  = ((GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0) ||
                                (padFly && (pad.held(E::gamepad::kLeftThumb) || pad.held(E::gamepad::kBtnA)));
            const bool slow   = ((GetAsyncKeyState(VK_MENU) & 0x8000) != 0) ||
                                (padFly && pad.held(E::gamepad::kLeftShoulder));
            float step = s.sceneStudioCamSpeed * 0.04f * (boost ? 2.5f : (slow ? 0.25f : 1.0f));

            float mFwd = 0.0f, mRight = 0.0f, mUp = 0.0f;
            if (!menuOpen) {
                if (GetAsyncKeyState('W') & 0x8000) mFwd += 1.0f;
                if (GetAsyncKeyState('S') & 0x8000) mFwd -= 1.0f;
                if (GetAsyncKeyState('D') & 0x8000) mRight += 1.0f;
                if (GetAsyncKeyState('A') & 0x8000) mRight -= 1.0f;
                if (GetAsyncKeyState(VK_SPACE) & 0x8000)   mUp += 1.0f;
                if (GetAsyncKeyState(VK_CONTROL) & 0x8000) mUp -= 1.0f;
            }
            if (padFly) {
                mFwd   += pad.ly;
                mRight += pad.lx;
                mUp    += (pad.rt - pad.lt);
            }
            mFwd   = std::clamp(mFwd,   -1.0f, 1.0f);
            mRight = std::clamp(mRight, -1.0f, 1.0f);
            mUp    = std::clamp(mUp,    -1.0f, 1.0f);

            g_studioCamPos.x += (fwd.x * mFwd + right.x * mRight) * step;
            g_studioCamPos.y += (fwd.y * mFwd + right.y * mRight) * step;
            g_studioCamPos.z += (fwd.z * mFwd + mUp) * step;

            // Studio Quick Controls when menu is closed!
            if (!menuOpen) {
                bool keyE = (GetAsyncKeyState('E') & 0x8000) != 0;
                bool keyF = (GetAsyncKeyState('F') & 0x8000) != 0;
                bool keyG = (GetAsyncKeyState('G') & 0x8000) != 0;

                // Quick-Place at 3D Reticle: Controller X or Key E
                if ((padFly && pad.pressed(E::gamepad::kBtnX)) || (keyE && !g_prevKeyE)) {
                    quickPlaceCurrentAsset(s, g_studioCamPos, pHeading);
                }
                // Toggle Freeze/Live: Controller Y or Key F
                if ((padFly && pad.pressed(E::gamepad::kBtnY)) || (keyF && !g_prevKeyF)) {
                    toggleFreezeScene(s, playerPed);
                }
                // Select under crosshair: Controller R3 or Key G
                if ((padFly && pad.pressed(E::gamepad::kRightThumb)) || (keyG && !g_prevKeyG)) {
                    selectSceneEntityNearCrosshair(s);
                }
                // D-Pad (when RB is NOT held, so RB+Left still toggles menu!): rotate heading & adjust distance
                if (padFly && !pad.held(E::gamepad::kRightShoulder)) {
                    if (g_studioPad.navLeft())  s.scenePlaceHeading = std::fmod(s.scenePlaceHeading - 15.0f + 360.0f, 360.0f);
                    if (g_studioPad.navRight()) s.scenePlaceHeading = std::fmod(s.scenePlaceHeading + 15.0f, 360.0f);
                    if (g_studioPad.navUp())    s.sceneReticleDist = std::min(60.0f, s.sceneReticleDist + 2.0f);
                    if (g_studioPad.navDown())  s.sceneReticleDist = std::max(3.0f,  s.sceneReticleDist - 2.0f);
                }
                g_prevKeyE = keyE; g_prevKeyF = keyF; g_prevKeyG = keyG;
            }
        }

        N::STREAMING::SET_FOCUS_POS_AND_VEL(g_studioCamPos, Vec3{ 0.0f, 0.0f, 0.0f });
        N::ENTITY::SET_ENTITY_VISIBLE(playerPed, false);
        N::ENTITY::SET_ENTITY_COMPLETELY_DISABLE_COLLISION(playerPed, false, false);
        N::ENTITY::SET_ENTITY_COORDS_NO_OFFSET(playerPed, g_studioCamPos);
    } else if (g_prevStudioCam) {
        N::STREAMING::CLEAR_FOCUS();
        N::ENTITY::FREEZE_ENTITY_POSITION(playerPed, false);
        if (!s.invisiblePlayer && !s.freeCamEnabled) N::ENTITY::SET_ENTITY_VISIBLE(playerPed, true);
        if (!s.noCollisionPlayer && !s.freeCamEnabled) N::ENTITY::SET_ENTITY_COMPLETELY_DISABLE_COLLISION(playerPed, true, true);
        if (g_hasSavedPlayerPos) {
            N::ENTITY::SET_ENTITY_COORDS(playerPed, snapToGround(g_savedPlayerPos));
        }
        g_camGliding = false;
        g_prevStudioCam = false;
    }

    // 6. Live Selected Item Transform (Ultra-Fine XYZ Offset Bars + Pitch/Roll/Yaw + Blueprint Bone/Col Sync!)
    syncSelectedToUiState(s);
    if (SceneItem* sel = getSelectedItem(s)) {
        bool posDirty = std::fabs(s.sceneEditOffX - g_lastEditOffX) > 0.0005f ||
                        std::fabs(s.sceneEditOffY - g_lastEditOffY) > 0.0005f ||
                        std::fabs(s.sceneEditOffZ - g_lastEditOffZ) > 0.0005f;
        bool rotDirty = std::fabs(s.sceneEditPitch - g_lastEditPitch) > 0.02f ||
                        std::fabs(s.sceneEditRoll  - g_lastEditRoll)  > 0.02f ||
                        std::fabs(s.sceneEditYaw   - g_lastEditYaw)   > 0.02f;
        bool flgDirty = (s.sceneEditFrozen != g_lastEditFrozen) || (s.sceneEditInvincible != g_lastEditInvinc);
        bool bpAttachDirty = (sel->parentUid > 0) &&
                             ((s.sceneEditAttachBoneIdx != g_lastEditAttachBone) ||
                              (s.sceneEditAttachCol != g_lastEditAttachCol));
        bool uniScaleDirty = (sel->kind != 4 && !sel->fragBroken) && (std::fabs(s.sceneEditScale - g_lastEditScale) > 0.005f);
        bool xyScaleDirty  = (sel->kind != 4 && !sel->fragBroken) && (std::fabs(s.sceneEditScaleXY - g_lastEditScaleXY) > 0.005f);
        bool zScaleDirty   = (sel->kind != 4 && !sel->fragBroken) && (std::fabs(s.sceneEditScaleZ - g_lastEditScaleZ) > 0.005f);
        bool scaleDirty    = uniScaleDirty || xyScaleDirty || zScaleDirty;
        if (uniScaleDirty) {
            s.sceneEditScale   = std::clamp(s.sceneEditScale, 0.20f, 5.00f);
            s.sceneEditScaleXY = s.sceneEditScale;
            s.sceneEditScaleZ  = s.sceneEditScale;
        } else if (xyScaleDirty || zScaleDirty) {
            s.sceneEditScaleXY = std::clamp(s.sceneEditScaleXY, 0.20f, 5.00f);
            s.sceneEditScaleZ  = std::clamp(s.sceneEditScaleZ,  0.20f, 5.00f);
            s.sceneEditScale   = (s.sceneEditScaleXY + s.sceneEditScaleZ) * 0.5f;
        }
        if (sel->parentUid > 0 && (posDirty || rotDirty || bpAttachDirty)) {
            sel->attachOff       = Vec3{ s.sceneEditOffX, s.sceneEditOffY, s.sceneEditOffZ };
            sel->attachRot       = Vec3{ s.sceneEditPitch, s.sceneEditRoll, s.sceneEditYaw };
            sel->attachBoneIdx   = std::clamp(s.sceneEditAttachBoneIdx, 0, 6);
            sel->attachCollision = s.sceneEditAttachCol;
        }
        if (posDirty || rotDirty || flgDirty || scaleDirty || bpAttachDirty) {
            if (posDirty || rotDirty || scaleDirty) pushUndoSnapshot(*sel);
            if (sel->parentUid == 0) {
                if (posDirty) {
                    sel->stagedPos = Vec3{
                        sel->anchorPos.x + s.sceneEditOffX,
                        sel->anchorPos.y + s.sceneEditOffY,
                        sel->anchorPos.z + s.sceneEditOffZ
                    };
                }
                sel->stagedRot = Vec3{ s.sceneEditPitch, s.sceneEditRoll, s.sceneEditYaw };
            }
            sel->frozen = s.sceneEditFrozen;
            sel->invincible = s.sceneEditInvincible;
            if (scaleDirty) {
                sel->scaleXY = s.sceneEditScaleXY;
                sel->scaleZ  = s.sceneEditScaleZ;
            }
            if (sel->kind != 4 && !sel->spawnPending && sel->settleTicks == 0 && sel->ent.valid() && N::ENTITY::DOES_ENTITY_EXIST(sel->ent)) {
                if (posDirty || rotDirty || bpAttachDirty) {
                    // Always re-apply rotation alongside position so RAGE keeps Pitch/Roll/Yaw exact!
                    applyEntityTransform(*sel, posDirty || bpAttachDirty, true);
                } else if (scaleDirty && !sel->fragBroken) {
                    E::rage::setEntityScaleNative(sel->ent, sel->scaleXY, sel->scaleZ, (sel->kind == 1 || sel->kind == 2));
                }
                if (flgDirty) {
                    if (sel->parentUid == 0) N::ENTITY::FREEZE_ENTITY_POSITION(sel->ent, sel->frozen);
                    N::ENTITY::SET_ENTITY_INVINCIBLE(sel->ent, sel->invincible);
                }
            }
            g_lastEditOffX  = s.sceneEditOffX;
            g_lastEditOffY  = s.sceneEditOffY;
            g_lastEditOffZ  = s.sceneEditOffZ;
            g_lastEditPitch = s.sceneEditPitch;
            g_lastEditRoll  = s.sceneEditRoll;
            g_lastEditYaw   = s.sceneEditYaw;
            g_lastEditFrozen = s.sceneEditFrozen;
            g_lastEditInvinc = s.sceneEditInvincible;
            g_lastEditScale   = s.sceneEditScale;
            g_lastEditScaleXY = s.sceneEditScaleXY;
            g_lastEditScaleZ  = s.sceneEditScaleZ;
            g_lastEditAttachBone = s.sceneEditAttachBoneIdx;
            g_lastEditAttachCol  = s.sceneEditAttachCol;
            if (flgDirty || bpAttachDirty) rebuildOutlinerLocked();
        }
        if (sel->kind != 4 && !sel->spawnPending && sel->settleTicks == 0 && sel->ent.valid() && N::ENTITY::DOES_ENTITY_EXIST(sel->ent)) {
            auto capIt = g_assetCapCache.find(sel->hash32);
            if (capIt != g_assetCapCache.end()) {
                const uint32_t caps = capIt->second.capMask;
                const int maxTint = std::max(1, capIt->second.maxTint);
                bool visDirty  = (s.sceneEditVisible   != g_lastEditVisible);
                bool colDirty  = (s.sceneEditCollision != g_lastEditCollision);
                bool dynDirty  = (s.sceneEditDynamic   != g_lastEditDynamic);
                bool grvDirty  = (s.sceneEditGravity   != g_lastEditGravity);
                bool kckDirty  = (s.sceneEditKickable  != g_lastEditKickable);
                bool alpDirty  = (std::fabs(s.sceneEditAlpha     - g_lastEditAlpha)   > 0.5f);
                bool tntDirty  = (std::fabs(s.sceneEditTintIdx   - g_lastEditTintIdx) > 0.5f);
                bool brnDirty  = (std::fabs(s.sceneEditBurnLevel - g_lastEditBurn)    > 0.02f);
                bool mflDirty  = (std::fabs(s.sceneEditMatFill    - g_lastEditMatFill)    > 0.02f);
                bool lodDirty  = (std::fabs(s.sceneEditLodDist    - g_lastEditLod)        > 4.0f);
                bool bscDirty  = (std::fabs(s.sceneEditBreakScale - g_lastEditBreakScale) > 0.04f);
                bool drtDirty  = (std::fabs(s.sceneEditVehDirt    - g_lastEditVehDirt)    > 0.02f);
                bool livDirty  = (std::fabs(s.sceneEditVehLivery  - g_lastEditVehLivery)  > 0.5f);

                if (visDirty && (caps & (1u << 0))) {
                    sel->visible = s.sceneEditVisible;
                    N::ENTITY::SET_ENTITY_VISIBLE(sel->ent, sel->visible);
                }
                if (alpDirty && (caps & (1u << 0))) {
                    sel->alpha = std::clamp(static_cast<int>(std::round(s.sceneEditAlpha)), 0, 255);
                    if (sel->alpha >= 254) X::resetEntityAlpha(sel->ent);
                    else                   X::setEntityAlpha(sel->ent, sel->alpha, false);
                }
                if (tntDirty && (caps & (1u << 1)) && sel->kind == 3) {
                    sel->tintIdx = std::clamp(static_cast<int>(std::round(s.sceneEditTintIdx)), 0, maxTint - 1);
                    s.sceneEditTintIdx = static_cast<float>(sel->tintIdx);
                    X::setObjectTintIndex(sel->ent, sel->tintIdx);
                }
                if (brnDirty && (caps & (1u << 4)) && sel->kind == 3) {
                    sel->burnLevel = std::clamp(s.sceneEditBurnLevel, 0.0f, 1.0f);
                    X::setObjectBurnLevel(sel->ent, sel->burnLevel, true);
                }
                if (mflDirty && (caps & (1u << 5))) {
                    sel->matFill = std::clamp(s.sceneEditMatFill, 0.0f, 1.0f);
                    X::setMaterialFillLevel(sel->ent, 0, 0, sel->matFill);
                }
                if (colDirty && (caps & (1u << 3))) {
                    sel->collision = s.sceneEditCollision;
                    X::setEntityCollision(sel->ent, sel->collision, true, false);
                }
                if (dynDirty && (caps & (1u << 3))) {
                    sel->dynamicPhys = s.sceneEditDynamic;
                    if (sel->dynamicPhys && sel->frozen) {
                        sel->frozen = false;
                        s.sceneEditFrozen = false;
                        g_lastEditFrozen = false;
                        N::ENTITY::FREEZE_ENTITY_POSITION(sel->ent, false);
                    }
                    X::setEntityDynamic(sel->ent, sel->dynamicPhys);
                }
                if (grvDirty && (caps & (1u << 3))) {
                    sel->gravity = s.sceneEditGravity;
                    X::setEntityHasGravity(sel->ent, sel->gravity);
                }
                if (kckDirty && (caps & (1u << 3)) && sel->kind == 3) {
                    sel->kickable = s.sceneEditKickable;
                    X::setObjectKickable(sel->ent, sel->kickable);
                }
                if (lodDirty) {
                    sel->lodDist = std::clamp(static_cast<int>(std::round(s.sceneEditLodDist)), 50, 2000);
                    X::setEntityLodDist(sel->ent, sel->lodDist);
                }
                if (bscDirty && sel->kind == 3 && (caps & (1u << 2))) {
                    sel->breakScale = std::clamp(s.sceneEditBreakScale, 0.20f, 5.00f);
                    X::setObjectBreakScale(sel->ent, sel->breakScale);
                }
                if (drtDirty && sel->kind == 0) {
                    sel->vehDirt = std::clamp(s.sceneEditVehDirt, 0.0f, 1.0f);
                    N::VEHICLE::SET_VEHICLE_DIRT_LEVEL(Vehicle(sel->ent), sel->vehDirt);
                }
                if (livDirty && sel->kind == 0) {
                    sel->vehLivery = std::clamp(static_cast<int>(std::round(s.sceneEditVehLivery)), 0, 24);
                    s.sceneEditVehLivery = static_cast<float>(sel->vehLivery);
                    E::rage::vehSetLiveryByte(ShviGuid{ sel->ent.lo, sel->ent.hi }, sel->vehLivery);
                }

                g_lastEditVisible    = s.sceneEditVisible;
                g_lastEditCollision  = s.sceneEditCollision;
                g_lastEditDynamic    = s.sceneEditDynamic;
                g_lastEditGravity    = s.sceneEditGravity;
                g_lastEditKickable   = s.sceneEditKickable;
                g_lastEditAlpha      = s.sceneEditAlpha;
                g_lastEditTintIdx    = s.sceneEditTintIdx;
                g_lastEditBurn       = s.sceneEditBurnLevel;
                g_lastEditMatFill    = s.sceneEditMatFill;
                g_lastEditLod        = s.sceneEditLodDist;
                g_lastEditBreakScale = s.sceneEditBreakScale;
                g_lastEditVehDirt    = s.sceneEditVehDirt;
                g_lastEditVehLivery  = s.sceneEditVehLivery;
            }
        }
        if (sel->kind == 4) {
            bool fxDirty = (s.sceneEditFxPresetIdx != g_lastEditFxPreset) ||
                           (std::fabs(s.sceneEditFxScale - g_lastEditFxScale) > 0.05f) ||
                           (std::fabs(s.sceneEditFxPulse - g_lastEditFxPulse) > 0.02f);
            if (fxDirty) {
                constexpr int kOsCnt2 = (int)(sizeof(data::kPtfxOneShots) / sizeof(data::kPtfxOneShots[0]));
                sel->fxPresetIdx = std::clamp(s.sceneEditFxPresetIdx, 0, kOsCnt2 - 1);
                sel->fxScale     = std::clamp(s.sceneEditFxScale, 0.1f, 25.0f);
                sel->fxPulseSec  = std::clamp(s.sceneEditFxPulse, 0.15f, 3.0f);
                sel->label       = data::kPtfxOneShots[sel->fxPresetIdx].label;
                g_lastEditFxPreset = s.sceneEditFxPresetIdx;
                g_lastEditFxScale  = s.sceneEditFxScale;
                g_lastEditFxPulse  = s.sceneEditFxPulse;
                rebuildOutlinerLocked();
            }
        }
    }

    // 7. Outliner Blueprint Drag-and-Drop Bridge + Cached Tree-Grouped Outliner + 3D Gizmo
    if (s.sceneBpDragPending) {
        s.sceneBpDragPending = false;
        int srcUid = s.sceneBpDragSrcUid;
        int dstUid = s.sceneBpDragDstUid;
        s.sceneBpDragSrcUid = 0;
        s.sceneBpDragDstUid = 0;
        if (srcUid > 0) {
            if (dstUid == 0) {
                if (SceneItem* src = findItemByUid(srcUid)) {
                    if (detachItemClean(*src, &s)) {
                        rebuildOutlinerLocked();
                        pushToast("Blueprint: Detached " + src->label + " to World Root");
                    }
                }
            } else if (srcUid != dstUid) {
                std::string msg;
                attachItemToParent(srcUid, dstUid, s, msg, false);
                pushToast(msg);
            }
        }
    }

    const bool showStudioOverlay = s.sceneWorkspaceOpen || s.sceneStudioCam || !g_items.empty() || spawner::getSceneSpawnQueueCount() > 0;
    snap.sceneActive = showStudioOverlay;
    snap.sceneFrozen = s.sceneFrozen;
    snap.sceneStudioCam = s.sceneStudioCam;
    snap.scenePendingSpawns = spawner::getSceneSpawnQueueCount();

    Vec3 camPosNow = N::CAMERA::GET_GAMEPLAY_CAM_COORD();
    if (vLenSq(camPosNow) < 0.01f) camPosNow = pPos;

    // Performance Optimization: Refresh Outliner distances & tree grouping every 4 ticks (or immediately on dirty!)
    const bool refreshOutlinerNow = g_outlinerSnapDirty || (++g_outlinerRefreshTick >= 4) ||
                                    (g_cachedOutlinerRows.size() != g_items.size());
    if (refreshOutlinerNow) {
        g_outlinerSnapDirty = false;
        g_outlinerRefreshTick = 0;
        static const char* kRoleShort[8] = { "Guard","Patrol","AtkPly","A vs B","Flee","Follow","Drive","Dance" };
        int nAct = 0, nVeh = 0, nPrp = 0, nFx = 0;
        g_cachedOutlinerRows.clear();
        g_cachedOutlinerRows.reserve(g_items.size());

        auto makeRow = [&](int realIdx) -> SceneOutlinerRow {
            const auto& it = g_items[realIdx];
            SceneOutlinerRow row{};
            row.uid = it.uid;
            row.parentUid = it.parentUid;
            row.realItemIdx = realIdx;
            row.kind = it.kind;
            row.frozen = it.frozen;
            row.invincible = it.invincible;
            row.pending = it.spawnPending;
            row.isBpRoot = it.isBlueprintRoot;
            row.bpChildCount = countBlueprintChildren(it.uid);
            row.attachBoneIdx = it.attachBoneIdx;
            Vec3 ip = (it.kind != 4 && it.ent.valid() && N::ENTITY::DOES_ENTITY_EXIST(it.ent))
                    ? N::ENTITY::GET_ENTITY_COORDS(it.ent, true) : it.stagedPos;
            row.dist = vLen(vSub(ip, camPosNow));
            std::snprintf(row.label, sizeof(row.label), "%s", it.label.c_str());
            if (it.kind == 1 || it.kind == 2) {
                std::snprintf(row.roleTag, sizeof(row.roleTag), "%s", kRoleShort[std::clamp(it.roleIdx, 0, 7)]);
            } else if (it.kind == 4) {
                std::snprintf(row.roleTag, sizeof(row.roleTag), "%.1fx/%.1fs", it.fxScale, it.fxPulseSec);
            }
            return row;
        };

        std::vector<uint8_t> emitted(g_items.size(), 0);
        for (int i = 0; i < (int)g_items.size(); ++i) {
            const auto& it = g_items[i];
            if (it.kind == 0) ++nVeh;
            else if (it.kind == 1 || it.kind == 2) ++nAct;
            else if (it.kind == 3) ++nPrp;
            else ++nFx;
        }
        // Emit roots first, immediately followed by their direct Blueprint children (true UE5 hierarchy tree!)
        for (int i = 0; i < (int)g_items.size(); ++i) {
            if (emitted[i] || g_items[i].parentUid > 0) continue;
            emitted[i] = 1;
            int rootUid = g_items[i].uid;
            g_cachedOutlinerRows.push_back(makeRow(i));
            for (int c = 0; c < (int)g_items.size(); ++c) {
                if (!emitted[c] && g_items[c].parentUid == rootUid) {
                    emitted[c] = 1;
                    g_cachedOutlinerRows.push_back(makeRow(c));
                }
            }
        }
        // Fallback: emit any nested grandchildren / orphans so nothing is ever hidden
        for (int i = 0; i < (int)g_items.size(); ++i) {
            if (!emitted[i]) {
                emitted[i] = 1;
                g_cachedOutlinerRows.push_back(makeRow(i));
            }
        }
        g_cachedCounts[0] = nVeh;
        g_cachedCounts[1] = nAct;
        g_cachedCounts[2] = nPrp;
        g_cachedCounts[3] = nFx;
    }
    snap.sceneOutliner   = g_cachedOutlinerRows;
    snap.sceneVehCount   = g_cachedCounts[0];
    snap.sceneActorCount = g_cachedCounts[1];
    snap.scenePropCount  = g_cachedCounts[2];
    snap.sceneFxCount    = g_cachedCounts[3];
    snap.sceneUndoCount  = static_cast<int>(g_undoStack.size());
    snap.sceneRedoCount  = static_cast<int>(g_redoStack.size());
    snap.sceneSeqKeyframeCount = static_cast<int>(g_seqKeyframes.size());
    snap.sceneSeqPlaying = g_seqPlaying;
    snap.sceneSeqPlayTime = g_seqPlayTime;
    snap.sceneSeqTotalDur = (g_seqKeyframes.size() >= 2)
        ? static_cast<float>(g_seqKeyframes.size() - 1) * static_cast<float>(std::clamp(s.sceneSeqDurPerKf, 1, 20))
        : 0.0f;

    // Scene Studio 2.0: Catmull-Rom Camera Spline Sequencer Playback
    if (g_seqPlaying && s.sceneStudioCam && g_seqKeyframes.size() >= 2) {
        float segDur = static_cast<float>(std::clamp(s.sceneSeqDurPerKf, 1, 20));
        float totalDur = segDur * static_cast<float>(g_seqKeyframes.size() - 1);
        g_seqPlayTime += 0.0167f;
        if (g_seqPlayTime >= totalDur) {
            if (s.sceneSeqLoop) g_seqPlayTime = std::fmod(g_seqPlayTime, std::max(0.1f, totalDur));
            else { g_seqPlayTime = totalDur; g_seqPlaying = false; }
        }
        Vec3 spPos{}; float spYaw = 0.0f, spPitch = 0.0f;
        if (evalSeqSpline(g_seqPlayTime, segDur, spPos, spYaw, spPitch)) {
            g_studioCamPos = spPos;
            N::STREAMING::SET_FOCUS_POS_AND_VEL(spPos, Vec3{ 0, 0, 0 });
            N::CAMERA::REQUEST_CAM_AIM(spYaw, spPitch, 1.0f, false);
        }
    }

    // Scene Studio 2.0: Consume interactive mouse 3D Gizmo Drag deltas
    if (SceneItem* dragSel = getSelectedItem(s)) {
        if (std::fabs(s.sceneDragDeltaX) > 0.0001f || std::fabs(s.sceneDragDeltaY) > 0.0001f ||
            std::fabs(s.sceneDragDeltaZ) > 0.0001f || std::fabs(s.sceneDragRotYaw) > 0.001f) {
            pushUndoSnapshot(*dragSel);
            Vec3 delta{ s.sceneDragDeltaX, s.sceneDragDeltaY, s.sceneDragDeltaZ };
            if (s.sceneLocalSpace) {
                float yr = dragSel->stagedRot.z * kDeg2Rad;
                float cy = std::cos(yr), sy = std::sin(yr);
                Vec3 localD{ delta.x * cy - delta.y * sy, delta.x * sy + delta.y * cy, delta.z };
                delta = localD;
            }
            if (dragSel->parentUid > 0) {
                dragSel->attachOff = vAdd(dragSel->attachOff, delta);
                dragSel->attachRot.z = std::fmod(dragSel->attachRot.z + s.sceneDragRotYaw + 360.0f, 360.0f);
                s.sceneEditOffX = std::clamp(dragSel->attachOff.x, -20.0f, 20.0f);
                s.sceneEditOffY = std::clamp(dragSel->attachOff.y, -20.0f, 20.0f);
                s.sceneEditOffZ = std::clamp(dragSel->attachOff.z, -10.0f, 25.0f);
                s.sceneEditYaw  = dragSel->attachRot.z;
            } else {
                dragSel->stagedPos = vAdd(dragSel->stagedPos, delta);
                dragSel->anchorPos = vAdd(dragSel->anchorPos, delta);
                dragSel->stagedRot.z = std::fmod(dragSel->stagedRot.z + s.sceneDragRotYaw + 360.0f, 360.0f);
                s.sceneEditYaw = dragSel->stagedRot.z;
            }
            applyEntityTransform(*dragSel, true, true);
            g_lastEditOffX = s.sceneEditOffX; g_lastEditOffY = s.sceneEditOffY; g_lastEditOffZ = s.sceneEditOffZ;
            g_lastEditYaw = s.sceneEditYaw;
            s.sceneDragDeltaX = s.sceneDragDeltaY = s.sceneDragDeltaZ = s.sceneDragRotYaw = 0.0f;
        }
    }

    // Scene Studio 2.0: Consume Viewport Click-to-Select (projects every placed entity to screen)
    if (s.sceneViewportClickPending) {
        s.sceneViewportClickPending = false;
        float vpClick[16]{};
        if (shviGetRenderViewProj(vpClick) && !g_items.empty()) {
            int bestIdx = -1;
            float bestD2 = 0.065f * 0.065f; // ~6.5% screen radius
            for (int i = 0; i < static_cast<int>(g_items.size()); ++i) {
                const auto& it = g_items[i];
                Vec3 ip = (it.kind != 4 && it.ent.valid() && N::ENTITY::DOES_ENTITY_EXIST(it.ent))
                        ? N::ENTITY::GET_ENTITY_COORDS(it.ent, true) : it.stagedPos;
                float sx = 0.0f, sy = 0.0f;
                if (worldToScreenNorm(vpClick, ip, sx, sy)) {
                    float dx = sx - s.sceneViewportClickNX;
                    float dy = sy - s.sceneViewportClickNY;
                    float d2 = dx * dx + dy * dy;
                    if (d2 < bestD2) { bestD2 = d2; bestIdx = i; }
                }
            }
            if (bestIdx >= 0) {
                bool changed = (bestIdx != s.sceneSelectedIdx);
                s.sceneSelectedIdx = bestIdx;
                if (changed) {
                    g_lastSelectedUid = -1;
                    syncSelectedToUiState(s);
                    pushToast("Selected: " + g_items[bestIdx].label);
                }
            }
        }
    }

    uint8_t bmMask = 0;
    for (int i = 0; i < 6; ++i) if (g_camSlots[i].valid) bmMask |= (uint8_t)(1u << i);
    snap.sceneCamBookmarksMask = bmMask;
    std::snprintf(snap.sceneName, sizeof(snap.sceneName), "%s", g_sceneName.c_str());

    snap.sceneActiveBpRootUid = g_activeBpRootUid;
    if (g_activeBpRootUid > 0) {
        if (const SceneItem* bp = findItemByUid(g_activeBpRootUid)) {
            std::snprintf(snap.sceneActiveBpLabel, sizeof(snap.sceneActiveBpLabel), "%s", bp->label.c_str());
        } else {
            g_activeBpRootUid = 0;
            snap.sceneActiveBpRootUid = 0;
            std::snprintf(snap.sceneActiveBpLabel, sizeof(snap.sceneActiveBpLabel), "None");
        }
    } else {
        std::snprintf(snap.sceneActiveBpLabel, sizeof(snap.sceneActiveBpLabel), "None");
    }

    SceneItem* selItem = getSelectedItem(s);
    if (selItem) {
        snap.sceneSelKind = selItem->kind;
        snap.sceneSelIsBpRoot = selItem->isBlueprintRoot;
        snap.sceneSelParentUid = selItem->parentUid;
        snap.sceneSelBpChildCount = countBlueprintChildren(selItem->uid);
        std::snprintf(snap.sceneSelSummary, sizeof(snap.sceneSelSummary), "%s%s",
            selItem->label.c_str(), selItem->frozen ? " [FRZ]" : " [LIVE]");
        if (selItem->parentUid > 0) {
            if (const SceneItem* par = findItemByUid(selItem->parentUid)) {
                std::snprintf(snap.sceneSelParentLabel, sizeof(snap.sceneSelParentLabel), "BP Child -> %s", par->label.c_str());
            } else {
                std::snprintf(snap.sceneSelParentLabel, sizeof(snap.sceneSelParentLabel), "BP Child #%d", selItem->parentUid);
            }
        } else if (selItem->isBlueprintRoot) {
            std::snprintf(snap.sceneSelParentLabel, sizeof(snap.sceneSelParentLabel), "BP HEAD (%d attached)", snap.sceneSelBpChildCount);
        } else {
            std::snprintf(snap.sceneSelParentLabel, sizeof(snap.sceneSelParentLabel), "None (World Root)");
        }
        if (const auto* objInfo = shades::sdata::findObjectByHash(selItem->hash32)) {
            std::snprintf(snap.sceneSelBBoxInfo, sizeof(snap.sceneSelBBoxInfo), "%.1fx%.1fx%.1fm (LOD %.0fm)",
                objInfo->maxX - objInfo->minX, objInfo->maxY - objInfo->minY, objInfo->maxZ - objInfo->minZ, objInfo->lodDist);
        } else {
            std::snprintf(snap.sceneSelBBoxInfo, sizeof(snap.sceneSelBBoxInfo), "Standard Bounds");
        }
        // Per-Asset Capability Scanner HUD status (0-cost lookup from hash32 cache!)
        if (selItem->kind != 4) {
            auto capIt = g_assetCapCache.find(selItem->hash32);
            if (capIt != g_assetCapCache.end()) {
                snap.sceneAssetScanned = true;
                snap.sceneAssetCapMask = capIt->second.capMask;
                snap.sceneAssetMaxTint = capIt->second.maxTint;
                std::snprintf(snap.sceneAssetSummary, sizeof(snap.sceneAssetSummary), "%s", capIt->second.summary);
            } else {
                snap.sceneAssetScanned = false;
                snap.sceneAssetCapMask = 0u;
                snap.sceneAssetMaxTint = 16;
                std::snprintf(snap.sceneAssetSummary, sizeof(snap.sceneAssetSummary), "Unscanned — click Scan Asset first");
            }
        } else {
            snap.sceneAssetScanned = false;
            snap.sceneAssetCapMask = 0u;
            std::snprintf(snap.sceneAssetSummary, sizeof(snap.sceneAssetSummary), "PTFX Emitter");
        }
        if (selItem->kind == 1 || selItem->kind == 2) {
            syncActorScenarioLabelsLocked(selItem->hash32, s.sceneScenSearch);
            auto scIt = g_actorScenCache.find(selItem->hash32);
            int vScenCnt = (scIt != g_actorScenCache.end()) ? static_cast<int>(scIt->second.size()) : 0;
            snap.sceneScenValidCount = vScenCnt;
            snap.sceneScenScanning   = (g_scenScan.active && g_scenScan.uid == selItem->uid);
            if (snap.sceneScenScanning) {
                std::snprintf(snap.sceneScenStatus, sizeof(snap.sceneScenStatus), "Scan %d/%zu (%zu OK)",
                    g_scenScan.curPos, g_scenScan.candidates.size(), g_scenScan.found.size());
            } else if (vScenCnt > 0) {
                std::snprintf(snap.sceneScenStatus, sizeof(snap.sceneScenStatus), "%d compatible (cached)", vScenCnt);
            } else {
                std::snprintf(snap.sceneScenStatus, sizeof(snap.sceneScenStatus), "%zu shown (Click Scan)", g_actorScenUiMap.size());
            }
            int ri = resolveActorScenarioRealIdx(s.sceneActorScenIdx);
            if (ri >= 0 && ri < static_cast<int>(meta_tuning::g_scenarioLabels.size())) {
                std::snprintf(snap.sceneScenCurLabel, sizeof(snap.sceneScenCurLabel), "%s", meta_tuning::g_scenarioLabels[ri].c_str());
            } else {
                std::snprintf(snap.sceneScenCurLabel, sizeof(snap.sceneScenCurLabel), "(No match)");
            }
        } else {
            snap.sceneScenValidCount = 0;
            snap.sceneScenScanning   = false;
            snap.sceneScenStatus[0]  = '\0';
            snap.sceneScenCurLabel[0]= '\0';
        }
        if (selItem->kind == 1) {
            syncActorSpeechLabelsLocked(selItem->hash32);
            int validCnt = 0;
            int bankIdx = resolveActorSpeechBankIdx(selItem->hash32, s.sceneActorSpeechIdx, &validCnt);
            snap.sceneSpeechValidCount = validCnt;
            std::snprintf(snap.sceneSpeechCurLabel, sizeof(snap.sceneSpeechCurLabel), "%s", data::kAmbientSpeechLines[bankIdx].label);
            if (g_voiceScan.active && g_voiceScan.uid == selItem->uid) {
                constexpr int kSpCnt = (int)(sizeof(data::kAmbientSpeechLines) / sizeof(data::kAmbientSpeechLines[0]));
                std::snprintf(snap.sceneSpeechStatus, sizeof(snap.sceneSpeechStatus), "Scan %d/%d", g_voiceScan.curIdx, kSpCnt);
            } else if (validCnt > 0) {
                int dispPos = ((s.sceneActorSpeechIdx % validCnt) + validCnt) % validCnt;
                std::snprintf(snap.sceneSpeechStatus, sizeof(snap.sceneSpeechStatus), "%d/%d valid", dispPos + 1, validCnt);
            } else {
                constexpr int kSpCnt = (int)(sizeof(data::kAmbientSpeechLines) / sizeof(data::kAmbientSpeechLines[0]));
                std::snprintf(snap.sceneSpeechStatus, sizeof(snap.sceneSpeechStatus), "Base (%d)", kSpCnt);
            }
        } else {
            snap.sceneSpeechValidCount = 0;
            snap.sceneSpeechCurLabel[0] = '\0';
            snap.sceneSpeechStatus[0] = '\0';
        }
    } else {
        snap.sceneSelKind = -1;
        snap.sceneSelIsBpRoot = false;
        snap.sceneSelParentUid = 0;
        snap.sceneSelBpChildCount = 0;
        std::snprintf(snap.sceneSelSummary, sizeof(snap.sceneSelSummary), "None selected");
        snap.sceneSpeechValidCount = 0;
        snap.sceneSpeechCurLabel[0] = '\0';
        snap.sceneSpeechStatus[0] = '\0';
    }

    snap.sceneReticleValid     = false;
    snap.sceneReticleRingValid = false;
    snap.sceneSelBoxValid      = false;
    snap.sceneGizmoValid       = false;
    snap.sceneFxMarkers.clear();

    if (showStudioOverlay && s.sceneShowReticle) {
        // Poll pending reticle probe
        if (g_reticleProbeHandle != 0) {
            ++g_reticleProbeAge;
            int hit = 0; float hit4[4]{}, norm4[4]{}; Entity hitEnt{};
            int status = N::SHAPETEST::GET_SHAPE_TEST_RESULT(g_reticleProbeHandle, &hit, hit4, norm4, &hitEnt, true);
            if (status == 2) {
                Vec3 camPos = N::CAMERA::GET_GAMEPLAY_CAM_COORD();
                Vec3 hc{ hit4[0], hit4[1], hit4[2] };
                if (hit != 0 && vLenSq(hc) > 0.01f) {
                    g_reticleWorldPos = hc;
                    g_reticleDist = vLen(vSub(hc, camPos));
                } else {
                    Vec3 fwd = camForwardRad();
                    g_reticleWorldPos = snapToGroundSafe(vAdd(camPos, vMul(fwd, s.sceneReticleDist)), pPos.z);
                    g_reticleDist = s.sceneReticleDist;
                }
                g_reticleValid = true;
                g_reticleProbeHandle = 0;
                g_reticleProbeAge = 0;
            } else if (status == 0 || g_reticleProbeAge > 8) {
                g_reticleProbeHandle = 0;
                g_reticleProbeAge = 0;
            }
        }
        if (g_reticleProbeHandle == 0 && (s.sceneStudioCam || s.sceneWorkspaceOpen) && ++g_reticleCastCooldown >= 12) {
            g_reticleCastCooldown = 0;
            Vec3 camPos = N::CAMERA::GET_GAMEPLAY_CAM_COORD();
            Vec3 fwd = camForwardRad();
            if (vLenSq(camPos) > 0.01f) {
                Vec3 startP = vAdd(camPos, vMul(fwd, 1.5f));
                Vec3 endP   = vAdd(camPos, vMul(fwd, std::clamp(s.sceneReticleDist, 3.0f, 60.0f)));
                // Use lightweight async LOS probe with explicit collision mask (world+veh+ped+ragdoll+obj = 31), NEVER synchronous -1!
                g_reticleProbeHandle = N::SHAPETEST::START_SHAPE_TEST_LOS_PROBE(startP, endP, 31, playerPed, 3);
            }
        }

        float vp[16]{};
        if (shviGetRenderViewProj(vp)) {
            // Show 3D Ground Reticle + Heading Arrow whenever Studio Workspace OR Studio FreeCam is active!
            if (g_reticleValid && (s.sceneStudioCam || s.sceneWorkspaceOpen)) {
                float rx = 0.5f, ry = 0.5f;
                if (worldToScreenNorm(vp, g_reticleWorldPos, rx, ry)) {
                    snap.sceneReticleValid = true;
                    snap.sceneReticleSX = rx;
                    snap.sceneReticleSY = ry;
                    snap.sceneReticleDist = g_reticleDist;

                    // Project 8-point 3D ground ring + facing arrow!
                    bool ringOk = true;
                    const float ringR = (s.scenePlaceKindIdx == 0) ? 1.65f : 0.75f;
                    for (int k = 0; k < 8; ++k) {
                        float a = (float)k * (kPi * 2.0f / 8.0f);
                        Vec3 rp{ g_reticleWorldPos.x + std::cos(a) * ringR, g_reticleWorldPos.y + std::sin(a) * ringR, g_reticleWorldPos.z + 0.06f };
                        if (!worldToScreenNorm(vp, rp, snap.sceneReticleRingX[k], snap.sceneReticleRingY[k])) { ringOk = false; break; }
                    }
                    float hRad = s.scenePlaceHeading * kDeg2Rad;
                    Vec3 arrowTip{
                        g_reticleWorldPos.x - std::sin(hRad) * (ringR * 1.65f),
                        g_reticleWorldPos.y + std::cos(hRad) * (ringR * 1.65f),
                        g_reticleWorldPos.z + 0.08f
                    };
                    if (ringOk && worldToScreenNorm(vp, arrowTip, snap.sceneReticleArrowX, snap.sceneReticleArrowY)) {
                        snap.sceneReticleRingValid = true;
                    }
                }
            }

            // Project 3D FX Emitter diamond beacons so placed FX emitters are always visible in Studio!
            for (const auto& it : g_items) {
                if (it.kind != 4) continue;
                float fx = 0.5f, fy = 0.5f;
                if (worldToScreenNorm(vp, it.stagedPos, fx, fy)) {
                    SceneFxMarker fm{};
                    fm.sx = fx; fm.sy = fy;
                    fm.dist = vLen(vSub(it.stagedPos, camPosNow));
                    fm.selected = (selItem && selItem->uid == it.uid);
                    std::snprintf(fm.label, sizeof(fm.label), "%s", it.label.c_str());
                    snap.sceneFxMarkers.push_back(fm);
                }
            }

            // Project Selected Entity Corner Brackets + 3D World-Space XYZ Axis Gizmo!
            if (selItem) {
                Vec3 sp = selItem->stagedPos;
                if (selItem->kind != 4 && selItem->ent.valid() && N::ENTITY::DOES_ENTITY_EXIST(selItem->ent)) {
                    sp = N::ENTITY::GET_ENTITY_COORDS(selItem->ent, true);
                }
                float bx = 0.5f, by = 0.5f;
                if (worldToScreenNorm(vp, sp, bx, by)) {
                    float dist = std::max(3.0f, vLen(vSub(sp, camPosNow)));
                    float bw = std::clamp(1900.0f / dist, 24.0f, 130.0f);
                    float bh = (selItem->kind == 0) ? (bw * 0.72f) : (selItem->kind == 4 ? bw : bw * 1.40f);
                    snap.sceneSelBoxValid = true;
                    snap.sceneSelBoxSX = bx;
                    snap.sceneSelBoxSY = by;
                    snap.sceneSelBoxW  = bw;
                    snap.sceneSelBoxH  = bh;
                    std::snprintf(snap.sceneSelBoxLabel, sizeof(snap.sceneSelBoxLabel), "%s (%.0fm)", selItem->label.c_str(), dist);

                    // Project 3D XYZ axis gizmo handles (World or Entity Local space!)
                    float arm = (selItem->kind == 0) ? 2.2f : 1.25f;
                    Vec3 axX{ arm, 0.0f, 0.0f }, axY{ 0.0f, arm, 0.0f }, axZ{ 0.0f, 0.0f, arm };
                    if (s.sceneLocalSpace) {
                        float yr = selItem->stagedRot.z * kDeg2Rad;
                        float cy = std::cos(yr), sy = std::sin(yr);
                        axX = Vec3{ arm * cy, arm * sy, 0.0f };
                        axY = Vec3{ -arm * sy, arm * cy, 0.0f };
                    }
                    snap.sceneGizmoOX = bx; snap.sceneGizmoOY = by;
                    bool gx = worldToScreenNorm(vp, vAdd(sp, axX), snap.sceneGizmoXX, snap.sceneGizmoXY);
                    bool gy = worldToScreenNorm(vp, vAdd(sp, axY), snap.sceneGizmoYX, snap.sceneGizmoYY);
                    bool gz = worldToScreenNorm(vp, vAdd(sp, axZ), snap.sceneGizmoZX, snap.sceneGizmoZY);
                    snap.sceneGizmoValid = (gx && gy && gz);
                }
            }
        }
    }
}

bool handleAction(ActionId act, ShadesState& s, Ped playerPed, Vehicle veh, Vec3 pPos, float pHeading) {
    (void)veh;
    switch (act) {
        case ActionId::SceneOpenWorkspace:
            s.sceneWorkspaceOpen = true;
            return true;

        case ActionId::SceneQuickPlace:
            quickPlaceCurrentAsset(s, s.sceneStudioCam ? g_studioCamPos : pPos, pHeading);
            return true;

        case ActionId::SceneSelectAimed:
            selectSceneEntityNearCrosshair(s);
            return true;

        case ActionId::SceneToggleFreeze:
            toggleFreezeScene(s, playerPed);
            return true;

        case ActionId::SceneActionTrigger:
            triggerSceneAction(s, playerPed);
            return true;

        case ActionId::SceneTriggerPyroCues:
            triggerAllPyroCues();
            return true;

        case ActionId::SceneResetPositions: {
            int moved = 0;
            for (auto& it : g_items) {
                if (it.kind != 4 && it.ent.valid() && N::ENTITY::DOES_ENTITY_EXIST(it.ent)) {
                    N::ENTITY::FREEZE_ENTITY_POSITION(it.ent, s.sceneFrozen);
                    applyEntityTransform(it, true, true);
                    if (it.kind == 1 || it.kind == 2) N::PED::CLEAR_PED_TASKS(Ped(it.ent));
                    it.frozen = s.sceneFrozen;
                    ++moved;
                }
            }
            g_actionLive = false;
            rebuildOutlinerLocked();
            pushToast("Reset " + std::to_string(moved) + " scene item(s) to staged positions");
            return true;
        }

        case ActionId::SceneClearAll: {
            int n = (int)g_items.size();
            clearEntireScene();
            pushToast("Cleared scene (" + std::to_string(n) + " items removed)");
            return true;
        }

        case ActionId::SceneClearAreaNow: {
            Vec3 c = s.sceneStudioCam ? g_studioCamPos : pPos;
            N::WORLD::CLEAR_AREA(c, 85.0f, true);
            N::WORLD::STOP_FIRE_IN_RANGE(c, 85.0f);
            pushToast("Cleared ambient traffic & debris (85m)");
            return true;
        }

        case ActionId::SceneNudgeXPlus:
        case ActionId::SceneNudgeXMinus:
        case ActionId::SceneNudgeYPlus:
        case ActionId::SceneNudgeYMinus:
        case ActionId::SceneNudgeZPlus:
        case ActionId::SceneNudgeZMinus: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel) { pushToast("Select a scene item first"); return true; }
            pushUndoSnapshot(*sel);
            float st = std::clamp(s.sceneEditPosStep, 0.005f, 5.0f);
            Vec3 d{ 0, 0, 0 };
            if (act == ActionId::SceneNudgeXPlus)  d.x =  st;
            if (act == ActionId::SceneNudgeXMinus) d.x = -st;
            if (act == ActionId::SceneNudgeYPlus)  d.y =  st;
            if (act == ActionId::SceneNudgeYMinus) d.y = -st;
            if (act == ActionId::SceneNudgeZPlus)  d.z =  st;
            if (act == ActionId::SceneNudgeZMinus) d.z = -st;
            if (sel->parentUid > 0) {
                sel->attachOff = vAdd(sel->attachOff, d);
                sel->attachOff.x = std::clamp(sel->attachOff.x, -20.0f, 20.0f);
                sel->attachOff.y = std::clamp(sel->attachOff.y, -20.0f, 20.0f);
                sel->attachOff.z = std::clamp(sel->attachOff.z, -10.0f, 25.0f);
                applyEntityTransform(*sel, true, true);
                s.sceneEditOffX = sel->attachOff.x;
                s.sceneEditOffY = sel->attachOff.y;
                s.sceneEditOffZ = sel->attachOff.z;
            } else {
                if (sel->kind != 4 && sel->ent.valid() && N::ENTITY::DOES_ENTITY_EXIST(sel->ent)) {
                    Vec3 cur = N::ENTITY::GET_ENTITY_COORDS(sel->ent, true);
                    sel->stagedPos = vAdd(cur, d);
                    applyEntityTransform(*sel, true, true);
                } else {
                    sel->stagedPos = vAdd(sel->stagedPos, d);
                }
                s.sceneEditOffX = std::clamp(sel->stagedPos.x - sel->anchorPos.x, -20.0f, 20.0f);
                s.sceneEditOffY = std::clamp(sel->stagedPos.y - sel->anchorPos.y, -20.0f, 20.0f);
                s.sceneEditOffZ = std::clamp(sel->stagedPos.z - sel->anchorPos.z, -10.0f, 25.0f);
            }
            g_lastEditOffX = s.sceneEditOffX; g_lastEditOffY = s.sceneEditOffY; g_lastEditOffZ = s.sceneEditOffZ;
            return true;
        }

        case ActionId::SceneSnapSelectedGround: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel) { pushToast("Select a scene item first"); return true; }
            pushUndoSnapshot(*sel);
            std::string msg;
            lowerEntityToGround(*sel, s, msg);
            pushToast(msg);
            return true;
        }

        case ActionId::SceneCloneSelected: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel) { pushToast("Select a scene item first"); return true; }
            // Copy all fields BEFORE queueSceneItem() because g_items.push_back() can reallocate & invalidate sel!
            const int         selKind   = sel->kind;
            const uint32_t    selHash   = (selKind == 4) ? (uint32_t)sel->fxPresetIdx : sel->hash32;
            const std::string selLabel  = sel->label;
            const Vec3        clonePos  = vAdd(sel->stagedPos, Vec3{ 1.8f, 1.8f, 0.0f });
            const Vec3        selRot    = sel->stagedRot;
            const bool        selFrz    = sel->frozen;
            const bool        selInv    = sel->invincible;
            const int         selKit    = sel->kitIdx;
            const int         selAnim   = sel->animIdx;
            const int         selFac    = sel->factionIdx;
            const int         selRole   = sel->roleIdx;
            const int         selSpeech = sel->speechIdx;
            const float       selFxSc   = sel->fxScale;
            const float       selFxPs   = sel->fxPulseSec;
            const float       selSxy    = sel->scaleXY;
            const float       selSz     = sel->scaleZ;
            int uid = queueSceneItem(selKind, selHash, selLabel, clonePos, selRot, selFrz, selInv,
                                     selKit, selAnim, selFac, selRole, selSpeech);
            if (uid > 0) {
                if (SceneItem* nw = findItemByUid(uid)) {
                    nw->scaleXY = selSxy;
                    nw->scaleZ  = selSz;
                    if (selKind == 4) { nw->fxScale = selFxSc; nw->fxPulseSec = selFxPs; }
                }
                s.sceneSelectedIdx = std::max(0, (int)g_items.size() - 1);
                g_lastSelectedUid = -1;
                pushToast("Cloned: " + selLabel);
            }
            return true;
        }

        case ActionId::SceneDeleteSelected: {
            if (g_items.empty()) { pushToast("Scene is empty"); return true; }
            int idx = std::clamp(s.sceneSelectedIdx, 0, (int)g_items.size() - 1);
            int delUid = g_items[idx].uid;
            std::string nm = g_items[idx].label;
            if (g_voiceScan.active && g_voiceScan.uid == delUid) g_voiceScan.active = false;
            if (g_scenScan.active  && g_scenScan.uid  == delUid) g_scenScan.active  = false;
            if (g_items[idx].spawnPending) {
                spawner::cancelSceneSpawnByTag(delUid);
            }
            if (g_items[idx].kind != 4 && g_items[idx].ent.valid()) {
                deleteEntitySafe(g_items[idx].ent);
            }
            if (g_activeBpRootUid == delUid) g_activeBpRootUid = 0;
            // Detach any children referencing delUid cleanly at their live world coords
            detachAllChildrenOf(delUid);
            g_undoStack.erase(std::remove_if(g_undoStack.begin(), g_undoStack.end(),
                [delUid](const TransformUndoEntry& u) { return u.uid == delUid; }), g_undoStack.end());
            g_redoStack.erase(std::remove_if(g_redoStack.begin(), g_redoStack.end(),
                [delUid](const TransformUndoEntry& u) { return u.uid == delUid; }), g_redoStack.end());
            g_items.erase(g_items.begin() + idx);
            if (!g_items.empty() && s.sceneSelectedIdx >= (int)g_items.size()) {
                s.sceneSelectedIdx = (int)g_items.size() - 1;
            }
            g_lastSelectedUid = -1;
            rebuildOutlinerLocked();
            pushToast("Deleted scene item: " + nm);
            return true;
        }

        case ActionId::SceneTpToSelected: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel) { pushToast("Select a scene item first"); return true; }
            Vec3 tp = sel->stagedPos;
            if (sel->kind != 4 && sel->ent.valid() && N::ENTITY::DOES_ENTITY_EXIST(sel->ent)) {
                tp = N::ENTITY::GET_ENTITY_COORDS(sel->ent, true);
            }
            Vec3 dst = Vec3{ tp.x, tp.y - 3.5f, tp.z + 1.5f };
            if (s.sceneStudioCam) {
                g_studioCamPos = dst;
            } else {
                N::ENTITY::SET_ENTITY_COORDS(playerPed, dst);
            }
            pushToast("Moved to " + sel->label);
            return true;
        }

        case ActionId::SceneApplyActorDirector: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel || (sel->kind != 1 && sel->kind != 2)) {
                pushToast("Select an NPC or Animal in the Outliner first");
                return true;
            }
            sel->kitIdx     = s.sceneActorKitIdx;
            sel->animIdx    = s.sceneActorAnimIdx;
            sel->factionIdx = s.sceneActorFactionIdx;
            sel->roleIdx    = s.sceneActorRoleIdx;
            sel->speechIdx  = s.sceneActorSpeechIdx;
            configureFactionRelationships(playerPed);
            applyActorSetup(*sel, playerPed, !sel->frozen);
            pushToast("Applied Actor Director to " + sel->label);
            return true;
        }

        case ActionId::SceneApplyActorAll: {
            configureFactionRelationships(playerPed);
            int cnt = 0;
            for (auto& it : g_items) {
                if (it.kind == 1 || it.kind == 2) {
                    it.kitIdx     = s.sceneActorKitIdx;
                    it.animIdx    = s.sceneActorAnimIdx;
                    it.factionIdx = s.sceneActorFactionIdx;
                    it.roleIdx    = s.sceneActorRoleIdx;
                    it.speechIdx  = s.sceneActorSpeechIdx;
                    applyActorSetup(it, playerPed, !it.frozen);
                    ++cnt;
                }
            }
            pushToast(cnt > 0 ? ("Applied Director AI to all " + std::to_string(cnt) + " actor(s)") : "No actors in scene");
            return true;
        }

        case ActionId::SceneVehRepair: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel || sel->kind != 0 || sel->spawnPending || !sel->ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(sel->ent)) {
                pushToast("Select a live Vehicle in the Outliner");
                return true;
            }
            Vehicle v(sel->ent);
            // CRITICAL: Unfreeze BEFORE calling SET_VEHICLE_FIXED so RAGE's fragInst rebuild NEVER deadlocks a frozen vehicle!
            const bool wasFrozen = sel->frozen;
            if (wasFrozen) N::ENTITY::FREEZE_ENTITY_POSITION(v, false);
            {
                E::ScriptCtxGuard ctx;
                N::VEHICLE::SET_VEHICLE_FIXED(v);
                N::VEHICLE::SET_VEHICLE_ENGINE_HEALTH(v, 1.0f);
                N::VEHICLE::SET_VEHICLE_BODY_HEALTH(v, 1.0f);
                N::VEHICLE::SET_VEHICLE_DIRT_LEVEL(v, 0.0f);
            }
            if (wasFrozen) sel->settleTicks = 3; // Re-freeze cleanly after physics settles!
            pushToast("Repaired & cleaned " + sel->label);
            return true;
        }

        case ActionId::SceneVehToggleEngine: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel || sel->kind != 0 || sel->spawnPending || !sel->ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(sel->ent)) {
                pushToast("Select a live Vehicle in the Outliner");
                return true;
            }
            Vehicle v(sel->ent);
            bool running = N::VEHICLE::GET_IS_VEHICLE_ENGINE_RUNNING(v);
            N::VEHICLE::SET_VEHICLE_ENGINE_ON(v, !running, true, false);
            pushToast(sel->label + (!running ? " Engine ON" : " Engine OFF"));
            return true;
        }

        case ActionId::SceneVehToggleSiren: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel || sel->kind != 0 || sel->spawnPending || !sel->ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(sel->ent)) {
                pushToast("Select a live Vehicle in the Outliner");
                return true;
            }
            Vehicle v(sel->ent);
            bool on = N::VEHICLE::IS_VEHICLE_SIREN_ON(v);
            N::VEHICLE::SET_VEHICLE_SIREN(v, !on);
            N::VEHICLE::SET_VEHICLE_LIGHTS(v, !on ? 2 : 0);
            pushToast(sel->label + (!on ? " Siren/Lights ON" : " Siren/Lights OFF"));
            return true;
        }

        case ActionId::SceneVehFlipUpright: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel || sel->kind != 0 || sel->spawnPending || !sel->ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(sel->ent)) {
                pushToast("Select a live Vehicle in the Outliner");
                return true;
            }
            Vehicle v(sel->ent);
            const bool wasFrozen = sel->frozen;
            if (wasFrozen) N::ENTITY::FREEZE_ENTITY_POSITION(v, false);
            N::VEHICLE::SET_VEHICLE_ON_GROUND_PROPERLY(v);
            sel->stagedRot.x = 0.0f; sel->stagedRot.y = 0.0f;
            s.sceneEditPitch = 0.0f; s.sceneEditRoll  = 0.0f;
            g_lastEditPitch  = 0.0f; g_lastEditRoll   = 0.0f;
            if (wasFrozen) sel->settleTicks = 3;
            pushToast("Uprighted " + sel->label);
            return true;
        }

        case ActionId::SceneVehSeatActor: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel || sel->kind != 0 || !sel->ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(sel->ent)) {
                pushToast("Select a live Vehicle in the Outliner");
                return true;
            }
            Vec3 vp = N::ENTITY::GET_ENTITY_COORDS(sel->ent, true);
            SceneItem* bestActor = nullptr;
            float bestD2 = 60.0f * 60.0f;
            for (auto& it : g_items) {
                if (it.kind != 1 || !it.ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(it.ent)) continue;
                float d2 = vLenSq(vSub(N::ENTITY::GET_ENTITY_COORDS(it.ent, true), vp));
                if (d2 < bestD2) { bestD2 = d2; bestActor = &it; }
            }
            if (bestActor) {
                N::ENTITY::FREEZE_ENTITY_POSITION(bestActor->ent, false);
                N::PED::SET_PED_INTO_VEHICLE(Ped(bestActor->ent), Vehicle(sel->ent), -1);
                bestActor->driveVehUid = sel->uid;
                bestActor->roleIdx = 6; // Drive Assigned Vehicle
                pushToast("Seated " + bestActor->label + " into " + sel->label);
            } else {
                pushToast("No scene NPC within 60m to seat");
            }
            return true;
        }

        case ActionId::SceneFxFireSelected: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel || sel->kind != 4) { pushToast("Select an FX Emitter in the Outliner"); return true; }
            constexpr int kOsCnt2 = (int)(sizeof(data::kPtfxOneShots) / sizeof(data::kPtfxOneShots[0]));
            const auto& os = data::kPtfxOneShots[std::clamp(sel->fxPresetIdx, 0, kOsCnt2 - 1)];
            ptfx_spooner::triggerBurstAtCoord(os.assetHash, os.effectHash, sel->stagedPos, sel->fxScale, 2, 0.5f);
            pushToast("Fired FX Cue: " + sel->label);
            return true;
        }

        case ActionId::SceneRecenterAnchor: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel) { pushToast("Select a scene item first"); return true; }
            if (sel->parentUid > 0) {
                pushUndoSnapshot(*sel);
                sel->attachOff = Vec3{ 0.0f, 0.0f, 0.0f };
                s.sceneEditOffX = s.sceneEditOffY = s.sceneEditOffZ = 0.0f;
                g_lastEditOffX = g_lastEditOffY = g_lastEditOffZ = 0.0f;
                applyEntityTransform(*sel, true, true);
                pushToast("Zeroed Blueprint offset for " + sel->label);
                return true;
            }
            if (sel->kind != 4 && sel->ent.valid() && N::ENTITY::DOES_ENTITY_EXIST(sel->ent)) {
                sel->stagedPos = N::ENTITY::GET_ENTITY_COORDS(sel->ent, true);
            }
            sel->anchorPos = sel->stagedPos;
            s.sceneEditOffX = s.sceneEditOffY = s.sceneEditOffZ = 0.0f;
            g_lastEditOffX = g_lastEditOffY = g_lastEditOffZ = 0.0f;
            pushToast("Re-centered XYZ anchor for " + sel->label);
            return true;
        }

        case ActionId::SceneResetRotation: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel) { pushToast("Select a scene item first"); return true; }
            pushUndoSnapshot(*sel);
            if (sel->parentUid > 0) sel->attachRot = Vec3{ 0.0f, 0.0f, 0.0f };
            else                    sel->stagedRot = Vec3{ 0.0f, 0.0f, 0.0f };
            s.sceneEditPitch = s.sceneEditRoll = s.sceneEditYaw = 0.0f;
            g_lastEditPitch = g_lastEditRoll = g_lastEditYaw = 0.0f;
            applyEntityTransform(*sel, false, true);
            pushToast("Reset Pitch/Roll/Yaw to 0 deg for " + sel->label);
            return true;
        }

        case ActionId::SceneActorGiveWeapon: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel || sel->kind != 1 || !sel->ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(sel->ent)) {
                pushToast("Select a live NPC actor first");
                return true;
            }
            sel->animPending = false;
            const bool wasFrozen = sel->frozen;
            if (wasFrozen) {
                // Temporarily unfreeze for 4 ticks so the NPC can visibly draw & hold the new weapon, then re-freeze!
                N::ENTITY::FREEZE_ENTITY_POSITION(sel->ent, false);
                sel->settleTicks = 4;
            }
            int wi = std::clamp(s.sceneActorWeaponIdx, 0, data::kIndividualWeaponCount - 1);
            features::giveIndividualWeaponToPed(Ped(sel->ent), wi, false);
            pushToast(sel->label + " equipped: " + data::kIndividualWeapons[wi].label);
            return true;
        }

        case ActionId::SceneActorPlayEmoteNow: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel || sel->kind != 1 || !sel->ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(sel->ent)) {
                pushToast("Select a live NPC actor first");
                return true;
            }
            constexpr int kEmCnt = (int)(sizeof(data::kEmotePresets) / sizeof(data::kEmotePresets[0]));
            sel->animIdx = std::clamp(s.sceneActorAnimIdx, 0, kEmCnt - 1);
            sel->roleIdx = 7; // Dance / Perform Emote
            s.sceneActorRoleIdx = 7;
            s.sceneEditFrozen = false;
            g_lastEditFrozen = false;
            if (startActorEmote(*sel)) {
                pushToast(sel->label + (sel->animPending ? " streaming emote: " : " performing: ") + data::kEmotePresets[sel->animIdx].label);
            } else {
                pushToast("Emote anim dict unavailable on this ped");
            }
            rebuildOutlinerLocked();
            return true;
        }

        case ActionId::SceneActorScanVoice: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel || sel->kind != 1 || !sel->ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(sel->ent)) {
                pushToast("Select a live NPC actor first");
                return true;
            }
            if (g_voiceScan.active) {
                pushToast("Voice scan already running — finishing in ~1s...");
                return true;
            }
            // Start paced async voice scan (never floods GTA VI's audio speech slots!)
            g_voiceScan.active     = true;
            g_voiceScan.uid        = sel->uid;
            g_voiceScan.hash32     = sel->hash32;
            g_voiceScan.label      = sel->label;
            g_voiceScan.curIdx     = 0;
            g_voiceScan.drainTicks = 2;
            g_voiceScan.found.clear();
            g_voiceScan.found.reserve(32);
            {
                E::ScriptCtxGuard ctx;
                if (ctx.active()) N::AUDIO::STOP_CURRENT_PLAYING_AMBIENT_SPEECH(Ped(sel->ent), 0);
            }
            constexpr int kSpCnt = (int)(sizeof(data::kAmbientSpeechLines) / sizeof(data::kAmbientSpeechLines[0]));
            pushToast("Scanning " + std::to_string(kSpCnt) + " voice lines on " + sel->label + "...");
            return true;
        }

        case ActionId::SceneActorSpeakNow: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel || (sel->kind != 1 && sel->kind != 2) || !sel->ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(sel->ent)) {
                pushToast("Select a live NPC or Animal actor first");
                return true;
            }
            if (sel->kind == 2) {
                // Play native GTA VI animal vocalization via DirectRAGE speech entity!
                static constexpr uint32_t kAniVocHashes[13] = {
                    0xD34E35C6u, 0xA8DC20C1u, 0x530EB520u, 0xDD01E784u, 0xC2A65A23u,
                    0x6273D2EDu, 0xE91F183Cu, 0xB695B5B5u, 0xD8AC1E3Au, 0xD1956683u,
                    0x891F66F7u, 0x71C21326u, 0x61F50DC0u
                };
                static int s_aniVocIdx = 0;
                int vi = (s_aniVocIdx++) % 13;
                void* pedPtr = E::rage::resolveEntityPtr(sel->ent);
                bool okV = pedPtr && E::rage::playAnimalVocalization(pedPtr, kAniVocHashes[vi]);
                pushToast(sel->label + (okV ? " vocal: " : " vocalized: ") + wardrobe_morphs::animalVocalLabels()[vi]);
                return true;
            }
            if (g_voiceScan.active) {
                pushToast("Wait ~1s — voice scan is finishing...");
                return true;
            }
            if (g_speakCooldownTicks > 0) {
                return true; // 120ms safety guard so audio thread cleanly swaps speech slots
            }
            g_speakCooldownTicks = 8;
            int validCnt = 0;
            int bankIdx = resolveActorSpeechBankIdx(sel->hash32, s.sceneActorSpeechIdx, &validCnt);
            const auto& sp = data::kAmbientSpeechLines[bankIdx];
            const int styleIdx = std::clamp(s.sceneActorSpeechVar, 0, 6);
            const int takeReq  = std::clamp(s.sceneActorSpeechTake, 0, 20);
            Ped ped(sel->ent);
            bool ok = false;
            bool fellBackToAuto = false;
            {
                E::ScriptCtxGuard ctx;
                if (ctx.active()) {
                    N::AUDIO::STOP_CURRENT_PLAYING_AMBIENT_SPEECH(ped, 0);
                    N::AUDIO::AmbientSpeechParams params{};
                    params.speechNameHash = joaat(sp.value);
                    params.variation = takeReq; // 0 = Auto, 1..20 = specific variation take
                    params.speechParamsHash = joaat(kSpeechStyleParams[styleIdx]);
                    params.priority = 1;
                    params.flags[4] = 2;
                    params.field40 = 0x102;
                    ok = N::AUDIO::PLAY_PED_AMBIENT_SPEECH_NATIVE(ped, &params);
                    if (!ok && takeReq > 0) {
                        // Safe fallback to Auto take if this ped has fewer variations than takeReq
                        params.variation = 0;
                        ok = N::AUDIO::PLAY_PED_AMBIENT_SPEECH_NATIVE(ped, &params);
                        if (ok) fellBackToAuto = true;
                    }
                    if (!ok && styleIdx != 0) {
                        params.variation = 0;
                        params.speechParamsHash = joaat("SPEECH_PARAMS_FORCE");
                        ok = N::AUDIO::PLAY_PED_AMBIENT_SPEECH_NATIVE(ped, &params);
                        if (ok && takeReq > 0) fellBackToAuto = true;
                    }
                    if (!ok) {
                        params.variation = 0;
                        params.speechParamsHash = 0u;
                        ok = N::AUDIO::PLAY_PED_AMBIENT_SPEECH_NATIVE(ped, &params);
                        if (ok && takeReq > 0) fellBackToAuto = true;
                    }
                }
            }
            if (ok) {
                std::string takeTag = (takeReq == 0 || fellBackToAuto)
                    ? (fellBackToAuto ? " [Auto fallback]" : " [Auto]")
                    : (" [Take #" + std::to_string(takeReq) + "]");
                pushToast(sel->label + ": " + sp.label + takeTag);
            } else {
                pushToast(std::string("'") + sp.label + "' not in " + sel->label + "'s voice — press SCAN VOICE!");
            }
            return true;
        }

        case ActionId::ScenePlacePtfxEmitter: {
            int savedKind = s.scenePlaceKindIdx;
            s.scenePlaceKindIdx = 4;
            quickPlaceCurrentAsset(s, s.sceneStudioCam ? g_studioCamPos : pPos, pHeading);
            s.scenePlaceKindIdx = savedKind;
            return true;
        }

        case ActionId::SceneClearPtfxEmitters: {
            int removed = 0;
            for (int i = (int)g_items.size() - 1; i >= 0; --i) {
                if (g_items[i].kind == 4) {
                    g_items.erase(g_items.begin() + i);
                    ++removed;
                }
            }
            if (g_items.empty()) s.sceneSelectedIdx = 0;
            else if (s.sceneSelectedIdx >= (int)g_items.size()) s.sceneSelectedIdx = (int)g_items.size() - 1;
            g_lastSelectedUid = -1;
            rebuildOutlinerLocked();
            pushToast("Cleared " + std::to_string(removed) + " scene PTFX emitter(s)");
            return true;
        }

        case ActionId::SceneSaveCamBookmark: {
            int ci = std::clamp(s.sceneCamBookmarkIdx, 0, 5);
            Vec3 cp = N::CAMERA::GET_GAMEPLAY_CAM_COORD();
            Vec3 cr = N::CAMERA::GET_GAMEPLAY_CAM_ROT(2);
            if (vLenSq(cp) < 0.01f) cp = s.sceneStudioCam ? g_studioCamPos : pPos;
            g_camSlots[ci] = CamBookmark{ true, cp, cr.z, cr.x };
            pushToast("Saved Camera Bookmark Slot " + std::to_string(ci + 1));
            return true;
        }

        case ActionId::SceneJumpCamBookmark: {
            int ci = std::clamp(s.sceneCamBookmarkIdx, 0, 5);
            if (!g_camSlots[ci].valid) {
                pushToast("Camera Slot " + std::to_string(ci + 1) + " is empty — save one first");
                return true;
            }
            if (!s.sceneStudioCam) {
                s.sceneStudioCam = true;
                g_savedPlayerPos = pPos;
                g_hasSavedPlayerPos = true;
                g_studioCamPos = N::CAMERA::GET_GAMEPLAY_CAM_COORD();
                if (vLenSq(g_studioCamPos) < 0.01f) g_studioCamPos = pPos;
                N::ENTITY::FREEZE_ENTITY_POSITION(playerPed, true);
                g_prevStudioCam = true;
            }
            if (s.sceneCamSmoothGlide) {
                g_camGliding = true;
                g_camGlideTarget = g_camSlots[ci].pos;
                g_camGlideYaw = g_camSlots[ci].yawRad;
                g_camGlidePitch = g_camSlots[ci].pitchRad;
                g_camGlideTicks = 0;
            } else {
                g_camGliding = false;
                g_studioCamPos = g_camSlots[ci].pos;
                N::CAMERA::REQUEST_CAM_AIM(g_camSlots[ci].yawRad, g_camSlots[ci].pitchRad, 1.0f, false);
            }
            pushToast("Camera -> Slot " + std::to_string(ci + 1));
            return true;
        }

        case ActionId::SceneLoadBuiltInScenario: {
            Vec3 origin = (s.sceneStudioCam && g_reticleValid) ? g_reticleWorldPos
                        : snapToGroundSafe(s.sceneStudioCam ? g_studioCamPos : pPos, pPos.z, s.sceneStudioCam);
            buildScenario(s.sceneScenarioIdx, s, playerPed, origin, pHeading);
            return true;
        }

        case ActionId::SceneSaveToDisk: {
            if (g_items.empty()) { pushToast("Place items in the scene before saving"); return true; }
            std::string path = resolveDiskSlotPath(s.sceneDiskSlotIdx);
            if (saveSceneToDisk(path)) {
                pushToast("Saved scene (" + std::to_string(g_items.size()) + " items) to ShadesScenes\\");
            } else {
                pushToast("Failed to write .scene file");
            }
            return true;
        }

        case ActionId::SceneLoadFromDisk: {
            std::string path = resolveDiskSlotPath(s.sceneDiskSlotIdx);
            if (loadSceneFromDisk(path, s, playerPed)) {
                pushToast("Loaded scene: " + g_sceneName + " (" + std::to_string(g_items.size()) + " items)");
            } else {
                pushToast("Selected .scene slot is empty or invalid");
            }
            return true;
        }

        case ActionId::SceneRefreshDiskList:
            refreshDiskSceneList();
            pushToast("Refreshed ShadesScenes\\ directory");
            return true;

        // ---- Scene Studio 2.0 / 2.3 Actions ----
        case ActionId::SceneUndo: {
            if (g_undoStack.empty()) { pushToast("Nothing to undo"); return true; }
            TransformUndoEntry e = g_undoStack.back();
            g_undoStack.pop_back();
            if (SceneItem* it = findItemByUid(e.uid)) {
                g_redoStack.push_back(TransformUndoEntry{ it->uid, it->stagedPos, it->stagedRot, it->anchorPos, it->attachOff, it->attachRot, it->scaleXY, it->scaleZ });
                it->stagedPos = e.pos;
                it->stagedRot = e.rot;
                it->anchorPos = e.anchor;
                it->attachOff = e.attachOff;
                it->attachRot = e.attachRot;
                it->scaleXY   = e.scaleXY;
                it->scaleZ    = e.scaleZ;
                applyEntityTransform(*it, true, true);
                if (it->kind != 4 && !it->fragBroken && it->ent.valid() && N::ENTITY::DOES_ENTITY_EXIST(it->ent)) {
                    E::rage::setEntityScaleNative(it->ent, it->scaleXY, it->scaleZ, (it->kind == 1 || it->kind == 2));
                }
                g_lastSelectedUid = -1; // Force UI slider resync
                pushToast("Undo: " + it->label);
            }
            return true;
        }
        case ActionId::SceneRedo: {
            if (g_redoStack.empty()) { pushToast("Nothing to redo"); return true; }
            TransformUndoEntry e = g_redoStack.back();
            g_redoStack.pop_back();
            if (SceneItem* it = findItemByUid(e.uid)) {
                g_undoStack.push_back(TransformUndoEntry{ it->uid, it->stagedPos, it->stagedRot, it->anchorPos, it->attachOff, it->attachRot, it->scaleXY, it->scaleZ });
                it->stagedPos = e.pos;
                it->stagedRot = e.rot;
                it->anchorPos = e.anchor;
                it->attachOff = e.attachOff;
                it->attachRot = e.attachRot;
                it->scaleXY   = e.scaleXY;
                it->scaleZ    = e.scaleZ;
                applyEntityTransform(*it, true, true);
                if (it->kind != 4 && !it->fragBroken && it->ent.valid() && N::ENTITY::DOES_ENTITY_EXIST(it->ent)) {
                    E::rage::setEntityScaleNative(it->ent, it->scaleXY, it->scaleZ, (it->kind == 1 || it->kind == 2));
                }
                g_lastSelectedUid = -1;
                pushToast("Redo: " + it->label);
            }
            return true;
        }
        case ActionId::SceneResetScale: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel || sel->kind == 4) { pushToast("Select a placed Car, Prop, NPC, or Animal first"); return true; }
            if (sel->fragBroken) { pushToast("Repair fragment mesh (Fix Frag) before rescaling"); return true; }
            pushUndoSnapshot(*sel);
            sel->scaleXY = 1.0f;
            sel->scaleZ  = 1.0f;
            s.sceneEditScale = s.sceneEditScaleXY = s.sceneEditScaleZ = 1.0f;
            g_lastEditScale  = g_lastEditScaleXY  = g_lastEditScaleZ  = 1.0f;
            if (sel->ent.valid() && N::ENTITY::DOES_ENTITY_EXIST(sel->ent)) {
                E::rage::setEntityScaleNative(sel->ent, 1.0f, 1.0f, (sel->kind == 1 || sel->kind == 2));
            }
            pushToast("Reset scale to 1.0x for " + sel->label);
            return true;
        }
        case ActionId::SceneSnapBBoxGround: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel || sel->kind == 4) { pushToast("Select a placed entity first"); return true; }
            pushUndoSnapshot(*sel);
            std::string msg;
            lowerEntityToGround(*sel, s, msg);
            pushToast(msg);
            return true;
        }
        case ActionId::SceneAttachToSelectedPrev: {
            if (g_items.size() < 2) { pushToast("Place at least 2 entities to attach parent/child"); return true; }
            int idx = std::clamp(s.sceneSelectedIdx, 0, static_cast<int>(g_items.size()) - 1);
            int childUid = g_items[idx].uid;
            // Prefer active Blueprint Head if valid & different from child; otherwise previous entity in Outliner!
            int parUid = 0;
            if (g_activeBpRootUid > 0 && g_activeBpRootUid != childUid && findItemByUid(g_activeBpRootUid)) {
                parUid = g_activeBpRootUid;
            } else {
                int parIdx = (idx > 0) ? (idx - 1) : 1;
                parUid = g_items[parIdx].uid;
            }
            std::string msg;
            attachItemToParent(childUid, parUid, s, msg, false);
            pushToast(msg);
            return true;
        }
        case ActionId::SceneDetachParent: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel || (sel->parentUid == 0 && !sel->attachPending)) { pushToast("Selected entity is not attached"); return true; }
            detachItemClean(*sel, &s);
            rebuildOutlinerLocked();
            pushToast("Detached " + sel->label + " to World Root");
            return true;
        }
        // ---- Scene Studio 2.3: Experimental Blueprint Mode Actions ----
        case ActionId::SceneSetBlueprintRoot: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel || sel->kind == 4) { pushToast("Select a live NPC, Vehicle, Animal, or Prop as Blueprint Head"); return true; }
            if (sel->parentUid > 0) {
                // Promote attached child to its own root first if user explicitly makes it a BP Head
                detachItemClean(*sel, &s);
            }
            if (g_activeBpRootUid == sel->uid && sel->isBlueprintRoot) {
                // Keep badge if it still has children; otherwise toggle off cleanly
                if (countBlueprintChildren(sel->uid) == 0) {
                    sel->isBlueprintRoot = false;
                    g_activeBpRootUid = 0;
                    rebuildOutlinerLocked();
                    pushToast("Cleared Blueprint Head: " + sel->label);
                } else {
                    pushToast("Active BP Head: " + sel->label + " (" + std::to_string(countBlueprintChildren(sel->uid)) + " attached)");
                }
            } else {
                sel->isBlueprintRoot = true;
                g_activeBpRootUid = sel->uid;
                s.sceneBlueprintMode = true;
                rebuildOutlinerLocked();
                pushToast("Blueprint Head set: " + sel->label + " (drag items onto it or click Attach!)");
            }
            return true;
        }
        case ActionId::SceneAttachToBlueprintRoot: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel || sel->kind == 4) { pushToast("Select a live entity to attach"); return true; }
            if (g_activeBpRootUid <= 0 || !findItemByUid(g_activeBpRootUid)) {
                pushToast("Set a Blueprint Head first (select an NPC/Veh and click Set BP Head)");
                return true;
            }
            if (sel->uid == g_activeBpRootUid) {
                pushToast("Select a different item to attach onto the Blueprint Head");
                return true;
            }
            std::string msg;
            attachItemToParent(sel->uid, g_activeBpRootUid, s, msg, false);
            pushToast(msg);
            return true;
        }
        case ActionId::SceneSnapChildToBone: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel || sel->parentUid == 0) { pushToast("Select an attached Blueprint child first"); return true; }
            pushUndoSnapshot(*sel);
            sel->attachOff = Vec3{ 0.0f, 0.0f, 0.0f };
            sel->attachRot = Vec3{ 0.0f, 0.0f, 0.0f };
            s.sceneEditOffX = s.sceneEditOffY = s.sceneEditOffZ = 0.0f;
            s.sceneEditPitch = s.sceneEditRoll = s.sceneEditYaw = 0.0f;
            g_lastEditOffX = g_lastEditOffY = g_lastEditOffZ = 0.0f;
            g_lastEditPitch = g_lastEditRoll = g_lastEditYaw = 0.0f;
            applyEntityTransform(*sel, true, true);
            pushToast("Snapped " + sel->label + " directly onto bone anchor");
            return true;
        }
        case ActionId::SceneCloneBlueprint: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel) { pushToast("Select a Blueprint Head or child first"); return true; }
            int rootUid = (sel->parentUid > 0) ? sel->parentUid : sel->uid;
            SceneItem* root = findItemByUid(rootUid);
            if (!root || root->kind == 4) { pushToast("Blueprint Root must be a live entity"); return true; }

            // Snapshot root + all direct children BEFORE pushing to g_items (prevents vector reallocation invalidation!)
            struct BpSnap {
                int kind; uint32_t hash32; std::string label;
                Vec3 pos; Vec3 rot; bool frz; bool inv;
                int kit; int anim; int fac; int role; int speech;
                int boneIdx; bool attachCol; Vec3 aOff; Vec3 aRot;
                float sxy; float sz;
            };
            Vec3 rootLive = (root->ent.valid() && N::ENTITY::DOES_ENTITY_EXIST(root->ent))
                          ? N::ENTITY::GET_ENTITY_COORDS(root->ent, true) : root->stagedPos;
            BpSnap rSnap{ root->kind, root->hash32, root->label, vAdd(rootLive, Vec3{ 2.2f, 2.2f, 0.0f }),
                          root->stagedRot, root->frozen, root->invincible,
                          root->kitIdx, root->animIdx, root->factionIdx, root->roleIdx, root->speechIdx,
                          0, false, Vec3{}, Vec3{}, root->scaleXY, root->scaleZ };
            std::vector<BpSnap> chSnaps;
            for (const auto& it : g_items) {
                if (it.parentUid == rootUid && it.kind != 4) {
                    chSnaps.push_back(BpSnap{ it.kind, it.hash32, it.label, rSnap.pos, it.stagedRot,
                                              it.frozen, it.invincible, it.kitIdx, it.animIdx, it.factionIdx, it.roleIdx, it.speechIdx,
                                              it.attachBoneIdx, it.attachCollision, it.attachOff, it.attachRot, it.scaleXY, it.scaleZ });
                }
            }
            int newRootUid = queueSceneItem(rSnap.kind, rSnap.hash32, rSnap.label, rSnap.pos, rSnap.rot,
                                            rSnap.frz, rSnap.inv, rSnap.kit, rSnap.anim, rSnap.fac, rSnap.role, rSnap.speech);
            if (newRootUid <= 0) { pushToast("Could not queue Blueprint root clone"); return true; }
            if (SceneItem* nr = findItemByUid(newRootUid)) {
                nr->isBlueprintRoot = true;
                nr->scaleXY = rSnap.sxy;
                nr->scaleZ  = rSnap.sz;
            }
            int clonedChildren = 0;
            for (const auto& cs : chSnaps) {
                int cUid = queueSceneItem(cs.kind, cs.hash32, cs.label, rSnap.pos, cs.rot,
                                          cs.frz, cs.inv, cs.kit, cs.anim, cs.fac, cs.role, cs.speech);
                if (cUid > 0) {
                    if (SceneItem* nc = findItemByUid(cUid)) {
                        nc->parentUid       = newRootUid;
                        nc->attachBoneIdx   = cs.boneIdx;
                        nc->attachCollision = cs.attachCol;
                        nc->attachOff       = cs.aOff;
                        nc->attachRot       = cs.aRot;
                        nc->attachPending   = true;
                        nc->scaleXY         = cs.sxy;
                        nc->scaleZ          = cs.sz;
                    }
                    ++clonedChildren;
                }
            }
            g_activeBpRootUid = newRootUid;
            for (int i = 0; i < (int)g_items.size(); ++i) {
                if (g_items[i].uid == newRootUid) { s.sceneSelectedIdx = i; break; }
            }
            g_lastSelectedUid = -1;
            rebuildOutlinerLocked();
            pushToast("Cloned Blueprint: " + rSnap.label + " + " + std::to_string(clonedChildren) + " child(ren)");
            return true;
        }
        case ActionId::SceneDetachAllChildren: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel) { pushToast("Select a Blueprint Head first"); return true; }
            int cnt = countBlueprintChildren(sel->uid);
            if (cnt == 0) { pushToast(sel->label + " has no attached children"); return true; }
            detachAllChildrenOf(sel->uid);
            rebuildOutlinerLocked();
            pushToast("Detached " + std::to_string(cnt) + " child(ren) from " + sel->label);
            return true;
        }
        case ActionId::SceneSeqAddKeyframe: {
            Vec3 cp = N::CAMERA::GET_GAMEPLAY_CAM_COORD();
            Vec3 cr = N::CAMERA::GET_GAMEPLAY_CAM_ROT(2);
            if (vLenSq(cp) < 0.01f) cp = s.sceneStudioCam ? g_studioCamPos : pPos;
            g_seqKeyframes.push_back(SeqKeyframe{ cp, cr.z, cr.x });
            pushToast("Sequencer: Added Keyframe #" + std::to_string(g_seqKeyframes.size()));
            return true;
        }
        case ActionId::SceneSeqClearKeyframes: {
            g_seqKeyframes.clear();
            g_seqPlaying = false;
            g_seqPlayTime = 0.0f;
            pushToast("Sequencer: Cleared camera spline keyframes");
            return true;
        }
        case ActionId::SceneSeqPlayToggle: {
            if (g_seqKeyframes.size() < 2) { pushToast("Add at least 2 camera keyframes (+KF) first"); return true; }
            g_seqPlaying = !g_seqPlaying;
            if (g_seqPlaying) {
                g_seqPlayTime = 0.0f;
                if (!s.sceneStudioCam) {
                    s.sceneStudioCam = true;
                    g_savedPlayerPos = pPos;
                    g_hasSavedPlayerPos = true;
                    g_studioCamPos = g_seqKeyframes[0].pos;
                    N::ENTITY::FREEZE_ENTITY_POSITION(playerPed, true);
                    g_prevStudioCam = true;
                }
            }
            pushToast(g_seqPlaying ? "Sequencer: Playing Catmull-Rom Camera Spline" : "Sequencer: Paused");
            return true;
        }
        case ActionId::SceneApplyWorldScenario: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel || (sel->kind != 1 && sel->kind != 2) || !sel->ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(sel->ent)) {
                pushToast("Select a live NPC or Animal actor first");
                return true;
            }
            if (g_scenScan.active) {
                pushToast("Stop or wait for active Scenario Scan to finish first");
                return true;
            }
            syncActorScenarioLabelsLocked(sel->hash32, s.sceneScenSearch);
            int realIdx = resolveActorScenarioRealIdx(s.sceneActorScenIdx);
            if (realIdx < 0) realIdx = s.metaScenarioIdx;
            uint32_t scHash = 0; std::string scName;
            if (!meta_tuning::getSelectedScenario(realIdx, scHash, scName)) {
                pushToast("World scenarios still loading...");
                return true;
            }
            sel->frozen = false;
            s.sceneEditFrozen = false;
            g_lastEditFrozen = false;
            N::ENTITY::FREEZE_ENTITY_POSITION(sel->ent, false);
            {
                E::ScriptCtxGuard ctx;
                N::PED::CLEAR_PED_TASKS_IMMEDIATELY(Ped(sel->ent));
                if (ctx.active()) N::PED::TASK_START_SCENARIO_IN_PLACE(Ped(sel->ent), scHash, -1, true);
            }
            pushToast(sel->label + " -> Scenario: " + scName);
            return true;
        }
        case ActionId::SceneActorScanScenarios: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel || (sel->kind != 1 && sel->kind != 2) || !sel->ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(sel->ent)) {
                pushToast("Select a live NPC or Animal actor first");
                return true;
            }
            if (meta_tuning::g_scenarioLabels.empty()) {
                pushToast("1,536 Scenarios pack still loading...");
                return true;
            }
            if (g_scenScan.active) {
                pushToast("Scenario scan already running (" + std::to_string(g_scenScan.curPos) + "/" +
                          std::to_string(g_scenScan.candidates.size()) + ")");
                return true;
            }
            g_scenScan.candidates.clear();
            buildScenarioCandidatesForActor(*sel, s.sceneScenSearch, g_scenScan.candidates);
            if (g_scenScan.candidates.empty()) {
                pushToast("No scenarios match current search filter");
                return true;
            }
            g_scenScan.active        = true;
            g_scenScan.uid           = sel->uid;
            g_scenScan.hash32        = sel->hash32;
            g_scenScan.kind          = sel->kind;
            g_scenScan.label         = sel->label;
            g_scenScan.wasFrozen     = sel->frozen;
            g_scenScan.curPos        = 0;
            g_scenScan.waitTicks     = 0;
            g_scenScan.activeScHash  = 0u;
            g_scenScan.activeRealIdx = -1;
            g_scenScan.found.clear();
            pushToast("Scanning " + std::to_string(g_scenScan.candidates.size()) + " scenarios on " + sel->label + "...");
            return true;
        }
        case ActionId::SceneActorStopScanScenarios: {
            if (!g_scenScan.active) return true;
            auto& cached = g_actorScenCache[g_scenScan.hash32];
            for (int ri : g_scenScan.found) {
                if (std::find(cached.begin(), cached.end(), ri) == cached.end()) cached.push_back(ri);
            }
            if (SceneItem* target = findItemByUid(g_scenScan.uid)) {
                if (target->ent.valid() && N::ENTITY::DOES_ENTITY_EXIST(target->ent)) {
                    E::ScriptCtxGuard ctx;
                    N::PED::CLEAR_PED_TASKS_IMMEDIATELY(Ped(target->ent));
                    if (g_scenScan.wasFrozen) {
                        target->frozen = true;
                        N::ENTITY::FREEZE_ENTITY_POSITION(target->ent, true);
                    }
                }
            }
            size_t foundN = g_scenScan.found.size();
            uint32_t h32 = g_scenScan.hash32;
            g_scenScan.active = false;
            g_lastScenListHash = 0xFFFFFFFFu;
            syncActorScenarioLabelsLocked(h32, s.sceneScenSearch);
            s.sceneActorScenIdx = 0;
            pushToast("Scenario Scan stopped — saved " + std::to_string(foundN) + " compatible scenario(s)");
            return true;
        }
        case ActionId::SceneScanSelectedAsset: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel || sel->kind == 4 || sel->spawnPending || !sel->ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(sel->ent)) {
                pushToast("Select a live Vehicle, Prop, NPC, or Animal first");
                return true;
            }
            const auto& caps = scanAndCacheAssetCaps(*sel, true);
            pushToast("Scanned " + sel->label + ": " + caps.summary);
            return true;
        }
        case ActionId::SceneAssetBreakFrag: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel || sel->kind != 3 || !sel->ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(sel->ent)) {
                pushToast("Select a live scanned Prop first");
                return true;
            }
            const auto& caps = scanAndCacheAssetCaps(*sel);
            if ((caps.capMask & (1u << 2)) == 0u) {
                pushToast(sel->label + " is not a breakable fragment prop");
                return true;
            }
            // CRASH FIX: Unfreeze & detach before shattering fragInst so RAGE physics doesn't corrupt frozen/attached bounds!
            if (sel->parentUid > 0) detachItemClean(*sel, &s);
            if (sel->frozen) {
                sel->frozen = false;
                s.sceneEditFrozen = false;
                g_lastEditFrozen = false;
                N::ENTITY::FREEZE_ENTITY_POSITION(sel->ent, false);
            }
            sel->fragBroken = true;
            X::breakAllObjectFragmentBones(sel->ent);
            pushToast("Shattered fragment bones on " + sel->label);
            return true;
        }
        case ActionId::SceneAssetFixFrag: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel || sel->kind != 3 || !sel->ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(sel->ent)) {
                pushToast("Select a live scanned Prop first");
                return true;
            }
            const auto& caps = scanAndCacheAssetCaps(*sel);
            if ((caps.capMask & (1u << 2)) == 0u) {
                pushToast(sel->label + " is not a fragment prop");
                return true;
            }
            sel->fragBroken = false;
            X::fixObjectFragment(sel->ent);
            pushToast("Repaired fragment mesh on " + sel->label);
            return true;
        }
        case ActionId::SceneAssetResetVisuals: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel || sel->kind == 4 || !sel->ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(sel->ent)) {
                pushToast("Select a live entity first");
                return true;
            }
            const auto& caps = scanAndCacheAssetCaps(*sel);
            sel->visible = true; sel->collision = true; sel->dynamicPhys = false; sel->gravity = true; sel->kickable = false;
            sel->alpha = 255; sel->tintIdx = 0; sel->burnLevel = 0.0f; sel->matFill = 0.0f; sel->lodDist = 300;
            if (caps.capMask & (1u << 0)) {
                N::ENTITY::SET_ENTITY_VISIBLE(sel->ent, true);
                X::resetEntityAlpha(sel->ent);
            }
            if ((caps.capMask & (1u << 1)) && sel->kind == 3) X::setObjectTintIndex(sel->ent, 0);
            if ((caps.capMask & (1u << 4)) && sel->kind == 3) X::setObjectBurnLevel(sel->ent, 0.0f, true);
            if (caps.capMask & (1u << 5)) X::setMaterialFillLevel(sel->ent, 0, 0, 0.0f);
            if (caps.capMask & (1u << 3)) {
                X::setEntityCollision(sel->ent, true, true, false);
                X::setEntityHasGravity(sel->ent, true);
                if (sel->kind == 3) X::setObjectKickable(sel->ent, false);
            }
            if ((caps.capMask & (1u << 2)) && sel->kind == 3) { sel->fragBroken = false; X::fixObjectFragment(sel->ent); }
            X::setEntityLodDist(sel->ent, 300);
            g_lastSelectedUid = -1;
            syncSelectedToUiState(s);
            pushToast("Reset material, alpha & physics on " + sel->label);
            return true;
        }
        case ActionId::SceneVehCyclePaint: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel || sel->kind != 0 || !sel->ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(sel->ent)) {
                pushToast("Select a live Vehicle in the Outliner first");
                return true;
            }
            const auto& caps = scanAndCacheAssetCaps(*sel);
            if ((caps.capMask & (1u << 6)) == 0u) {
                pushToast(sel->label + " shader paint not exposed");
                return true;
            }
            sel->vehPaintIdx = (sel->vehPaintIdx + 1) % 16;
            s.sceneEditVehPaintIdx = sel->vehPaintIdx;
            const auto& sw = kSceneVehPaints[sel->vehPaintIdx];
            if (void* vPtr = E::rage::resolveEntityPtr(sel->ent)) {
                E::rage::vehSetPrimaryRgb(vPtr, sw.r, sw.g, sw.b);
                E::rage::vehSetSecondaryRgb(vPtr, sw.r, sw.g, sw.b);
            }
            pushToast(sel->label + " Paint -> " + sw.name);
            return true;
        }
        case ActionId::SceneVehApplyPriPaint:
        case ActionId::SceneVehApplySecPaint: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel || sel->kind != 0 || !sel->ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(sel->ent)) return true;
            const bool isPri = (act == ActionId::SceneVehApplyPriPaint);
            int idx = std::clamp(isPri ? s.sceneEditVehPaintIdx : s.sceneEditVehSecIdx, 0, 15);
            if (isPri) sel->vehPaintIdx = idx; else sel->vehSecIdx = idx;
            const auto& sw = kSceneVehPaints[idx];
            if (void* vPtr = E::rage::resolveEntityPtr(sel->ent)) {
                if (isPri) E::rage::vehSetPrimaryRgb(vPtr, sw.r, sw.g, sw.b);
                else       E::rage::vehSetSecondaryRgb(vPtr, sw.r, sw.g, sw.b);
            }
            pushToast(sel->label + (isPri ? " Primary -> " : " Secondary -> ") + sw.name);
            return true;
        }
        case ActionId::SceneVehToggleNeon: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel || sel->kind != 0 || !sel->ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(sel->ent)) return true;
            sel->vehNeonOn = !sel->vehNeonOn;
            s.sceneEditVehNeonOn = sel->vehNeonOn;
            sel->vehNeonIdx = std::clamp(s.sceneEditVehNeonIdx, 0, 15);
            const auto& sw = kSceneVehPaints[sel->vehNeonIdx];
            E::rage::vehSetNeonChannels(ShviGuid{ sel->ent.lo, sel->ent.hi }, sel->vehNeonOn, sel->vehNeonOn, sel->vehNeonOn, sel->vehNeonOn);
            if (sel->vehNeonOn) {
                if (void* vPtr = E::rage::resolveEntityPtr(sel->ent)) {
                    E::rage::vehSetNeonRgb(vPtr, sw.r, sw.g, sw.b);
                }
            }
            pushToast(sel->label + (sel->vehNeonOn ? (std::string(" Neon ON (") + sw.name + ")") : " Neon OFF"));
            return true;
        }
        case ActionId::SceneVehInstallPart:
        case ActionId::SceneVehRemovePart: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel || sel->kind != 0 || !sel->ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(sel->ent)) return true;
            Vehicle v(sel->ent);
            if (g_sceneVehScannedUid != sel->uid || g_sceneVehPartHashes.empty()) {
                int mc = 0, lc = 0; scanSceneVehicleMods(v, sel->uid, mc, lc);
            }
            if (g_sceneVehPartHashes.empty()) return true;
            int pi = std::clamp(s.sceneVehPartIdx, 0, static_cast<int>(g_sceneVehPartHashes.size()) - 1);
            uint32_t rh = g_sceneVehPartHashes[pi];
            if (rh == 0u) return true;
            {
                E::ScriptCtxGuard ctx;
                if (act == ActionId::SceneVehInstallPart) N::VEHICLE::ADD_VEHICLE_RECIPE(v, rh);
                else                                      N::VEHICLE::REMOVE_VEHICLE_RECIPE(v, rh);
            }
            int mc = 0, lc = 0; scanSceneVehicleMods(v, sel->uid, mc, lc);
            pushToast(sel->label + (act == ActionId::SceneVehInstallPart ? " installed mod" : " removed mod"));
            return true;
        }
        case ActionId::SceneVehMaxAllParts: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel || sel->kind != 0 || !sel->ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(sel->ent)) return true;
            Vehicle v(sel->ent);
            int applied = 0;
            {
                E::ScriptCtxGuard ctx;
                constexpr int rn = static_cast<int>(sizeof(data::kVehicleRecipes) / sizeof(data::kVehicleRecipes[0]));
                for (int i = 0; i < rn; ++i) {
                    if (N::VEHICLE::IS_RECIPE_AVAILABLE_FOR_VEHICLE(v, data::kVehicleRecipes[i].hash)) {
                        N::VEHICLE::ADD_VEHICLE_RECIPE(v, data::kVehicleRecipes[i].hash);
                        ++applied;
                    }
                }
            }
            int mc = 0, lc = 0; scanSceneVehicleMods(v, sel->uid, mc, lc);
            pushToast("Max-Modded " + sel->label + " (" + std::to_string(applied) + " compatible parts)");
            return true;
        }
        case ActionId::SceneVehApplyLook: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel || sel->kind != 0 || !sel->ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(sel->ent)) return true;
            Vehicle v(sel->ent);
            if (g_sceneVehScannedUid != sel->uid || g_sceneVehLookIndices.empty()) {
                int mc = 0, lc = 0; scanSceneVehicleMods(v, sel->uid, mc, lc);
            }
            if (g_sceneVehLookIndices.empty()) return true;
            int li = std::clamp(s.sceneVehLookIdx, 0, static_cast<int>(g_sceneVehLookIndices.size()) - 1);
            int presetIdx = g_sceneVehLookIndices[li];
            constexpr int pn = static_cast<int>(sizeof(data::kVehicleLookPresets) / sizeof(data::kVehicleLookPresets[0]));
            if (presetIdx < 0 || presetIdx >= pn) return true;
            const auto& pr = data::kVehicleLookPresets[presetIdx];
            {
                E::ScriptCtxGuard ctx;
                N::VEHICLE::SET_VEHICLE_PRESET(v, pr.presetHash);
            }
            pushToast(sel->label + " Look -> " + pr.label);
            return true;
        }
        case ActionId::SceneVehDoorsOpenAll:
        case ActionId::SceneVehDoorsShutAll: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel || sel->kind != 0 || !sel->ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(sel->ent)) return true;
            Vehicle v(sel->ent);
            if (act == ActionId::SceneVehDoorsOpenAll) {
                for (int d = 0; d < 8; ++d) N::VEHICLE::SET_VEHICLE_DOOR_OPEN(v, d, false, false);
                pushToast("Opened all doors/hood/trunk on " + sel->label);
            } else {
                N::VEHICLE::SET_VEHICLE_DOORS_SHUT(v, false);
                pushToast("Shut all doors on " + sel->label);
            }
            return true;
        }
        case ActionId::SceneNpcApplyOutfit:
        case ActionId::SceneNpcStripOutfit:
        case ActionId::SceneNpcRestoreOutfit: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel || sel->kind != 1 || !sel->ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(sel->ent)) return true;
            void* pedPtr = E::rage::resolveEntityPtr(sel->ent);
            if (!pedPtr) return true;
            if (act == ActionId::SceneNpcStripOutfit) {
                E::rage::streamAndApplyMetapedItem(pedPtr, E::rage::hashes::kOutfitStripBase, 0u, false);
                pushToast("Stripped base clothing on " + sel->label);
            } else if (act == ActionId::SceneNpcRestoreOutfit) {
                E::rage::streamAndApplyMetapedItem(pedPtr, E::rage::hashes::kOutfitDefault, 0u, false);
                pushToast("Restored default outfit on " + sel->label);
            } else {
                const auto& outfits = catalog::outfits();
                if (outfits.empty()) { pushToast("Outfits catalog still loading..."); return true; }
                int oi = std::clamp(s.sceneNpcOutfitIdx, 0, static_cast<int>(outfits.size()) - 1);
                E::rage::streamAndApplyMetapedItem(pedPtr, outfits[oi].hash, 0u, false);
                pushToast(sel->label + " Outfit -> " + outfits[oi].name);
            }
            return true;
        }
        case ActionId::SceneNpcEquipBag: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel || sel->kind != 1 || !sel->ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(sel->ent)) return true;
            void* pedPtr = E::rage::resolveEntityPtr(sel->ent);
            if (!pedPtr) return true;
            static constexpr uint32_t kBags[9] = {
                E::rage::hashes::kBagBackpack, E::rage::hashes::kBagDuffel, E::rage::hashes::kBagStash,
                E::rage::hashes::kBagExplosives, E::rage::hashes::kBagTote, E::rage::hashes::kBagBriefcase,
                E::rage::hashes::kBagCooler, E::rage::hashes::kBagCrate, E::rage::hashes::kBagWallet
            };
            int bi = std::clamp(s.sceneNpcBagIdx, 0, 8);
            E::rage::invEquipCarryBag(pedPtr, kBags[bi]);
            pushToast(sel->label + " equipped " + wardrobe_morphs::carryBagLabels()[bi]);
            return true;
        }
        case ActionId::SceneNpcMorphAthletic:
        case ActionId::SceneNpcMorphHulk:
        case ActionId::SceneNpcMorphCurvy:
        case ActionId::SceneNpcMorphReset: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel || sel->kind != 1 || !sel->ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(sel->ent)) return true;
            void* pedPtr = E::rage::resolveEntityPtr(sel->ent);
            const auto& morphs = catalog::bodyMorphs();
            if (!pedPtr || morphs.empty()) { pushToast("Body morphs catalog loading..."); return true; }
            for (const auto& m : morphs) {
                float val = 0.0f;
                if (act == ActionId::SceneNpcMorphAthletic) {
                    if (m.name.find("Abs") != std::string::npos || m.name.find("Shoulders") != std::string::npos ||
                        m.name.find("Chest") != std::string::npos || m.name.find("Bicep") != std::string::npos ||
                        m.name.find("Back") != std::string::npos) val = 0.75f;
                    else if (m.name.find("Waist") != std::string::npos || m.name.find("Belly") != std::string::npos) val = -0.35f;
                } else if (act == ActionId::SceneNpcMorphHulk) {
                    if (m.name.find("Waist") != std::string::npos || m.name.find("Belly") != std::string::npos) val = 0.25f;
                    else val = std::min(1.35f, m.maxVal);
                } else if (act == ActionId::SceneNpcMorphCurvy) {
                    if (m.name.find("Hip") != std::string::npos || m.name.find("Thigh") != std::string::npos ||
                        m.name.find("Butt") != std::string::npos || m.name.find("Chest") != std::string::npos ||
                        m.name.find("Breast") != std::string::npos) val = 1.0f;
                    else if (m.name.find("Waist") != std::string::npos) val = -0.55f;
                }
                E::rage::setPedBodyMorph(pedPtr, m.exprHash, val);
            }
            E::rage::applyPedBodyMorphs(pedPtr);
            pushToast(sel->label + " Morph -> " +
                (act == ActionId::SceneNpcMorphHulk ? "Hulk" :
                 act == ActionId::SceneNpcMorphCurvy ? "Curvy" :
                 act == ActionId::SceneNpcMorphAthletic ? "Athletic" : "Reset"));
            return true;
        }
        case ActionId::SceneNpcApplyMoveStyle: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel || sel->kind != 1 || !sel->ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(sel->ent)) return true;
            void* pedPtr = E::rage::resolveEntityPtr(sel->ent);
            if (!pedPtr) return true;
            static constexpr uint32_t kStyles[6] = {
                0u, E::rage::hashes::kLocoStairs, E::rage::hashes::kLocoStyleA,
                E::rage::hashes::kLocoStyleB, E::rage::hashes::kLocoStyleC, E::rage::hashes::kLocoStyleD
            };
            int mi = std::clamp(s.sceneNpcMoveIdx, 0, 5);
            if (mi == 0) E::rage::resetPedMovementStyle(pedPtr);
            else         E::rage::setPedMovementStyle(pedPtr, kStyles[mi]);
            pushToast(sel->label + " Walk Style -> " + wardrobe_morphs::moveStyleLabels()[mi]);
            return true;
        }
        case ActionId::SceneNpcCleanDamage: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel || (sel->kind != 1 && sel->kind != 2) || !sel->ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(sel->ent)) return true;
            if (void* pedPtr = E::rage::resolveEntityPtr(sel->ent)) {
                E::rage::pedCleanDamage(pedPtr);
                E::rage::pedReplenishSilent(pedPtr);
            }
            pushToast("Cleaned blood/damage & healed " + sel->label);
            return true;
        }
        case ActionId::SceneAnimalSwapBreed: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel || sel->kind != 2) { pushToast("Select an Animal in the Outliner first"); return true; }
            uint32_t newH32 = 0; uint64_t newK64 = 0; uint32_t newPk = 0; std::string newLbl;
            if (!spawner::getFullPoolModel(2, s.sceneAnimalBreedIdx, newH32, newK64, newPk, newLbl) || newH32 == 0u) {
                pushToast("Animal pool still loading...");
                return true;
            }
            const Vec3 pos    = (sel->ent.valid() && N::ENTITY::DOES_ENTITY_EXIST(sel->ent))
                              ? N::ENTITY::GET_ENTITY_COORDS(sel->ent, true) : sel->stagedPos;
            const Vec3 rot    = sel->stagedRot;
            const bool frz    = sel->frozen;
            const bool inv    = sel->invincible;
            const int  fac    = sel->factionIdx;
            const int  rol    = sel->roleIdx;
            const float sxy   = sel->scaleXY;
            const float sz    = sel->scaleZ;
            const int oldIdx  = std::clamp(s.sceneSelectedIdx, 0, static_cast<int>(g_items.size()) - 1);
            const int oldUid  = g_items[oldIdx].uid;
            if (g_scenScan.active && g_scenScan.uid == oldUid) g_scenScan.active = false;
            if (sel->ent.valid()) deleteEntitySafe(sel->ent);
            g_items.erase(g_items.begin() + oldIdx);
            int uid = queueSceneItem(2, newH32, newLbl, pos, rot, frz, inv, -1, -1, fac, rol, 0);
            if (uid > 0) {
                if (SceneItem* nw = findItemByUid(uid)) { nw->scaleXY = sxy; nw->scaleZ = sz; }
                s.sceneSelectedIdx = std::max(0, static_cast<int>(g_items.size()) - 1);
                g_lastSelectedUid = -1;
                pushToast("Swapped Animal Breed -> " + newLbl);
            } else {
                if (g_items.empty()) s.sceneSelectedIdx = 0;
                else if (s.sceneSelectedIdx >= static_cast<int>(g_items.size())) s.sceneSelectedIdx = static_cast<int>(g_items.size()) - 1;
                g_lastSelectedUid = -1;
                rebuildOutlinerLocked();
                pushToast("Animal breed swap failed (spawn queue busy)");
            }
            return true;
        }
        case ActionId::SceneAnimalPlayVocal: {
            SceneItem* sel = getSelectedItem(s);
            if (!sel || sel->kind != 2 || !sel->ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(sel->ent)) return true;
            // Exact 1:1 alignment with wardrobe_morphs::animalVocalLabels() (13 verified GTA VI hashes)
            static constexpr uint32_t kAniVocHashes[13] = {
                0xD34E35C6u, 0xA8DC20C1u, 0x530EB520u, 0xDD01E784u, 0xC2A65A23u,
                0x6273D2EDu, 0xE91F183Cu, 0xB695B5B5u, 0xD8AC1E3Au, 0xD1956683u,
                0x891F66F7u, 0x71C21326u, 0x61F50DC0u
            };
            int vi = std::clamp(s.sceneAnimalVocalIdx, 0, 12);
            void* pedPtr = E::rage::resolveEntityPtr(sel->ent);
            bool okV = pedPtr && E::rage::playAnimalVocalization(pedPtr, kAniVocHashes[vi]);
            pushToast(sel->label + (okV ? " vocal: " : " vocalized: ") + wardrobe_morphs::animalVocalLabels()[vi]);
            return true;
        }
        case ActionId::SceneJumpInteriorMlo: {
            std::string mloName; Vec3 mloPos{};
            if (!meta_tuning::getSelectedInterior(s.metaInteriorIdx, mloName, mloPos)) {
                pushToast("MLO interiors pack still loading...");
                return true;
            }
            N::WORLD::REQUEST_COLLISION_AT_COORD(mloPos);
            Vec3 dest{ mloPos.x, mloPos.y, mloPos.z + 1.2f };
            if (s.sceneStudioCam) {
                g_studioCamPos = dest;
                N::STREAMING::SET_FOCUS_POS_AND_VEL(dest, Vec3{ 0, 0, 0 });
            } else {
                N::ENTITY::SET_ENTITY_COORDS(playerPed, dest, false, false, false, false);
            }
            pushToast("Studio jumped to MLO: " + mloName);
            return true;
        }
        case ActionId::SceneSpawnShadesObject: {
            uint32_t objHash = 0; std::string objName;
            if (!meta_tuning::getSelectedObject(s.metaObjGroupIdx, s.metaObjIdx, objHash, objName)) {
                pushToast("26,531 Objects pack still loading...");
                return true;
            }
            Vec3 pos = (s.sceneStudioCam && g_reticleValid) ? g_reticleWorldPos
                     : vAdd(s.sceneStudioCam ? g_studioCamPos : pPos, vMul(camForwardRad(), 6.0f));
            float gz = pos.z;
            if (s.sceneBBoxSnapOnPlace && N::WORLD::GET_GROUND_Z_FOR_3D_COORD(Vec3{ pos.x, pos.y, pos.z + 6.0f }, 0, &gz) != 0) {
                float zOff = 0.0f;
                if (const auto* info = shades::sdata::findObjectByHash(objHash)) zOff = -info->minZ;
                pos.z = gz + zOff;
            }
            int uid = queueSceneItem(3, objHash, objName, pos, Vec3{ 0.0f, 0.0f, s.scenePlaceHeading }, s.scenePlaceFrozen, s.scenePlaceInvincible);
            if (uid > 0) {
                if (s.sceneBlueprintMode && s.sceneBpAutoAttachPlace && g_activeBpRootUid > 0) {
                    if (SceneItem* par = findItemByUid(g_activeBpRootUid)) {
                        if (par->kind != 4 && par->uid != uid) {
                            if (SceneItem* ch = findItemByUid(uid)) {
                                ch->parentUid = par->uid;
                                ch->attachBoneIdx = 0;
                                ch->attachCollision = false;
                                ch->attachOff = Vec3{ 0.0f, 0.0f, 0.0f };
                                ch->attachRot = Vec3{ 0.0f, 0.0f, 0.0f };
                                ch->attachPending = true;
                                par->isBlueprintRoot = true;
                            }
                        }
                    }
                }
                s.sceneSelectedIdx = std::max(0, static_cast<int>(g_items.size()) - 1);
                g_lastSelectedUid = -1;
                rebuildOutlinerLocked();
                pushToast("Placed 26k Prop: " + objName);
            } else {
                pushToast("'" + objName + "' not streamed in this area's .ytyp — use Props (Pool) or warp to its MLO");
            }
            return true;
        }
        case ActionId::SceneSaveJsonProject: {
            if (g_items.empty() && g_seqKeyframes.empty()) { pushToast("Place entities or keyframes first"); return true; }
            char path[MAX_PATH];
            int slot = std::clamp(s.sceneJsonSlotIdx, 0, 19) + 1;
            std::snprintf(path, sizeof(path), "%s\\project_%d.shades.json", getScenesDir().c_str(), slot);
            bool ok = saveJsonProject(s, path);
            pushToast(ok ? ("Saved project_" + std::to_string(slot) + ".shades.json (" + std::to_string(g_items.size()) + " ents, " + std::to_string(g_seqKeyframes.size()) + " KFs)") : "Failed to save .shades.json");
            return true;
        }
        case ActionId::SceneLoadJsonProject: {
            char path[MAX_PATH];
            int slot = std::clamp(s.sceneJsonSlotIdx, 0, 19) + 1;
            std::snprintf(path, sizeof(path), "%s\\project_%d.shades.json", getScenesDir().c_str(), slot);
            bool ok = loadJsonProject(path, s, playerPed);
            pushToast(ok ? ("Loaded project_" + std::to_string(slot) + ".shades.json (" + std::to_string(g_items.size()) + " ents)") : "project_" + std::to_string(slot) + ".shades.json not found");
            return true;
        }

        default:
            return false;
    }
}

void shutdown() {
    spawner::clearSceneSpawnQueue();
    if (g_prevStudioCam) {
        N::STREAMING::CLEAR_FOCUS();
        Ped pl = N::PLAYER::PLAYER_PED_ID();
        if (pl.valid() && N::ENTITY::DOES_ENTITY_EXIST(pl)) {
            if (g_hasSavedPlayerPos) {
                N::ENTITY::SET_ENTITY_COORDS_NO_OFFSET(pl, g_savedPlayerPos);
            }
            N::ENTITY::SET_ENTITY_COMPLETELY_DISABLE_COLLISION(pl, true, true);
            N::ENTITY::SET_ENTITY_VISIBLE(pl, true);
            N::ENTITY::FREEZE_ENTITY_POSITION(pl, false);
        }
        g_prevStudioCam = false;
    }
    N::WEATHER::SET_WEATHER_LOCK(false);
    if (std::fabs(g_prevSlowMo - 1.0f) > 0.02f) {
        N::WORLD::SET_TIME_SCALE(1.0f);
        g_prevSlowMo = 1.0f;
    }
    for (auto& it : g_items) {
        if (it.kind != 4 && it.ent.valid()) deleteEntitySafe(it.ent);
    }
    g_items.clear();
    g_undoStack.clear();
    g_redoStack.clear();
    g_seqKeyframes.clear();
    g_seqPlaying = false;
    g_seqPlayTime = 0.0f;
    g_voiceScan.active = false;
    g_scenScan.active = false;
    g_camGliding = false;
}

} // namespace shades::features::scene_creator
