#include "data/shades_data.h"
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
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <set>
#include <thread>
#include <unordered_map>

namespace shades::sdata {

namespace {

struct ShadesDataDb {
    std::vector<InteriorEntry>     interiors;
    std::vector<WorldLocEntry>     worldLocations;
    std::vector<WeatherEntry>      weathers;
    std::vector<TimecycleEntry>    timecycles;
    std::vector<ExplosionEntry>    explosions;
    std::vector<RadioStationEntry> radioStations;
    std::vector<PtfxEffectEntry>   ptfxEffects;
    std::vector<ScenarioEntry>     scenarios;
    std::vector<CrimeEntry>        crimes;

    std::vector<WeaponAttachEntry> weaponAttachments;
    std::unordered_map<uint32_t, std::vector<int>> wepAttachIndex;
    std::vector<CatalogSpItem>     catalogItems;

    std::vector<ObjectPropEntry>   objects;
    std::unordered_map<uint32_t, int> objectHashIndex;
    std::vector<std::string>       objectGroups;

    std::vector<PedKitEntry>       pedKits;
    std::vector<AnimDictEntry>     animDicts;
};

struct SafeLoaderThread {
    std::thread t;
    ~SafeLoaderThread() {
        if (t.joinable()) t.detach();
    }
};

static ShadesDataDb      g_db;
static std::atomic<bool> g_started{ false };
static std::atomic<bool> g_cancel{ false };
static SafeLoaderThread  g_loaderThread;
static std::atomic<bool> g_worldReady{ false };
static std::atomic<bool> g_armoryReady{ false };
static std::atomic<bool> g_objectsReady{ false };
static std::atomic<bool> g_actorsReady{ false };
static char              g_status[160] = "ShadesData pending...";

static std::string resolveDataDir() {
    HMODULE hMod = nullptr;
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCSTR>(&resolveDataDir), &hMod) && hMod) {
        char buf[MAX_PATH]{};
        if (GetModuleFileNameA(hMod, buf, MAX_PATH) > 0) {
            std::string dir(buf);
            size_t slash = dir.find_last_of("\\/");
            if (slash != std::string::npos) dir.resize(slash + 1);
            return dir + "ShadesData\\";
        }
    }
    return "scripts\\ShadesData\\";
}

static bool readWholeFile(const std::string& path, std::string& out) {
    std::ifstream ifs(path, std::ios::binary | std::ios::ate);
    if (!ifs.is_open()) return false;
    auto sz = ifs.tellg();
    if (sz <= 0 || sz > 64 * 1024 * 1024) return false;
    out.resize(static_cast<size_t>(sz));
    ifs.seekg(0, std::ios::beg);
    return static_cast<bool>(ifs.read(out.data(), sz));
}

struct LineView {
    const char* p = nullptr;
    size_t      len = 0;
};

static int splitTabs(const char* line, size_t len, LineView* outCols, int maxCols) {
    int n = 0;
    const char* cur = line;
    const char* end = line + len;
    while (cur <= end && n < maxCols) {
        const char* tab = static_cast<const char*>(std::memchr(cur, '\t', static_cast<size_t>(end - cur)));
        if (!tab) {
            outCols[n++] = LineView{ cur, static_cast<size_t>(end - cur) };
            break;
        }
        outCols[n++] = LineView{ cur, static_cast<size_t>(tab - cur) };
        cur = tab + 1;
    }
    return n;
}

static uint32_t parseHex32(const LineView& v) {
    if (!v.p || v.len == 0) return 0;
    char tmp[16];
    size_t n = std::min<size_t>(v.len, sizeof(tmp) - 1);
    std::memcpy(tmp, v.p, n);
    tmp[n] = '\0';
    return static_cast<uint32_t>(std::strtoul(tmp, nullptr, 16));
}

static int parseInt(const LineView& v) {
    if (!v.p || v.len == 0) return 0;
    char tmp[24];
    size_t n = std::min<size_t>(v.len, sizeof(tmp) - 1);
    std::memcpy(tmp, v.p, n);
    tmp[n] = '\0';
    return std::atoi(tmp);
}

static float parseFloat(const LineView& v) {
    if (!v.p || v.len == 0) return 0.0f;
    char tmp[32];
    size_t n = std::min<size_t>(v.len, sizeof(tmp) - 1);
    std::memcpy(tmp, v.p, n);
    tmp[n] = '\0';
    return static_cast<float>(std::atof(tmp));
}

