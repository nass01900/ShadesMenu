#include "data/catalog_loader.h"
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
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <set>
#include <thread>
#include <unordered_map>

namespace shades::catalog {

namespace {

struct CatalogDb {
    std::unordered_map<uint64_t, PedCatalogEntry> pedMap;
    std::unordered_map<uint64_t, std::string>     vehMap;
    std::unordered_map<uint32_t, std::string>     wepMap;

    std::vector<WeaponCatalogEntry>   weapons;
    std::vector<OutfitCatalogEntry>   outfits;
    std::vector<AnimCatalogEntry>     animations;
    std::vector<WardrobeItemEntry>    wardrobeItems;
    std::vector<TattooItemEntry>      tattoos;
    std::vector<MissionCatalogEntry>  missions;
    std::vector<StatCatalogEntry>     stats;
    std::vector<BodyMorphEntry>       bodyMorphs;
    std::vector<InventoryItemEntry>   inventoryItems;
    std::vector<LocationCatalogEntry> locations;

    std::vector<std::string> wardrobeSlots;
    std::vector<std::string> tattooZones;
    std::vector<std::string> missionChapters;
    std::vector<std::string> inventoryCategories;
    std::vector<std::string> statCategories;
    std::vector<std::string> locationCategories;
    std::vector<std::string> animCategories;
};

struct SafeCatalogThread {
    std::thread t;
    ~SafeCatalogThread() {
        if (t.joinable()) t.detach();
    }
};

static CatalogDb         g_db;
static std::atomic<bool> g_started{ false };
static std::atomic<bool> g_loaded{ false };
static std::atomic<bool> g_cancel{ false };
static SafeCatalogThread g_loaderThread;
static char              g_status[128] = "Catalog pending...";

// Minimal, zero-dependency, fast recursive-descent JSON reader
class JsonReader {
public:
    JsonReader(const char* data, size_t len) : p_(data), end_(data + len) {}

    void skipWs() {
        while (p_ < end_ && (*p_ == ' ' || *p_ == '\t' || *p_ == '\r' || *p_ == '\n')) ++p_;
    }

    char peek() {
        skipWs();
        return (p_ < end_) ? *p_ : '\0';
    }

    bool consume(char ch) {
        skipWs();
        if (p_ < end_ && *p_ == ch) { ++p_; return true; }
        return false;
    }

    bool readString(std::string& out) {
        out.clear();
        if (!consume('"')) return false;
        while (p_ < end_) {
            char c = *p_++;
            if (c == '"') return true;
            if (c == '\\' && p_ < end_) {
                char esc = *p_++;
                switch (esc) {
                    case '"':  out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/':  out.push_back('/'); break;
                    case 'n':  out.push_back('\n'); break;
                    case 'r':  out.push_back('\r'); break;
                    case 't':  out.push_back('\t'); break;
                    case 'u': {
                        // Skip 4 hex digits safely, append '?' for non-ASCII or ASCII char
                        if (p_ + 4 <= end_) {
                            char hex[5]{ p_[0], p_[1], p_[2], p_[3], 0 };
                            unsigned long cp = std::strtoul(hex, nullptr, 16);
                            p_ += 4;
                            if (cp < 0x80) out.push_back(static_cast<char>(cp));
                            else if (cp == 0x2019 || cp == 0x2018) out.push_back('\'');
                            else if (cp == 0x2013 || cp == 0x2014) out.push_back('-');
                            else out.push_back(' ');
                        }
                        break;
                    }
                    default: out.push_back(esc); break;
                }
            } else {
                out.push_back(c);
            }
        }
        return false;
    }

    bool readDouble(double& out) {
        skipWs();
        if (p_ >= end_) return false;
        char* next = nullptr;
        out = std::strtod(p_, &next);
        if (next == p_) return false;
        p_ = next;
        return true;
    }

