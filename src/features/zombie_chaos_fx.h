#pragma once

// Real GTA VI TV-Arena Zombie Horde, Hidden Sky Arena IMAP streaming & Chaos Mode subsystem.

#include "state.h"
#include "natives.h"

namespace shades::features::zombie_chaos {

void startArenaStreamWarp(shvi::Entity moveEnt, shvi::Vec3 pos);
void cancelArenaStreamGuard();
void clearAllSpawnedZombies();
void tick(ShadesState& s, HudSnapshot& snap, shvi::Ped player, shvi::Vehicle veh, shvi::Entity moveEnt,
          shvi::Vec3 pPos, float ft, float simTime,
          const ShviGuid* pedBuf, int pedN, const ShviGuid* vehBuf, int vehN);
bool handleAction(ActionId act, ShadesState& s, shvi::Ped player, shvi::Vehicle veh, shvi::Entity moveEnt,
                  shvi::Vec3 pPos, shvi::Vec3 fwd, float simTime,
                  const ShviGuid* vehBuf, int vehN);
void shutdown();

} // namespace shades::features::zombie_chaos