static std::string toStr(const LineView& v) {
    return (v.p && v.len > 0) ? std::string(v.p, v.len) : std::string();
}

static bool ciContainsStr(const std::string& hay, const std::string& needleLower) {
    if (needleLower.empty()) return true;
    if (hay.size() < needleLower.size()) return false;
    const size_t lim = hay.size() - needleLower.size();
    for (size_t i = 0; i <= lim; ++i) {
        size_t j = 0;
        for (; j < needleLower.size(); ++j) {
            if (std::tolower(static_cast<unsigned char>(hay[i + j])) !=
                static_cast<unsigned char>(needleLower[j])) break;
        }
        if (j == needleLower.size()) return true;
    }
    return false;
}

static std::string toLowerCopy(const char* s) {
    std::string r;
    if (!s) return r;
    r.reserve(std::strlen(s));
    for (const char* p = s; *p; ++p) r.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(*p))));
    return r;
}

static void parseWorldPack(const std::string& dir) {
    std::string raw;
    if (!readWholeFile(dir + "world.spack", raw)) return;

    g_db.interiors.reserve(1400);
    g_db.worldLocations.reserve(900);
    g_db.weathers.reserve(180);
    g_db.timecycles.reserve(4600);
    g_db.explosions.reserve(72);
    g_db.radioStations.reserve(150);
    g_db.ptfxEffects.reserve(3600);
    g_db.scenarios.reserve(1600);
    g_db.crimes.reserve(128);

    enum Sec { None, Interiors, Locations, Weathers, Timecycles, Explosions, Radio, Ptfx, Scenarios, Crimes };
    Sec sec = None;
    LineView cols[10];

    const char* p = raw.data();
    const char* end = p + raw.size();
    while (p < end) {
        const char* nl = static_cast<const char*>(std::memchr(p, '\n', static_cast<size_t>(end - p)));
        size_t len = nl ? static_cast<size_t>(nl - p) : static_cast<size_t>(end - p);
        if (len > 0 && p[len - 1] == '\r') --len;

        if (len > 0 && p[0] != '#') {
            if (p[0] == '[') {
                std::string hdr(p, len);
                if (hdr == "[INTERIORS]")       sec = Interiors;
                else if (hdr == "[LOCATIONS]")  sec = Locations;
                else if (hdr == "[WEATHERS]")   sec = Weathers;
                else if (hdr == "[TIMECYCLES]") sec = Timecycles;
                else if (hdr == "[EXPLOSIONS]") sec = Explosions;
                else if (hdr == "[RADIO]")      sec = Radio;
                else if (hdr == "[PTFX]")       sec = Ptfx;
                else if (hdr == "[SCENARIOS]")  sec = Scenarios;
                else if (hdr == "[CRIMES]")     sec = Crimes;
                else sec = None;
            } else {
                int nc = splitTabs(p, len, cols, 10);
                switch (sec) {
                    case Interiors:
                        if (nc >= 9) {
                            InteriorEntry e;
                            e.hash = parseHex32(cols[0]);
                            e.group = toStr(cols[1]);
                            e.displayName = toStr(cols[2]);
                            e.name = toStr(cols[3]);
                            e.x = parseFloat(cols[4]);
                            e.y = parseFloat(cols[5]);
                            e.z = parseFloat(cols[6]);
                            e.rooms = parseInt(cols[7]);
                            e.entities = parseInt(cols[8]);
                            g_db.interiors.push_back(std::move(e));
                        }
                        break;
                    case Locations:
                        if (nc >= 7) {
                            WorldLocEntry e;
                            e.hash = parseHex32(cols[0]);
                            e.kind = toStr(cols[1]);
                            e.region = toStr(cols[2]);
                            e.displayName = toStr(cols[3]);
                            e.x = parseFloat(cols[4]);
                            e.y = parseFloat(cols[5]);
                            e.z = parseFloat(cols[6]);
                            g_db.worldLocations.push_back(std::move(e));
                        }
                        break;
                    case Weathers:
                        if (nc >= 6) {
                            WeatherEntry e;
                            e.hash = parseHex32(cols[0]);
                            e.category = toStr(cols[1]);
                            e.name = toStr(cols[2]);
                            e.rain = parseFloat(cols[3]);
                            e.fog = parseFloat(cols[4]);
                            e.waveAmp = parseFloat(cols[5]);
                            g_db.weathers.push_back(std::move(e));
                        }
                        break;
                    case Timecycles:
                        if (nc >= 4) {
                            TimecycleEntry e;
                            e.hash = parseHex32(cols[0]);
                            e.group = toStr(cols[1]);
                            e.name = toStr(cols[2]);
                            e.params = parseInt(cols[3]);
                            g_db.timecycles.push_back(std::move(e));
                        }
                        break;
                    case Explosions:
                        if (nc >= 6) {
                            ExplosionEntry e;
                            e.index = parseInt(cols[0]);
                            e.hash = parseHex32(cols[1]);
                            e.tag = toStr(cols[2]);
                            e.radius = parseFloat(cols[3]);
                            e.damage = parseFloat(cols[4]);
                            e.force = parseFloat(cols[5]);
                            g_db.explosions.push_back(std::move(e));
                        }
                        break;
                    case Radio:
                        if (nc >= 6) {
                            RadioStationEntry e;
                            e.hash = parseHex32(cols[0]);
                            e.onWheel = (parseInt(cols[1]) != 0);
                            e.hidden = (parseInt(cols[2]) != 0);
                            e.trackCount = parseInt(cols[3]);
                            e.displayName = toStr(cols[4]);
                            e.name = toStr(cols[5]);
                            g_db.radioStations.push_back(std::move(e));
                        }
                        break;
                    case Ptfx:
                        if (nc >= 3) {
                            PtfxEffectEntry e;
                            e.asset = toStr(cols[0]);
                            e.effect = toStr(cols[1]);
                            e.loops = parseInt(cols[2]);
                            g_db.ptfxEffects.push_back(std::move(e));
                        }
                        break;
                    case Scenarios:
                        if (nc >= 3) {
                            ScenarioEntry e;
                            e.hash = parseHex32(cols[0]);
                            e.group = toStr(cols[1]);
                            e.name = toStr(cols[2]);
                            if (nc >= 4) e.prop = toStr(cols[3]);
                            g_db.scenarios.push_back(std::move(e));
                        }
                        break;
                    case Crimes:
                        if (nc >= 2) {
                            CrimeEntry e;
                            e.hash = parseHex32(cols[0]);
                            e.name = toStr(cols[1]);
                            g_db.crimes.push_back(std::move(e));
                        }
                        break;
                    default: break;
                }
            }
        }
        p = nl ? (nl + 1) : end;
    }
    g_worldReady.store(true, std::memory_order_release);
}

