#include "engine/scene_log.h"
#include "engine/sig_scan.h"
#include "scripthook_vi.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace shades::engine::scene_log {

thread_local int t_probeDepth = 0;

namespace {

// ---------------------------------------------------------------------------
// File output (unbuffered WriteFile so lines survive a hard crash)
// ---------------------------------------------------------------------------
HANDLE  g_file = INVALID_HANDLE_VALUE;
SRWLOCK g_fileLock = SRWLOCK_INIT;
char    g_path[MAX_PATH] = "";

void writeRaw(const char* s, size_t n) {
    if (g_file == INVALID_HANDLE_VALUE || !s || n == 0) return;
    DWORD wr = 0;
    WriteFile(g_file, s, static_cast<DWORD>(n), &wr, nullptr);
}

int stamp(char* out, size_t cap) {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    return std::snprintf(out, cap, "[%02u:%02u:%02u.%03u] ",
        st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
}

// ---------------------------------------------------------------------------
// Breadcrumb ring (lock-free; entries may tear under contention, which is acceptable for diagnostics)
// ---------------------------------------------------------------------------
constexpr uint32_t kRingSize = 128;   // power of two
struct Crumb {
    uint32_t    seq;
    uint32_t    tick;
    uint32_t    tid;
    const char* tag;
    int         a;
    int         b;
    char        msg[96];
};
Crumb                 g_ring[kRingSize]{};
std::atomic<uint32_t> g_ringSeq{ 0 };

Crumb& nextCrumb() {
    uint32_t seq = g_ringSeq.fetch_add(1, std::memory_order_relaxed) + 1u;
    Crumb& c = g_ring[seq & (kRingSize - 1)];
    c.seq  = seq;
    c.tick = GetTickCount();
    c.tid  = GetCurrentThreadId();
    return c;
}

// ---------------------------------------------------------------------------
// Thread roles & phases
// ---------------------------------------------------------------------------
std::atomic<DWORD>       g_roleTid[3]{};
std::atomic<const char*> g_phase[3]{};
std::atomic<ULONGLONG>   g_beat[3]{};     // GetTickCount64 of the last tick/frame start per role

// ---------------------------------------------------------------------------
// Risk note + freeze blacklist.
// Right before a game call known to sometimes freeze/crash (e.g. TASK_START_SCENARIO_IN_PLACE), the caller
// sets a note "kind id label". If the game freezes or dies while the note is set, the note goes into the
// report AND into ShadesFreezeBlacklist.txt, so the feature can skip that item in every later session.
// ---------------------------------------------------------------------------
struct RiskNote { char kind[24]; uint32_t id; char label[96]; };
RiskNote              g_note{};
std::atomic<bool>     g_noteSet{ false };
// The note that was cleared last + when: game worker threads can crash a moment AFTER our call returned
// (async task teardown), so a crash within kRecentNoteMs still blames it.
RiskNote               g_recentNote{};
std::atomic<ULONGLONG> g_recentNoteAt{ 0 };
constexpr ULONGLONG    kRecentNoteMs = 2000;
constexpr int         kMaxBlack = 512;
char                  g_blackKind[kMaxBlack][24]{};
uint32_t              g_blackId[kMaxBlack]{};
std::atomic<int>      g_blackN{ 0 };
SRWLOCK               g_blackLock = SRWLOCK_INIT;
char                  g_blackPath[MAX_PATH] = "";

bool blackContains(const char* kind, uint32_t id) {
    const int n = g_blackN.load();
    for (int i = 0; i < n; ++i)
        if (g_blackId[i] == id && std::strcmp(g_blackKind[i], kind) == 0) return true;
    return false;
}

void blackAddMem(const char* kind, uint32_t id) {
    int n = g_blackN.load();
    if (n >= kMaxBlack || blackContains(kind, id)) return;
    std::snprintf(g_blackKind[n], sizeof(g_blackKind[n]), "%s", kind);
    g_blackId[n] = id;
    g_blackN.store(n + 1);
}

void loadBlacklist() {
    HANDLE f = CreateFileA(g_blackPath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    static char buf[64 * 1024];
    DWORD rd = 0;
    ReadFile(f, buf, sizeof(buf) - 1, &rd, nullptr);
    CloseHandle(f);
    buf[rd] = '\0';
    // Lines: "<kind> 0x<HEX> <label...>" ; '#' = comment
    char* line = buf;
    while (line && *line) {
        char* next = std::strchr(line, '\n');
        if (next) *next++ = '\0';
        char kind[24]{};
        unsigned int id = 0;
        if (line[0] != '#' && std::sscanf(line, "%23s %x", kind, &id) == 2) blackAddMem(kind, id);
        line = next;
    }
}

// Called from the watchdog / crash filter: no heap, no locks the stuck thread may hold.
// The note to blame right now: the active one, else the one cleared less than kRecentNoteMs ago.
const RiskNote* blameNote() {
    if (g_noteSet.load()) return &g_note;
    const ULONGLONG at = g_recentNoteAt.load();
    if (at && GetTickCount64() - at < kRecentNoteMs) return &g_recentNote;
    return nullptr;
}

void blacklistCurrentNote(const char* why) {
    const RiskNote* bn = blameNote();
    if (!bn) return;
    const RiskNote note = *bn;
    if (!TryAcquireSRWLockExclusive(&g_blackLock)) return;
    if (!blackContains(note.kind, note.id)) {
        blackAddMem(note.kind, note.id);
        HANDLE f = CreateFileA(g_blackPath, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, 0, nullptr);
        if (f != INVALID_HANDLE_VALUE) {
            char line[200];
            int n = std::snprintf(line, sizeof(line), "%s 0x%08X %s   # %s\r\n", note.kind, note.id, note.label, why);
            DWORD wr = 0;
            if (n > 0) WriteFile(f, line, static_cast<DWORD>(std::min<int>(n, sizeof(line) - 1)), &wr, nullptr);
            CloseHandle(f);
        }
    }
    ReleaseSRWLockExclusive(&g_blackLock);
}

const char* roleNameForTid(DWORD tid) {
    if (tid && tid == g_roleTid[(int)Role::Script].load()) return "SCRIPT thread (ShadesMenu tick)";
    if (tid && tid == g_roleTid[(int)Role::Render].load()) return "RENDER thread (DX12 overlay)";
    return "game/other thread";
}

// ---------------------------------------------------------------------------
// Module ranges for address formatting
// ---------------------------------------------------------------------------
uintptr_t g_selfBase = 0;
size_t    g_selfSize = 0;

size_t peImageSize(uintptr_t base) {
    if (!base) return 0;
    IMAGE_DOS_HEADER dos{};
    if (!safeReadBytes(base, &dos, sizeof(dos)) || dos.e_magic != IMAGE_DOS_SIGNATURE) return 0;
    IMAGE_NT_HEADERS64 nt{};
    if (!safeReadBytes(base + static_cast<uintptr_t>(dos.e_lfanew), &nt, sizeof(nt)) || nt.Signature != IMAGE_NT_SIGNATURE) return 0;
    return nt.OptionalHeader.SizeOfImage;
}

uint32_t peTimeStamp(uintptr_t base) {
    if (!base) return 0;
    IMAGE_DOS_HEADER dos{};
    if (!safeReadBytes(base, &dos, sizeof(dos)) || dos.e_magic != IMAGE_DOS_SIGNATURE) return 0;
    IMAGE_NT_HEADERS64 nt{};
    if (!safeReadBytes(base + static_cast<uintptr_t>(dos.e_lfanew), &nt, sizeof(nt)) || nt.Signature != IMAGE_NT_SIGNATURE) return 0;
    return nt.FileHeader.TimeDateStamp;
}

bool inSelf(uintptr_t a) { return g_selfBase && a >= g_selfBase && a < g_selfBase + g_selfSize; }

bool inGame(uintptr_t a) {
#ifdef SCENE_LOG_TEST_EXE_IS_GAME   // standalone test harness only: treat the test .exe as the game image
    static const uintptr_t exeBase = reinterpret_cast<uintptr_t>(GetModuleHandleA(nullptr));
    if (a >= exeBase && a < exeBase + peImageSize(exeBase)) return true;
#endif
    const auto& m = mainModule();
    return m.base && a >= m.base && a < m.base + m.size;
}

// True if `a` is code in a module we can name (used by the raw stack scan to skip data values).
bool looksLikeCode(uintptr_t a) {
    if (a < 0x10000ULL) return false;
    if (inSelf(a)) return true;
    const auto& m = mainModule();
    if (m.textBase && a >= m.textBase && a < m.textBase + m.textSize) return true;
    MEMORY_BASIC_INFORMATION mbi{};
    if (VirtualQuery(reinterpret_cast<const void*>(a), &mbi, sizeof(mbi)) == 0) return false;
    if (mbi.State != MEM_COMMIT) return false;
    const DWORD exec = PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    return (mbi.Protect & exec) != 0 && mbi.Type == MEM_IMAGE;
}

// ---------------------------------------------------------------------------
// Crash reporting
// ---------------------------------------------------------------------------
PVOID                        g_veh = nullptr;
LPTOP_LEVEL_EXCEPTION_FILTER g_prevFilter = nullptr;
std::atomic<bool>            g_installed{ false };
volatile LONG                g_inHandler = 0;
constexpr int                kMaxReports = 30;
std::atomic<int>             g_reports{ 0 };
std::atomic<uint32_t>        g_suppressedOurs{ 0 };
constexpr int                kSeenMax = 64;
uintptr_t                    g_seenRip[kSeenMax]{};
uint32_t                     g_seenCount[kSeenMax]{};
int                          g_seenN = 0;

char g_rep[24576];   // static report buffer (no heap use inside the handler)
size_t g_repLen = 0;

void repAppend(const char* fmt, ...) {
    if (g_repLen >= sizeof(g_rep) - 1) return;
    va_list ap;
    va_start(ap, fmt);
    int n = std::vsnprintf(g_rep + g_repLen, sizeof(g_rep) - g_repLen, fmt, ap);
    va_end(ap);
    if (n > 0) g_repLen = std::min(sizeof(g_rep) - 1, g_repLen + static_cast<size_t>(n));
}

const char* codeName(DWORD code) {
    switch (code) {
        case EXCEPTION_ACCESS_VIOLATION:      return "ACCESS_VIOLATION";
        case EXCEPTION_ILLEGAL_INSTRUCTION:   return "ILLEGAL_INSTRUCTION";
        case EXCEPTION_INT_DIVIDE_BY_ZERO:    return "INT_DIVIDE_BY_ZERO";
        case EXCEPTION_STACK_OVERFLOW:        return "STACK_OVERFLOW";
        case EXCEPTION_PRIV_INSTRUCTION:      return "PRIV_INSTRUCTION";
        case EXCEPTION_IN_PAGE_ERROR:         return "IN_PAGE_ERROR";
        case EXCEPTION_NONCONTINUABLE_EXCEPTION: return "NONCONTINUABLE";
        case 0xC0000374:                      return "HEAP_CORRUPTION";
        case 0xC0000409:                      return "STACK_BUFFER_OVERRUN";
        case EXCEPTION_ARRAY_BOUNDS_EXCEEDED: return "ARRAY_BOUNDS";
        default:                              return "EXCEPTION";
    }
}

bool isInterestingCode(DWORD code) {
    switch (code) {
        case EXCEPTION_ACCESS_VIOLATION:
        case EXCEPTION_ILLEGAL_INSTRUCTION:
        case EXCEPTION_INT_DIVIDE_BY_ZERO:
        case EXCEPTION_STACK_OVERFLOW:
        case EXCEPTION_PRIV_INSTRUCTION:
        case EXCEPTION_IN_PAGE_ERROR:
        case EXCEPTION_NONCONTINUABLE_EXCEPTION:
        case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:
        case 0xC0000374:
        case 0xC0000409:
            return true;
        default:
            return false;
    }
}

// Returns how many times this RIP was seen before (0 = new).
uint32_t noteRip(uintptr_t rip) {
    for (int i = 0; i < g_seenN; ++i) {
        if (g_seenRip[i] == rip) return g_seenCount[i]++;
    }
    if (g_seenN < kSeenMax) {
        g_seenRip[g_seenN] = rip;
        g_seenCount[g_seenN] = 1;
        ++g_seenN;
    }
    return 0;
}

bool sehReadU64(uintptr_t a, uint64_t& out) {
    __try {
        out = *reinterpret_cast<const uint64_t*>(a);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Unwinds a copy of the faulting context frame by frame (works for modules with registered unwind data).
int unwindStack(CONTEXT ctx, uintptr_t* outFrames, int maxFrames) {
    int n = 0;
    __try {
        for (int i = 0; i < maxFrames; ++i) {
            if (ctx.Rip < 0x10000ULL) break;
            outFrames[n++] = static_cast<uintptr_t>(ctx.Rip);
            DWORD64 imageBase = 0;
            PRUNTIME_FUNCTION fe = RtlLookupFunctionEntry(ctx.Rip, &imageBase, nullptr);
            if (!fe) {
                // Leaf function (or module without unwind info): best effort — pop return address.
                uint64_t ret = 0;
                if (!sehReadU64(static_cast<uintptr_t>(ctx.Rsp), ret)) break;
                ctx.Rip = ret;
                ctx.Rsp += 8;
                if (!looksLikeCode(static_cast<uintptr_t>(ctx.Rip))) break;
                continue;
            }
            PVOID handlerData = nullptr;
            DWORD64 establisher = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, imageBase, ctx.Rip, fe, &ctx, &handlerData, &establisher, nullptr);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return n;
}

void appendRing(int maxEntries) {
    uint32_t last = g_ringSeq.load(std::memory_order_relaxed);
    uint32_t count = std::min<uint32_t>(last, static_cast<uint32_t>(maxEntries));
    uint32_t now = GetTickCount();
    repAppend("  last %u steps (oldest first, t = ms before report):\n", count);
    for (uint32_t s = last - count + 1; s <= last && count > 0; ++s) {
        const Crumb& c = g_ring[s & (kRingSize - 1)];
        if (c.seq != s || !c.tag) continue;
        const char* who = (c.tid == g_roleTid[(int)Role::Script].load()) ? "S"
                        : (c.tid == g_roleTid[(int)Role::Render].load()) ? "R" : "?";
        repAppend("    -%6ums %s %-22s", now - c.tick, who, c.tag);
        if (c.msg[0]) repAppend(" %s", c.msg);
        else if (c.a || c.b) repAppend(" a=%d b=%d", c.a, c.b);
        repAppend("\n");
    }
}

// Registers + unwound call stack + raw return-address scan for a context.
// If stackCopy is given, the raw scan reads that snapshot (taken while the thread was suspended)
// instead of the live stack.
void appendContext(const CONTEXT* cx, const uint64_t* stackCopy, int stackSlots) {
    if (!cx) return;
    repAppend("  RIP=%016llX RSP=%016llX RBP=%016llX\n", cx->Rip, cx->Rsp, cx->Rbp);
    repAppend("  RAX=%016llX RBX=%016llX RCX=%016llX RDX=%016llX\n", cx->Rax, cx->Rbx, cx->Rcx, cx->Rdx);
    repAppend("  RSI=%016llX RDI=%016llX R8 =%016llX R9 =%016llX\n", cx->Rsi, cx->Rdi, cx->R8, cx->R9);
    repAppend("  R10=%016llX R11=%016llX R12=%016llX R13=%016llX R14=%016llX R15=%016llX\n",
        cx->R10, cx->R11, cx->R12, cx->R13, cx->R14, cx->R15);

    uintptr_t frames[28]{};
    int nf = unwindStack(*cx, frames, 28);
    repAppend("  call stack (unwound):\n");
    for (int i = 0; i < nf; ++i) {
        char fa[160]; formatAddr(frames[i], fa, sizeof(fa));
        repAppend("    #%02d %s\n", i, fa);
    }
    // Raw stack scan catches frames from code without unwind data (e.g. a manually mapped game image).
    repAppend("  return addresses found on stack (raw scan):\n");
    int found = 0;
    for (int i = 0; i < 768 && found < 24; ++i) {
        uint64_t v = 0;
        if (stackCopy) {
            if (i >= stackSlots) break;
            v = stackCopy[i];
        } else if (!sehReadU64(static_cast<uintptr_t>(cx->Rsp) + static_cast<uintptr_t>(i) * 8u, v)) {
            break;
        }
        if (!looksLikeCode(static_cast<uintptr_t>(v))) continue;
        char fa[160]; formatAddr(static_cast<uintptr_t>(v), fa, sizeof(fa));
        repAppend("    [rsp+0x%03X] %s\n", i * 8, fa);
        ++found;
    }
}

void writeReport(const char* kind, EXCEPTION_POINTERS* ep, uint32_t seenBefore) {
    g_repLen = 0;
    const EXCEPTION_RECORD* er = ep->ExceptionRecord;
    const CONTEXT* cx = ep->ContextRecord;
    const uintptr_t rip = reinterpret_cast<uintptr_t>(er->ExceptionAddress);
    const DWORD tid = GetCurrentThreadId();

    char ts[32]; stamp(ts, sizeof(ts));
    char where[160]; formatAddr(rip, where, sizeof(where));
    repAppend("%s===== %s: %s (0x%08lX) at %s =====\n", ts, kind, codeName(er->ExceptionCode),
        static_cast<unsigned long>(er->ExceptionCode), where);
    if (er->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && er->NumberParameters >= 2) {
        const ULONG_PTR op = er->ExceptionInformation[0];
        repAppend("  %s address 0x%llX%s\n",
            op == 0 ? "READ from" : (op == 1 ? "WRITE to" : "EXECUTE at"),
            static_cast<unsigned long long>(er->ExceptionInformation[1]),
            er->ExceptionInformation[1] < 0x10000 ? "  (NULL pointer)" : "");
    }
    if (seenBefore > 0) repAppend("  (same address seen %u time(s) before)\n", seenBefore);
    repAppend("  thread %lu = %s\n", static_cast<unsigned long>(tid), roleNameForTid(tid));
    if (const RiskNote* bn = blameNote())
        repAppend("  risky game call %s: %s 0x%08X '%s'\n", bn == &g_note ? "in progress" : "just finished",
                  bn->kind, bn->id, bn->label);
    const char* ph1 = g_phase[(int)Role::Script].load();
    const char* ph2 = g_phase[(int)Role::Render].load();
    repAppend("  script phase: %s | render phase: %s\n", ph1 ? ph1 : "-", ph2 ? ph2 : "-");
    {
        const ULONGLONG sb = g_beat[(int)Role::Script].load(std::memory_order_relaxed);
        const ULONGLONG now = GetTickCount64();
        if (sb && now > sb + 10000 && ph1) {
            repAppend("  NOTE: the script thread has been stuck for %llu ms. This is most likely the game's own\n"
                      "        freeze watchdog killing the process; the real cause is in the HANG reports above.\n",
                static_cast<unsigned long long>(now - sb));
        }
    }
    appendContext(cx, nullptr, 0);
    appendRing(48);
    repAppend("===== END REPORT =====\n\n");

    AcquireSRWLockExclusive(&g_fileLock);
    writeRaw(g_rep, g_repLen);
    ReleaseSRWLockExclusive(&g_fileLock);
}


LONG CALLBACK vehHandler(PEXCEPTION_POINTERS ep) {
    if (!ep || !ep->ExceptionRecord) return EXCEPTION_CONTINUE_SEARCH;
    const DWORD code = ep->ExceptionRecord->ExceptionCode;
    if (!isInterestingCode(code)) return EXCEPTION_CONTINUE_SEARCH;
    if (t_probeDepth > 0) return EXCEPTION_CONTINUE_SEARCH;           // deliberate safeRead/safeWrite probe

    const uintptr_t rip = reinterpret_cast<uintptr_t>(ep->ExceptionRecord->ExceptionAddress);
    // Faults inside ShadesMenu.asi itself are either deliberate __try probes or are reported by
    // CrashShield (reportCaughtFault) / the unhandled filter. Just count them here.
    if (inSelf(rip) && code == EXCEPTION_ACCESS_VIOLATION) {
        g_suppressedOurs.fetch_add(1, std::memory_order_relaxed);
        return EXCEPTION_CONTINUE_SEARCH;
    }
    if (InterlockedCompareExchange(&g_inHandler, 1, 0) != 0) return EXCEPTION_CONTINUE_SEARCH;
    uint32_t seen = noteRip(rip);
    if (seen == 0 && g_reports.fetch_add(1) < kMaxReports) {
        writeReport("EXCEPTION (first chance — may still be survived)", ep, 0);
    } else if (seen == 1 || seen == 10 || seen == 100) {
        char line[200]; char where[160];
        formatAddr(rip, where, sizeof(where));
        int n = stamp(line, sizeof(line));
        n += std::snprintf(line + n, sizeof(line) - n, "EXC-REPEAT  %s at %s (x%u)\n", codeName(code), where, seen + 1);
        AcquireSRWLockExclusive(&g_fileLock);
        writeRaw(line, static_cast<size_t>(n));
        ReleaseSRWLockExclusive(&g_fileLock);
    }
    InterlockedExchange(&g_inHandler, 0);
    return EXCEPTION_CONTINUE_SEARCH;
}

// ---------------------------------------------------------------------------
// Last-resort crash recovery ("function abort").
// Runs only when a fault is about to kill the game (nothing else handled it). For a NULL-pointer access
// inside the game image we unwind the faulting function to its caller and return 0/false/nullptr from it,
// the way a "not found" result would look. That leaves the game in a slightly inconsistent state (an
// AI task or audio request silently does nothing), which is far better than a guaranteed crash.
// Hard limits stop it from looping: per-site and per-session caps, and never when the script thread is
// frozen (then the "crash" is the game's own freeze watchdog, which must be allowed to fire).
// ---------------------------------------------------------------------------
std::atomic<bool>     g_recoverEnabled{ true };
std::atomic<uint32_t> g_recoveredTotal{ 0 };
std::atomic<uint32_t> g_recoveredUnseen{ 0 };
constexpr uint32_t    kMaxRecoverTotal = 24;
constexpr uint32_t    kMaxRecoverPerSite = 4;
uintptr_t             g_recSite[32]{};
uint32_t              g_recSiteN[32]{};
int                   g_recSites = 0;

uint32_t bumpRecoverSite(uintptr_t rip) {
    for (int i = 0; i < g_recSites; ++i) if (g_recSite[i] == rip) return ++g_recSiteN[i];
    if (g_recSites < 32) { g_recSite[g_recSites] = rip; g_recSiteN[g_recSites] = 1; ++g_recSites; return 1; }
    return kMaxRecoverPerSite + 1;
}

// Pure SEH helper (no C++ objects). Returns true and rewrites *ctx to "returned 0 to the caller".
bool abortFunctionInContext(CONTEXT* ctx) {
    __try {
        CONTEXT c = *ctx;
        DWORD64 imageBase = 0;
        PRUNTIME_FUNCTION fe = RtlLookupFunctionEntry(c.Rip, &imageBase, nullptr);
        if (!fe) return false;                       // no unwind data -> can't unwind safely
        PVOID hd = nullptr;
        DWORD64 est = 0;
        RtlVirtualUnwind(UNW_FLAG_NHANDLER, imageBase, c.Rip, fe, &c, &hd, &est, nullptr);
        if (c.Rip < 0x10000ULL || !inGame(static_cast<uintptr_t>(c.Rip))) return false;
        if (c.Rsp <= ctx->Rsp || (c.Rsp & 7) != 0) return false;   // must have popped a real frame
        c.Rax = 0;
        c.Xmm0.Low = 0; c.Xmm0.High = 0;
        *ctx = c;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool tryRecover(EXCEPTION_POINTERS* ep, uintptr_t& outResume) {
    if (!g_recoverEnabled.load(std::memory_order_relaxed)) return false;
    const EXCEPTION_RECORD* er = ep->ExceptionRecord;
    if (er->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || er->NumberParameters < 2) return false;
    if (er->ExceptionInformation[0] == 8) return false;                 // DEP/execute fault: code is gone
    // NULL(+offset), or an address no user-mode object can live at (-1 sentinel, poisoned or non-canonical
    // pointers; Windows reports a non-canonical access as 0xFFFFFFFFFFFFFFFF).
    const ULONG_PTR bad = er->ExceptionInformation[1];
    if (bad >= 0x10000ULL && bad < 0x0000800000000000ULL) return false;
    const uintptr_t rip = reinterpret_cast<uintptr_t>(er->ExceptionAddress);
    if (!inGame(rip)) return false;
    // A frozen script thread means this is the game's freeze watchdog (deliberate NULL write): let it go.
    const ULONGLONG sb = g_beat[(int)Role::Script].load(std::memory_order_relaxed);
    if (sb && GetTickCount64() > sb + 5000 && g_phase[(int)Role::Script].load()) return false;
    if (g_recoveredTotal.load() >= kMaxRecoverTotal) return false;
    if (bumpRecoverSite(rip) > kMaxRecoverPerSite) return false;
    if (!abortFunctionInContext(ep->ContextRecord)) return false;
    outResume = static_cast<uintptr_t>(ep->ContextRecord->Rip);
    g_recoveredTotal.fetch_add(1);
    g_recoveredUnseen.fetch_add(1);
    return true;
}

LONG WINAPI unhandledFilter(EXCEPTION_POINTERS* ep) {
    if (ep && ep->ExceptionRecord && ep->ContextRecord && InterlockedCompareExchange(&g_inHandler, 1, 0) == 0) {
        const uintptr_t rip = reinterpret_cast<uintptr_t>(ep->ExceptionRecord->ExceptionAddress);
        const uint32_t seen = noteRip(rip);
        uintptr_t resume = 0;
        if (tryRecover(ep, resume)) {
            blacklistCurrentNote("crashed the game (blocked by Crash Recovery)");
            char where[160], to[160], line[480];
            formatAddr(rip, where, sizeof(where));
            formatAddr(resume, to, sizeof(to));
            char ts[32]; int n = stamp(ts, sizeof(ts)); (void)n;
            int len = std::snprintf(line, sizeof(line),
                "%sCRASH-BLOCKED fatal bad-pointer access at %s in thread %lu (%s) -> aborted that game function, "
                "resumed at %s (#%u this session). The first-chance report above has the details.\n",
                ts, where, GetCurrentThreadId(), roleNameForTid(GetCurrentThreadId()), to, g_recoveredTotal.load());
            AcquireSRWLockExclusive(&g_fileLock);
            writeRaw(line, static_cast<size_t>(len > 0 ? len : 0));
            ReleaseSRWLockExclusive(&g_fileLock);
            InterlockedExchange(&g_inHandler, 0);
            return EXCEPTION_CONTINUE_EXECUTION;
        }
        blacklistCurrentNote("crashed the game");
        writeReport("FATAL UNHANDLED CRASH — game is going down", ep, seen);
        InterlockedExchange(&g_inHandler, 0);
    }
    return g_prevFilter ? g_prevFilter(ep) : EXCEPTION_CONTINUE_SEARCH;
}

// ---------------------------------------------------------------------------
// Hang watchdog: a background thread that notices when the script tick (or our part of a render frame)
// stops finishing, and snapshots where the stuck thread is. The game has its own ~30s watchdog that
// kills the process with a NULL write, so we take snapshots well before that.
// ---------------------------------------------------------------------------
HANDLE g_wdThread = nullptr;
HANDLE g_wdStop   = nullptr;
uint64_t g_stackCopy[1024];   // 8 KB snapshot of the stuck thread's stack (watchdog thread only)

// Copies stack memory without taking any lock (the target thread is suspended while we do this).
int copyStack(uintptr_t rsp, uint64_t* out, int maxSlots) {
    int n = 0;
    for (; n < maxSlots; ++n) {
        if (!sehReadU64(rsp + static_cast<uintptr_t>(n) * 8u, out[n])) break;
    }
    return n;
}

void writeHangReport(Role r, DWORD tid, ULONGLONG stalledMs, int snapshot) {
    // 1) Grab the thread's registers + raw stack while it is suspended. Nothing in this window may take
    //    a lock the stuck thread could own (heap, loader, our file lock) — only GetThreadContext + reads.
    CONTEXT ctx{};
    bool haveCtx = false;
    int  slots = 0;
    HANDLE th = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, tid);
    if (th) {
        if (SuspendThread(th) != static_cast<DWORD>(-1)) {
            ctx.ContextFlags = CONTEXT_FULL;
            haveCtx = GetThreadContext(th, &ctx) != FALSE;
            if (haveCtx) {
                ProbeScope probe;   // a torn stack page is expected noise, don't report it
                slots = copyStack(static_cast<uintptr_t>(ctx.Rsp), g_stackCopy, 1024);
            }
            ResumeThread(th);
        }
        CloseHandle(th);
    }

    // 2) Format (thread is running again; it's hung, so its stack is stable enough to unwind live).
    if (InterlockedCompareExchange(&g_inHandler, 1, 0) != 0) return;
    ProbeScope probe;
    g_repLen = 0;
    char ts[32]; stamp(ts, sizeof(ts));
    const bool script = (r == Role::Script);
    repAppend("%s===== HANG (snapshot %d): %s has been stuck for %llu ms =====\n", ts, snapshot,
        script ? "SCRIPT thread (game main loop is blocked)" : "RENDER thread inside the overlay",
        static_cast<unsigned long long>(stalledMs));
    const char* ph1 = g_phase[(int)Role::Script].load();
    const char* ph2 = g_phase[(int)Role::Render].load();
    repAppend("  thread %lu | script phase: %s | render phase: %s\n", static_cast<unsigned long>(tid),
        ph1 ? ph1 : "-", ph2 ? ph2 : "-");
    if (snapshot > 1) repAppend("  (compare with the previous snapshot: same RIP = blocked/waiting, different RIP = spinning)\n");
    if (g_noteSet.load()) {
        repAppend("  risky game call in progress: %s 0x%08X '%s'\n", g_note.kind, g_note.id, g_note.label);
        if (snapshot == 1 && script) {
            blacklistCurrentNote("froze the game");
            repAppend("  -> added to ShadesFreezeBlacklist.txt; it will be skipped from now on\n");
        }
    }
    if (haveCtx) {
        char where[160]; formatAddr(static_cast<uintptr_t>(ctx.Rip), where, sizeof(where));
        repAppend("  stuck at %s\n", where);
        appendContext(&ctx, g_stackCopy, slots);
    } else {
        repAppend("  (could not read the thread's registers: error %lu)\n", GetLastError());
    }
    if (snapshot == 1) appendRing(48);
    repAppend("===== END HANG REPORT =====\n\n");
    AcquireSRWLockExclusive(&g_fileLock);
    writeRaw(g_rep, g_repLen);
    ReleaseSRWLockExclusive(&g_fileLock);
    InterlockedExchange(&g_inHandler, 0);
}

DWORD WINAPI watchdogMain(LPVOID) {
    // Snapshot schedule (ms stuck). The last one lands before the game's own 30s kill.
    static constexpr ULONGLONG kAt[] = { 2500, 8000, 16000, 24000 };
    constexpr int kSnaps = static_cast<int>(sizeof(kAt) / sizeof(kAt[0]));
    int       snaps[3]{};
    ULONGLONG hungBeat[3]{};
    while (WaitForSingleObject(g_wdStop, 500) == WAIT_TIMEOUT) {
        const ULONGLONG now = GetTickCount64();
        for (int ri = (int)Role::Script; ri <= (int)Role::Render; ++ri) {
            const ULONGLONG b = g_beat[ri].load(std::memory_order_relaxed);
            if (!b) continue;
            const ULONGLONG stall = now > b ? now - b : 0;
            // Only a stall *inside* our code counts (phase set). Loading screens / pause / minimized
            // windows stop ticks between our scopes, which leaves the phase empty.
            const char* ph = g_phase[ri].load(std::memory_order_relaxed);
            if (snaps[ri] > 0 && b != hungBeat[ri]) {
                char msg[160];
                std::snprintf(msg, sizeof(msg), "%s thread recovered after ~%llu ms",
                    ri == (int)Role::Script ? "SCRIPT" : "RENDER", static_cast<unsigned long long>(b - hungBeat[ri]));
                event("HANG-END", "%s", msg);
                snaps[ri] = 0;
                continue;
            }
            if (!ph || snaps[ri] >= kSnaps || stall < kAt[snaps[ri]]) continue;
            if (snaps[ri] == 0) hungBeat[ri] = b;
            ++snaps[ri];
            writeHangReport(static_cast<Role>(ri), g_roleTid[ri].load(), stall, snaps[ri]);
        }
    }
    return 0;
}

void resolvePath() {
    HMODULE hm = nullptr;
    char mod[MAX_PATH]{};
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCSTR>(&resolvePath), &hm) && GetModuleFileNameA(hm, mod, MAX_PATH) > 0) {
        g_selfBase = reinterpret_cast<uintptr_t>(hm);
        g_selfSize = peImageSize(g_selfBase);
        char* sl = std::strrchr(mod, '\\');
        if (sl) *sl = '\0';
        // ...\scripts -> place the log beside ScriptHookVI.log in the parent folder
        size_t len = std::strlen(mod);
        if (len > 8 && _stricmp(mod + len - 8, "\\scripts") == 0) mod[len - 8] = '\0';
        std::snprintf(g_path, sizeof(g_path), "%s\\ShadesScene.log", mod);
    } else {
        std::snprintf(g_path, sizeof(g_path), "ShadesScene.log");
    }
}

} // namespace

const char* path() { return g_path; }

void setCrashRecovery(bool on) { g_recoverEnabled.store(on, std::memory_order_relaxed); }
uint32_t takeRecoveredCount() { return g_recoveredUnseen.exchange(0); }
uint32_t recoveredTotal() { return g_recoveredTotal.load(); }

void keepFilterOnTop() {
    // The game (or another mod) may install its own top-level filter after us; re-assert ours, chaining
    // to whatever it installed so its crash reporter still runs for crashes we can't recover.
    if (!g_installed.load()) return;
    LPTOP_LEVEL_EXCEPTION_FILTER cur = SetUnhandledExceptionFilter(&unhandledFilter);
    if (cur && cur != &unhandledFilter) g_prevFilter = cur;
}

void formatAddr(uintptr_t addr, char* out, size_t cap) {
    if (!out || cap == 0) return;
    if (inSelf(addr)) {
        std::snprintf(out, cap, "ShadesMenu.asi+0x%llX", static_cast<unsigned long long>(addr - g_selfBase));
        return;
    }
    if (inGame(addr)) {
        std::snprintf(out, cap, "GAME+0x%llX", static_cast<unsigned long long>(addr - mainModule().base));
        return;
    }
    HMODULE hm = nullptr;
    if (addr >= 0x10000ULL &&
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCSTR>(addr), &hm) && hm) {
        char name[MAX_PATH]{};
        if (GetModuleFileNameA(hm, name, MAX_PATH) > 0) {
            const char* base = std::strrchr(name, '\\');
            std::snprintf(out, cap, "%s+0x%llX", base ? base + 1 : name,
                static_cast<unsigned long long>(addr - reinterpret_cast<uintptr_t>(hm)));
            return;
        }
    }
    std::snprintf(out, cap, "0x%llX", static_cast<unsigned long long>(addr));
}

void init(const char* version) {
    if (g_installed.exchange(true)) return;
    resolvePath();

    // Keep the log small: rotate to ShadesScene.old.log past 4 MB.
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (GetFileAttributesExA(g_path, GetFileExInfoStandard, &fad) && fad.nFileSizeLow > 4u * 1024u * 1024u) {
        char old[MAX_PATH];
        std::snprintf(old, sizeof(old), "%s", g_path);
        char* dot = std::strrchr(old, '.');
        if (dot) std::snprintf(dot, sizeof(old) - (dot - old), ".old.log");
        MoveFileExA(g_path, old, MOVEFILE_REPLACE_EXISTING);
    }
    g_file = CreateFileA(g_path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);

    const auto& gm = mainModule();
    char ts[32]; stamp(ts, sizeof(ts));
    char hdr[512];
    int n = std::snprintf(hdr, sizeof(hdr),
        "\n%s################ SHADES SCENE LOG — session start ################\n"
        "  ShadesMenu %s (built %s %s) | asi base=0x%llX\n"
        "  game image base=0x%llX size=0x%llX pe-stamp=0x%08X\n"
        "  How to read: EVENT lines are what you did; a '===== ... REPORT' block is a crash/fault with\n"
        "  its location, call stack and the last steps before it. Press F10 in game to drop a BUGMARK.\n",
        ts, version ? version : "?", __DATE__, __TIME__,
        static_cast<unsigned long long>(g_selfBase),
        static_cast<unsigned long long>(gm.base), static_cast<unsigned long long>(gm.size), peTimeStamp(gm.base));
    AcquireSRWLockExclusive(&g_fileLock);
    writeRaw(hdr, static_cast<size_t>(n));
    ReleaseSRWLockExclusive(&g_fileLock);

    // Freeze blacklist lives next to the log.
    std::snprintf(g_blackPath, sizeof(g_blackPath), "%s", g_path);
    if (char* sl = std::strrchr(g_blackPath, '\\'))
        std::snprintf(sl + 1, sizeof(g_blackPath) - static_cast<size_t>(sl + 1 - g_blackPath), "ShadesFreezeBlacklist.txt");
    else
        std::snprintf(g_blackPath, sizeof(g_blackPath), "ShadesFreezeBlacklist.txt");
    loadBlacklist();
    if (g_blackN.load() > 0) event("BLACKLIST", "%d item(s) skipped because they froze/crashed the game before (%s)", g_blackN.load(), g_blackPath);

    g_veh = AddVectoredExceptionHandler(0u, &vehHandler);   // 0 = after CrashShield's surgical guards
    g_prevFilter = SetUnhandledExceptionFilter(&unhandledFilter);

    g_wdStop = CreateEventA(nullptr, TRUE, FALSE, nullptr);
    if (g_wdStop) g_wdThread = CreateThread(nullptr, 64u * 1024u, &watchdogMain, nullptr, 0, nullptr);

    char lb[MAX_PATH + 64];
    std::snprintf(lb, sizeof(lb), "[ShadesMenu] Scene log: %s", g_path);
    shviLog(lb);
}

void shutdown() {
    if (!g_installed.exchange(false)) return;
    event("SESSION", "shutting down (suppressed %u expected in-module probe faults)", g_suppressedOurs.load());
    if (g_wdThread) {
        SetEvent(g_wdStop);
        WaitForSingleObject(g_wdThread, 3000);
        CloseHandle(g_wdThread);
        g_wdThread = nullptr;
    }
    if (g_wdStop) { CloseHandle(g_wdStop); g_wdStop = nullptr; }
    if (g_veh) { RemoveVectoredExceptionHandler(g_veh); g_veh = nullptr; }
    SetUnhandledExceptionFilter(g_prevFilter);
    g_prevFilter = nullptr;
    AcquireSRWLockExclusive(&g_fileLock);
    if (g_file != INVALID_HANDLE_VALUE) { CloseHandle(g_file); g_file = INVALID_HANDLE_VALUE; }
    ReleaseSRWLockExclusive(&g_fileLock);
}

void setThreadRole(Role r) {
    g_roleTid[(int)r].store(GetCurrentThreadId(), std::memory_order_relaxed);
}

void beat(Role r) {
    // ScriptHookVI may run the script fiber on different OS threads, so refresh the tid every beat.
    g_roleTid[(int)r].store(GetCurrentThreadId(), std::memory_order_relaxed);
    g_beat[(int)r].store(GetTickCount64(), std::memory_order_relaxed);
}

void crumb(const char* tag, int a, int b) {
    Crumb& c = nextCrumb();
    c.tag = tag;
    c.a = a;
    c.b = b;
    c.msg[0] = '\0';
}

void event(const char* tag, const char* fmt, ...) {
    char msg[480];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);

    Crumb& c = nextCrumb();
    c.tag = tag;
    c.a = c.b = 0;
    std::snprintf(c.msg, sizeof(c.msg), "%s", msg);

    char line[600];
    int n = stamp(line, sizeof(line));
    n += std::snprintf(line + n, sizeof(line) - n, "%-12s %s\n", tag, msg);
    if (n > (int)sizeof(line) - 1) n = (int)sizeof(line) - 1;
    AcquireSRWLockExclusive(&g_fileLock);
    writeRaw(line, static_cast<size_t>(n));
    ReleaseSRWLockExclusive(&g_fileLock);
}

void setPhase(Role r, const char* phase) {
    g_phase[(int)r].store(phase, std::memory_order_relaxed);
}

PhaseScope::PhaseScope(Role r, const char* phase) : role(r), prev(g_phase[(int)r].load(std::memory_order_relaxed)) {
    g_phase[(int)r].store(phase, std::memory_order_relaxed);
    if (r != Role::Render) crumb(phase);
}

PhaseScope::~PhaseScope() {
    g_phase[(int)role].store(prev, std::memory_order_relaxed);
}

void reportCaughtFault(const char* slotName, unsigned long code, uintptr_t addr) {
    char where[160];
    formatAddr(addr, where, sizeof(where));
    const char* ph = g_phase[(int)Role::Script].load();
    event("SHIELD", "CrashShield caught 0x%08lX in slot %s at %s (script phase: %s) — game kept running",
        code, slotName ? slotName : "?", where, ph ? ph : "-");
}

void setRiskNote(const char* kind, uint32_t id, const char* label) {
    g_noteSet.store(false);
    std::snprintf(g_note.kind, sizeof(g_note.kind), "%s", kind ? kind : "?");
    g_note.id = id;
    std::snprintf(g_note.label, sizeof(g_note.label), "%s", label ? label : "");
    g_noteSet.store(true);
}

void clearRiskNote() {
    if (!g_noteSet.load()) return;
    g_recentNote = g_note;
    g_recentNoteAt.store(GetTickCount64());
    g_noteSet.store(false);
}

bool isBlacklisted(const char* kind, uint32_t id) { return kind && blackContains(kind, id); }

bool hasRiskNote() { return g_noteSet.load(); }

const char* currentPhase(Role r) { return g_phase[(int)r].load(std::memory_order_relaxed); }

void dumpRing(const char* reason) {
    if (InterlockedCompareExchange(&g_inHandler, 1, 0) != 0) return;
    g_repLen = 0;
    char ts[32]; stamp(ts, sizeof(ts));
    repAppend("%s----- %s -----\n", ts, reason ? reason : "RING DUMP");
    appendRing(64);
    repAppend("----- end -----\n");
    AcquireSRWLockExclusive(&g_fileLock);
    writeRaw(g_rep, g_repLen);
    ReleaseSRWLockExclusive(&g_fileLock);
    InterlockedExchange(&g_inHandler, 0);
}

} // namespace shades::engine::scene_log
