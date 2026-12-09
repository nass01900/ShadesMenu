#pragma once

// Narrow script-thread bridge between the Sequencer and the Scene Editor (implemented in scene_creator_fx.cpp).
// Script thread only. Rotations are in DEGREES (pitch, roll, yaw) like the scene editor's staged values.

#include <cstdint>

namespace shades::features::scene_creator::seqbridge {

struct ItemInfo {
    int      uid = 0;
    int      kind = -1;          // 0=Veh 1=NPC 2=Animal 3=Prop 4=FX
    bool     live = false;       // has a live game entity
    bool     attached = false;   // child of another scene item (transform tracks skip these)
    bool     pending = false;    // still spawning
    bool     visible = true;     // the item's own visibility flag
    float    pos[3]{};
    float    rot[3]{};           // degrees
    float    scale[2]{ 1.0f, 1.0f };   // width/depth (XY), height (Z)
    char     label[48]{};
};

bool getItem(int uid, ItemInfo& out);
// Fills `out` with up to `max` scene items in Outliner order (no per-item natives except DOES_ENTITY_EXIST).
// Returns the number written.
int  listItems(ItemInfo* out, int max);
// Moves an item (and its live entity) without touching undo history. Returns false if not movable.
bool setItemTransform(int uid, const float pos[3], const float rotDeg[3]);
// Resizes an item through the scene editor's applyItemScale (0.2x .. 5x). Refuses FX, shattered frags and
// vehicles with someone inside (a resized occupied vehicle crashes the game). Returns false if refused.
bool setItemScale(int uid, float scaleXY, float scaleZ);
// Shows / hides an item's entity (and stores it on the item like the Details toggle). False if not possible.
bool setItemVisible(int uid, bool visible);
int  selectedUid();

// Current studio / gameplay view (degrees). Returns false if unavailable.
bool getView(float pos[3], float rotDeg[3], float& fovDeg);
// Keeps the hidden player + world streaming focus on the sequencer camera.
void followCamera(const float pos[3]);
// Puts the free (studio) camera at a pose — used for the studio-cam fallback and when piloting.
void setFreeCam(const float pos[3], float pitchDeg, float yawDeg, bool instant);

void fireEvent(int type);
void setClock(int hour, int minute);
// Plays a clip on an NPC / animal item. Returns 1 = started, 0 = dictionary still loading (call again), -1 = failed.
int  playActorClip(int uid, const char* dict, const char* clip, bool loop, float startPhase);
// Re-applies the actor's own scene animation / role after the sequencer drove it.
void restoreActorAnim(int uid);

} // namespace shades::features::scene_creator::seqbridge