static void parseArmoryPack(const std::string& dir) {
    std::string raw;
    if (!readWholeFile(dir + "armory.spack", raw)) return;

    g_db.weaponAttachments.reserve(1500);
    g_db.catalogItems.reserve(15000);

    enum Sec { None, WepAttach, CatItems };
    Sec sec = None;
    LineView cols[6];

    const char* p = raw.data();
    const char* end = p + raw.size();
    while (p < end) {
        const char* nl = static_cast<const char*>(std::memchr(p, '\n', static_cast<size_t>(end - p)));
        size_t len = nl ? static_cast<size_t>(nl - p) : static_cast<size_t>(end - p);
        if (len > 0 && p[len - 1] == '\r') --len;

        if (len > 0 && p[0] != '#') {
            if (p[0] == '[') {
                std::string hdr(p, len);
                if (hdr == "[WEAPON_ATTACH]")      sec = WepAttach;
                else if (hdr == "[CATALOG_ITEMS]") sec = CatItems;
                else sec = None;
            } else {
                int nc = splitTabs(p, len, cols, 6);
                if (sec == WepAttach && nc >= 4) {
                    WeaponAttachEntry e;
                    e.weaponHash = parseHex32(cols[0]);
                    e.compHash = parseHex32(cols[1]);
                    e.slot = toStr(cols[2]);
                    e.label = toStr(cols[3]);
                    if (nc >= 5) e.model = toStr(cols[4]);
                    int idx = static_cast<int>(g_db.weaponAttachments.size());
                    g_db.weaponAttachments.push_back(std::move(e));
                    g_db.wepAttachIndex[g_db.weaponAttachments.back().weaponHash].push_back(idx);
                } else if (sec == CatItems && nc >= 4) {
                    CatalogSpItem e;
                    e.hash = parseHex32(cols[0]);
                    e.category = toStr(cols[1]);
                    e.displayName = toStr(cols[2]);
                    e.price = parseInt(cols[3]);
                    g_db.catalogItems.push_back(std::move(e));
                }
            }
        }
        p = nl ? (nl + 1) : end;
    }
    g_armoryReady.store(true, std::memory_order_release);
}

