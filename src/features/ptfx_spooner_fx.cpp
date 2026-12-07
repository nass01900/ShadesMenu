#include "features/ptfx_spooner_fx.h"
#include "engine/world_pools.h"
#include "natives.h"
#include "data/extra_natives.h"
#include "data/gta6_tables.h"
#include "data/entity_tables.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace shvi;
namespace N = shvi::natives;
namespace X = shades::xnat;

namespace shades::features::ptfx_spooner {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;
constexpr float kDeg2Rad = kPi / 180.0f;

inline Vec3 forwardFromHeading(float hDeg) {
    float r = hDeg * kDeg2Rad;
    return Vec3{ -std::sin(r), std::cos(r), 0.0f };
}

inline Vec3 vAdd(Vec3 a, Vec3 b) { return Vec3{ a.x + b.x, a.y + b.y, a.z + b.z }; }
inline Vec3 vSub(Vec3 a, Vec3 b) { return Vec3{ a.x - b.x, a.y - b.y, a.z - b.z }; }
inline Vec3 vMul(Vec3 a, float s) { return Vec3{ a.x * s, a.y * s, a.z * s }; }
inline float vLenSq(Vec3 a) { return a.x * a.x + a.y * a.y + a.z * a.z; }

inline void hsvToRgb(float h, float s, float v, float& r, float& g, float& b) {
    h = std::fmod(std::fabs(h), 1.0f);
    float c = v * s;
    float x = c * (1.0f - std::fabs(std::fmod(h * 6.0f, 2.0f) - 1.0f));
    float m = v - c;
    float rr = 0.0f, gg = 0.0f, bb = 0.0f;
    int hi = (int)(h * 6.0f) % 6;
    switch (hi) {
        case 0: rr = c; gg = x; bb = 0; break;
        case 1: rr = x; gg = c; bb = 0; break;
        case 2: rr = 0; gg = c; bb = x; break;
        case 3: rr = 0; gg = x; bb = c; break;
        case 4: rr = x; gg = 0; bb = c; break;
        default: rr = c; gg = 0; bb = x; break;
    }
    r = rr + m; g = gg + m; b = bb + m;
}

static uint32_t g_rngState = 0x5EED1234u;
inline float rand01() {
    g_rngState ^= g_rngState << 13;
    g_rngState ^= g_rngState >> 17;
    g_rngState ^= g_rngState << 5;
    return (float)(g_rngState & 0xFFFFu) / 65535.0f;
}

// ---- PTFX Runtime State ----
struct ActivePtfx {
    int handle = -1;
    uint32_t assetHash = 0;
    uint32_t effectHash = 0;
    float baseScale = 1.0f;
    float lastScale = 1.0f;
    int group = 0; // 1=BodyAura, 2=WheelTrails, 3=GhostPed, 4=GhostWheels
    bool nativeHasColor = false;
    float nr = 1.0f, ng = 1.0f, nb = 1.0f;
};

struct ImpactProbe {
    int handle = 0;
    uint32_t assetHash = 0;
    uint32_t effectHash = 0;
    float scale = 1.0f;
    int amount = 1;
    float spread = 0.0f;
    Vec3 fallbackPos{};
    bool hasFallback = false;
    int age = 0;
};

static std::vector<ActivePtfx> g_activePtfx;
static std::vector<ImpactProbe> g_impactProbes;
static float    g_ptfxSimTime = 0.0f;
static float    g_autoPulseAccum = 0.0f;
static float    g_scorchAccum = 0.0f;
static bool     g_prevBodyAura = false;
static int      g_prevBodyPreset = -1;
static bool     g_prevWheelTrails = false;
static int      g_prevWheelPreset = -1;
static Vehicle  g_prevWheelVeh{};
static bool     g_prevGhostRider = false;
static int      g_prevGhostStyle = -1;
static int      g_prevGhostBoneMode = -1;
static Vehicle  g_prevGhostVeh{};
static bool     g_ghostAppliedFireProof = false;
static Ped      g_lastPlayerPed{};
static int      g_pendingOneShotIdx = -1;
static bool     g_pendingOneShotRing = false;
static int      g_pendingOneShotTicks = 0;
static int      g_impactCooldown = 0;
static float    g_lastAppliedScale = 1.0f;
static int      g_lastColorPresetIdx = 0;
static bool     g_lastRainbowMode = false;

// ---- Spooner Runtime State ----
static Entity   g_spoonerSel{};
static int      g_spoonerSelType = 0; // 0=none, 1=ped, 2=veh, 3=obj
static bool     g_spoonerFrozen = false;
static bool     g_spoonerAttached = false;
static int      g_spoonerAttachBoneIdx = -1;
static Entity   g_spoonerAttachParent{};
static float    g_prevSpoonerZ = 0.0f;
static float    g_prevSpoonerYaw = 0.0f;
static std::vector<Entity> g_spoonerAttachedList;

// ---- Auto-Unlock Doors Runtime State ----
static int g_doorScanTick = 0;

static bool ensurePtfxLoaded(uint32_t assetHash) {
    if (assetHash == 0) return false;
    if (X::hasNamedPtfxAssetLoaded(assetHash)) return true;
    X::requestNamedPtfxAsset(assetHash);
    return X::hasNamedPtfxAssetLoaded(assetHash);
}

static void stopPtfxGroup(int group) {
    for (int i = (int)g_activePtfx.size() - 1; i >= 0; --i) {
        if (group == 0 || g_activePtfx[i].group == group) {
            int h = g_activePtfx[i].handle;
            if (h > 0) {
                X::stopParticleFxLooped(h);
                X::removeParticleFx(h);
            }
            g_activePtfx.erase(g_activePtfx.begin() + i);
        }
    }
}

static int resolveBoneIdx(Entity ent, uint32_t primaryHash, uint32_t fallbackHash) {
    if (!ent.valid()) return -1;
    int idx = -1;
    if (primaryHash != 0) idx = N::ENTITY::GET_ENTITY_BONE_INDEX_BY_NAME(ent, primaryHash);
    if (idx < 0 && fallbackHash != 0) idx = N::ENTITY::GET_ENTITY_BONE_INDEX_BY_NAME(ent, fallbackHash);
    return idx;
}

static void resolveActiveColor(const ShadesState& s, bool nativeHasCol, float nr, float ng, float nb,
                               bool& outHasCol, float& outR, float& outG, float& outB)
{
    if (s.ptfxRainbowMode) {
        hsvToRgb(g_ptfxSimTime * 0.25f * std::clamp(s.ptfxMotionSpeed, 0.5f, 8.0f), 0.95f, 1.0f, outR, outG, outB);
        outHasCol = true;
        return;
    }
    constexpr int kColCount = (int)(sizeof(data::kPtfxColorPresets) / sizeof(data::kPtfxColorPresets[0]));
    int ci = std::clamp(s.ptfxColorPresetIdx, 0, kColCount - 1);
    if (ci > 0 && data::kPtfxColorPresets[ci].overrideColor) {
        outHasCol = true;
        outR = data::kPtfxColorPresets[ci].r;
        outG = data::kPtfxColorPresets[ci].g;
        outB = data::kPtfxColorPresets[ci].b;
        return;
    }
    outHasCol = nativeHasCol;
    outR = nr; outG = ng; outB = nb;
}

static void spawnLoopedOnBone(int group, Entity ent, int boneIdx,
                              uint32_t assetHash, uint32_t effectHash,
                              float baseScale, const ShadesState& s,
                              bool nativeHasColor, float nr, float ng, float nb,
                              Vec3 offset = { 0.0f, 0.0f, 0.0f })
{
    if (!ent.valid()) return;
    shades::engine::ScriptCtxGuard ctx;
    if (!ctx.active() || !ensurePtfxLoaded(assetHash)) return;
    X::useParticleFxAsset(assetHash);
    float sc = std::clamp(baseScale * s.ptfxScale, 0.1f, 25.0f);
    int safeBone = (boneIdx < 0) ? 0 : boneIdx;
    int h = X::startParticleFxLoopedOnEntityBone(effectHash, ent, safeBone, offset, Vec3{ 0, 0, 0 }, sc);
    if (h > 0) {
        bool hc = false; float r = 1, g = 1, b = 1;
        resolveActiveColor(s, nativeHasColor, nr, ng, nb, hc, r, g, b);
        if (hc) X::setParticleFxLoopedColour(h, r, g, b);
        g_activePtfx.push_back(ActivePtfx{ h, assetHash, effectHash, baseScale, sc, group, nativeHasColor, nr, ng, nb });
    }
}

static void attachWheelEffects(int group, Vehicle veh, const data::PtfxLoopPreset& preset, const ShadesState& s, float baseScale = 0.65f) {
    if (!veh.valid() || !N::ENTITY::DOES_ENTITY_EXIST(veh)) return;
    if (!ensurePtfxLoaded(preset.assetHash)) return;
    static const uint32_t kWheelHashes[] = {
        shvi::joaat("wheel_lf"), shvi::joaat("wheel_rf"),
        shvi::joaat("wheel_lr"), shvi::joaat("wheel_rr"),
        shvi::joaat("wheel_lm1"), shvi::joaat("wheel_rm1")
    };
    int attached = 0;
    for (uint32_t wh : kWheelHashes) {
        int bi = N::ENTITY::GET_ENTITY_BONE_INDEX_BY_NAME(veh, wh);
        if (bi >= 0) {
            spawnLoopedOnBone(group, veh, bi, preset.assetHash, preset.effectHash,
                              baseScale, s, preset.hasColor, preset.r, preset.g, preset.b);
            ++attached;
            if (attached >= 4) break;
        }
    }
    if (attached == 0) {
        // Fallback for boats/helis/special vehicles: attach at rear offset
        spawnLoopedOnBone(group, veh, -1, preset.assetHash, preset.effectHash,
                          baseScale, s, preset.hasColor, preset.r, preset.g, preset.b, Vec3{ 0.0f, -1.6f, -0.2f });
    }
}

static int countGroup(int group) {
    int n = 0;
    for (const auto& fx : g_activePtfx) if (fx.group == group) ++n;
    return n;
}

static void emitBurstPattern(const data::PtfxOneShotPreset& os, const ShadesState& s, Vec3 pPos, float pHeading, bool forceRing) {
    shades::engine::ScriptCtxGuard ctx;
    if (!ctx.active() || !ensurePtfxLoaded(os.assetHash)) return;

    const int amt = std::clamp(s.ptfxAmount, 1, 20);
    const float spread = std::clamp(s.ptfxSpreadRadius, 0.0f, 15.0f);
    const float zOff = std::clamp(s.ptfxHeightOffset, -3.0f, 12.0f);
    const float sc = std::clamp((os.hasScaleOverride ? os.scaleOverride : 1.0f) * s.ptfxScale, 0.1f, 25.0f);
    const Vec3 fwd = forwardFromHeading(pHeading);
    const Vec3 right{ fwd.y, -fwd.x, 0.0f };
    const int mode = forceRing ? 4 : std::clamp(s.ptfxMotionModeIdx, 0, 4);
    const float phase = g_ptfxSimTime * std::clamp(s.ptfxMotionSpeed, 0.5f, 8.0f) * 2.2f;

    for (int i = 0; i < amt; ++i) {
        Vec3 pos = pPos;
        const float frac = (amt > 1) ? ((float)i / (float)amt) : 0.0f;

        if (mode == 0) {
            // Static Ahead (with optional spread ring)
            Vec3 center = vAdd(pPos, vMul(fwd, 2.6f));
            center.z += zOff;
            if (amt == 1 && spread <= 0.05f) {
                pos = center;
            } else {
                float r = (spread > 0.1f) ? spread : (0.55f + 0.18f * (float)i);
                float ang = frac * kTwoPi + (float)i * 0.4f;
                pos = Vec3{ center.x + std::cos(ang) * r, center.y + std::sin(ang) * r, center.z };
            }
        } else if (mode == 1) {
            // Orbit Ring around player
            float r = std::max(2.4f, spread);
            float ang = phase + frac * kTwoPi;
            pos = Vec3{ pPos.x + std::cos(ang) * r, pPos.y + std::sin(ang) * r, pPos.z + zOff };
        } else if (mode == 2) {
            // Behind Trail
            float backDist = 1.4f + (float)i * (0.65f + spread * 0.12f);
            float side = ((i % 2 == 0) ? 1.0f : -1.0f) * (spread * 0.15f) * (float)(i > 0 ? 1 : 0);
            pos = Vec3{
                pPos.x - fwd.x * backDist + right.x * side,
                pPos.y - fwd.y * backDist + right.y * side,
                pPos.z + zOff
            };
        } else if (mode == 3) {
            // Rain From Sky
            float r = std::max(5.0f, spread) * std::sqrt(rand01());
            float ang = rand01() * kTwoPi;
            float dropZ = std::max(3.5f, zOff + 5.5f) + rand01() * 3.0f;
            pos = Vec3{ pPos.x + std::cos(ang) * r, pPos.y + std::sin(ang) * r, pPos.z + dropZ };
        } else {
            // Fountain Ring (360° expanding burst ring around player)
            float r = std::max(3.5f, spread);
            float ang = phase * 0.45f + frac * kTwoPi;
            float lift = zOff + std::sin(phase + frac * kTwoPi) * 0.6f;
            pos = Vec3{ pPos.x + std::cos(ang) * r, pPos.y + std::sin(ang) * r, pPos.z + lift };
        }

        X::useParticleFxAsset(os.assetHash);
        X::startParticleFxNonLoopedAtCoord(os.effectHash, pos, Vec3{ 0, 0, 0 }, sc);
    }
}

static void enqueueBulletImpactProbe(Ped playerPed, Vec3 pPos, float pHeading,
                                     const data::PtfxImpactPreset& imp, const ShadesState& s)
{
    if (g_impactProbes.size() >= 12) {
        g_impactProbes.erase(g_impactProbes.begin());
    }

    // Cast async LOS probe from gameplay camera forward (GET_GAMEPLAY_CAM_ROT(2) returns RADIANS in GTA VI!)
    Vec3 camPos = N::CAMERA::GET_GAMEPLAY_CAM_COORD();
    Vec3 camRot = N::CAMERA::GET_GAMEPLAY_CAM_ROT(2);
    float rx = camRot.x, rz = camRot.z, cx = std::cos(rx);
    Vec3 dir{ -std::sin(rz) * cx, std::cos(rz) * cx, std::sin(rx) };
    if (vLenSq(camPos) < 0.01f) {
        camPos = vAdd(pPos, Vec3{ 0.0f, 0.0f, 0.65f });
        dir = forwardFromHeading(pHeading);
    }
    Vec3 startPos = vAdd(camPos, vMul(dir, 1.2f)); // skip past camera near-clip / player back
    Vec3 endPos   = vAdd(camPos, vMul(dir, 185.0f));

    ImpactProbe pr{};
    pr.handle     = N::SHAPETEST::START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE(startPos, endPos, -1, playerPed, 7);
    pr.assetHash  = imp.assetHash;
    pr.effectHash = imp.effectHash;
    pr.scale      = std::clamp(s.ptfxScale, 0.1f, 25.0f);
    pr.amount     = std::clamp(s.ptfxImpactAmount, 1, 8);
    pr.spread     = std::clamp(s.ptfxSpreadRadius * 0.25f, 0.0f, 4.0f);

    // Capture aimed entity coords as reliable fallback if ray misses thin geometry
    Entity aimed{};
    if (N::PLAYER::GET_ENTITY_PLAYER_IS_FREE_AIMING_AT(0, &aimed) && aimed.valid() && N::ENTITY::DOES_ENTITY_EXIST(aimed)) {
        pr.fallbackPos = N::ENTITY::GET_ENTITY_COORDS(aimed, true);
        pr.hasFallback = true;
    } else {
        pr.fallbackPos = vAdd(camPos, vMul(dir, 32.0f));
        pr.hasFallback = false;
    }
    g_impactProbes.push_back(pr);
}

static void pollBulletImpactProbes() {
    if (g_impactProbes.empty()) return;
    for (int i = (int)g_impactProbes.size() - 1; i >= 0; --i) {
        auto& pr = g_impactProbes[i];
        ++pr.age;
        int hit = 0;
        float hit4[4]{}, norm4[4]{};
        Entity hitEnt{};
        int status = (pr.handle != 0)
            ? N::SHAPETEST::GET_SHAPE_TEST_RESULT(pr.handle, &hit, hit4, norm4, &hitEnt, true)
            : 0;

        bool resolved = false;
        Vec3 spawnPos{};
        if (status == 2) {
            Vec3 hc{ hit4[0], hit4[1], hit4[2] };
            if (hit != 0 && vLenSq(hc) > 0.01f) {
                spawnPos = hc;
                resolved = true;
            } else if (pr.hasFallback && vLenSq(pr.fallbackPos) > 0.01f) {
                spawnPos = pr.fallbackPos;
                resolved = true;
            } else {
                // Sky shot with no hit — drop cleanly
                g_impactProbes.erase(g_impactProbes.begin() + i);
                continue;
            }
        } else if (status == 0 || pr.age >= 12) {
            if (pr.hasFallback && vLenSq(pr.fallbackPos) > 0.01f) {
                spawnPos = pr.fallbackPos;
                resolved = true;
            } else {
                g_impactProbes.erase(g_impactProbes.begin() + i);
                continue;
            }
        }

        if (resolved) {
            triggerBurstAtCoord(pr.assetHash, pr.effectHash, spawnPos, pr.scale, pr.amount, pr.spread);
            g_impactProbes.erase(g_impactProbes.begin() + i);
        }
    }
}

static void reapplySpoonerAttachment(const ShadesState& s, Ped playerPed, Vehicle veh) {
    if (!g_spoonerSel.valid() || !N::ENTITY::DOES_ENTITY_EXIST(g_spoonerSel)) {
        g_spoonerAttached = false;
        return;
    }
    int bPreset = std::clamp(s.spoonerBoneIdx, 0, (int)(sizeof(data::kSpoonerBones) / sizeof(data::kSpoonerBones[0])) - 1);
    const auto& bp = data::kSpoonerBones[bPreset];
    Entity parent = playerPed;
    int boneIdx = -1;
    Vec3 off{ 0.0f, 0.0f, s.spoonerOffsetZ };
    if (bPreset == 6) {
        // Vehicle Roof
        if (veh.valid() && N::ENTITY::DOES_ENTITY_EXIST(veh)) {
            parent = veh;
            boneIdx = -1;
            off.z += 1.35f;
        } else {
            boneIdx = resolveBoneIdx(playerPed, data::kSpoonerBones[0].primaryHash, data::kSpoonerBones[0].fallbackHash);
        }
    } else {
        boneIdx = resolveBoneIdx(playerPed, bp.primaryHash, bp.fallbackHash);
    }
    Vec3 rotRad{ 0.0f, 0.0f, s.spoonerRotYaw * kDeg2Rad };
    N::ENTITY::ATTACH_ENTITY_TO_ENTITY(g_spoonerSel, parent, boneIdx, off, rotRad, false, false, false, true, 2);
    g_spoonerAttached = true;
    g_spoonerAttachBoneIdx = boneIdx;
    g_spoonerAttachParent = parent;
    if (std::find(g_spoonerAttachedList.begin(), g_spoonerAttachedList.end(), g_spoonerSel) == g_spoonerAttachedList.end()) {
        g_spoonerAttachedList.push_back(g_spoonerSel);
    }
}

static int unlockNearbyDoors(Vec3 pPos, float radius) {
    static ShviGuid s_objBuf[256];
    int n = worldGetAllObjects(s_objBuf, 256);
    int unlocked = 0;
    const float r2 = radius * radius;
    for (int i = 0; i < n; ++i) {
        Object o(s_objBuf[i]);
        if (!o.valid() || !N::ENTITY::DOES_ENTITY_EXIST(o)) continue;
        Vec3 ep = N::ENTITY::GET_ENTITY_COORDS(o, false);
        if (vLenSq(vSub(ep, pPos)) > r2) continue;
        uint64_t mh = N::ENTITY::GET_ENTITY_MODEL(o);
        if (mh == 0) continue;
        if (N::WORLD::IS_DOOR_LOCKED(mh)) {
            N::WORLD::DOOR_SYSTEM_CLEAR_DOOR_STATE(mh, true);
            N::WORLD::DOOR_SYSTEM_SET_DOOR_STATE(mh, true, 0u, 0u, 0xFFFFFFFFu);
            N::WORLD::DOOR_SYSTEM_SET_OPEN_RATIO(mh, 0.0f, false, true);
            ++unlocked;
        }
        if (o.lo != 0 && N::WORLD::IS_DOOR_LOCKED(o.lo)) {
            N::WORLD::DOOR_SYSTEM_CLEAR_DOOR_STATE(o.lo, true);
            N::WORLD::DOOR_SYSTEM_SET_DOOR_STATE(o.lo, true, 0u, 0u, 0xFFFFFFFFu);
            ++unlocked;
        }
    }
    return unlocked;
}

} // anonymous namespace

