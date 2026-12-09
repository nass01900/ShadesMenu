#pragma once
// Side content the game runs as its own scripts (random encounters, strangers, robberies,
// gang hideouts, drug stash tips, activities, side jobs). Generated from rage.tools vi-data.
#include <cstdint>

namespace shades::data {

struct WorldScript {
    uint8_t     cat;     // index into kWorldScriptCats
    const char* title;   // readable name
    const char* name;    // game script name
    uint32_t    hash;    // joaat(name)
};

inline constexpr const char* kWorldScriptCats[] = {
    "Random Encounters",
    "Strangers & Oddballs",
    "Robberies",
    "Gang Hideouts",
    "Drug Stash Tips",
    "Activities & Minigames",
    "Side Jobs & Contacts",
};
inline constexpr int kWorldScriptCatCount = static_cast<int>(sizeof(kWorldScriptCats) / sizeof(kWorldScriptCats[0]));

extern const WorldScript kWorldScripts[];
extern const int         kWorldScriptCount;

} // namespace shades::data