static void parseObjectsPack(const std::string& dir) {
    std::string raw;
    if (!readWholeFile(dir + "objects.spack", raw)) return;

    g_db.objects.reserve(27000);
    g_db.objectHashIndex.reserve(32768);
    std::set<std::string> groupSet;

    LineView cols[10];
    const char* p = raw.data();
    const char* end = p + raw.size();
    while (p < end) {
        const char* nl = static_cast<const char*>(std::memchr(p, '\n', static_cast<size_t>(end - p)));
        size_t len = nl ? static_cast<size_t>(nl - p) : static_cast<size_t>(end - p);
        if (len > 0 && p[len - 1] == '\r') --len;

        if (len > 0 && p[0] != '#' && p[0] != '[') {
            int nc = splitTabs(p, len, cols, 10);
            if (nc >= 10) {
                ObjectPropEntry e;
                e.hash = parseHex32(cols[0]);
                e.group = toStr(cols[1]);
                e.name = toStr(cols[2]);
                e.minX = parseFloat(cols[3]);
                e.minY = parseFloat(cols[4]);
                e.minZ = parseFloat(cols[5]);
                e.maxX = parseFloat(cols[6]);
                e.maxY = parseFloat(cols[7]);
                e.maxZ = parseFloat(cols[8]);
                e.lodDist = parseFloat(cols[9]);
                int idx = static_cast<int>(g_db.objects.size());
                if (!e.group.empty()) groupSet.insert(e.group);
                g_db.objectHashIndex[e.hash] = idx;
                g_db.objects.push_back(std::move(e));
            }
        }
        p = nl ? (nl + 1) : end;
    }

    g_db.objectGroups.reserve(groupSet.size() + 1);
    g_db.objectGroups.push_back("All");
    for (const auto& g : groupSet) g_db.objectGroups.push_back(g);

    g_objectsReady.store(true, std::memory_order_release);
}

[[maybe_unused]] static void parseActorsPack(const std::string& dir) {
    std::string raw;
    if (!readWholeFile(dir + "actors.spack", raw)) return;

    g_db.pedKits.reserve(1100);
    g_db.animDicts.reserve(63000);

    enum Sec { None, Peds, Anims };
    Sec sec = None;
    LineView cols[5];

    const char* p = raw.data();
    const char* end = p + raw.size();
    while (p < end) {
        const char* nl = static_cast<const char*>(std::memchr(p, '\n', static_cast<size_t>(end - p)));
        size_t len = nl ? static_cast<size_t>(nl - p) : static_cast<size_t>(end - p);
        if (len > 0 && p[len - 1] == '\r') --len;

        if (len > 0 && p[0] != '#') {
            if (p[0] == '[') {
                std::string hdr(p, len);
                if (hdr == "[PEDS]")            sec = Peds;
                else if (hdr == "[ANIM_DICTS]") sec = Anims;
                else sec = None;
            } else {
                int nc = splitTabs(p, len, cols, 5);
                if (sec == Peds && nc >= 2) {
                    PedKitEntry e;
                    e.hash = parseHex32(cols[0]);
                    e.name = toStr(cols[1]);
                    if (nc >= 3) e.tags = toStr(cols[2]);
                    g_db.pedKits.push_back(std::move(e));
                } else if (sec == Anims && nc >= 4) {
                    AnimDictEntry e;
                    e.hash = parseHex32(cols[0]);
                    e.folder = toStr(cols[1]);
                    e.name = toStr(cols[2]);
                    e.clipCount = parseInt(cols[3]);
                    g_db.animDicts.push_back(std::move(e));
                }
            }
        }
        p = nl ? (nl + 1) : end;
    }
    g_actorsReady.store(true, std::memory_order_release);
}

