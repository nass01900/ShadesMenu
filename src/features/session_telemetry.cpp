#include "features/session_telemetry.h"
#include "engine/sig_scan.h"
#include "engine/world_pools.h"
#include "natives.h"
#include "data/entity_tables.h"
#include "data/codename_tables.h"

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
#include <share.h>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

using namespace shvi;
namespace N = shvi::natives;
namespace E = shades::engine;

namespace shades::features::telemetry {

namespace {

static std::mutex g_logMtx;
static FILE*      g_fp = nullptr;
static bool       g_opened = false;
static bool       g_enabledCache = true;
static uint64_t   g_lastFlushMs = 0;

// 1 Hz watcher state (zero work on 59 of every 60 ticks!)
static int      g_pollTick = 55;
static bool     g_scriptsPrimed = false;
static std::unordered_map<uint32_t, uint8_t> g_activeScripts;
static bool     g_imapsPrimed = false;
static std::unordered_map<uint64_t, uint8_t> g_activeImaps;

// World / mission trigger diff state
static int      g_prevInterior = -999999;
static bool     g_prevInVeh = false;
static uint64_t g_prevVehModel = 0;
static uint32_t g_prevWep = 0;
static bool     g_prevMusic = false;
static int      g_prevWanted = -1;

// Perf stats (pure arithmetic — zero native calls!)
static double   g_tickSumMs = 0.0;
static float    g_tickPeakMs = 0.0f;
static int      g_tickSamples = 0;
static uint64_t g_lastPerfSummaryMs = 0;
static uint64_t g_lastSpikeLogMs = 0;

// F10 Bug-Mark edge detector
static bool     g_prevF10 = false;
static int      g_bugMarkIdx = 0;

static std::string resolveSessionLogPath() {
    char dllPath[MAX_PATH]{};
    HMODULE hm = nullptr;
    if (GetModuleHandleExA(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCSTR>(&resolveSessionLogPath), &hm) && hm) {
        if (GetModuleFileNameA(hm, dllPath, MAX_PATH) > 0) {
            std::string p(dllPath);
            // Strip filename -> ...\scripts
            size_t slash = p.find_last_of("\\/");
            if (slash != std::string::npos) {
                p.resize(slash);
                // If inside "...\scripts", place ShadesSession.log right beside ScriptHookVI.log in parent dir!
                size_t slash2 = p.find_last_of("\\/");
                if (slash2 != std::string::npos) {
                    std::string tail = p.substr(slash2 + 1);
                    for (char& c : tail) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
                    if (tail == "scripts") p.resize(slash2);
                }
                return p + "\\ShadesSession.log";
            }
        }
    }
    return "ShadesSession.log";
}

static void getTimestamp(char out[24]) {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    std::snprintf(out, 24, "%02u:%02u:%02u.%03u",
        (unsigned)st.wHour, (unsigned)st.wMinute, (unsigned)st.wSecond, (unsigned)st.wMilliseconds);
}

static void ensureOpenLocked() {
    if (g_opened) return;
    g_opened = true;
    std::string path = resolveSessionLogPath();
    g_fp = _fsopen(path.c_str(), "a", _SH_DENYNO);
    if (g_fp) {
        char ts[24]{};
        getTimestamp(ts);
        const auto& mod = E::mainModule();
        std::fprintf(g_fp, "\n=== SHADES SESSION START [%s] base=0x%llX ===\n",
            ts, static_cast<unsigned long long>(mod.base));
        std::fflush(g_fp);
        g_lastFlushMs = GetTickCount64();
        g_lastPerfSummaryMs = g_lastFlushMs;

        char logBuf[192]{};
        std::snprintf(logBuf, sizeof(logBuf), "[ShadesMenu] Session telemetry logging to: %s", path.c_str());
        shviLog(logBuf);
    }
}

static void writeLine(const char* tag, const char* body, bool flushNow = false) {
    if (!g_enabledCache) return;
    std::lock_guard<std::mutex> lk(g_logMtx);
    ensureOpenLocked();
    if (!g_fp) return;
    char ts[24]{};
    getTimestamp(ts);
    std::fprintf(g_fp, "[%s] %-14s %s\n", ts, tag, body);
    uint64_t now = GetTickCount64();
    if (flushNow || (now - g_lastFlushMs) >= 5000ULL) {
        std::fflush(g_fp);
        g_lastFlushMs = now;
    }
}

static const char* resolveQuickName(int entType, uint64_t mh) {
    uint32_t h32 = static_cast<uint32_t>(mh);
    if (entType == 2) {
        if (const char* n = data::lookupVehicleByModel(mh)) return n;
        if (const char* n = data::lookupVehicleByModel(h32)) return n;
        return "Veh";
    }
    if (entType == 1) {
        if (const auto* a = data::lookupAnimal(h32)) return a->name;
        if (const auto* a = data::lookupAnimal(mh)) return a->name;
        if (const char* n = data::lookupNpcByModel(mh)) return n;
        if (const char* n = data::lookupNpcByModel(h32)) return n;
        if (const char* n = data::lookupPedCodename(h32)) return n;
        return "Ped";
    }
    if (const char* n = data::lookupLootByModel(h32)) return n;
    return "Obj";
}

// Safely reads live running GtaThread script hashes from game_scarlett_master.exe (+0x9DF7858).
static void readActiveScripts(std::unordered_map<uint32_t, uint8_t>& out) {
    out.clear();
    const uintptr_t base = E::mainModule().base;
    if (!base) return;
    constexpr uintptr_t kThreadArrPtrRva = 0x9DF7858;
    constexpr uintptr_t kThreadCountRva  = 0x9DF7860;
    constexpr uintptr_t kGtaThreadVtbl   = 0x6308290;

    uintptr_t arrPtr = 0;
    uint16_t  count  = 0;
    if (!E::safeRead<uintptr_t>(base + kThreadArrPtrRva, arrPtr) || arrPtr < 0x10000ULL) return;
    if (!E::safeRead<uint16_t>(base + kThreadCountRva, count) || count == 0) return;
    if (count > 512u) count = 512u;

    const uintptr_t expectedVtbl = base + kGtaThreadVtbl;
    for (uint16_t i = 0; i < count; ++i) {
        uintptr_t t = 0;
        if (!E::safeRead<uintptr_t>(arrPtr + static_cast<uintptr_t>(i) * 8ULL, t) || t < 0x10000ULL) continue;
        uintptr_t vtbl = 0;
        uint8_t   state = 0;
        uint32_t  hash = 0;
        if (!E::safeRead<uintptr_t>(t + 0x000, vtbl) || vtbl != expectedVtbl) continue;
        if (!E::safeRead<uint8_t>(t + 0x344, state)) continue;
        if (!E::safeRead<uint32_t>(t + 0x348, hash) || hash == 0u) continue;
        out[hash] = state;
    }
}

// Safely reads live active 64-bit IMAPs from GTA VI's Swiss-table (+0x9DF7928 / +0x9DF7930).
// Group layout (0x210 bytes): 16 ctrl bytes + 16 x 0x20-byte entries (+0x00 hash64, +0x0C valid, +0x18 state; 3=unloaded).
// Batch-reads each 0x210-byte group in ONE SEH read instead of 49 separate safeRead calls (~50x faster!).
static void readActiveImaps(std::unordered_map<uint64_t, uint8_t>& out) {
    out.clear();
    const uintptr_t base = E::mainModule().base;
    if (!base) return;
    constexpr uintptr_t kImapGroupsCntRva = 0x9DF7928;
    constexpr uintptr_t kImapGroupsPtrRva = 0x9DF7930;

    uint32_t  numGroups = 0;
    uintptr_t groupsPtr = 0;
    if (!E::safeRead<uint32_t>(base + kImapGroupsCntRva, numGroups) || numGroups == 0 || numGroups > 4096u) return;
    if (!E::safeRead<uintptr_t>(base + kImapGroupsPtrRva, groupsPtr) || groupsPtr < 0x10000ULL) return;

    alignas(16) uint8_t groupBuf[0x210]{};
    for (uint32_t g = 0; g < numGroups; ++g) {
        const uintptr_t grp = groupsPtr + static_cast<uintptr_t>(g) * 0x210ULL;
        if (!E::safeReadBytes(grp, groupBuf, sizeof(groupBuf))) break;
        for (int s = 0; s < 16; ++s) {
            if ((groupBuf[s] & 0x80u) != 0u) continue; // empty or deleted slot
            const uint8_t* ent = groupBuf + 0x10u + static_cast<size_t>(s) * 0x20u;
            uint64_t h64 = 0;
            uint32_t valid = 0;
            uint8_t  state = ent[0x18];
            std::memcpy(&h64, ent + 0x00, sizeof(h64));
            std::memcpy(&valid, ent + 0x0C, sizeof(valid));
            if (h64 == 0ULL || valid == 0u) continue;
            if (state != 3u) {
                out[h64] = state;
            }
        }
    }
}

// Lightweight one-shot snapshot of nearest entities (only called on SCRIPT_START or BUG_MARK!).
static void logNearbyEntities(const char* reasonTag, Ped playerPed, Vec3 pPos, float maxDist, int maxItems) {
    struct NearEnt { float dist; int type; uint64_t mh; Vec3 pos; };
    std::vector<NearEnt> found;
    found.reserve(32);
    const float maxD2 = maxDist * maxDist;

    if (!E::pools::isReady()) return;

    static ShviGuid s_buf[256];
    auto scan = [&](int type, int n) {
        for (int i = 0; i < n; ++i) {
            Entity e(s_buf[i]);
            if (!e.valid() || e == Entity(playerPed) || !N::ENTITY::DOES_ENTITY_EXIST(e)) continue;
            Vec3 ep = N::ENTITY::GET_ENTITY_COORDS(e, false);
            float dx = ep.x - pPos.x, dy = ep.y - pPos.y, dz = ep.z - pPos.z;
            float d2 = dx * dx + dy * dy + dz * dz;
            if (d2 > maxD2) continue;
            found.push_back(NearEnt{ std::sqrt(d2), type, N::ENTITY::GET_ENTITY_MODEL(e), ep });
        }
    };

    // Stability: NEVER scan CObject pool here (minting hundreds of fwScriptGuid entries on transient map props
    // churns GTA VI's internal allocator). Only scan nearby Peds & Vehicles on explicit BUG_MARK!
    scan(1, E::pools::getAllPeds(s_buf, 64));
    scan(2, E::pools::getAllVehicles(s_buf, 32));

    std::sort(found.begin(), found.end(), [](const NearEnt& a, const NearEnt& b) { return a.dist < b.dist; });
    int cap = std::min<int>(static_cast<int>(found.size()), maxItems);
    for (int i = 0; i < cap; ++i) {
        const auto& e = found[i];
        const char* tStr = (e.type == 2) ? "VEH" : (e.type == 1 ? "PED" : "OBJ");
        const char* nm = resolveQuickName(e.type, e.mh);
        char line[220]{};
        std::snprintf(line, sizeof(line), "%s name='%s' model=0x%llX dist=%.1fm pos=(%.1f,%.1f,%.1f)",
            tStr, nm, static_cast<unsigned long long>(e.mh), e.dist, e.pos.x, e.pos.y, e.pos.z);
        writeLine(reasonTag, line, false);
    }
}

static void writeBugMark(const ShadesState& s, Ped playerPed, Vehicle veh, bool inVeh,
                         Vec3 pPos, float pHeadDeg, float tickMs) {
    ++g_bugMarkIdx;
    uint64_t pModel = N::ENTITY::GET_ENTITY_MODEL(playerPed);
    int hp = N::ENTITY::GET_ENTITY_HEALTH(playerPed);
    Hash curWep = 0;
    N::WEAPON::GET_CURRENT_PED_WEAPON(playerPed, &curWep);
    int interior = N::INTERIOR::GET_INTERIOR_FROM_ENTITY(playerPed);
    uint64_t vModel = (inVeh && veh.valid()) ? N::ENTITY::GET_ENTITY_MODEL(veh) : 0ULL;

    Vec3 camPos = N::CAMERA::GET_GAMEPLAY_CAM_COORD();
    Vec3 camRot = N::CAMERA::GET_GAMEPLAY_CAM_ROT(2);
    char headBuf[360]{};
    std::snprintf(headBuf, sizeof(headBuf),
        "=== BUG_MARK #%d === pos=(%.1f,%.1f,%.1f) hdg=%.0f cam=(%.1f,%.1f,%.1f) camRot=(%.1f,%.1f,%.1f) pModel=0x%llX hp=%d wep=0x%08X inVeh=%d vModel=0x%llX int=%d tick=%.2fms",
        g_bugMarkIdx, pPos.x, pPos.y, pPos.z, pHeadDeg,
        camPos.x, camPos.y, camPos.z, camRot.x, camRot.y, camRot.z,
        static_cast<unsigned long long>(pModel), hp, (unsigned)curWep,
        inVeh ? 1 : 0, static_cast<unsigned long long>(vModel), interior, tickMs);
    writeLine("BUG_MARK", headBuf, true);

    char togBuf[280]{};
    std::snprintf(togBuf, sizeof(togBuf),
        "toggles: god=%d sRun=%d(%.0f) sJump=%.1f sPunch=%d/%d bowl=%d esp=%d/%d/%d/%d fireRate=%.1f | livePools P:%d V:%d O:%d",
        s.godMode ? 1 : 0, s.superRun ? 1 : 0, s.superRunSpeed, s.superJumpMult,
        s.superPunch ? 1 : 0, s.explosiveMelee ? 1 : 0, s.bowlingBallCrowd ? 1 : 0,
        s.espPeds ? 1 : 0, s.espVehicles ? 1 : 0, s.espItems ? 1 : 0, s.espWildlife ? 1 : 0,
        s.fireRateMult,
        E::pools::getLiveCount(0), E::pools::getLiveCount(1), E::pools::getLiveCount(2));
    writeLine("BUG_MARK_STATE", togBuf, false);

    // Aimed entity if any
    Entity aimed{};
    if (N::PLAYER::GET_ENTITY_PLAYER_IS_FREE_AIMING_AT(0, &aimed) && aimed.valid() && N::ENTITY::DOES_ENTITY_EXIST(aimed)) {
        int aType = N::ENTITY::GET_ENTITY_TYPE(aimed);
        uint64_t am = N::ENTITY::GET_ENTITY_MODEL(aimed);
        Vec3 ap = N::ENTITY::GET_ENTITY_COORDS(aimed, true);
        char aimBuf[200]{};
        std::snprintf(aimBuf, sizeof(aimBuf), "aimed type=%d name='%s' model=0x%llX pos=(%.1f,%.1f,%.1f)",
            aType, resolveQuickName(aType, am), static_cast<unsigned long long>(am), ap.x, ap.y, ap.z);
        writeLine("BUG_MARK_AIM", aimBuf, false);
    }

    // Active GtaThread hashes (log ALL in chunks so nothing is truncated!)
    std::unordered_map<uint32_t, uint8_t> curScripts;
    readActiveScripts(curScripts);
    {
        std::string scLine = "count=" + std::to_string(curScripts.size()) + " hashes:";
        int col = 0;
        for (const auto& kv : curScripts) {
            char hx[20]{};
            std::snprintf(hx, sizeof(hx), " 0x%08X(%u)", kv.first, (unsigned)kv.second);
            scLine += hx;
            if (++col >= 12) {
                writeLine("BUG_MARK_SCR", scLine.c_str(), false);
                scLine = "  cont:";
                col = 0;
            }
        }
        if (col > 0 || curScripts.empty()) writeLine("BUG_MARK_SCR", scLine.c_str(), false);
    }

    // Active 64-bit IMAP hashes (log ALL in chunks — captures hidden arenas for ALL minigames!)
    std::unordered_map<uint64_t, uint8_t> curImaps;
    readActiveImaps(curImaps);
    {
        std::string imLine = "count=" + std::to_string(curImaps.size()) + " imaps:";
        int col = 0;
        for (const auto& kv : curImaps) {
            char hx[28]{};
            std::snprintf(hx, sizeof(hx), " 0x%016llX(s%u)", static_cast<unsigned long long>(kv.first), (unsigned)kv.second);
            imLine += hx;
            if (++col >= 8) {
                writeLine("BUG_MARK_IMAP", imLine.c_str(), false);
                imLine = "  cont:";
                col = 0;
            }
        }
        if (col > 0 || curImaps.empty()) writeLine("BUG_MARK_IMAP", imLine.c_str(), false);
    }

    // Zero-GUID Minigame Asset Scraper (runs ONLY on explicit F10):
    // Scans ALL live CObjects, CPeds, & CVehicles via pure raw pool memory reads (ZERO fwScriptGuid allocations!)
    if (E::pools::isReady()) {
        static E::pools::RawEntityInfo s_rawBuf[2048];

        // 1. ALL CObjects within 95m of player OR camera, grouped by unique model hash!
        int objN = E::pools::scanRawEntitiesNear(2, pPos.x, pPos.y, pPos.z, camPos.x, camPos.y, camPos.z, 95.0f, s_rawBuf, 2048);
        struct ObjAgg { int count = 0; float minD2 = 1e12f; Vec3 nearPos{}; };
        std::unordered_map<uint64_t, ObjAgg> objModels;
        for (int i = 0; i < objN; ++i) {
            const auto& r = s_rawBuf[i];
            auto& agg = objModels[r.modelHash64];
            ++agg.count;
            if (r.dist < agg.minD2) { agg.minD2 = r.dist; agg.nearPos = Vec3{ r.x, r.y, r.z, 0.0f }; }
        }
        struct ObjRow { uint64_t mh; int count; float minD; Vec3 nearPos; };
        std::vector<ObjRow> rows;
        rows.reserve(objModels.size());
        for (const auto& kv : objModels) rows.push_back(ObjRow{ kv.first, kv.second.count, std::sqrt(kv.second.minD2), kv.second.nearPos });
        std::sort(rows.begin(), rows.end(), [](const ObjRow& a, const ObjRow& b) { return a.minD < b.minD; });
        int cap = std::min<int>(static_cast<int>(rows.size()), 48);
        for (int i = 0; i < cap; ++i) {
            char obuf[200]{};
            std::snprintf(obuf, sizeof(obuf), "OBJ model=0x%016llX count=%d dist=%.1fm pos=(%.1f,%.1f,%.1f)",
                static_cast<unsigned long long>(rows[i].mh), rows[i].count, rows[i].minD,
                rows[i].nearPos.x, rows[i].nearPos.y, rows[i].nearPos.z);
            writeLine("BUG_MARK_OBJ", obuf, false);
        }

        // 2. ALL CPeds within 120m of player OR camera (zero GUIDs minted!)
        int pedN = E::pools::scanRawEntitiesNear(0, pPos.x, pPos.y, pPos.z, camPos.x, camPos.y, camPos.z, 120.0f, s_rawBuf, 512);
        std::sort(s_rawBuf, s_rawBuf + pedN, [](const E::pools::RawEntityInfo& a, const E::pools::RawEntityInfo& b) { return a.dist < b.dist; });
        int pOut = 0;
        for (int i = 0; i < pedN && pOut < 28; ++i) {
            const auto& r = s_rawBuf[i];
            if (r.dist < 0.09f && r.modelHash64 == pModel) continue; // skip self
            char pbuf[200]{};
            std::snprintf(pbuf, sizeof(pbuf), "PED name='%s' model=0x%016llX dist=%.1fm pos=(%.1f,%.1f,%.1f)",
                resolveQuickName(1, r.modelHash64), static_cast<unsigned long long>(r.modelHash64),
                std::sqrt(r.dist), r.x, r.y, r.z);
            writeLine("BUG_MARK_PED", pbuf, false);
            ++pOut;
        }

        // 3. ALL CVehicles within 120m of player OR camera (zero GUIDs minted!)
        int vehN = E::pools::scanRawEntitiesNear(1, pPos.x, pPos.y, pPos.z, camPos.x, camPos.y, camPos.z, 120.0f, s_rawBuf, 256);
        std::sort(s_rawBuf, s_rawBuf + vehN, [](const E::pools::RawEntityInfo& a, const E::pools::RawEntityInfo& b) { return a.dist < b.dist; });
        for (int i = 0; i < std::min<int>(vehN, 16); ++i) {
            const auto& r = s_rawBuf[i];
            char vbuf[200]{};
            std::snprintf(vbuf, sizeof(vbuf), "VEH name='%s' model=0x%016llX dist=%.1fm pos=(%.1f,%.1f,%.1f)",
                resolveQuickName(2, r.modelHash64), static_cast<unsigned long long>(r.modelHash64),
                std::sqrt(r.dist), r.x, r.y, r.z);
            writeLine("BUG_MARK_VEH", vbuf, false);
        }
    }

    writeLine("BUG_MARK_END", "=== END BUG_MARK ===", true);

    pushToast("Bug snapshot #" + std::to_string(g_bugMarkIdx) + " saved to ShadesSession.log");
}

static void dumpActiveScriptsNow(Vec3 pPos) {
    std::unordered_map<uint32_t, uint8_t> curScripts;
    readActiveScripts(curScripts);
    char hdr[160]{};
    std::snprintf(hdr, sizeof(hdr), "active=%zu pos=(%.1f,%.1f,%.1f)", curScripts.size(), pPos.x, pPos.y, pPos.z);
    writeLine("SCRIPT_DUMP", hdr, false);
    std::string chunk;
    int col = 0;
    for (const auto& kv : curScripts) {
        char hx[24]{};
        std::snprintf(hx, sizeof(hx), "0x%08X(s%u) ", kv.first, (unsigned)kv.second);
        chunk += hx;
        if (++col >= 8) {
            writeLine("SCRIPT_LIST", chunk.c_str(), false);
            chunk.clear();
            col = 0;
        }
    }
    if (!chunk.empty()) writeLine("SCRIPT_LIST", chunk.c_str(), false);
    writeLine("SCRIPT_DUMP", "--- end dump ---", true);
    pushToast("Dumped " + std::to_string(curScripts.size()) + " active scripts to ShadesSession.log");
}

} // anonymous namespace

void logAction(ActionId act, bool inVeh, Vec3 pPos, Hash curWep) {
    if (!g_enabledCache || act == ActionId::None) return;
    char buf[180]{};
    std::snprintf(buf, sizeof(buf), "actionId=%d inVeh=%d pos=(%.1f,%.1f,%.1f) wep=0x%08X",
        static_cast<int>(act), inVeh ? 1 : 0, pPos.x, pPos.y, pPos.z, (unsigned)curWep);
    writeLine("ACTION", buf, false);
}

void logToast(const std::string& msg) {
    if (!g_enabledCache || msg.empty()) return;
    writeLine("TOAST", msg.c_str(), false);
}

void tick(const ShadesState& s, Ped playerPed, Vehicle veh, bool inVeh,
          Vec3 pPos, float pHeadDeg, float tickMs) {
    g_enabledCache = s.sessionTelemetryLog;
    if (!s.sessionTelemetryLog || !playerPed.valid()) return;

    // 1. Edge-triggered F10 Bug-Mark hotkey (skipped if user bound Extra Toggle Key to F10)
    if (s.extraToggleKeyIdx != 6) {
        bool f10 = (GetAsyncKeyState(VK_F10) & 0x8000) != 0;
        if (f10 && !g_prevF10) {
            writeBugMark(s, playerPed, veh, inVeh, pPos, pHeadDeg, tickMs);
        }
        g_prevF10 = f10;
    }

    // 2. Pure-arithmetic performance tracker (0 native calls!)
    g_tickSumMs += static_cast<double>(tickMs);
    if (tickMs > g_tickPeakMs) g_tickPeakMs = tickMs;
    ++g_tickSamples;

    uint64_t nowMs = GetTickCount64();
    if (tickMs > 12.0f && (nowMs - g_lastSpikeLogMs) >= 5000ULL) {
        g_lastSpikeLogMs = nowMs;
        char spBuf[160]{};
        std::snprintf(spBuf, sizeof(spBuf), "tickMs=%.2f god=%d esp=%d ptfx=%d/%d/%d",
            tickMs, s.godMode ? 1 : 0, (s.espPeds || s.espVehicles || s.espItems || s.espWildlife) ? 1 : 0,
            s.ptfxBodyAura ? 1 : 0, s.ptfxWheelTrails ? 1 : 0, s.ptfxGhostRider ? 1 : 0);
        writeLine("PERF_SPIKE", spBuf, false);
    }
    if ((nowMs - g_lastPerfSummaryMs) >= 60000ULL && g_tickSamples > 0) {
        g_lastPerfSummaryMs = nowMs;
        char psBuf[128]{};
        std::snprintf(psBuf, sizeof(psBuf), "avgTick=%.3fms peakTick=%.2fms samples=%d",
            g_tickSumMs / static_cast<double>(g_tickSamples), g_tickPeakMs, g_tickSamples);
        writeLine("PERF_SUMMARY", psBuf, false);
        g_tickSumMs = 0.0;
        g_tickPeakMs = 0.0f;
        g_tickSamples = 0;
    }

    // 3. Strictly throttled 0.33 Hz Mission Script & World Trigger watcher (runs once per 180 ticks / ~3s!)
    if (++g_pollTick < 180) return;
    g_pollTick = 0;

    // 3a. Active GtaThread script diffing (reuses static map -> zero heap churn!)
    static std::unordered_map<uint32_t, uint8_t> s_curScripts;
    readActiveScripts(s_curScripts);
    if (!s_curScripts.empty()) {
        if (!g_scriptsPrimed) {
            g_scriptsPrimed = true;
            g_activeScripts = s_curScripts;
            char initBuf[128]{};
            std::snprintf(initBuf, sizeof(initBuf), "baseline activeScripts=%zu pos=(%.1f,%.1f,%.1f)",
                g_activeScripts.size(), pPos.x, pPos.y, pPos.z);
            writeLine("SCRIPT_BASE", initBuf, false);
        } else {
            for (const auto& kv : s_curScripts) {
                if (g_activeScripts.find(kv.first) == g_activeScripts.end()) {
                    char buf[160]{};
                    std::snprintf(buf, sizeof(buf), "hash=0x%08X state=%u pos=(%.1f,%.1f,%.1f) hdg=%.0f",
                        kv.first, (unsigned)kv.second, pPos.x, pPos.y, pPos.z, pHeadDeg);
                    writeLine("SCRIPT_START", buf, false);
                }
            }
            for (const auto& kv : g_activeScripts) {
                if (s_curScripts.find(kv.first) == s_curScripts.end()) {
                    char buf[128]{};
                    std::snprintf(buf, sizeof(buf), "hash=0x%08X pos=(%.1f,%.1f,%.1f)",
                        kv.first, pPos.x, pPos.y, pPos.z);
                    writeLine("SCRIPT_STOP", buf, false);
                }
            }
            g_activeScripts.swap(s_curScripts);
        }
    }

    // 3a-2. Active 64-bit IMAP diffing (reuses static map + batched 0x210-byte group reads!)
    {
        static std::unordered_map<uint64_t, uint8_t> s_curImaps;
        readActiveImaps(s_curImaps);
        if (!s_curImaps.empty()) {
            if (!g_imapsPrimed) {
                g_imapsPrimed = true;
                g_activeImaps = s_curImaps;
                char initBuf[128]{};
                std::snprintf(initBuf, sizeof(initBuf), "baseline activeImaps=%zu pos=(%.1f,%.1f,%.1f)",
                    g_activeImaps.size(), pPos.x, pPos.y, pPos.z);
                writeLine("IMAP_BASE", initBuf, false);
            } else {
                for (const auto& kv : s_curImaps) {
                    auto it = g_activeImaps.find(kv.first);
                    if (it == g_activeImaps.end() || it->second != kv.second) {
                        char buf[160]{};
                        std::snprintf(buf, sizeof(buf), "hash=0x%016llX state=%u pos=(%.1f,%.1f,%.1f)",
                            static_cast<unsigned long long>(kv.first), (unsigned)kv.second, pPos.x, pPos.y, pPos.z);
                        writeLine("IMAP_START", buf, false);
                    }
                }
                for (const auto& kv : g_activeImaps) {
                    if (s_curImaps.find(kv.first) == s_curImaps.end()) {
                        char buf[140]{};
                        std::snprintf(buf, sizeof(buf), "hash=0x%016llX pos=(%.1f,%.1f,%.1f)",
                            static_cast<unsigned long long>(kv.first), pPos.x, pPos.y, pPos.z);
                        writeLine("IMAP_STOP", buf, false);
                    }
                }
                g_activeImaps.swap(s_curImaps);
            }
        }
    }

    // 3b. World / Mission trigger state transitions
    int interior = N::INTERIOR::GET_INTERIOR_FROM_ENTITY(playerPed);
    if (g_prevInterior == -999999) {
        g_prevInterior = interior;
    } else if (interior != g_prevInterior) {
        char buf[128]{};
        std::snprintf(buf, sizeof(buf), "old=%d new=%d pos=(%.1f,%.1f,%.1f)", g_prevInterior, interior, pPos.x, pPos.y, pPos.z);
        writeLine("INTERIOR_CHG", buf, false);
        g_prevInterior = interior;
    }

    uint64_t vModel = (inVeh && veh.valid()) ? N::ENTITY::GET_ENTITY_MODEL(veh) : 0ULL;
    if (inVeh != g_prevInVeh || (inVeh && vModel != g_prevVehModel)) {
        char buf[160]{};
        if (inVeh) {
            std::snprintf(buf, sizeof(buf), "ENTER name='%s' model=0x%llX pos=(%.1f,%.1f,%.1f)",
                resolveQuickName(2, vModel), static_cast<unsigned long long>(vModel), pPos.x, pPos.y, pPos.z);
        } else {
            std::snprintf(buf, sizeof(buf), "EXIT prevModel=0x%llX pos=(%.1f,%.1f,%.1f)",
                static_cast<unsigned long long>(g_prevVehModel), pPos.x, pPos.y, pPos.z);
        }
        writeLine("VEHICLE_CHG", buf, false);
        g_prevInVeh = inVeh;
        g_prevVehModel = vModel;
    }

    Hash wep = 0;
    N::WEAPON::GET_CURRENT_PED_WEAPON(playerPed, &wep);
    if (wep != g_prevWep) {
        char buf[96]{};
        std::snprintf(buf, sizeof(buf), "old=0x%08X new=0x%08X", (unsigned)g_prevWep, (unsigned)wep);
        writeLine("WEAPON_CHG", buf, false);
        g_prevWep = wep;
    }

    bool music = N::AUDIO::AUDIO_IS_MUSIC_PLAYING();
    if (music != g_prevMusic) {
        char buf[96]{};
        std::snprintf(buf, sizeof(buf), "musicPlaying=%d pos=(%.1f,%.1f,%.1f)", music ? 1 : 0, pPos.x, pPos.y, pPos.z);
        writeLine("MUSIC_CHG", buf, false);
        g_prevMusic = music;
    }

    int wanted = N::PLAYER::GET_WANTED_SCORE(playerPed);
    if (g_prevWanted < 0) {
        g_prevWanted = wanted;
    } else if (wanted != g_prevWanted) {
        char buf[96]{};
        std::snprintf(buf, sizeof(buf), "old=%d new=%d pos=(%.1f,%.1f,%.1f)", g_prevWanted, wanted, pPos.x, pPos.y, pPos.z);
        writeLine("WANTED_CHG", buf, false);
        g_prevWanted = wanted;
    }
}

bool handleAction(ActionId act, const ShadesState& s, Ped playerPed,
                  Vehicle veh, bool inVeh, Vec3 pPos, float pHeadDeg, float tickMs) {
    switch (act) {
        case ActionId::MarkBugSnapshot:
            g_enabledCache = true;
            writeBugMark(s, playerPed, veh, inVeh, pPos, pHeadDeg, tickMs);
            return true;
        case ActionId::DumpActiveScripts:
            g_enabledCache = true;
            dumpActiveScriptsNow(pPos);
            return true;
        default:
            return false;
    }
}

void shutdown() {
    std::lock_guard<std::mutex> lk(g_logMtx);
    if (g_fp) {
        char ts[24]{};
        getTimestamp(ts);
        std::fprintf(g_fp, "=== SHADES SESSION END [%s] ===\n", ts);
        std::fflush(g_fp);
        std::fclose(g_fp);
        g_fp = nullptr;
    }
    g_opened = false;
    g_scriptsPrimed = false;
    g_activeScripts.clear();
}

} // namespace shades::features::telemetry
