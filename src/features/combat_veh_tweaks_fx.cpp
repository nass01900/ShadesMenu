#include "features/combat_veh_tweaks_fx.h"
#include "engine/sig_scan.h"
#include "engine/gamepad.h"
#include "natives.h"
#include "data/gta6_tables.h"
#include "data/nod_presets_extra.h"
#include "data/world_presets.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>

using namespace shvi;
namespace N = shvi::natives;
namespace E = shades::engine;

namespace shades::features::combat_veh_tweaks {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kDeg2Rad = kPi / 180.0f;

// ============================================================================
// 1. Verified 15-Entry Engine Tweaks Singleton RVA Table (from GTA6.dll 0x180364650)
// ============================================================================
struct TweakSingleton {
    uint32_t  classHash;
    uintptr_t rva;
    bool      isPtrToObj; // true if [base+rva] holds a pointer to singleton; false if inline
};

static constexpr TweakSingleton kTweakSingletons[] = {
    { 0x97B2C738u, 0x9299678ULL, false }, // Verified inline via LEA at base+0x3BA566A (not ptr-to-ptr!)
    { 0xE058EEDBu, 0xA9AD760ULL, false },
    { 0x748B42C9u, 0x9E33DA8ULL, false },
    { 0x3DB88B3Bu, 0xA950520ULL, false },
    { 0xA982A82Bu, 0x9E38C60ULL, false },
    { 0x5CB71AE1u, 0x7ED1000ULL, false },
    { 0x5370A5FCu, 0xA94B7B0ULL, false },
    { 0x5DC20934u, 0xA020DA8ULL, false },
    { 0x1D0F2ADDu, 0x7ED6050ULL, false },
    { 0xD7F8CD68u, 0x92DCD10ULL, false },
    { 0xE1D620F2u, 0x91AD840ULL, false },
    { 0x40A68603u, 0x78B2050ULL, false },
    { 0xE3DE9C47u, 0x91AD820ULL, false },
    { 0xF2DFAEEDu, 0x77B16F0ULL, false },
    { 0x3CA9705Cu, 0x9E440C0ULL, false },
};

struct TweakBackup {
    bool      applied = false;
    bool      saved   = false;
    uintptr_t baseObj = 0;
    uint32_t  origVals[6]{};
};

constexpr size_t kNumTweaks = sizeof(data::kEngineTweaks) / sizeof(data::kEngineTweaks[0]);
static std::array<TweakBackup, kNumTweaks> g_twBackups{};

static uintptr_t resolveTweakObj(uint32_t classHash) {
    uintptr_t base = E::mainModule().base;
    if (!base) return 0;
    for (const auto& s : kTweakSingletons) {
        if (s.classHash == classHash) {
            uintptr_t addr = base + s.rva;
            if (!E::isReadable(addr, 8)) return 0;
            if (s.isPtrToObj) {
                uintptr_t ptr = 0;
                if (!E::safeRead<uintptr_t>(addr, ptr) || ptr < 0x10000ULL) return 0;
                return ptr;
            }
            return addr;
        }
    }
    return 0;
}

static void applyOneTweak(size_t idx, bool wantActive) {
    if (idx >= kNumTweaks) return;
    const auto& def = data::kEngineTweaks[idx];
    auto& bk = g_twBackups[idx];

    if (!wantActive) {
        if (bk.applied && bk.saved && bk.baseObj) {
            for (uint32_t j = 0; j < def.opCount && j < 6; ++j) {
                const auto& op = def.ops[j];
                uintptr_t dst = bk.baseObj + op.offset;
                if (op.size == 1) {
                    uint8_t b = static_cast<uint8_t>(bk.origVals[j] & 0xFFu);
                    E::safeWrite<uint8_t>(dst, b);
                } else if (op.size == 4) {
                    E::safeWrite<uint32_t>(dst, bk.origVals[j]);
                }
            }
            bk.applied = false;
        }
        return;
    }

    uintptr_t obj = resolveTweakObj(def.classHash);
    if (!obj) return;
    if (!bk.saved || bk.baseObj != obj) {
        bk.baseObj = obj;
        bool ok = true;
        for (uint32_t j = 0; j < def.opCount && j < 6; ++j) {
            const auto& op = def.ops[j];
            uint32_t tmp = 0;
            if (op.size == 1) {
                uint8_t b = 0;
                ok &= E::safeRead<uint8_t>(obj + op.offset, b);
                tmp = b;
            } else if (op.size == 4) {
                ok &= E::safeRead<uint32_t>(obj + op.offset, tmp);
            }
            bk.origVals[j] = tmp;
        }
        if (!ok) return;
        bk.saved = true;
    }

    for (uint32_t j = 0; j < def.opCount && j < 6; ++j) {
        const auto& op = def.ops[j];
        uintptr_t dst = obj + op.offset;
        if (op.kind == 0 && op.size == 4) {
            E::safeWrite<float>(dst, op.fVal);
        } else if (op.size == 1) {
            uint8_t b = static_cast<uint8_t>(op.iVal & 0xFF);
            E::safeWrite<uint8_t>(dst, b);
        } else if (op.size == 4) {
            E::safeWrite<int32_t>(dst, op.iVal);
        }
    }
    bk.applied = true;
}

// ============================================================================
// 2. Ray-Tracing Engine Flag Controls (GfxFx::ProveRt verified sites)
// ============================================================================
struct RtState {
    bool checked = false;
    uintptr_t rtReflFlagAddr = 0;
    uintptr_t rtGiFlagAddr   = 0;
    bool reflSaved = false, giSaved = false;
    uint8_t reflOrig = 1, giOrig = 1;
    bool reflOffApplied = false, giOffApplied = false;
};
static RtState g_rt;

static void probeRtFlags() {
    if (g_rt.checked) return;
    uintptr_t base = E::mainModule().base;
    if (!base) return;
    g_rt.checked = true;
    // Verified getter functions at 0x50CDE00 / 0x50CDE10: `8A 05 xx xx xx xx C3` (mov al, [rip+disp]; ret)
    auto resolveGetterFlag = [&](uintptr_t rva) -> uintptr_t {
        uintptr_t fn = base + rva;
        uint8_t b[7]{};
        if (!E::safeReadBytes(fn, b, 7)) return 0;
        if (b[0] == 0x8A && b[1] == 0x05 && b[6] == 0xC3) {
            uintptr_t target = E::resolveRip(fn, 2, 6);
            uint8_t cur = 0;
            if (E::safeRead<uint8_t>(target, cur) && cur <= 1) return target;
        }
        return 0;
    };
    g_rt.rtReflFlagAddr = resolveGetterFlag(0x50CDE00ULL);
    g_rt.rtGiFlagAddr   = resolveGetterFlag(0x50CDE10ULL);
    char logBuf[128]{};
    std::snprintf(logBuf, sizeof(logBuf), "[ShadesMenu] RT flags: rtRefl=0x%llX rtGi=0x%llX",
        (unsigned long long)g_rt.rtReflFlagAddr, (unsigned long long)g_rt.rtGiFlagAddr);
    shviLog(logBuf);
}

static void syncRtToggle(bool disableFlag, uintptr_t addr, bool& saved, uint8_t& orig, bool& applied) {
    if (!addr) return;
    if (disableFlag) {
        if (!saved) {
            if (!E::safeRead<uint8_t>(addr, orig) || orig > 1) return;
            saved = true;
        }
        uint8_t z = 0;
        E::safeWrite<uint8_t>(addr, z);
        applied = true;
    } else if (applied && saved) {
        E::safeWrite<uint8_t>(addr, orig);
        applied = false;
    }
}

// ============================================================================
// 3. FreeCam, Vehicle Fly, Hitmarker & Triggerbot State
// ============================================================================
static bool  g_prevFreeCam = false;
static Vec3  g_freeCamPos{};
static float g_freeCamYaw = 0.0f;
static float g_freeCamPitch = 0.0f;
static bool  g_prevVehFly = false;
static bool  g_prevThermal = false;
static int   g_hitmarkerTicks = 0;
static int   g_triggerCooldown = 0;
static shades::engine::gamepad::PadTracker g_padTracker;

static Vec3 camForward() {
    // GET_GAMEPLAY_CAM_ROT(2) returns RADIANS in GTA VI (verified from NodMenu.asi)!
    Vec3 rot = N::CAMERA::GET_GAMEPLAY_CAM_ROT(2);
    float rx = rot.x, rz = rot.z, cx = std::cos(rx);
    return Vec3{ -std::sin(rz) * cx, std::cos(rz) * cx, std::sin(rx) };
}

} // anonymous namespace