static void loaderThreadFn() {
    DWORD t0 = GetTickCount();
    std::string dir = resolveDataDir();
    if (!g_cancel.load(std::memory_order_acquire)) parseWorldPack(dir);
    if (!g_cancel.load(std::memory_order_acquire)) parseArmoryPack(dir);
    if (!g_cancel.load(std::memory_order_acquire)) parseObjectsPack(dir);
    // Note: actors.spack (8.3 MB ped kits / anim dicts) is skipped at boot until wired into a UI tab,
    // saving ~8.3 MB RAM & startup parse time.
    if (g_cancel.load(std::memory_order_acquire)) return;
    DWORD elapsed = GetTickCount() - t0;

    if (!isWorldReady() && !isArmoryReady() && !isObjectsReady()) {
        std::snprintf(g_status, sizeof(g_status), "ShadesData missing (0 .spack packs found)");
    } else {
        std::snprintf(g_status, sizeof(g_status),
            "ShadesData OK (%ums: %zu objs, %zu MLOs, %zu TC, %zu att)",
            static_cast<unsigned>(elapsed),
            g_db.objects.size(),
            g_db.interiors.size(),
            g_db.timecycles.size(),
            g_db.weaponAttachments.size());
    }
    shviLog((std::string("[ShadesData] ") + g_status).c_str());
}

} // namespace

void startAsyncLoad() {
    if (g_started.exchange(true, std::memory_order_acq_rel)) return;
    g_cancel.store(false, std::memory_order_release);
    std::snprintf(g_status, sizeof(g_status), "Loading ShadesData packs...");
    g_loaderThread.t = std::thread(&loaderThreadFn);
}

void shutdown() {
    g_cancel.store(true, std::memory_order_release);
    if (g_loaderThread.t.joinable()) {
        g_loaderThread.t.join();
    }
}

bool isWorldReady()   { return g_worldReady.load(std::memory_order_acquire); }
bool isArmoryReady()  { return g_armoryReady.load(std::memory_order_acquire); }
bool isObjectsReady() { return g_objectsReady.load(std::memory_order_acquire); }
bool isActorsReady()  { return g_actorsReady.load(std::memory_order_acquire); }
bool isAllReady()     { return isWorldReady() && isArmoryReady() && isObjectsReady() && isActorsReady(); }

const char* statusText() { return g_status; }

const std::vector<InteriorEntry>&     interiors()         { static const std::vector<InteriorEntry> kE;     return isWorldReady()   ? g_db.interiors         : kE; }
const std::vector<WorldLocEntry>&     worldLocations()    { static const std::vector<WorldLocEntry> kE;     return isWorldReady()   ? g_db.worldLocations    : kE; }
const std::vector<WeatherEntry>&      weathers()          { static const std::vector<WeatherEntry> kE;      return isWorldReady()   ? g_db.weathers          : kE; }
const std::vector<TimecycleEntry>&    timecycles()        { static const std::vector<TimecycleEntry> kE;    return isWorldReady()   ? g_db.timecycles        : kE; }
const std::vector<ExplosionEntry>&    explosions()        { static const std::vector<ExplosionEntry> kE;    return isWorldReady()   ? g_db.explosions        : kE; }
const std::vector<RadioStationEntry>& radioStations()     { static const std::vector<RadioStationEntry> kE; return isWorldReady()   ? g_db.radioStations     : kE; }
const std::vector<PtfxEffectEntry>&   ptfxEffects()       { static const std::vector<PtfxEffectEntry> kE;   return isWorldReady()   ? g_db.ptfxEffects       : kE; }
const std::vector<ScenarioEntry>&     scenarios()         { static const std::vector<ScenarioEntry> kE;     return isWorldReady()   ? g_db.scenarios         : kE; }
const std::vector<CrimeEntry>&        crimes()            { static const std::vector<CrimeEntry> kE;        return isWorldReady()   ? g_db.crimes            : kE; }
const std::vector<WeaponAttachEntry>& weaponAttachments() { static const std::vector<WeaponAttachEntry> kE; return isArmoryReady()  ? g_db.weaponAttachments : kE; }
const std::vector<CatalogSpItem>&     catalogItems()      { static const std::vector<CatalogSpItem> kE;     return isArmoryReady()  ? g_db.catalogItems      : kE; }
const std::vector<ObjectPropEntry>&   objects()           { static const std::vector<ObjectPropEntry> kE;   return isObjectsReady() ? g_db.objects           : kE; }
const std::vector<std::string>&       objectGroups()      { static const std::vector<std::string> kE;       return isObjectsReady() ? g_db.objectGroups      : kE; }
const std::vector<PedKitEntry>&       pedKits()           { static const std::vector<PedKitEntry> kE;       return isActorsReady()  ? g_db.pedKits           : kE; }
const std::vector<AnimDictEntry>&     animDicts()         { static const std::vector<AnimDictEntry> kE;     return isActorsReady()  ? g_db.animDicts         : kE; }

