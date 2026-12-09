#include "engine/sig_scan.h"
#include "engine/scene_log.h"
#include "scripthook_vi.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#define PSAPI_VERSION 2
#include <Windows.h>
#include <Psapi.h>

#include <cctype>
#include <cstdio>
#include <cstring>
#include <vector>

namespace shades::engine {

namespace {

static bool sehCopyRaw(void* dst, const void* src, size_t len) {
    __try {
        std::memcpy(dst, src, len);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Faults inside a deliberate probe are expected: tell the scene crash logger to ignore them.
static bool sehCopy(void* dst, const void* src, size_t len) {
    scene_log::ProbeScope probe;
    return sehCopyRaw(dst, src, len);
}

static bool equalsIgnoreCaseN(const char* a, const char* b, size_t maxLen) {
    for (size_t i = 0; i < maxLen; ++i) {
        unsigned char ca = static_cast<unsigned char>(a[i]);
        unsigned char cb = static_cast<unsigned char>(b[i]);
        if (std::tolower(ca) != std::tolower(cb)) return false;
        if (ca == 0) return true;
    }
    return true;
}

static bool containsIgnoreCase(const char* hay, const char* needle) {
    if (!hay || !needle || !*needle) return false;
    size_t nlen = std::strlen(needle);
    for (const char* p = hay; *p; ++p) {
        size_t j = 0;
        while (j < nlen && p[j] && std::tolower((unsigned char)p[j]) == std::tolower((unsigned char)needle[j])) ++j;
        if (j == nlen) return true;
    }
    return false;
}

static bool isPageReadable(DWORD state, DWORD protect) {
    if (state != MEM_COMMIT) return false;
    if (protect == 0 || (protect & PAGE_GUARD) || (protect & PAGE_NOACCESS)) return false;
    const DWORD baseProt = protect & 0xFF;
    return baseProt == PAGE_READONLY || baseProt == PAGE_READWRITE || baseProt == PAGE_WRITECOPY ||
           baseProt == PAGE_EXECUTE_READ || baseProt == PAGE_EXECUTE_READWRITE || baseProt == PAGE_EXECUTE_WRITECOPY;
}

static bool populateRangeFromPe(uintptr_t base, const IMAGE_DOS_HEADER& dos, const IMAGE_NT_HEADERS64& nt, ModuleRange& out) {
    out.base = base;
    out.size = nt.OptionalHeader.SizeOfImage;
    out.textBase = 0;
    out.textSize = 0;

    const uintptr_t secBase = base + static_cast<uintptr_t>(dos.e_lfanew) +
                              sizeof(DWORD) + sizeof(IMAGE_FILE_HEADER) + nt.FileHeader.SizeOfOptionalHeader;
    const WORD nSec = (nt.FileHeader.NumberOfSections > 64) ? 64 : nt.FileHeader.NumberOfSections;
    for (WORD i = 0; i < nSec; ++i) {
        IMAGE_SECTION_HEADER sec{};
        if (!sehCopy(&sec, reinterpret_cast<const void*>(secBase + i * sizeof(IMAGE_SECTION_HEADER)), sizeof(sec))) break;
        if (std::memcmp(sec.Name, ".text", 5) == 0 || (sec.Characteristics & IMAGE_SCN_CNT_CODE)) {
            out.textBase = base + sec.VirtualAddress;
            out.textSize = sec.Misc.VirtualSize ? sec.Misc.VirtualSize : sec.SizeOfRawData;
            break;
        }
    }
    if (!out.textBase) {
        out.textBase = base;
        out.textSize = out.size;
    }
    return true;
}

// Mirrors GTA6.dll GameImage validator (0x180081c60):
// Identifies game_scarlett_master.exe whether loaded as a DLL (victory-image-*, leonida-image-*, etc.)
// or manually mapped in darner2.exe virtual memory.
static bool validateGameImage(uintptr_t base, ModuleRange& out, const char*& reason, bool allowPrefixMatch) {
    if (base < 0x10000ULL) return false;
    MEMORY_BASIC_INFORMATION mbi{};
    if (VirtualQuery(reinterpret_cast<const void*>(base), &mbi, sizeof(mbi)) == 0) return false;
    if (!isPageReadable(mbi.State, mbi.Protect)) return false;

    IMAGE_DOS_HEADER dos{};
    if (!sehCopy(&dos, reinterpret_cast<const void*>(base), sizeof(dos)) || dos.e_magic != IMAGE_DOS_SIGNATURE) return false;
    if (dos.e_lfanew < 1 || dos.e_lfanew > 0x1000) return false;

    IMAGE_NT_HEADERS64 nt{};
    if (!sehCopy(&nt, reinterpret_cast<const void*>(base + static_cast<uintptr_t>(dos.e_lfanew)), sizeof(nt))) return false;
    if (nt.Signature != IMAGE_NT_SIGNATURE || nt.OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) return false;

    const DWORD imgSize = nt.OptionalHeader.SizeOfImage;
    if (imgSize < 0x1000u) return false;

    // 1. Exact PE64 export directory name == "game_scarlett_master.exe"
    const auto& expEntry = nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    if (expEntry.VirtualAddress != 0 && expEntry.Size >= sizeof(IMAGE_EXPORT_DIRECTORY) &&
        expEntry.VirtualAddress < imgSize && (imgSize - expEntry.VirtualAddress) >= sizeof(IMAGE_EXPORT_DIRECTORY)) {
        IMAGE_EXPORT_DIRECTORY expDir{};
        if (sehCopy(&expDir, reinterpret_cast<const void*>(base + expEntry.VirtualAddress), sizeof(expDir))) {
            if (expDir.Name != 0 && expDir.Name < imgSize && (imgSize - expDir.Name) >= 25) {
                char expName[32]{};
                if (sehCopy(expName, reinterpret_cast<const void*>(base + expDir.Name), 25)) {
                    expName[25] = '\0';
                    if (equalsIgnoreCaseN(expName, "game_scarlett_master.exe", 25)) {
                        reason = "export name (game_scarlett_master.exe)";
                        return populateRangeFromPe(base, dos, nt, out);
                    }
                }
            }
        }
    }

    // 2. Exact PE64 TimeDateStamp + SizeOfImage fingerprint (0x6AF783D4, 0x0B06D000..0x40000000)
    if (nt.FileHeader.TimeDateStamp == 0x6AF783D4u && imgSize >= 0x0B06D000u && imgSize <= 0x40000000u) {
        reason = "PE64 stamp+size";
        return populateRangeFromPe(base, dos, nt, out);
    }

    // 3. Large PE64 image (>= 176 MB) matching GTA VI native lock prologue at +0x4B40
    if (imgSize >= 0x0B000000u) {
        static constexpr uint8_t kLockSig[18] = {
            0x41,0x57,0x41,0x56,0x56,0x57,0x55,0x53,0x48,0x83,0xEC,0x28,0x8B,0x69,0x1C,0x48,0x8B,0x19
        };
        uint8_t probe[18]{};
        if (sehCopy(probe, reinterpret_cast<const void*>(base + 0x4B40ULL), sizeof(probe)) &&
            std::memcmp(probe, kLockSig, sizeof(kLockSig)) == 0) {
            reason = "large PE64 + code sig";
            return populateRangeFromPe(base, dos, nt, out);
        }
    }

    if (allowPrefixMatch && imgSize >= 0x08000000u) {
        reason = "known image module prefix";
        return populateRangeFromPe(base, dos, nt, out);
    }

    return false;
}

static bool discoverGameImage(ModuleRange& out) {
    const char* reason = "unknown";
    char modLabel[128] = "<mapped>";

    // Stage 1: Enumerate all loaded modules in the host process (e.g., darner2.exe)
    HANDLE hProc = GetCurrentProcess();
    std::vector<HMODULE> mods(512);
    DWORD needed = 0;
    if (K32EnumProcessModules(hProc, mods.data(), static_cast<DWORD>(mods.size() * sizeof(HMODULE)), &needed)) {
        size_t count = needed / sizeof(HMODULE);
        if (count > mods.size()) {
            mods.resize(count);
            if (!K32EnumProcessModules(hProc, mods.data(), static_cast<DWORD>(mods.size() * sizeof(HMODULE)), &needed)) {
                count = 0;
            } else {
                count = needed / sizeof(HMODULE);
                if (count > mods.size()) count = mods.size();
            }
        }
        // Pass 1A: Strict export/stamp/sig match across all loaded modules
        for (size_t i = 0; i < count; ++i) {
            uintptr_t base = reinterpret_cast<uintptr_t>(mods[i]);
            if (validateGameImage(base, out, reason, false)) {
                K32GetModuleBaseNameA(hProc, mods[i], modLabel, sizeof(modLabel));
                char logBuf[256]{};
                std::snprintf(logBuf, sizeof(logBuf),
                    "[ShadesMenu] GameImage found: %s base=0x%llX size=0x%zX text=+0x%llX(0x%zX) via %s",
                    modLabel, (unsigned long long)out.base, out.size,
                    (unsigned long long)(out.textBase - out.base), out.textSize, reason);
                shviLog(logBuf);
                return true;
            }
        }
        // Pass 1B: Known Scarlett/runner image module filename prefixes
        static constexpr const char* kPrefixes[] = {
            "victory-image-", "leonida-image-", "vesper-image-",
            "jaxe-image-", "foxhound-image-", "game_scarlett_master", "-image-", "_image_"
        };
        for (size_t i = 0; i < count; ++i) {
            char nameBuf[128]{};
            if (!K32GetModuleBaseNameA(hProc, mods[i], nameBuf, sizeof(nameBuf))) continue;
            bool prefHit = false;
            for (const char* p : kPrefixes) {
                if (containsIgnoreCase(nameBuf, p)) { prefHit = true; break; }
            }
            if (!prefHit) continue;
            uintptr_t base = reinterpret_cast<uintptr_t>(mods[i]);
            if (validateGameImage(base, out, reason, true)) {
                char logBuf[256]{};
                std::snprintf(logBuf, sizeof(logBuf),
                    "[ShadesMenu] GameImage found: %s base=0x%llX size=0x%zX text=+0x%llX(0x%zX) via %s",
                    nameBuf, (unsigned long long)out.base, out.size,
                    (unsigned long long)(out.textBase - out.base), out.textSize, reason);
                shviLog(logBuf);
                return true;
            }
        }
    }

    // Stage 2: Check PEB main module (in case game_scarlett_master.exe IS the host exe)
    if (HMODULE mainMod = GetModuleHandleA(nullptr)) {
        uintptr_t base = reinterpret_cast<uintptr_t>(mainMod);
        if (validateGameImage(base, out, reason, false)) {
            char logBuf[256]{};
            std::snprintf(logBuf, sizeof(logBuf),
                "[ShadesMenu] GameImage found: main-exe base=0x%llX size=0x%zX text=+0x%llX(0x%zX) via %s",
                (unsigned long long)out.base, out.size,
                (unsigned long long)(out.textBase - out.base), out.textSize, reason);
            shviLog(logBuf);
            return true;
        }
    }

    // Stage 3: Virtual memory scan for manually mapped game_scarlett_master.exe image (0x10000..0x7FFFFFFF0000)
    uintptr_t cursor = 0x10000ULL;
    constexpr uintptr_t kMaxUser = 0x7FFFFFFF0000ULL;
    while (cursor < kMaxUser) {
        MEMORY_BASIC_INFORMATION mbi{};
        if (VirtualQuery(reinterpret_cast<const void*>(cursor), &mbi, sizeof(mbi)) == 0) break;
        if (mbi.RegionSize == 0) break;
        const uintptr_t regionBase = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
        const uintptr_t regionEnd  = regionBase + mbi.RegionSize;
        if (regionEnd <= cursor) break;

        if (isPageReadable(mbi.State, mbi.Protect) && mbi.RegionSize >= 0x40) {
            uint16_t mz = 0;
            if (sehCopy(&mz, reinterpret_cast<const void*>(regionBase), sizeof(mz)) && mz == IMAGE_DOS_SIGNATURE) {
                if (validateGameImage(regionBase, out, reason, false)) {
                    char logBuf[256]{};
                    std::snprintf(logBuf, sizeof(logBuf),
                        "[ShadesMenu] GameImage found (VM scan): base=0x%llX size=0x%zX text=+0x%llX(0x%zX) via %s",
                        (unsigned long long)out.base, out.size,
                        (unsigned long long)(out.textBase - out.base), out.textSize, reason);
                    shviLog(logBuf);
                    return true;
                }
            }
        }
        cursor = regionEnd;
    }

    return false;
}

struct ParsedPattern {
    std::vector<uint8_t> bytes;
    std::vector<uint8_t> mask; // 1 = exact, 0 = wildcard
};

static bool parsePattern(const char* pat, ParsedPattern& out) {
    out.bytes.clear();
    out.mask.clear();
    if (!pat || !*pat) return false;
    const char* p = pat;
    while (*p) {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;
        if (!*p) break;
        if (*p == '?') {
            out.bytes.push_back(0);
            out.mask.push_back(0);
            ++p;
            if (*p == '?') ++p;
        } else {
            auto hexNib = [](char c) -> int {
                if (c >= '0' && c <= '9') return c - '0';
                if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                if (c >= 'A' && c <= 'F') return c - 'A' + 10;
                return -1;
            };
            int hi = hexNib(p[0]);
            int lo = p[1] ? hexNib(p[1]) : -1;
            if (hi < 0 || lo < 0) return false;
            out.bytes.push_back(static_cast<uint8_t>((hi << 4) | lo));
            out.mask.push_back(1);
            p += 2;
        }
    }
    return !out.bytes.empty();
}

} // anonymous namespace

const ModuleRange& mainModule() {
    static ModuleRange s_range{};
    static bool s_found = false;
    static int s_attempts = 0;
    static ULONGLONG s_lastTryMs = 0;

    if (!s_found && s_attempts < 5) {
        ULONGLONG now = GetTickCount64();
        if (s_attempts == 0 || (now - s_lastTryMs) >= 2000ULL) {
            s_lastTryMs = now;
            ++s_attempts;
            if (discoverGameImage(s_range)) {
                s_found = true;
            } else if (s_attempts == 1) {
                shviLog("[ShadesMenu] GameImage not mapped yet on attempt 1 — will retry");
            }
        }
    }
    return s_range;
}

static uintptr_t sehScanBytes(const uint8_t* base, size_t pos, size_t stop,
                              const uint8_t* pBytes, const uint8_t* pMask, size_t n, uintptr_t start) {
    __try {
        for (size_t i = pos; i <= stop; ++i) {
            bool match = true;
            for (size_t j = 0; j < n; ++j) {
                if (pMask[j] && base[i + j] != pBytes[j]) {
                    match = false;
                    break;
                }
            }
            if (match) return start + i;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return 0;
}

bool isReadable(uintptr_t addr, size_t len) {
    if (addr < 0x10000ULL || len == 0 || addr > (UINTPTR_MAX - len)) return false;
    MEMORY_BASIC_INFORMATION mbi{};
    if (VirtualQuery(reinterpret_cast<const void*>(addr), &mbi, sizeof(mbi)) == 0) return false;
    if (!isPageReadable(mbi.State, mbi.Protect)) return false;
    const uintptr_t regionEnd = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
    return (addr + len) <= regionEnd;
}

bool isInMainText(uintptr_t addr) {
    const auto& m = mainModule();
    return m.textBase != 0 && addr >= m.textBase && addr < (m.textBase + m.textSize);
}

bool safeReadBytes(uintptr_t addr, void* dst, size_t len) {
    if (addr < 0x10000ULL || !dst || len == 0) return false;
    return sehCopy(dst, reinterpret_cast<const void*>(addr), len);
}

bool safeWriteBytes(uintptr_t addr, const void* src, size_t len) {
    if (addr < 0x10000ULL || !src || len == 0) return false;
    return sehCopy(reinterpret_cast<void*>(addr), src, len);
}

bool patchBytes(uintptr_t addr, const void* src, size_t len, void* origOut) {
    if (addr < 0x10000ULL || !src || len == 0) return false;
    if (origOut && !safeReadBytes(addr, origOut, len)) return false;
    DWORD oldProt = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(addr), len, PAGE_EXECUTE_READWRITE, &oldProt)) {
        return false;
    }
    const bool ok = sehCopy(reinterpret_cast<void*>(addr), src, len);
    DWORD dummy = 0;
    VirtualProtect(reinterpret_cast<void*>(addr), len, oldProt, &dummy);
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<const void*>(addr), len);
    return ok;
}

uintptr_t scanRange(uintptr_t start, size_t len, const char* pattern) {
    if (!start || len == 0) return 0;
    ParsedPattern pat;
    if (!parsePattern(pattern, pat)) return 0;
    const size_t n = pat.bytes.size();
    if (n > len) return 0;

    const uint8_t* pBytes = pat.bytes.data();
    const uint8_t* pMask  = pat.mask.data();
    const uint8_t* base   = reinterpret_cast<const uint8_t*>(start);
    const size_t limit    = len - n;

    // Walk committed readable pages safely
    size_t pos = 0;
    while (pos <= limit) {
        MEMORY_BASIC_INFORMATION mbi{};
        if (VirtualQuery(base + pos, &mbi, sizeof(mbi)) == 0) break;
        const uintptr_t regBase = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
        const uintptr_t regEnd  = regBase + mbi.RegionSize;
        const size_t chunkEnd   = (regEnd > start + len) ? len : static_cast<size_t>(regEnd - start);

        const bool readable = isPageReadable(mbi.State, mbi.Protect);
        if (readable && chunkEnd >= n) {
            const size_t stop = (chunkEnd - n < limit) ? (chunkEnd - n) : limit;
            if (pos <= stop) {
                if (uintptr_t hit = sehScanBytes(base, pos, stop, pBytes, pMask, n, start)) {
                    return hit;
                }
            }
            // Check patterns straddling the boundary into the next contiguous readable region
            if (n > 1 && chunkEnd < len) {
                const size_t crossStart = (chunkEnd >= n - 1) ? (chunkEnd - (n - 1)) : 0;
                const size_t crossStop  = (chunkEnd - 1 < limit) ? (chunkEnd - 1) : limit;
                MEMORY_BASIC_INFORMATION nextMbi{};
                if (crossStart <= crossStop &&
                    VirtualQuery(base + chunkEnd, &nextMbi, sizeof(nextMbi)) != 0 &&
                    isPageReadable(nextMbi.State, nextMbi.Protect))
                {
                    if (uintptr_t hit = sehScanBytes(base, crossStart, crossStop, pBytes, pMask, n, start)) {
                        return hit;
                    }
                }
            }
        }
        if (chunkEnd <= pos) break;
        pos = chunkEnd;
    }
    return 0;
}

uintptr_t scanText(const char* pattern) {
    const auto& m = mainModule();
    if (!m.textBase || !m.textSize) return 0;
    return scanRange(m.textBase, m.textSize, pattern);
}

bool matchPatternAt(uintptr_t addr, const char* pattern) {
    if (addr < 0x10000ULL) return false;
    ParsedPattern pat;
    if (!parsePattern(pattern, pat)) return false;
    std::vector<uint8_t> buf(pat.bytes.size());
    if (!safeReadBytes(addr, buf.data(), buf.size())) return false;
    for (size_t i = 0; i < pat.bytes.size(); ++i) {
        if (pat.mask[i] && buf[i] != pat.bytes[i]) return false;
    }
    return true;
}

uintptr_t resolveRip(uintptr_t instrAddr, int dispOffset, int instrLen) {
    if (instrAddr < 0x10000ULL) return 0;
    int32_t disp = 0;
    if (!safeRead<int32_t>(instrAddr + static_cast<uintptr_t>(dispOffset), disp)) return 0;
    return static_cast<uintptr_t>(static_cast<int64_t>(instrAddr + instrLen) + static_cast<int64_t>(disp));
}

uint32_t joaat(const char* str) {
    if (!str) return 0;
    uint32_t h = 0;
    while (*str) {
        unsigned char c = static_cast<unsigned char>(*str++);
        if (c >= 'A' && c <= 'Z') c = static_cast<unsigned char>(c + ('a' - 'A'));
        h += c;
        h += (h << 10);
        h ^= (h >> 6);
    }
    h += (h << 3);
    h ^= (h >> 11);
    h += (h << 15);
    return h;
}

bool safeReadString(uintptr_t addr, char* dst, size_t maxLen) {
    if (!dst || maxLen == 0) return false;
    dst[0] = '\0';
    if (addr < 0x10000ULL) return false;
    for (size_t i = 0; i + 1 < maxLen; ++i) {
        char c = 0;
        if (!safeRead<char>(addr + i, c)) {
            dst[i] = '\0';
            return i > 0;
        }
        dst[i] = c;
        if (c == '\0') return true;
    }
    dst[maxLen - 1] = '\0';
    return true;
}

uintptr_t resolveNativeHandler(uint64_t hash) {
    // Check if ScriptHookVI exports shviGetNativeHandler (future-proof);
    // otherwise resolve via GTA6.exe's registration table (same pattern as GTA6.dll Natives::Init).
    using GetHandlerFn = void*(*)(uint64_t);
    static GetHandlerFn s_shviGetHandler = []() -> GetHandlerFn {
        HMODULE sh = GetModuleHandleA("ScriptHookVI.dll");
        if (!sh) return nullptr;
        return reinterpret_cast<GetHandlerFn>(GetProcAddress(sh, "shviGetNativeHandler"));
    }();
    if (s_shviGetHandler) {
        void* fn = s_shviGetHandler(hash);
        if (fn) return reinterpret_cast<uintptr_t>(fn);
    }
    return 0;
}

} // namespace shades::engine