bool triggerBurstAtCoord(uint32_t assetHash, uint32_t effectHash, Vec3 pos, float scale, int amount, float spread) {
    if (assetHash == 0 || effectHash == 0) return false;
    shades::engine::ScriptCtxGuard ctx;
    if (!ctx.active() || !ensurePtfxLoaded(assetHash)) return false;
    int cnt = std::clamp(amount, 1, 20);
    float sc = std::clamp(scale, 0.1f, 25.0f);
    for (int i = 0; i < cnt; ++i) {
        Vec3 p = pos;
        if (i > 0) {
            float rad = (spread > 0.05f ? spread : 0.45f) * (0.35f + 0.65f * rand01());
            float ang = ((float)i / (float)cnt) * kTwoPi + rand01() * 0.5f;
            p.x += std::cos(ang) * rad;
            p.y += std::sin(ang) * rad;
            p.z += (rand01() - 0.35f) * std::min(rad, 1.5f);
        }
        X::useParticleFxAsset(assetHash);
        X::startParticleFxNonLoopedAtCoord(effectHash, p, Vec3{ 0, 0, 0 }, sc);
    }
    return true;
}

int attachSceneLoopedFx(Entity ent, int loopPresetIdx, float scale) {
    if (!ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(ent)) return -1;
    constexpr int kLoopCount = (int)(sizeof(data::kPtfxLoopPresets) / sizeof(data::kPtfxLoopPresets[0]));
    const auto& lp = data::kPtfxLoopPresets[std::clamp(loopPresetIdx, 0, kLoopCount - 1)];
    shades::engine::ScriptCtxGuard ctx;
    if (!ctx.active() || !ensurePtfxLoaded(lp.assetHash)) return -1;
    X::useParticleFxAsset(lp.assetHash);
    int h = X::startParticleFxLoopedOnEntityBone(lp.effectHash, ent, 0, Vec3{ 0, 0, 0 }, Vec3{ 0, 0, 0 }, std::clamp(scale, 0.1f, 25.0f));
    if (h > 0 && lp.hasColor) {
        X::setParticleFxLoopedColour(h, lp.r, lp.g, lp.b);
    }
    return h;
}

