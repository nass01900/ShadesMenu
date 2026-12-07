#include "features/charswap_economy_fx.h"
#include "features/ptfx_spooner_fx.h"
#include "features/spawner_fx.h"
#include "engine/rage_engine.h"
#include "engine/crash_shield.h"
#include "engine/sig_scan.h"
#include "engine/script_ctx.h"
#include "engine/world_pools.h"
#include "natives.h"
#include "data/extra_natives.h"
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
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

using namespace shvi;
namespace N = shvi::natives;
namespace E = shades::engine;
namespace X = shades::xnat;

namespace shades::features::charswap_econ {

std::vector<std::string> g_playerVoiceLabels = { "(Click Scan Voicelines)" };

namespace {

constexpr float kDeg2Rad = 3.14159265358979323846f / 180.0f;

// Verified CharSwap / Streaming RVAs (matching CharSwapFx::s_sites)
constexpr uintptr_t kNativeLockObjRva = 0xAAD44E0;
constexpr uintptr_t kStreamBucketCnt  = 0x76D5CD4;
constexpr uintptr_t kStreamBucketArr  = 0x76D5CD8;

constexpr uintptr_t kRvaLock        = 0x0004B40;
constexpr uintptr_t kRvaUnlock      = 0x4D9DAB0;
constexpr uintptr_t kRvaStreamReq   = 0x3B25440;
constexpr uintptr_t kRvaStreamReady = 0x51E7FF0;
constexpr uintptr_t kRvaStreamRel   = 0x52D56F0;
constexpr uintptr_t kRvaPedInit     = 0x09AC2E0;
constexpr uintptr_t kRvaPedQueue    = 0x0C4FF40;

static constexpr const char* kPatLock        = "41 57 41 56 56 57 55 53 48 83 EC 28 8B 69 1C 48 8B 19";
static constexpr const char* kPatUnlock      = "48 8B 01 FF 49 10 75 2A 49 B8 00 00 00 00 FF FF FF FF";
static constexpr const char* kPatStreamReq   = "56 48 83 EC 60 89 54 24 48 48 89 CE F7 D2 66 C7 01 00 00";
static constexpr const char* kPatStreamReady = "56 48 83 EC 20 48 89 CE E8 ?? ?? ?? ?? 84 C0 74 0D 48 89 F1";
static constexpr const char* kPatStreamRel   = "56 48 83 EC 20 0F B7 01 A9 FF 3F 00 00 75 06 48 83 C4 20 5E C3";
static constexpr const char* kPatPedInit     = "56 57 48 83 EC 38 C5 F8 29 74 24 20 31 FF 48 89 CE 66 89 39";
static constexpr const char* kPatPedQueue    = "41 57 41 56 41 55 41 54 56 57 55 53 48 81 EC 78 02 00 00";

struct SwapSites {
    bool checked = false;
    bool ok = false;
    uintptr_t lockFn = 0, unlockFn = 0;
    uintptr_t streamReqFn = 0, streamReadyFn = 0, streamRelFn = 0;
    uintptr_t pedInitFn = 0, pedQueueFn = 0;
};
static SwapSites g_cs;

static void checkSwapSites() {
    if (g_cs.checked) return;
    uintptr_t base = E::mainModule().base;
    if (!base) return;
    g_cs.checked = true;
    auto findSite = [&](uintptr_t rva, const char* pat) -> uintptr_t {
        if (E::matchPatternAt(base + rva, pat)) return base + rva;
        return E::scanText(pat);
    };
    g_cs.lockFn        = findSite(kRvaLock, kPatLock);
    g_cs.unlockFn      = findSite(kRvaUnlock, kPatUnlock);
    g_cs.streamReqFn   = findSite(kRvaStreamReq, kPatStreamReq);
    g_cs.streamReadyFn = findSite(kRvaStreamReady, kPatStreamReady);
    g_cs.streamRelFn   = findSite(kRvaStreamRel, kPatStreamRel);
    g_cs.pedInitFn     = findSite(kRvaPedInit, kPatPedInit);
    g_cs.pedQueueFn    = findSite(kRvaPedQueue, kPatPedQueue);
    g_cs.ok = g_cs.lockFn && g_cs.unlockFn && g_cs.streamReqFn && g_cs.streamReadyFn &&
              g_cs.streamRelFn && g_cs.pedInitFn && g_cs.pedQueueFn;
}

static bool lookupStreamPacked(uint64_t key64, uint32_t& outPacked) {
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
        if (k == key64) return E::safeRead<uint32_t>(valsPtr + i * 4, outPacked);
    }
    return false;
}

enum class SwapPhase : int { Idle = 0, Streaming = 1, WaitingPed = 2, Settling = 3 };
struct SwapJob {
    SwapPhase phase = SwapPhase::Idle;
    int       presetIdx = 0;
    std::string targetLabel;
    uint32_t  packed = 0;
    uint64_t  key64 = 0;
    uint32_t  hash32 = 0;
    uint16_t  reqBuf[16]{};
    int       ticks = 0;
    Vec3      spawnPos{};
    Vec3      origPos{};
    float     origHeadingRad = 0.0f;
    Ped       candidatePed{};
    std::vector<ShviGuid>  beforePeds;
    std::vector<uintptr_t> beforePedPtrs;
};

struct PlayerVoiceScanJob {
    bool             active = false;
    int              curIdx = 0;
    int              drainTicks = 0;
    std::vector<int> found;
};
static PlayerVoiceScanJob g_pVoiceScan;
static std::vector<int>   g_pVoiceValidIdx;
static char               g_pVoiceStatus[64] = "Not scanned (Click Scan Voicelines)";
static int                g_pVoiceSpeakCooldown = 0;

static void startPlayerVoiceScan(Ped playerPed) {
    if (!playerPed.valid() || !N::ENTITY::DOES_ENTITY_EXIST(playerPed)) return;
    if (g_pVoiceScan.active) {
        pushToast("Player voice scan already running (~1s)...");
        return;
    }
    g_pVoiceScan.active = true;
    g_pVoiceScan.curIdx = 0;
    g_pVoiceScan.drainTicks = 2;
    g_pVoiceScan.found.clear();
    g_pVoiceScan.found.reserve(32);
    {
        E::ScriptCtxGuard ctx;
        if (ctx.active()) {
            N::AUDIO::STOP_CURRENT_PLAYING_SPEECH(playerPed, 0);
            N::AUDIO::STOP_CURRENT_PLAYING_AMBIENT_SPEECH(playerPed, 0);
            N::AUDIO::STOP_PED_SPEAKING(playerPed, false);
        }
    }
    constexpr int kSpCnt = (int)(sizeof(data::kAmbientSpeechLines) / sizeof(data::kAmbientSpeechLines[0]));
    std::snprintf(g_pVoiceStatus, sizeof(g_pVoiceStatus), "Scanning 0 / %d...", kSpCnt);
    pushToast("Scanning " + std::to_string(kSpCnt) + " GTA VI voicelines on your current character...");
}

static SwapJob g_swap;
static alignas(16) uint8_t s_swapPedDescRing[16][0x200]{};
static uint32_t s_swapPedDescSlot = 0;
static alignas(16) uint8_t s_swapNoCb[32]{};
struct DeferredSwapStream {
    uint16_t reqBuf[16]{};
    int      ticksLeft = 180;
};
static std::vector<DeferredSwapStream> g_deferredSwapStreams;
static Ped     g_origPlayerPed{};
static Ped     g_swappedPed{};
static bool    g_isSwapped = false;
static char    g_curCharLabel[48] = "Original";
static int     g_moneyTick = 0;
static int     g_qtePulseTick = 0;

template <typename Fn>
static bool withGameLockSafe(Fn&& fn) {
    uintptr_t base = E::mainModule().base;
    if (!g_cs.lockFn || !g_cs.unlockFn || !base) return false;
    return E::crash_shield::runLocked(base + kNativeLockObjRva, g_cs.lockFn, g_cs.unlockFn, std::forward<Fn>(fn));
}
static void releaseSwapStream(bool deferForSafety = false) {
    if (g_cs.ok && (g_swap.reqBuf[0] & 0x3FFFu) != 0) {
        if (deferForSafety) {
            DeferredSwapStream d{};
            std::memcpy(d.reqBuf, g_swap.reqBuf, sizeof(d.reqBuf));
            d.ticksLeft = 180;
            g_deferredSwapStreams.push_back(d);
        } else {
            withGameLockSafe([&]() {
                reinterpret_cast<void(*)(void*)>(g_cs.streamRelFn)(g_swap.reqBuf);
            });
        }
        std::memset(g_swap.reqBuf, 0, sizeof(g_swap.reqBuf));
    }
}

static void pumpDeferredSwapStreams() {
    if (g_deferredSwapStreams.empty() || !g_cs.ok) return;
    for (int i = (int)g_deferredSwapStreams.size() - 1; i >= 0; --i) {
        if (--g_deferredSwapStreams[i].ticksLeft <= 0) {
            withGameLockSafe([&]() {
                reinterpret_cast<void(*)(void*)>(g_cs.streamRelFn)(g_deferredSwapStreams[i].reqBuf);
            });
            g_deferredSwapStreams.erase(g_deferredSwapStreams.begin() + i);
        }
    }
}

static void cleanupPedEntity(Ped p) {
    if (!p.valid() || !N::ENTITY::DOES_ENTITY_EXIST(p)) return;
    N::ENTITY::SET_ENTITY_VISIBLE(p, false);
    N::ENTITY::SET_ENTITY_COMPLETELY_DISABLE_COLLISION(p, false, false);
    N::ENTITY::FREEZE_ENTITY_POSITION(p, true);
    N::ENTITY::SET_ENTITY_COORDS_NO_OFFSET(p, Vec3{ 0.0f, 0.0f, -500.0f });
}

static bool invokeChangePlayerPed(Ped targetPed) {
    if (!targetPed.valid() || !N::ENTITY::DOES_ENTITY_EXIST(targetPed)) return false;
    if (!shviIsNativeAvailable(X::hash::CHANGE_PLAYER_PED)) {
        shviLog("[ShadesMenu] CharSwap: CHANGE_PLAYER_PED native unavailable");
        return false;
    }
    // Cleanly detach ped-bone PTFX loops before CHANGE_PLAYER_PED
    ptfx_spooner::clearPedAttachedLoops();
    // Verified 5-arg ABI from GTA6.dll @ 0x180049DB9..0x180049E26:
    // bool CHANGE_PLAYER_PED(Player playerIndex=0, Ped newPed, bool p2=false, bool p3=false, bool p4=false)
    // Must execute inside ScriptCtxGuard so active scrThread->m_handler is non-null!
    bool ret = false;
    {
        shades::engine::ScriptCtxGuard ctx;
        ret = shvi::invoke<bool>(X::hash::CHANGE_PLAYER_PED, 0, targetPed, false, false, false);
    }
    Ped nowPlayer = N::PLAYER::PLAYER_PED_ID();
    bool switched = (nowPlayer == targetPed);
    char buf[160]{};
    std::snprintf(buf, sizeof(buf), "[ShadesMenu] CharSwap: CHANGE_PLAYER_PED ret=%d switched=%d (target=%llX now=%llX)",
        ret ? 1 : 0, switched ? 1 : 0,
        static_cast<unsigned long long>(targetPed.lo),
        static_cast<unsigned long long>(nowPlayer.lo));
    shviLog(buf);
    return switched;
}

static void restoreOriginalCharacter() {
    if (!g_isSwapped) {
        pushToast("Already playing original character");
        return;
    }
    if (!g_origPlayerPed.valid() || !N::ENTITY::DOES_ENTITY_EXIST(g_origPlayerPed)) {
        pushToast("Cannot restore: original character ped no longer exists");
        return;
    }
    Ped cur = N::PLAYER::PLAYER_PED_ID();
    Vec3 curPos{};
    float curHead = 0.0f;
    if (cur.valid() && N::ENTITY::DOES_ENTITY_EXIST(cur)) {
        curPos = N::ENTITY::GET_ENTITY_COORDS(cur, true);
        curHead = N::ENTITY::GET_ENTITY_HEADING(cur);
    }
    N::ENTITY::SET_ENTITY_INVINCIBLE(g_origPlayerPed, false);
    N::ENTITY::SET_ENTITY_COMPLETELY_DISABLE_COLLISION(g_origPlayerPed, true, true);
    N::ENTITY::SET_ENTITY_VISIBLE(g_origPlayerPed, true);
    N::ENTITY::FREEZE_ENTITY_POSITION(g_origPlayerPed, false);
    if (curPos.x != 0.0f || curPos.y != 0.0f) {
        N::ENTITY::SET_ENTITY_COORDS_NO_OFFSET(g_origPlayerPed, curPos);
        N::ENTITY::SET_ENTITY_HEADING(g_origPlayerPed, curHead);
    }
    if (!invokeChangePlayerPed(g_origPlayerPed)) {
        // Re-park original ped safely; NEVER hide/freeze the active player ped if swap failed!
        pushToast("Restore original character failed (exit vehicle/cutscene and retry)");
        return;
    }
    if (g_swappedPed.valid() && g_swappedPed != g_origPlayerPed) {
        cleanupPedEntity(g_swappedPed);
    }
    g_swappedPed = {};
    g_isSwapped = false;
    std::snprintf(g_curCharLabel, sizeof(g_curCharLabel), "Original");
    pushToast("Restored original character");
}

static void startCharSwapCustom(uint32_t hash32, uint64_t key64, uint32_t packedHint, const std::string& label, Ped playerPed) {
    checkSwapSites();
    if (!g_cs.ok) {
        pushToast("CharSwap refused: ped engine sig mismatch");
        return;
    }
    if (!shviIsNativeAvailable(X::hash::CHANGE_PLAYER_PED)) {
        pushToast("CharSwap refused: CHANGE_PLAYER_PED unavailable");
        return;
    }
    if (N::PED::IS_PED_IN_ANY_VEHICLE(playerPed)) {
        pushToast("Exit vehicle first before swapping character");
        return;
    }
    if (N::ENTITY::IS_ENTITY_IN_WATER(playerPed) ||
        N::PED::IS_PED_SWIMMING(playerPed) ||
        N::PED::IS_PED_SWIMMING_UNDER_WATER(playerPed)) {
        pushToast("Move onto dry land before swapping character!");
        return;
    }
    uint32_t packed = packedHint;
    if (packed == 0 && !lookupStreamPacked(key64, packed)) {
        if (!spawner::findPedByHash32(hash32, key64, packed)) {
            pushToast("Model not found in live ped pool: " + label);
            return;
        }
        if (packed == 0) lookupStreamPacked(key64, packed);
    }
    if (packed == 0) {
        pushToast("Stream handle unavailable for: " + label);
        return;
    }

    if (!g_isSwapped) {
        g_origPlayerPed = playerPed;
    }
    if (g_swap.phase != SwapPhase::Idle) {
        releaseSwapStream(g_swap.phase == SwapPhase::WaitingPed);
        if (g_swap.candidatePed.valid() && g_swap.candidatePed != g_origPlayerPed && g_swap.candidatePed != g_swappedPed) {
            cleanupPedEntity(g_swap.candidatePed);
        }
        g_swap.candidatePed = {};
        g_swap.phase = SwapPhase::Idle;
    }

    g_swap.presetIdx = -1;
    g_swap.targetLabel = label;
    g_swap.packed = packed;
    g_swap.key64 = key64;
    g_swap.hash32 = hash32;
    g_swap.ticks = 0;
    g_swap.candidatePed = {};
    std::memset(g_swap.reqBuf, 0, sizeof(g_swap.reqBuf));

    withGameLockSafe([&]() {
        reinterpret_cast<void(*)(void*, uint32_t)>(g_cs.streamReqFn)(g_swap.reqBuf, packed);
    });

    g_swap.beforePeds.clear();
    g_swap.phase = SwapPhase::Streaming;
    {
        char logBuf[180]{};
        std::snprintf(logBuf, sizeof(logBuf), "[ShadesMenu] CharSwap start: '%s' key=0x%llX hash32=0x%08X packed=0x%X",
            label.c_str(), static_cast<unsigned long long>(key64), hash32, packed);
        shviLog(logBuf);
    }
    pushToast("Streaming character: " + label + "...");
}

static void startCharSwap(int presetIdx, Ped playerPed) {
    constexpr int kCount = (int)(sizeof(data::kCharSwapPresets) / sizeof(data::kCharSwapPresets[0]));
    presetIdx = std::clamp(presetIdx, 0, kCount - 1);
    const auto& cs = data::kCharSwapPresets[presetIdx];
    startCharSwapCustom(cs.hash32, cs.hash64, 0, cs.label, playerPed);
}

} // anonymous namespace

