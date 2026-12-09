#include "scripthook_vi.h"
#include "nod_renderer.h"
#include "state.h"
#include "engine/crash_shield.h"
#include "engine/scene_log.h"
#include "ui/shades_ui.h"
#include "features/shades_features.h"

#include <windows.h>
#include <atomic>

static std::atomic<bool> g_shuttingDown{ false };
static std::atomic<bool> g_uiRegistered{ false };
static std::atomic<int>  g_renderInFlight{ 0 };
static std::atomic<int>  g_uiWarmupFrames{ 0 };

static void safeOnRenderFrame(const NodDrawApi* draw, const NodInput* input, void* user) {
    g_renderInFlight.fetch_add(1, std::memory_order_acq_rel);
    shades::engine::scene_log::beat(shades::engine::scene_log::Role::Render);
    if (!g_shuttingDown.load(std::memory_order_acquire)) {
        // Let ScriptHookVI's DX12 Present hook + Darner/DLSS Frame Gen settle for 30 frames
        // before emitting the first overlay vertices & backbuffer RTV barrier.
        if (g_uiWarmupFrames.load(std::memory_order_relaxed) < 30) {
            g_uiWarmupFrames.fetch_add(1, std::memory_order_relaxed);
        } else {
            shades::engine::scene_log::PhaseScope framePhase(shades::engine::scene_log::Role::Render, "ui.frame");
            shades::engine::crash_shield::runSlot(shades::engine::crash_shield::Slot::UiRender, [&]() {
                shades::ui::onRenderFrame(draw, input, user);
            });
        }
    }
    g_renderInFlight.fetch_sub(1, std::memory_order_acq_rel);
}

static void drainAndUnregisterUi() {
    g_shuttingDown.store(true, std::memory_order_release);
    if (g_uiRegistered.exchange(false, std::memory_order_acq_rel)) {
        if (shades::g_bridge && shades::g_bridge->unregisterUiCallback) {
            shades::g_bridge->unregisterUiCallback(&safeOnRenderFrame);
        }
    }
    // Wait cleanly for any in-flight DX12 Present frame to exit ShadesMenu.asi before FreeLibrary unmaps it!
    for (int i = 0; i < 150 && g_renderInFlight.load(std::memory_order_acquire) > 0; ++i) {
        Sleep(1);
    }
}

static void shadesScriptMain() {
    g_shuttingDown.store(false, std::memory_order_release);
    g_uiWarmupFrames.store(0, std::memory_order_relaxed);
    shades::g_bridge = shviGetHostBridge();
    shades::engine::crash_shield::install();
    shades::engine::scene_log::setThreadRole(shades::engine::scene_log::Role::Script);
    shades::engine::scene_log::init(shades::kShadesVersion);

    shviLog("[ShadesMenu] Boot 1: loadConfigIni");
    shades::loadConfigIni();
    shviLog("[ShadesMenu] Boot 2: initMenuTree (2 MB stack)");
    {
        // Explicit 2 MB stack thread so large menu trees never overflow ScriptHookVI's fiber stack
        HANDLE hInit = CreateThread(nullptr, 2u * 1024u * 1024u,
            [](LPVOID) -> DWORD {
                shades::ui::initMenuTree();
                return 0;
            },
            nullptr, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
        if (hInit) {
            WaitForSingleObject(hInit, INFINITE);
            CloseHandle(hInit);
        } else {
            shades::ui::initMenuTree();
        }
    }
    shviLog("[ShadesMenu] Boot 3: registerUiCallback");
    if (shades::g_bridge && shades::g_bridge->registerUiCallback) {
        shades::g_bridge->registerUiCallback(&safeOnRenderFrame, nullptr);
        g_uiRegistered.store(true, std::memory_order_release);
    }

    std::string initLog = std::string("[ShadesMenu] Initialized Shades v") + shades::kShadesVersion + " (100% verified SDK v1.0 build + CrashShield)";
    shviLog(initLog.c_str());
    shades::pushToast(std::string("Shades v") + shades::kShadesVersion + " loaded (Crash Shield Active | Press F4 / Ins)");

    while (!shviIsShuttingDown()) {
        shades::engine::scene_log::beat(shades::engine::scene_log::Role::Script);
        {
            // The phase is only set while inside our tick, so the hang watchdog ignores pauses and loading screens.
            shades::engine::scene_log::PhaseScope tickPhase(shades::engine::scene_log::Role::Script, "core.tick");
            shades::engine::crash_shield::runSlot(shades::engine::crash_shield::Slot::CoreTick, []() {
                shades::features::tickFeatures();
            });
        }
        WAIT(0);
    }

    drainAndUnregisterUi();
    shades::engine::crash_shield::runSlot(shades::engine::crash_shield::Slot::CoreTick, []() {
        shades::features::shutdownRestore();
    });
    shades::engine::scene_log::shutdown();
    shades::engine::crash_shield::uninstall();
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID lpReserved) {
    if (ul_reason_for_call == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        scriptRegister(hModule, &shadesScriptMain);
    } else if (ul_reason_for_call == DLL_PROCESS_DETACH) {
        // NEVER Sleep() or join threads under the Windows OS Loader Lock!
        // During process termination (lpReserved != nullptr), other threads and
        // dependent DLLs may already be torn down — skip cross-DLL teardown calls.
        g_shuttingDown.store(true, std::memory_order_release);
        if (lpReserved == nullptr) {
            if (g_uiRegistered.exchange(false, std::memory_order_acq_rel)) {
                if (shades::g_bridge && shades::g_bridge->unregisterUiCallback) {
                    shades::g_bridge->unregisterUiCallback(&safeOnRenderFrame);
                }
            }
            shades::engine::crash_shield::uninstall();
            scriptUnregister(hModule);
        }
    }
    return TRUE;
}
