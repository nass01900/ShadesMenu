#include "features/arthur_morgan_fx.h"
#include "features/ptfx_spooner_fx.h"
#include "features/spawner_fx.h"
#include "engine/gamepad.h"
#include "engine/script_ctx.h"
#include "engine/world_pools.h"
#include "data/extra_natives.h"
#include "data/gta6_tables.h"
#include "data/nod_presets_extra.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mmsystem.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <mutex>
#include <random>
#include <string>
#include <utility>
#include <vector>

using namespace shvi;
namespace N = shvi::natives;
namespace E = shades::engine;
namespace X = shades::xnat;

namespace shades::features::arthur {

std::vector<std::string> g_horseBreedLabels = { "Scanning live GTA VI horse models..." };

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kDeg2Rad = kPi / 180.0f;

// ============================================================================
// Lightweight 4-Voice Non-Blocking Windows waveOut PCM Mixer + PlaySound Fallback
// ============================================================================
struct WavClip {
    std::string          name;
    std::string          fullPath;
    WAVEFORMATEX         fmt{};
    std::vector<uint8_t> pcm;
};

enum class Bank : int {
    Greet = 0,
    Antagonize,
    HorseCalm,
    HorseSpur,
    Whistle,
    Combat,
    Hurt,
    HorseSfx,
    Count
};

static const char* kBankSubdirs[(int)Bank::Count] = {
    "arthur\\greet",
    "arthur\\antagonize",
    "arthur\\horse_calm",
    "arthur\\horse_spur",
    "arthur\\whistle",
    "arthur\\combat",
    "arthur\\hurt",
    "horse"
};

struct VoiceSlot {
    HWAVEOUT             hwo = nullptr;
    WAVEHDR              hdr{};
    std::vector<uint8_t> scaledPcm;
    bool                 active = false;
};

static constexpr int kMaxVoices = 4;
static VoiceSlot             g_voices[kMaxVoices]{};
static std::vector<WavClip>  g_banks[(int)Bank::Count];
static int                   g_totalWavCount = 0;
static bool                  g_audioLoaded = false;
static std::string           g_resolvedAudioRoot;
static std::mt19937          g_rng(0x1899A77Au);

static bool dirHasAnyWav(const std::string& dir) {
    WIN32_FIND_DATAA fd{};
    HANDLE h = FindFirstFileA((dir + "\\*.wav").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return false;
    FindClose(h);
    return true;
}

static bool dirExists(const std::string& dir) {
    DWORD a = GetFileAttributesA(dir.c_str());
    return (a != INVALID_FILE_ATTRIBUTES) && ((a & FILE_ATTRIBUTE_DIRECTORY) != 0);
}

static std::string getAudioRootDir() {
    std::vector<std::string> candidates;
    HMODULE hm = nullptr;
    char modPath[MAX_PATH]{};
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCSTR>(&getAudioRootDir), &hm) &&
        GetModuleFileNameA(hm, modPath, MAX_PATH) > 0)
    {
        std::string asiDir(modPath);
        size_t sl = asiDir.find_last_of("\\/");
        if (sl != std::string::npos) asiDir.resize(sl);
        candidates.push_back(asiDir + "\\ShadesAudio");
        size_t sl2 = asiDir.find_last_of("\\/");
        if (sl2 != std::string::npos) {
            candidates.push_back(asiDir.substr(0, sl2) + "\\ShadesAudio");
        }
    }
    if (g_bridge && g_bridge->getConfigDir) {
        const char* dir = g_bridge->getConfigDir();
        if (dir && dir[0]) {
            candidates.push_back(std::string(dir) + "\\scripts\\ShadesAudio");
            candidates.push_back(std::string(dir) + "\\ShadesAudio");
        }
    }

    for (const auto& c : candidates) {
        if (dirHasAnyWav(c + "\\arthur\\greet") || dirHasAnyWav(c + "\\arthur\\combat") || dirHasAnyWav(c + "\\horse")) {
            return c;
        }
    }
    for (const auto& c : candidates) {
        if (dirExists(c)) return c;
    }
    if (!candidates.empty()) return candidates[0];
    return "ShadesAudio";
}

static void ensureDirRecursive(const std::string& path) {
    for (size_t i = 0; i < path.size(); ++i) {
        if (path[i] == '\\' || path[i] == '/') {
            std::string sub = path.substr(0, i);
            if (sub.size() > 2) CreateDirectoryA(sub.c_str(), nullptr);
        }
    }
    CreateDirectoryA(path.c_str(), nullptr);
}

static bool writePcm16Wav(const std::string& path, int sampleRate, const std::vector<int16_t>& samples) {
    std::ofstream f(path, std::ios::binary);
    if (!f) return false;
    uint32_t dataBytes = static_cast<uint32_t>(samples.size() * sizeof(int16_t));
    uint32_t riffSize  = 36u + dataBytes;
    uint16_t audioFmt  = 1;
    uint16_t channels  = 1;
    uint32_t sr        = static_cast<uint32_t>(sampleRate);
    uint32_t byteRate  = sr * 2u;
    uint16_t blockAlign= 2;
    uint16_t bits      = 16;
    uint32_t fmtSize   = 16;

    f.write("RIFF", 4); f.write(reinterpret_cast<const char*>(&riffSize), 4);
    f.write("WAVE", 4);
    f.write("fmt ", 4); f.write(reinterpret_cast<const char*>(&fmtSize), 4);
    f.write(reinterpret_cast<const char*>(&audioFmt), 2);
    f.write(reinterpret_cast<const char*>(&channels), 2);
    f.write(reinterpret_cast<const char*>(&sr), 4);
    f.write(reinterpret_cast<const char*>(&byteRate), 4);
    f.write(reinterpret_cast<const char*>(&blockAlign), 2);
    f.write(reinterpret_cast<const char*>(&bits), 2);
    f.write("data", 4); f.write(reinterpret_cast<const char*>(&dataBytes), 4);
    f.write(reinterpret_cast<const char*>(samples.data()), dataBytes);
    return true;
}

static void ensureStarterCues(const std::string& root) {
    std::string whistleDir = root + "\\arthur\\whistle";
    if (!dirHasAnyWav(whistleDir)) {
        const int sr = 22050;
        const int n  = (int)(sr * 0.72f);
        std::vector<int16_t> s(n, 0);
        double phase = 0.0;
        for (int i = 0; i < n; ++i) {
            float t = (float)i / (float)sr;
            float env = 0.0f;
            float freq = 1480.0f;
            if (t < 0.24f) {
                float u = t / 0.24f;
                env = std::sin(u * kPi);
                freq = 1320.0f + 560.0f * u;
            } else if (t > 0.30f && t < 0.68f) {
                float u = (t - 0.30f) / 0.38f;
                env = std::sin(u * kPi);
                freq = 1860.0f - 420.0f * u + 32.0f * std::sin(u * 18.0f);
            }
            phase += 2.0 * kPi * freq / (double)sr;
            double v = std::sin(phase) * 0.55 + std::sin(phase * 2.0) * 0.08;
            s[i] = static_cast<int16_t>(std::clamp(v * env * 24000.0, -32000.0, 32000.0));
        }
        writePcm16Wav(whistleDir + "\\starter_whistle.wav", sr, s);
    }
}

static bool loadWavFile(const std::string& path, const std::string& name, WavClip& out) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) return false;
    std::streamsize fsz = f.tellg();
    if (fsz < 44 || fsz > 16 * 1024 * 1024) return false;
    f.seekg(0);
    std::vector<uint8_t> raw(static_cast<size_t>(fsz));
    if (!f.read(reinterpret_cast<char*>(raw.data()), fsz)) return false;
    if (std::memcmp(raw.data(), "RIFF", 4) != 0 || std::memcmp(raw.data() + 8, "WAVE", 4) != 0) return false;

    bool gotFmt = false, gotData = false;
    size_t pos = 12;
    while (pos + 8 <= raw.size()) {
        uint32_t ckSz = 0;
        std::memcpy(&ckSz, raw.data() + pos + 4, 4);
        if (pos + 8 + ckSz > raw.size()) break;
        if (std::memcmp(raw.data() + pos, "fmt ", 4) == 0 && ckSz >= 16) {
            std::memset(&out.fmt, 0, sizeof(out.fmt));
            std::memcpy(&out.fmt, raw.data() + pos + 8, std::min<size_t>(ckSz, sizeof(WAVEFORMATEX)));
            out.fmt.cbSize = 0;
            gotFmt = (out.fmt.wFormatTag == WAVE_FORMAT_PCM && (out.fmt.wBitsPerSample == 16 || out.fmt.wBitsPerSample == 8));
        } else if (std::memcmp(raw.data() + pos, "data", 4) == 0 && ckSz > 0) {
            out.pcm.assign(raw.begin() + pos + 8, raw.begin() + pos + 8 + ckSz);
            gotData = true;
        }
        pos += 8 + ckSz + (ckSz & 1u);
    }
    if (!gotFmt || !gotData || out.pcm.empty()) return false;
    out.name = name;
    out.fullPath = path;
    return true;
}