    bool readBool(bool& out) {
        skipWs();
        if (p_ + 4 <= end_ && std::memcmp(p_, "true", 4) == 0) { p_ += 4; out = true; return true; }
        if (p_ + 5 <= end_ && std::memcmp(p_, "false", 5) == 0) { p_ += 5; out = false; return true; }
        return false;
    }

    void skipValue(int depth = 0) {
        if (depth >= 64) {
            if (p_ < end_) ++p_;
            return;
        }
        char c = peek();
        if (c == '\0') return;
        const char* before = p_;
        if (c == '"') {
            std::string dummy;
            readString(dummy);
        } else if (c == '{') {
            consume('{');
            if (consume('}')) return;
            while (p_ < end_) {
                const char* iterStart = p_;
                std::string k;
                if (!readString(k)) break;
                consume(':');
                skipValue(depth + 1);
                if (!consume(',')) break;
                if (p_ == iterStart) { ++p_; break; }
            }
            consume('}');
        } else if (c == '[') {
            consume('[');
            if (consume(']')) return;
            while (p_ < end_) {
                const char* iterStart = p_;
                skipValue(depth + 1);
                if (!consume(',')) break;
                if (p_ == iterStart) { ++p_; break; }
            }
            consume(']');
        } else {
            while (p_ < end_ && *p_ != ',' && *p_ != '}' && *p_ != ']' &&
                   *p_ != ' ' && *p_ != '\t' && *p_ != '\r' && *p_ != '\n') {
                ++p_;
            }
            // Guarantee forward progress on unexpected closing delimiter so outer array loops never spin forever
            if (p_ == before && p_ < end_) ++p_;
        }
    }