void tick(ShadesState& s, HudSnapshot& snap, Ped playerPed, Vehicle veh, Vec3 pPos, float pHeading) {
    if (!playerPed.valid()) return;

    // ---- A. All 24 Engine Tweaks (zero-overhead when OFF; avoids per-frame VirtualQuery!) ----
    bool anyAimTweakOn = false;
    int activeTweaks = 0;
    for (size_t i = 0; i < kNumTweaks && i < 25; ++i) {
        if (s.engineTweaks[i]) {
            ++activeTweaks;
            if (data::kEngineTweaks[i].aimOnly) anyAimTweakOn = true;
        }
    }
    const bool isAiming = anyAimTweakOn &&
        (((GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0) || N::PLAYER::IS_PLAYER_FREE_FOCUSING(0));
    static int s_tweakRefreshTick = 0;
    const bool periodicRefresh = (++s_tweakRefreshTick >= 30);
    if (periodicRefresh) s_tweakRefreshTick = 0;
    for (size_t i = 0; i < kNumTweaks && i < 25; ++i) {
        bool enabled = s.engineTweaks[i];
        bool shouldApply = enabled && (!data::kEngineTweaks[i].aimOnly || isAiming);
        if (shouldApply != g_twBackups[i].applied || (shouldApply && periodicRefresh)) {
            applyOneTweak(i, shouldApply);
        }
    }
    snap.activeEngineTweaks = activeTweaks;

    // ---- B. Ray-Tracing Graphics Toggles ----
    probeRtFlags();
    if (s.gfxDisableRtRefl != g_rt.reflOffApplied) {
        syncRtToggle(s.gfxDisableRtRefl, g_rt.rtReflFlagAddr, g_rt.reflSaved, g_rt.reflOrig, g_rt.reflOffApplied);
    }
    if (s.gfxDisableRtGi != g_rt.giOffApplied) {
        syncRtToggle(s.gfxDisableRtGi, g_rt.rtGiFlagAddr, g_rt.giSaved, g_rt.giOrig, g_rt.giOffApplied);
    }

    static bool s_prevHideHud = false;
    if (s.gfxHideHud) {
        N::HUD::_SET_SHOW_INFO_CARD(0, false);
        N::HUD::ENABLE_MOVIE_SUBTITLES(false);
        N::HUD::_UILOG_CLEAR_CACHED_OBJECTIVE();
        if (shviIsNativeAvailable(0xA0EBB943C300E693ULL)) shvi::invoke<void>(0xA0EBB943C300E693ULL, false); // DISPLAY_RADAR
        if (shviIsNativeAvailable(0xA6294919E56FF02AULL)) shvi::invoke<void>(0xA6294919E56FF02AULL, false); // DISPLAY_HUD
        s_prevHideHud = true;
    } else if (s_prevHideHud) {
        N::HUD::_SET_SHOW_INFO_CARD(0, true);
        N::HUD::ENABLE_MOVIE_SUBTITLES(true);
        if (shviIsNativeAvailable(0xA0EBB943C300E693ULL)) shvi::invoke<void>(0xA0EBB943C300E693ULL, true);
        if (shviIsNativeAvailable(0xA6294919E56FF02AULL)) shvi::invoke<void>(0xA6294919E56FF02AULL, true);
        s_prevHideHud = false;
    }
    if (s.gfxThermalVision != g_prevThermal) {
        if (shviIsNativeAvailable(0x7E08924259E08CE0ULL)) {
            shvi::invoke<void>(0x7E08924259E08CE0ULL, s.gfxThermalVision);
        } else {
            N::GRAPHICS::SET_NIGHTVISION(s.gfxThermalVision);
        }
        g_prevThermal = s.gfxThermalVision;
    }

    // ---- C. Advanced Weapons: One-Hit Kill, Non-Lethal, No Recoil/Sway, Triggerbot, Hitmarkers ----
    if (s.wpnNoRecoilSway) {
        N::CAMERA::STOP_GAMEPLAY_CAM_SHAKING(true);
    }
    static bool s_prevWpnDmgMod = false;
    if (s.wpnOneHitKill || s.wpnNonLethal) {
        Hash curWpn = 0;
        if (N::WEAPON::GET_CURRENT_PED_WEAPON(playerPed, &curWpn) && curWpn != 0) {
            N::WEAPON::SET_PED_WEAPON_DAMAGE_MODIFIER(playerPed, curWpn, s.wpnOneHitKill ? 10.0f : 0.05f);
        }
        s_prevWpnDmgMod = true;
    } else if (s_prevWpnDmgMod) {
        Hash curWpn = 0;
        if (N::WEAPON::GET_CURRENT_PED_WEAPON(playerPed, &curWpn) && curWpn != 0) {
            N::WEAPON::SET_PED_WEAPON_DAMAGE_MODIFIER(playerPed, curWpn, 1.0f);
        }
        s_prevWpnDmgMod = false;
    }

    if (g_triggerCooldown > 0) --g_triggerCooldown;
    if (s.wpnTriggerbot || s.wpnOneHitKill || s.wpnNonLethal || s.wpnHitmarkers) {
        Entity aimed{};
        bool hasAimed = N::PLAYER::GET_ENTITY_PLAYER_IS_FREE_AIMING_AT(0, &aimed) && aimed.valid() && N::ENTITY::DOES_ENTITY_EXIST(aimed);

        if (s.wpnTriggerbot && hasAimed && g_triggerCooldown == 0 && aimed != playerPed && N::ENTITY::IS_ENTITY_A_PED(aimed)) {
            if (N::ENTITY::GET_ENTITY_HEALTH(aimed) > 0) {
                N::PAD::SET_CONTROL_VALUE_NEXT_FRAME(0, 0x07CE1E61u, 1.0f); // INPUT_ATTACK
                g_triggerCooldown = 3;
            }
        }

        if (hasAimed && aimed != playerPed && N::PED::IS_PED_SHOOTING(playerPed)) {
            if (s.wpnOneHitKill && N::ENTITY::IS_ENTITY_A_PED(aimed)) {
                N::ENTITY::SET_ENTITY_HEALTH(aimed, 0);
            } else if (s.wpnNonLethal && N::ENTITY::IS_ENTITY_A_PED(aimed)) {
                N::PED::SET_PED_TO_RAGDOLL(aimed, 4000, 6000);
            }
            if (s.wpnHitmarkers) g_hitmarkerTicks = 10;
        }
    }
    if (g_hitmarkerTicks > 0) --g_hitmarkerTicks;
    snap.hitmarkerAlpha = (float)g_hitmarkerTicks / 10.0f;

    // ---- D. Vehicle Fly Mode & Downforce Grip (KB + Full XInput Controller) ----
    const auto& pad = g_padTracker.poll(0.016f);
    const bool allowPadFlight = pad.connected && !g_menuOpen.load();

    if (veh.valid() && N::ENTITY::DOES_ENTITY_EXIST(veh)) {
        if (s.vehFlyMode) {
            N::ENTITY::SET_ENTITY_HAS_GRAVITY(veh, false);
            Vec3 fwd = camForward();
            Vec3 right{ fwd.y, -fwd.x, 0.0f };
            float rLen = std::sqrt(right.x * right.x + right.y * right.y);
            if (rLen > 0.001f) { right.x /= rLen; right.y /= rLen; }

            bool boost = ((GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0) ||
                         (allowPadFlight && (pad.held(E::gamepad::kLeftThumb) || pad.held(E::gamepad::kBtnA)));
            bool slow  = ((GetAsyncKeyState(VK_MENU) & 0x8000) != 0) ||
                         (allowPadFlight && pad.held(E::gamepad::kLeftShoulder));
            float spd = s.vehFlySpeed * (boost ? 2.2f : (slow ? 0.35f : 1.0f));

            float moveFwd = 0.0f, moveRight = 0.0f, moveUp = 0.0f;
            if (GetAsyncKeyState('W') & 0x8000) moveFwd += 1.0f;
            if (GetAsyncKeyState('S') & 0x8000) moveFwd -= 1.0f;
            if (GetAsyncKeyState('D') & 0x8000) moveRight += 1.0f;
            if (GetAsyncKeyState('A') & 0x8000) moveRight -= 1.0f;
            if (GetAsyncKeyState(VK_SPACE) & 0x8000)   moveUp += 1.0f;
            if (GetAsyncKeyState(VK_CONTROL) & 0x8000) moveUp -= 1.0f;
            if (allowPadFlight) {
                moveFwd   += pad.ly;
                moveRight += pad.lx;
                moveUp    += (pad.rt - pad.lt);
            }
            moveFwd   = std::clamp(moveFwd,   -1.0f, 1.0f);
            moveRight = std::clamp(moveRight, -1.0f, 1.0f);
            moveUp    = std::clamp(moveUp,    -1.0f, 1.0f);

            Vec3 vel{
                (fwd.x * moveFwd + right.x * moveRight) * spd,
                (fwd.y * moveFwd + right.y * moveRight) * spd,
                (fwd.z * moveFwd) * spd + moveUp * spd * 0.75f
            };

            N::ENTITY::SET_ENTITY_VELOCITY(veh, vel);
            Vec3 camRot = N::CAMERA::GET_GAMEPLAY_CAM_ROT(2);
            N::ENTITY::SET_ENTITY_ROTATION(veh, Vec3{ camRot.x * 0.4f, 0.0f, camRot.z }, 2, true);
            g_prevVehFly = true;
        } else if (g_prevVehFly) {
            N::ENTITY::SET_ENTITY_HAS_GRAVITY(veh, true);
            g_prevVehFly = false;
        }

        if (s.vehSuperDownforce && !s.vehFlyMode) {
            Vec3 v = N::ENTITY::GET_ENTITY_VELOCITY(veh);
            float hSpd = std::sqrt(v.x * v.x + v.y * v.y);
            if (hSpd > 8.0f) {
                float down = -std::min(2.5f, hSpd * 0.045f * s.vehDownforceMult);
                N::ENTITY::APPLY_FORCE_TO_ENTITY(veh, 1, Vec3{ 0.0f, 0.0f, down }, Vec3{ 0.0f, 0.0f, 0.0f });
            }
        }
    } else if (g_prevVehFly) {
        g_prevVehFly = false;
    }

    // ---- E. True FreeCam (World Focus Flight — KB + Full XInput Controller) ----
    // Yields cleanly to Studio FreeCam if Scene Creator Studio Camera is active.
    if (s.freeCamEnabled && !s.sceneStudioCam) {
        if (!g_prevFreeCam) {
            g_freeCamPos = N::CAMERA::GET_GAMEPLAY_CAM_COORD();
            if (g_freeCamPos.x == 0.0f && g_freeCamPos.y == 0.0f) g_freeCamPos = Vec3{ pPos.x, pPos.y, pPos.z + 2.0f };
            Vec3 rot = N::CAMERA::GET_GAMEPLAY_CAM_ROT(2);
            g_freeCamYaw = rot.z;
            g_freeCamPitch = rot.x;
            N::ENTITY::FREEZE_ENTITY_POSITION(playerPed, true);
            g_prevFreeCam = true;
        }
        Vec3 fwd = camForward();
        Vec3 right{ fwd.y, -fwd.x, 0.0f };
        float rLen = std::sqrt(right.x * right.x + right.y * right.y);
        if (rLen > 0.001f) { right.x /= rLen; right.y /= rLen; }

        bool boost = ((GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0) ||
                     (allowPadFlight && (pad.held(E::gamepad::kLeftThumb) || pad.held(E::gamepad::kBtnA)));
        bool slow  = ((GetAsyncKeyState(VK_MENU) & 0x8000) != 0) ||
                     (allowPadFlight && pad.held(E::gamepad::kLeftShoulder));
        float step = s.freeCamSpeed * 0.04f * (boost ? 2.5f : (slow ? 0.25f : 1.0f));

        float moveFwd = 0.0f, moveRight = 0.0f, moveUp = 0.0f;
        if (GetAsyncKeyState('W') & 0x8000) moveFwd += 1.0f;
        if (GetAsyncKeyState('S') & 0x8000) moveFwd -= 1.0f;
        if (GetAsyncKeyState('D') & 0x8000) moveRight += 1.0f;
        if (GetAsyncKeyState('A') & 0x8000) moveRight -= 1.0f;
        if (GetAsyncKeyState(VK_SPACE) & 0x8000)   moveUp += 1.0f;
        if (GetAsyncKeyState(VK_CONTROL) & 0x8000) moveUp -= 1.0f;
        if (allowPadFlight) {
            moveFwd   += pad.ly;
            moveRight += pad.lx;
            moveUp    += (pad.rt - pad.lt);
        }
        moveFwd   = std::clamp(moveFwd,   -1.0f, 1.0f);
        moveRight = std::clamp(moveRight, -1.0f, 1.0f);
        moveUp    = std::clamp(moveUp,    -1.0f, 1.0f);

        g_freeCamPos.x += (fwd.x * moveFwd + right.x * moveRight) * step;
        g_freeCamPos.y += (fwd.y * moveFwd + right.y * moveRight) * step;
        g_freeCamPos.z += (fwd.z * moveFwd + moveUp) * step;

        N::STREAMING::SET_FOCUS_POS_AND_VEL(g_freeCamPos, Vec3{ 0.0f, 0.0f, 0.0f });
        // Move invisible player smoothly with camera focus so gameplay cam glides freely across the entire map
        N::ENTITY::SET_ENTITY_VISIBLE(playerPed, false);
        N::ENTITY::SET_ENTITY_COMPLETELY_DISABLE_COLLISION(playerPed, false, false);
        N::ENTITY::SET_ENTITY_COORDS_NO_OFFSET(playerPed, g_freeCamPos);
    } else if (g_prevFreeCam) {
        N::STREAMING::CLEAR_FOCUS();
        N::ENTITY::FREEZE_ENTITY_POSITION(playerPed, false);
        if (!s.invisiblePlayer && !s.sceneStudioCam) N::ENTITY::SET_ENTITY_VISIBLE(playerPed, true);
        if (!s.noCollisionPlayer && !s.sceneStudioCam) N::ENTITY::SET_ENTITY_COMPLETELY_DISABLE_COLLISION(playerPed, true, true);
        g_prevFreeCam = false;
    }

    (void)pHeading;
}

bool handleAction(ActionId act, ShadesState& s, Ped playerPed, Vehicle veh, Vec3 pPos, float pHeading) {
    (void)pPos; (void)pHeading;
    switch (act) {
        case ActionId::VehMaxUpgradeAll: {
            if (!veh.valid() || !N::ENTITY::DOES_ENTITY_EXIST(veh)) {
                pushToast("Enter a vehicle first");
                return true;
            }
            N::VEHICLE::SET_VEHICLE_FIXED(veh);
            N::VEHICLE::SET_VEHICLE_DIRT_LEVEL(veh, 0.0f);
            N::VEHICLE::SET_VEHICLE_TYRES_CAN_BURST(veh, false);
            for (const auto& rec : data::kVehicleRecipes) {
                N::VEHICLE::ADD_VEHICLE_RECIPE(veh, rec.hash);
            }
            pushToast("Max upgraded & repaired current vehicle!");
            return true;
        }
        case ActionId::FreeCamTpPlayerHere: {
            if (!s.freeCamEnabled) {
                pushToast("Enable FreeCam first");
                return true;
            }
            s.freeCamEnabled = false;
            N::STREAMING::CLEAR_FOCUS();
            N::ENTITY::FREEZE_ENTITY_POSITION(playerPed, false);
            if (!s.invisiblePlayer) N::ENTITY::SET_ENTITY_VISIBLE(playerPed, true);
            if (!s.noCollisionPlayer) N::ENTITY::SET_ENTITY_COMPLETELY_DISABLE_COLLISION(playerPed, true, true);
            N::ENTITY::SET_ENTITY_COORDS(playerPed, g_freeCamPos);
            g_prevFreeCam = false;
            pushToast("Teleported player to FreeCam position");
            return true;
        }
        case ActionId::ResetAllEngineTweaks: {
            for (size_t i = 0; i < kNumTweaks && i < 25; ++i) {
                s.engineTweaks[i] = false;
                applyOneTweak(i, false);
            }
            pushToast("Restored all 24 engine tweaks to stock values");
            return true;
        }
        default:
            return false;
    }
}

void shutdown() {
    for (size_t i = 0; i < kNumTweaks; ++i) {
        applyOneTweak(i, false);
    }
    syncRtToggle(false, g_rt.rtReflFlagAddr, g_rt.reflSaved, g_rt.reflOrig, g_rt.reflOffApplied);
    syncRtToggle(false, g_rt.rtGiFlagAddr,   g_rt.giSaved,   g_rt.giOrig,   g_rt.giOffApplied);
    if (g_prevThermal) {
        if (shviIsNativeAvailable(0x7E08924259E08CE0ULL)) shvi::invoke<void>(0x7E08924259E08CE0ULL, false);
        else N::GRAPHICS::SET_NIGHTVISION(false);
        g_prevThermal = false;
    }
    if (g_prevFreeCam) {
        N::STREAMING::CLEAR_FOCUS();
        Ped pl = N::PLAYER::PLAYER_PED_ID();
        if (pl.valid() && N::ENTITY::DOES_ENTITY_EXIST(pl)) {
            N::ENTITY::SET_ENTITY_COMPLETELY_DISABLE_COLLISION(pl, true, true);
            N::ENTITY::SET_ENTITY_VISIBLE(pl, true);
            N::ENTITY::FREEZE_ENTITY_POSITION(pl, false);
        }
        g_prevFreeCam = false;
    }
}

} // namespace shades::features::combat_veh_tweaks