static void pumpFinishedVoices() {
    for (int i = 0; i < kMaxVoices; ++i) {
        auto& v = g_voices[i];
        if (!v.active) continue;
        if ((v.hdr.dwFlags & WHDR_DONE) != 0) {
            if (v.hwo) {
                waveOutUnprepareHeader(v.hwo, &v.hdr, sizeof(WAVEHDR));
                waveOutClose(v.hwo);
                v.hwo = nullptr;
            }
            v.scaledPcm.clear();
            v.active = false;
        }
    }
}

static void stopAllVoices() {
    for (int i = 0; i < kMaxVoices; ++i) {
        auto& v = g_voices[i];
        if (v.hwo) {
            waveOutReset(v.hwo);
            waveOutUnprepareHeader(v.hwo, &v.hdr, sizeof(WAVEHDR));
            waveOutClose(v.hwo);
            v.hwo = nullptr;
        }
        v.scaledPcm.clear();
        v.active = false;
    }
}

static void reloadAudioBanks() {
    stopAllVoices();
    g_resolvedAudioRoot = getAudioRootDir();
    for (int b = 0; b < (int)Bank::Count; ++b) {
        g_banks[b].clear();
        ensureDirRecursive(g_resolvedAudioRoot + "\\" + kBankSubdirs[b]);
    }
    ensureStarterCues(g_resolvedAudioRoot);

    g_totalWavCount = 0;
    for (int b = 0; b < (int)Bank::Count; ++b) {
        std::string dir = g_resolvedAudioRoot + "\\" + kBankSubdirs[b];
        WIN32_FIND_DATAA fd{};
        HANDLE h = FindFirstFileA((dir + "\\*.wav").c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE) continue;
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            WavClip clip;
            if (loadWavFile(dir + "\\" + fd.cFileName, fd.cFileName, clip)) {
                g_banks[b].push_back(std::move(clip));
                ++g_totalWavCount;
                if (g_banks[b].size() >= 64) break;
            }
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    g_audioLoaded = true;

    char logBuf[320]{};
    std::snprintf(logBuf, sizeof(logBuf),
        "[ShadesMenu] ArthurAudio: root='%s' total=%d (greet=%zu ant=%zu calm=%zu spur=%zu wh=%zu cmb=%zu hrt=%zu horse=%zu)",
        g_resolvedAudioRoot.c_str(), g_totalWavCount,
        g_banks[(int)Bank::Greet].size(), g_banks[(int)Bank::Antagonize].size(),
        g_banks[(int)Bank::HorseCalm].size(), g_banks[(int)Bank::HorseSpur].size(),
        g_banks[(int)Bank::Whistle].size(), g_banks[(int)Bank::Combat].size(),
        g_banks[(int)Bank::Hurt].size(), g_banks[(int)Bank::HorseSfx].size());
    shviLog(logBuf);
}

static bool playBankClip(Bank bank, float volume01) {
    if (!g_audioLoaded) reloadAudioBanks();
    if (!g_audioLoaded) reloadAudioBanks();
    pumpFinishedVoices();
    const auto& vec = g_banks[(int)bank];
    if (vec.empty() || volume01 <= 0.01f) return false;

    int slot = -1;
    for (int i = 0; i < kMaxVoices; ++i) {
        if (!g_voices[i].active) { slot = i; break; }
    }
    if (slot < 0) {
        slot = 0;
        if (g_voices[0].hwo) {
            waveOutReset(g_voices[0].hwo);
            waveOutUnprepareHeader(g_voices[0].hwo, &g_voices[0].hdr, sizeof(WAVEHDR));
            waveOutClose(g_voices[0].hwo);
            g_voices[0].hwo = nullptr;
        }
        g_voices[0].active = false;
    }

    const WavClip& clip = vec[g_rng() % vec.size()];
    VoiceSlot& v = g_voices[slot];
    v.scaledPcm = clip.pcm;
    const float gain = std::clamp(volume01, 0.0f, 1.0f) * 1.35f;
    if (clip.fmt.wBitsPerSample == 16 && std::fabs(gain - 1.0f) > 0.01f) {
        int16_t* smp = reinterpret_cast<int16_t*>(v.scaledPcm.data());
        size_t n = v.scaledPcm.size() / 2;
        for (size_t i = 0; i < n; ++i) {
            smp[i] = static_cast<int16_t>(std::clamp((float)smp[i] * gain, -32767.0f, 32767.0f));
        }
    }

    HWAVEOUT hwo = nullptr;
    MMRESULT mr = waveOutOpen(&hwo, WAVE_MAPPER, &clip.fmt, 0, 0, CALLBACK_NULL);
    if (mr != MMSYSERR_NOERROR) {
        v.scaledPcm.clear();
        return PlaySoundA(clip.fullPath.c_str(), nullptr, SND_FILENAME | SND_ASYNC | SND_NODEFAULT) != FALSE;
    }
    std::memset(&v.hdr, 0, sizeof(WAVEHDR));
    v.hdr.lpData = reinterpret_cast<LPSTR>(v.scaledPcm.data());
    v.hdr.dwBufferLength = static_cast<DWORD>(v.scaledPcm.size());
    MMRESULT mr1 = waveOutPrepareHeader(hwo, &v.hdr, sizeof(WAVEHDR));
    MMRESULT mr2 = (mr1 == MMSYSERR_NOERROR) ? waveOutWrite(hwo, &v.hdr, sizeof(WAVEHDR)) : mr1;
    if (mr2 != MMSYSERR_NOERROR) {
        if (mr1 == MMSYSERR_NOERROR) waveOutUnprepareHeader(hwo, &v.hdr, sizeof(WAVEHDR));
        waveOutClose(hwo);
        v.scaledPcm.clear();
        return PlaySoundA(clip.fullPath.c_str(), nullptr, SND_FILENAME | SND_ASYNC | SND_NODEFAULT) != FALSE;
    }
    v.hwo = hwo;
    v.active = true;
    return true;
}

static bool playRandomArthurSchizoLine(float volume01) {
    static const Bank kVoiceBanks[6] = {
        Bank::Greet, Bank::Antagonize, Bank::Combat,
        Bank::HorseCalm, Bank::HorseSpur, Bank::Hurt
    };
    Bank chosen = kVoiceBanks[g_rng() % 6u];
    bool ok = playBankClip(chosen, volume01);
    if ((g_rng() % 3u) == 0u) {
        playBankClip(Bank::HorseSfx, volume01 * 0.65f);
    }
    return ok;
}

// ============================================================================
// Dynamic Live GTA VI Equine Breed Discovery (100% Real Enumerated ModelRecs!)
// ============================================================================
struct LiveBreed {
    int         poolKind; // 2 = Animal, 1 = NPC
    uint32_t    hash32;
    std::string label;
};

static std::vector<LiveBreed> g_liveBreeds;
static bool                   g_breedsPopulated = false;

static void refreshLiveHorseBreeds() {
    if (g_breedsPopulated || !spawner::isPoolsEnumerated()) return;

    static const char* kEquineKws[] = {
        "horse", "mule", "donkey", "stallion", "pony", "mustang", "mare", "colt"
    };
    std::vector<std::pair<uint32_t, std::string>> anims, npcs;
    spawner::collectModelsByKeywords(2, kEquineKws, 8, "corpse", anims);
    spawner::collectModelsByKeywords(1, kEquineKws, 8, "corpse", npcs);

    g_liveBreeds.clear();
    auto addUnique = [&](int kind, uint32_t h32, const std::string& lbl) {
        for (const auto& ex : g_liveBreeds) {
            if (ex.hash32 == h32) return;
        }
        g_liveBreeds.push_back(LiveBreed{ kind, h32, lbl });
    };
    for (const auto& p : anims) addUnique(2, p.first, p.second);
    for (const auto& p : npcs)  addUnique(1, p.first, p.second);

    if (g_liveBreeds.empty()) return; // Pool still populating — retry next tick

    // Publish clean live dropdown labels under g_mutex
    std::vector<std::string> uiLabels;
    uiLabels.reserve(g_liveBreeds.size());
    for (size_t i = 0; i < g_liveBreeds.size(); ++i) {
        char buf[96]{};
        std::snprintf(buf, sizeof(buf), "%zu. %s", i + 1, g_liveBreeds[i].label.c_str());
        uiLabels.push_back(buf);
    }
    {
        std::lock_guard<std::mutex> lk(g_mutex);
        g_horseBreedLabels = std::move(uiLabels);
    }
    g_breedsPopulated = true;

    // Log every real discovered equine model so we can verify exact hashes in ScriptHookVI.log!
    char hdr[128]{};
    std::snprintf(hdr, sizeof(hdr), "[ShadesMenu] HorseBreeds: discovered %zu real GTA VI equine models:", g_liveBreeds.size());
    shviLog(hdr);
    for (size_t i = 0; i < g_liveBreeds.size(); ++i) {
        char ln[160]{};
        std::snprintf(ln, sizeof(ln), "[ShadesMenu]   [%zu] kind=%d hash32=0x%08X label='%s'",
            i, g_liveBreeds[i].poolKind, g_liveBreeds[i].hash32, g_liveBreeds[i].label.c_str());
        shviLog(ln);
    }
}

// ============================================================================
// Schizophrenic Arthur Horse Reincarnate State, Speed Amplifier & Push Aura
// ============================================================================
static Ped      g_horse{};
static Ped      g_pendingBreedHorse{};
static Ped      g_origHumanPed{};
static uint32_t g_activeBreedHash32 = 0;
static bool     g_horseSpawning = false;
static bool     g_morphedAsHorse = false;
static bool     g_horseCalledToPlayer = false;
static bool     g_autoMorphOnSpawn = false;
static bool     g_pendingMorphToHorse = false;
static bool     g_switchingBreed = false;
static bool     g_horseRateOverridden = false;
static float    g_curHorseRate = 1.0f;
static int      g_pendingMorphTicks = 0;
static int      g_auraTick = 0;
static std::string g_horseName = "None";

struct HitCooldown {
    uint64_t guidLo = 0;
    float    cd = 0.0f;
};
static constexpr int kMaxHitCds = 32;
static HitCooldown   g_hitCds[kMaxHitCds]{};

static bool   g_prevArthurMode = false;
static int    g_prevPlayerHp   = -1;
static float  g_hurtVoiceCd    = 0.0f;
static float  g_combatVoiceCd  = 0.0f;
static float  g_spurVoiceCd    = 0.0f;
static float  g_whistleCd      = 0.0f;
static float  g_interactVoiceCd= 0.0f;
static float  g_impactVoiceCd  = 0.0f;
static float  g_schizoTimer    = 3.5f;
static bool   g_prevKeyF = false, g_prevKeyH = false, g_prevKeyShift = false;
static bool   g_prevKeyC = false, g_prevKeyJ = false, g_prevKeyK = false;
static E::gamepad::PadTracker g_arthurPad;

static float vDist2D(Vec3 a, Vec3 b) {
    float dx = a.x - b.x, dy = a.y - b.y;
    return std::sqrt(dx * dx + dy * dy);
}

static void tickHitCooldowns(float dt) {
    for (int i = 0; i < kMaxHitCds; ++i) {
        if (g_hitCds[i].cd > 0.0f) {
            g_hitCds[i].cd = std::max(0.0f, g_hitCds[i].cd - dt);
            if (g_hitCds[i].cd <= 0.0f) g_hitCds[i].guidLo = 0;
        }
    }
}

static bool isOnHitCooldown(uint64_t lo) {
    for (int i = 0; i < kMaxHitCds; ++i) {
        if (g_hitCds[i].guidLo == lo && g_hitCds[i].cd > 0.0f) return true;
    }
    return false;
}

static void markHitCooldown(uint64_t lo, float seconds) {
    int freeSlot = 0;
    float lowest = 999.0f;
    for (int i = 0; i < kMaxHitCds; ++i) {
        if (g_hitCds[i].guidLo == lo || g_hitCds[i].cd <= 0.0f) {
            g_hitCds[i].guidLo = lo;
            g_hitCds[i].cd = seconds;
            return;
        }
        if (g_hitCds[i].cd < lowest) { lowest = g_hitCds[i].cd; freeSlot = i; }
    }
    g_hitCds[freeSlot].guidLo = lo;
    g_hitCds[freeSlot].cd = seconds;
}

static void hideAndParkEntity(Entity e, Vec3 refPos) {
    if (!e.valid() || !N::ENTITY::DOES_ENTITY_EXIST(e)) return;
    N::ENTITY::SET_ENTITY_INVINCIBLE(e, true);
    N::ENTITY::SET_ENTITY_VISIBLE(e, false);
    N::ENTITY::SET_ENTITY_COMPLETELY_DISABLE_COLLISION(e, false, false);
    N::ENTITY::FREEZE_ENTITY_POSITION(e, true);
    N::ENTITY::SET_ENTITY_COORDS_NO_OFFSET(e, Vec3{ refPos.x, refPos.y, refPos.z - 25.0f });
}

static bool invokeChangePlayerPed(Ped targetPed) {
    if (!targetPed.valid() || !N::ENTITY::DOES_ENTITY_EXIST(targetPed)) return false;
    if (!shviIsNativeAvailable(X::hash::CHANGE_PLAYER_PED)) {
        shviLog("[ShadesMenu] HorseMorph: CHANGE_PLAYER_PED native unavailable");
        return false;
    }
    // Always detach & stop ped-bone PTFX loops (Ghost Rider / Body Aura) before CHANGE_PLAYER_PED
    // so no active particle emitter stays bound to a swapped/parked ped skeleton!
    ptfx_spooner::clearPedAttachedLoops();
    bool ret = false;
    {
        E::ScriptCtxGuard ctx;
        ret = shvi::invoke<bool>(X::hash::CHANGE_PLAYER_PED, 0, targetPed, false, false, false);
    }
    Ped nowPlayer = N::PLAYER::PLAYER_PED_ID();
    bool switched = (nowPlayer == targetPed);
    char buf[160]{};
    std::snprintf(buf, sizeof(buf), "[ShadesMenu] HorseMorph: CHANGE_PLAYER_PED ret=%d switched=%d (target=%llX now=%llX)",
        ret ? 1 : 0, switched ? 1 : 0,
        static_cast<unsigned long long>(targetPed.lo),
        static_cast<unsigned long long>(nowPlayer.lo));
    shviLog(buf);
    return switched;
}

static bool getSelectedBreed(int breedIdx, LiveBreed& out) {
    refreshLiveHorseBreeds();
    if (g_liveBreeds.empty()) return false;
    int idx = std::clamp(breedIdx, 0, static_cast<int>(g_liveBreeds.size()) - 1);
    out = g_liveBreeds[idx];
    return true;
}

static bool tryEnterHorseMorph(const ShadesState& s, Ped curPlayerPed, Ped targetHorse, bool isBreedSwap) {
    if (!targetHorse.valid() || !N::ENTITY::DOES_ENTITY_EXIST(targetHorse)) return false;
    if (!isBreedSwap && g_morphedAsHorse) return true;
    if (N::PED::IS_PED_IN_ANY_VEHICLE(curPlayerPed)) {
        pushToast("Exit vehicle first before reincarnating as Horse");
        return false;
    }
    if (!isBreedSwap && N::INTERIOR::GET_INTERIOR_FROM_ENTITY(curPlayerPed) != 0) {
        g_pendingMorphToHorse = false;
        pushToast("Step outside first before morphing into Horse");
        return false;
    }
    if (N::ENTITY::IS_ENTITY_IN_WATER(curPlayerPed) ||
        N::PED::IS_PED_SWIMMING(curPlayerPed) ||
        N::PED::IS_PED_SWIMMING_UNDER_WATER(curPlayerPed)) {
        g_pendingMorphToHorse = false;
        pushToast("Move onto dry land before morphing into Horse!");
        return false;
    }

    Vec3 prevPos = N::ENTITY::GET_ENTITY_COORDS(curPlayerPed, true);
    float prevHead = N::ENTITY::GET_ENTITY_HEADING(curPlayerPed);
    Ped oldHorse = g_horse;

    N::PED::CLEAR_PED_TASKS(targetHorse);
    N::PED::_SET_ANIMAL_IS_WILD(targetHorse, false);
    N::ENTITY::SET_ENTITY_INVINCIBLE(targetHorse, true);
    N::ENTITY::FREEZE_ENTITY_POSITION(targetHorse, false);
    N::ENTITY::SET_ENTITY_VISIBLE(targetHorse, true);
    N::ENTITY::SET_ENTITY_COMPLETELY_DISABLE_COLLISION(targetHorse, true, true);

    if (!invokeChangePlayerPed(targetHorse)) {
        return false;
    }

    if (isBreedSwap) {
        N::ENTITY::SET_ENTITY_COORDS_NO_OFFSET(targetHorse, prevPos);
        N::ENTITY::SET_ENTITY_HEADING(targetHorse, prevHead);
        if (oldHorse.valid() && oldHorse != targetHorse && oldHorse != g_origHumanPed && N::ENTITY::DOES_ENTITY_EXIST(oldHorse)) {
            N::ENTITY::SET_ENTITY_VISIBLE(oldHorse, false);
            N::ENTITY::SET_ENTITY_COMPLETELY_DISABLE_COLLISION(oldHorse, false, false);
            N::ENTITY::FREEZE_ENTITY_POSITION(oldHorse, true);
            N::ENTITY::SET_ENTITY_COORDS_NO_OFFSET(oldHorse, Vec3{ 0.0f, 0.0f, -500.0f });
        }
        g_horse = targetHorse;
        g_pendingBreedHorse = Ped{};
        g_switchingBreed = false;
    } else {
        g_origHumanPed = curPlayerPed;
        g_horse = targetHorse;
        if (g_origHumanPed.valid() && g_origHumanPed != g_horse && N::ENTITY::DOES_ENTITY_EXIST(g_origHumanPed)) {
            Vec3 hPos = N::ENTITY::GET_ENTITY_COORDS(g_horse, true);
            N::PED::CLEAR_PED_TASKS(g_origHumanPed);
            hideAndParkEntity(g_origHumanPed, hPos);
        }
    }

    N::PED::SET_PED_CAN_RAGDOLL(g_horse, false);
    N::PED::SET_PED_CAN_RAGDOLL_FROM_PLAYER_IMPACT(g_horse, false);
    N::PED::SET_PED_STAMINA_FULL_FRACTION(g_horse, 1.0f);

    g_morphedAsHorse = true;
    g_horseCalledToPlayer = false;
    g_pendingMorphToHorse = false;
    g_pendingMorphTicks = 0;
    g_horseRateOverridden = false;
    g_curHorseRate = 1.0f;
    g_schizoTimer = std::clamp(s.arthurSchizoInterval * 0.45f, 2.0f, 5.0f);

    playBankClip(Bank::HorseCalm, s.arthurAudioVol);
    playBankClip(Bank::HorseSfx, s.arthurAudioVol * 0.85f);
    pushToast(isBreedSwap
        ? ("Switched breed -> " + g_horseName + "!")
        : ("Reincarnated as " + g_horseName + " (Push Aura + Arthur Voices ON!) — Y / F restore"));
    return true;
}

static void exitHorseMorph(const ShadesState& s, bool silent = false) {
    if (!g_morphedAsHorse) return;
    g_morphedAsHorse = false;
    g_pendingMorphToHorse = false;
    g_switchingBreed = false;
    g_horseRateOverridden = false;
    g_curHorseRate = 1.0f;

    Vec3 hPos{};
    float hHead = 0.0f;
    bool horseAlive = g_horse.valid() && N::ENTITY::DOES_ENTITY_EXIST(g_horse);
    if (horseAlive) {
        hPos = N::ENTITY::GET_ENTITY_COORDS(g_horse, true);
        hHead = N::ENTITY::GET_ENTITY_HEADING(g_horse);
        N::PED::RESET_PED_MOVE_RATE_OVERRIDE(g_horse);
        N::PED::SET_PED_CAN_RAGDOLL(g_horse, true);
    }

    if (g_origHumanPed.valid() && N::ENTITY::DOES_ENTITY_EXIST(g_origHumanPed)) {
        N::ENTITY::SET_ENTITY_INVINCIBLE(g_origHumanPed, false);
        N::ENTITY::SET_ENTITY_COMPLETELY_DISABLE_COLLISION(g_origHumanPed, true, true);
        N::ENTITY::SET_ENTITY_VISIBLE(g_origHumanPed, true);
        N::ENTITY::FREEZE_ENTITY_POSITION(g_origHumanPed, false);
        if (horseAlive) {
            Vec3 dp{ hPos.x - std::cos(hHead) * 1.45f, hPos.y - std::sin(hHead) * 1.45f, hPos.z + 0.10f };
            float gz = dp.z;
            if (N::WORLD::GET_GROUND_Z_FOR_3D_COORD(Vec3{ dp.x, dp.y, dp.z + 3.0f, 0.0f }, 0, &gz) != 0) dp.z = gz + 0.05f;
            N::ENTITY::SET_ENTITY_COORDS_NO_OFFSET(g_origHumanPed, dp);
            N::ENTITY::SET_ENTITY_HEADING(g_origHumanPed, hHead);
        }
        invokeChangePlayerPed(g_origHumanPed);
    }

    if (horseAlive) {
        N::PED::CLEAR_PED_TASKS(g_horse);
        N::PED::TASK_STAND_STILL(g_horse, 12000);
    }

    if (!silent) {
        playBankClip(Bank::HorseCalm, s.arthurAudioVol * 0.85f);
        pushToast("Restored human (" + g_horseName + " waiting nearby — Y / F to morph again)");
    }
}

static void onHorseSpawnComplete(int tag, Entity ent, bool ok, uint32_t hash32, const std::string& label) {
    g_horseSpawning = false;
    if (!ok || !ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(ent)) {
        g_autoMorphOnSpawn = false;
        g_switchingBreed = false;
        pushToast("Could not stream " + label + " right now — try again");
        return;
    }

    Ped spawned(ent);
    N::PED::_SET_ANIMAL_IS_WILD(spawned, false);
    N::ENTITY::SET_ENTITY_INVINCIBLE(spawned, true);
    N::ENTITY::FREEZE_ENTITY_POSITION(spawned, false);
    g_activeBreedHash32 = hash32;

    if (tag == 7772 && g_morphedAsHorse) {
        g_pendingBreedHorse = spawned;
        g_horseName = label;
        g_switchingBreed = true;
        g_pendingMorphToHorse = true;
        g_pendingMorphTicks = 0;
        pushToast("Breed ready (" + label + ") — swapping now...");
        return;
    }

    g_horse = spawned;
    g_horseName = label;
    g_morphedAsHorse = false;

    if (g_autoMorphOnSpawn) {
        g_autoMorphOnSpawn = false;
        g_pendingMorphToHorse = true;
        g_pendingMorphTicks = 0;
        g_horseCalledToPlayer = false;
        pushToast("Horse ready (" + label + ") — reincarnating now...");
    } else {
        g_horseCalledToPlayer = true;
        Ped playerPed = N::PLAYER::PLAYER_PED_ID();
        if (playerPed.valid()) {
            N::PED::TASK_GO_TO_ENTITY(g_horse, playerPed, -1, 2.5f, 3.0f);
            N::PED::SET_PED_MOVE_RATE_OVERRIDE(g_horse, 1.35f);
        }
        pushToast("Your " + label + " arrived — press Y / F nearby to Morph!");
    }
}

static void spawnHorseBreed(const ShadesState& s, Vec3 pPos, float pHeadingDeg, bool autoMorph, bool liveBreedSwap) {
    if (g_horseSpawning) {
        if (autoMorph) g_autoMorphOnSpawn = true;
        pushToast("Horse breed is already streaming...");
        return;
    }

    LiveBreed b{};
    if (!getSelectedBreed(s.arthurHorseVariantIdx, b)) {
        pushToast("Animal pool still loading — wait 2s and try again!");
        return;
    }

    float rad = pHeadingDeg * kDeg2Rad;
    float spawnDist = (autoMorph || liveBreedSwap) ? 3.2f : 9.0f;
    float dirSign = liveBreedSwap ? -1.0f : 1.0f;
    Vec3 sp{
        pPos.x - std::sin(rad) * spawnDist * dirSign,
        pPos.y + std::cos(rad) * spawnDist * dirSign,
        pPos.z + 0.20f
    };
    float gz = sp.z;
    if (N::WORLD::GET_GROUND_Z_FOR_3D_COORD(Vec3{ sp.x, sp.y, sp.z + 6.0f, 0.0f }, 0, &gz) != 0) sp.z = gz + 0.15f;

    char logBuf[160]{};
    std::snprintf(logBuf, sizeof(logBuf), "[ShadesMenu] HorseBreedSpawn: kind=%d hash32=0x%08X label='%s' swap=%d",
        b.poolKind, b.hash32, b.label.c_str(), liveBreedSwap ? 1 : 0);
    shviLog(logBuf);

    g_autoMorphOnSpawn = autoMorph;
    int tag = liveBreedSwap ? 7772 : 7771;
    if (spawner::enqueueSceneSpawn(b.poolKind, b.hash32, sp, (autoMorph || liveBreedSwap) ? pHeadingDeg : (pHeadingDeg + 180.0f), tag, &onHorseSpawnComplete)) {
        g_horseSpawning = true;
        pushToast(liveBreedSwap ? ("Switching breed to " + b.label + "...")
                : (autoMorph ? ("Reincarnating as " + b.label + "...") : ("Whistling for " + b.label + "...")));
    } else {
        g_autoMorphOnSpawn = false;
        pushToast("Could not queue Horse spawn");
    }
}

static void summonOrSpawnHorse(const ShadesState& s, Ped playerPed, Vec3 pPos, float pHeadingDeg, bool autoMorph) {
    if (g_whistleCd > 0.0f && !autoMorph) return;
    g_whistleCd = 1.5f;

    if (g_morphedAsHorse) {
        playBankClip(Bank::HorseCalm, s.arthurAudioVol);
        playBankClip(Bank::HorseSfx, s.arthurAudioVol * 0.8f);
        pushToast("Arthur: \"Easy, boah...\"");
        return;
    }

    playBankClip(Bank::Whistle, s.arthurAudioVol);

    LiveBreed want{};
    bool hasWant = getSelectedBreed(s.arthurHorseVariantIdx, want);
    bool breedChanged = hasWant && (g_activeBreedHash32 != 0u) && (want.hash32 != g_activeBreedHash32);

    if (g_horse.valid() && N::ENTITY::DOES_ENTITY_EXIST(g_horse) && !breedChanged) {
        if (autoMorph) {
            g_pendingMorphToHorse = true;
            g_pendingMorphTicks = 6;
            return;
        }
        Vec3 hPos = N::ENTITY::GET_ENTITY_COORDS(g_horse, true);
        float d = vDist2D(hPos, pPos);
        if (d > 75.0f) {
            float rad = (pHeadingDeg + 180.0f) * kDeg2Rad;
            Vec3 tp{ pPos.x - std::sin(rad) * 16.0f, pPos.y + std::cos(rad) * 16.0f, pPos.z + 0.35f };
            float gz = tp.z;
            if (N::WORLD::GET_GROUND_Z_FOR_3D_COORD(Vec3{ tp.x, tp.y, tp.z + 6.0f, 0.0f }, 0, &gz) != 0) tp.z = gz + 0.25f;
            N::ENTITY::SET_ENTITY_COORDS(g_horse, tp);
        }
        N::PED::CLEAR_PED_TASKS(g_horse);
        N::PED::TASK_GO_TO_ENTITY(g_horse, playerPed, -1, 2.4f, 3.0f);
        N::PED::SET_PED_MOVE_RATE_OVERRIDE(g_horse, 1.40f);
        g_horseCalledToPlayer = true;
        playBankClip(Bank::HorseSfx, s.arthurAudioVol * 0.85f);
        pushToast("Whistled for " + g_horseName + "!");
        return;
    }

    // If breed changed, retire old waiting horse cleanly first!
    if (breedChanged && g_horse.valid() && N::ENTITY::DOES_ENTITY_EXIST(g_horse)) {
        N::ENTITY::SET_ENTITY_VISIBLE(g_horse, false);
        N::ENTITY::SET_ENTITY_COORDS(g_horse, Vec3{ 0.0f, 0.0f, -500.0f });
        g_horse = Ped{};
    }
    spawnHorseBreed(s, pPos, pHeadingDeg, autoMorph, false);
}

static bool hasNearbyLiveNpc(Ped playerPed, Vec3 pPos, float maxDist, Ped* outNearest = nullptr) {
    static ShviGuid buf[128];
    int n = E::pools::getAllPeds(buf, 128);
    Ped nearest{};
    float bestD = maxDist;
    for (int i = 0; i < n; ++i) {
        Ped p(buf[i]);
        if (!p.valid() || p == playerPed || p == g_horse || p == g_origHumanPed || !N::ENTITY::DOES_ENTITY_EXIST(p)) continue;
        if (N::ENTITY::IS_ENTITY_DEAD(p)) continue;
        float d = vDist2D(N::ENTITY::GET_ENTITY_COORDS(p, true), pPos);
        if (d < bestD) { bestD = d; nearest = p; }
    }
    if (outNearest) *outNearest = nearest;
    return nearest.valid();
}

static void interactNearbyNpc(bool antagonize, const ShadesState& s, Ped playerPed, Vec3 pPos) {
    playBankClip(antagonize ? Bank::Antagonize : Bank::Greet, s.arthurAudioVol);
    Ped nearest{};
    if (hasNearbyLiveNpc(playerPed, pPos, 14.0f, &nearest)) {
        if (antagonize) {
            N::PED::TASK_TURN_PED_TO_FACE_ENTITY(nearest, playerPed, 4000);
            if ((g_rng() & 1u) == 0) {
                N::PED::TASK_FLEE_PED(nearest, playerPed);
                pushToast("Arthur Antagonized NPC — they ran off!");
            } else {
                N::PED::TASK_COMBAT_PED(nearest, playerPed, 0, 16);
                pushToast("Arthur Antagonized NPC — they want to fight!");
            }
        } else {
            N::PED::TASK_TURN_PED_TO_FACE_ENTITY(nearest, playerPed, 4000);
            pushToast("Arthur Greeted NPC: \"Hey there, mister!\"");
        }
    } else {
        pushToast(antagonize ? "Arthur: \"Outta the damn way!\"" : "Arthur: \"Howdy, partner.\"");
    }
}

// ============================================================================
// REAL Working Horse Speed Amplifier + Horse Push Aura + Object Unanchoring!
// ============================================================================
static void updateHorseSpeedAndPushAura(const ShadesState& s, const E::gamepad::PadState& pad,
                                        bool menuOpen, float dt)
{
    if (!g_horse.valid() || !N::ENTITY::DOES_ENTITY_EXIST(g_horse)) return;

    // Infinite horse stamina + ragdoll immunity so our horse never gets awkwardly stopped
    N::PED::SET_PED_STAMINA_FULL_FRACTION(g_horse, 1.0f);
    if (s.arthurHorseCollisions) {
        N::PED::SET_PED_CAN_RAGDOLL(g_horse, false);
        N::PED::SET_PED_CAN_RAGDOLL_FROM_PLAYER_IMPACT(g_horse, false);
    }

    Vec3 hPos = N::ENTITY::GET_ENTITY_COORDS(g_horse, true);
    Vec3 hVel = N::ENTITY::GET_ENTITY_VELOCITY(g_horse);
    Vec3 hFwd = N::ENTITY::GET_ENTITY_FORWARD_VECTOR(g_horse);
    float fwdLen = std::sqrt(hFwd.x * hFwd.x + hFwd.y * hFwd.y);
    if (fwdLen > 0.001f) { hFwd.x /= fwdLen; hFwd.y /= fwdLen; }
    else { hFwd.x = 0.0f; hFwd.y = 1.0f; }

    float hSpd = std::sqrt(hVel.x * hVel.x + hVel.y * hVel.y);
    bool inAir = N::ENTITY::IS_ENTITY_IN_AIR(g_horse);

    // Read BOTH native GTA VI controller/WASD stick axes AND XInput + keyboard!
    float rawX = N::PAD::GET_CONTROL_NORMAL(0, 0x4D8FB4C1u);
    float rawY = N::PAD::GET_CONTROL_NORMAL(0, 0xFDA83190u);
    bool hasKeyMove = !menuOpen && (
        (GetAsyncKeyState('W') & 0x8000) || (GetAsyncKeyState('A') & 0x8000) ||
        (GetAsyncKeyState('S') & 0x8000) || (GetAsyncKeyState('D') & 0x8000));
    bool hasPadMove = !menuOpen && pad.connected && (std::fabs(pad.lx) > 0.14f || std::fabs(pad.ly) > 0.14f);
    bool hasNativeStick = (std::fabs(rawX) > 0.14f || std::fabs(rawY) > 0.14f);
    bool movingInput = hasKeyMove || hasPadMove || hasNativeStick;

    // ------------------------------------------------------------------------
    // 1. REAL Working Horse Speed Amplifier (1.0x - 4.0x)
    //    Combines: MaxSpeed unlock + MoveRate override + World-space Force + Velocity Boost!
    // ------------------------------------------------------------------------
    const float mult = std::clamp(s.arthurHorseSpeedMult, 1.0f, 4.0f);
    if (mult > 1.03f && (movingInput || hSpd > 0.55f)) {
        // Lift engine speed ceiling
        N::ENTITY::SET_ENTITY_MAX_SPEED(g_horse, 16.0f + mult * 16.0f);

        // Ramp quadruped leg animation rate cleanly up to 3.8x!
        float targetRate = std::clamp(mult, 1.0f, 3.8f);
        g_curHorseRate += (targetRate - g_curHorseRate) * std::min(1.0f, dt * 10.0f);
        N::PED::SET_PED_MOVE_RATE_OVERRIDE(g_horse, g_curHorseRate);
        g_horseRateOverridden = true;

        if (!inAir && movingInput) {
            // World-space forward thrust (isDirRel=false, scaleByMass=true) + downward ground adhesion!
            // This bypasses GTA VI's quadruped root-motion speed clamp cleanly without wall-clipping!
            float thrust = (mult - 1.0f) * 2.15f;
            N::ENTITY::APPLY_FORCE_TO_ENTITY_CENTER_OF_MASS(
                g_horse, 1,
                Vec3{ hFwd.x * thrust, hFwd.y * thrust, -1.35f, 0.0f },
                0, false, true, false);

            // Also ensure horizontal speed cleanly reaches desired gallop velocity!
            bool sprinting = !menuOpen && (((GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0) ||
                             (pad.connected && (pad.held(E::gamepad::kBtnA) || pad.rt > 0.35f)));
            float desiredSpd = std::min(44.0f, (sprinting ? 11.5f : 7.5f) * mult);
            if (hSpd < desiredSpd) {
                float stepSpd = std::min(desiredSpd, std::max(hSpd, 3.5f) + (14.0f + mult * 10.0f) * dt);
                N::ENTITY::SET_ENTITY_VELOCITY(g_horse, Vec3{ hFwd.x * stepSpd, hFwd.y * stepSpd, hVel.z, 0.0f });
                hSpd = stepSpd;
            }
        }
    } else if (g_horseRateOverridden) {
        N::PED::RESET_PED_MOVE_RATE_OVERRIDE(g_horse);
        g_horseRateOverridden = false;
        g_curHorseRate = 1.0f;
    }

    // ------------------------------------------------------------------------
    // 2. Horse Push Aura + Unanchor Nearby Objects!
    //    Casually shoves EVERY nearby NPC, Vehicle & unanchored Prop away from the horse!
    // ------------------------------------------------------------------------
    if (!s.arthurHorseCollisions) return;
    ++g_auraTick;
    if ((g_auraTick & 1) != 0) return; // Clean 30Hz aura check for NPCs & Vehicles

    const float auraR  = std::clamp(s.arthurHorseAuraRadius, 2.0f, 10.0f);
    const float power  = std::clamp(s.arthurHorseImpactForce, 0.5f, 3.0f);
    const float spdFac = std::clamp(0.75f + hSpd * 0.14f, 0.75f, 3.0f);

    // 2a. NPC Push Aura — Casually sends every nearby pedestrian ragdolling & flying!
    static ShviGuid s_pedBuf[64];
    int pedN = E::pools::getAllPeds(s_pedBuf, 64);
    for (int i = 0; i < pedN; ++i) {
        Ped npc(s_pedBuf[i]);
        if (!npc.valid() || npc == g_horse || npc == g_origHumanPed || !N::ENTITY::DOES_ENTITY_EXIST(npc)) continue;
        if (isOnHitCooldown(npc.lo)) continue;
        if (N::PED::IS_PED_IN_ANY_VEHICLE(npc)) continue;

        Vec3 np = N::ENTITY::GET_ENTITY_COORDS(npc, false);
        float dx = np.x - hPos.x;
        float dy = np.y - hPos.y;
        float dz = std::fabs(np.z - hPos.z);
        if (dz > 2.8f) continue;
        float d2 = dx * dx + dy * dy;
        if (d2 > auraR * auraR || d2 < 0.001f) continue;

        float d = std::sqrt(d2);
        float nx = dx / d, ny = dy / d;
        // Blend radial outward shove with horse's forward momentum for natural sweeping toss
        float px = nx * 0.75f + hFwd.x * 0.35f;
        float py = ny * 0.75f + hFwd.y * 0.35f;
        float pLen = std::sqrt(px * px + py * py);
        if (pLen > 0.001f) { px /= pLen; py /= pLen; }

        float launchH = std::clamp(11.0f * spdFac * power, 8.0f, 36.0f);
        float launchZ = std::clamp(5.2f * spdFac * power, 4.0f, 15.0f);

        N::PED::SET_PED_CAN_RAGDOLL(npc, true);
        N::PED::SET_PED_TO_RAGDOLL(npc, 1800, 3000);
        N::ENTITY::SET_ENTITY_VELOCITY(npc, Vec3{ px * launchH, py * launchH, launchZ, 0.0f });
        markHitCooldown(npc.lo, 0.45f);

        if (g_impactVoiceCd <= 0.0f) {
            playBankClip((g_rng() & 1u) ? Bank::Antagonize : Bank::Combat, s.arthurAudioVol);
            playBankClip(Bank::HorseSfx, s.arthurAudioVol * 0.70f);
            g_impactVoiceCd = 2.0f;
        }
    }

    // 2b. Vehicle Push Aura — Smoothly shoves, rocks & damages cars out of the horse's path!
    const float vehR = auraR + 1.3f;
    static ShviGuid s_vehBuf[48];
    int vehN = E::pools::getAllVehicles(s_vehBuf, 48);
    for (int i = 0; i < vehN; ++i) {
        Vehicle v(s_vehBuf[i]);
        if (!v.valid() || !N::ENTITY::DOES_ENTITY_EXIST(v)) continue;
        if (isOnHitCooldown(v.lo)) continue;

        Vec3 vp = N::ENTITY::GET_ENTITY_COORDS(v, false);
        float dx = vp.x - hPos.x;
        float dy = vp.y - hPos.y;
        float dz = std::fabs(vp.z - hPos.z);
        if (dz > 3.2f) continue;
        float d2 = dx * dx + dy * dy;
        if (d2 > vehR * vehR || d2 < 0.01f) continue;

        float d = std::sqrt(d2);
        float nx = dx / d, ny = dy / d;
        float px = nx * 0.80f + hFwd.x * 0.30f;
        float py = ny * 0.80f + hFwd.y * 0.30f;
        float pLen = std::sqrt(px * px + py * py);
        if (pLen > 0.001f) { px /= pLen; py /= pLen; }

        N::WORLD::ACTIVATE_PHYSICS(v);
        Vec3 curVVel = N::ENTITY::GET_ENTITY_VELOCITY(v);
        float shoveH = std::clamp(10.0f * spdFac * power, 7.0f, 32.0f);
        float shoveZ = std::clamp(2.2f * spdFac * power, 1.4f, 7.0f);

        N::ENTITY::SET_ENTITY_VELOCITY(v, Vec3{
            curVVel.x * 0.35f + px * shoveH,
            curVVel.y * 0.35f + py * shoveH,
            std::max(curVVel.z, shoveZ),
            0.0f
        });
        N::ENTITY::APPLY_FORCE_TO_ENTITY(
            v, 1,
            Vec3{ px * (4.5f * power), py * (4.5f * power), 1.8f * power, 0.0f },
            Vec3{ 0.0f, 0.85f, 0.35f, 0.0f },
            0, false, true, true, false, false);

        // Real vehicle damage proportional to speed & force
        float dmgScale = std::clamp(spdFac * power * 0.7f, 0.3f, 2.2f);
        float engHp = N::VEHICLE::GET_VEHICLE_ENGINE_HEALTH(v);
        float bodyHp = N::VEHICLE::GET_VEHICLE_BODY_HEALTH(v);
        N::VEHICLE::SET_VEHICLE_ENGINE_HEALTH(v, std::max(0.05f, engHp - 0.14f * dmgScale));
        N::VEHICLE::SET_VEHICLE_BODY_HEALTH(v, std::max(0.05f, bodyHp - 0.22f * dmgScale));
        N::VEHICLE::SMASH_VEHICLE_WINDOW(v, 6);
        if (hSpd >= 4.0f) N::VEHICLE::SMASH_VEHICLE_WINDOW(v, (g_rng() & 1u) ? 0 : 1);
        if (hSpd >= 8.5f) N::VEHICLE::SET_VEHICLE_TYRE_BURST(v, (int)(g_rng() % 4u), true, 1000.0f);

        markHitCooldown(v.lo, 0.40f);

        if (g_impactVoiceCd <= 0.0f) {
            playBankClip((g_rng() & 1u) ? Bank::Combat : Bank::HorseSpur, s.arthurAudioVol);
            playBankClip(Bank::HorseSfx, s.arthurAudioVol * 0.80f);
            g_impactVoiceCd = 1.8f;
        }
    }

    // 2c. Unanchor & Shove Nearby Objects (throttled cleanly to 15Hz, safe 96-object cap!)
    if (s.arthurUnanchorObjects && (g_auraTick % 4) == 0) {
        const float unanchorR = auraR + 2.5f;
        const float shoveObjR = auraR + 0.6f;
        static ShviGuid s_objBuf[96];
        int objN = E::pools::getAllObjects(s_objBuf, 96);
        for (int i = 0; i < objN; ++i) {
            Object obj(s_objBuf[i]);
            if (!obj.valid() || !N::ENTITY::DOES_ENTITY_EXIST(obj)) continue;

            Vec3 op = N::ENTITY::GET_ENTITY_COORDS(obj, false);
            float dx = op.x - hPos.x;
            float dy = op.y - hPos.y;
            float dz = std::fabs(op.z - hPos.z);
            if (dz > 3.5f) continue;
            float d2 = dx * dx + dy * dy;
            if (d2 > unanchorR * unanchorR || d2 < 0.01f) continue;

            // Unanchor object dynamically so it becomes live physics!
            N::ENTITY::FREEZE_ENTITY_POSITION(obj, false);
            N::ENTITY::SET_ENTITY_DYNAMIC(obj, true);
            N::WORLD::ACTIVATE_PHYSICS(obj);

            if (d2 <= shoveObjR * shoveObjR && !isOnHitCooldown(obj.lo)) {
                float d = std::sqrt(d2);
                float nx = dx / d, ny = dy / d;
                float shoveH = std::clamp(9.5f * spdFac * power, 6.5f, 26.0f);
                float shoveZ = std::clamp(3.2f * spdFac * power, 2.2f, 9.5f);
                N::ENTITY::SET_ENTITY_VELOCITY(obj, Vec3{ nx * shoveH, ny * shoveH, shoveZ, 0.0f });
                N::ENTITY::APPLY_FORCE_TO_ENTITY(
                    obj, 1,
                    Vec3{ nx * (3.5f * power), ny * (3.5f * power), 1.6f * power, 0.0f },
                    Vec3{ 0.0f, 0.25f, 0.25f, 0.0f },
                    0, false, true, true, false, false);
                markHitCooldown(obj.lo, 0.35f);
            }
        }
    }
}

} // anonymous namespace

void initDefaults() {
    // Staggered off Tick #1 — reloadAudioBanks() runs automatically on Tick 35 inside tick()
    // so boot never stalls GTA VI's script fiber on disk I/O.
}

bool isMorphedAsHorse() {
    return g_morphedAsHorse;
}

void tick(ShadesState& s, HudSnapshot& snap, Ped playerPed, Vehicle veh, Vec3 pPos, float pHeadingDeg) {
    (void)veh;
    if (!playerPed.valid()) return;
    // Stagger horse pool discovery off Tick #1; audio .wav banks load lazily on first Arthur use (0 ms boot I/O!)
    static int s_bootTicks = 0;
    ++s_bootTicks;
    if (!g_breedsPopulated && s_bootTicks >= 45 && spawner::isPoolsEnumerated()) refreshLiveHorseBreeds();
    if (!g_audioLoaded && (s.arthurMode || g_morphedAsHorse)) reloadAudioBanks();

    const float dt = 0.016f;
    pumpFinishedVoices();
    tickHitCooldowns(dt);
    if (g_hurtVoiceCd     > 0.0f) g_hurtVoiceCd     = std::max(0.0f, g_hurtVoiceCd     - dt);
    if (g_combatVoiceCd   > 0.0f) g_combatVoiceCd   = std::max(0.0f, g_combatVoiceCd   - dt);
    if (g_spurVoiceCd     > 0.0f) g_spurVoiceCd     = std::max(0.0f, g_spurVoiceCd     - dt);
    if (g_whistleCd       > 0.0f) g_whistleCd       = std::max(0.0f, g_whistleCd       - dt);
    if (g_interactVoiceCd > 0.0f) g_interactVoiceCd = std::max(0.0f, g_interactVoiceCd - dt);
    if (g_impactVoiceCd   > 0.0f) g_impactVoiceCd   = std::max(0.0f, g_impactVoiceCd   - dt);

    const auto& pad = g_arthurPad.poll(dt);
    const bool menuOpen = g_menuOpen.load();

    // 1. Arthur Mode Lifecycle (NEVER calls STOP_PED_SPEAKING so GTA VI Greet/Antagonize stays 100% intact!)
    if (s.arthurMode && !g_prevArthurMode) {
        g_prevArthurMode = true;
        g_schizoTimer = std::clamp(s.arthurSchizoInterval * 0.5f, 2.0f, 5.0f);
        playBankClip(Bank::Greet, s.arthurAudioVol);
        pushToast("Schizophrenic Arthur ON (" + std::to_string(g_totalWavCount) + " RDR2 clips) — H Whistle | Y/F Horse Morph");
    } else if (!s.arthurMode && g_prevArthurMode) {
        g_prevArthurMode = false;
        pushToast("Arthur Mode OFF");
    }

    // 1b. Recurring Schizophrenic Arthur Voicelines (active whenever morphed as Horse OR Arthur Mode ON!)
    if (s.arthurSchizoVoices && (g_morphedAsHorse || s.arthurMode)) {
        g_schizoTimer -= dt;
        if (g_schizoTimer <= 0.0f) {
            playRandomArthurSchizoLine(s.arthurAudioVol);
            float baseInt = std::clamp(s.arthurSchizoInterval, 3.0f, 25.0f);
            float jitter = 0.75f + static_cast<float>(g_rng() % 51u) * 0.01f;
            g_schizoTimer = baseInt * jitter;
        }
    }

    if (s.arthurMode || g_morphedAsHorse) {
        int curHp = N::ENTITY::GET_ENTITY_HEALTH(playerPed);
        if (g_prevPlayerHp > 0 && curHp < g_prevPlayerHp - 3 && curHp > 0 && g_hurtVoiceCd <= 0.0f) {
            playBankClip(Bank::Hurt, s.arthurAudioVol);
            g_hurtVoiceCd = 2.6f;
        }
        g_prevPlayerHp = curHp;

        if (!g_morphedAsHorse && N::PED::IS_PED_SHOOTING(playerPed) && g_combatVoiceCd <= 0.0f) {
            playBankClip(Bank::Combat, s.arthurAudioVol);
            g_combatVoiceCd = 6.5f;
        }

        if (!menuOpen && !g_morphedAsHorse && !N::PED::IS_PED_IN_ANY_VEHICLE(playerPed) &&
            pad.connected && pad.lt > 0.35f && !N::PED::IS_PED_SHOOTING(playerPed) && g_interactVoiceCd <= 0.0f)
        {
            if (pad.pressed(E::gamepad::kBtnX) && hasNearbyLiveNpc(playerPed, pPos, 12.0f)) {
                playBankClip(Bank::Greet, s.arthurAudioVol);
                g_interactVoiceCd = 1.6f;
            } else if (pad.pressed(E::gamepad::kBtnB) && hasNearbyLiveNpc(playerPed, pPos, 12.0f)) {
                playBankClip(Bank::Antagonize, s.arthurAudioVol);
                g_interactVoiceCd = 1.6f;
            }
        }
    } else {
        g_prevPlayerHp = -1;
    }

    // 2. Validate Live Horse & Emergency Safety Restore
    if (g_morphedAsHorse) {
        bool horseBad = !g_horse.valid() || !N::ENTITY::DOES_ENTITY_EXIST(g_horse) ||
                        N::ENTITY::IS_ENTITY_DEAD(g_horse) || N::ENTITY::GET_ENTITY_HEALTH(g_horse) <= 5;
        if (horseBad) {
            exitHorseMorph(s, true);
            g_horse = Ped{};
            g_horseName = "None";
            pushToast("Horse lost — safely restored human!");
        }
    } else if (g_horse.valid() && (!N::ENTITY::DOES_ENTITY_EXIST(g_horse) || N::ENTITY::IS_ENTITY_DEAD(g_horse))) {
        g_horse = Ped{};
        g_horseName = "None";
        g_pendingMorphToHorse = false;
    }

    // 3. Pending Auto-Morph / Live Breed Swap Retry
    if (g_pendingMorphToHorse) {
        ++g_pendingMorphTicks;
        Ped target = g_switchingBreed ? g_pendingBreedHorse : g_horse;
        if (!target.valid() || !N::ENTITY::DOES_ENTITY_EXIST(target)) {
            g_pendingMorphToHorse = false;
            g_switchingBreed = false;
        } else if (g_pendingMorphTicks >= 6 && (g_pendingMorphTicks % 2 == 0)) {
            if (tryEnterHorseMorph(s, playerPed, target, g_switchingBreed)) {
                g_pendingMorphToHorse = false;
                g_switchingBreed = false;
            } else if (g_pendingMorphTicks >= 36) {
                g_pendingMorphToHorse = false;
                g_switchingBreed = false;
                pushToast("Horse morph declined — stay outside on foot and try again");
            }
        }
    }

    // 4. Hotkeys
    bool keyF     = (GetAsyncKeyState('F') & 0x8000) != 0;
    bool keyH     = (GetAsyncKeyState('H') & 0x8000) != 0;
    bool keyC     = (GetAsyncKeyState('C') & 0x8000) != 0;
    bool keyJ     = (GetAsyncKeyState('J') & 0x8000) != 0;
    bool keyK     = (GetAsyncKeyState('K') & 0x8000) != 0;
    bool keyShift = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;

    if (!menuOpen && !s.sceneStudioCam && !s.freeCamEnabled) {
        if ((s.arthurMode || g_morphedAsHorse) && keyH && !g_prevKeyH) {
            summonOrSpawnHorse(s, playerPed, pPos, pHeadingDeg, false);
        }

        if (s.arthurMode && !g_morphedAsHorse) {
            if (keyJ && !g_prevKeyJ) interactNearbyNpc(false, s, playerPed, pPos);
            if (keyK && !g_prevKeyK) interactNearbyNpc(true, s, playerPed, pPos);
        }

        bool wantMorphToggle = (keyF && !g_prevKeyF) || (pad.connected && pad.pressed(E::gamepad::kBtnY));
        if (wantMorphToggle) {
            if (g_morphedAsHorse) {
                exitHorseMorph(s);
            } else if (g_horse.valid() && N::ENTITY::DOES_ENTITY_EXIST(g_horse)) {
                float d = vDist2D(N::ENTITY::GET_ENTITY_COORDS(g_horse, true), pPos);
                if (d <= 4.5f) {
                    if (!tryEnterHorseMorph(s, playerPed, g_horse, false)) {
                        g_pendingMorphToHorse = true;
                        g_pendingMorphTicks = 4;
                    }
                }
            }
        }
    }

    // 5. Active Reincarnated Horse: Speed Amplifier, Push Aura & Spur/Calm Audio
    if (g_morphedAsHorse && g_horse.valid() && N::ENTITY::DOES_ENTITY_EXIST(g_horse)) {
        updateHorseSpeedAndPushAura(s, pad, menuOpen, dt);

        if (!menuOpen && g_spurVoiceCd <= 0.0f) {
            bool spurPressed = (keyShift && !g_prevKeyShift) || (pad.connected && pad.pressed(E::gamepad::kBtnA));
            bool calmPressed = (keyC && !g_prevKeyC) || (pad.connected && pad.pressed(E::gamepad::kRightShoulder));
            if (spurPressed) {
                playBankClip(Bank::HorseSpur, s.arthurAudioVol);
                playBankClip(Bank::HorseSfx, s.arthurAudioVol * 0.75f);
                g_spurVoiceCd = 1.8f;
            } else if (calmPressed) {
                playBankClip(Bank::HorseCalm, s.arthurAudioVol);
                playBankClip(Bank::HorseSfx, s.arthurAudioVol * 0.70f);
                g_spurVoiceCd = 2.0f;
            }
        }
    } else if (g_horseCalledToPlayer && g_horse.valid() && N::ENTITY::DOES_ENTITY_EXIST(g_horse)) {
        float d = vDist2D(N::ENTITY::GET_ENTITY_COORDS(g_horse, true), pPos);
        if (d <= 3.2f) {
            g_horseCalledToPlayer = false;
            N::PED::RESET_PED_MOVE_RATE_OVERRIDE(g_horse);
            N::PED::CLEAR_PED_TASKS(g_horse);
            N::PED::TASK_STAND_STILL(g_horse, 12000);
        }
    }

    g_prevKeyF = keyF; g_prevKeyH = keyH; g_prevKeyShift = keyShift;
    g_prevKeyC = keyC; g_prevKeyJ = keyJ; g_prevKeyK = keyK;

    // 6. Update HUD Snapshot Telemetry
    snap.arthurActive = s.arthurMode || g_morphedAsHorse;
    snap.arthurDeadEye = false;
    snap.arthurHorseMounted = g_morphedAsHorse;
    snap.arthurHorseGait = 0;
    snap.arthurAudioCount = g_totalWavCount;
    if (g_horse.valid() && N::ENTITY::DOES_ENTITY_EXIST(g_horse)) {
        if (g_morphedAsHorse) {
            std::snprintf(snap.arthurHorseStatus, sizeof(snap.arthurHorseStatus),
                "%s (%.1fx%s)", g_horseName.c_str(), s.arthurHorseSpeedMult,
                s.arthurHorseCollisions ? " | AURA ON" : "");
        } else {
            float d = vDist2D(N::ENTITY::GET_ENTITY_COORDS(g_horse, true), pPos);
            std::snprintf(snap.arthurHorseStatus, sizeof(snap.arthurHorseStatus), "%s (%.0fm — Y/F Morph)", g_horseName.c_str(), d);
        }
    } else if (g_horseSpawning) {
        std::snprintf(snap.arthurHorseStatus, sizeof(snap.arthurHorseStatus), "Summoning Breed...");
    } else {
        std::snprintf(snap.arthurHorseStatus, sizeof(snap.arthurHorseStatus),
            "Ready (%zu live breeds)", g_liveBreeds.size());
    }
}

bool handleAction(ActionId act, ShadesState& s, Ped playerPed, Vehicle veh, Vec3 pPos, float pHeadingDeg) {
    (void)veh;
    switch (act) {
        case ActionId::ArthurWhistleHorse:
            summonOrSpawnHorse(s, playerPed, pPos, pHeadingDeg, false);
            return true;

        case ActionId::ArthurMountToggle:
            if (g_morphedAsHorse) {
                exitHorseMorph(s);
            } else {
                if (N::ENTITY::IS_ENTITY_IN_WATER(playerPed) ||
                    N::PED::IS_PED_SWIMMING(playerPed) ||
                    N::PED::IS_PED_SWIMMING_UNDER_WATER(playerPed)) {
                    pushToast("Move onto dry land before morphing into Horse!");
                    return true;
                }
                // Checks if selected breed changed — spawns new breed if so, otherwise morphs right into existing horse!
                summonOrSpawnHorse(s, playerPed, pPos, pHeadingDeg, true);
            }
            return true;

        case ActionId::ArthurSwitchBreed:
            if (g_morphedAsHorse) {
                spawnHorseBreed(s, pPos, pHeadingDeg, false, true);
            } else {
                if (g_horse.valid() && N::ENTITY::DOES_ENTITY_EXIST(g_horse)) {
                    N::ENTITY::SET_ENTITY_VISIBLE(g_horse, false);
                    N::ENTITY::SET_ENTITY_COORDS(g_horse, Vec3{ 0.0f, 0.0f, -500.0f });
                    g_horse = Ped{};
                }
                spawnHorseBreed(s, pPos, pHeadingDeg, true, false);
            }
            return true;

        case ActionId::ArthurDismissHorse:
            if (g_morphedAsHorse) exitHorseMorph(s, true);
            g_pendingMorphToHorse = false;
            g_autoMorphOnSpawn = false;
            g_switchingBreed = false;
            g_activeBreedHash32 = 0;
            if (g_horse.valid() && N::ENTITY::DOES_ENTITY_EXIST(g_horse)) {
                N::ENTITY::SET_ENTITY_VISIBLE(g_horse, false);
                N::ENTITY::SET_ENTITY_COORDS(g_horse, Vec3{ 0.0f, 0.0f, -500.0f });
                g_horse = Ped{};
                g_horseName = "None";
                pushToast("Dismissed Horse");
            } else {
                pushToast("No active Horse");
            }
            return true;

        case ActionId::ArthurGreetNpc:
            interactNearbyNpc(false, s, playerPed, pPos);
            return true;

        case ActionId::ArthurAntagonizeNpc:
            interactNearbyNpc(true, s, playerPed, pPos);
            return true;

        case ActionId::ArthurEquipOutlawKit: {
            if (g_morphedAsHorse) {
                pushToast("Restore human (Y / F) first to equip weapons");
                return true;
            }
            E::ScriptCtxGuard ctx;
            N::WEAPON::GIVE_WEAPON_COLLECTION_TO_PED(playerPed, data::kLoadoutKits[7].hash); // Sidearm
            N::WEAPON::GIVE_WEAPON_COLLECTION_TO_PED(playerPed, data::kLoadoutKits[2].hash); // Shotgun
            N::WEAPON::SET_PED_INFINITE_AMMO_ALL(playerPed, true);
            playBankClip(Bank::Combat, s.arthurAudioVol);
            pushToast("Equipped Arthur Outlaw Loadout!");
            return true;
        }

        case ActionId::ArthurReloadAudio:
            reloadAudioBanks();
            playRandomArthurSchizoLine(s.arthurAudioVol);
            pushToast("Loaded " + std::to_string(g_totalWavCount) + " RDR2 .wav clips from ShadesAudio");
            return true;

        default:
            return false;
    }
}

void shutdown() {
    spawner::cancelQueuedByCallback(&onHorseSpawnComplete);
    if (g_morphedAsHorse) {
        static ShadesState dummy;
        dummy = ShadesState{};
        exitHorseMorph(dummy, true);
    }
    stopAllVoices();
    PlaySoundA(nullptr, nullptr, 0);
}

} // namespace shades::features::arthur
