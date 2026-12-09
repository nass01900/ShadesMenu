#include "data/action_names.h"

namespace shades {

namespace {
constexpr const char* kActionNames[] = {
#include "data/action_names.inc"
};
}

// If this fires, the ActionId enum changed: re-run tools/gen_action_names.py (build.ps1 does it automatically).
static_assert(sizeof(kActionNames) / sizeof(kActionNames[0]) == static_cast<size_t>(ActionId::UnloadScriptHook) + 1,
              "action_names.inc is out of date with the ActionId enum");

const char* actionName(ActionId id) {
    const size_t i = static_cast<size_t>(id);
    return (i < sizeof(kActionNames) / sizeof(kActionNames[0])) ? kActionNames[i] : "?";
}

} // namespace shades
