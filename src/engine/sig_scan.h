#pragma once

#include <cstddef>
#include <cstdint>

namespace shades::engine {

struct ModuleRange {
    uintptr_t base = 0;
    size_t    size = 0;
    uintptr_t textBase = 0;
    size_t    textSize = 0;
};

// Returns cached GTA6.exe (main module) image & .text section bounds.
const ModuleRange& mainModule();

// True if [addr, addr + len) is mapped and readable in the current process.
bool isReadable(uintptr_t addr, size_t len);

// True if addr lies inside GTA6.exe's executable .text range.
bool isInMainText(uintptr_t addr);

// SEH-guarded memory read/write primitives (never crash on stale/invalid pointers).
bool safeReadBytes(uintptr_t addr, void* dst, size_t len);
bool safeWriteBytes(uintptr_t addr, const void* src, size_t len);

template <typename T>
inline bool safeRead(uintptr_t addr, T& out) {
    return safeReadBytes(addr, &out, sizeof(T));
}

template <typename T>
inline bool safeWrite(uintptr_t addr, const T& val) {
    return safeWriteBytes(addr, &val, sizeof(T));
}

// Writes into read-only/code memory with VirtualProtect temporarily set to RWX.
bool patchBytes(uintptr_t addr, const void* src, size_t len, void* origOut = nullptr);

// Scans [start, start + len) for IDA-style pattern e.g. "48 8B 05 ?? ?? ?? ?? 48 85 C0".
uintptr_t scanRange(uintptr_t start, size_t len, const char* pattern);

// Scans GTA6.exe's .text section for IDA-style pattern.
uintptr_t scanText(const char* pattern);

// Verifies that bytes at `addr` match an IDA-style pattern (preflight check).
bool matchPatternAt(uintptr_t addr, const char* pattern);

// Resolves a RIP-relative 32-bit displacement at `instrAddr + dispOffset`,
// where `instrLen` is the total instruction length (e.g., 7 for `48 8B 05 xx xx xx xx`,
// 5 for `E8 xx xx xx xx` with dispOffset=1).
uintptr_t resolveRip(uintptr_t instrAddr, int dispOffset, int instrLen);

// Resolves a 32-bit JOAAT (lowercase) hash — identical to RAGE's joaat.
uint32_t joaat(const char* str);

// Safe read of a NUL-terminated ASCII string from target memory into dst.
bool safeReadString(uintptr_t addr, char* dst, size_t maxLen);

// Finds the RAGE native handler table in GTA6.exe and looks up a 64-bit native hash -> handler address.
// Uses ScriptHookVI's native availability check plus in-process handler resolution when needed.
uintptr_t resolveNativeHandler(uint64_t hash);

} // namespace shades::engine