void stopSceneLoopedFx(int handle) {
    if (handle <= 0) return;
    X::stopParticleFxLooped(handle);
    X::removeParticleFx(handle);
}

void clearPedAttachedLoops() {
    stopPtfxGroup(1);
    stopPtfxGroup(3);
    g_prevBodyAura = false;
    g_prevBodyPreset = -1;
    g_prevGhostRider = false;
    g_prevGhostStyle = -1;
    g_prevGhostBoneMode = -1;
    g_ghostAppliedFireProof = false;
}

void tick(ShadesState& s, HudSnapshot& snap, Ped playerPed, Vehicle veh, Vec3 pPos, float pHeading) {
    if (!playerPed.valid()) return;

    // If player ped changed (Character Swap / Horse Morph / Respawn), cleanly detach old ped bone PTFX first!
    if (g_lastPlayerPed.valid() && playerPed != g_lastPlayerPed) {
        clearPedAttachedLoops();
    }
    g_lastPlayerPed = playerPed;

    const float dt = 0.016f;
    g_ptfxSimTime += dt;

    // Prune dead PTFX handles
    for (int i = (int)g_activePtfx.size() - 1; i >= 0; --i) {
        if (g_activePtfx[i].handle <= 0 || !X::doesParticleFxLoopedExist(g_activePtfx[i].handle)) {
            g_activePtfx.erase(g_activePtfx.begin() + i);
        }
    }

    // Live scale update for all active looped PTFX (up to 25.0x!)
    if (std::fabs(s.ptfxScale - g_lastAppliedScale) > 0.01f) {
        g_lastAppliedScale = s.ptfxScale;
        for (auto& fx : g_activePtfx) {
            float ns = std::clamp(fx.baseScale * s.ptfxScale, 0.1f, 25.0f);
            if (std::fabs(ns - fx.lastScale) > 0.01f) {
                X::setParticleFxLoopedScale(fx.handle, ns);
                fx.lastScale = ns;
            }
        }
    }

    // Live color tint / rainbow cycle update on all active looped PTFX
    const bool colorChanged = (s.ptfxColorPresetIdx != g_lastColorPresetIdx) || (s.ptfxRainbowMode != g_lastRainbowMode);
    if (!g_activePtfx.empty() && (s.ptfxRainbowMode || colorChanged)) {
        for (auto& fx : g_activePtfx) {
            bool hc = false; float r = 1, g = 1, b = 1;
            resolveActiveColor(s, fx.nativeHasColor, fx.nr, fx.ng, fx.nb, hc, r, g, b);
            if (hc) {
                X::setParticleFxLoopedColour(fx.handle, r, g, b);
            } else {
                X::setParticleFxLoopedColour(fx.handle, 1.0f, 1.0f, 1.0f);
            }
        }
    }
    g_lastColorPresetIdx = s.ptfxColorPresetIdx;
    g_lastRainbowMode = s.ptfxRainbowMode;

    // Pending one-shot / burst ring PTFX (waits up to 90 ticks for asset to stream in)
    constexpr int kOsCount = (int)(sizeof(data::kPtfxOneShots) / sizeof(data::kPtfxOneShots[0]));
    if (g_pendingOneShotIdx >= 0) {
        int idx = std::clamp(g_pendingOneShotIdx, 0, kOsCount - 1);
        const auto& os = data::kPtfxOneShots[idx];
        if (ensurePtfxLoaded(os.assetHash)) {
            emitBurstPattern(os, s, pPos, pHeading, g_pendingOneShotRing);
            g_pendingOneShotIdx = -1;
            g_pendingOneShotRing = false;
            g_pendingOneShotTicks = 0;
        } else if (++g_pendingOneShotTicks > 90) {
            g_pendingOneShotIdx = -1;
            g_pendingOneShotRing = false;
            g_pendingOneShotTicks = 0;
        }
    }

    // Continuous Auto-Pulse Frequency Emitter (0.05s - 3.0s) with Motion Patterns!
    if (s.ptfxAutoPulseFreq >= 0.04f) {
        int idx = std::clamp(s.ptfxOneShotIdx, 0, kOsCount - 1);
        const auto& os = data::kPtfxOneShots[idx];
        ensurePtfxLoaded(os.assetHash);
        g_autoPulseAccum += dt;
        if (g_autoPulseAccum >= s.ptfxAutoPulseFreq) {
            g_autoPulseAccum = 0.0f;
            if (X::hasNamedPtfxAssetLoaded(os.assetHash)) {
                emitBurstPattern(os, s, pPos, pHeading, false);
            }
        }
    } else {
        g_autoPulseAccum = 0.0f;
    }

    // 1. Looped Body Aura (33 verified styles)
    constexpr int kLoopCount = (int)(sizeof(data::kPtfxLoopPresets) / sizeof(data::kPtfxLoopPresets[0]));
    int loopIdx = std::clamp(s.ptfxLoopPresetIdx, 0, kLoopCount - 1);
    if (s.ptfxBodyAura) {
        if (!g_prevBodyAura || loopIdx != g_prevBodyPreset || countGroup(1) == 0) {
            stopPtfxGroup(1);
            const auto& lp = data::kPtfxLoopPresets[loopIdx];
            if (ensurePtfxLoaded(lp.assetHash)) {
                int spineBone = resolveBoneIdx(playerPed, data::kSpoonerBones[4].primaryHash, data::kSpoonerBones[4].fallbackHash);
                spawnLoopedOnBone(1, playerPed, spineBone, lp.assetHash, lp.effectHash, 0.9f, s, lp.hasColor, lp.r, lp.g, lp.b);
                g_prevBodyPreset = loopIdx;
            }
        }
    } else if (g_prevBodyAura) {
        stopPtfxGroup(1);
        g_prevBodyPreset = -1;
    }
    g_prevBodyAura = s.ptfxBodyAura;

    // 2. Vehicle Wheel Trails
    if (s.ptfxWheelTrails && veh.valid() && N::ENTITY::DOES_ENTITY_EXIST(veh)) {
        if (!g_prevWheelTrails || loopIdx != g_prevWheelPreset || veh != g_prevWheelVeh || countGroup(2) == 0) {
            stopPtfxGroup(2);
            const auto& lp = data::kPtfxLoopPresets[loopIdx];
            if (ensurePtfxLoaded(lp.assetHash)) {
                attachWheelEffects(2, veh, lp, s, 0.65f);
                g_prevWheelPreset = loopIdx;
                g_prevWheelVeh = veh;
            }
        }
    } else if (g_prevWheelTrails || countGroup(2) > 0) {
        stopPtfxGroup(2);
        g_prevWheelPreset = -1;
        g_prevWheelVeh = {};
    }
    g_prevWheelTrails = s.ptfxWheelTrails;

    // 3. Ghost Rider 2.0 (any of 33 loop styles + 4 bone coverage modes + optional Scorch Trail + fireproof!)
    const int ghostStyleIdx = std::clamp(s.ptfxGhostStyleIdx, 0, kLoopCount - 1);
    const int ghostBoneMode = std::clamp(s.ptfxGhostBoneModeIdx, 0, 3);
    if (s.ptfxGhostRider) {
        const auto& gp = data::kPtfxLoopPresets[ghostStyleIdx];
        if (!g_ghostAppliedFireProof) {
            N::ENTITY::SET_ENTITY_PROOFS(playerPed, 0x2, true); // fire-proof bit
            g_ghostAppliedFireProof = true;
        }
        const bool ghostChanged = (!g_prevGhostRider || ghostStyleIdx != g_prevGhostStyle || ghostBoneMode != g_prevGhostBoneMode);
        if (ghostChanged || countGroup(3) == 0) {
            stopPtfxGroup(3);
            if (ensurePtfxLoaded(gp.assetHash)) {
                const bool isHuman = N::PED::IS_PED_HUMAN(playerPed);
                if (!isHuman) {
                    // Non-human ped (horse / animal): attach a single safe root-bone emitter instead of human skeleton bones
                    spawnLoopedOnBone(3, playerPed, 0, gp.assetHash, gp.effectHash, 0.75f, s, gp.hasColor, gp.r, gp.g, gp.b);
                } else {
                    int headB  = resolveBoneIdx(playerPed, data::kSpoonerBones[0].primaryHash, data::kSpoonerBones[0].fallbackHash);
                    int rHandB = resolveBoneIdx(playerPed, data::kSpoonerBones[1].primaryHash, data::kSpoonerBones[1].fallbackHash);
                    int lHandB = resolveBoneIdx(playerPed, data::kSpoonerBones[2].primaryHash, data::kSpoonerBones[2].fallbackHash);
                    int spineB = resolveBoneIdx(playerPed, data::kSpoonerBones[4].primaryHash, data::kSpoonerBones[4].fallbackHash);
                    int feetB  = resolveBoneIdx(playerPed, data::kSpoonerBones[5].primaryHash, data::kSpoonerBones[5].fallbackHash);
                    // Mode 0: Head Only; 1: Head + Hands; 2: Full Body; 3: Full Body + Wheels
                    spawnLoopedOnBone(3, playerPed, headB, gp.assetHash, gp.effectHash, 0.78f, s, gp.hasColor, gp.r, gp.g, gp.b);
                    if (ghostBoneMode >= 1) {
                        if (rHandB >= 0) spawnLoopedOnBone(3, playerPed, rHandB, gp.assetHash, gp.effectHash, 0.45f, s, gp.hasColor, gp.r, gp.g, gp.b);
                        if (lHandB >= 0) spawnLoopedOnBone(3, playerPed, lHandB, gp.assetHash, gp.effectHash, 0.45f, s, gp.hasColor, gp.r, gp.g, gp.b);
                    }
                    if (ghostBoneMode >= 2) {
                        if (spineB >= 0) spawnLoopedOnBone(3, playerPed, spineB, gp.assetHash, gp.effectHash, 0.65f, s, gp.hasColor, gp.r, gp.g, gp.b);
                        if (feetB >= 0)  spawnLoopedOnBone(3, playerPed, feetB,  gp.assetHash, gp.effectHash, 0.52f, s, gp.hasColor, gp.r, gp.g, gp.b);
                    }
                }
                g_prevGhostStyle = ghostStyleIdx;
                g_prevGhostBoneMode = ghostBoneMode;
            }
        }
        if (ghostBoneMode == 3 && veh.valid() && N::ENTITY::DOES_ENTITY_EXIST(veh)) {
            if (ghostChanged || veh != g_prevGhostVeh || countGroup(4) == 0) {
                stopPtfxGroup(4);
                attachWheelEffects(4, veh, gp, s, 0.85f);
                g_prevGhostVeh = veh;
            }
        } else if (countGroup(4) > 0) {
            stopPtfxGroup(4);
            g_prevGhostVeh = {};
        }

        // Optional Ghost Rider Scorch Trail (drops blazing bursts behind footsteps/wheels when moving!)
        if (s.ptfxGhostScorchTrail) {
            Entity mover = (veh.valid() && N::ENTITY::DOES_ENTITY_EXIST(veh)) ? Entity(veh) : Entity(playerPed);
            Vec3 vel = N::ENTITY::GET_ENTITY_VELOCITY(mover);
            float spd = std::sqrt(vel.x * vel.x + vel.y * vel.y);
            g_scorchAccum += dt;
            if (spd > 1.8f && g_scorchAccum >= 0.14f) {
                g_scorchAccum = 0.0f;
                Vec3 fwd = forwardFromHeading(pHeading);
                Vec3 trailPos = vSub(pPos, vMul(fwd, veh.valid() ? 2.4f : 0.85f));
                trailPos.z -= (veh.valid() ? 0.35f : 0.85f);
                triggerBurstAtCoord(gp.assetHash, gp.effectHash, trailPos, std::clamp(0.75f * s.ptfxScale, 0.2f, 12.0f), 1, 0.0f);
            }
        }
    } else if (g_prevGhostRider) {
        stopPtfxGroup(3);
        stopPtfxGroup(4);
        g_prevGhostVeh = {};
        g_prevGhostStyle = -1;
        g_prevGhostBoneMode = -1;
        if (g_ghostAppliedFireProof && !s.allDamageProofs && !s.godMode) {
            N::ENTITY::SET_ENTITY_PROOFS(playerPed, 0x2, false);
        }
        g_ghostAppliedFireProof = false;
    }
    g_prevGhostRider = s.ptfxGhostRider;

    // 4. Bullet-Impact PTFX (Multi-Frame Async LOS Probe Queue — 100% Fixed!)
    pollBulletImpactProbes();
    if (g_impactCooldown > 0) --g_impactCooldown;
    if (s.ptfxImpactEnabled) {
        constexpr int kImpCount = (int)(sizeof(data::kPtfxImpactPresets) / sizeof(data::kPtfxImpactPresets[0]));
        const auto& imp = data::kPtfxImpactPresets[std::clamp(s.ptfxImpactPresetIdx, 0, kImpCount - 1)];
        ensurePtfxLoaded(imp.assetHash);
        if (g_impactCooldown == 0 && N::PED::IS_PED_SHOOTING(playerPed)) {
            enqueueBulletImpactProbe(playerPed, pPos, pHeading, imp, s);
            g_impactCooldown = 2;
        }
    } else if (!g_impactProbes.empty()) {
        g_impactProbes.clear();
    }

    // 5. Spooner live offset/yaw update & HUD snapshot
    if (g_spoonerSel.valid() && !N::ENTITY::DOES_ENTITY_EXIST(g_spoonerSel)) {
        g_spoonerSel = {};
        g_spoonerSelType = 0;
        g_spoonerAttached = false;
        g_spoonerFrozen = false;
    }
    if (g_spoonerSel.valid()) {
        if (std::fabs(s.spoonerOffsetZ - g_prevSpoonerZ) > 0.005f || std::fabs(s.spoonerRotYaw - g_prevSpoonerYaw) > 0.25f) {
            g_prevSpoonerZ = s.spoonerOffsetZ;
            g_prevSpoonerYaw = s.spoonerRotYaw;
            if (g_spoonerAttached) {
                reapplySpoonerAttachment(s, playerPed, veh);
            } else {
                X::setEntityRotationEx(g_spoonerSel, Vec3{ 0.0f, 0.0f, s.spoonerRotYaw }, false, false);
            }
        }
        uint64_t mh = N::ENTITY::GET_ENTITY_MODEL(g_spoonerSel);
        const char* tName = g_spoonerSelType == 2 ? "Veh" : (g_spoonerSelType == 1 ? "Ped" : "Obj");
        std::snprintf(snap.spoonerSummary, sizeof(snap.spoonerSummary), "%s 0x%llX%s%s",
            tName, (unsigned long long)mh, g_spoonerAttached ? " [ATT]" : "", g_spoonerFrozen ? " [FRZ]" : "");
    } else {
        std::snprintf(snap.spoonerSummary, sizeof(snap.spoonerSummary), "None (aim or select)");
    }
    snap.activePtfxCount = (int)g_activePtfx.size();

    // 6. Auto-Unlock Nearby Doors
    if (s.autoUnlockDoors) {
        if (++g_doorScanTick >= 20) {
            g_doorScanTick = 0;
            unlockNearbyDoors(pPos, 16.0f);
        }
    }
}

