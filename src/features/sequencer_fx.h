#pragma once

// Cinematic Sequencer (BETA) — UE5-style tracks / keys / sections driving a script camera and scene items.
//
// Threading:
//   * All sequence data lives behind sequencer::Guard (a try-lock that can never deadlock the game: a holder
//     that was aborted by the Crash Shield is detected and the lock is reclaimed).
//   * The UI (render thread) edits data and the transport directly while holding a Guard.
//   * Everything that needs a native (camera, entities, anims, clock) runs in tick() on the script thread,
//     and natives are NEVER called while the Guard is held.
//   * Work the UI needs natives for (key from the current view, key the selected actor, pilot...) is queued
//     with pushCmd() and executed on the next script tick.

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace shades::sequencer {

// Saved as ints: never reorder. Ease* are easing presets between this key and the next one.
enum class Interp : uint8_t { Cubic = 0, Linear = 1, Constant = 2, EaseIn = 3, EaseOut = 4, EaseInOut = 5 };
constexpr int kInterpCount = 6;
const char* interpName(int ip);

struct Key {
    int    frame = 0;
    float  value = 0.0f;
    Interp interp = Interp::Cubic;
    bool   selected = false;
};

struct Curve {
    std::vector<Key> keys;   // sorted by frame, one key per frame
};

// Saved as ints: append new types before Count, never reorder.
enum class TrackType : uint8_t {
    Camera = 0,      // Cine camera: X Y Z Pitch Roll Yaw FOV Shake
    CameraCuts,      // sections choose which camera track is live
    Transform,       // bound scene item: X Y Z Pitch Roll Yaw ScaleWidth ScaleHeight
    Animation,       // bound actor: animation sections (from the Animation Library)
    Event,           // one-shot triggers
    Fade,            // 0..1 fade to black
    TimeOfDay,       // hour 0..24
    Visibility,      // bound scene item: >= 0.5 shown, < 0.5 hidden (stepped)
    TimeScale,       // world slow motion 0.1 .. 1.0 (applied during playback only)
    Text,            // subtitle / title card sections drawn by the overlay (no natives)
    Count
};

constexpr int kMaxChannels   = 8;
constexpr int kMaxTracks     = 48;
constexpr int kMaxKeysPerCh  = 1500;
constexpr int kMaxSections   = 64;
constexpr int kMaxEvents     = 128;
constexpr int kMaxFrame      = 30 * 60 * 30;   // 30 minutes at 30 fps
constexpr int kMaxMarks      = 32;
constexpr int kMaxTextLen    = 95;             // text card characters

// Channel indices that are not obvious from the type
constexpr int kCamFov = 6, kCamShake = 7;
constexpr int kXfScaleXY = 6, kXfScaleZ = 7;
constexpr float kMaxShake = 10.0f;

enum class EventType : uint8_t { FirePyro = 0, ActionStart, FreezeScene, Count };

struct Section {
    int         start = 0;
    int         end = 30;            // exclusive
    int         camTrackId = 0;      // CameraCuts
    std::string dict, clip;          // Animation
    bool        loop = true;
    float       clipSecs = 0.0f;     // clip length (0 = unknown)
    std::string text;                // Text card (<= kMaxTextLen chars)
    uint8_t     style = 0;           // Text: 0 = Subtitle, 1 = Title card, 2 = Lower third
    bool        selected = false;
};
constexpr int kTextStyleCount = 3;
const char* textStyleName(int style);

struct EventKey {
    int     frame = 0;
    uint8_t type = 0;
    bool    selected = false;
};

struct Track {
    int       id = 0;
    TrackType type = TrackType::Camera;
    char      name[48]{};
    int       bindUid = 0;           // scene item uid (Transform / Animation)
    bool      expanded = true;
    bool      muted = false;
    bool      locked = false;
    Curve     ch[kMaxChannels];
    std::vector<Section>  sections;
    std::vector<EventKey> events;
};

struct Sequence {
    int fps = 30;
    int startFrame = 0;
    int endFrame = 300;              // playback range end (inclusive)
    std::vector<Track> tracks;
    std::vector<int>   marks;
    int nextTrackId = 1;
};

enum class CamMode : uint8_t { ScriptCam = 0, StudioCam = 1 };

struct Transport {
    // ---- written by the UI ----
    float   frame = 0.0f;
    bool    playing = false;
    int     dir = 1;                 // 1 = forward, -1 = reverse
    bool    loop = true;
    bool    lockCam = true;          // look through the sequencer camera while stopped / scrubbing
    bool    autoKey = false;
    bool    snap = true;
    bool    cinema = false;          // fullscreen preview (UI hidden)
    bool    letterbox = true;
    uint8_t defaultInterp = 0;
    CamMode camMode = CamMode::ScriptCam;
    int     selTrackId = 0;
    bool    showSecs = false;        // ruler / readouts in seconds instead of frames (saved with the project)
    // ---- written by the script tick (read-only for the UI) ----
    bool    camLive = false;         // a sequencer camera is driving the view this frame
    bool    camScript = false;       // ... through a real script camera (false = studio-cam fallback)
    int     liveCamTrackId = 0;
    float   fade = 0.0f;
    float   timeScale = 1.0f;        // world time scale the Slow Motion track applied (1 = untouched)
    bool    pilotActive = false;
    uint32_t camFaults = 0;
    char    status[96]{};
};

// ---- Locking ----
class Guard {
public:
    explicit Guard(int maxWaitUs = 3000) noexcept;
    ~Guard() noexcept;
    Guard(const Guard&) = delete;
    Guard& operator=(const Guard&) = delete;
    explicit operator bool() const noexcept { return m_ok; }
private:
    bool m_ok = false;
};

// Valid only while a Guard is held.
Sequence&  seq();
Transport& transport();
void       markDirty();              // bump revision (autosave / caches)
uint32_t   revision();               // lock-free

// ---- Commands (UI -> script thread). Call while holding a Guard. ----
enum class CmdType : uint8_t {
    KeyCameraFromView = 0,   // trackId: key all camera channels at `frame` from the current view
    NewCameraFromView,       // add a camera track (+ cut if first) keyed from the current view
    KeyTransformFromItem,    // trackId: key all transform channels from the bound item
    AddTransformTrackForSelected,
    AddAnimTrackForSelected,
    PilotCamera,             // trackId: release to the free camera at this camera's pose
    StopAndRestore,          // stop + restore actor animations
    AddTracksForItem,        // uid, param = kAddXform | kAddVis | kAddAnim: tracks for an Outliner item (+ first keys)
};
constexpr int kAddXform = 1, kAddVis = 2, kAddAnim = 4;
struct Cmd {
    CmdType type = CmdType::KeyCameraFromView;
    int     trackId = 0;
    int     frame = 0;
    int     uid = 0;
    int     param = 0;
};
void pushCmd(const Cmd& c);

// ---- Scene items as published by the script tick (read while holding a Guard; refreshed ~6x per second) ----
struct ItemRef {
    int     uid = 0;
    int8_t  kind = -1;               // 0=Veh 1=NPC 2=Animal 3=Prop 4=FX
    bool    live = false;
    bool    attached = false;
    bool    pending = false;
    bool    visible = true;
    float   scale[2]{ 1.0f, 1.0f };
    char    label[40]{};
};
constexpr int kMaxItemRefs = 256;
const ItemRef* itemRefs(int& count);
const ItemRef* findItemRef(int uid);
bool  itemsKnown();                  // false until the first publish (never flag tracks as missing before that)
bool  trackNeedsItem(TrackType t);   // Transform / Animation / Visibility
bool  trackItemMissing(const Track& t);   // bound uid no longer in the scene
const char* kindTag(int kind);       // "VEH" "NPC" "ANM" "PRP" "FX"

// ---- Sequencer undo / redo (Guard held). Any data change (markDirty) becomes one step when committed. ----
void undoCheckpoint(const char* label, bool coalesce = false);   // close the pending step, label the next one
void undoCommit();                   // record a step if the data changed since the last commit (UI: when idle)
bool undo(char* labelOut, size_t cap);
bool redo(char* labelOut, size_t cap);
int  undoDepth();
int  redoDepth();
void undoReset();

// ---- Editing helpers (call while holding a Guard) ----
Track* findTrack(int id);
Track* addTrack(TrackType type, const char* name, int bindUid = 0);
void   removeTrack(int id);
void   setKey(Curve& c, int frame, float value, Interp interp, bool keepInterpIfExists = true);
bool   removeKeyAt(Curve& c, int frame);
float  evalCurve(const Curve& c, float frame, float fallback, bool* has = nullptr);
int    channelCount(TrackType t);
const char* channelName(TrackType t, int ch);
const char* trackTypeName(TrackType t);
const char* eventTypeName(int type);
bool   isAngleChannel(TrackType t, int ch);
int    lastContentFrame();           // last key / section end over all tracks
void   clampSequence();              // sanitize after load / edits
bool   isEmpty();
float  channelDefault(TrackType t, int ch);           // value shown when a channel has no keys
float  clampChannelValue(TrackType t, int ch, float v);

// Channel groups (Location / Rotation / Scale / FOV / Shake ...) for "delete all keys of one type".
int         channelGroupCount(TrackType t);
const char* channelGroupName(TrackType t, int g);
uint32_t    channelGroupMask(TrackType t, int g);
int         channelGroupOf(TrackType t, int ch);
constexpr uint32_t kAllChannels = 0xFFu;
// Removes keys on one track (trackId > 0) or on every unlocked track (trackId == 0), limited to channels in
// chMask and frames f0..f1 (inclusive). withItems also removes sections / events that START in the range.
// Locked tracks are skipped. Returns how many keys / sections / events were removed.
int    deleteKeys(int trackId, uint32_t chMask, int f0, int f1, bool withItems);
int    countKeys(int trackId, uint32_t chMask, int f0, int f1, bool withItems);

// Frame <-> time helpers
inline float frameToSec(float f, int fps) { return f / (float)(fps > 0 ? fps : 30); }

// ---- Persistence (call WITHOUT holding a Guard; they lock internally) ----
// Writes `"sequencer": [ ... ]` lines (one JSON object per line) into a project file.
void   writeJsonSection(std::string& out);
// Line-based loader: feed every line of the "sequencer" section.
void   beginLoad();
void   loadJsonLine(const std::string& line);
void   endLoad();
// Imports legacy camera keyframes (pos / yaw rad / pitch rad) as a camera track if the sequence is empty.
struct LegacyKey { float x, y, z, yawRad, pitchRad; };
bool   importLegacy(const std::vector<LegacyKey>& keys, int secondsPerKey);
// After a project load re-binds tracks from saved scene uids to the uids the loader assigned.
void   remapBindings(const std::vector<std::pair<int, int>>& oldToNew);
void   clearAll();

// ---- Script thread ----
struct TickCtx {
    float dt = 0.0167f;
    bool  studioCam = false;
    bool  menuOpen = false;
    bool  enabled = true;            // false while the scene editor is inactive
};
void tick(const TickCtx& ctx);
void releaseCamera();                // safe to call any time on the script thread
void emergencyRelease();             // called by the Crash Shield path if the sequencer slot faulted
void shutdown();

} // namespace shades::sequencer