void tick(ShadesState& s, HudSnapshot& snap, Ped playerPed, Vehicle veh, Vec3 pPos, float pHeading) {
    pumpDeferredSwapStreams();
    if (!playerPed.valid()) return;

    // 1. Emergency death auto-restore when swapped into another model
    if (g_isSwapped && N::ENTITY::GET_ENTITY_HEALTH(playerPed) <= 5) {
        restoreOriginalCharacter();
    }

    // 2. Drive active Character Swap async state machine
    if (g_swap.phase == SwapPhase::Streaming) {
        ++g_swap.ticks;
        bool ready = false;
        withGameLockSafe([&]() {
            ready = reinterpret_cast<bool(*)(void*)>(g_cs.streamReadyFn)(g_swap.reqBuf);
        });

        if (ready) {
            float rad = pHeading * kDeg2Rad;
            float fx = -std::sin(rad), fy = std::cos(rad);
            g_swap.origPos = pPos;
            g_swap.origHeadingRad = N::ENTITY::GET_ENTITY_HEADING(playerPed);
            // Snapshot live peds RIGHT BEFORE queuing creation — BOTH raw CPed* pointers AND GUIDs!
            static uintptr_t s_prePtrBuf[1024];
            int prePtrN = E::pools::getAllPedPtrs(s_prePtrBuf, 1024);
            g_swap.beforePedPtrs.assign(s_prePtrBuf, s_prePtrBuf + prePtrN);

            static ShviGuid s_preBuf[1024];
            int preN = E::pools::getAllPeds(s_preBuf, 1024);
            g_swap.beforePeds.assign(s_preBuf, s_preBuf + preN);

            // Spawn 2.0m behind player out of view, then morph in-place once CHANGE_PLAYER_PED succeeds
            g_swap.spawnPos = Vec3{ pPos.x - fx * 2.0f, pPos.y - fy * 2.0f, pPos.z };
            alignas(16) float mat[16] = {
                -fy,  fx, 0.0f,  fx,
                -fx, -fy, 0.0f, -fy,
                 0.0f, 0.0f, 1.0f, 0.0f,
                 g_swap.spawnPos.x, g_swap.spawnPos.y, g_swap.spawnPos.z, 0.0f
            };
            uint8_t* desc = s_swapPedDescRing[s_swapPedDescSlot++ & 15u];
            std::memset(desc, 0, 0x200);
            uint32_t pk = g_swap.packed;
            int qRet = -1;
            withGameLockSafe([&]() {
                reinterpret_cast<void(*)(void*, const uint32_t*, const float*)>(g_cs.pedInitFn)(desc, &pk, mat);
                *reinterpret_cast<uint16_t*>(desc + 0x00) = 1;
                *reinterpret_cast<uint32_t*>(desc + 0x04) = 7;
                desc[0x08] = 6;
                *reinterpret_cast<uint32_t*>(desc + 0x60) = 0x01010100u;
                desc[0x64] = 1; desc[0x6D] = 1; desc[0x73] = 1;
                *reinterpret_cast<uint32_t*>(desc + 0x154) = 0;
                desc[0x158] = 0;
                using PedQueueFn = int(*)(void*, void*, void*, void*, uint16_t, void*);
                qRet = reinterpret_cast<PedQueueFn>(g_cs.pedQueueFn)(s_swapNoCb, s_swapNoCb, s_swapNoCb, desc, static_cast<uint16_t>(1), s_swapNoCb);
            });
            if (qRet < 0) {
                releaseSwapStream(true);
                g_swap.phase = SwapPhase::Idle;
                pushToast("CharSwap queue rejected by engine");
            } else {
                char logBuf[160]{};
                std::snprintf(logBuf, sizeof(logBuf), "[ShadesMenu] CharSwap queued ped (prePtrs=%d preGuids=%d) at (%.1f, %.1f, %.1f)",
                    prePtrN, preN, g_swap.spawnPos.x, g_swap.spawnPos.y, g_swap.spawnPos.z);
                shviLog(logBuf);
                g_swap.phase = SwapPhase::WaitingPed;
                g_swap.ticks = 0;
            }
        } else if (g_swap.ticks > 180) {
            releaseSwapStream();
            g_swap.phase = SwapPhase::Idle;
            shviLog("[ShadesMenu] CharSwap stream timed out");
            pushToast("CharSwap stream timed out");
        }
    } else if (g_swap.phase == SwapPhase::WaitingPed) {
        ++g_swap.ticks;
        Ped created{};
        float bestScore = 1e12f;
        int totalSeen = 0;

        // Primary path: diff raw CPed* pointers directly in game's CPed pools and mint GUID on the newly created ped!
        static uintptr_t s_nowPtrs[1024];
        int ptrN = E::pools::getAllPedPtrs(s_nowPtrs, 1024);
        totalSeen = ptrN;
        for (int i = 0; i < ptrN; ++i) {
            bool existed = false;
            for (uintptr_t bp : g_swap.beforePedPtrs) {
                if (bp == s_nowPtrs[i]) { existed = true; break; }
            }
            if (existed) continue;
            ShviGuid g{};
            if (!E::pools::buildEntityGuid(s_nowPtrs[i], g)) continue;
            Ped cand(g);
            if (!cand.valid() || cand == playerPed || cand == g_origPlayerPed || !N::ENTITY::DOES_ENTITY_EXIST(cand)) continue;
            Vec3 cp = N::ENTITY::GET_ENTITY_COORDS(cand, false);
            float dx = cp.x - g_swap.spawnPos.x, dy = cp.y - g_swap.spawnPos.y;
            float d2 = dx * dx + dy * dy;
            uint64_t cm = N::ENTITY::GET_ENTITY_MODEL(cand);
            bool mMatch = (cm == g_swap.key64 || static_cast<uint32_t>(cm) == g_swap.hash32);
            if (!mMatch && d2 > 22.0f * 22.0f) continue;
            float sc = mMatch ? (d2 * 0.01f) : (d2 + 100.0f);
            if (sc < bestScore) { bestScore = sc; created = cand; }
        }

        // Secondary fallback: GUID pool diff
        if (!created.valid()) {
            static ShviGuid s_now[1024];
            int n = E::pools::getAllPeds(s_now, 1024);
            if (n > totalSeen) totalSeen = n;
            for (int i = 0; i < n; ++i) {
                bool existed = false;
                for (const auto& b : g_swap.beforePeds) {
                    if (b.lo == s_now[i].lo && b.hi == s_now[i].hi) { existed = true; break; }
                }
                if (existed) continue;
                Ped cand(s_now[i]);
                if (!cand.valid() || cand == playerPed || cand == g_origPlayerPed || !N::ENTITY::DOES_ENTITY_EXIST(cand)) continue;
                Vec3 cp = N::ENTITY::GET_ENTITY_COORDS(cand, false);
                float dx = cp.x - g_swap.spawnPos.x, dy = cp.y - g_swap.spawnPos.y;
                float d2 = dx * dx + dy * dy;
                uint64_t cm = N::ENTITY::GET_ENTITY_MODEL(cand);
                bool mMatch = (cm == g_swap.key64 || static_cast<uint32_t>(cm) == g_swap.hash32);
                if (!mMatch && d2 > 22.0f * 22.0f) continue;
                float sc = mMatch ? (d2 * 0.01f) : (d2 + 100.0f);
                if (sc < bestScore) { bestScore = sc; created = cand; }
            }
        }
        if (created.valid()) {
            char logBuf[160]{};
            std::snprintf(logBuf, sizeof(logBuf), "[ShadesMenu] CharSwap found candidate ped=%llX model=0x%llX (ticks=%d, totalPeds=%d)",
                static_cast<unsigned long long>(created.lo),
                static_cast<unsigned long long>(N::ENTITY::GET_ENTITY_MODEL(created)),
                g_swap.ticks, totalSeen);
            shviLog(logBuf);
            g_swap.candidatePed = created;
            g_swap.phase = SwapPhase::Settling;
            g_swap.ticks = 0;
        } else if (g_swap.ticks > 360) {
            releaseSwapStream(true);
            g_swap.phase = SwapPhase::Idle;
            shviLog("[ShadesMenu] CharSwap WaitingPed timed out after 360 ticks");
            pushToast("CharSwap ped creation timed out");
        }
    } else if (g_swap.phase == SwapPhase::Settling) {
        ++g_swap.ticks;
        Ped created = g_swap.candidatePed;
        if (!created.valid() || !N::ENTITY::DOES_ENTITY_EXIST(created)) {
            releaseSwapStream();
            g_swap.candidatePed = {};
            g_swap.phase = SwapPhase::Idle;
            pushToast("CharSwap cancelled: spawned ped vanished");
        } else if (g_swap.ticks >= 6 && (g_swap.ticks % 2 == 0)) {
            // Wait >=6 ticks for ped skeleton/components to settle, then invoke CHANGE_PLAYER_PED inside ScriptCtxGuard
            Vec3 livePos = N::ENTITY::GET_ENTITY_COORDS(playerPed, true);
            float liveHead = N::ENTITY::GET_ENTITY_HEADING(playerPed);
            Ped prevSwapped = g_swappedPed;

            if (invokeChangePlayerPed(created)) {
                releaseSwapStream();
                g_swap.candidatePed = {};
                g_swap.phase = SwapPhase::Idle;

                // Morph seamlessly in-place onto exact previous player position & heading!
                N::ENTITY::SET_ENTITY_COORDS_NO_OFFSET(created, livePos);
                N::ENTITY::SET_ENTITY_HEADING(created, liveHead);

                // Clean up any previous intermediate swapped ped
                if (prevSwapped.valid() && prevSwapped != g_origPlayerPed && prevSwapped != created) {
                    cleanupPedEntity(prevSwapped);
                }

                // Park original protagonist ped safely hidden/frozen underground so Restore always works
                if (g_origPlayerPed.valid() && g_origPlayerPed != created && N::ENTITY::DOES_ENTITY_EXIST(g_origPlayerPed)) {
                    N::ENTITY::SET_ENTITY_INVINCIBLE(g_origPlayerPed, true);
                    N::ENTITY::SET_ENTITY_VISIBLE(g_origPlayerPed, false);
                    N::ENTITY::SET_ENTITY_COMPLETELY_DISABLE_COLLISION(g_origPlayerPed, false, false);
                    N::ENTITY::FREEZE_ENTITY_POSITION(g_origPlayerPed, true);
                    N::ENTITY::SET_ENTITY_COORDS_NO_OFFSET(g_origPlayerPed, Vec3{ livePos.x, livePos.y, livePos.z - 25.0f });
                }

                g_swappedPed = created;
                g_isSwapped = true;
                const char* lbl = !g_swap.targetLabel.empty() ? g_swap.targetLabel.c_str()
                    : (g_swap.presetIdx >= 0 ? data::kCharSwapPresets[g_swap.presetIdx].label : "Custom Ped");
                std::snprintf(g_curCharLabel, sizeof(g_curCharLabel), "%s", lbl);
                pushToast(std::string("Morphed into ") + lbl);
                if (s.charSwapAutoScanVoices) {
                    startPlayerVoiceScan(created);
                }
            } else if (g_swap.ticks >= 30) {
                // Declined after retries — remove spawned ped so no stray clone stands in front of you!
                cleanupPedEntity(created);
                releaseSwapStream();
                g_swap.candidatePed = {};
                g_swap.phase = SwapPhase::Idle;
                pushToast("CharSwap declined by engine (stay on foot outside cutscenes)");
            }
        }
    }

    // 3. Auto-Keep Minimum Wallet & Rich NPC Loot Drops
    if (++g_moneyTick >= 25) {
        g_moneyTick = 0;
        if (s.keepMinCash && s.targetCashAmount > 0) {
            N::PED::SET_PED_MONEY(playerPed, s.targetCashAmount);
        }
        if (s.richNpcDrops) {
            static ShviGuid s_pbuf[128];
            int pn = E::pools::getAllPeds(s_pbuf, 128);
            for (int i = 0; i < pn; ++i) {
                Ped p(s_pbuf[i]);
                if (p == playerPed || !N::ENTITY::DOES_ENTITY_EXIST(p)) continue;
                Vec3 ep = N::ENTITY::GET_ENTITY_COORDS(p, true);
                float dx = ep.x - pPos.x, dy = ep.y - pPos.y;
                if (dx * dx + dy * dy < 35.0f * 35.0f) {
                    N::PED::SET_PED_MONEY(p, s.npcDropCashAmount);
                }
            }
        }
    }

    // 4. Instant Vehicle Hotwire Skip
    if (s.instantHotwireSkip) {
        if (veh.valid() && N::ENTITY::DOES_ENTITY_EXIST(veh)) {
            N::VEHICLE::SET_VEHICLE_NEEDS_HOTWIRE(veh, false);
            N::VEHICLE::SET_VEHICLE_DOORS_LOCKED(veh, 1);
            N::VEHICLE::SET_VEHICLE_ENGINE_ON(veh, true, true, false);
        } else if (N::PED::IS_PED_TRYING_TO_ENTER_A_LOCKED_VEHICLE(playerPed)) {
            static ShviGuid s_vbuf[64];
            int vn = E::pools::getAllVehicles(s_vbuf, 64);
            for (int i = 0; i < vn; ++i) {
                Vehicle v(s_vbuf[i]);
                if (!N::ENTITY::DOES_ENTITY_EXIST(v)) continue;
                Vec3 vp = N::ENTITY::GET_ENTITY_COORDS(v, true);
                float dx = vp.x - pPos.x, dy = vp.y - pPos.y;
                if (dx * dx + dy * dy < 36.0f) {
                    N::VEHICLE::SET_VEHICLE_NEEDS_HOTWIRE(v, false);
                    N::VEHICLE::SET_VEHICLE_DOORS_LOCKED(v, 1);
                }
            }
        }
    }

    // 5. Instant Hold Prompts & Auto-QTE Assist
    if (s.instantHoldPrompts) {
        ++g_qtePulseTick;
        if ((GetAsyncKeyState('E') & 0x8000) || (GetAsyncKeyState('F') & 0x8000) || (GetAsyncKeyState(VK_SPACE) & 0x8000)) {
            // Pulse common interact / mash action hashes
            float val = (g_qtePulseTick & 1) ? 1.0f : 0.0f;
            N::PAD::SET_CONTROL_VALUE_NEXT_FRAME(0, 0xCEFD9220u, 1.0f); // INPUT_CONTEXT / interact
            N::PAD::SET_CONTROL_VALUE_NEXT_FRAME(0, 0x8AAA0AD4u, val);  // QTE mash
        }
    }

    // 6. Paced Async Player Voice Scanner (exact same safe audio-slot pacing as Scene Creator)
    if (g_pVoiceSpeakCooldown > 0) --g_pVoiceSpeakCooldown;
    if (g_pVoiceScan.active) {
        if (g_pVoiceScan.drainTicks > 0) {
            --g_pVoiceScan.drainTicks;
        } else {
            constexpr int kSpCnt = (int)(sizeof(data::kAmbientSpeechLines) / sizeof(data::kAmbientSpeechLines[0]));
            bool hit = false;
            int tested = 0;
            {
                E::ScriptCtxGuard ctx;
                if (ctx.active()) {
                    while (g_pVoiceScan.curIdx < kSpCnt && tested < 4 && !hit) {
                        int i = g_pVoiceScan.curIdx++;
                        ++tested;
                        N::AUDIO::AmbientSpeechParams prm{};
                        prm.speechNameHash   = joaat(data::kAmbientSpeechLines[i].value);
                        prm.variation        = 0;
                        prm.speechParamsHash = joaat("SPEECH_PARAMS_FORCE");
                        prm.priority         = 1;
                        prm.flags[4]         = 2;
                        prm.field40          = 0x102;
                        if (N::AUDIO::PLAY_PED_AMBIENT_SPEECH_NATIVE(playerPed, &prm)) {
                            g_pVoiceScan.found.push_back(i);
                            N::AUDIO::STOP_CURRENT_PLAYING_AMBIENT_SPEECH(playerPed, 0);
                            g_pVoiceScan.drainTicks = 4; // let audio thread drain speech slot safely
                            hit = true;
                        }
                    }
                }
            }
            if (g_pVoiceScan.curIdx >= kSpCnt) {
                g_pVoiceScan.active = false;
                g_pVoiceValidIdx = g_pVoiceScan.found;
                std::vector<std::string> labels;
                labels.reserve(std::max<size_t>(1, g_pVoiceValidIdx.size()));
                for (int idx : g_pVoiceValidIdx) {
                    if (idx >= 0 && idx < kSpCnt) labels.emplace_back(data::kAmbientSpeechLines[idx].label);
                }
                if (labels.empty()) {
                    labels.emplace_back("(No ambient speech lines on this ped)");
                    std::snprintf(g_pVoiceStatus, sizeof(g_pVoiceStatus), "0 / %d lines (Silent ped)", kSpCnt);
                    pushToast("Voice Scan: 0 ambient speech lines on " + std::string(g_curCharLabel));
                } else {
                    std::snprintf(g_pVoiceStatus, sizeof(g_pVoiceStatus), "Found %d / %d working lines!", (int)g_pVoiceValidIdx.size(), kSpCnt);
                    pushToast("Voice Scan: " + std::to_string(g_pVoiceValidIdx.size()) + " working voicelines on " + std::string(g_curCharLabel) + "!");
                }
                {
                    std::lock_guard<std::mutex> lk(g_mutex);
                    g_playerVoiceLabels = std::move(labels);
                }
                s.charSwapVoiceIdx = 0;
            } else {
                std::snprintf(g_pVoiceStatus, sizeof(g_pVoiceStatus), "Scanning %d / %d (%d found)...",
                    g_pVoiceScan.curIdx, kSpCnt, (int)g_pVoiceScan.found.size());
            }
        }
    }

    std::snprintf(snap.charSwapStatus, sizeof(snap.charSwapStatus), "%s", g_curCharLabel);
    std::snprintf(snap.playerVoiceScanStatus, sizeof(snap.playerVoiceScanStatus), "%s", g_pVoiceStatus);
    snap.playerVoiceValidCount = (int)g_pVoiceValidIdx.size();
}