bool handleAction(ActionId act, ShadesState& s, Ped playerPed, Vehicle veh, Vec3 pPos, float pHeading) {
    switch (act) {
        case ActionId::PtfxPlayOneShot: {
            constexpr int kOsCount = (int)(sizeof(data::kPtfxOneShots) / sizeof(data::kPtfxOneShots[0]));
            int idx = std::clamp(s.ptfxOneShotIdx, 0, kOsCount - 1);
            g_pendingOneShotIdx = idx;
            g_pendingOneShotRing = false;
            g_pendingOneShotTicks = 0;
            X::requestNamedPtfxAsset(data::kPtfxOneShots[idx].assetHash);
            pushToast(std::string("PTFX: ") + data::kPtfxOneShots[idx].label + " x" + std::to_string(s.ptfxAmount));
            return true;
        }
        case ActionId::PtfxPlayBurstRing: {
            constexpr int kOsCount = (int)(sizeof(data::kPtfxOneShots) / sizeof(data::kPtfxOneShots[0]));
            int idx = std::clamp(s.ptfxOneShotIdx, 0, kOsCount - 1);
            g_pendingOneShotIdx = idx;
            g_pendingOneShotRing = true;
            g_pendingOneShotTicks = 0;
            X::requestNamedPtfxAsset(data::kPtfxOneShots[idx].assetHash);
            pushToast(std::string("360 Ring: ") + data::kPtfxOneShots[idx].label);
            return true;
        }
        case ActionId::PtfxStopAll: {
            int n = (int)g_activePtfx.size();
            stopPtfxGroup(0);
            g_impactProbes.clear();
            s.ptfxBodyAura = false;
            s.ptfxWheelTrails = false;
            s.ptfxGhostRider = false;
            s.ptfxAutoPulseFreq = 0.0f;
            s.ptfxRainbowMode = false;
            g_prevBodyAura = g_prevWheelTrails = g_prevGhostRider = false;
            if (g_ghostAppliedFireProof && !s.allDamageProofs && !s.godMode) {
                N::ENTITY::SET_ENTITY_PROOFS(playerPed, 0x2, false);
            }
            g_ghostAppliedFireProof = false;
            pushToast("Stopped " + std::to_string(n) + " active PTFX & auto-pulse");
            return true;
        }
        case ActionId::SpoonerSelectAimed: {
            Entity aimed{};
            N::PLAYER::GET_ENTITY_PLAYER_IS_FREE_AIMING_AT(0, &aimed);
            if (!aimed.valid() || !N::ENTITY::DOES_ENTITY_EXIST(aimed)) {
                Vec3 camPos = N::CAMERA::GET_GAMEPLAY_CAM_COORD();
                Vec3 camRot = N::CAMERA::GET_GAMEPLAY_CAM_ROT(2);
                float rx = camRot.x, rz = camRot.z, cx = std::cos(rx);
                Vec3 dir{ -std::sin(rz) * cx, std::cos(rz) * cx, std::sin(rx) };
                Vec3 endPos = vAdd(camPos, vMul(dir, 60.0f));
                int h = N::SHAPETEST::START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE(camPos, endPos, -1, playerPed, 7);
                int hit = 0; float hc4[4]{}, sn4[4]{}; Entity he{};
                N::SHAPETEST::GET_SHAPE_TEST_RESULT(h, &hit, hc4, sn4, &he, true);
                if (hit && he.valid() && N::ENTITY::DOES_ENTITY_EXIST(he) && he != playerPed) aimed = he;
            }
            if (!aimed.valid() || !N::ENTITY::DOES_ENTITY_EXIST(aimed)) {
                static ShviGuid s_buf[256];
                int n = shades::engine::pools::getAllObjects(s_buf, 256);
                float bestD2 = 20.0f * 20.0f;
                for (int i = 0; i < n; ++i) {
                    Object o(s_buf[i]);
                    if (!o.valid() || !N::ENTITY::DOES_ENTITY_EXIST(o)) continue;
                    float d2 = vLenSq(vSub(N::ENTITY::GET_ENTITY_COORDS(o, false), pPos));
                    if (d2 < bestD2) { bestD2 = d2; aimed = o; }
                }
            }
            if (aimed.valid() && N::ENTITY::DOES_ENTITY_EXIST(aimed) && aimed != playerPed) {
                g_spoonerSel = aimed;
                g_spoonerSelType = N::ENTITY::IS_ENTITY_A_VEHICLE(aimed) ? 2 : (N::ENTITY::IS_ENTITY_A_PED(aimed) ? 1 : 3);
                g_spoonerAttached = X::isEntityAttachedToEntity(aimed, playerPed) || (veh.valid() && X::isEntityAttachedToEntity(aimed, veh));
                g_spoonerFrozen = false;
                uint64_t mh = N::ENTITY::GET_ENTITY_MODEL(aimed);
                char msg[96];
                std::snprintf(msg, sizeof(msg), "Spooner selected 0x%llX", (unsigned long long)mh);
                pushToast(msg);
            } else {
                pushToast("No entity aimed or within 20m");
            }
            return true;
        }
        case ActionId::SpoonerAttachToBone: {
            if (!g_spoonerSel.valid() || !N::ENTITY::DOES_ENTITY_EXIST(g_spoonerSel)) {
                pushToast("Select an entity first");
                return true;
            }
            g_prevSpoonerZ = s.spoonerOffsetZ;
            g_prevSpoonerYaw = s.spoonerRotYaw;
            reapplySpoonerAttachment(s, playerPed, veh);
            int bi = std::clamp(s.spoonerBoneIdx, 0, (int)(sizeof(data::kSpoonerBones) / sizeof(data::kSpoonerBones[0])) - 1);
            pushToast(std::string("Attached to ") + data::kSpoonerBones[bi].label);
            return true;
        }
        case ActionId::SpoonerToggleFreeze: {
            if (!g_spoonerSel.valid() || !N::ENTITY::DOES_ENTITY_EXIST(g_spoonerSel)) {
                pushToast("Select an entity first");
                return true;
            }
            g_spoonerFrozen = !g_spoonerFrozen;
            N::ENTITY::FREEZE_ENTITY_POSITION(g_spoonerSel, g_spoonerFrozen);
            pushToast(g_spoonerFrozen ? "Spooner entity FROZEN" : "Spooner entity UNFROZEN");
            return true;
        }
        case ActionId::SpoonerBringHere: {
            if (!g_spoonerSel.valid() || !N::ENTITY::DOES_ENTITY_EXIST(g_spoonerSel)) {
                pushToast("Select an entity first");
                return true;
            }
            if (g_spoonerAttached) {
                N::ENTITY::DETACH_ENTITY(g_spoonerSel, true, true);
                g_spoonerAttached = false;
            }
            Vec3 dst = vAdd(pPos, vMul(forwardFromHeading(pHeading), 3.0f));
            dst.z += s.spoonerOffsetZ;
            N::ENTITY::SET_ENTITY_COORDS(g_spoonerSel, dst, false, false, false, false);
            X::setEntityRotationEx(g_spoonerSel, Vec3{ 0.0f, 0.0f, s.spoonerRotYaw }, false, false);
            pushToast("Brought selected entity 3m ahead");
            return true;
        }
        case ActionId::SpoonerDetachSelected: {
            if (!g_spoonerSel.valid() || !N::ENTITY::DOES_ENTITY_EXIST(g_spoonerSel)) {
                pushToast("No entity selected");
                return true;
            }
            N::ENTITY::DETACH_ENTITY(g_spoonerSel, true, true);
            g_spoonerAttached = false;
            pushToast("Detached selected entity");
            return true;
        }
        case ActionId::SpoonerDetachAll: {
            int n = 0;
            for (const auto& e : g_spoonerAttachedList) {
                if (e.valid() && N::ENTITY::DOES_ENTITY_EXIST(e)) {
                    N::ENTITY::DETACH_ENTITY(e, true, true);
                    ++n;
                }
            }
            g_spoonerAttachedList.clear();
            g_spoonerAttached = false;
            pushToast("Detached " + std::to_string(n) + " spooner entities");
            return true;
        }
        case ActionId::SpoonerDeleteSelected: {
            if (!g_spoonerSel.valid() || !N::ENTITY::DOES_ENTITY_EXIST(g_spoonerSel)) {
                pushToast("No entity selected");
                return true;
            }
            if (g_spoonerAttached) N::ENTITY::DETACH_ENTITY(g_spoonerSel, true, true);
            N::ENTITY::SET_ENTITY_VISIBLE(g_spoonerSel, false);
            N::ENTITY::SET_ENTITY_COMPLETELY_DISABLE_COLLISION(g_spoonerSel, false, false);
            N::ENTITY::FREEZE_ENTITY_POSITION(g_spoonerSel, true);
            N::ENTITY::SET_ENTITY_COORDS(g_spoonerSel, Vec3{ 0.0f, 0.0f, -500.0f });
            g_spoonerSel = {};
            g_spoonerSelType = 0;
            g_spoonerAttached = false;
            g_spoonerFrozen = false;
            pushToast("Removed selected entity");
            return true;
        }
        case ActionId::UnlockNearbyDoorsNow: {
            int cnt = unlockNearbyDoors(pPos, 24.0f);
            pushToast(cnt > 0 ? ("Unlocked " + std::to_string(cnt) + " nearby doors") : "No locked doors detected within 24m");
            return true;
        }
        default:
            return false;
    }
}

void shutdown() {
    stopPtfxGroup(0);
    g_impactProbes.clear();
    for (const auto& e : g_spoonerAttachedList) {
        if (e.valid() && N::ENTITY::DOES_ENTITY_EXIST(e)) {
            N::ENTITY::DETACH_ENTITY(e, true, true);
        }
    }
    g_spoonerAttachedList.clear();
    g_spoonerSel = {};
    g_spoonerAttached = false;
}

} // namespace shades::features::ptfx_spooner