    bool eof() const { return p_ >= end_; }

private:
    const char* p_;
    const char* end_;
};

static uint64_t parseHex64(const std::string& s) {
    if (s.empty()) return 0ULL;
    return std::strtoull(s.c_str(), nullptr, 0);
}

static uint32_t parseHex32(const std::string& s) {
    if (s.empty()) return 0u;
    return static_cast<uint32_t>(std::strtoull(s.c_str(), nullptr, 0));
}

static std::string findCatalogPath() {
    HMODULE hm = nullptr;
    if (GetModuleHandleExA(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCSTR>(&findCatalogPath), &hm) && hm)
    {
        char modPath[MAX_PATH]{};
        if (GetModuleFileNameA(hm, modPath, MAX_PATH) > 0) {
            std::string dir(modPath);
            size_t slash = dir.find_last_of("\\/");
            if (slash != std::string::npos) {
                dir.resize(slash + 1);
                std::string cand = dir + "ShadesCatalog.json";
                if (GetFileAttributesA(cand.c_str()) != INVALID_FILE_ATTRIBUTES) return cand;
                std::string cand2 = dir + "names.json";
                if (GetFileAttributesA(cand2.c_str()) != INVALID_FILE_ATTRIBUTES) return cand2;
            }
        }
    }
    const char* fallbacks[] = {
        "scripts\\ShadesCatalog.json",
        "ShadesCatalog.json"
    };
    for (const char* f : fallbacks) {
        if (GetFileAttributesA(f) != INVALID_FILE_ATTRIBUTES) return f;
    }
    return {};
}

static void parseCatalogBuffer(const std::string& buf, CatalogDb& db) {
    JsonReader r(buf.data(), buf.size());
    if (!r.consume('{')) return;

    std::string topKey;
    while (!r.eof()) {
        if (r.consume('}')) break;
        if (!r.readString(topKey)) break;
        if (!r.consume(':')) break;

        if (topKey == "peds" && r.consume('{')) {
            db.pedMap.reserve(2800);
            std::string hKey, fld, val;
            while (!r.eof()) {
                if (r.consume('}')) break;
                if (!r.readString(hKey)) break;
                r.consume(':');
                PedCatalogEntry e{};
                e.hash64 = parseHex64(hKey);
                if (r.consume('{')) {
                    while (!r.eof()) {
                        if (r.consume('}')) break;
                        if (!r.readString(fld)) break;
                        r.consume(':');
                        if (fld == "name") r.readString(e.name);
                        else if (fld == "model") r.readString(e.model);
                        else if (fld == "category") r.readString(e.category);
                        else r.skipValue();
                        r.consume(',');
                    }
                } else {
                    r.skipValue();
                }
                if (e.hash64 != 0 && !e.name.empty()) db.pedMap[e.hash64] = std::move(e);
                r.consume(',');
            }
        } else if (topKey == "vehicles" && r.consume('{')) {
            db.vehMap.reserve(400);
            std::string hKey, name;
            while (!r.eof()) {
                if (r.consume('}')) break;
                if (!r.readString(hKey)) break;
                r.consume(':');
                if (r.readString(name)) {
                    uint64_t h = parseHex64(hKey);
                    if (h != 0 && !name.empty()) db.vehMap[h] = std::move(name);
                } else {
                    r.skipValue();
                }
                r.consume(',');
            }
        } else if (topKey == "weapons" && r.consume('{')) {
            db.weapons.reserve(160);
            std::string hKey, name;
            while (!r.eof()) {
                if (r.consume('}')) break;
                if (!r.readString(hKey)) break;
                r.consume(':');
                if (r.readString(name)) {
                    uint32_t h = parseHex32(hKey);
                    if (h != 0 && !name.empty()) {
                        db.wepMap[h] = name;
                        db.weapons.push_back(WeaponCatalogEntry{ h, std::move(name) });
                    }
                } else {
                    r.skipValue();
                }
                r.consume(',');
            }
        } else if (topKey == "outfits" && r.consume('{')) {
            db.outfits.reserve(400);
            std::string hKey, fld, gs;
            while (!r.eof()) {
                if (r.consume('}')) break;
                if (!r.readString(hKey)) break;
                r.consume(':');
                OutfitCatalogEntry e{};
                e.hash = parseHex32(hKey);
                if (r.consume('{')) {
                    while (!r.eof()) {
                        if (r.consume('}')) break;
                        if (!r.readString(fld)) break;
                        r.consume(':');
                        if (fld == "name") r.readString(e.name);
                        else if (fld == "gender") { r.readString(gs); e.gender = gs.empty() ? 'U' : gs[0]; }
                        else r.skipValue();
                        r.consume(',');
                    }
                } else {
                    r.skipValue();
                }
                if (e.hash != 0 && !e.name.empty()) db.outfits.push_back(std::move(e));
                r.consume(',');
            }
        } else if (topKey == "animations" && r.consume('[')) {
            db.animations.reserve(128);
            std::string fld, s;
            while (!r.eof()) {
                if (r.consume(']')) break;
                if (r.consume('{')) {
                    AnimCatalogEntry e{};
                    while (!r.eof()) {
                        if (r.consume('}')) break;
                        if (!r.readString(fld)) break;
                        r.consume(':');
                        if (fld == "category") r.readString(e.category);
                        else if (fld == "name") r.readString(e.name);
                        else if (fld == "dict_hash") { r.readString(s); e.dictHash = parseHex32(s); }
                        else if (fld == "clip_hash") { r.readString(s); e.clipHash = parseHex32(s); }
                        else if (fld == "looped") r.readBool(e.looped);
                        else if (fld == "upper_body") r.readBool(e.upperBody);
                        else r.skipValue();
                        r.consume(',');
                    }
                    if (!e.name.empty() && e.dictHash != 0) db.animations.push_back(std::move(e));
                } else {
                    r.skipValue();
                }
                r.consume(',');
            }
        } else if (topKey == "wardrobe_items" && r.consume('[')) {
            db.wardrobeItems.reserve(10200);
            std::string fld, s;
            while (!r.eof()) {
                if (r.consume(']')) break;
                if (r.consume('{')) {
                    WardrobeItemEntry e{};
                    while (!r.eof()) {
                        if (r.consume('}')) break;
                        if (!r.readString(fld)) break;
                        r.consume(':');
                        if (fld == "slot") r.readString(e.slot);
                        else if (fld == "name") r.readString(e.name);
                        else if (fld == "item_hash") { r.readString(s); e.itemHash = parseHex32(s); }
                        else if (fld == "cat_hash") { r.readString(s); e.catHash = parseHex32(s); }
                        else if (fld == "gender") { r.readString(s); e.gender = s.empty() ? 'U' : s[0]; }
                        else if (fld == "grooming") r.readBool(e.grooming);
                        else r.skipValue();
                        r.consume(',');
                    }
                    if (e.itemHash != 0 && !e.name.empty()) db.wardrobeItems.push_back(std::move(e));
                } else {
                    r.skipValue();
                }
                r.consume(',');
            }
        } else if (topKey == "tattoos" && r.consume('[')) {
            db.tattoos.reserve(1500);
            std::string fld, s;
            while (!r.eof()) {
                if (r.consume(']')) break;
                if (r.consume('{')) {
                    TattooItemEntry e{};
                    while (!r.eof()) {
                        if (r.consume('}')) break;
                        if (!r.readString(fld)) break;
                        r.consume(':');
                        if (fld == "zone") r.readString(e.zone);
                        else if (fld == "slot") r.readString(e.slot);
                        else if (fld == "name") r.readString(e.name);
                        else if (fld == "item_hash") { r.readString(s); e.itemHash = parseHex32(s); }
                        else if (fld == "cat_hash") { r.readString(s); e.catHash = parseHex32(s); }
                        else if (fld == "gender") { r.readString(s); e.gender = s.empty() ? 'U' : s[0]; }
                        else r.skipValue();
                        r.consume(',');
                    }
                    if (e.itemHash != 0 && !e.name.empty()) db.tattoos.push_back(std::move(e));
                } else {
                    r.skipValue();
                }
                r.consume(',');
            }
        } else if (topKey == "missions" && r.consume('[')) {
            db.missions.reserve(160);
            std::string fld, s;
            while (!r.eof()) {
                if (r.consume(']')) break;
                if (r.consume('{')) {
                    MissionCatalogEntry e{};
                    while (!r.eof()) {
                        if (r.consume('}')) break;
                        if (!r.readString(fld)) break;
                        r.consume(':');
                        if (fld == "chapter") r.readString(e.chapter);
                        else if (fld == "name") r.readString(e.name);
                        else if (fld == "description") r.readString(e.description);
                        else if (fld == "mission_id") r.readString(e.missionId);
                        else if (fld == "script_hash") { r.readString(s); e.scriptHash = parseHex32(s); }
                        else r.skipValue();
                        r.consume(',');
                    }
                    if (e.scriptHash != 0 && !e.name.empty()) db.missions.push_back(std::move(e));
                } else {
                    r.skipValue();
                }
                r.consume(',');
            }
        } else if (topKey == "stats" && r.consume('{')) {
            db.stats.reserve(240);
            std::string hKey, fld;
            while (!r.eof()) {
                if (r.consume('}')) break;
                if (!r.readString(hKey)) break;
                r.consume(':');
                StatCatalogEntry e{};
                e.hash = parseHex32(hKey);
                if (r.consume('{')) {
                    while (!r.eof()) {
                        if (r.consume('}')) break;
                        if (!r.readString(fld)) break;
                        r.consume(':');
                        if (fld == "name") r.readString(e.name);
                        else if (fld == "category") r.readString(e.category);
                        else r.skipValue();
                        r.consume(',');
                    }
                } else {
                    r.skipValue();
                }
                if (e.hash != 0 && !e.name.empty()) db.stats.push_back(std::move(e));
                r.consume(',');
            }
        } else if (topKey == "body_morphs" && r.consume('[')) {
            db.bodyMorphs.reserve(32);
            std::string fld, s;
            double dv = 0.0;
            while (!r.eof()) {
                if (r.consume(']')) break;
                if (r.consume('{')) {
                    BodyMorphEntry e{};
                    while (!r.eof()) {
                        if (r.consume('}')) break;
                        if (!r.readString(fld)) break;
                        r.consume(':');
                        if (fld == "region") r.readString(e.region);
                        else if (fld == "name") r.readString(e.name);
                        else if (fld == "expr_hash") { r.readString(s); e.exprHash = parseHex32(s); }
                        else if (fld == "min") { if (r.readDouble(dv)) e.minVal = static_cast<float>(dv); }
                        else if (fld == "max") { if (r.readDouble(dv)) e.maxVal = static_cast<float>(dv); }
                        else r.skipValue();
                        r.consume(',');
                    }
                    if (e.exprHash != 0 && !e.name.empty()) db.bodyMorphs.push_back(std::move(e));
                } else {
                    r.skipValue();
                }
                r.consume(',');
            }
        } else if (topKey == "items" && r.consume('[')) {
            db.inventoryItems.reserve(260);
            std::string fld, s;
            double dv = 1.0;
            while (!r.eof()) {
                if (r.consume(']')) break;
                if (r.consume('{')) {
                    InventoryItemEntry e{};
                    while (!r.eof()) {
                        if (r.consume('}')) break;
                        if (!r.readString(fld)) break;
                        r.consume(':');
                        if (fld == "category") r.readString(e.category);
                        else if (fld == "name") r.readString(e.name);
                        else if (fld == "desc") r.readString(e.desc);
                        else if (fld == "hash") { r.readString(s); e.hash = parseHex32(s); }
                        else if (fld == "default_qty") { if (r.readDouble(dv)) e.defaultQty = static_cast<int>(dv); }
                        else r.skipValue();
                        r.consume(',');
                    }
                    if (e.hash != 0 && !e.name.empty()) db.inventoryItems.push_back(std::move(e));
                } else {
                    r.skipValue();
                }
                r.consume(',');
            }
        } else if (topKey == "locations" && r.consume('[')) {
            db.locations.reserve(160);
            std::string fld;
            double dv = 0.0;
            while (!r.eof()) {
                if (r.consume(']')) break;
                if (r.consume('{')) {
                    LocationCatalogEntry e{};
                    while (!r.eof()) {
                        if (r.consume('}')) break;
                        if (!r.readString(fld)) break;
                        r.consume(':');
                        if (fld == "category") r.readString(e.category);
                        else if (fld == "name") r.readString(e.name);
                        else if (fld == "desc") r.readString(e.desc);
                        else if (fld == "x") { if (r.readDouble(dv)) e.x = static_cast<float>(dv); }
                        else if (fld == "y") { if (r.readDouble(dv)) e.y = static_cast<float>(dv); }
                        else if (fld == "z") { if (r.readDouble(dv)) e.z = static_cast<float>(dv); }
                        else r.skipValue();
                        r.consume(',');
                    }
                    if (!e.name.empty()) db.locations.push_back(std::move(e));
                } else {
                    r.skipValue();
                }
                r.consume(',');
            }
        } else {
            r.skipValue();
        }
        r.consume(',');
    }

    // Sort weapons, outfits, stats by name for tidy UI browsing
    std::sort(db.weapons.begin(), db.weapons.end(),
        [](const WeaponCatalogEntry& a, const WeaponCatalogEntry& b) { return a.name < b.name; });
    std::sort(db.outfits.begin(), db.outfits.end(),
        [](const OutfitCatalogEntry& a, const OutfitCatalogEntry& b) { return a.name < b.name; });
    std::sort(db.stats.begin(), db.stats.end(),
        [](const StatCatalogEntry& a, const StatCatalogEntry& b) { return a.name < b.name; });

    // Build distinct sorted category lists
    auto collectUnique = [](const auto& vec, auto getter, std::vector<std::string>& out, bool addAll) {
        std::set<std::string> uniq;
        for (const auto& item : vec) {
            const std::string& s = getter(item);
            if (!s.empty()) uniq.insert(s);
        }
        out.clear();
        if (addAll) out.push_back("All");
        for (const auto& s : uniq) out.push_back(s);
    };

    collectUnique(db.wardrobeItems,  [](const WardrobeItemEntry& x)    -> const std::string& { return x.slot; },     db.wardrobeSlots,       false);
    collectUnique(db.tattoos,        [](const TattooItemEntry& x)      -> const std::string& { return x.zone; },     db.tattooZones,         false);
    collectUnique(db.missions,       [](const MissionCatalogEntry& x)  -> const std::string& { return x.chapter; },  db.missionChapters,     true);
    collectUnique(db.inventoryItems, [](const InventoryItemEntry& x)   -> const std::string& { return x.category; }, db.inventoryCategories, true);
    collectUnique(db.stats,          [](const StatCatalogEntry& x)     -> const std::string& { return x.category; }, db.statCategories,      true);
    collectUnique(db.locations,      [](const LocationCatalogEntry& x) -> const std::string& { return x.category; }, db.locationCategories,  true);
    collectUnique(db.animations,     [](const AnimCatalogEntry& x)     -> const std::string& { return x.category; }, db.animCategories,      true);
}

static void loaderWorker() {
    std::string path = findCatalogPath();
    if (path.empty()) {
        std::snprintf(g_status, sizeof(g_status), "ShadesCatalog.json not found in scripts\\");
        shviLog("[ShadesMenu] Catalog: ShadesCatalog.json not found next to ShadesMenu.asi.");
        return;
    }

    std::ifstream ifs(path, std::ios::binary | std::ios::ate);
    if (!ifs.is_open()) {
        std::snprintf(g_status, sizeof(g_status), "Failed to open ShadesCatalog.json");
        return;
    }
    const std::streamsize sz = ifs.tellg();
    if (sz <= 0 || sz > 32 * 1024 * 1024) {
        std::snprintf(g_status, sizeof(g_status), "Invalid ShadesCatalog.json size");
        return;
    }
    ifs.seekg(0, std::ios::beg);
    std::string buf(static_cast<size_t>(sz), '\0');
    if (!ifs.read(buf.data(), sz)) {
        std::snprintf(g_status, sizeof(g_status), "Read error on ShadesCatalog.json");
        return;
    }

    if (g_cancel.load(std::memory_order_acquire)) return;
    parseCatalogBuffer(buf, g_db);
    if (g_cancel.load(std::memory_order_acquire)) return;

    std::snprintf(g_status, sizeof(g_status),
        "Loaded (%zu peds, %zu vehs, %zu weps, %zu wardrobe, %zu tattoos, %zu missions)",
        g_db.pedMap.size(), g_db.vehMap.size(), g_db.weapons.size(),
        g_db.wardrobeItems.size(), g_db.tattoos.size(), g_db.missions.size());
    char logLine[256]{};
    std::snprintf(logLine, sizeof(logLine), "[ShadesMenu] Catalog: %s", g_status);
    shviLog(logLine);

    g_loaded.store(true, std::memory_order_release);
}

} // namespace

void startAsyncLoad() {
    bool expected = false;
    if (!g_started.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) return;
    g_cancel.store(false, std::memory_order_release);
    std::snprintf(g_status, sizeof(g_status), "Loading ShadesCatalog.json...");
    g_loaderThread.t = std::thread(loaderWorker);
}

void shutdown() {
    g_cancel.store(true, std::memory_order_release);
    if (g_loaderThread.t.joinable()) {
        g_loaderThread.t.join();
    }
}

bool isLoaded() {
    return g_loaded.load(std::memory_order_acquire);
}

const char* statusText() {
    return g_status;
}

const char* findPedName(uint64_t hash64) {
    if (!isLoaded()) return nullptr;
    auto it = g_db.pedMap.find(hash64);
    return (it != g_db.pedMap.end()) ? it->second.name.c_str() : nullptr;
}

const char* findPedCategory(uint64_t hash64) {
    if (!isLoaded()) return nullptr;
    auto it = g_db.pedMap.find(hash64);
    return (it != g_db.pedMap.end()) ? it->second.category.c_str() : nullptr;
}

const char* findVehicleName(uint64_t hash64) {
    if (!isLoaded()) return nullptr;
    auto it = g_db.vehMap.find(hash64);
    return (it != g_db.vehMap.end()) ? it->second.c_str() : nullptr;
}

const char* findWeaponName(uint32_t hash32) {
    if (!isLoaded()) return nullptr;
    auto it = g_db.wepMap.find(hash32);
    return (it != g_db.wepMap.end()) ? it->second.c_str() : nullptr;
}

const std::vector<WeaponCatalogEntry>& weapons() {
    static const std::vector<WeaponCatalogEntry> empty;
    return isLoaded() ? g_db.weapons : empty;
}

const std::vector<OutfitCatalogEntry>& outfits() {
    static const std::vector<OutfitCatalogEntry> empty;
    return isLoaded() ? g_db.outfits : empty;
}

const std::vector<AnimCatalogEntry>& animations() {
    static const std::vector<AnimCatalogEntry> empty;
    return isLoaded() ? g_db.animations : empty;
}

const std::vector<WardrobeItemEntry>& wardrobeItems() {
    static const std::vector<WardrobeItemEntry> empty;
    return isLoaded() ? g_db.wardrobeItems : empty;
}

const std::vector<TattooItemEntry>& tattoos() {
    static const std::vector<TattooItemEntry> empty;
    return isLoaded() ? g_db.tattoos : empty;
}

const std::vector<MissionCatalogEntry>& missions() {
    static const std::vector<MissionCatalogEntry> empty;
    return isLoaded() ? g_db.missions : empty;
}

const std::vector<StatCatalogEntry>& stats() {
    static const std::vector<StatCatalogEntry> empty;
    return isLoaded() ? g_db.stats : empty;
}

const std::vector<BodyMorphEntry>& bodyMorphs() {
    static const std::vector<BodyMorphEntry> empty;
    return isLoaded() ? g_db.bodyMorphs : empty;
}

const std::vector<InventoryItemEntry>& inventoryItems() {
    static const std::vector<InventoryItemEntry> empty;
    return isLoaded() ? g_db.inventoryItems : empty;
}

const std::vector<LocationCatalogEntry>& locations() {
    static const std::vector<LocationCatalogEntry> empty;
    return isLoaded() ? g_db.locations : empty;
}

const std::vector<std::string>& wardrobeSlots() {
    static const std::vector<std::string> empty;
    return isLoaded() ? g_db.wardrobeSlots : empty;
}

const std::vector<std::string>& tattooZones() {
    static const std::vector<std::string> empty;
    return isLoaded() ? g_db.tattooZones : empty;
}

const std::vector<std::string>& missionChapters() {
    static const std::vector<std::string> empty;
    return isLoaded() ? g_db.missionChapters : empty;
}

const std::vector<std::string>& inventoryCategories() {
    static const std::vector<std::string> empty;
    return isLoaded() ? g_db.inventoryCategories : empty;
}

const std::vector<std::string>& statCategories() {
    static const std::vector<std::string> empty;
    return isLoaded() ? g_db.statCategories : empty;
}

const std::vector<std::string>& locationCategories() {
    static const std::vector<std::string> empty;
    return isLoaded() ? g_db.locationCategories : empty;
}

const std::vector<std::string>& animCategories() {
    static const std::vector<std::string> empty;
    return isLoaded() ? g_db.animCategories : empty;
}

} // namespace shades::catalog
