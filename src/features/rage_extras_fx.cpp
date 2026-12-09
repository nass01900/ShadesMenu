#include "features/rage_extras_fx.h"
#include "engine/feature_guard.h"
#include "engine/math_utils.h"
#include "engine/scene_log.h"
#include "data/map_regions.h"
#include "natives.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

using namespace shvi;
namespace N = shvi::natives;
using namespace shades::math;

namespace shades::features::rage_extras {

std::vector<std::string> g_pinSlotLabels = {
    "Pin 1 - empty", "Pin 2 - empty", "Pin 3 - empty", "Pin 4 - empty",
    "Pin 5 - empty", "Pin 6 - empty", "Pin 7 - empty", "Pin 8 - empty"
};

namespace {

// ---- rage.tools natives (hash, confidence) -------------------------------------------------
// Availability is looked up once per native and cached; an absent native turns its feature into a no-op.
struct Native {
    uint64_t hash;
    int8_t   state = -1;   // -1 unknown, 0 missing, 1 available
};
inline bool ready(Native& n) noexcept {
    if (n.state < 0) n.state = shviIsNativeAvailable(n.hash) ? 1 : 0;
    return n.state == 1;
}
template <typename... A>
inline void call(Native& n, A... args) noexcept {
    if (ready(n)) shvi::invoke<void>(n.hash, args...);
}

// PLAYER
Native kHealthBoost   { 0xB47AFE1F79A7F3ABull };  // _SET_PLAYER_HEALTH_BOOST_ACTIVE(Ped, BOOL, BOOL silent)  consensus-3
Native kStaminaBoost  { 0x5C7300FDB87C96D6ull };  // _SET_PLAYER_STAMINA_BOOST_ACTIVE(Ped, BOOL, BOOL silent) consensus-3
Native kAbilityBoost  { 0x21568C7116B0B85Bull };  // _SET_PLAYER_SPECIAL_ABILITY_BOOST_ACTIVE(Ped, BOOL, BOOL) consensus-3
Native kNoiseMult     { 0x77F2547ADB18F370ull };  // SET_PLAYER_NOISE_MULTIPLIER(int player, float)        model-verified
Native kVehDefense    { 0x3D243633C505CAE3ull };  // SET_PLAYER_VEHICLE_DEFENSE_MODIFIER(int player, float) model-verified
// LAW
Native kLawIgnore     { 0x3C5C1656AED113D2ull };  // _SET_LAW_IGNORE_PED(Ped, BOOL)                consensus-3
Native kAmbLawIgnore  { 0xE34DDDDEB5DCE9F9ull };  // _SET_AMBIENT_LAW_IGNORE_PED(Ped, BOOL)        consensus
// AUDIO
Native kSpeechOff     { 0xEF70C8D858ADD389ull };  // _SET_SPEECH_DISABLED_FOR_PED(Ped, BOOL)       consensus-3
Native kPedDrunkAudio { 0xFB20B8A5825E7177ull };  // SET_PED_IS_DRUNK(Ped, BOOL)                   model-verified
Native kDistantSirens { 0x5228E1BFB8B1B049ull };  // DISTANT_COP_CAR_SIRENS(BOOL)                  model-verified
Native kBlipSiren     { 0x73BC36E97F8814A2ull };  // BLIP_SIREN(Vehicle)                           model-verified
// PED grooming / combat
Native kWetFade       { 0xFD9C071918446FC4ull };  // _SET_PED_WETNESS_FADE_TARGET(Ped, float)      verified-high
Native kOutfitWet     { 0xF035151831499B64ull };  // _SET_OUTFIT_WETNESS_LEVEL(Ped, float)         verified-medium
Native kHairWet       { 0x10128FD6A87EE4A5ull };  // _SET_PED_HAIR_WETNESS(Ped, float 0..1)        verified-medium
Native kOutfitDirt    { 0x93CA7214A2F6FBF2ull };  // _SET_OUTFIT_DIRT_LEVEL(Ped, float 0..1)       verified-medium
Native kUnderwaterGun { 0x6442E99B24BDFAB4ull };  // _ALLOW_PED_UNDERWATER_WEAPON_USE(Ped, BOOL)   consensus-3
Native kWeaponBlock   { 0x74A4D9418BADF123ull };  // SET_PED_ENABLE_WEAPON_BLOCKING(Ped, BOOL)     model-verified
// VEHICLE
Native kLeakOil       { 0x00D76C63BC94B752ull };  // SET_VEHICLE_CAN_LEAK_OIL(Vehicle, BOOL)       model-verified
Native kLeakPetrol    { 0x0FF237CD046BCD0Full };  // SET_VEHICLE_CAN_LEAK_PETROL(Vehicle, BOOL)    model-verified
Native kMisfire       { 0xBC58A442E1F84703ull };  // SET_VEHICLE_CAN_ENGINE_MISSFIRE(Vehicle, BOOL) model-verified
Native kDeformWheels  { 0x62DC67671EB57C32ull };  // SET_VEHICLE_CAN_DEFORM_WHEELS(Vehicle, BOOL)  model-verified
Native kOwnedByPlayer { 0x12C6863A44A5C057ull };  // SET_VEHICLE_HAS_BEEN_OWNED_BY_PLAYER(Vehicle, BOOL) corroborated
Native kVehWanted     { 0x61DEA2C9752A9062ull };  // SET_VEHICLE_IS_WANTED(Entity, BOOL)           model-verified
// EVENT / MISC
Native kNoAgitation   { 0xAC6DFA7D490B7DAEull };  // SUPPRESS_AGITATION_EVENTS_NEXT_FRAME()        model-verified
Native kShockRange    { 0xE2BC8358B4D4E576ull };  // _SET_SHOCKING_EVENT_RANGE_MULTIPLIER(float, default 1.0) consensus
Native kSnow          { 0x670513015E5CCC78ull };  // SET_SNOW(float)                               model-verified

constexpr int kPlayerIndex = 0;

inline bool pedAlive(Ped p) { return p.valid() && N::ENTITY::DOES_ENTITY_EXIST(p); }
inline bool vehAlive(Vehicle v) { return v.valid() && N::ENTITY::DOES_ENTITY_EXIST(v); }
inline float clampF(float v, float lo, float hi, float fallback) {
    return std::isfinite(v) ? std::clamp(v, lo, hi) : fallback;
}
inline uint64_t nowMs() { return GetTickCount64(); }

// ---- Edge tracking (only ever touch the game when an option is or was in use) ---------------
Ped     g_lastPed{};
Vehicle g_shieldVeh{}, g_wheelsVeh{};   // vehicle each hardening option is applied to
bool g_prevHealthBuff = false, g_prevStaminaBuff = false, g_prevAbilityBuff = false;
bool g_prevLawIgnore = false, g_prevMuteSpeech = false, g_prevDrunkVoice = false;
bool g_prevUnderwater = false, g_prevNoWeaponBlock = false;
bool g_prevDistantSirens = false, g_prevSnow = false;
float g_appliedNoise = 1.0f, g_appliedVehDef = 1.0f, g_appliedShock = 1.0f, g_appliedSnow = -1.0f;
uint64_t g_nextBuffRefresh = 0, g_nextGroom = 0, g_nextSnowRefresh = 0, g_nextPinInfo = 0;
uint64_t g_clearAllArmedUntil = 0;

// ---- Map Pins --------------------------------------------------------------------------------
SavedPos g_pinSeen[kMaxMapPins]{};
bool     g_pinSeenInit = false;
char     g_pinArea[kMaxMapPins][64]{};
char     g_pinInfo[160] = "No pin in this slot yet - use Drop Pin Here";

bool samePin(const SavedPos& a, const SavedPos& b) {
    return a.valid == b.valid && a.x == b.x && a.y == b.y && a.z == b.z;
}

void rebuildPinLabels(const ShadesState& s) {
    std::vector<std::string> labels;
    labels.reserve(kMaxMapPins);
    for (int i = 0; i < kMaxMapPins; ++i) {
        const SavedPos& p = s.rxMapPins[i];
        if (p.valid && std::isfinite(p.x) && std::isfinite(p.y)) {
            if (!shades::data::describeMapPosition(p.x, p.y, g_pinArea[i], sizeof(g_pinArea[i])))
                std::snprintf(g_pinArea[i], sizeof(g_pinArea[i]), "%.0f, %.0f", p.x, p.y);
        } else {
            g_pinArea[i][0] = '\0';
        }
        char buf[96];
        if (g_pinArea[i][0]) std::snprintf(buf, sizeof(buf), "Pin %d - %s", i + 1, g_pinArea[i]);
        else                 std::snprintf(buf, sizeof(buf), "Pin %d - empty", i + 1);
        labels.emplace_back(buf);
        g_pinSeen[i] = p;
    }
    std::lock_guard<std::mutex> lk(g_mutex);
    g_pinSlotLabels = std::move(labels);
}

int selectedPin(const ShadesState& s) { return std::clamp(s.rxPinIdx, 0, kMaxMapPins - 1); }

void formatDistance(char* out, size_t n, float meters) {
    if (meters >= 1000.0f) std::snprintf(out, n, "%.1f km", meters / 1000.0f);
    else                   std::snprintf(out, n, "%.0f m", meters);
}

void updatePinInfo(const ShadesState& s, Vec3 pPos) {
    const int i = selectedPin(s);
    const SavedPos& p = s.rxMapPins[i];
    if (!p.valid) {
        std::snprintf(g_pinInfo, sizeof(g_pinInfo), "Pin %d is empty - Drop Pin Here or Pin Current Waypoint", i + 1);
        return;
    }
    const float dx = p.x - pPos.x, dy = p.y - pPos.y;
    char dist[24];
    formatDistance(dist, sizeof(dist), std::sqrt(dx * dx + dy * dy));
    std::snprintf(g_pinInfo, sizeof(g_pinInfo), "Pin %d - %s - %s away", i + 1,
        g_pinArea[i][0] ? g_pinArea[i] : "Unknown area", dist);
}

// ---- Feature appliers ------------------------------------------------------------------------
void applyBuffs(Ped player, bool health, bool stamina, bool ability) {
    if (health)  call(kHealthBoost,  player, true, true);
    if (stamina) call(kStaminaBoost, player, true, true);
    if (ability) call(kAbilityBoost, player, true, true);
}

void applyEngineShield(Vehicle v, bool on) {
    call(kLeakOil, v, !on);
    call(kLeakPetrol, v, !on);
    call(kMisfire, v, !on);
}

} // namespace

// =============================================================================================
void cleanOutfitNow(Ped player) {
    if (!pedAlive(player)) return;
    call(kWetFade, player, 0.0f);
    call(kOutfitWet, player, 0.0f);
    call(kHairWet, player, 0.0f);
    call(kOutfitDirt, player, 0.0f);
}

void markVehicleLegit(Vehicle veh) {
    if (!vehAlive(veh)) return;
    call(kOwnedByPlayer, veh, true);
    call(kVehWanted, veh, false);
}

bool selectedPinTarget(const ShadesState& s, Vec3& out, bool& probeGround) {
    const SavedPos& p = s.rxMapPins[selectedPin(s)];
    if (!p.valid || !std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) return false;
    out = Vec3{ p.x, p.y, p.z, 0.0f };
    probeGround = std::fabs(p.z) < 0.01f;   // pinned from the map: height unknown
    return true;
}

void tick(ShadesState& s, HudSnapshot& snap, Ped player, Vehicle veh, bool inVeh, Vec3 pPos) {
    const uint64_t now = nowMs();
    const bool pedOk = pedAlive(player);

    // A new player ped (respawn / character swap) loses per-ped flags: re-apply the ones in use.
    const bool pedChanged = pedOk && !(player == g_lastPed);
    if (pedOk) g_lastPed = player;

    if (pedOk) {
        // ---- Buffs (re-applied every 10 s so they survive the game's own buff timers) ----
        const bool anyBuff = s.rxHealthBuff || s.rxStaminaBuff || s.rxAbilityBuff;
        if (FG_SCOPE(s.rxHealthBuff); s.rxHealthBuff != g_prevHealthBuff) {
            call(kHealthBoost, player, s.rxHealthBuff, true);
            g_prevHealthBuff = s.rxHealthBuff;
        }
        if (FG_SCOPE(s.rxStaminaBuff); s.rxStaminaBuff != g_prevStaminaBuff) {
            call(kStaminaBoost, player, s.rxStaminaBuff, true);
            g_prevStaminaBuff = s.rxStaminaBuff;
        }
        if (FG_SCOPE(s.rxAbilityBuff); s.rxAbilityBuff != g_prevAbilityBuff) {
            call(kAbilityBoost, player, s.rxAbilityBuff, true);
            g_prevAbilityBuff = s.rxAbilityBuff;
        }
        if (anyBuff && (pedChanged || now >= g_nextBuffRefresh)) {
            if (FG_SCOPE(s.rxHealthBuff); true) applyBuffs(player, s.rxHealthBuff, s.rxStaminaBuff, s.rxAbilityBuff);
            g_nextBuffRefresh = now + 10000;
        }

        // ---- Law / voice / weapon handling flags (edge + re-apply on a new ped) ----
        if (FG_SCOPE(s.rxLawIgnore); s.rxLawIgnore != g_prevLawIgnore || (s.rxLawIgnore && pedChanged)) {
            call(kLawIgnore, player, s.rxLawIgnore);
            call(kAmbLawIgnore, player, s.rxLawIgnore);
            g_prevLawIgnore = s.rxLawIgnore;
        }
        if (FG_SCOPE(s.rxMuteSpeech); s.rxMuteSpeech != g_prevMuteSpeech || (s.rxMuteSpeech && pedChanged)) {
            call(kSpeechOff, player, s.rxMuteSpeech);
            g_prevMuteSpeech = s.rxMuteSpeech;
        }
        if (FG_SCOPE(s.rxDrunkVoice); s.rxDrunkVoice != g_prevDrunkVoice || (s.rxDrunkVoice && pedChanged)) {
            call(kPedDrunkAudio, player, s.rxDrunkVoice);
            g_prevDrunkVoice = s.rxDrunkVoice;
        }
        if (FG_SCOPE(s.rxUnderwaterGuns); s.rxUnderwaterGuns != g_prevUnderwater || (s.rxUnderwaterGuns && pedChanged)) {
            call(kUnderwaterGun, player, s.rxUnderwaterGuns);
            g_prevUnderwater = s.rxUnderwaterGuns;
        }
        if (FG_SCOPE(s.rxNoWeaponBlock); s.rxNoWeaponBlock != g_prevNoWeaponBlock || (s.rxNoWeaponBlock && pedChanged)) {
            call(kWeaponBlock, player, !s.rxNoWeaponBlock);
            g_prevNoWeaponBlock = s.rxNoWeaponBlock;
        }

        // ---- Stay Clean & Dry (twice a second; nothing to restore when switched off) ----
        if (FG_SCOPE(s.rxStayCleanDry); s.rxStayCleanDry && now >= g_nextGroom) {
            cleanOutfitNow(player);
            g_nextGroom = now + 500;
        }
    }

    // ---- Player-wide multipliers (sliders; applied only when moved, 1.0 = game default) ----
    const float noise = clampF(s.rxNoiseMult, 0.0f, 2.0f, 1.0f);
    if (std::fabs(noise - g_appliedNoise) > 0.001f) { call(kNoiseMult, kPlayerIndex, noise); g_appliedNoise = noise; }
    const float vdef = clampF(s.rxVehDefense, 0.1f, 2.0f, 1.0f);
    if (std::fabs(vdef - g_appliedVehDef) > 0.001f) { call(kVehDefense, kPlayerIndex, vdef); g_appliedVehDef = vdef; }
    const float shock = clampF(s.rxShockRange, 0.0f, 3.0f, 1.0f);
    if (std::fabs(shock - g_appliedShock) > 0.001f) { call(kShockRange, shock); g_appliedShock = shock; }

    // ---- Vehicle hardening (applied to each vehicle you get into while on) ----
    // g_shieldVeh / g_wheelsVeh = the car the setting is currently applied to; switching off restores it.
    const bool vOk = inVeh && vehAlive(veh);
    if (FG_SCOPE(s.rxEngineShield); s.rxEngineShield || g_shieldVeh.valid()) {
        if (s.rxEngineShield) {
            if (vOk && !(veh == g_shieldVeh)) { applyEngineShield(veh, true); g_shieldVeh = veh; }
        } else {
            if (vehAlive(g_shieldVeh)) applyEngineShield(g_shieldVeh, false);
            g_shieldVeh = Vehicle{};
        }
    }
    if (FG_SCOPE(s.rxRigidWheels); s.rxRigidWheels || g_wheelsVeh.valid()) {
        if (s.rxRigidWheels) {
            if (vOk && !(veh == g_wheelsVeh)) { call(kDeformWheels, veh, false); g_wheelsVeh = veh; }
        } else {
            if (vehAlive(g_wheelsVeh)) call(kDeformWheels, g_wheelsVeh, true);
            g_wheelsVeh = Vehicle{};
        }
    }

    // ---- World: crowd mood, distant sirens, snow ----
    if (FG_SCOPE(s.rxPolitePeds); s.rxPolitePeds) call(kNoAgitation);
    if (FG_SCOPE(s.rxDistantSirens); s.rxDistantSirens != g_prevDistantSirens) {
        call(kDistantSirens, s.rxDistantSirens);
        g_prevDistantSirens = s.rxDistantSirens;
    }
    if (FG_SCOPE(s.rxSnowCover); s.rxSnowCover) {
        const float amt = clampF(s.rxSnowAmount, 0.0f, 1.0f, 0.6f);
        if (!g_prevSnow || std::fabs(amt - g_appliedSnow) > 0.001f || now >= g_nextSnowRefresh) {
            if (!g_prevSnow) shades::engine::scene_log::event("rx_snow", "on amount=%.2f", amt);
            call(kSnow, amt);
            g_appliedSnow = amt;
            g_nextSnowRefresh = now + 2000;   // the weather system may rewrite it; keep it topped up
        }
        g_prevSnow = true;
    } else if (g_prevSnow) {
        call(kSnow, 0.0f);
        g_prevSnow = false;
        g_appliedSnow = -1.0f;
    }

    // ---- Map Pins: labels, live info, on-screen beacons ----
    bool pinsDirty = !g_pinSeenInit;
    for (int i = 0; i < kMaxMapPins && !pinsDirty; ++i) pinsDirty = !samePin(g_pinSeen[i], s.rxMapPins[i]);
    if (pinsDirty) {
        g_pinSeenInit = true;
        rebuildPinLabels(s);
        g_nextPinInfo = 0;
    }
    if (now >= g_nextPinInfo) { updatePinInfo(s, pPos); g_nextPinInfo = now + 250; }
    std::memcpy(snap.rxPinInfo, g_pinInfo, sizeof(snap.rxPinInfo) < sizeof(g_pinInfo) ? sizeof(snap.rxPinInfo) : sizeof(g_pinInfo));
    snap.rxPinInfo[sizeof(snap.rxPinInfo) - 1] = '\0';

    snap.rxPinBeacons.clear();
    if (FG_SCOPE(s.rxPinBeacons); s.rxPinBeacons) {
        bool anyPin = false;
        for (const auto& p : s.rxMapPins) anyPin = anyPin || p.valid;
        float vp[16]{};
        if (anyPin && shviGetRenderViewProj(vp)) {
            const int sel = selectedPin(s);
            for (int i = 0; i < kMaxMapPins; ++i) {
                const SavedPos& p = s.rxMapPins[i];
                if (!p.valid || !std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) continue;
                // Pins taken from the map have no height: float them at the player's height.
                const float z = (std::fabs(p.z) < 0.01f) ? pPos.z : p.z;
                Vec3 wp{ p.x, p.y, z + 1.2f, 0.0f };
                float nx = 0.0f, ny = 0.0f;
                if (!worldToScreenNorm(vp, wp, nx, ny)) continue;
                EspItem e;
                e.sx = nx; e.sy = ny;
                e.dist = vDist(wp, pPos);
                e.kind = i;                       // slot index
                e.hp = (i == sel) ? 1 : 0;        // 1 = selected pin (drawn highlighted)
                if (g_pinArea[i][0]) std::snprintf(e.label, sizeof(e.label), "PIN %d  %s", i + 1, g_pinArea[i]);
                else                 std::snprintf(e.label, sizeof(e.label), "PIN %d", i + 1);
                snap.rxPinBeacons.push_back(e);
            }
        }
    }
}

bool handleAction(ActionId act, ShadesState& s, Ped player, Vehicle veh, bool inVeh, Vec3 pPos) {
    char msg[160];
    const int i = selectedPin(s);
    switch (act) {
        case ActionId::RxPinDropHere: {
            if (!pedAlive(player)) { pushToast("Player not ready - try again in a moment"); return true; }
            s.rxMapPins[i] = SavedPos{ true, pPos.x, pPos.y, pPos.z };
            char area[64];
            if (!shades::data::describeMapPosition(pPos.x, pPos.y, area, sizeof(area))) std::snprintf(area, sizeof(area), "here");
            std::snprintf(msg, sizeof(msg), "Pin %d dropped - %s", i + 1, area);
            pushToast(msg);
            return true;
        }
        case ActionId::RxPinFromWaypoint: {
            if (!N::MAP::IS_WAYPOINT_ACTIVE()) { pushToast("Set a waypoint on the map first, then pin it"); return true; }
            Vec3 wp = N::MAP::GET_WAYPOINT_COORDS();
            if (!std::isfinite(wp.x) || !std::isfinite(wp.y)) { pushToast("Waypoint position unavailable"); return true; }
            s.rxMapPins[i] = SavedPos{ true, wp.x, wp.y, std::isfinite(wp.z) ? wp.z : 0.0f };
            std::snprintf(msg, sizeof(msg), "Pin %d saved from your map waypoint", i + 1);
            pushToast(msg);
            return true;
        }
        case ActionId::RxPinRoute: {
            const SavedPos& p = s.rxMapPins[i];
            if (!p.valid) { std::snprintf(msg, sizeof(msg), "Pin %d is empty - drop a pin first", i + 1); pushToast(msg); return true; }
            N::MAP::_SET_NEW_WAYPOINT(p.x, p.y);
            const float dx = p.x - pPos.x, dy = p.y - pPos.y;
            char dist[24];
            formatDistance(dist, sizeof(dist), std::sqrt(dx * dx + dy * dy));
            std::snprintf(msg, sizeof(msg), "GPS route set to Pin %d (%s)", i + 1, dist);
            pushToast(msg);
            return true;
        }
        case ActionId::RxPinClear: {
            if (!s.rxMapPins[i].valid) { std::snprintf(msg, sizeof(msg), "Pin %d is already empty", i + 1); pushToast(msg); return true; }
            s.rxMapPins[i] = SavedPos{};
            std::snprintf(msg, sizeof(msg), "Pin %d removed", i + 1);
            pushToast(msg);
            return true;
        }
        case ActionId::RxPinClearAll: {
            int used = 0;
            for (const auto& p : s.rxMapPins) used += p.valid ? 1 : 0;
            if (used == 0) { pushToast("No pins to remove"); return true; }
            const uint64_t now = nowMs();
            if (now > g_clearAllArmedUntil) {
                g_clearAllArmedUntil = now + 4000;
                std::snprintf(msg, sizeof(msg), "Press again within 4 s to remove all %d pins", used);
                pushToast(msg);
                return true;
            }
            g_clearAllArmedUntil = 0;
            for (auto& p : s.rxMapPins) p = SavedPos{};
            std::snprintf(msg, sizeof(msg), "Removed all %d pins", used);
            pushToast(msg);
            return true;
        }
        case ActionId::RxSirenChirp: {
            if (!inVeh || !vehAlive(veh)) { pushToast("Get in a police or emergency vehicle first"); return true; }
            if (!ready(kBlipSiren)) { pushToast("Siren chirp is not available in this game build"); return true; }
            call(kBlipSiren, veh);
            return true;
        }
        default:
            return false;
    }
}

void shutdownRestore(Ped player) {
    const bool pedOk = pedAlive(player);
    if (pedOk) {
        if (g_prevHealthBuff)    call(kHealthBoost, player, false, true);
        if (g_prevStaminaBuff)   call(kStaminaBoost, player, false, true);
        if (g_prevAbilityBuff)   call(kAbilityBoost, player, false, true);
        if (g_prevLawIgnore)     { call(kLawIgnore, player, false); call(kAmbLawIgnore, player, false); }
        if (g_prevMuteSpeech)    call(kSpeechOff, player, false);
        if (g_prevDrunkVoice)    call(kPedDrunkAudio, player, false);
        if (g_prevUnderwater)    call(kUnderwaterGun, player, false);
        if (g_prevNoWeaponBlock) call(kWeaponBlock, player, true);
    }
    if (std::fabs(g_appliedNoise - 1.0f) > 0.001f)  call(kNoiseMult, kPlayerIndex, 1.0f);
    if (std::fabs(g_appliedVehDef - 1.0f) > 0.001f) call(kVehDefense, kPlayerIndex, 1.0f);
    if (std::fabs(g_appliedShock - 1.0f) > 0.001f)  call(kShockRange, 1.0f);
    if (g_prevDistantSirens) call(kDistantSirens, false);
    if (g_prevSnow)          call(kSnow, 0.0f);
    g_prevHealthBuff = g_prevStaminaBuff = g_prevAbilityBuff = false;
    g_prevLawIgnore = g_prevMuteSpeech = g_prevDrunkVoice = false;
    g_prevUnderwater = g_prevNoWeaponBlock = false;
    if (vehAlive(g_shieldVeh)) applyEngineShield(g_shieldVeh, false);
    if (vehAlive(g_wheelsVeh)) call(kDeformWheels, g_wheelsVeh, true);
    g_prevDistantSirens = g_prevSnow = false;
    g_appliedNoise = g_appliedVehDef = g_appliedShock = 1.0f;
    g_appliedSnow = -1.0f;
    g_lastPed = Ped{};
    g_shieldVeh = Vehicle{};
    g_wheelsVeh = Vehicle{};
}

} // namespace shades::features::rage_extras
