#pragma once

// Shared global state ownership and ShadesMenu.ini persistence helpers.

namespace shades {

// Consumes pending async config save request (called on main script thread / shutdown).
void pollPendingConfigSave();

} // namespace shades
