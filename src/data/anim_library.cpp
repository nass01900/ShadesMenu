#include "data/anim_library.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <condition_variable>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>

namespace shades::animlib {
namespace {

struct DictRec { uint32_t nameOff; uint32_t firstClip; uint32_t clipCount; char kind; };
struct ClipRec { uint32_t nameOff; float seconds; };

constexpr int kMaxRows   = 400;   // rows handed to the UI dropdown
constexpr int kMaxTokens = 6;

// Immutable once g_state == Ready.
std::vector<char>    g_blob;      // whole pack, separators replaced by '\0'
std::vector<DictRec> g_dicts;
std::vector<ClipRec> g_clips;

std::atomic<int>  g_state{ (int)State::NotStarted };
std::atomic<bool> g_stop{ false };
std::thread       g_loader;

// Search worker
std::mutex              g_qMx;
std::condition_variable g_qCv;
std::string             g_query;         // pending query
bool                    g_hasQuery = false;
std::thread             g_worker;
std::atomic<bool>       g_busy{ false };

std::mutex                         g_rMx;     // guards results below
std::vector<std::pair<uint32_t, uint32_t>> g_rows;   // (dict, clip)
std::vector<std::string>           g_labels;
uint32_t                           g_total = 0;
std::atomic<uint32_t>              g_gen{ 0 };

std::string resolvePackPath() {
    HMODULE hMod = nullptr;
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCSTR>(&resolvePackPath), &hMod) && hMod) {
        char buf[MAX_PATH]{};
        if (GetModuleFileNameA(hMod, buf, MAX_PATH) > 0) {
            std::string dir(buf);
            const size_t slash = dir.find_last_of("\\/");
            if (slash != std::string::npos) dir.resize(slash + 1);
            return dir + "ShadesData\\anims.spack";
        }
    }
    return "scripts\\ShadesData\\anims.spack";
}

bool readFile(const std::string& path, std::vector<char>& out) {
    HANDLE h = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz{};
    bool ok = GetFileSizeEx(h, &sz) && sz.QuadPart > 0 && sz.QuadPart < (256ll << 20);
    if (ok) {
        out.resize((size_t)sz.QuadPart + 1);
        size_t got = 0;
        while (ok && got < (size_t)sz.QuadPart && !g_stop.load()) {
            DWORD chunk = (DWORD)std::min<size_t>((size_t)sz.QuadPart - got, 4u << 20), rd = 0;
            ok = ReadFile(h, out.data() + got, chunk, &rd, nullptr) && rd > 0;
            got += rd;
        }
        out[(size_t)sz.QuadPart] = '\0';
    }
    CloseHandle(h);
    return ok && !g_stop.load();
}

void loaderMain() {
    std::vector<char> blob;
    if (!readFile(resolvePackPath(), blob)) { g_state.store((int)State::Missing); return; }
    std::vector<DictRec> dicts;
    std::vector<ClipRec> clips;
    dicts.reserve(64000);
    clips.reserve(480000);

    char* p = blob.data();
    char* const end = blob.data() + blob.size() - 1;
    // Skip header line
    while (p < end && *p != '\n') ++p;
    if (p < end) ++p;
    while (p < end && !g_stop.load()) {
        char* lineEnd = (char*)std::memchr(p, '\n', (size_t)(end - p));
        if (!lineEnd) lineEnd = end;
        *lineEnd = '\0';
        if (lineEnd - p > 2) {
            const char kind = *p++;
            char* tab = std::strchr(p, '\t');
            if (tab) {
                *tab = '\0';
                DictRec d{ (uint32_t)(p - blob.data()), (uint32_t)clips.size(), 0, kind };
                char* c = tab + 1;
                while (c && *c) {
                    char* next = std::strchr(c, '\t');
                    if (next) *next = '\0';
                    char* bar = std::strchr(c, '|');
                    float secs = 0.0f;
                    if (bar) { *bar = '\0'; secs = (float)std::atof(bar + 1); }
                    if (*c) { clips.push_back({ (uint32_t)(c - blob.data()), secs }); ++d.clipCount; }
                    c = next ? next + 1 : nullptr;
                }
                if (d.clipCount) dicts.push_back(d);
            }
        }
        p = lineEnd + 1;
    }
    if (g_stop.load()) return;
    g_blob  = std::move(blob);
    g_dicts = std::move(dicts);
    g_clips = std::move(clips);
    g_state.store((int)State::Ready, std::memory_order_release);
    g_qCv.notify_all();   // run a query typed while we were loading
}

const char* tailOf(const char* dict, int segments) {
    const char* t = dict + std::strlen(dict);
    int seen = 0;
    for (const char* q = t; q > dict; --q) {
        if (q[-1] == '@' || q[-1] == '/') { if (++seen == segments) return q; }
    }
    return dict;
}

