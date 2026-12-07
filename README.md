# ShadesMenu

Mod menu and Scene Studio plugin (`.asi`) built on **ScriptHookVI** (C++20 / MSVC x64).

## Features
- **CrashShield:** Per-subsystem SEH isolation (`/EHa` stack-unwinding safe) + pattern-verified VEH guards.
- **Scene Studio:** 4-zone director workspace with 3D gizmos, FreeCam, spline camera sequencer, outliner, and `.scene` / `.shades.json` project save/load.
- **DirectRAGE & Spawner:** Live pool enumeration (vehicles, NPCs, animals, 26k+ objects), character swap, meta handling/weapon tuning, wardrobe/morphs, PTFX spooner, world macros (`.ms`), and session telemetry.
- **DX12 Overlay UI:** Multi-layout themes, global search, bookmarks, custom keybinds, and full XInput controller navigation.

## Building

Requires **Visual Studio 2022 Build Tools** (x64 MSVC) and the **ScriptHookVI SDK** (`scripthook_vi.h`, `natives.h`, `native_caller.h`, `nod_renderer.h`, `ScriptHookVI.lib`).

```powershell
# Default (uses sibling ..\ScriptHookVI_v1.0_Public_Release\sdk)
.\build.ps1

# Custom SDK / output paths (or set SHVI_SDK_DIR / SHVI_SCRIPTS_DIR env vars)
.\build.ps1 -SdkDir "C:\path\to\ScriptHookVI\sdk" -OutDir "C:\path\to\scripts"

# Debug build
.\build.ps1 -DebugBuild
```

## Optional Tools
- `tools/build_shades_data.py`: Compiles `vi-data` JSON datasets into `.spack` files (`python tools/build_shades_data.py <vi-data-dir> [out-dir]`, or set `VI_DATA_DIR`).
- `extract_arthur_audio.ps1`: Optional local helper to extract audio packs (`-Rdr2Dir`, `-ToolsDir`).