const ObjectPropEntry* findObjectByHash(uint32_t hash) {
    if (!isObjectsReady()) return nullptr;
    auto it = g_db.objectHashIndex.find(hash);
    if (it == g_db.objectHashIndex.end()) return nullptr;
    return &g_db.objects[static_cast<size_t>(it->second)];
}

void getAttachmentsForWeapon(uint32_t weaponHash, std::vector<const WeaponAttachEntry*>& out) {
    out.clear();
    if (!isArmoryReady()) return;
    auto it = g_db.wepAttachIndex.find(weaponHash);
    if (it == g_db.wepAttachIndex.end()) return;
    out.reserve(it->second.size());
    for (int idx : it->second) {
        out.push_back(&g_db.weaponAttachments[static_cast<size_t>(idx)]);
    }
}

void searchObjects(const char* query, const char* groupFilter, std::vector<int>& outIndices, int maxResults) {
    outIndices.clear();
    if (!isObjectsReady() || maxResults <= 0) return;
    std::string q = toLowerCopy(query);
    bool useGroup = (groupFilter && groupFilter[0] && std::strcmp(groupFilter, "All") != 0);
    for (int i = 0; i < static_cast<int>(g_db.objects.size()); ++i) {
        const auto& o = g_db.objects[static_cast<size_t>(i)];
        if (useGroup && o.group != groupFilter) continue;
        if (!q.empty() && !ciContainsStr(o.name, q) && !ciContainsStr(o.group, q)) continue;
        outIndices.push_back(i);
        if (static_cast<int>(outIndices.size()) >= maxResults) break;
    }
}

void searchInteriors(const char* query, std::vector<int>& outIndices, int maxResults) {
    outIndices.clear();
    if (!isWorldReady() || maxResults <= 0) return;
    std::string q = toLowerCopy(query);
    for (int i = 0; i < static_cast<int>(g_db.interiors.size()); ++i) {
        const auto& e = g_db.interiors[static_cast<size_t>(i)];
        if (!q.empty() && !ciContainsStr(e.displayName, q) && !ciContainsStr(e.name, q) && !ciContainsStr(e.group, q)) continue;
        outIndices.push_back(i);
        if (static_cast<int>(outIndices.size()) >= maxResults) break;
    }
}

void searchTimecycles(const char* query, std::vector<int>& outIndices, int maxResults) {
    outIndices.clear();
    if (!isWorldReady() || maxResults <= 0) return;
    std::string q = toLowerCopy(query);
    for (int i = 0; i < static_cast<int>(g_db.timecycles.size()); ++i) {
        const auto& e = g_db.timecycles[static_cast<size_t>(i)];
        if (!q.empty() && !ciContainsStr(e.name, q) && !ciContainsStr(e.group, q)) continue;
        outIndices.push_back(i);
        if (static_cast<int>(outIndices.size()) >= maxResults) break;
    }
}

void searchAnimDicts(const char* query, std::vector<int>& outIndices, int maxResults) {
    outIndices.clear();
    if (!isActorsReady() || maxResults <= 0) return;
    std::string q = toLowerCopy(query);
    for (int i = 0; i < static_cast<int>(g_db.animDicts.size()); ++i) {
        const auto& e = g_db.animDicts[static_cast<size_t>(i)];
        if (!q.empty() && !ciContainsStr(e.name, q) && !ciContainsStr(e.folder, q)) continue;
        outIndices.push_back(i);
        if (static_cast<int>(outIndices.size()) >= maxResults) break;
    }
}

void searchScenarios(const char* query, std::vector<int>& outIndices, int maxResults) {
    outIndices.clear();
    if (!isWorldReady() || maxResults <= 0) return;
    std::string q = toLowerCopy(query);
    for (int i = 0; i < static_cast<int>(g_db.scenarios.size()); ++i) {
        const auto& e = g_db.scenarios[static_cast<size_t>(i)];
        if (!q.empty() && !ciContainsStr(e.name, q) && !ciContainsStr(e.group, q) && !ciContainsStr(e.prop, q)) continue;
        outIndices.push_back(i);
        if (static_cast<int>(outIndices.size()) >= maxResults) break;
    }
}

} // namespace shades::sdata