void runSearch(const std::string& query) {
    // Tokenize (lowercase, space separated)
    char toks[kMaxTokens][48]{};
    int nt = 0;
    {
        size_t i = 0;
        while (i < query.size() && nt < kMaxTokens) {
            while (i < query.size() && query[i] == ' ') ++i;
            int L = 0;
            while (i < query.size() && query[i] != ' ') {
                if (L < 47) toks[nt][L++] = (char)std::tolower((unsigned char)query[i]);
                ++i;
            }
            if (L) toks[nt++][L] = '\0';
        }
    }
    std::vector<std::pair<uint32_t, uint32_t>> rows;
    std::vector<std::string> labels;
    uint32_t total = 0;
    if (nt > 0) {
        const uint32_t all = (1u << nt) - 1u;
        const char* base = g_blob.data();
        for (uint32_t di = 0; di < (uint32_t)g_dicts.size(); ++di) {
            if ((di & 1023) == 0 && g_stop.load()) return;
            const DictRec& d = g_dicts[di];
            const char* dn = base + d.nameOff;
            uint32_t dmask = 0;
            for (int t = 0; t < nt; ++t) if (std::strstr(dn, toks[t])) dmask |= 1u << t;
            for (uint32_t ci = d.firstClip; ci < d.firstClip + d.clipCount; ++ci) {
                uint32_t m = dmask;
                if (m != all) {
                    const char* cn = base + g_clips[ci].nameOff;
                    for (int t = 0; t < nt; ++t) if (!(m & (1u << t)) && std::strstr(cn, toks[t])) m |= 1u << t;
                }
                if (m != all) continue;
                ++total;
                if ((int)rows.size() < kMaxRows) rows.emplace_back(di, ci);
            }
        }
        labels.reserve(rows.size());
        char buf[200];
        for (const auto& r : rows) {
            const DictRec& d = g_dicts[r.first];
            const ClipRec& c = g_clips[r.second];
            std::snprintf(buf, sizeof(buf), "%s  %.1fs  <%s>%s", base + c.nameOff, c.seconds,
                          tailOf(base + d.nameOff, 2), d.kind == 'C' ? " [cutscene]" : "");
            labels.emplace_back(buf);
        }
    }
    {
        std::lock_guard<std::mutex> lk(g_rMx);
        g_rows   = std::move(rows);
        g_labels = std::move(labels);
        g_total  = total;
    }
    g_gen.fetch_add(1);
}

void workerMain() {
    for (;;) {
        std::string q;
        {
            std::unique_lock<std::mutex> lk(g_qMx);
            g_qCv.wait(lk, [] {
                return g_stop.load() || (g_hasQuery && g_state.load(std::memory_order_acquire) == (int)State::Ready);
            });
            if (g_stop.load()) return;
            q = std::move(g_query);
            g_hasQuery = false;
        }
        g_busy.store(true);
        runSearch(q);
        g_busy.store(false);
    }
}

std::once_flag g_startOnce;

} // namespace

void ensureLoading() {
    if (g_state.load() != (int)State::NotStarted) return;
    std::call_once(g_startOnce, [] {
        g_state.store((int)State::Loading);
        g_loader = std::thread(loaderMain);
        g_worker = std::thread(workerMain);
    });
}

State state() { return (State)g_state.load(std::memory_order_acquire); }
uint32_t dictCount() { return state() == State::Ready ? (uint32_t)g_dicts.size() : 0; }
uint32_t clipCount() { return state() == State::Ready ? (uint32_t)g_clips.size() : 0; }

void requestSearch(const char* query) {
    ensureLoading();
    {
        std::lock_guard<std::mutex> lk(g_qMx);
        g_query = query ? query : "";
        g_hasQuery = true;
    }
    g_qCv.notify_all();
}

uint32_t resultGeneration() { return g_gen.load(); }
bool searchBusy() { return g_busy.load(); }

uint32_t copyResultLabels(std::vector<std::string>& out) {
    std::lock_guard<std::mutex> lk(g_rMx);
    out = g_labels;
    return g_total;
}

bool getResult(int idx, Pick& out) {
    if (state() != State::Ready) return false;
    std::lock_guard<std::mutex> lk(g_rMx);
    if (idx < 0 || idx >= (int)g_rows.size()) return false;
    const DictRec& d = g_dicts[g_rows[idx].first];
    const ClipRec& c = g_clips[g_rows[idx].second];
    out.dict    = g_blob.data() + d.nameOff;
    out.clip    = g_blob.data() + c.nameOff;
    out.seconds = c.seconds;
    out.kind    = d.kind;
    return true;
}

void shutdown() {
    g_stop.store(true);
    g_qCv.notify_all();
    if (g_loader.joinable()) g_loader.join();
    if (g_worker.joinable()) g_worker.join();
}

} // namespace shades::animlib
