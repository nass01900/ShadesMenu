#include "engine/crash_shield.h"
#include "engine/feature_guard.h"
#include "engine/sig_scan.h"
#include "engine/scene_log.h"
#include "scripthook_vi.h"
#include "state.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>

namespace shades::engine::crash_shield {

namespace {

static const char* kSlotNames[(int)Slot::Count] = {
    "CoreTick",
    "Actions",
    "PtfxSpooner",
    "Spawner",
    "CharSwap",
    "CombatVeh",
    "SceneCreator",
    "Telemetry",
    "InventoryArmory",
    "WardrobeMorphs",
    "WorldMissions",
    "MetaTuning",
    "VehCustomsV2",
    "UiRender",
    "Sequencer"
};

// ============================================================================
// Layer 2: Surgical Pattern-Verified Engine VEH Guards
// ============================================================================
struct VehGuardSite {
    const char* name;
    uintptr_t   faultAddr;
    uintptr_t   resumeAddr;
    bool        active;
};

static constexpr int kGuardAnimalPlayer = 0; // +0x2FF645A (RAX==0) -> +0x2FF6494 (native epilogue)
static constexpr int kGuardFloatRead    = 1; // +0x4DDFDC9 (bad RDX) -> +0x4DDFDD8 (vxorps xmm0; ret)
static constexpr int kGuardNullVtbl8    = 2; // +0x0C473E5 (RCX==0) -> +0x0C473EE (RAX=-1 native bailout)
static constexpr int kNumVehGuards      = 3;

static VehGuardSite          g_guards[kNumVehGuards]{};
static PVOID                 g_vehHandle = nullptr;
static std::mutex            g_vehMtx;
static std::atomic<bool>     g_vehInstalled{ false };
static std::atomic<uint32_t> g_vehTotalSaved{ 0 };
static std::atomic<uint32_t> g_vehGuardHits[kNumVehGuards]{};
static uint32_t              g_vehLoggedHits[kNumVehGuards]{};

// ============================================================================
// Layer 1: Per-Slot SEH Isolation & Auto-Quarantine Circuit Breaker
// ============================================================================
static constexpr int kMaxConsecutiveFaults = 3;
static std::atomic<uint32_t> g_sehTotalSaved{ 0 };
static std::atomic<uint32_t> g_slotConsecFaults[(int)Slot::Count]{};
static std::atomic<uint32_t> g_slotCleanTicks[(int)Slot::Count]{};
static std::atomic<bool>     g_slotQuarantined[(int)Slot::Count]{};
static std::mutex            g_summaryMtx;
static char                  g_lastSummary[96] = "Active (0 faults blocked)";

static bool verifyBytesAt(uintptr_t addr, const uint8_t* expected, size_t len) {
    if (addr < 0x10000ULL) return false;
    __try {
        const uint8_t* p = reinterpret_cast<const uint8_t*>(addr);
        for (size_t i = 0; i < len; ++i) {
            if (p[i] != expected[i]) return false;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static LONG CALLBACK surgicalVehHandler(PEXCEPTION_POINTERS ep) {
    if (!ep || !ep->ExceptionRecord || !ep->ContextRecord) return EXCEPTION_CONTINUE_SEARCH;
    const DWORD code = ep->ExceptionRecord->ExceptionCode;
    // Never touch C++ exceptions, debuggers, thread-naming, or non-AV faults
    if (code != EXCEPTION_ACCESS_VIOLATION) return EXCEPTION_CONTINUE_SEARCH;

    CONTEXT* ctx = ep->ContextRecord;
    const uintptr_t rip = static_cast<uintptr_t>(ctx->Rip);

    // Guard 0: GTA VI worker-thread NULL-deref at +0x2FF645A when PLAYER_PED_ID() is a Horse/Animal
    if (g_guards[kGuardAnimalPlayer].active &&
        rip == g_guards[kGuardAnimalPlayer].faultAddr &&
        ctx->Rax < 0x10000ULL)
    {
        ctx->Rip = g_guards[kGuardAnimalPlayer].resumeAddr;
        g_vehGuardHits[kGuardAnimalPlayer].fetch_add(1u, std::memory_order_relaxed);
        g_vehTotalSaved.fetch_add(1u, std::memory_order_relaxed);
        return EXCEPTION_CONTINUE_EXECUTION;
    }

    // Guard 1: GTA VI leaf float-read at +0x4DDFDC9 with invalid upper-half pointer in RDX
    if (g_guards[kGuardFloatRead].active &&
        rip == g_guards[kGuardFloatRead].faultAddr)
    {
        ctx->Rip = g_guards[kGuardFloatRead].resumeAddr;
        g_vehGuardHits[kGuardFloatRead].fetch_add(1u, std::memory_order_relaxed);
        g_vehTotalSaved.fetch_add(1u, std::memory_order_relaxed);
        return EXCEPTION_CONTINUE_EXECUTION;
    }

    // Guard 2: GTA VI NULL vtable call at +0x0C473E5 (native -1 bailout at +0x0C473EE)
    if (g_guards[kGuardNullVtbl8].active &&
        rip == g_guards[kGuardNullVtbl8].faultAddr &&
        ctx->Rcx < 0x10000ULL)
    {
        ctx->Rax = 0xFFFFFFFFULL;
        ctx->Rip = g_guards[kGuardNullVtbl8].resumeAddr;
        g_vehGuardHits[kGuardNullVtbl8].fetch_add(1u, std::memory_order_relaxed);
        g_vehTotalSaved.fetch_add(1u, std::memory_order_relaxed);
        return EXCEPTION_CONTINUE_EXECUTION;
    }

    // Let all other faults propagate normally to our SEH frames or OS
    return EXCEPTION_CONTINUE_SEARCH;
}

// Pure C-ABI SEH helper (no C++ destructors inside!)
static bool callWithSeh(RawVoidFn fn, void* ctx, DWORD* outCode, uintptr_t* outAddr) {
    *outCode = 0;
    *outAddr = 0;
    __try {
        fn(ctx);
        return true;
    } __except (
        (feature_guard::noteFaultCrumb(),
         *outCode = GetExceptionCode(),
         *outAddr = reinterpret_cast<uintptr_t>(GetExceptionInformation()->ExceptionRecord->ExceptionAddress),
         (*outCode == EXCEPTION_ACCESS_VIOLATION ||
          *outCode == EXCEPTION_ILLEGAL_INSTRUCTION ||
          *outCode == EXCEPTION_INT_DIVIDE_BY_ZERO ||
          *outCode == EXCEPTION_FLT_DIVIDE_BY_ZERO ||
          *outCode == EXCEPTION_ARRAY_BOUNDS_EXCEEDED ||
          *outCode == EXCEPTION_PRIV_INSTRUCTION ||
          *outCode == EXCEPTION_IN_PAGE_ERROR)
             ? EXCEPTION_EXECUTE_HANDLER
             : EXCEPTION_CONTINUE_SEARCH))
    {
        return false;
    }
}

// Pure C-ABI SEH locked critical section helper (ALWAYS unlocks even on fault!)
static bool callLockedSeh(uintptr_t lockObj, uintptr_t lockFn, uintptr_t unlockFn,
                          RawVoidFn fn, void* ctx, DWORD* outCode, uintptr_t* outAddr) {
    *outCode = 0;
    *outAddr = 0;
    volatile bool locked = false;
    __try {
        if (lockFn && lockObj) {
            reinterpret_cast<LockFn>(lockFn)(reinterpret_cast<void*>(lockObj));
            locked = true;
        }
        fn(ctx);
        if (locked && unlockFn && lockObj) {
            reinterpret_cast<LockFn>(unlockFn)(reinterpret_cast<void*>(lockObj));
            locked = false;
        }
        return true;
    } __except (
        (feature_guard::noteFaultCrumb(),
         *outCode = GetExceptionCode(),
         *outAddr = reinterpret_cast<uintptr_t>(GetExceptionInformation()->ExceptionRecord->ExceptionAddress),
         (*outCode == EXCEPTION_ACCESS_VIOLATION ||
          *outCode == EXCEPTION_ILLEGAL_INSTRUCTION ||
          *outCode == EXCEPTION_INT_DIVIDE_BY_ZERO ||
          *outCode == EXCEPTION_FLT_DIVIDE_BY_ZERO ||
          *outCode == EXCEPTION_ARRAY_BOUNDS_EXCEEDED ||
          *outCode == EXCEPTION_PRIV_INSTRUCTION ||
          *outCode == EXCEPTION_IN_PAGE_ERROR)
             ? EXCEPTION_EXECUTE_HANDLER
             : EXCEPTION_CONTINUE_SEARCH))
    {
        if (locked && unlockFn && lockObj) {
            __try {
                reinterpret_cast<LockFn>(unlockFn)(reinterpret_cast<void*>(lockObj));
            } __except (EXCEPTION_EXECUTE_HANDLER) {}
        }
        return false;
    }
}

static void formatFaultLocation(uintptr_t addr, char* out, size_t cap) {
    const auto& gm = mainModule();
    if (gm.base && addr >= gm.base && addr < gm.base + gm.size) {
        std::snprintf(out, cap, "game+0x%llX", static_cast<unsigned long long>(addr - gm.base));
        return;
    }
    HMODULE hm = nullptr;
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCSTR>(addr), &hm) && hm)
    {
        char path[MAX_PATH]{};
        if (GetModuleFileNameA(hm, path, MAX_PATH) > 0) {
            const char* baseName = std::strrchr(path, '\\');
            baseName = baseName ? (baseName + 1) : path;
            uintptr_t rva = addr - reinterpret_cast<uintptr_t>(hm);
            std::snprintf(out, cap, "%s+0x%llX", baseName, static_cast<unsigned long long>(rva));
            return;
        }
    }
    std::snprintf(out, cap, "0x%llX", static_cast<unsigned long long>(addr));
}

} // anonymous namespace

void install() {
    std::lock_guard<std::mutex> lk(g_vehMtx);
    if (g_vehInstalled.load(std::memory_order_acquire)) return;

    const auto& gm = mainModule();
    int activeGuards = 0;

    if (gm.base && gm.size > 0x5500000ULL) {
        // Guard 0: 0x2FF645A -> 0x2FF6494 (Horse/Animal player ped worker NULL-deref)
        static const uint8_t kF0[] = { 0x48, 0x8B, 0x10, 0x48, 0x89, 0xC1, 0xFF, 0x52, 0x08 };
        static const uint8_t kR0[] = { 0x8B, 0x44, 0x24, 0x2C, 0xC5, 0xF8, 0x28, 0xB4, 0x24 };
        g_guards[kGuardAnimalPlayer] = { "AnimalPlayerNull(0x2FF645A)", gm.base + 0x2FF645AULL, gm.base + 0x2FF6494ULL, false };
        if (verifyBytesAt(g_guards[kGuardAnimalPlayer].faultAddr, kF0, sizeof(kF0)) &&
            verifyBytesAt(g_guards[kGuardAnimalPlayer].resumeAddr, kR0, sizeof(kR0)))
        {
            g_guards[kGuardAnimalPlayer].active = true;
            ++activeGuards;
        }

        // Guard 1: 0x4DDFDC9 -> 0x4DDFDD8 (Invalid high-pointer float-read leaf)
        static const uint8_t kF1[] = { 0xC5, 0xFA, 0x10, 0x02, 0xC3 };
        static const uint8_t kR1[] = { 0xC5, 0xF8, 0x57, 0xC0, 0xC3 };
        g_guards[kGuardFloatRead] = { "FloatReadLeaf(0x4DDFDC9)", gm.base + 0x4DDFDC9ULL, gm.base + 0x4DDFDD8ULL, false };
        if (verifyBytesAt(g_guards[kGuardFloatRead].faultAddr, kF1, sizeof(kF1)) &&
            verifyBytesAt(g_guards[kGuardFloatRead].resumeAddr, kR1, sizeof(kR1)))
        {
            g_guards[kGuardFloatRead].active = true;
            ++activeGuards;
        }

        // Guard 2: 0x0C473E5 -> 0x0C473EE (NULL vtable slot+8 -> native -1 bailout)
        static const uint8_t kF2[] = { 0x48, 0x8B, 0x01, 0xC5, 0xF8, 0x77, 0xFF, 0x50, 0x08 };
        static const uint8_t kR2[] = { 0x48, 0x8B, 0xBE, 0x50, 0x73, 0x00, 0x00 };
        g_guards[kGuardNullVtbl8] = { "NullVtbl8(0xC473E5)", gm.base + 0x0C473E5ULL, gm.base + 0x0C473EEULL, false };
        if (verifyBytesAt(g_guards[kGuardNullVtbl8].faultAddr, kF2, sizeof(kF2)) &&
            verifyBytesAt(g_guards[kGuardNullVtbl8].resumeAddr, kR2, sizeof(kR2)))
        {
            g_guards[kGuardNullVtbl8].active = true;
            ++activeGuards;
        }
    }

    if (activeGuards > 0) {
        g_vehHandle = AddVectoredExceptionHandler(1u, &surgicalVehHandler);
    }
    g_vehInstalled.store(true, std::memory_order_release);

    char buf[192]{};
    std::snprintf(buf, sizeof(buf),
        "[ShadesMenu] CrashShield armed: SEH isolation ON | VEH guards=%d/%d (AnimalNull=%d FloatRead=%d NullVtbl=%d)",
        activeGuards, kNumVehGuards,
        g_guards[0].active ? 1 : 0, g_guards[1].active ? 1 : 0, g_guards[2].active ? 1 : 0);
    shviLog(buf);
}

void uninstall() {
    std::lock_guard<std::mutex> lk(g_vehMtx);
    if (!g_vehInstalled.exchange(false, std::memory_order_acq_rel)) return;
    for (int i = 0; i < kNumVehGuards; ++i) g_guards[i].active = false;
    if (g_vehHandle) {
        RemoveVectoredExceptionHandler(g_vehHandle);
        g_vehHandle = nullptr;
    }
}

void resetQuarantine() {
    for (int i = 0; i < (int)Slot::Count; ++i) {
        g_slotQuarantined[i].store(false, std::memory_order_relaxed);
        g_slotConsecFaults[i].store(0u, std::memory_order_relaxed);
        g_slotCleanTicks[i].store(0u, std::memory_order_relaxed);
    }
    shviLog("[ShadesMenu] CrashShield: reset all quarantined slots");
    shades::pushToast("Crash Shield: re-enabled all modules");
}

bool isQuarantined(Slot slot) {
    int idx = static_cast<int>(slot);
    if (idx < 0 || idx >= (int)Slot::Count) return false;
    return g_slotQuarantined[idx].load(std::memory_order_relaxed);
}

void forgiveSlot(Slot slot) {
    const int idx = static_cast<int>(slot);
    if (idx < 0 || idx >= (int)Slot::Count) return;
    g_slotConsecFaults[idx].store(0u, std::memory_order_relaxed);
    g_slotCleanTicks[idx].store(0u, std::memory_order_relaxed);
    g_slotQuarantined[idx].store(false, std::memory_order_relaxed);
}

const char* slotName(int idx) {
    return (idx >= 0 && idx < (int)Slot::Count) ? kSlotNames[idx] : "?";
}

bool runSlotRaw(Slot slot, RawVoidFn fn, void* ctx) {
    int idx = static_cast<int>(slot);
    if (idx < 0 || idx >= (int)Slot::Count || !fn) return false;
    if (g_slotQuarantined[idx].load(std::memory_order_relaxed)) return false;

    DWORD code = 0;
    uintptr_t addr = 0;
    // Feature Guard breadcrumb: each slot starts clean; the outer slot's crumb comes back afterwards.
    const bool* outerCrumb = feature_guard::saveCrumb();
    feature_guard::clearCrumb();
    if (callWithSeh(fn, ctx, &code, &addr)) {
        feature_guard::restoreCrumb(outerCrumb);
        if (g_slotConsecFaults[idx].load(std::memory_order_relaxed) > 0) {
            uint32_t clean = g_slotCleanTicks[idx].fetch_add(1u, std::memory_order_relaxed) + 1u;
            if (clean >= 120u) {
                g_slotConsecFaults[idx].store(0u, std::memory_order_relaxed);
                g_slotCleanTicks[idx].store(0u, std::memory_order_relaxed);
            }
        }
        return true;
    }

    // Hardware fault safely caught!
    // Name the option that was running (it gets switched off next tick instead of pausing the module).
    const bool blamed = feature_guard::onSlotFault(idx);
    feature_guard::restoreCrumb(outerCrumb);
    g_sehTotalSaved.fetch_add(1u, std::memory_order_relaxed);
    g_slotCleanTicks[idx].store(0u, std::memory_order_relaxed);
    uint32_t consec = g_slotConsecFaults[idx].fetch_add(1u, std::memory_order_relaxed) + 1u;

    char loc[64]{};
    formatFaultLocation(addr, loc, sizeof(loc));

    char logBuf[220]{};
    std::snprintf(logBuf, sizeof(logBuf),
        "[ShadesMenu] CrashShield SEH caught 0x%08X in %s @ %s (consec=%u)",
        static_cast<unsigned>(code), kSlotNames[idx], loc, consec);
    shviLog(logBuf);
    scene_log::reportCaughtFault(kSlotNames[idx], static_cast<unsigned long>(code), addr);

    {
        std::lock_guard<std::mutex> lk(g_summaryMtx);
        std::snprintf(g_lastSummary, sizeof(g_lastSummary), "SEH %s (0x%08X @ %s)",
            kSlotNames[idx], static_cast<unsigned>(code), loc);
    }

    // Auto-quarantine recurring tick faults (never permanently quarantine Actions or UiRender unless 8x)
    uint32_t limit = (slot == Slot::Actions) ? 999u : ((slot == Slot::UiRender) ? 8u : (uint32_t)kMaxConsecutiveFaults);
    if (blamed) {
        // Feature Guard owns this one: no module pause, no generic toast.
    } else if (consec >= limit) {
        g_slotQuarantined[idx].store(true, std::memory_order_relaxed);
        char tb[160]{};
        std::snprintf(tb, sizeof(tb), "Crash Shield paused %s after fault — game kept running!", kSlotNames[idx]);
        shades::pushToast(tb);
    } else if (consec == 1u) {
        char tb[160]{};
        std::snprintf(tb, sizeof(tb), "Crash Shield blocked fault in %s (%s)", kSlotNames[idx], loc);
        shades::pushToast(tb);
    }
    return false;
}

bool runLockedRaw(uintptr_t lockObj, uintptr_t lockFn, uintptr_t unlockFn, RawVoidFn fn, void* ctx) {
    if (!fn) return false;
    DWORD code = 0;
    uintptr_t addr = 0;
    if (callLockedSeh(lockObj, lockFn, unlockFn, fn, ctx, &code, &addr)) {
        return true;
    }
    g_sehTotalSaved.fetch_add(1u, std::memory_order_relaxed);
    char loc[64]{};
    formatFaultLocation(addr, loc, sizeof(loc));
    char logBuf[200]{};
    std::snprintf(logBuf, sizeof(logBuf),
        "[ShadesMenu] CrashShield SEH caught locked fault 0x%08X @ %s (game lock safely released!)",
        static_cast<unsigned>(code), loc);
    shviLog(logBuf);
    {
        std::lock_guard<std::mutex> lk(g_summaryMtx);
        std::snprintf(g_lastSummary, sizeof(g_lastSummary), "LockedSEH 0x%08X @ %s",
            static_cast<unsigned>(code), loc);
    }
    return false;
}

void pumpLogsAndHud(HudSnapshot& snap) {
    // Flush lock-free VEH counters safely on script thread
    for (int i = 0; i < kNumVehGuards; ++i) {
        uint32_t hits = g_vehGuardHits[i].load(std::memory_order_relaxed);
        uint32_t prev = g_vehLoggedHits[i];
        if (hits > prev) {
            bool shouldLog = (prev == 0u) || ((hits - prev) >= 100u);
            if (shouldLog) {
                g_vehLoggedHits[i] = hits;
                char logBuf[180]{};
                std::snprintf(logBuf, sizeof(logBuf),
                    "[ShadesMenu] CrashShield VEH prevented crash #%u at %s — kept running!",
                    hits, g_guards[i].name);
                shviLog(logBuf);
                {
                    std::lock_guard<std::mutex> lk(g_summaryMtx);
                    std::snprintf(g_lastSummary, sizeof(g_lastSummary), "VEH %s (%ux)", g_guards[i].name, hits);
                }
                if (prev == 0u) {
                    shades::pushToast(std::string("Crash Shield prevented engine crash (") + g_guards[i].name + ")!");
                }
            }
        }
    }

    uint32_t total = g_vehTotalSaved.load(std::memory_order_relaxed) +
                     g_sehTotalSaved.load(std::memory_order_relaxed);
    snap.crashShieldSaved = static_cast<int>(total);
    {
        std::lock_guard<std::mutex> lk(g_summaryMtx);
        std::snprintf(snap.crashShieldLast, sizeof(snap.crashShieldLast), "%s", g_lastSummary);
    }
}

} // namespace shades::engine::crash_shield
