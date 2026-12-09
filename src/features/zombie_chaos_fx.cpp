#include "features/zombie_chaos_fx.h"
#include "engine/feature_guard.h"
#include "features/spawner_fx.h"
#include "data/extra_natives.h"
#include "data/nod_presets_extra.h"
#include "engine/math_utils.h"
#include "engine/rage_engine.h"
#include "engine/script_ctx.h"
#include "engine/native_firewall.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace shvi;
namespace N = shvi::natives;
using namespace shades::math;

namespace shades::features::zombie_chaos {

namespace {

static constexpr uint64_t kZombieArenaImap64 = 0xC2E80F6D4F63D7D0ULL; // Captured live via IMAP_START at (2069.8,-6574.5,152.5)!
static constexpr uint32_t kZombieHunterGun   = 0x5875B5DCu;           // [Pistol] Klose K17

static int   g_arenaStreamFreezeTicks = 0;
static Vec3  g_arenaStreamPos{ 2068.80f, -6589.80f, 151.60f, 0.0f };

struct TrackedZombie {
    Ped   ped{};
    bool  isBrute = false;
    bool  countedDead = false;
    float deadTimer = 0.0f;
    bool  setupDone = false;
    int   setupDelayTicks = 8;
};

static std::vector<TrackedZombie> g_spawnedZombies;
static int   g_zombiesKilled = 0;
static int   g_zombiePending = 0;
static int   g_tvZombieModelFails = 0;
static bool  g_zombieUseFallbackPeds = false;
static float g_zombieHordeTimer = 0.0f;
static int   g_zombieManageTick = 0;
static int   g_zombieTick = 0;
static bool  g_prevZombieAtmo = false;
static bool  g_prevZombieHordeAuto = false;
static char  g_zombieStatusCache[64] = "0 alive | 0 killed";

static float g_chaosTimer = 0.0f;
static bool  g_chaosPrevActive = false;
static char  g_chaosEventCache[64] = "Idle";

static void applyZombieBehavior(Ped p, Ped player, const ShadesState& s, bool isBrute, bool initialSetup) {
    if (!p.valid() || !N::ENTITY::DOES_ENTITY_EXIST(p) || !N::ENTITY::IS_ENTITY_A_PED(p) || N::ENTITY::IS_ENTITY_DEAD(p)) return;
    static bool s_zombieRelConfigured = false;
    if (!s_zombieRelConfigured) {
        s_zombieRelConfigured = true;
        N::PED::SET_RELATIONSHIP_BETWEEN_GROUPS(5, shades::engine::rage::hashes::kRelGroupZombie, shades::engine::rage::hashes::kRelGroupPlayer);
        N::PED::SET_RELATIONSHIP_BETWEEN_GROUPS(5, shades::engine::rage::hashes::kRelGroupPlayer, shades::engine::rage::hashes::kRelGroupZombie);
    }
    N::PED::SET_PED_RELATIONSHIP_GROUP_HASH(p, shades::engine::rage::hashes::kRelGroupZombie);
    N::PED::SET_PED_COMBAT_ATTRIBUTES(p, 46, true); // Always fight
    N::PED::SET_PED_COMBAT_ATTRIBUTES(p, 5, true);  // Can fight unarmed
    N::PED::SET_PED_COMBAT_MOVEMENT(p, 3);          // Suicidal melee rush
    N::WEAPON::REMOVE_ALL_PED_AMMO(p);
    N::WEAPON::SET_CURRENT_PED_WEAPON(p, 0x5595784Fu, true, 0, false, true, 0); // Unarmed fists/claws
    N::PED::FAKE_SET_PED_LOCO_INJURED(p, s.zombieShamblers, 1.0f);
    float spd = isBrute ? std::max(0.75f, s.zombieSpeedMult * 0.88f) : s.zombieSpeedMult;
    N::PED::SET_PED_MOVE_RATE_OVERRIDE(p, std::clamp(spd, 0.55f, 1.80f));
    if (initialSetup) {
        int curMaxHp = N::ENTITY::GET_ENTITY_MAX_HEALTH(p);
        if (curMaxHp > 0 && !N::ENTITY::IS_ENTITY_DEAD(p)) {
            int hp = isBrute ? (int)(s.zombieHealth * 1.6f) : s.zombieHealth;
            hp = std::clamp(hp, 100, 1200);
            N::PED::SET_PED_MAX_HEALTH(p, hp);
            N::ENTITY::SET_ENTITY_HEALTH(p, hp);
        }
    }
    if (initialSetup || !N::PED::IS_PED_IN_COMBAT(p, player)) {
        FW::CLEAR_PED_TASKS(p, false);
        N::PED::TASK_COMBAT_PED(p, player);
    }
}

static void onRealZombieSpawned(int tag, Entity ent, bool ok, uint32_t, const std::string&) {
    if (g_zombiePending > 0) --g_zombiePending;
    const bool isFallbackTag = (tag >= 10);
    const bool isBrute = (tag == 2 || tag == 12);
    if (!ok || !ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(ent) || !N::ENTITY::IS_ENTITY_A_PED(ent)) {
        g_zombieHordeTimer = -3.5f;
        if (!isFallbackTag) {
            ++g_tvZombieModelFails;
            if (g_tvZombieModelFails >= 2 && !g_zombieUseFallbackPeds) {
                g_zombieUseFallbackPeds = true;
                shviLog("[ShadesMenu] Zombies: TV zombie ped stream unavailable here -> switching to live open-world Infected Horde peds!");
                pushToast("TV zombie model locked by engine -> using Infected Horde peds!");
            }
        }
        return;
    }
    if (!isFallbackTag) g_tvZombieModelFails = 0;
    Ped p(ent);
    g_spawnedZombies.push_back(TrackedZombie{ p, isBrute, false, 0.0f, false, 8 });
}

static bool queueRealZombieAt(bool isBrute, Vec3 pos, float headingDeg) {
    float gz = pos.z + 0.15f;
    float testZ = pos.z;
    if (N::WORLD::GET_GROUND_Z_FOR_3D_COORD(Vec3{ pos.x, pos.y, pos.z + 4.0f, 0.0f }, 0, &testZ) != 0) {
        if (std::fabs(testZ - pos.z) <= 6.0f) {
            gz = testZ + 0.15f;
        }
    }
    Vec3 spawnPos{ pos.x, pos.y, gz, 0.0f };

    if (!g_zombieUseFallbackPeds) {
        static int s_tvZombieRot = 0;
        static constexpr uint64_t kTvWalkers[2] = {
            shades::engine::rage::hashes::kZombiePedMale1,
            shades::engine::rage::hashes::kZombiePedFemale1
        };
        uint64_t key64 = isBrute
            ? shades::engine::rage::hashes::kZombiePedMale2
            : kTvWalkers[(s_tvZombieRot++) & 1];
        const char* lbl = isBrute ? "Arcade Zombie #2 (ag_beuz_m_01)" : "Arcade Zombie (ag_beuz)";
        if (spawner::enqueuePedSpawnByKey64(key64, lbl, spawnPos, headingDeg, isBrute ? 2 : 1, &onRealZombieSpawned)) {
            ++g_zombiePending;
            return true;
        }
        g_zombieUseFallbackPeds = true;
    }

    static int s_fbVariant = 0;
    static const char* const kWalkerKws[] = { "homeless", "tramp", "dirty", "junkie", "meth", "swamp", "redneck", "crack", "drunk" };
    static const char* const kBruteKws[]  = { "biker", "muscle", "bodybuild", "prison", "gang", "dirtycops", "bouncer", "heavy" };
    uint32_t h32 = 0;
    std::string lbl;
    bool got = isBrute
        ? spawner::findModelByKeywords(1, kBruteKws, 8, 1, s_fbVariant++, h32, lbl)
        : spawner::findModelByKeywords(1, kWalkerKws, 9, 1, s_fbVariant++, h32, lbl);
    if (got && spawner::enqueueSceneSpawn(1, h32, spawnPos, headingDeg, isBrute ? 12 : 11, &onRealZombieSpawned)) {
        ++g_zombiePending;
        return true;
    }
    return false;
}

} // namespace

void startArenaStreamWarp(Entity moveEnt, Vec3 pos) {
    xnat::requestImap(kZombieArenaImap64);
    g_arenaStreamPos = pos;
    N::WORLD::REQUEST_COLLISION_AT_COORD(g_arenaStreamPos);
    N::ENTITY::FREEZE_ENTITY_POSITION(moveEnt, true);
    N::ENTITY::SET_ENTITY_COORDS_NO_OFFSET(moveEnt, g_arenaStreamPos, true, false, false, 0);
    g_arenaStreamFreezeTicks = 65;
}

void cancelArenaStreamGuard() {
    g_arenaStreamFreezeTicks = 0;
}

void clearAllSpawnedZombies() {
    spawner::cancelQueuedByCallback(&onRealZombieSpawned);
    for (auto& z : g_spawnedZombies) {
        if (z.ped.valid() && N::ENTITY::DOES_ENTITY_EXIST(z.ped)) {
            N::ENTITY::SET_ENTITY_VISIBLE(z.ped, false);
            N::ENTITY::SET_ENTITY_COMPLETELY_DISABLE_COLLISION(z.ped, false, false);
            N::ENTITY::FREEZE_ENTITY_POSITION(z.ped, true);
            N::ENTITY::SET_ENTITY_COORDS_NO_OFFSET(z.ped, Vec3{ 0.0f, 0.0f, -500.0f, 0.0f });
        }
    }
    g_spawnedZombies.clear();
    g_zombiesKilled = 0;
    g_zombiePending = 0;
    g_tvZombieModelFails = 0;
    g_zombieUseFallbackPeds = false;
    std::snprintf(g_zombieStatusCache, sizeof(g_zombieStatusCache), "0 alive | 0 killed");
}

void tick(ShadesState& s, HudSnapshot& snap, Ped player, Vehicle veh, Entity moveEnt,
          Vec3 pPos, float ft, float simTime,
          const ShviGuid* pedBuf, int pedN, const ShviGuid* vehBuf, int vehN)
{
    // Hidden 3D Zombie Arena IMAP Stream-Settle Guard
    if (g_arenaStreamFreezeTicks > 0) {
        --g_arenaStreamFreezeTicks;
        if ((g_arenaStreamFreezeTicks % 10) == 0) xnat::requestImap(kZombieArenaImap64);
        N::WORLD::REQUEST_COLLISION_AT_COORD(g_arenaStreamPos);
        float gz = 0.0f;
        bool floorReady = (g_arenaStreamFreezeTicks <= 50) &&
                          (N::WORLD::GET_GROUND_Z_FOR_3D_COORD(Vec3{ g_arenaStreamPos.x, g_arenaStreamPos.y, g_arenaStreamPos.z + 3.0f, 0.0f }, 0, &gz) != 0) &&
                          (gz > 140.0f && gz < 160.0f);
        if (floorReady) {
            N::ENTITY::SET_ENTITY_COORDS_NO_OFFSET(moveEnt, Vec3{ g_arenaStreamPos.x, g_arenaStreamPos.y, gz + 1.0f, 0.0f }, true, false, false, 0.0f);
            N::ENTITY::FREEZE_ENTITY_POSITION(moveEnt, false);
            g_arenaStreamFreezeTicks = 0;
            pushToast("Hidden 3D Zombie Arena loaded! Floor collision active.");
        } else if (g_arenaStreamFreezeTicks == 0) {
            N::ENTITY::FREEZE_ENTITY_POSITION(moveEnt, false);
        }
    }

    // Real GTA VI Zombie Horde Manager
    if (FG_SCOPE(s.zombieHordeAuto); s.zombieHordeAuto && !g_prevZombieHordeAuto) {
        g_zombieHordeTimer = 1.05f;
    } else if (!s.zombieHordeAuto && g_prevZombieHordeAuto) {
        spawner::cancelQueuedByCallback(&onRealZombieSpawned);
    }
    g_prevZombieHordeAuto = s.zombieHordeAuto;

    if (!g_spawnedZombies.empty() || s.zombieHordeAuto || g_zombiePending > 0) {
        int aliveCount = 0;
        const bool reassert = (++g_zombieManageTick >= 25);
        if (reassert) g_zombieManageTick = 0;

        for (int i = (int)g_spawnedZombies.size() - 1; i >= 0; --i) {
            auto& z = g_spawnedZombies[i];
            if (!z.ped.valid() || !N::ENTITY::DOES_ENTITY_EXIST(z.ped)) {
                if (!z.countedDead) ++g_zombiesKilled;
                g_spawnedZombies.erase(g_spawnedZombies.begin() + i);
                continue;
            }
            if (N::ENTITY::IS_ENTITY_DEAD(z.ped)) {
                if (!z.countedDead) { z.countedDead = true; ++g_zombiesKilled; }
                z.deadTimer += ft;
                if (z.deadTimer >= 9.0f) {
                    N::ENTITY::SET_ENTITY_VISIBLE(z.ped, false);
                    N::ENTITY::SET_ENTITY_COMPLETELY_DISABLE_COLLISION(z.ped, false, false);
                    N::ENTITY::SET_ENTITY_COORDS_NO_OFFSET(z.ped, Vec3{ 0.0f, 0.0f, -500.0f, 0.0f });
                    g_spawnedZombies.erase(g_spawnedZombies.begin() + i);
                }
                continue;
            }
            float dist = vDist(pPos, N::ENTITY::GET_ENTITY_COORDS(z.ped, false));
            if (dist > 115.0f) {
                N::ENTITY::SET_ENTITY_VISIBLE(z.ped, false);
                N::ENTITY::SET_ENTITY_COORDS_NO_OFFSET(z.ped, Vec3{ 0.0f, 0.0f, -500.0f, 0.0f });
                g_spawnedZombies.erase(g_spawnedZombies.begin() + i);
                continue;
            }
            ++aliveCount;
            if (!z.setupDone) {
                if (z.setupDelayTicks > 0) {
                    --z.setupDelayTicks;
                } else {
                    applyZombieBehavior(z.ped, player, s, z.isBrute, true);
                    z.setupDone = true;
                }
            } else if (reassert) {
                applyZombieBehavior(z.ped, player, s, z.isBrute, false);
            }
        }

        if (FG_SCOPE(s.zombieHordeAuto); s.zombieHordeAuto) {
            g_zombieHordeTimer += ft;
            int cap = std::clamp(s.zombieWaveSize, 2, 16);
            if (g_zombieHordeTimer >= 1.15f && g_zombiePending < 2 && (aliveCount + g_zombiePending) < cap) {
                g_zombieHordeTimer = 0.0f;
                static int s_hordeAngleIdx = 0;
                int k = s_hordeAngleIdx++;
                float ang = (k * 2.39996f) + simTime * 0.25f;
                const bool onSkyArena = (pPos.z > 120.0f);
                float rad = onSkyArena ? (6.5f + (k % 3) * 2.0f) : (12.0f + (k % 4) * 2.5f);
                Vec3 dst{ pPos.x + std::cos(ang) * rad, pPos.y + std::sin(ang) * rad, pPos.z, 0.0f };
                bool isBrute = ((k % 4) == 3);
                float faceDeg = std::fmod(std::atan2(pPos.x - dst.x, pPos.y - dst.y) * (180.0f / kPi) + 360.0f, 360.0f);
                queueRealZombieAt(isBrute, dst, faceDeg);
            }
        }
        std::snprintf(g_zombieStatusCache, sizeof(g_zombieStatusCache), "%d alive | %d killed", aliveCount, g_zombiesKilled);
    }

    // Apocalypse Fog & Blackout Atmosphere
    if (FG_SCOPE(s.zombieAtmosphere); s.zombieAtmosphere) {
        if (!g_prevZombieAtmo) {
            N::WORLD::SET_FAR_ARTIFICIAL_LIGHTS_DISABLED(true);
            N::GRAPHICS::SET_TIMECYCLE_MODIFIER(joaat("NG_filmic04"));
            N::GRAPHICS::SET_TIMECYCLE_MODIFIER_STRENGTH(0.75f);
            g_prevZombieAtmo = true;
        }
    } else if (g_prevZombieAtmo) {
        if (!s.cityBlackout) N::WORLD::SET_FAR_ARTIFICIAL_LIGHTS_DISABLED(false);
        if (s.fpsClarityPresetIdx == 0) N::GRAPHICS::CLEAR_TIMECYCLE_MODIFIER();
        g_prevZombieAtmo = false;
    }

    // Zombie Apocalypse Mode (converts nearby ambient NPCs into unarmed shambling swarm)
    if (FG_SCOPE(s.zombieApocalypse); s.zombieApocalypse) {
        if (++g_zombieTick >= 20) {
            g_zombieTick = 0;
            int converted = 0;
            for (int i = 0; i < pedN && converted < 24; ++i) {
                Ped p(pedBuf[i]);
                if (p == player || !N::ENTITY::DOES_ENTITY_EXIST(p) || N::ENTITY::IS_ENTITY_DEAD(p)) continue;
                if (N::PED::IS_PED_IN_ANY_VEHICLE(p)) continue;
                float d = vDist(pPos, N::ENTITY::GET_ENTITY_COORDS(p, true));
                if (d < 75.0f) {
                    applyZombieBehavior(p, player, s, false, false);
                    ++converted;
                }
            }
        }
    }

    // Chaos Mode — Random Timed Events
    if (FG_SCOPE(s.chaosModeEnabled); s.chaosModeEnabled) {
        g_chaosPrevActive = true;
        g_chaosTimer += ft;
        if (g_chaosTimer >= std::max(4.0f, s.chaosIntervalSec)) {
            g_chaosTimer = 0.0f;
            static int s_chaosRoll = 0;
            int ev = (s_chaosRoll++ + (int)(simTime * 13.0f)) % 8;
            switch (ev) {
                case 0:
                    for (int i = 0; i < pedN; ++i) {
                        Ped p(pedBuf[i]);
                        if (p != player && N::ENTITY::DOES_ENTITY_EXIST(p) && vDist(pPos, N::ENTITY::GET_ENTITY_COORDS(p, true)) < 50.0f) {
                            N::PED::SET_PED_TO_RAGDOLL(p, 2500, 2500, 0x4349E22Bu);
                            N::ENTITY::SET_ENTITY_VELOCITY(p, { 0, 0, 28.0f, 0 });
                        }
                    }
                    std::snprintf(g_chaosEventCache, sizeof(g_chaosEventCache), "CHAOS: Yeet All Nearby Peds!");
                    break;
                case 1:
                    for (int i = 0; i < vehN; ++i) {
                        Vehicle v(vehBuf[i]);
                        if (N::ENTITY::DOES_ENTITY_EXIST(v) && vDist(pPos, N::ENTITY::GET_ENTITY_COORDS(v, true)) < 65.0f) {
                            N::VEHICLE::SET_VEHICLE_FORWARD_SPEED(v, 55.0f);
                        }
                    }
                    std::snprintf(g_chaosEventCache, sizeof(g_chaosEventCache), "CHAOS: Turbo Traffic Surge!");
                    break;
                case 2:
                    N::WEATHER::FORCE_LIGHTNING_FLASH_AT_COORDS(vAdd(pPos, Vec3{ 10.0f, 8.0f, 0.0f, 0 }));
                    N::WORLD::ADD_EXPLOSION(vAdd(pPos, Vec3{ 12.0f, 8.0f, 0.0f, 0 }), 33, 1.0f, true, false, 0.4f);
                    std::snprintf(g_chaosEventCache, sizeof(g_chaosEventCache), "CHAOS: Zeus Lightning Bolt!");
                    break;
                case 3:
                    for (int i = 0; i < vehN; ++i) {
                        Vehicle v(vehBuf[i]);
                        if (N::ENTITY::DOES_ENTITY_EXIST(v) && vDist(pPos, N::ENTITY::GET_ENTITY_COORDS(v, true)) < 60.0f) {
                            N::VEHICLE::_SET_ENTITY_MATERIAL_TINT_RGB(v, (i * 83) % 255, (i * 151) % 255, (i * 211) % 255);
                            N::VEHICLE::START_VEHICLE_ALARM(v);
                        }
                    }
                    std::snprintf(g_chaosEventCache, sizeof(g_chaosEventCache), "CHAOS: Disco Alarm Party!");
                    break;
                case 4:
                    N::WORLD::SET_GRAVITY_LEVEL(2);
                    std::snprintf(g_chaosEventCache, sizeof(g_chaosEventCache), "CHAOS: Moon Gravity!");
                    break;
                case 5:
                    N::WORLD::SET_GRAVITY_LEVEL(0);
                    N::ENTITY::SET_ENTITY_VELOCITY(moveEnt, { 0, 0, 18.0f, 0 });
                    std::snprintf(g_chaosEventCache, sizeof(g_chaosEventCache), "CHAOS: Surprise Super Hop!");
                    break;
                case 6:
                    for (int i = 0; i < vehN; ++i) {
                        Vehicle v(vehBuf[i]);
                        if (v != veh && N::ENTITY::DOES_ENTITY_EXIST(v) && vDist(pPos, N::ENTITY::GET_ENTITY_COORDS(v, true)) < 55.0f) {
                            for (int t = 0; t < 4; ++t) N::VEHICLE::SET_VEHICLE_TYRE_BURST(v, t, true, 1000.0f);
                        }
                    }
                    std::snprintf(g_chaosEventCache, sizeof(g_chaosEventCache), "CHAOS: Blown Traffic Tyres!");
                    break;
                default:
                    for (int i = 0; i < vehN; ++i) {
                        Vehicle v(vehBuf[i]);
                        if (v != veh && N::ENTITY::DOES_ENTITY_EXIST(v) && vDist(pPos, N::ENTITY::GET_ENTITY_COORDS(v, true)) < 55.0f) {
                            N::ENTITY::SET_ENTITY_VELOCITY(v, { 0, 0, 18.0f, 0 });
                        }
                    }
                    std::snprintf(g_chaosEventCache, sizeof(g_chaosEventCache), "CHAOS: Bouncing Traffic!");
                    break;
            }
            pushToast(g_chaosEventCache);
        }
    } else {
        if (g_chaosPrevActive) {
            N::WORLD::SET_GRAVITY_LEVEL(s.worldGravityIdx);
            g_chaosPrevActive = false;
        }
        g_chaosTimer = 0.0f;
    }

    std::snprintf(snap.chaosEventLabel, sizeof(snap.chaosEventLabel), "%s", g_chaosEventCache);
    std::snprintf(snap.zombieStatus, sizeof(snap.zombieStatus), "%s", g_zombieStatusCache);
}

bool handleAction(ActionId act, ShadesState& s, Ped player, Vehicle veh, Entity moveEnt,
                  Vec3 pPos, Vec3 fwd, float simTime,
                  const ShviGuid* vehBuf, int vehN)
{
    switch (act) {
        case ActionId::ZombieTeleportArena: {
            startArenaStreamWarp(moveEnt, Vec3{ 2068.80f, -6589.80f, 151.60f, 0.0f });
            pushToast("Streaming Hidden 3D Zombie Arena (IMAP 0xC2E80F6D4F63D7D0)...");
            return true;
        }
        case ActionId::ZombieSpawnWalker: {
            float dAhead = (pPos.z > 120.0f) ? 5.5f : 8.0f;
            Vec3 dst = vAdd(pPos, vScale(fwd, dAhead));
            float hdgDeg = N::ENTITY::GET_ENTITY_HEADING(player) * (180.0f / kPi);
            if (queueRealZombieAt(false, dst, std::fmod(hdgDeg + 180.0f, 360.0f))) {
                pushToast("Spawning Zombie (Walker)...");
            } else {
                pushToast("Zombie Walker stream unavailable right now");
            }
            return true;
        }
        case ActionId::ZombieSpawnBrute: {
            float dAhead = (pPos.z > 120.0f) ? 6.0f : 9.0f;
            Vec3 dst = vAdd(pPos, vScale(fwd, dAhead));
            float hdgDeg = N::ENTITY::GET_ENTITY_HEADING(player) * (180.0f / kPi);
            if (queueRealZombieAt(true, dst, std::fmod(hdgDeg + 180.0f, 360.0f))) {
                pushToast("Spawning Zombie (Brute)...");
            } else {
                pushToast("Zombie Brute stream unavailable right now");
            }
            return true;
        }
        case ActionId::ZombieSpawnWave: {
            int want = std::clamp(s.zombieWaveSize, 2, 16);
            int queued = 0;
            const bool onSkyArena = (pPos.z > 120.0f);
            for (int k = 0; k < want; ++k) {
                float ang = (k / (float)want) * 6.2831853f + simTime * 0.37f;
                float rad = onSkyArena ? (6.0f + (k % 3) * 2.0f) : (12.0f + (k % 3) * 3.0f);
                Vec3 dst{ pPos.x + std::cos(ang) * rad, pPos.y + std::sin(ang) * rad, pPos.z, 0.0f };
                bool isBrute = ((k % 4) == 3);
                float faceDeg = std::fmod(std::atan2(pPos.x - dst.x, pPos.y - dst.y) * (180.0f / kPi) + 360.0f, 360.0f);
                if (queueRealZombieAt(isBrute, dst, faceDeg)) ++queued;
            }
            pushToast("Queued Zombie Wave (" + std::to_string(queued) + " undead)!");
            return true;
        }
        case ActionId::ZombieClearAll: {
            int prevCnt = (int)g_spawnedZombies.size();
            clearAllSpawnedZombies();
            pushToast("Cleared " + std::to_string(prevCnt) + " spawned zombies");
            return true;
        }
        case ActionId::ZombieEquipHunterKit: {
            {
                shades::engine::ScriptCtxGuard ctx;
                N::WEAPON::GIVE_WEAPON_COLLECTION_TO_PED(player, data::kLoadoutKits[7].hash);
                N::WEAPON::GIVE_WEAPON_COLLECTION_TO_PED(player, data::kLoadoutKits[2].hash);
                N::WEAPON::SET_PED_AMMO_BY_TYPE(player, 0x63573CFAu, 500, 0x694CF143u);
                N::WEAPON::SET_CURRENT_PED_WEAPON(player, kZombieHunterGun, true, 0, false, true, 0);
                N::WEAPON::REFILL_AMMO_IN_CURRENT_PED_WEAPON(player);
            }
            pushToast("Equipped Zombie Hunter Kit (Klose K17 + Shotgun)!");
            return true;
        }
        case ActionId::TrafficKillNearbyEngines: {
            int cnt = 0;
            for (int i = 0; i < vehN; ++i) {
                Vehicle v(vehBuf[i]);
                if (v == veh || !N::ENTITY::DOES_ENTITY_EXIST(v)) continue;
                if (vDist(pPos, N::ENTITY::GET_ENTITY_COORDS(v, true)) <= 65.0f) {
                    N::VEHICLE::SET_VEHICLE_ENGINE_ON(v, false, true, true);
                    N::VEHICLE::SET_VEHICLE_ENGINE_HEALTH(v, 0.0f);
                    N::VEHICLE::SET_VEHICLE_FORWARD_SPEED(v, 0.0f);
                    ++cnt;
                }
            }
            pushToast("Killed engines on " + std::to_string(cnt) + " nearby vehicles!");
            return true;
        }
        case ActionId::TrafficBurstNearbyTyres: {
            int cnt = 0;
            for (int i = 0; i < vehN; ++i) {
                Vehicle v(vehBuf[i]);
                if (v == veh || !N::ENTITY::DOES_ENTITY_EXIST(v)) continue;
                if (vDist(pPos, N::ENTITY::GET_ENTITY_COORDS(v, true)) <= 65.0f) {
                    for (int t = 0; t < 6; ++t) N::VEHICLE::SET_VEHICLE_TYRE_BURST(v, t, true, 1000.0f);
                    ++cnt;
                }
            }
            pushToast("Burst tyres on " + std::to_string(cnt) + " nearby vehicles!");
            return true;
        }
        case ActionId::TrafficDiscoLightsBurst: {
            int cnt = 0;
            for (int i = 0; i < vehN; ++i) {
                Vehicle v(vehBuf[i]);
                if (!N::ENTITY::DOES_ENTITY_EXIST(v)) continue;
                if (vDist(pPos, N::ENTITY::GET_ENTITY_COORDS(v, true)) <= 65.0f) {
                    int r = (i * 97 + (int)(simTime * 180.0f)) % 255;
                    int g = (i * 53 + (int)(simTime * 230.0f) + 85) % 255;
                    int b = (i * 131 + (int)(simTime * 140.0f) + 170) % 255;
                    N::VEHICLE::SET_VEHICLE_LIGHTS(v, 2);
                    N::VEHICLE::SET_VEHICLE_FULLBEAM(v, true);
                    N::ENTITY::_SET_LIGHTS_COLOR_FOR_ENTITY(v, r, g, b);
                    N::VEHICLE::_SET_ENTITY_MATERIAL_TINT_RGB(v, r, g, b);
                    ++cnt;
                }
            }
            pushToast("Disco lights & paint on " + std::to_string(cnt) + " vehicles!");
            return true;
        }
        default:
            return false;
    }
}

void shutdown() {
    clearAllSpawnedZombies();
    if (g_prevZombieAtmo) {
        N::WORLD::SET_FAR_ARTIFICIAL_LIGHTS_DISABLED(false);
        N::GRAPHICS::CLEAR_TIMECYCLE_MODIFIER();
        g_prevZombieAtmo = false;
    }
}

} // namespace shades::features::zombie_chaos
