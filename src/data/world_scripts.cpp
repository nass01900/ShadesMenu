#include "data/world_scripts.h"

namespace shades::data {

const WorldScript kWorldScripts[] = {
#include "data/world_scripts.inc"
};

const int kWorldScriptCount = static_cast<int>(sizeof(kWorldScripts) / sizeof(kWorldScripts[0]));

} // namespace shades::data
