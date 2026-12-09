#include "ui/asset_preview.h"

#include <windows.h>

#include <atomic>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace shades::ui::preview {
namespace {

#pragma pack(push, 1)
struct FileHeader { char magic[4]; uint8_t version; uint8_t size; uint16_t pad; uint32_t count; };
struct FileEntry  { uint8_t kind; uint8_t pad; uint16_t runCount; uint32_t hash; uint32_t firstRun; };
#pragma pack(pop)

struct Img { uint32_t firstRun; uint16_t runCount; };

// Unified in-memory rect (v1 runs are converted on load):
//   geo = x(8) | y(8)<<8 | (w-1)(8)<<16 | (h-1)(8)<<24      col = r | g<<8 | b<<16 | a<<24 (straight alpha)
struct Rect { uint32_t geo; uint32_t col; };
constexpr uint32_t kMaxRectsPerDraw = 6000;   // hard bound on fillRects per picture

std::atomic<int>  g_state{ 0 };   // 0 = not started, 1 = loading, 2 = ready, 3 = missing/bad
std::atomic<bool> g_stop{ false };
std::thread       g_loader;
std::once_flag    g_once;
int               g_size = 40;
std::vector<Rect>                      g_runs;
std::unordered_map<uint64_t, Img>      g_index;

inline uint64_t key(char kind, uint32_t hash) { return (uint64_t)(uint8_t)kind << 32 | hash; }

std::string packPath() {
    HMODULE hMod = nullptr;
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCSTR>(&packPath), &hMod) && hMod) {
        char buf[MAX_PATH]{};
        if (GetModuleFileNameA(hMod, buf, MAX_PATH) > 0) {
            std::string dir(buf);
            const size_t slash = dir.find_last_of("\\/");
            if (slash != std::string::npos) dir.resize(slash + 1);
            return dir + "ShadesData\\previews.spack";
        }
    }
    return "scripts\\ShadesData\\previews.spack";
}

void loaderMain() {
    HANDLE h = CreateFileA(packPath().c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (h == INVALID_HANDLE_VALUE) { g_state.store(3); return; }
    LARGE_INTEGER sz{};
    std::vector<uint8_t> buf;
    bool ok = GetFileSizeEx(h, &sz) && sz.QuadPart > (LONGLONG)sizeof(FileHeader) && sz.QuadPart < (64ll << 20);
    if (ok) {
        buf.resize((size_t)sz.QuadPart);
        DWORD rd = 0;
        ok = ReadFile(h, buf.data(), (DWORD)buf.size(), &rd, nullptr) && rd == buf.size();
    }
    CloseHandle(h);
    if (!ok || g_stop.load()) { g_state.store(3); return; }

    FileHeader hdr{};
    std::memcpy(&hdr, buf.data(), sizeof(hdr));
    const size_t entriesEnd = sizeof(FileHeader) + (size_t)hdr.count * sizeof(FileEntry);
    // v1: 4-byte rgb444 runs on a <=64 grid. v2: 8-byte rgba rects on a <=255 grid (sharper, alpha edges).
    const bool v1 = (hdr.version == 1), v2 = (hdr.version == 2);
    if (std::memcmp(hdr.magic, "SHPV", 4) != 0 || !(v1 || v2) || hdr.size == 0 || (v1 && hdr.size > 64) || entriesEnd > buf.size()) {
        g_state.store(3);
        return;
    }
    const size_t stride = v1 ? 4 : 8;
    const size_t runCount = (buf.size() - entriesEnd) / stride;
    std::vector<Rect> runs(runCount);
    const uint8_t* src = buf.data() + entriesEnd;
    for (size_t i = 0; i < runCount; ++i) {
        if (v1) {
            uint32_t v = 0;
            std::memcpy(&v, src + i * 4, 4);
            const uint32_t px = v & 63u, py = (v >> 6) & 63u, len = (v >> 12) & 63u, c = (v >> 18) & 0xFFFu;
            const uint32_t r = ((c >> 8) & 15u) * 17u, g = ((c >> 4) & 15u) * 17u, b = (c & 15u) * 17u;
            runs[i] = Rect{ px | (py << 8) | (len << 16), r | (g << 8) | (b << 16) | (255u << 24) };
        } else {
            std::memcpy(&runs[i].geo, src + i * 8, 4);
            std::memcpy(&runs[i].col, src + i * 8 + 4, 4);
        }
        if ((i & 0xFFFFu) == 0 && g_stop.load()) { g_state.store(3); return; }
    }
    std::unordered_map<uint64_t, Img> index;
    index.reserve(hdr.count * 2);
    for (uint32_t i = 0; i < hdr.count; ++i) {
        FileEntry e{};
        std::memcpy(&e, buf.data() + sizeof(FileHeader) + (size_t)i * sizeof(FileEntry), sizeof(e));
        if ((size_t)e.firstRun + e.runCount > runCount) continue;   // corrupt entry: skip it
        index.emplace(key((char)e.kind, e.hash), Img{ e.firstRun, e.runCount });
    }
    g_size  = hdr.size;
    g_runs  = std::move(runs);
    g_index = std::move(index);
    g_state.store(2, std::memory_order_release);
}

} // namespace

void ensureLoading() {
    if (g_state.load() != 0) return;
    std::call_once(g_once, [] {
        g_state.store(1);
        g_loader = std::thread(loaderMain);
    });
}

bool ready() { return g_state.load(std::memory_order_acquire) == 2; }

bool has(char kind, uint32_t hash) {
    if (!ready()) return false;
    return g_index.find(key(kind, hash)) != g_index.end();
}

bool draw(const NodDrawApi* d, float x, float y, float size, char kind, uint32_t hash, float alpha) {
    ensureLoading();
    if (!d || !d->fillRect || !ready() || size < 4.0f) return false;
    const auto it = g_index.find(key(kind, hash));
    if (it == g_index.end()) return false;
    if (!(alpha > 0.0f)) return false;
    if (alpha > 1.0f) alpha = 1.0f;
    const float s = size / (float)g_size;
    const float pad = 0.45f;   // opaque rects overlap neighbours slightly so no seams show at fractional scales
    const uint32_t first = it->second.firstRun;
    const uint32_t n = it->second.runCount < kMaxRectsPerDraw ? it->second.runCount : kMaxRectsPerDraw;
    if ((size_t)first + n > g_runs.size()) return false;
    const Rect* r = g_runs.data() + first;
    const float inv255 = 1.0f / 255.0f;
    for (uint32_t i = 0; i < n; ++i) {
        const uint32_t geo = r[i].geo, c = r[i].col;
        const uint32_t px = geo & 255u, py = (geo >> 8) & 255u, w = ((geo >> 16) & 255u) + 1u, h = ((geo >> 24) & 255u) + 1u;
        const uint32_t a8 = (c >> 24) & 255u;
        if (a8 == 0) continue;
        const NodColor col{ (float)(c & 255u) * inv255, (float)((c >> 8) & 255u) * inv255, (float)((c >> 16) & 255u) * inv255,
                            alpha * (float)a8 * inv255 };
        const float p = (a8 == 255u) ? pad : 0.0f;   // soft edge rects are not padded (no double-blended seams)
        d->fillRect(d->user, x + px * s, y + py * s, w * s + p, h * s + p, col, 0.0f);
    }
    return true;
}

void shutdown() {
    g_stop.store(true);
    if (g_loader.joinable()) g_loader.join();
}

} // namespace shades::ui::preview
