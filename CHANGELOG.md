# Changelog

## v2.5.0 — 2026-12-09

The biggest update so far: a cinematic sequencer, a much safer menu core, a friendlier Scene Studio and a batch of new features sourced from the rage.tools GTA VI natives database.

### Crash fixes & stability
- **Resized vehicle crash fixed.** Entering a vehicle that was resized in the Scene Studio crashed the game. Resized scene vehicles now keep their doors locked. If someone ends up inside anyway, the vehicle returns to normal size until it is empty. NPCs are never seated into resized vehicles.
- **Current Vehicle Scale** now resets your car to 1.0x when you get out or switch cars. Warp-into-vehicle and seat-change actions refuse resized cars with a clear message.
- **Scene Studio panels no longer vanish.** The Sequencer panel raised an error that closed the whole workspace (the "details tabs disappear" bug). It is fixed, and an error in any single panel now only skips that panel for one frame.
- **Feature Guard.** If a menu option crashes, it is switched off and remembered across restarts, and the rest of the menu keeps running. Actions that fail twice are blocked.
- **Freeze blacklist.** Spawns or scripts that froze or crashed the game are recorded and blocked next time.
- **Scene Safe Mode and crash breadcrumbs** in `ShadesScene.log` make playtest crashes much easier to trace.

### Cinematic Sequencer (BETA)
- Keyframe timeline for cameras, scene items, time of day and events.
- **Add any Outliner item** as a track through a picker (vehicles, NPCs, animals, props, FX) or with one-click "+ Add Selected". Tracks whose item was deleted show as "(missing item)" and can be rebound.
- **Delete keyframes your way:** the selected key (Delete key), one channel, one group (Location, Rotation, Scale, FOV, Shake), everything at the playhead, the playback range, a whole track, or clear a track. Large deletes ask first.
- **Undo/redo** inside the sequencer (40 steps; a whole drag is one step).
- New tracks: **Scale**, **Visibility**, **Slow Motion**, **Text Cards** (subtitle, title, lower third with fades), and a **handheld camera shake** channel.
- Ease In / Ease Out / Ease In-Out, copy / paste / duplicate keys, snapping, a ruler in seconds or frames, previous/next key on `,` and `.`, tooltips and an empty-state guide.
- Saved inside scene projects. Older projects still load.

### Scene Studio
- **Dropdowns:** they stay on screen, close when you change tab or selection, no longer flicker when you clear their search, and support PgUp/PgDn/Home/End.
- **Details panel:** it resets when you select a different item, scrolls by the real content height, and is guarded against empty lists.
- **Confirmation prompts** for Clear Scene and Delete (Cancel is the default; works with keyboard and controller).
- **Content Drawer filter box**, tooltips, empty-state hints and higher-contrast text.
- **Water FX kit:** 12 fountain and water props, 23 looped water effects, and **Water & Waves** controls for sea level (-20 to +30 m) and wave strength (0–12). The ocean returns to normal when you close the workspace or clear the scene. These are visual effects, not swimmable water: GTA VI's water is baked into the map and cannot be moved.
- **Sharper asset previews:** preview pack v2 with 64 px pictures (was 40 px), smoother alpha edges and light sharpening, 1,471 previews in total. Old v1 packs still load.
- Looped fog and water effects no longer restart repeatedly while you drag an item.

### Main menu
- **Simple / Advanced mode.** Simple mode hides expert options and rewrites descriptions in plain English.
- **Encounters & Side Content:** a browser for 352 random encounters, stranger missions, robberies, gang hideouts, drug stash tips, activities and side jobs, with a safe launcher (stream timeout, confirmation if a mission is already running, Stop button).
- **Safe mission launcher** for story missions.
- **You Are Here:** shows your neighbourhood, city and county using 161 map regions.
- **Map Pins:** 8 named pins. Drop a pin, pin your waypoint, set a GPS route, teleport, show pins on screen. Pins are saved.
- New options from the rage.tools natives database:
  - **Player:** Health / Stamina / Special Ability buffs, Noise You Make, Stay Clean & Dry, Cops Overlook Me
  - **Weapons:** Keep Gun Raised Near Walls, Shoot Underwater
  - **Vehicles:** Engine Shield, Rigid Wheels, Damage You Take in Vehicles, Siren Chirp
  - **World:** Polite Pedestrians, Crowd Reaction Range, Snow Cover (Experimental, Advanced only)
  - **Radio / audio:** Mute My Character, Slurred Drunk Voice, Distant Police Sirens
  - Improved: "Clean Blood, Dirt & Wetness" now cleans your outfit and hair too; "Stealth Vehicle" also registers the car to you
- **UI polish:** the selection bar glides between row sizes, the footer shows what each key does on the highlighted row, and the bookmark and search empty states are friendlier.
- **Performance:** label lookups use a hash map, active-option counts are worked out once per frame, the HUD refreshes at 10 Hz while the menu is open, and there are fewer per-frame allocations.

### Known limitations
- Several new rage.tools options rely on community-researched natives. Their exact effect may differ in game.
- The Sequencer's Slow Motion track and the Studio's own slow-mo both change game speed, so avoid using both at once.
- Some water props may not stream everywhere; a message tells you when one fails.

---

## v2.0.2
- Expanded the NPC speech bank (235+ lines), added a Voice Take picker and an SEH speech probe, and fixed relationship HUD spam.

## v2.0.1
- Hardened release with the all-in-one installer package.

## v2.0.0
- Baseline public release.