static void onPlayerCloneSpawned(int /*tag*/, Entity ent, bool ok, uint32_t /*hash32*/, const std::string& label) {
    if (!ok || !ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(ent)) {
        pushToast("Clone spawn failed");
        return;
    }
    Ped clone(ent);
    N::PED::SET_PED_COMBAT_ATTRIBUTES(clone, 46, true);
    pushToast("Spawned Clone: " + label);
}

bool handleAction(ActionId act, ShadesState& s, Ped playerPed, Vehicle veh, Vec3 pPos, float pHeading) {
    (void)veh;
    switch (act) {
        case ActionId::CharSwapApplySelected:
            startCharSwap(s.charSwapIdx, playerPed);
            return true;
        case ActionId::CharSwapQuickLucia:
            s.charSwapIdx = 0;
            startCharSwap(0, playerPed);
            return true;
        case ActionId::CharSwapQuickJason:
            s.charSwapIdx = 1;
            startCharSwap(1, playerPed);
            return true;
        case ActionId::CharSwapRestoreOriginal:
            restoreOriginalCharacter();
            if (s.charSwapAutoScanVoices && g_origPlayerPed.valid()) {
                startPlayerVoiceScan(g_origPlayerPed);
            }
            return true;

        case ActionId::CharSwapApplyLiveNpc: {
            uint32_t h32 = 0, packed = 0; uint64_t k64 = 0; std::string lbl;
            if (!spawner::getFullPoolModel(1, s.charSwapLiveNpcIdx, h32, k64, packed, lbl)) {
                pushToast("NPC pool still loading — wait 1s and retry");
                return true;
            }
            startCharSwapCustom(h32, k64, packed, lbl, playerPed);
            return true;
        }
        case ActionId::CharSwapApplyLiveAnimal: {
            uint32_t h32 = 0, packed = 0; uint64_t k64 = 0; std::string lbl;
            if (!spawner::getFullPoolModel(2, s.charSwapLiveAnimalIdx, h32, k64, packed, lbl)) {
                pushToast("Animal pool still loading — wait 1s and retry");
                return true;
            }
            startCharSwapCustom(h32, k64, packed, lbl, playerPed);
            return true;
        }
        case ActionId::CharSwapPossessNearest: {
            static ShviGuid s_pbuf[256];
            int n = E::pools::getAllPeds(s_pbuf, 256);
            Ped best{};
            float bestD2 = 35.0f * 35.0f;
            for (int i = 0; i < n; ++i) {
                Ped p(s_pbuf[i]);
                if (!p.valid() || p == playerPed || p == g_origPlayerPed || !N::ENTITY::DOES_ENTITY_EXIST(p)) continue;
                if (N::ENTITY::IS_ENTITY_DEAD(p)) continue;
                Vec3 ep = N::ENTITY::GET_ENTITY_COORDS(p, true);
                float dx = ep.x - pPos.x, dy = ep.y - pPos.y, dz = ep.z - pPos.z;
                float d2 = dx * dx + dy * dy + dz * dz;
                if (d2 < bestD2) { bestD2 = d2; best = p; }
            }
            if (!best.valid()) {
                pushToast("No living NPC within 35m to possess");
                return true;
            }
            uint64_t k64 = N::ENTITY::GET_ENTITY_MODEL(best);
            uint32_t h32 = static_cast<uint32_t>(k64), packed = 0;
            std::string lbl = "Nearest NPC";
            spawner::findPedByKey64(k64, h32, packed, lbl);
            startCharSwapCustom(h32, k64, packed, lbl, playerPed);
            return true;
        }
        case ActionId::CharSwapCloneSelf: {
            uint64_t k64 = N::ENTITY::GET_ENTITY_MODEL(playerPed);
            uint32_t h32 = static_cast<uint32_t>(k64), packed = 0;
            std::string lbl = g_curCharLabel;
            spawner::findPedByKey64(k64, h32, packed, lbl);
            float rad = pHeading * kDeg2Rad;
            Vec3 sp{ pPos.x - std::sin(rad) * 2.2f, pPos.y + std::cos(rad) * 2.2f, pPos.z };
            if (!spawner::enqueueSceneSpawn(1, h32, sp, pHeading, 0, &onPlayerCloneSpawned)) {
                if (!spawner::enqueueSceneSpawn(2, h32, sp, pHeading, 0, &onPlayerCloneSpawned)) {
                    pushToast("Could not resolve current model in live ped pool for cloning");
                    return true;
                }
            }
            pushToast("Cloning " + lbl + "...");
            return true;
        }
        case ActionId::CharSwapScanPlayerVoices:
            startPlayerVoiceScan(playerPed);
            return true;
        case ActionId::CharSwapSpeakScannedVoice: {
            if (g_pVoiceScan.active) {
                pushToast("Voice scan is still running (~1s)...");
                return true;
            }
            if (g_pVoiceSpeakCooldown > 0) return true;
            if (g_pVoiceValidIdx.empty()) {
                startPlayerVoiceScan(playerPed);
                return true;
            }
            g_pVoiceSpeakCooldown = 8;
            constexpr int kSpCnt = (int)(sizeof(data::kAmbientSpeechLines) / sizeof(data::kAmbientSpeechLines[0]));
            int sel = std::clamp(s.charSwapVoiceIdx, 0, (int)g_pVoiceValidIdx.size() - 1);
            int bankIdx = std::clamp(g_pVoiceValidIdx[sel], 0, kSpCnt - 1);
            const auto& sp = data::kAmbientSpeechLines[bankIdx];
            bool ok = false;
            {
                E::ScriptCtxGuard ctx;
                if (ctx.active()) {
                    N::AUDIO::STOP_CURRENT_PLAYING_AMBIENT_SPEECH(playerPed, 0);
                    N::AUDIO::AmbientSpeechParams prm{};
                    prm.speechNameHash   = joaat(sp.value);
                    prm.variation        = 0;
                    prm.speechParamsHash = joaat("SPEECH_PARAMS_FORCE");
                    prm.priority         = 1;
                    prm.flags[4]         = 2;
                    prm.field40          = 0x102;
                    ok = N::AUDIO::PLAY_PED_AMBIENT_SPEECH_NATIVE(playerPed, &prm);
                    if (!ok) {
                        prm.speechParamsHash = 0u;
                        ok = N::AUDIO::PLAY_PED_AMBIENT_SPEECH_NATIVE(playerPed, &prm);
                    }
                }
            }
            pushToast(ok ? (std::string("Spoke: ") + sp.label) : (std::string("Speech busy for: ") + sp.label));
            return true;
        }

        case ActionId::CashAdd10k:
            if (void* lp = shades::engine::rage::getLocalPlayerPed()) shades::engine::rage::invAddCash(lp, 10000u);
            pushToast("Added +$10,000 to Wallet!");
            return true;
        case ActionId::CashAdd100k:
            if (void* lp = shades::engine::rage::getLocalPlayerPed()) shades::engine::rage::invAddCash(lp, 100000u);
            pushToast("Added +$100,000 to Wallet!");
            return true;
        case ActionId::CashAdd1m:
            if (void* lp = shades::engine::rage::getLocalPlayerPed()) shades::engine::rage::invAddCash(lp, 1000000u);
            pushToast("Added +$1,000,000 to Wallet!");
            return true;
        case ActionId::CashApplyExact:
            N::PED::SET_PED_MONEY(playerPed, std::max(0, s.targetCashAmount));
            pushToast("Wallet applied: $" + std::to_string(std::max(0, s.targetCashAmount)));
            return true;

        case ActionId::MaxAllPlayerSkills: {
            N::PED::SET_PED_MAX_HEALTH(playerPed, 500);
            N::ENTITY::SET_ENTITY_HEALTH(playerPed, 500);
            N::PED::SET_PED_STAMINA_FULL_FRACTION(playerPed, 1.0f);
            N::PED::RESET_PED_STAMINA(playerPed);
            // Max all core ped attributes (Strength=19, Cardio/Stamina, Focus, etc.)
            for (int attr = 0; attr <= 24; ++attr) {
                N::PED::SET_ATTRIBUTE_BASE_RANK(playerPed, attr, 100);
            }
            N::PLAYER::VI_CHARGE_SPECIAL_ABILITY(playerPed, 0, 1.0f);
            N::PLAYER::RESET_PLAYER_ARREST_STATE(playerPed);
            for (int sl = 0; sl < 6; ++sl) {
                float mx = N::PED::GET_PED_MAX_ARMOUR_IN_SLOT(playerPed, sl);
                if (mx > 0.0f) N::PED::SET_PED_ARMOUR_IN_SLOT(playerPed, mx, sl);
            }
            pushToast("Maxed HP (500), Stamina, All Attributes, Focus & 6-Slot Armour!");
            return true;
        }
        case ActionId::UnlockAllWeaponsAndAmmo: {
            for (const auto& kit : data::kLoadoutKits) {
                N::WEAPON::GIVE_WEAPON_COLLECTION_TO_PED(playerPed, kit.hash);
            }
            for (uint32_t ah : data::kAllAmmoTypeHashes) {
                N::WEAPON::SET_PED_AMMO_BY_TYPE(playerPed, ah, 999);
            }
            N::WEAPON::REFILL_AMMO_IN_CURRENT_PED_WEAPON(playerPed);
            pushToast("Granted all 21 weapon kits & refilled all 33 ammo types!");
            return true;
        }
        case ActionId::UnlockAllRadioStations: {
            int cnt = 0;
            for (const auto& r : data::kRadioPresets) {
                if (r.hash != 0) { N::AUDIO::UNLOCK_RADIO_STATION(r.hash); ++cnt; }
            }
            pushToast("Unlocked all " + std::to_string(cnt) + " Leonida radio stations!");
            return true;
        }
        case ActionId::UnlockAllProgressionAwards: {
            for (int attr = 0; attr <= 24; ++attr) N::PED::SET_ATTRIBUTE_BASE_RANK(playerPed, attr, 100);
            N::PLAYER::VI_CHARGE_SPECIAL_ABILITY(playerPed, 0, 1.0f);
            for (const auto& kit : data::kLoadoutKits) N::WEAPON::GIVE_WEAPON_COLLECTION_TO_PED(playerPed, kit.hash);
            for (uint32_t ah : data::kAllAmmoTypeHashes) N::WEAPON::SET_PED_AMMO_BY_TYPE(playerPed, ah, 999);
            for (const auto& r : data::kRadioPresets) {
                if (r.hash != 0) N::AUDIO::UNLOCK_RADIO_STATION(r.hash);
            }
            for (int sl = 0; sl < 6; ++sl) {
                float mx = N::PED::GET_PED_MAX_ARMOUR_IN_SLOT(playerPed, sl);
                if (mx > 0.0f) N::PED::SET_PED_ARMOUR_IN_SLOT(playerPed, mx, sl);
            }
            pushToast("Master Unlock applied: All Skills, 21 Kits, 33 Ammo, 26 Radios & 6-Slot Armour!");
            return true;
        }
        default:
            return false;
    }
}

void shutdown() {
    releaseSwapStream();
    if (g_isSwapped) {
        restoreOriginalCharacter();
    }
}

} // namespace shades::features::charswap_econ
