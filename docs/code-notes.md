# Code notes that aren't obvious

Facts about the code that you can't easily see from reading it.

## Topic index

| Section | What it covers |
|---|---|
| [Layout editor](#layout-editor) | Cover screen gestures, external displays, snapping and opacity in the layout editor. |
| [App screens](#app-screens) | The order of the cheat write queue and of Back in Settings, and how the app icon changes. |
| [Kotlin packages](#kotlin-packages) | Why the workers stay in `common/workers/`, and package names that two places share. |
| [Video filters](#video-filters) | Frame texture layout, filter pre-passes and color correction. |
| [Frame pacing](#frame-pacing) | Vsync pacing, GPU fences and the repeat skip. |
| [Core](#core) | A core fix, precise depth and the SporkGL mode of the Compute renderer. |
| [GBA core (mGBA)](#gba-core-mgba) | How `GbaCore` reads, paces, plays and saves a GBA game, its save states and rewind, and what a GBA session leaves out. |
| [Native events](#native-events) | The payload of each event from native code to Kotlin. |
| [Lua engine](#lua-engine) | What the engine gets from the emulator core (`LuaHost`), how the DS and GBA hosts read and write memory, and the calls a GBA game leaves out. |
| [Lua storage](#lua-storage) | The byte layout of the Lua storage blob. |
| [Frame samples and diagnostics](#frame-samples-and-diagnostics) | Perf frame sample fields, log threads, PGO dumps and save file lookup. |
| [Input and dual-screen devices](#input-and-dual-screen-devices) | Rumble, motion axes and menus on devices with two panels. |
| [Per-game settings during a game](#per-game-settings-during-a-game) | Which settings of the running game apply at once and which wait for its next start. |
| [Emulator control thread](#emulator-control-thread) | Which emulator calls leave the main thread, and in what order. |
| [Frame presentation](#frame-presentation) | Frame texture rows, the `presentFrame` arguments and the screen quad. |
| [Pokemon game state](#pokemon-game-state) | RAM offsets for each Pokemon game, touch screen moments, music and scene. |
| [WideMelon camera](#widemelon-camera) | Scene zoom rules, look-around, render resizes and the sun guard band. |
| [Depth effects (Lua post effects)](#depth-effects-lua-post-effects) | The depth camera, depth texture flags and depth of field focus. |
| [Desktop app](#desktop-app) | RetroAchievements threads, audio, icons and the library database. |
| [2D line format and compositor](#2d-line-format-and-compositor) | Line buffer, control word bits, wings, Comp1x, output cap, hi-res capture, filtered 2D and the 2D shadow renderer. |
| [Threaded 2D (`GPU_Threaded2D.cpp`)](#threaded-2d-gpu_threaded2dcpp) | The 2D job ring, held lines, barriers and capture read counts. |
| [OpenGL renderer](#opengl-renderer) | Shader layout, edge marking, floor seams, translucent passes and the texture cache. |
| [Compute renderer](#compute-renderer) | Buffer memory, driver bugs, dithering, tile buffer packing, the program cache and SporkGL additions. |
| [Vulkan renderer](#vulkan-renderer) | Its parts, the order of a frame, the waits between Vulkan and OpenGL, and errors. |
| [Frame interpolation (`GPU3D_HalfCamera`, Smooth 30 FPS)](#frame-interpolation-gpu3d_halfcamera-smooth-30-fps) | How Smooth 30 FPS builds the in-between scene and paces renders. |
| [WideMelon polygon list and savestates](#widemelon-polygon-list-and-savestates) | The `GP3W` savestate section and the wide polygon list. |
| [Debug log lines](#debug-log-lines) | The fields of each debug log line. |
| [Tools](#tools) | The wide check harness, test ROM runner, host tests and check tools. |
| [FreeBIOS](#freebios) | Where FreeBIOS hangs on purpose. |
| [Known issues left alone](#known-issues-left-alone) | Known races and small issues that we chose not to fix. |

## Layout editor

- The user plays on the folded cover screen in portrait, with gesture navigation. Touches that start in the side `systemGestures` insets don't grab items, so a side swipe is back.
- `LayoutEditorManagerView` is also used on external displays (`ExternalLayoutEditorPresentation`), so dialogs go through `showInCurrentWindow()` and icon tints are set in code, not `app:tint`.
- Snapping maths is in `LayoutEditorSnapping.kt` (pure functions). The grid origin is the editor's center. Revert goes back to the last Save, not to when the editor opened.
- Per-control opacity isn't applied in game (`RuntimeLayoutView.updateInputs()` overwrites it with the layout-wide opacity), which is why the opacity slider is screens only. A gamepad can't focus the pill or panel; the D-pad nudges instead.
- Backgrounds (`LayoutEditorBackgroundLoader`): Coil decodes a raster background at the background view's size, so the loader loads it again at each new view size, as it rasterizes an SVG one again. Coil keeps an `ImageView`'s last request and runs it again when the view is attached again, so the loader calls `dispose()` before it shows an SVG background or none. Coil applies a JPEG's EXIF orientation by itself; the game and the thumbnails get the same from `BackgroundDecoder.decodeRaster`.
- GBA mode (`KEY_LAYOUT_SYSTEM`): the add menu offers what `LayoutComponent.isUsedBy(GBA)` allows; `TOP_SCREEN` is the one screen ("Screen"), with 3:2 or Free and scale steps of 240x160. The editor uses no second display, as a GBA game does (`GbaScreenPlacement.showsPresentation`), so the variant it saves is the one the game looks up.

## App screens

- ROM icons (`RomIconProvider`): the memory cache keeps each DS ROM's loaded icon, its blank check, its tint (`iconTint`), and "no icon", for the life of the process; a library tile reads it in composition with no wait (`getCachedRomIcon`). "No icon" entries are forgotten each time a ROM scan ends (`RomListViewModel`), as a read can fail only for now; a found icon stays, in memory and on disk, until `clearIconCache`. A GBA game has no icon and does no I/O.
- Library covers and details (`RomMetadataSyncWorker`): RetroAchievements first, if there is a key, then `LibretroSync` fills the gaps from libretro's DS database (`libretro_game`, one row per ROM hash, a null name for "no match"). Matching goes by the header's game code, but only where the file name or banner title shares a word with the entry, since ROM hacks carry other games' codes (a patched Pokemon Black 2 has the code of Personal Trainer: Walking). Without that the whole ROM's CRC32 decides, which is kept in the row so the ROM is read once. The two DATs name games differently, so details join on the game code, with the same check for a shared word: prototypes and demos share codes with unrelated games.
- libretro's thumbnails: over a thousand box arts are git symlinks, and raw.githubusercontent.com answers those with 200 and the target's file name as text, so `LibretroClient` follows such a name inside the same folder. `thumbnails.libretro.com` has none for the DS (404). A 404 is stored as "missing" only once the run saved some image, so a block can't mark the whole library.
- A failed library sync waits 15 minutes or more for its next try. A scan that brings a new ROM hash replaces it while it waits (`policyForNewGames`); a scan without one, as at most launches, keeps it, so a rate limit isn't answered with more requests.
- Cheats: deletes and Undo restores run one at a time, in tap order, in a write queue (`CheatsViewModel.launchCheatWrite`). `viewModelScope` starts the job at once and the mutex is fair, so a job takes its place in the queue on the tap. The commit on Back queues last.
- ROM library scan (`FileSystemRomsRepository`): a file is read again only when its size or last change differs from its `rom_data.json` entry, or one of them is unknown or 0. A change to what the scan reads from a ROM (name, hash, system) reaches unchanged files only after the file changes or the cache is cleared. A ROM the listing left out is checked with `exists()` before it is dropped, since a provider can list a folder as empty or in part. The load at start publishes the cached entries before it lists the folders, so the first list of `getRoms()` can hold a ROM whose file is gone; until the listing ends and drops it, its launch fails with the ROM load error, or for a DSiWare title with the validation dialog before that (`checkDsiWarePreconditions`). The save file clash check asks for the files of its candidates (`findMissingRoms`), so such an entry does not block the other system's game. A start by URI (`getRomAtUri`, as from a home screen shortcut) does not wait for the scan when the URI is that of a library entry, its folder is a ROM folder now, and its file opens. Every other start by URI waits for a running scan to end: a file that does not open can be deleted, which gives the "ROM not found" error once the scan drops it, and an entry of an old folder can be about to move. Accepted: a file replaced under the same URI since the last scan starts with its cached entry, as from the library.
- ROM folder change (`FileSystemRomsRepository.addListedRoms`, `MovedRomMatching.kt`): the old entries stay in the library and in `rom_data.json` until the new folder is scanned. A scanned file takes over the entry with the same file name, size, system and RetroAchievements hash: its config, last play, play time, save state screenshots and homebrew script data. Screenshots or script data already kept under the new URI are left from a ROM that is no longer in the library, so the moved ones replace them; a game with none of its own leaves them. With an unknown size the hash alone decides, and with a blank hash the size. The scan of a folder change and each manual rescan then drop the other old entries (`selectRemovableOldRoms`), except when a folder could not be listed, when the listing has no game, or, for one entry, when a listed file of its name could not be read. The library load at start matches too, for a restored backup or an app killed during the scan, but drops nothing. A scan whose folder is no longer the one in the settings moves and drops nothing, as the next scan is waiting. Accepted: a DS hack that changes only data files has the original's header hash, so with the same file name and size it can take the original's entry when only one of the two is in the new folder. Accepted: a subfolder that lists as empty counts as empty. Home screen shortcuts keep the old URI, and `getRomAtUri` leads it to the library after a running scan ends: by the move a scan recorded in this process, else by the old file's path, or its name and size, while it can be read (a file whose name is unknown is never matched by size), else by the file name in the URI (`findRomByFilePath`). The last step runs only when the file can't be opened and its folder is no ROM folder now; a file that opens but holds no game gives the "ROM not found" error. Of several games with that name, the longest shared end of the path decides, then the same place in the chosen folder. If they still tie, an unreadable file gives the error, and a readable one starts the first game of its name and size, as the file itself would start without its library entry. Accepted: the only game with that name starts even if it is another game, as the unreadable old file can't be compared; this holds too for a launch from another app with a tree URI of a missing file.
- A game or a ROM details screen can hold a ROM's old URI after a folder change moved its entry. `MovedRomUris` leads the old URI to the new one until the process ends (only a scan writes it, as it compares name, size, system and hash; `getRomAtUri` does not record its guesses), for config, last-play and play time writes (`getLibraryRom`, `updateRomConfig`, `setRomLastPlayed`, `addRomPlayTime`), save state screenshots, homebrew script data, the check that refuses a save backup restore while the game runs, and the check whether a start is for the running game. New data kept by ROM URI needs the same lookup.
- Play time (`PlayTimeTracker`, in `AndroidEmulatorManager`): wall time from a game's start, without the time the emulator is paused, so fast-forward counts as real time and the firmware counts for nothing. A reset resumes the game natively, so it also resumes the clock. The time goes to `rom_data.json` at the stop, every 5 minutes (`PLAY_TIME_SAVE_INTERVAL`), and at a pause (pause menu, `onPause()`, a save or load of a state) once at least 30 seconds are unsaved (`MIN_PAUSE_SAVE`); a shorter time waits for the next write. A killed process therefore loses at most 5 minutes during play, and less than 30 seconds while paused. Not more often, since each write rewrites the whole library file and sorts the library list again, and each quick save and quick load pauses the game.
- Save states (`SaveStateActions.saveStateMutex`): each save or load holds one fair mutex from start to end: the pause, the slot file lookup, the state write or read (on `EmulatorControl`), the resume, and for a save the screenshot (delete, capture, PNG write). A slot delete and the slot listing take the same mutex. A quick load therefore finds the file a quick save before it made, two fast saves write one after the other, and a screenshot always shows the frame after its own save. The resume is skipped when another owner asked for a pause meanwhile (`pauseEmulator()`, which `onPause()`, the pause menu, Back, audio focus loss and the switch-ROM question call, or `onOpenRewind()`); that owner resumes the game when it closes, and `onResume()` after Home. The capture waits for the next emulated frame with the mutex held, so a listing asked while the game is paused before that frame waits until the game runs again. Exiting cancels the session scope, which can stop a save between the new slot file's creation and the state write and leave an empty slot file, as before the move to IO.
- Settings Back (`SettingsActivity`): the value panel closes first, then a page the open page opened, wherever the focus is (a page with nothing to focus leaves it on the main page). On two sides Back then moves the keys from the open page to the main page, and from there leaves Settings. On one side it goes from the open page to the main page, unless Settings was started on that page.
- App icon (`AppIconSwitcher`): each icon is an `activity-alias` of `RomListActivity`, one enabled at a time. `RomListActivity` itself is never turned off, as frontends (Cocoon) send it `ACTION_VIEW` by name. A task started from the launcher keeps the alias, not `RomListActivity`, in its base intent, and Android closes that task, a running game included, when the alias is turned off. So the change waits until the app is left with no game, layout editor or file picker open (`DualScreenLayoutController.canCloseTasks`). Android can take up to 10 s to act on it. Launcher taps still find the open task under either icon, as Android compares the alias's target.

## Kotlin packages

- `common/workers/` stays where it is: WorkManager stores each queued worker's full class name in its database on the device, so work queued before an app update that moved or renamed the class could no longer start.
- Two packages are named `migrations`: `migrations/` changes the app's own data files and preferences when the app version changes (`Migrator`), and `database/migrations/` holds the Room schema migrations. Their numbers are app version codes in the first and database versions in the second, and both have a `Migration7to8`.
- A missing `last_version` preference runs no migration (`Migrator`): Android starts with empty preferences when it cannot read their file, and the old migrations would then empty `layouts.json` and delete `controller_config.json`, which are already in the current format. The current version is stored instead, so later updates migrate from there. The files are in the current format only because no migration exists after version 42: a migration added later never runs on an install that loses its preferences before the first start after that update, because that start stores the new version.
- The Gradle module `common/` holds only `SuspendRunCatching.kt`, which `rcheevos-api` needs too. Its package, `me.magnum.melonds.common`, is also the name of the app's own `common/` folder, so an import from that package can come from either place.

## Video filters

- The frame texture is 256N x 386N at N× upscale: top screen v in [0, 192/386], a 2-row gap (never written), bottom screen [194/386, 1]. `screenBandFunctions()` (`ShaderChunks.kt`) clamps samples to the fragment's own screen.
- Every filter uses the real texture size except LCD and Scanlines, which stay on the 256x386 DS grid. (xBR2/Scale2x on the DS grid tore BW2's 3D-drawn overworld sprites at 2x.)
- A `VideoFilter` is a screen shader plus optional pre-passes (`FilterPrePass(source, scale, nativeResolutionOnly)`), run into FBOs by `VideoFilterPipeline`. MMPX = a 2x native-only pre-pass + Sharp. DS screen colors inserts `#define COLOR_CORRECTION` into screen shaders only, and GBA screen colors `#define GBA_COLOR_CORRECTION`, for GBA games only (`ScreenColors`); screenshots and thumbnails stay uncorrected.
- Phone screenshots are in Display P3 ("Vivid"), so measured colors won't match the color-correction formula exactly.
- Left alone: Scanlines isn't in the settings list (same upstream). Later candidates: xBR-lv2, SMAA, Lottes CRT (use the DS size for `res`).

## Frame pacing

- `app/src/main/cpp/renderer/FramePacing.h` (`DisplayVsyncTracker`, `VsyncFramePacer`, and `FramePacingState` with `addFrameLimitStep`, which the app's `emulate()` and the desktop's `EmulatorThread` share), `emulate()` in `EmulatorThread.cpp`, `FrameQueue::getPresentFrame`, the Choreographer renderers. 60 Hz lock: `EmulatorActivity.updateDisplayModeLock`.
- The Choreographer vsync callback runs on `FrameRenderThread`'s own looper, not the main thread: `FrameRenderCoordinator.startRendering` and `stopRendering` post to that thread, and it is the only writer of `DisplayVsyncTracker`. A present that runs past the next vsync delays that callback, and the tracker skips the long interval as a missed callback.
- Pacing only runs with no fast-forward, a recent vsync, and refresh/60 close to a whole number 1–4; otherwise it falls back to the old timer. Constants (0.5 ms grid offset, 2% clamp, 1/8 gain, P/2 tolerance) are untuned; re-check in a simulation if the logic changes.
- The presenter's waits on the emulator's frames are GPU-side (`eglWaitSyncKHR`), so nothing there makes the emulator thread wait for the GPU. That's the core's job: `GPU::ComputePace` (a fence per Compute render) and `GPU::GLPace` (a fence per OpenGL Blit, `GLRenderer::UpdatePace`/`WaitForPace`) hold the emulator thread while two frames are unfinished, fast-forward included. Capture readback maps already sync, so the pace waits only matter in frames without one.
- Repeat skip (`skiprepeat`, default on): `DSRenderer` doesn't draw or swap a surface when the frame presented is the one it last drew and nothing it draws changed, so SurfaceFlinger keeps that buffer. A new or invalid frame, a new or resized surface, a failed swap, a settings, layout or Lua effect change, and each game's first frame force a draw. The full list is in `docs/debug-switches.md`.
  - A repeat is cheap: `SurfaceBackRenderer` asks `DSRenderer.isUnchangedRepeat` before `eglMakeCurrent` when no surface callback came since the last vsync; `presentFrame` queues the render fence wait once per frame and context, and keeps the frame's present fence when every surface skipped (`FrameRenderCallback.RESULT_ALL_SKIPPED`), since nothing read the texture. `eglSwapInterval(0)` is set once per window surface, as EGL keeps it with the surface.
- Paused behind a menu or dialog (`EmulatorOverlayTracker`), the vsync callback stops after a present where every surface skipped, the emulator thread is parked and that frame is the newest pushed (`MelonEmulator.isPresentIdle`), and no WideMelon camera window is shown (its timers move it). The display keeps the last buffer, so the picture is the same. It starts again from `FrameRenderCoordinator.requestRedraw`, which every input of a surface's draw calls after a change: `DSRenderer`'s layout, settings, background and Lua effect setters, the `EmulatorSurfaceView` surface callbacks and size, `addSurface`, the camera's state and script request, and the last overlay closing. A check every 500 ms on the render thread also starts it if the emulator thread runs or pushes a frame while the menu stays open. `PRESENTIDLE` log lines mark each stop and start.

## Core

- The TWEWY fix (core `2385ca5d`) came from WatermelonDS's core commit `845587e0`; we left out its SPI save rework, extra jump-cycle changes and DSi SCFG changes. Old savestates log "section NDCF not found" once.
- Savestate 14.1: a DS-mode state holds 4 MB of main RAM (`MainRAMMask + 1`); a 14.0 state or a DSi-mode state holds 16 MB. The size follows the version in the state header, not the live RAM mask. In DS mode nothing reads or writes main RAM above `MainRAMMask`, so those 12 MB stay zero and need no copy. An older build refuses a 14.1 state ("state from the future").
- `NDS::NextEventTimestamp` caches the lowest timestamp of the scheduled events. It is not in the savestate: `DoSavestate` (on load) and `Reset` set it again. Code that changes `SchedList[i].Timestamp` or `SchedListMask` without `ScheduleEvent` or `CancelEvent` must call `UpdateNextEventTimestamp()`.
- `NDS::SkipHaltedSlices` (in `RunFrame`) jumps over 64-cycle slices while both CPUs are halted. It skips only slices whose edges stay where they were, and none in which a running timer would overflow, so IRQ times do not change. A GX engine with `FlushRequest` set counts as idle: it waits for VBlank after SwapBuffers.
- JIT code memory is a static array with 4 slices of 32 MB (`ARMJIT_Global`), reused across NDS objects. `Compiler::Reset` fills only the code written since the last reset; `~ARMJIT` resets too, so a reused slice holds the fill or zero (`UDF #0` on ARM64).
- Every write to a JIT block lookup table goes through `ARMJIT::SetLookupEntry`, so `ResetBlockCache` clears only the listed entries. A direct write to a table would survive a reset and could jump into new code. In DS mode the tables cover 4 MB of main RAM and have no DSi BIOS or NWRAM tables.
- Loading a save state does not write the state's save to the game's `.sav`: `CartRetail::DoSavestate` calls `Platform::SyncNDSSave`, and the `.sav` keeps its contents until the game saves again (see "A state load and the game's save").
- Precise depth (`video_precise_depth`, `GPU::PreciseDepth`, desktop `--precise-depth`):
  - Z-buffered vertex depth is `(Z * 0x800000) / W + 0x7FFE00` instead of GBATEK's `((Z * 0x4000) / W + 0x3FFF) * 0x200`, computed once in `GPU3D::SubmitPolygon`, so soft and Compute get it through `Polygon::FinalZ`.
  - OpenGL packs depth into 16 bits plus a shift, which drops up to 8 low bits; with the setting on, `GLRenderer`'s `PackDepth` puts them in spare bits of the attribute word and `kRenderVS` adds them back.
  - Off is bit-exact with the old code on all three renderers.
  - Latched at the polygon RAM swap with the view width (`GPU3D::PreciseDepthOn`) and kept per polygon (`Polygon::PreciseDepth`), not in savestates.
  - Nobody knows if the DS keeps more precision, which is why it's an opt-in enhancement.
  - Compute's DS-style Z interpolation (`InterpolateZZBuffer`, like soft's `Interpolator::InterpolateZ`) drops low bits too, so with the setting on its Z-buffer InterpSpans and Rasterise programs get an exact `InterpolateZPrecise`, inserted only then (sources with it off are unchanged); a toggle recompiles like ComputeOpt.
  - Soft still truncates. See `notes/plans/plan-precise-depth.md`.
- SporkGL (Video > Renderer, "SporkGL (Experimental)") is a mode of `ComputeRenderer`, not a renderer of its own (`GPU3D_Compute_Spork.cpp`).
  - Kotlin's `VideoRenderer.SPORKGL` (3) becomes `Renderer::Compute` with `ComputeRenderSettings.sporkGL` in `MelonDSAndroidConfiguration.cpp`, so every `Renderer::Compute` path covers it.
  - `MelonInstance::updateRenderer` sets `GPU::SporkGL` from that (or from the `sporkgl` switch) before any new renderer is made; `ComputeRenderer::UpdateSporkMode` reads it at every render, before the render's resize and compile, and in `SetRenderSettings` before new targets, so a scale change in the same apply builds only the new mode's targets and programs.
  - So switching between Compute and SporkGL mid-game keeps the renderer: turned on, Compute's work buffers are freed, then SporkGL's programs and targets are built in that render; turned off, SporkGL's programs and targets are deleted and Compute's next render allocates its work buffers again (`AllocComputeWork`).
- SporkGL's session fallback (`FailSpork`): no `GL_EXT_shader_framebuffer_fetch`, no fragment storage block, a program that doesn't build (`sporkgl=4` forces it), an incomplete framebuffer or targets that can't be made. One Warn line `SporkGL unavailable: <why>. Drawing with Compute`, release builds too, then Compute's passes (the same image) until `GPU::SporkGL` goes to 0. Per-render fallbacks to Compute's passes are in `SporkFallback`.
- SporkGL's vertex shader reads the polygons through a buffer texture (`SporkPolygonTex`) over `RenderPolygonMemory`. On Adreno 722 and 840 a plain `glBufferSubData` of that buffer overwrote the polygons while the last render's draws still read them: broken and missing polygons in big scenes (EXPAND, zoomed-out cameras). So in SporkGL mode `RenderFrame` gives the buffer new storage (`glBufferData` with no data) before the upload and attaches the buffer texture again. A barrier doesn't help; only new storage or a wait does.
- SporkGL's row bins (`GPU::SporkRowBin`, the `SporkRowBin` pass in `GPU3D_Compute_SporkShaders.h`) copy the y part of `BinPolygonFunction` (`GPU3D_Compute_shaders.h`) into `RowBinRange` instead of sharing it, so Compute's preprocessed programs stay the same. A change to `BinPolygon` must go into `RowBinRange` and `tools/rowbincheck` too, or SporkGL stops matching Compute where the path is on (every GPU by default).

## GBA core (mGBA)

- `GbaCore.cpp` (Android only, in the frontend library) is the only file that includes mGBA headers, and it gets mGBA's own compile definitions (`app/CMakeLists.txt`). It can't include our `Configuration.h` or anything that does (`debug/AudioDiagnostics.h`): mGBA's `mgba-util/configuration.h` has the same include guard, `CONFIGURATION_H`. Its checks against the DS audio constants sit in `MelonDS.cpp`.
- mGBA gets a defaults table only (`volume = 0x100`, `useBios` off), never `mCoreLoadConfig`, which reads and can write `config.ini`. With `ENABLE_VFS`, `useBios` on makes every reset look for `gba_bios.bin` in mGBA's config folder (`mCoreConfigDirectory`, which calls `mkdir`); off, the built-in BIOS runs as before. `GbaCore` calls `mCoreConfigMap` and `loadConfig` itself, not `mCoreLoadForeignConfig`, whose folder mapping calls `mCoreConfigDirectory` too. Its log lines go through `DebugLog::logCoreMessage`'s budgets; debug-level lines are dropped.
- The save: the `.sav` is read whole into a `VFileMemChunk` given to `loadSave`. A file over 128 KiB + 16 (the largest GBA save plus clock data) is refused and left untouched, and the game does not start. That limit bounds the read; it does not keep a DS save out, because many DS saves are 512 B to 128 KiB. `SaveFileClash` is what keeps a DS and a GBA game off one `.sav`. After a game write, mGBA's `savedataUpdated` callback, and the destructor before `unloadROM` while mGBA's dirty flag is set, hand the whole image to a `SaveManager`, which writes it through the platform file access. So no SAF descriptor is memory-mapped for writing. The file holds what mGBA keeps: the save, plus 16 bytes of clock data for games with a real-time clock.
- The ROM is opened with `Platform::OpenFile` and handed to mGBA as `VFileFromFD` on a `dup` of the descriptor; mGBA maps it read-only.
- Audio: after each frame `mAudioResampler` takes mGBA's buffer at the rate the game set and writes to a 2048-frame 48 kHz ring at `48000 / skew`; the ring has the DS ring's size, so the output callback's fill targets hold. The frame is 228 lines at 59.7275 Hz, so 60 fps pacing runs it 0.46% fast and the skew absorbs it.
- Video: mGBA writes 32-bit pixels with red in the low byte and alpha 0. The presenter reads the frame texture as BGRA and blends with alpha, so before each upload `GbaCore` writes each pixel into its own `uploadBuffer` with red and blue swapped and alpha 255. mGBA's own buffer stays as mGBA left it: its renderer skips rows that did not change, so a change made in place would be undone on those rows the next frame.
- Keys 0-9 are the same bits on the DS and the GBA; `GbaCore` latches them and applies them before `runFrame`, on the emulator thread. Higher keys (the lid) are dropped.
- Save states: `EmulatorCore` gives `MelonDS.cpp` a state as bytes (`serializeState` into a buffer of `getMaxStateSize`, `deserializeState`), so the slot files, rewind and the slot screenshot take one path for both systems. A DS slot file is melonDS's own state, byte for byte as before; its buffer is melonDS's default 32 MB and a larger file is refused (`getMaxStateFileSize` is the same for the DS). A GBA slot file (`<rom name>.gba.ml0`-`.ml8`, `SaveStateFileNames`) is `GbaStateFile`: `MLGB`, version 1 (u16), section count (u16), then per section a 4-letter id, offset and length (u32, from the file start, little endian). Version 1 writes `CORE` (mGBA's `GBASerializedState`, 397,312 bytes, at offset 44), `SAVE` (the save memory; before the game has a save type, the save file as mGBA holds it, so 0 bytes for a new game) and `RCHV` (the RetroAchievements progress, see "GBA RetroAchievements"). A file from before `RCHV` has only the first two, with `CORE` at offset 32, and still loads. A reader skips ids it does not know, so a later section needs no new version, and an older build reads a file with `RCHV`: a load reads files up to the largest state plus 1 MiB, and copies `CORE` to an 8-byte boundary before mGBA reads it, since mGBA's word loads can fault on an unaligned address on 32-bit ARM and a section can start anywhere. A wrong magic, version, size or a table pointing outside the file is refused before mGBA sees it; mGBA then checks the game and the BIOS before it changes anything, so a refused load leaves the game running as it was.
- A state load and the game's save, the same on both systems: the state carries the save memory and the game sees it at once, but the `.sav` keeps its old contents until the game saves again, which writes the whole save memory as it is then. A save the game made before the load is written to the `.sav` first, and the writer is idle when the load returns, so the app's backup after a state load copies a finished file. On the DS `SaveManager::SyncFromState` does this. Rewind loads the same way, so it never writes an older save to the `.sav`.
- On the GBA, mGBA's live save memory is always `GbaCore`'s `saveFile`, and `GbaCore` writes the `.sav` exactly when the game wrote to save memory: the `savedataUpdated` callback fired, or mGBA's dirty flag is set at a flush point (before a state load or rewind, a reset, or `unloadROM`). A write copies the whole live image. It does not compare images: after a load the `.sav` and the live memory differ, so a game save of the state's own bytes must still be written, and mGBA grows and pads `saveFile` without a game save (`_ensureEeprom` on an EEPROM read, `_flashSwitchBank` to bank 1, `GBASavedataInitSRAM` on an SRAM read while the type is unknown), which must not be written. Every game write sets the dirty flag: SRAM stores (16 and 32-bit go through `GBAStore8`), Flash program and erase, EEPROM writes. `GBAPatch*` does not, and it can write SRAM as well as ROM, RAM, VRAM, palette and OAM. Only the debugger and the cheats call it, and a GBA session has no debugger. The cheats call it only at ROM addresses: a ROM patch (raw `XXXXXXXX:YY` at `0x08000000`-`0x0DFFFFFF`, where `GBAPatch*` writes the ROM buffer, not EEPROM; GameShark and Action Replay patch codes at `0x08000000`-`0x09FFFFFE`) and a master code's hook breakpoint (`0x08000000`-`0x09FFFFFF`). Every other cheat write is a bus write. So turning cheats on or off never writes the `.sav`; a cheat that writes save memory goes through the bus and sets the dirty flag as a game write does. A new game that never saves leaves its 0-byte `.sav` untouched.
- A flush point settles a pending save as mGBA's cleanup (`GBASavedataClean`) would (`writePendingGameSave`): `GBASavedataRTCWrite` stores the clock data (16 bytes after the save, only when mGBA gave the cartridge a clock), the dirty flag is cleared, and the whole image goes to the writer. mGBA writes the clock data only in that cleanup, so without it a save followed at once by an exit or a load had no clock data or a stale one. The reset needs it first: `core->reset` (`_GBACoreReset`) re-inits the clock (`GBAOverrideApply`, `GBAHardwareInitRTC`, then `GBASavedataRTCRead`) before `GBAReset` sets the frame counter to 0, so a dirty flag left set ends the 15-frame wait at frame 0 (unsigned wrap) and writes zeroed clock data.
- A load or rewind (`deserializeState`) settles a pending save and waits for the write (`FlushSecondaryBuffer`), so the dirty flag is clear and no wait can later write the state's save. A typed state whose `SAVE` length is not its type's size is refused before mGBA changes anything (the state stores the type as a byte, so "not known yet", -1, reads as 255). It runs mGBA's `loadState`, then makes the live save memory the state's bytes and nothing else (`restoreStateSave`): a typed save is cut to the type's size, an untyped one to the `SAVE` length, and `savedataRestore` with write-back copies the bytes in. A state of a smaller type (EEPROM 512 B, Flash 64 KiB) would otherwise leave the later session's bytes past its own, and mGBA's next growth would skip its 0xFF fill and show them to the game. A memory file keeps its buffer when it shrinks, so mGBA's mapped pointer stays valid. The clock data stays the file's after any load, typed or not: a load restores the clock registers but not `lastLatch`, so the state's would give a wrong offset. It is read before the load where mGBA reads it (`GBASavedataSize & ~0xFF` of the current type, only when mGBA gave the cartridge a clock and a save comes before it), so a padded `.sav` from another tool is read right. It goes back through `GBASavedataRTCWrite` for a typed save, which re-maps if the file grows, and as a plain write at the untyped file's last 256-byte boundary, where nothing is mapped. A state with an empty `SAVE` (taken before a new game had a save type) keeps the current save memory: mGBA forgets the type and the game detects it again from `saveFile`.
- A load, rewind, reset or exit in the middle of a save that takes several frames writes the half-written image, and the game never finishes it; the DS path and mGBA do the same.
- mGBA's mask (`savedataRestore` without write-back, `loadTemporarySave`) is not used: a later `loadState` that changes the save type calls `GBASavedataInit`, which closes the real file (`saveFile`, a use after free); the 15-frame cleanup unmasks and writes the state's save to `.sav` by itself, and after a rewind it fires at once because the frame counter goes back; a game save made while masked never reaches `saveFile`, and a reset or `unloadROM` drops it.
- GBA rewind: `GbaCore` owns a `RewindManager` with buffers of a whole state file (593,980 bytes, the largest save and progress included) and a 240x160 screenshot (153,600 bytes); the default 6 states take 4.5 MB. A capture runs on the emulator thread after the frame and copies the frame just presented (`uploadBuffer`) as its screenshot. A slot screenshot is the same copy into the app's screenshot buffer when `takeScreenshot` asks; neither uses the GL readback. Both copies get the scripts' drawings when "Show script drawings in save state pictures" is on (`GbaCore::copyScreenshot`, see "Lua engine"). mGBA's own rewind is not used.
- GBA cheats: the Cheats screen and the custom database are the DS ones, with no schema change. A GBA game's `game` row is keyed by its game code and the CRC32 of the whole ROM, which mGBA computes at load (`GbaCore::getRomCrc32`), not by the header: a ROM hack keeps its base game's header, and the base game's RAM codes would write wrong RAM in the hack and reach its save. So `EmulatorViewModel.getRomInfo` gives no GBA key until the core is loaded, the cheats go on after the launch, and a changed ROM file (a hack update) leaves its cheats behind. `GbaCheatCode.lines` reads a stored code as mGBA lines (`XXXXXXXX:YY`, `XXXXXXXX YYYY` CodeBreaker, `XXXXXXXX YYYYYYYY` GameShark or Action Replay, by autodetect). mGBA has no locks, so only the emulator thread makes mGBA cheat calls. `setupGbaCheats` does not pause it: the app passes the list with the CRC32 it was read for, `MelonDSAndroid::setGbaCheats` drops it under `presentationMutex` (which `destroyInstance` takes to free the core) when no GBA core is loaded or its CRC32 differs (a call that outlived its session, or a fast switch to another game), else `GbaCore::setCheats` puts it in a slot under its own lock, the latest list wins. At the start of its next `runFrame` the emulator thread takes the list (`applyPendingCheats`); a list set while the game is paused acts when it runs again, and one still waiting at exit goes with the core. Reset, state load and rewind run mGBA code on another thread only while the emulator thread is parked, which is never inside `runFrame`. The apply rebuilds every set, one per cheat, so autodetect fixes the code type per cheat; a cheat with a line mGBA refuses is dropped and counted in the log line "GBA: N cheats on, M not read". A set comes off last first: disabled and refreshed (`mCheatRefresh` puts its ROM patches back), `mCheatRemoveSet` (clears its hook breakpoint), then `mCheatSetDeinit`. `mCheatDeviceClear` is not used, since it leaves both in place. Two cheats with the same master code share one hook, as mGBA's own `copyProperties` does, because a second breakpoint at the same address would keep the first one as the game's opcode and the game would stop there. A new set acts at the next frame end, or at its hook; the device and its ROM patches stay across a reset and a state load, and are not in save states. Risks no code guards: a raw code that writes save memory (`0x0E...`) every frame keeps mGBA's dirty wait from ending, so game saves reach the `.sav` only at a flush point; a conditional code that reads `0x0E...` can make mGBA pick SRAM before the game sets its save type; and a game saves what a cheat changed (the start backup is the way back). "Import cheat file" on a GBA game's folder list reads mGBA's `.cheats` and libretro's `.cht` (`GbaCheatFileParser`, with mGBA's rules: a cheat starts at its `# name` line, the `!` lines before it only set options) into one new custom folder named after the file; every cheat comes in off, the `!PARv3` style type hints are dropped since the core autodetects per cheat, a code `GbaCheatCode.lines` refuses skips that cheat, and a folder of the same name stops the import, so a second import of a file adds nothing.
- GBA RetroAchievements, native side: `GbaCore` owns a `RetroAchievementsManager`, which reads memory through a `MemoryPeek` function; the DS one is `peekDsMemory` in `MelonInstance.cpp`. `MelonDS.cpp` routes the four RetroAchievements calls through `EmulatorCore`. The GBA peek (`GbaMemoryPeek`, no mGBA headers) reads the rcheevos GBA map byte by byte: `0x00000`-`0x07FFF` IWRAM, `0x08000`-`0x47FFF` EWRAM, `0x48000`-`0x57FFF` the save memory from offset 0. That is how mGBA's libretro core maps it, which the sets are made against: `GBA_REGION_SRAM_MIRROR`, not `GBA_REGION_SRAM`, which for Flash 1M is the switched bank. A save byte past the save's size, and every save byte before the game has a save type, reads 0 (RALibretro shows the loaded file there); from `0x58000` up is unmapped. A read that starts in one region takes the next region's bytes. The IWRAM and EWRAM pointers are taken once in `loadRom`, since mGBA frees them only at deinit. The save pointer is fetched again before each `FrameUpdate`, on the emulator thread, since mGBA re-maps it on type detection, growth and state load; it is never read on another thread or through the bus (a bus read of `0x0E000000` makes mGBA pick SRAM). So the GBA rich presence is formatted on the emulator thread every 60 frames into a 512-byte buffer under its own lock, and `getRichPresenceStatus` returns a copy; the DS still formats it on the asking thread. `reset` resets the runtime. The progress (rcheevos' sized progress bytes) goes in the state's `RCHV` section, at most 64 KiB; a larger one is left out, with one log line a session. A load applies it after mGBA's `loadState` and the save restore, in `loadStateFile`, so a slot load, a rewind and a script's `melon.state.load` all restore it; a script's `melon.state.save` holds it as a slot state does. Progress from a file goes through `isProgressWellFormed` (`retroachievements/ProgressCheck`) before rcheevos reads it, on both systems and in the desktop's `rc_client` handler path: rcheevos' reader trusts the chunk lengths and a variable count, so a crafted section could loop forever or read gigabytes past the bytes. It checks the marker, each chunk inside the section and 4-byte aligned, the fixed part of each known chunk, the variable count against its chunk, and a final `DONE` chunk whose MD5 matches. A chunk's set-driven part (hit counts per condition) is not checked, so a crafted chunk with a matching hash can still make the reader take up to a few bytes per condition of the loaded set past that chunk. A missing (an older file), empty, too big or refused section resets the runtime and the load still succeeds, since mGBA has already changed the game; it is logged only while a set is loaded. A DS state without `RCHV` still fails to load, as before. A set load logs one line with the counts and the progress size.
- GBA RetroAchievements hash (`Rom.retroAchievementsHash`): the MD5 of the whole ROM file, or of the whole `.gba` entry in a zip or 7z, as rcheevos' rhash computes it for console 5 (no header or patch handling). A file over 32 MiB, the largest cartridge, gets a blank hash, so no match and no achievements. The library scan computes it in `GbaRomFileProcessor` and `CompressedRomFileProcessor`. Every app start rescans every file, so `GbaRomHashCache` (`filesDir/gba_rom_hashes.json`, at most 8192 entries and 4 MiB) keeps each hash by URI with the file's size and last change, of the archive for a zip or 7z; a change of either hashes the file again, and a broken or oversized cache file reads as empty. A blank hash is kept too. The manual match lists only the ROM's system: RetroAchievements consoles 18 and 78 for a DS ROM, 5 for a GBA ROM (`RAGameListCache.consoleIds`). The game list moved to `ra_game_list_v2.json` when GBA joined it, since the old file had no GBA games and was kept 30 days; the old file is deleted.
- Kotlin: `Rom.system`; `rom_data.json` entries without `system` are DS. A GBA session (`EmulatorSession.isGbaSession()`) has no wide view or screen swap (on a device with two built-in panels, Swap screens moves the game instead, see "Game screen"). It has RetroAchievements as a DS session does, and the same hardcore rules: `EmulatorSession` blocks state loads, rewind, cheats and Lua scripts for both systems while hardcore is on and the user is logged in, and ROM details shows a GBA game's scripts as blocked by hardcore as it does for a DS game. ROM details shows a GBA game the Config, Mods and RetroAchievements tabs, as for a DS game. Its scripts come from the Mods tab, which shows only the Lua part for a GBA game (no WideMelon) and offers GBA layouts to `type=layout` options and `set_layout`; `loadGbaRom` sends them with `setupLuaScripts` after `setupGbaEmulator` and before `startEmulation`, since `GbaCore::start` loads them. `SaveFileClash` refuses to start a DS or GBA ROM while a ROM of the other system with the same base name (any case) is in the same save folder, because both would use one `.sav`; both stay refused until one is renamed. Every launch path checks it: the ROM list and ROM details validate first, and `EmulatorActivity` validates again for every launch, shortcuts and `ACTION_VIEW` included.
- Layout: a GBA game uses a GBA layout (`LayoutConfiguration.system`, stored in `gba_layouts.json`, picked with `gba_layout_id` unless the ROM has its own layout id). `UILayoutProvider` shows a saved variant as saved. For a variant the player never saved, and for the GBA default, it builds the built-in GBA layout (`DefaultLayoutBuilder.buildGbaLayout`) with no background; a variant with only a background gets the built-in buttons over that background. The built-in layout keeps the buttons off the picture in one of two ways, whichever gives the wider picture: the picture at the top with the buttons below it (portrait, and near-square windows such as a foldable's inner screen), or the picture between two 140 dp button columns (landscape phones), which needs a window at least 278 dp high. When the wider of the two is under half the width the window allows, the picture is fitted to the window and the buttons go over it. While the game's buttons (D-pad, A/B, L, R, Start, Select) are all hidden, by the controls toggle or a connected controller, `RuntimeLayoutView` reports it through the view model to `UILayoutProvider`, and the GBA layout is built again with the picture fitted to the window. The utility buttons that can still show go in a column at the bottom of the bar left of the picture, else in a bar above it, else over its top. On a window narrower than 3:2 with room for it, such as a 4:3 panel, the utility row is directly below the place of that larger picture in both states, so the controls toggle stays in place; Select and Start are below the row, or above it where the bar is too low for both. A picture that is already full width, such as in portrait, keeps its layout.
- Game screen: on a device where `SecondaryDisplaySelector.getSecondScreen` finds a presentation display other than display 0, the emulator shows no `ExternalPresentation` during a GBA game, so the other display is free for another app (`GbaScreenPlacement`). The pause menu, rewind window, performance overlay and toasts then use the game's window. With two built-in panels (`BuiltInPanels`: top = display 0), the game runs on the one the setting GBA game screen names (`gba_game_screen`, `top` or `bottom`; any other value reads as top). With an external monitor instead, a GBA game from our UI starts on display 0 and one that another app starts stays where it is.
  - Android (seen on the Duo) reuses a singleTask task from any display when the task's base intent is the emulator's, as in a GBA game's own task, and moves it to the start's display: after another app's start onto display 0, a game from display 2 asks "Stop emulation?" on display 0 and stays there after No. A task with another base, such as the library's, is reused only on the start's display; a start on another display makes a second task and `EmulatorActivity`. So a second instance hands its start to the live one in `onCreate()` (`GameTaskStarter.handOverToLiveEmulator`) and finishes before its view model exists. When the live emulator is on another display, it starts the same intent again there, with only the read grant flag, because the sender's read grant ends with the activity that received it; a start on the live emulator's own display (which could reach the new instance itself), one already handed over once, or one that fails goes to `handleLaunchRequest` (in `launch/StopQuestion.kt`) directly. A start of the running game while "Stop emulation?" is open closes the question as No does. OK, No and that start end the question's state at once, not in the dialog's posted listeners, which act only for the dialog that is still `StopQuestion.stopQuestion`; `onDestroy()` dismisses an open question.
  - Screen choice: a start from our UI goes straight to the chosen screen, or to the other one while the chosen panel is off (each panel can sleep on its own). No move goes to a panel that is off. Every other way a GBA session can begin (another app's start, a game that replaces the running one) is checked one time per session, when the game runs, the activity is resumed and "Stop emulation?" is closed, and moved if it is on the other panel (`GbaScreenMover.moveNewGbaSessionToItsScreen`). `EmulatorViewModel.screenCheckedSession` holds the checked session, so a recreated activity does not undo the player's own move. "Move to other screen" in the pause menu and the Swap screens hotkey move the running game and do not change the setting.
  - The move (`DualScreenLayoutController.moveEmulator`) is a start of `EmulatorActivity` without launch arguments and with a launch display, which `onNewIntent()` ignores; the activity, its view model and the game go on. It works only in a task whose base intent is the emulator's. In the library's task the same start makes a second emulator, so there the task's base intent moves the task. `getAppTasks()` does not list the game's task after a library beside the game closed, so the base intent then comes from `getRunningTasks()`. On the Duo the first right frame comes after about 120 ms.
  - Companion app (`companion_app`, a package name, empty for none; `CompanionApps`): on the player's own move, not on a new session's move, the app's launch intent starts on the screen the game leaves, which brings its open task there. Our app cannot see whether it is open, so the move also opens a closed one. The start makes the companion the app in use, so 400 ms after the move `moveTaskToFront` on our own task gives the keys back to the game. Once in a while the focus does not come back after that request (seen on the Duo with a library under the game), and an app can come to the front later, so the game asks again every 200 ms until it is the top resumed activity, up to 1.5 s after the move. The game does not take them when it is no longer resumed or "Stop emulation?" is open. A touch on the companion before that looks the same as its start, so the focus still goes back one time. An app that is gone or refuses the start only leaves a debug log line.
  - About 1 in 10 moves to display 0 leave the window without key focus (seen on the Duo), and a tap does not bring it back. Only key-up events and Back still arrive, so Back is no test for it. `GbaScreenMover.repairLostFocus` sets `FLAG_NOT_FOCUSABLE` for 50 ms when none of our windows has the focus but Android counts the activity as the top resumed one. It runs 400 ms after a move and 400 ms after the activity becomes the top resumed one again. An app on the other screen that the player touched is the top resumed one, so it keeps the focus until the player returns to the game.
  - A DS game, the firmware or a ROM whose system is not known yet (a start by URI) that replaces a GBA game on the bottom panel starts in a task of its own on display 0 (`GameTaskStarter.leavesBottomPanel`), because on display 2 it would get one panel only. `isReplacedByNewGame` keeps the controller from treating that finish as a game exit.
  - From the ROM list or ROM details, `RomLauncher` starts a GBA game on its screen with `KEY_FROM_LIBRARY`, after closing the library task (`finishAndRemoveTask` first, so the game gets a task of its own even on the library's display: a task whose base is the ROM list would make the app icon bring back only the game). A start from our UI while an emulator is alive (`RomLauncher`: ROM list, ROM details, firmware, the `ACTION_VIEW` trampoline) passes the live emulator's display, so it is not moved while it asks "Stop emulation?"; with no live emulator everything else gets `defaultDisplayLaunchOptions`, as before.
  - A game start, DS or GBA, from outside our UI (a shortcut, a frontend) on a device with a second screen moves to a task of its own when it lands in a task the library started (`GameTaskPlacement.startsInOwnTask`). The emulator is singleTask with the app's affinity, so Android puts such a start into our task on the same display. That task keeps the library's base intent after the library is gone, and the launcher icon on the other display matches it and brings the whole task, game included, there. A start that this rule made (`KEY_OWN_TASK_RESTART`) does not move again, so a task that Android did not remove (screen pinning) cannot loop. A start that would need a read grant on its URI that the app does not hold stays where it is.
  - When a GBA session starts or its game changes display (`GbaScreenMover.reportFreeScreen`, keyed by session and display, one frame later, only while started and not asking to stop), `DualScreenLayoutController` closes each menu task of ours visible on another display (not one with a layout editor in it, not one whose root is not ours, such as shortcut setup in the launcher's task). A library the player opens later stays: the app icon then adds `RomListActivity` over the game's task, which opens a library in its own task on the display beside the game (`openLibraryBesideGbaGame`, or brings forward a library already there) and finishes. While "Stop emulation?" is open, a further start replaces the start it answers instead of opening a second question.
  - When a GBA game started from the library exits with nothing of ours under it in its task and no library visible or on the game's own screen, the controller opens the library with the launcher's intent on display 0; with the dual-screen layout on, the usual focus step moves it to the lower panel. `isTaskRoot` can't be used: a finishing activity is never its task's root. A game from a shortcut or a frontend exits to whatever was there before.
  - `onStart()` sets its own flag first, since the lifecycle registry moves only after it returns. A task that Android moves to another display (another app's start there) can bring only a pause and a resume, so `onResume()` updates the displays one frame later.
  - While a GBA game keeps the screen free, the leave check is neither scheduled nor run and no splash shows on the lower panel. `keepsOtherScreenFree` is kept in the saved state, so a recreated activity does not flash the presentation while a ROM by URI loads.
  - The performance overlay goes into the bar above the GBA picture, beside the components in it on its corner's side, wrapped to that width, when that room is at least 96x32 dp (`PerformanceOverlayPlacement.findBarRoom`); else it stays on the picture. Bottom corners stay on the picture.
  - Keys: a gamepad has no display of its own, so its keys go to the focused display. After the player touches the other app, they tap the game to get the keys back; the app does not take the focus back.

## Native events

Events go from native code to Kotlin as `EmulatorEventType` with a little-endian payload, fields in this order. `script ID` is the script's position in the list given to `MelonEmulator.setupLuaScripts()`. Strings are a size (`i32`) and then the bytes.

| Event | Payload |
|---|---|
| `EventRAAchievementProgressUpdated` | achievement ID `i64`, current `i32`, target `i32`, string size `i32`, string `u8[32]` (UTF-8, cut short to fit) |
| `EventRALeaderboardAttemptUpdated` | leaderboard ID `i64`, string size `i32`, string `u8[32]` (UTF-8, cut short to fit) |
| `EventRALeaderboardAttemptCompleted` | leaderboard ID `i64`, value `i32`, string size `i32`, string `u8[32]` (UTF-8, cut short to fit) |
| `EventLuaScriptStopped` (switched off after an error) | script ID `i32`, error size `i32`, error `u8[]` (UTF-8, cut short to fit) |
| `EventLuaSwapScreens` | script ID, swapped `i32` (0 or 1) |
| `EventLuaShowControls` | script ID, visible `i32` (0 or 1) |
| `EventLuaFastForward` | script ID, enabled `i32` (0 or 1) |
| `EventLuaSetLayout` | script ID, option key size `i32` (0 = the player's layout), key `u8[]` (at most 32 bytes) |
| `EventLuaTiltShift` | script ID, top band strength `f32` 0-1, bottom band strength 0-1, sharp band center (fraction of screen height from the top), sharp band height (fraction of screen height), blur radius (DS pixels), saturation multiplier 0-2, contrast multiplier 0-2 |
| `EventLuaWideCamera` (`melon.wide` requests) | script ID, zoom `f32` 1-3 (negative = the player's), has pan `i32`, pan `f32` (window offset from center, DS pixels), 1x held `i32`, has vertical pan `i32`, vertical pan `f32` (offset down from center, DS pixels) |
| `EventLuaBloom` (bloom and vignette) | script ID, bloom strength `f32` 0-2 (0 = none), bloom threshold (luma 0-1), bloom radius 0-8 DS pixels, vignette strength 0-1 (0 = none), vignette size (start as a fraction of the half-diagonal, 0-1) |
| `EventLuaDepthOfField` | script ID, strength `f32` 0-1 (0 = none), radius 0-12 DS pixels, focus x -256 to 512 and focus y -192 to 384 (DS pixels of the top screen's 256 x 192 view), focus depth 0-1 (-1 = the depth at the focus point), range 0-1 of the renderer's depth kept sharp around the focus, falloff 0-1 of depth from the range's edge to full blur |
| `EventLuaShade` | script ID, strength `f32` 0-1 (0 = none), radius 1-16 DS pixels, range 0-1 of depth (how much farther than its neighborhood a pixel is when fully shaded), color `i32` 0xRRGGBB (shadow tint) |
| `EventLuaSun` (sun shadows) | script ID, strength `f32` 0-1 (0 = none), direction towards the sun (3 x `f32`, normalized, depth camera's view space), up (3 x `f32`, normalized, same space), length 1-1024 view-space units (how far the march reaches), steps `i32` 1-128, bias 0-64 view-space units, softness 0-8 DS pixels, color `i32` 0xRRGGBB, near `f32` 0-1024 view-space units (nothing nearer casts; 0 = no limit) |

## Lua engine

- `LuaEngine` reaches the emulator core only through `LuaHost` (`LuaEngine.h`), which `MelonInstance` implements for the DS and `GbaCore` for the GBA: the system, the game code and title (asked once, in `start`), the scene for `melon.game.state()`, memory reads and writes, and the states of `melon.state`. `LuaEngine.h` no longer includes `NDS.h` or `GameState.h` (it forward-declares `melonDS::SunShadows`; `LuaEngine.cpp` includes `GPU3D.h`). It still gets the core's `types.h` through `LuaDraw.h` and `Platform.h` through `MelonEventMessenger.h`, so `melonade-desktop-tests` needs the core's include path, but it links no core: it builds `scripting/` with the Lua library and `DesktopLog.cpp` and runs it against a fake host (`desktop/tests/LuaEngineTests.cpp`).
- Memory: `LuaMemoryApi` aligns the address to the size and the host does the rest. The DS host reads ARM9 TCM directly, refuses reads in `0x04xxxxxx` on both CPUs (some I/O reads have side effects, such as popping the IPC FIFO), and else reads through that CPU's bus. A write goes to TCM (and drops JIT blocks compiled from ITCM) or through the bus, which invalidates the JIT for RAM. A host's error text has `%s` where the API puts the address as `0x%08X`.
- Each core owns its engine, and `MelonDS.cpp`'s six script calls (`setLuaScripts` to `updateLuaSticks`) reach the running core's through `EmulatorCore::getLuaEngine`. `updateWideCamera` stays DS only. `setupGba` sets the app's event messenger, as `setup` does, and `GbaCore` passes it to the engine.
- GBA memory (`GbaCore::readLuaMemory`, `writeLuaMemory`): one bus, so no `melon.mem.arm7`. Reads use mGBA's view (`core->rawRead*`, `GBAView*`), writes the game's store path (`core->busWrite*`, `GBAStore*`), which mGBA's own script engine also uses between frames. Refused: reads in `0x04xxxxxx`, with the DS text (the view has no side effect there, one rule is simpler); any read or write at `0x0D000000` and above; writes at `0x08000000`-`0x0CFFFFFF`; writes to the DMA registers (`0x040000B0`-`0x040000DF`). Why, from mGBA's source: a view of `0x0E` of any size goes through `GBALoad8`, which makes an unknown save type SRAM (a Flash read itself changes nothing); a 16-bit view of `0x0D` steps an EEPROM read (`GBASavedataReadEEPROM`); a store at `0x0E` picks the save type and marks the save dirty, so the `.sav` is written; a store at `0x0D` writes the EEPROM; a store in ROM space reaches the cartridge pins, the Matrix mapper or AGB print. A DMA register store can start a transfer, and `GBADMAService` reads and writes `0x0D`-`0x0F` and writes `0x08`-`0x0C` with no check, so it would go around both refusals. mGBA keeps the low 24 bits of an I/O address (`OFFSET_MASK`, aligned to the store size) and has no mirror of these registers (a store at another offset past `GBA_REG_MAX` is dropped or reaches `POSTFLG`, `EXWAITCNT` or the debug registers), so `0x040000B0`-`0x040000DF` is the only way in. No other I/O store a script makes opens a route to the cartridge: a timer, sound FIFO or IRQ store can only make mGBA run a DMA or a handler the game already set up. The view of RAM, palette, VRAM, OAM and ROM is a plain copy (`GBALoad*` with no cycle counter). A ROM read past the ROM's end logs one line at mGBA's game-error level, which goes to the debug budget. Nothing is mapped above `0x0F`, so the refusal there costs nothing.
- A GBA host (`LuaHost::System::Gba`) gets no `melon.gpu`, `melon.wide`, `melon.mem.arm7`, `melon.screen` effects or `swap`, `melon.input` touch calls, or `melon.KEY.X`, `Y`, `TOUCH` (`setupScript` picks other lists). They are nil, so `if melon.gpu then` works and a DS script stops at its first such call with an error naming it. `melon.draw` with `"bottom"` raises "this game has one screen". `melon.game.state()` is nil.
- `GbaCore::runFrame`: while the engine is active, Lua `runFrame` takes the player's keys (`pressedKeys & 0x3FF`), and its `press` and `release` give the keys mGBA runs the frame with, cut to bits 0-9. Then mGBA's frame, the audio, the RetroAchievements frame update (`updateAchievements`), Lua `endFrame`, and the frame upload, which is the DS order. The keys are set every frame, so the GBA core needs no `isLuaInputActive`. A script's state is a state file (`serializeState`); its load is `loadStateFile`, and `deserializeState` (player loads, rewind) is that load plus `notifyStateLoaded`. A refused load leaves the game as it was, so it needs no backup.
- GBA drawings: `LuaOverlay` is unchanged, so a GBA script draws on the DS overlay's top screen at 2x, in GBA pixels. `GbaCore::pushFrame` uploads it after the frame and before the fence, top screen rows only, as `MelonInstance` does; it no longer clears `Frame::overlayRows`, which `updateOverlay` keeps so old drawings get erased. `getOneScreenDrawing` gives the overlay quad the draw rect with `u` 0 to `frameWidth / 256` and `v` 0 to `frameHeight / 192` of the top screen, so overlay columns 0-479 and rows 0-319 cover the GBA picture; drawings past that are rasterized and charged but not shown. Slot and rewind pictures blend the top screen's drawings on the CPU with `blendOverlayScreen` (`LuaDraw.cpp`, the 2x2 average the DS software path uses, tested in `desktop/tests/LuaDrawTests.cpp`) when `luaDrawingsInScreenshots` is on; `setupGba` and `updateEmulatorConfiguration` pass that setting.

## Lua storage

- `LuaStorage.h` blob: `"MLSD"`, a version byte, an entry count (`u32`), then per entry the key length (`u32`), the key, the value length (`u32`) and the value (see `encodeValue`). All little-endian.

## Frame samples and diagnostics

- `MelonEmulator.kt` copies pending frame samples into a buffer and returns the count. Each sample is `PERF_FRAME_SAMPLE_FIELDS` entries, in this order:
  1. frame end timestamp (ns, `CLOCK_MONOTONIC`)
  2. work duration (ns)
  3. sleep duration (ns)
  4. interval since the previous frame end (ns)
  5. emulated line count
  6. flags (`PERF_FRAME_FLAG_FAST_FORWARD`, `PERF_FRAME_FLAG_AFTER_PAUSE`, `PERF_FRAME_FLAG_PACING_LOCKED`, `PERF_FRAME_FLAG_AUDIO_BUFFER_FULL`, and the refresh divisor at `PERF_FRAME_PACING_DIVISOR_SHIFT`)
  7. audio buffer fill after the frame's sleep (frames)
  8. frames the audio callback filled with silence or repeats since the previous sample
  9. audio output skew from its base (ppm, set by the drift control)
  10. the speed paced fast-forward reached (thousandths, -1 if unknown or not fast-forwarding).
- `PerformanceLogger` reads a full PSS only before capture starts and after it stops. The read walks `/proc/self/smaps` under the mmap lock and can stall the emulator thread, whose JIT maps memory.
- The performance overlay's 1% low has its own frame interval ring (`overlayFrameIntervals` in `PerfJNI.cpp`), filled only while the overlay shows 1% low, so it works with the perf logger off. It counts the frames the FPS value counts, minus the first after a pause.
- The performance overlay's GPU memory is what the app allocates itself. `app/CMakeLists.txt` links the GL bind, delete and allocation calls with `-Wl,--wrap`, so every direct call from the app's and the core's native code goes through `perf/GpuMemoryTracker.cpp`, which sizes each texture, buffer and renderbuffer from its format and dimensions. Calls made through `eglGetProcAddress` pointers or from Kotlin's `android.opengl` bypass it; the Kotlin side reports its two sizeable textures (the background and the filter pre-pass target) through `MelonEmulator.addKotlinGpuMemoryBytes`.
- `DebugLogRecorder` threads run at nice 4. At `THREAD_PRIORITY_BACKGROUND` (10) or above, `setThreadPriority` moves a thread, and the logcat process it starts, into the background group, where logcat falls behind and logd prunes lines.
- `LogQueue.cpp` statics must have no destructors. `Runtime.exit()` (the settings backup restore) runs static destructors while the writer thread still runs, and bionic aborts on a destroyed mutex. So the mutex is allocated and never freed, and the rest is trivially destructible.
- `DebugLog.cpp` vector check: the core jumps to 0x04 (undefined), 0x08 (SWI), 0x0C and 0x10 (aborts, ARM9 only) and 0x18 (IRQ). 0x1C (FIQ) is unused but harmless. 0x00 (reset) and 0x14 (reserved) are never jumped to on purpose.
- `AudioDiagnostics.h`: `SPU::InitOutput` at the 48 kHz output rate (`EmulatorArgsBuilder`) gives a 2048-frame ring. It holds one frame less when full, then drops the oldest samples.
- `MelonDSAudio.cpp` locks: only the audio control thread, `setupAudio`, `cleanupAudio` and Oboe's error thread make output or mic stream calls, under `audioOutputMutex`. `updateAudioSettings` applies the fast-forward mute at once and posts the rest to the control thread, which pauses, applies the settings, then starts. `setAudioFastForwardActive` and the mute take only `audioFastForwardMutex`, so they never wait for a slow stream start. Lock order: `audioOutputMutex`, `audioFastForwardMutex`, `audioControlMutex`, then the SPU audio lock (inside a trim). `activeInstance` is written with both of the first two held.
- `SaveManager` writer thread: it sleeps on `WakeCondition` with no timeout while nothing is pending, and until `TimeAtLastFlushRequest` + 2 s (wall clock, the same clock as `time()`) while a flush waits. It reads `TimeAtLastFlushRequest` with `WakeLock` held, and `CheckFlush()` and the destructor take `WakeLock` before they notify, so no wakeup is lost. Lock order: `WakeLock`, then `SecondaryBufferLock`; no file write happens with `WakeLock` held.
- `PgoDump.h`: Android kills the app instead of exiting, so the PGO runtime's `atexit` dump never runs. The frontend writes the counters when emulation pauses or stops. The hooks are out of line (`PgoDump.cpp`, `noinline`) with empty bodies unless `MELONADE_PGO_GENERATE`, so `setupEmulator`, `stopEmulation` and the pause path compile to the same control flow in generate and use builds and match the profile.
- `SramFileLookup.kt`: Android can hide a ROM's folder for a few minutes and list it as empty with no error. A new `.sav` made then would sit next to the real one, so an empty listing of the ROM's own folder counts as unreadable.
- Lost ROM folder dialog (`EmulatorActivity.romFolderLauncher`): it only gives back access to the failed game's own tree and never writes the folder setting, which can name another folder. Accepted as rare: an activity recreated while the different-folder or invalid-folder message is open shows an empty screen (Back closes it), a `finishOnceResumed()` still waiting is lost if the activity is destroyed before it resumes, and process death under the picker restarts the launch, while the picked folder is still checked against the saved one (`EmulatorViewModel.lostRomFolder`).

## Input and dual-screen devices

- `EmulatorRumbleManager.RumbleEventMixer`: the DS Rumble Pak rumbles by changing a value in its memory, every frame for a continuous rumble, and has no stop event. The core fires start and stop events each frame the value changes. The mixer turns "on" on at once and "stop" after 50 ms with no event, so the vibrator does not toggle every frame.
- `EmulatorMotionManager.kt` axis map: DS X = controller X, DS Y = -controller Z, DS Z = controller Y.
- `DualScreenLayoutController` (device with two built-in panels, upper = display 0): the game and the layout editor run on display 0 and use the lower panel as their second display. Menus go to the lower panel and `DualScreenNameActivity` shows the app name on the upper one. A menu activity is any app activity except the emulator, the layout editor and the name activity.
  - A menu activity that gains focus on display 0 moves its task to the lower panel when the task's root is the ROM list, no emulator or layout editor is alive in that task, and none is started in another one. One on the lower panel starts the name activity on display 0, unless an emulator or layout editor is alive in its own task or started in another one. Neither happens while a menu opened from a game or layout editor (Settings, Cheats) covers it on the other panel, which stops the activity under it. The name activity's window can't take focus, so focus goes back to the menu task when it resumes. When the last emulator or layout editor finishes and menus wait on the lower panel, the name activity returns and focus goes to the menu task.
  - A menu activity on display 0 that can't move (Settings, Game settings or Cheats opened from a game) shows `SecondScreenSplashPresentation` on the lower panel, except while a GBA game keeps the other screen free.
  - Leaving: an app activity pauses or stops without finishing, and after `LEAVE_CHECK_DELAY_MS` no app activity is resumed on its panel while one is started on the other. The name activity then finishes and the tasks on the other panel move to the back. It is not a leave when the paused activity is destroyed by then (an outside start removes the library's task), when an emulator or layout editor was created since, when the app opened another app's activity (a file picker), when a menu move was requested in the last `NO_LEAVE_AFTER_MOVE_MS`, or when a panel is off.
  - Positions are evaluated when an activity's window gains focus. When Android moves an existing task to another display, the activity isn't recreated and still reports the old display at its start; the move is applied before its window gains focus. The next activity gains focus before the previous one stops, so the presentations overlap and the launcher doesn't show between activities.

## Per-game settings during a game

- `LaunchCardHost` covers the emulator screen while a game loads and only watches the loading: `EmulatorState.RunningRom` and the first valid frame (`FrameRenderCoordinator.setFirstFrameListener`). The game and its sound start on their own time; the card is gone at most 250 ms after the first frame, whatever the system's animator scale, and 3 s after the game runs if no frame comes. The layout's views exist only once the game runs, so the card goes by `SessionLayouts.expectedLayout`: the started game's own settings (layout, wide view, swap, on-screen buttons) for this window, placed as `RuntimeLayoutView` and `DSRenderer` place it. Those two are only asked with the first frame, as before it they have no place or the last game's width and swap; a card that opened toward other places is then cut. A layout that would turn the window gives no expected one, and the card stays closed until the first frame. The card shares the main thread with the start's own steps, so it only draws: nothing is composed or laid out per frame, a display whose part stands still is not drawn again, and `watchAreas` sleeps until the expected layout, the controllers, a surface or the displays change.
- The pause menu stays open under what it opens (Settings, Game settings, Cheats, Mods, Achievements: `PauseMenuOption.returnsToMenu`) and takes no input meanwhile (`PauseMenuState.isCovered`). Its overlay entry keeps the game paused, so nothing may resume without asking `EmulatorOverlayTracker` or `EmulatorActivity.returnToSession()`. `EmulatorViewModel.openPauseMenu` holds it for an activity that is made again; a killed process starts the game anew without it.
- The pause menu's Game settings opens `RomDetailsActivity` over the running game. The controller layout and the microphone source apply when the player returns; everything else is saved for the next start (`RomConfig.withLiveSettingsOf`). `EmulatorState.RunningRom` keeps the launch config, in a copy of its own, since `FileSystemRomsRepository` changes its ROMs in place.
- `onSettingsChanged()` reads the library's newest config, so a return from Settings also applies both values. It changes `SessionLayouts.romLayoutId` and not the emulator state, because a new `RunningRom` would run the activity's start code again (fast-forward reset, motion sensors). A new layout of the ROM's own counts as the player's pick and wins over a script's, except while the wide layout chosen at launch is shown.
- The row is left out for a ROM opened from outside the library, since `updateRomConfig` saves nothing for it.

## Emulator control thread

- `AndroidEmulatorManager` runs pause, resume, reset, rewind load, state save and load, the play time save (`savePlayTime()`), and stop on one thread for the process (`EmulatorControl`). The screenshot capture stays on `Dispatchers.IO`: it waits for an emulated frame, which can need a resume from this thread. Configuration updates and the RetroAchievements set load and unload run there too. These calls block: reset, rewind load and the state calls wait for the emulator thread's frame, a stop joins it (seconds during a shader build), a configuration update waits for a present, and an audio change can reopen the stream. Each call is queued when its coroutine reaches the manager, so calls made one after the other on the main thread run in that order. A reset that waits for a long frame therefore ends before the pause of a later `onPause()`.
- A stop runs on that thread under `sessionLock`, so it can wait behind a launch's ROM load and delays the calls queued after it. `CloseEmulator` is sent after the stop has ended. A relaunch starts the next game only after its stop has ended.
- A launch reads the ROM's header and cheats, and its Lua scripts, beside the ROM load. `EmulatorViewModel.launchRom` starts the two reads, and `AndroidEmulatorManager.awaitLaunchReads` waits for both after the native load, still under `sessionLock`. The wait blocks one of the 64 `Dispatchers.IO` threads, which the reads also use, and nothing they need takes `sessionLock`. A read that was cancelled or threw gets the cleanup of a cancel during the ROM load. What it threw then fails `launchRom`'s `coroutineScope` and reaches `viewModelScope`; a ROM, folder or file that can't be read doesn't throw, it is a result. The header's game code is also the scripts' data key, so the ROM is opened again for it only if that read failed. For a zipped or 7z ROM that isn't extracted yet, the header read and the extraction take turns (`ArchiveReadTurns`); no read that holds that turn takes `sessionLock`.
- A call whose session coroutine was cancelled before its turn does not run, so a pause or resume of an ended session never reaches the next one.
- Native side (`EmulatorThread.cpp`): `emuThreadMutex` and `emuThreadCond` are static and never destroyed. Resume (`paused` to false), stop (`stop` and `started`) and the park (`isThreadReallyPaused` to true) change their flags under the mutex and broadcast, so the callers that wait for the park (`EmulatorThread::pauseAndWait`, and `EmulatorThread::waitForPark` for `getRewindWindow`) sleep on the condition. `pauseAndWait` returns false when a stop or a resume ends its wait first. Its callers (reset, rewind load, state save and load) and every pause and resume run on `EmulatorControl`, so a parked emulator thread stays parked until the caller itself resumes it. The emulator thread holds no other lock while it parks, and it never waits for the control thread.
- A DS game's OpenGL or Compute renderer is freed at the end of the emulator thread (`MelonInstance::stop`), with its context still current. On NVIDIA the storage buffers that a context's last compute dispatch read or wrote are never given back when another thread makes that context current and deletes them, and each game has a new emulator thread. Compute's last dispatch is the final pass, which uses only `FinalTileMemory`, so an exit that freed the renderer on `EmulatorControl` kept that one buffer (18 MB at 4x) per game. The frame textures stay until `destroyInstance()`, because the render thread can still draw them.

## Frame presentation

- Frame texture rows: top screen rows 0-191 and bottom screen rows 194-385, times the scale, with 2 padding rows between (never drawn, but filtering reads them at the screens' edges).
  - With a vertical margin M (`Frame::topScreenMargin`) the top half is 192 + 2M rows and the layout is `(192 + 2M) * Scale` rows, then `2 * Scale` padding rows, then `192 * Scale` for the bottom screen.
  - DS line y of the top screen is at row `(y + M) * Scale`. M = 0 is the old 386-row layout.
  - The desktop `Presenter.cpp` shows all of it except the sun's guard band (`Frame::topScreenGuard`) and draws with the app's shaders (`render/ScreenRenderer.cpp`).
- `FrameQueue.cpp` clears new frame textures on the GPU (`clearTexture`) instead of uploading a zeroed image (100 MB at 16x), because storage is not guaranteed to start cleared and the padding rows are read by filtering. A frame can also be pushed without a compositor draw (one that resumes from sleep past line 192) and would show driver garbage. It happens only on a new size, which `GPU::OutputCap` causes on every fold and unfold. The upload is the fallback.
- `FrameRenderCallback.renderFrame` arguments (all sizes and `frameSequence` are 0 for an invalid frame):

| Argument | Meaning |
|---|---|
| `frameTextureWidth`, `frameTextureHeight` | frame texture size in texels. Wider than the DS when 3D is upscaled; height is both screens plus the gap. |
| `topScreenWidth` | top screen width in DS pixels; more than `SCREEN_WIDTH` when widescreen widens the 3D view |
| `topScreenMargin` | WideMelon camera rows above and below the top screen's `SCREEN_HEIGHT`, in DS pixels |
| `topScreenGuardLeft/Right/Top/Bottom` | sun shadow guard band in DS pixels, included in `topScreenWidth` and `topScreenMargin`: drawn and filtered but not shown; 0 for none |
| `overlayTextureId`, `overlayScreens` | this slot's Lua drawing texture at 2x (0 if the slot never had drawings), and `OVERLAY_SCREEN_TOP` / `OVERLAY_SCREEN_BOTTOM` bits for screens with drawings |
| `halvesAt1x`, `scaleAt1x`, `halfScaleAt1x` | see "Comp1x" below |
| `drawnHalves` | which screens the compositor drew this frame (`GPU::CompSkipHidden`), as `OVERLAY_SCREEN_TOP` / `OVERLAY_SCREEN_BOTTOM` bits |
| `topWingLines` | top screen lines with 3D wings (held ones included), for the WideMelon camera |
| `depthTextureId` | top half depth for depth of field: `GL_RGBA8`, frame width by the top half's rows, 0 when none. See "Depth texture". |
| `isDepthCameraValid` | whether the array given to `MelonEmulator.presentFrame` holds a valid depth camera; its projection is there whenever `depthTextureId` is not 0 |
| `depthFocus` | focus on the focus textures (`melon.gpu.focus_textures`) as a depth 0-1 like `depthTextureId`, or `NO_DEPTH_FOCUS` |
| `frameSequence` | increases by 1 for every frame the emulator produces |

  The return value holds two bits. `RESULT_HALVES_AT_1X` says every surface can draw a frame with screens at 1x, which the emulator only produces while it is set. `RESULT_ALL_SKIPPED` says every surface skipped its draw, so nothing read the frame texture.
- `DSRenderer` keeps its GL objects (shaders, video filter, background texture, buffers) when the activity stops: only the EGL window surface goes. The present context stays the same while a `FrameRenderCoordinator` lives, and `onSurfaceCreated` makes the objects again only in another context, as vertex arrays and timer queries are not shared.
  - The present context is never destroyed: `FrameRenderCoordinator.stop` keeps it in `idleContexts` for the next game. On NVIDIA (Shield), `eglDestroyContext` waits for a `glLinkProgram` that another context of the share group runs, and a `FuseBuild` link takes about 30 s, while the main thread waits in `stop()` for the render thread. `GlContext.release` unbinds the textures and the program, or the kept context would hold the last frame's memory. A context whose release failed in EGL is not kept (nor destroyed), so the next game makes a new one. There are two contexts only when a new game's screen opens before the old one closes.
- Each `DSRenderer` keeps its own `VideoFilterPipeline`. With two surfaces (Retroid Duo, an external display) the first surface's complete pre-pass output goes into `FrameRenderCoordinator`'s `SharedPrePassOutput`, and a later surface in the same present with equal `PrePassInputs` (filter, screen colors, deband, bottom screen wide, deband fold, the five Lua effects) draws that texture and runs no pass. Pipelines are not shared, because a depth of field keeps its focus from frame to frame: two surfaces with different inputs each run their own, and a surface that drew a shared output restarts its focus when it runs again.
- `DSRenderer.kt` screen quad: six vertices as two triangles, 0 bottom-left, 1 top-left, 2 top-right, then 3 bottom-left, 4 top-right, 5 bottom-right. The texture is vertically flipped.

## Pokemon game state

`GameState.cpp` and `pk_nds_field.cpp` read each game's state from RAM. Offsets below come from decomp symbols (pret) or from headless captures on the player's saves. Tables from PokeDaisy stay verbatim in `pk_nds_field.cpp`; melonadeDS's own carts in `GameState.cpp` are looked up before them.

- Diamond (ADAE rev 5 US, rev 13 European) matches pret/pokediamond byte for byte (ARM9 and every overlay), so its symbols are the carts' own.
  - Its `FieldSystem` is Platinum's ancestor: process manager `{ parent, child, pause, kill }` at 0, field task 0x10, player avatar 0x38 (state at 0x18, one word before Platinum's), field map running flag 0x64, location 0x1C.
  - The battle child process data is the battle system; the battle context is at 0x30 and its command at 8, as in Platinum. The field text box is on BG3.
  - Not mapped: wild encounter rates and sound (nothing writes RAM and nothing waits on music). Pearl differs and is not covered.
- US Platinum rev 0 has rev 1's code (ARM9 and all 122 overlays match, except the GTS overlay, which only changes an argument), so it uses PokeDaisy's rev 1 table as is, touch rules too.
- Platinum `MapHeaderData`: 4 counts and 4 pointers, `tmpEventsBuf[512]`, `initScripts[64]`, then `WildEncounters` with the grass rate first. The surf rate is after 12 grass slots, then the swarm, time, radar, form and dual-slot tables.
- HeartGold/SoulSilver (USA), same in both builds: `FieldSystem` processManager 0, taskman 0x10, mapEvents 0x14 (`wildEncounters` at 0x920: walking rate `u8`, then surfing `u8`), location 0x20, playerAvatar 0x40 (`PlayerAvatar.state` at 0x18), runningFieldMap 0x6C. The field map's main (the `pk_nds_call` hook) is `ov01_02206378` in both games.
- Origin HeartGold (v4.0.3 English patch, header IPKJ rev 0) is an hg-engine hack on the Japanese HeartGold. Its globals and overlays sit elsewhere than the US cart's, and each word was found again through the US code that uses it. The structs are HeartGold's. A real Japanese HeartGold shares the header, so `ORIGIN_HEARTGOLD_SIG` is checked first.
  - `SaveData_Get`'s literal pool (0x0202773C in its ARM9, kept uncompressed at 0x4000) holds the save's static block with the `SaveData` pointer 4 bytes in (`ldr r0, [r0, #4]`); the US cart's holds the pointer alone. Another build of the hack gets no table.
  - Battle manager (0x274 bytes, made by its overlay 14's battle init): the touch screen controller is at +0x238 and its +0x10 is the input handler. It is nonzero only while the battle waits for the player (0x0220368D at the commands and moves, 0x02203B61 at the party after a faint, 0 while the turn plays).
  - `Task_StartMenu` is found through `StartMenu_Init`'s pool, `PartyMenuApp_Init` by its code (HeartGold's, byte for byte but the calls). Its options are a touch-only page (init 0x023DE0F9, read off the child process). Its Pokedex is its own. Its battles use the managed battle (`battleManagerPtr`).
- Black (USA/Europe, IRBO rev 0) has no decomp, so it is mapped from headless captures (`nds_dump` of the field, a text box, the X menu, the party screen and a Battle Subway battle, diffed; heap blocks carry their source file's name). `GameSystem` is `procsys.c`'s proc work with a static pointer. The running proc names its overlay: 21 field map, 91 party list, 93 battle. The battle's main module leads to client 0 and its adapter, whose command is 3 while the player chooses (FIGHT / moves) and 8 while the turn plays.
- Black 2 (USA/Europe, IREO rev 0) keeps Black's `GameSystem`, proc, `GameData` and battle module shapes with every static moved. Field map overlay 36, battle overlay 167. White 2 is Black 2's code 0x40 higher (X menu function and apps checked on its save; its battle uses Black 2's structs).
- White 2 field weather is the `u16` at `[[[GameSystem]+0x14]+0x20]+0x0C` (0 none, 1 snow, 2 rain). It reads 0 while a pointer on the way is not in main RAM (between maps, menu screens).
- Gen 5 wild encounters hold: the zone's seven rates (reloaded on every zone change) are zeroed while the hold is on and put back after. They sit in two words: rates 0-3, then 4-6 under the table's flag byte.
- `GameState.cpp` Diamond table: the three wild encounter rate slots are 0 (not mapped). `pk_nds_field_state` doesn't treat a 0 there as unmapped. With a `write32` and the WILD ENCOUNTERS option it would write into the process manager. Map the slots before you pass a `write32`.
- `PkNdsFieldGame.callSet` (`pk_nds_field.h`) picks the `pk_nds_call` functions: 0 none, 1 Platinum, 2 HeartGold/SoulSilver, 3 Black, 4 White, 5 Black 2, 6 White 2, 7 Origin HeartGold, 8 French Platinum, 9 French Black, 10 French White. 100 + n, 200 + n and 300 + n are the n-th HeartGold, Gen 5 and Platinum language port (`pk_nds_ports_gen.h`).

### Touch screen moments (`PK_NDS_FIELD_TOUCH`)

- HeartGold/SoulSilver: the X menu is the field task `Task_StartMenu` (`start_menu.c`) with its buttons on the touch screen (SAVE too). Every menu screen it opens (party, bag, Pokegear, Pokedex, trainer card, options) has its controls there. A menu screen that is touch-only on some pages is recognized by its template's init function (the child's first word) and, where only some pages count, the app state (`OverlayManager` +0x14) as a bit mask (0 = every page).
- HeartGold/SoulSilver touch-only pages: the party list (its summary is its own app with two screens), the options, and the Pokedex first page (states 0, 2 and 5 opening it, 6 on it; 11 is its list with an INFO page on top). Addresses match in both games except the Pokedex init, which SoulSilver has 4 bytes earlier, so both are listed.
- HeartGold/SoulSilver battle panels hang off `BattleSystem.battleInput`. Its text objects are set only while a panel is drawn. Battler 0's selection step (`BattleContext`'s first byte, `SSI_STATE_*`) is 1 and 2 at the commands, 3 and 4 the moves, 7 and 8 the bag, 9 and 10 the party.
- Platinum: the X menu, party and options are top-screen pages (no field task to follow). Its battle touch panels match HeartGold's: `BattleSystem.battleSubscreen` at 0x19C, first font OAM at 0x4D0, same command selection states.
- HeartGold/SoulSilver script menus (PC DEPOSIT/WITHDRAW/MOVE, move tutor list, `scrcmd`'s `MenuExec`): the field's touch screen is a SysTask at `FieldSystem` +0xD8 (`ov01_021F6B00`; its data's first byte is the mode, 3 while a script holds the touch screen). Its data +4 is the script's SysTask, whose first data word is the state: 1 text box, 7 `MenuExec` menu being set up, 8 waiting for a pick. A SysTask's data is at +0x10 (`sys_task.h`). These are struct offsets, the same in every language.
- Gen 5 (Black/White and sequels): the X menu is a field event (GMEVENT: parent at 0, function at 4) on the touch screen, and so is what it starts on the field (the save prompt runs two events under it). Party, bag, trainer card and options are apps on the touch screen (top screen a pattern).
  - Battle touch screen is `btlv_scd`'s (client, then `btlv_core` +0x54, then scd +0x180), its panel is `btlv_input`'s (scd +0xB0). Panel kind at +0x58: 1 commands, 2 moves, 4 a prompt such as "Use next Pokemon?". scd +0x60 is set while a panel is up. input +0x08 is the slide's task; it is NULL once the panel takes touches, and a tap before that is lost (FIGHT's moves appear 10 frames after +0x58 says 2). scd +0x98 is the screen it opened (2 bag, 3 party; stale afterwards, so use it only while the adapter's command is the choice's). Command 5 is a fainted Pokemon's party.
  - The bag (Black/White overlay 70, sequels 142) shows the picked item's picture, count and description on the top screen, so it is a menu screen on both screens, side by side.
  - Black 2 renumbers the apps: party 165, trainer card 186, options 140, Pokedex 302, bag 142 (both screens). `btlv_scd` is at 0x1C4 into the core, `btlv_input` at 0xBC into it, the opened screen at +0xA4. The rest is Black's.
- Battle touch bits while the controller waits for the player (`SELECTION_SCREEN_INPUT`), by battler 0's step: 1-4 are the commands and moves (what BATTLE BUTTONS stand in for, whatever `BattleMenuID` draws them; HG redraws the commands under another one after a move's CANCEL). 7-10 are the bag and party (screens of their own). Anything else with a panel drawn (a target, YES/NO, "Use next Pokemon?") is the touch screen's.
- `BattleInput`'s first word is the `BattleSystem` only while the battle's own touch screen is up. The party (also the one a fainted Pokemon forces), the bag, the move-to-forget screen and the naming screen after a catch take that block, and the word is then something else (HeartGold and Platinum).
- In doubles `BattleSystem.battleType` (the word before `BattleContext`, `BATTLE_TYPE_DOUBLES` 2) says there is a byte per battler. The player's second battler (battler 2) chooses once the first is past the selection (step 14). Renegade Platinum two-trainer battle: battler 0 at 1, then 6 at its target, then 14 while battler 2 is at 1.
- The naming screen's engine A `DISPCNT` (BG0-2, OBJ, window 0, no 3D) is the same in HeartGold and Platinum, in a battle and in the new game's intro.

### Music and scene

- `NNSSndSeqPlayer` is 0x44 bytes: handle address first, volume fader `{ origin, target, counter, frame }` at 0x1C, status at 0x2C (byte 0 playing, byte 2 paused). The ARM9 runs a fade a frame at a time (`NNS_SndPlayerMoveVolume`), so a copy taken mid-fade stays at that volume.
- Gen 5: the song's player is the one holding the BGM stack entry's handle (entry + 4). In Black, a song coming back after a battle was paused at volume 0 when its id changed, then un-paused and faded in 6-24 frames later. A copy taken in between stayed silent until the next song.
- `pk_nds_field.h` STEADY FF music value: -1 while the song can't be copied (a volume fade runs; Gen 5: the song's player is missing, paused or not back to its volume). Otherwise it is `player index << 16 | volume` (0 faded out; Gen 4: 0x7F00, no player read). A copy already playing compares it: a different value means the game paused, faded or resumed the song since, so the copy is taken again or faded out with it.
- `GameState.h` "engine A on top, no 3D of its own": its 3D layer is off, the display isn't the layers, or a direct-color bitmap BG (a captured frame) is up. Gen 5 doors zoom the old map's last frame with 3D off, then cross-fade it into the new map's 3D, which the depth hands over as 2D meanwhile, while the field read already says field.
- HG/SS leaving a building reads as TEXT for about 0.8 s after the fade (the wipe-in runs as a field task while the town's name banner is on the text box's BG). `WideCamera` keeps a fade as the last scene that was not TEXT and the seconds of TEXT since it. TEXT that follows a fade with no FIELD frame between decides nothing for `AFTER_FADE_TEXT_SECONDS`.

## WideMelon camera

- Scene rules (`WideCamera.cpp`, for a known Pokemon game; runs after the holds every game has: a script's `hold_native`, swapped screens). A battle, a menu screen and anything off the field pull in to 1x. A text box does if `ZoomsInOnText`. The plain field never does. A fade decides nothing (the zoom holds through a door). The player's zoom returns `CLOSE_RETURN_SECONDS` after the close-up was last wanted. The zoom eases with smoothstep in log space (`UpdateSceneZoom`).
- Look-around: pulled in, it springs back to the middle (`LOOK_SECONDS`). Walking with `ReturnsToCenter` on, it springs back (`WALK_RETURN_SECONDS`), or with the right stick held it follows the stick, keeping the middle `PLAYER_KEEP` DS pixels inside the window (`LOOK_SECONDS`). Standing, the stick and a drag pan and the view stays where it is left.
- The stick speed, dead zone, touch drag, pinch and script requests are ours; the scene logic is PokeDaisy's.
- Dual-screen 3D games are not held: the core counts the wing hold's held lines, so their top screen has wings every frame. Holds end within 2 frames of a game dropping 3D. In a known game the scene takes the wing lines' place (`UpdateForScene`).
- `WideCameraController` (Kotlin): `onRenderZoomNeeded` follows the player's zoom (`WideCamera.getRenderZoom`, so a hotkey step), not the shown zoom, so a pull-in never resizes the core. A wider render is requested at once. A narrower one waits until no finger is down, the shown zoom has eased all the way in (so the narrower frame doesn't cut the ease short) and it has held for `SHRINK_FRAMES` frames. A pinch out and back resizes at most once per step, and a script's zoom wobble across a step doesn't resize every frame.
- Sun guard band (`MelonInstanceRender.cpp`, `SunGuard.h`). With no guard band the renderer gets the shown view as asked.
  - With one, the band goes around the sanitized shown view, through `sunGuardStep`: when some columns or rows grow while others shrink, the renderer gets the per-side larger of the drawn view and the new view, so its targets always match a view that was asked for.
  - The drawn view is the one the polygons being drawn were built for. It lags new geometry by a frame or two (a 30 fps game builds every other frame), or much more in a scene it doesn't redraw.
  - The geometry being built now has the view it started with, which the targets take on once it is drawn.
  - When the mix doesn't fit WideMelon's widest or tallest view, the requested view is used as is.
- Sun march sides (`SunGuard.h`): each march step adds `P * (direction, 0)` to the clip position, so a pixel's screen x at NDC x `n` moves right exactly where `clipStepX - n * clipStepW > 0`. That is linear in `n`, so the shown screen's two edges settle each side, and a sign change between them needs both.

## Depth effects (Lua post effects)

### Depth camera

`PresentFrameWrapper.depthCamera` (Kotlin; must match `presentFrame()` in `MelonDSAndroidJNI.cpp`), desktop `PresentFrame.h` (`DepthProjection`, `DepthViewport`, valid while `DepthCameraValid`) and the core's `melonDS::DepthCamera` (`GPU3D.h`, from `Renderer3D::SetOutputDepthTexture`) are the camera the top screen's depth was drawn with.

- `DEPTH_CAMERA_PROJECTION`: 16 floats, column-major as GLSL `mat4`, so `mat4 * vec4(view, 1.0)` is the clip position.
- `DEPTH_CAMERA_VIEWPORT`: 4 floats, left, top, width and height in DS pixels from the native top screen's top-left corner, rows going down. WideMelon wings and margin rows are outside 0..256 and 0..192.
- A pixel at (x, y) in those DS pixels (center at +0.5) with a Z-buffered 24-bit depth d is at NDC `x = (x - left) * 2 / width - 1`, `y = 1 - (y - top) * 2 / height`, `z = (d - 0x7FFE00) / 2^23`. Its view-space position is `inverse(projection) * vec4(ndc, 1.0)` divided by its w. A game that puts its camera in the projection gives world space instead.
- Focus (`Renderer3D::SetFocusTextures`): of the polygons drawn with a focus texture (Pokemon White's player), the one covering the biggest box on screen. `Depth` is its depth as the depth buffer holds it (first vertex's `FinalZ`: the 24-bit Z-buffer value, or W-buffered w in 20.12). `Found` is false when the scene drew none. `WBuffer` says whether the scene is W-buffered. `Scene` counts the renders whose depth went out, so a frontend can tell a new scene from one it already has.

### Depth texture

RGBA8, high byte in R. RGB holds the DS 24-bit depth. Three stages write it, each with its own A flags.

| Flag | Meaning |
|---|---|
| 1 | no depth to blur: 2D on top (compmode 1 blends 2D over 3D, 5-7 have none), another display mode, or a hi-res captured line. RGB is 0. |
| 2 | 3D is transparent and what is behind it shows. RGB is 0xFFFFFF. |
| 4 | the 3D pixel read is W-buffered |
| 8 | drawn by a polygon under another camera than the frame's (`DepthCamera`; attr A 1, `GLRenderer::TagCamera`) |
| 16 | in such a polygon's sun shadow (attr A 0.5, `GLRenderer::DrawSunShadows`); the renderer draws it |
| 32 | drawn by a light-texture polygon (attr A 0.25, `GLRenderer::VtxAttr_Light`, `melon.gpu.light_textures`); sun shadows and bloom lights read it |
| 64 | drawn by a UI-texture polygon (attr A 0.125, `GLRenderer::VtxAttr_Ui`); the compositor counts it as 2D on top (RGB 0, flags 1 and 64) |
| 128 | reserved |

- `GLRenderer::ResolveDepth` writes flags 4, 8, 16, 32 and 64 (attr A is RGBA8, so its thresholds sit halfway between the steps). The compositor's depth pass (`kCompositorDepthFS`, `GLCompositor::RenderDepth`) writes the top half at the output's width by the half's rows, drawn over the main draw's half 0 quad. Each pixel takes the 3D pixel at its center, so a capped output reads one pixel, not an average. The depth is at least 1 where 3D shows on top.
- The two ends are exact and every other depth stays below 1, however the GPU divides, so `depth < 1.0` tells real 3D from what is behind it (0 is 2D over the 3D).
- Depth of field focus (`DepthOfFieldShaders.kt`, 1x1 target `focusTex`: depth in RGB as the depth texture has it, 0 for none, and in A how long a hold has lasted). `tex` (unit 0) is the last frame's focus so it can hold, `depthTex` (unit 1) is the frame's depth. `depthFocus.x` is a fixed focus depth (a script's `focus_depth`, or the frame's own focus on the focus textures), or negative to look at `depthFocus.yz` (u, v of `depthTex`). `depthFocus.w` is 1 on frames that age a hold (every other one). Without a fixed depth, in order:
  1. The nearest flat 3D at and up to 18 DS pixels above the point. Flat means the depth is the same 3 DS pixels lower: a quad facing the camera, as Pokemon White's characters are, where floors, walls and roofs change depth row to row. That is the player standing at the point, so whatever covers her (a pillar, a roof) never takes focus.
  2. With none, the last frame's focus, held while the nearest 3D around the point is nearer by more than the sharp range (`depthOfField.y`, relative to its distance as the blur's is): the player is behind something. It holds up to `HOLD_LIMIT` aging frames (about 8.5 s) since the last flat 3D.
  3. Otherwise the nearest 3D at the point and the four points 3 DS pixels around it (6 if none of those is 3D). Nearest, because White's player walking sideways shows the floor between her legs at the point every other step, which is farther than the sharp range. With no 3D there, no focus, which also ends a hold (a map change goes through a frame with no 3D).
- The `comp1x` no-filter shader (`debug.melonade.comp1x`, `ScreenShaders.kt`): for a frame whose screens the compositor drew at 1x, a pixel takes the texel the default shader's nearest sample at `uv` picks.
  - It reads that pick from `coordXTex` (frame width x 1, texel x holds x) and `coordYTex` (1 x frame height) (`Comp1xExpander.bindHalvesAt1xCoordinates`, through `VideoFilterPipeline`).
  - `floor(uv * texSize)` is not exact: on the edge between two texels (an integer ratio between screen and frame puts samples there) it can choose the other one.
  - In a screen at 1x it reads that texel's DS pixel from the 1x image, and elsewhere samples as the default shader does.

## Desktop app

- RetroAchievements (`Achievements.cpp`): `rc_client_award_achievement_callback` walks `client->game`'s sets for the mastery without checking a game exists. A reply that says none are left (`AchievementsRemaining 0`) is rewritten for a game that is gone: the count is removed (rc_api reads a missing one as unknown, which skips that walk) and the scores and id it uses stay. The function returns true when `response` was changed, with `body` holding the new text. Any other reply stays as it is.
- RetroAchievements (`Achievements.h`): `rc_client` locks itself in `rc_client_create_achievement_list`, `_create_leaderboard_list`, `_create_subset_list`, `_has_achievements`, `_has_leaderboards` and `_get_rich_presence_message`, so the UI thread may call those (and destroy the lists they make).
  - The lists point into the game, which a logout mid-game frees on the emulator thread, so read them under `HoldGame()`.
  - `rc_client_get_game_info`, `_get_user_info`, `_get_achievement_info` and `_get_user_game_summary` read the client's own data without its lock while a worker or the emulator thread may change or free it. Use `GetUser()`, `GetSession()` and the events instead.
  - Nothing that loads, unloads or logs in goes through the client pointer the UI gets (null when disabled).
- Memory `rc_client` can read (`AchievementsLogic.h`, as `consoleinfo.c` maps the DS): 0x00xxxxxx main RAM (4 MB on a DS, 16 MB on a DSi, wrapped by its mask), 0x01xxxxxx the ARM9's data TCM (wrapped by its size), nothing else.
- Audio (`Audio.h`) is ported from the app's Oboe output. An SDL callback steers the buffered sound to a target fill by nudging the SPU's resampling ratio (the app's `AudioDriftController`, one class in `app/src/main/cpp` with the starving fraction a setting). It primes before it plays, fades in and out of gaps and trims what fast forward left. It differs from the app:
  - The emulator thread moves each frame's sound out of the SPU's 2048-frame ring into a ring of its own (8192 frames) that the callback reads. A PC runs a frame in a few milliseconds and frames come in bunches when one is slow (the timer limiter catches up), so about 1500 frames can arrive at once, which the SPU's ring can't hold with a callback's worth on top.
  - Targets are larger: low 1500 frames, medium 2000, high 2800 at 48 kHz (31 to 58 ms). The drift control counts the ring as starving below a quarter of the target, not half, because the fill's sawtooth is deeper.
  - Every latency primes (the app's plain mode is for Bluetooth-sized bursts, which a PC's callbacks never are).
  - The emulator runs 60 frames a second, a little faster than the DS's 59.83 Hz, so the base ratio is 60 / 59.83. Fast forward is the app's: sped up (and pitched up), or silent when muted (the default) or unlimited.
  - Threads: UI thread, apart from the emulator thread's hooks (`BeforeFrame` / `AfterFrame`) and the callback.
  - With no game or a paused one, the UI thread pauses the device (`PauseWhenSilent`, each pass of the frame loop) once the callback says it faded out, so no callbacks run in the menus. `SetInstance` with a game and `SetRunning(true)` unpause it; they run on the UI thread and the paused device runs no callback, so the faded-out flag they clear can't be set again by a callback from before. `--audio-wav` gets no silence for the paused time.
- Menu redraws (`presentPass` in `main.cpp`, the frame loop): with no game, or a parked one under a menu, the menus draw only when something changed. Otherwise the loop waits in `SDL_WaitEventTimeout` for up to 100 ms and polls again. A change is an SDL event, `redraw`, a messenger task, a RetroAchievements event, a new game frame, `App::NeedsFrames()` (toasts, popups, the on-screen keyboard, held input including the gamepad triggers, ImGui's queued input, a focus still to set, a save or load), a busy worker (library scan, metadata sync, badge downloads, art reads, the input capture) and the pass after it, a new library generation, a layout background decode that ended (its worker posts nothing, and the draw uploads it; one wake per decode, as a window that no longer draws never takes it), or 10 s since the last draw (the "Played 5 minutes ago" text). Each change draws two frames, since ImGui shows its input's result a frame later. Something new that changes the menus from another thread or with time must be one of these, or the menus look frozen until the next event. `--ui-script` (except during a `sleep` step) and `--frames` draw each pass, as their steps count UI frames. A minimized main window with no second window draws nothing (Wayland tells a program nothing about minimizing, so SDL may not report it there and the window still draws): with no game or a parked one the loop waits as above, and with a running game it still takes the frames at the game's pace but does not present them.
- Lua script folder sync (the app's `LuaScriptFolderSync.kt`, `desktop/src/lua/LuaScriptFolderSync.h`): an empty listing while scripts are known keeps the list. Android can hide a folder for a few minutes and list it as empty with no error flag, and dropping the list then would lose the switches and options for good. The cost: deleting every script by hand leaves their entries until a script is added back or the folder is unlinked.
- `ui/Icons.h`: `third_party/fonts/material-symbols/subset.py` reads this file and cuts the vendored font to exactly these codepoints, so an icon added here needs that script run again (see `third_party/README.md`).
- Library database (`LibraryDb.h`): `library.db` in the profile folder (SQLite, `third_party/sqlite`). One connection, used by the library's worker thread and, for last-played times, by the UI thread, so every call takes the lock. `PRAGMA user_version` is the schema version; a new entry in `kMigrations` (`LibraryDb.cpp`) runs once on open.

| Table | Since | Holds |
|---|---|---|
| `roms` | 1 | one row per ROM file found in the ROM folders (and files that turned out not to be ROMs, so a rescan doesn't read them again): path, the ROM's entry when it is in a zip or 7z, size and last write time (what a rescan compares), what was read from it, banner icon (32x32 RGBA). Version 3 fills `crc32`, `md5` and `sha1` (the whole ROM's, for the libretro DAT), computed once per file by the sync. |
| `play_history` | 1 | when each file was last played, by path, apart from `roms` so a rescan, a removed and re-added folder, or a game booted from the command line keeps it |
| `rom_config` | 2 | each game's own settings (`RomConfig.h`), by the ROM's RetroAchievements hash (its path when it has none), so they survive a move or rename. One row per field that differs from the default, under the app's `RomConfigDto` names. |
| `ra_hash_library` | 3 | RetroAchievements' hash library for DS (18) and DSi (78): every registered ROM hash to its game id, from the connect API's hashlibrary, replaced at most once a day (the app's `ra_game_hash_library`) |
| `ra_game_metadata` | 3 | one row per game id: what `API_GetGame` said (the app's `ra_game_metadata`, plus the title), when, and `fetch_status` (0 ok, 1 not found, 2 failed or due for a refresh) |
| `libretro_art` | 3 | a libretro thumbnail (No-Intro name and kind) that was not there (404), so it isn't asked for again until a refresh |
| `sync_state` | 3 | when the hash library, the libretro DAT and the last sync were done |

## 2D line format and compositor

### Accelerated line buffer (`GPU2D.h`)

Used with OpenGL or Compute 3D and by the wide check. Per screen, per line: planes 0-2 of 256 words and a control word. After a screen's 192 lines, in this order:

1. WideMelon wing planes: per line, planes 0-2 of the left wing's pixel, then the right one's, as `SoftRenderer::DrawWingPlanes` writes them on lines with 3D wings (control word bit 18). They sit in the screen's buffer so they always belong to the frame being composited, POWCNT's screen swap included.
2. The GPU 2D shadow's per-line state (`Shadow2DRecorder`, `GPU_Shadow2D.h`): `ShadowStateWords` per line, written when each line's job is built while the recorder is on. It is in the screen's buffer for the same reason. `GPU::LogHash2D` doesn't read it.
3. Unit A's buffer only: the weather layer (`GPU::SetWideWeather`). Per line, 256 words of the weather sprites' pixels as `SoftRenderer::DrawWeatherLayer` writes them on lines with 3D wings while it is on (r, g, b as in plane 0, top byte nonzero where a sprite is opaque).

### Control word bits

| Bits | Meaning |
|---|---|
| 0-4, 14-15 | master brightness |
| 5-7 | hi-res capture flag: bit 7 flag, bits 5-6 bank. After `PrepareHiresDisplay` rewrote them, bit 7 means the line shows a hi-res image and bit 5 that it comes from the stream (`HiresStreamTex`), not the VRAM display bank (`HiresBankTex`). |
| 8-12 | kept clear (the wings' fade moved to the wing planes) |
| 13 | `WingHeldBit`, set only in the GL compositor's own copy (`GLCompositor::PrepareWingHold`) |
| 18 | the line shows unit A's 3D in the wings, composited from the line's wing planes (`DrawWingPlanes`). A window that hid the wings gives black wings; a held line takes the copied wings as drawn. |
| 19, 20 | field edge carry, left and right (`CarryToEdge`) |
| 21 | white wings, for a white line (screen off or forced blank), from either unit |
| 22 | unit A shows 3D on BG0 on this line, whatever the windows do with it. The wing hold reads it to tell which half unit A is in. |

The control words are column 256*3 of the screen texture. They are uploaded over the frame's when the wing hold or hi-res capture display rewrites them: `WingHeldBit` set on held lines and cleared on others, `HiresDisplayBits` cleared on lines that don't show a hi-res copy. The wide check masks bits 18-22 and 8-12.

### Wings

- A wing has no 2D layers. It carries its edge column's planes (column 0 for the left wing, 255 for the right) when 3D is on top there with only the backdrop under it. It is then composited as the edge pixel would be with the wing's 3D pixel (blend or fade, the backdrop where the 3D is transparent, the edge's window effects). The compositor still checks the 3D at the edge, which this can't see: where that is not transparent, the wing's transparent 3D doesn't fall through to the backdrop (`WingPixel`).
- Where a 2D layer is over or under the 3D at the edge, the wing keeps the old look (`GPU2D::WingRaw3D`): the 3D as it is, transparent or not, with its `BLDCNT` fade (BG0 as 1st target, whatever the windows do). Both wings get the 3D whichever edge shows BG0, as the one wings bit says.
- `WingPixel` (`GPU_OpenGL_shaders.h`): the wide output's extra columns get only unit A's 3D layer, on lines with bit 18.
  - Unit A writes its control words into whichever screen it is on, so the wings follow the 3D to the bottom half too (the frontend shows that half wide when the player swaps screens).
  - Where the edge visibly shows the backdrop through 3D that is transparent there, the wing shows the 3D over the backdrop. Elsewhere it shows the 3D as it is, while 3D with alpha is composited as the edge would (compmode 4 blends over the backdrop; 0, 2 and 3 fade it with the edge's effects).
  - A margin pixel is its edge line's wing pixel, with the 3D at its own row and column. Lines that are all white (bit 21) get white wings.
- `WeatherPixel` (`GPU_OpenGL_shaders.h`, `GPU::SetWideWeather`): a wing pixel reads the weather layer a screen's width away (the left wing's column x reads x + 256, the right wing's x - 256). Opaque (alpha not 0) means the layer's pixel replaces the wing's composite as a plane 0 pixel, with the line's master brightness. A margin row has no line, so it never shows weather. Nothing shows past the layer's sides when a wing is wider than 256. The shadow draw treats a weather pixel as 2D, as the middle does.
- The edge's 3D is taken one native pixel in, because squeezed geometry ending at the screen's edge can miss column 255. The 2D renderer gives the edge columns their neighbor's window mask for the same reason. A squeezed screen-wide quad (Contra 4's fades) would otherwise leave the wing's 3D transparent where the edge's is not.
- `PrepareWingHold` (`GPU_OpenGL_Wide.cpp`) decides which wing lines are held (`WingHoldLines`, and `WingHeldBit` in `WingCtrl` for the shader) and which halves are copied after drawing (`WingCopy`).
  - A half is held while unit A's 3D is in the other half this frame (bit 22), it had its own 3D in a copy made at most 2 frames ago, and it has not been held 2 frames in a row.
  - Only lines that had 3D wings (bit 18) in the copy and would be black now are held, so 2D-only and white lines stay. Bit 22 is set whatever the windows do, so a window that hides the wings on every line of unit A's screen still counts as unit A being there.
  - Games with 3D on one screen never have unit A's 3D in both halves, so they never copy or hold.
- `HeldWingsTex` (`GPU_OpenGL.h`): the held wings, copied from an earlier output at the output's scale (`CopyHeldWings`). A held line (control word bit 13) reads it instead of drawing its wings. Without a margin it holds the left wing, then the right wing, at the output's rows, so a pixel right of the left wing reads 256 * scale columns less. With a margin it holds the whole output's wings and margins where they are. A margin row is held with its edge line.
- Margin: the GL compositor output is `viewWidth x scale` wide. `margin` is the 3D's vertical margin (0 unless the view is wide): the 3D target is `192 + 2 * margin` rows tall, all shown in the top half.
  - A margin row has no 2D line, so it is drawn as a wing pixel of the nearest DS line (0 or 191), with the 3D at its own row and column (`MarginEdge`).
  - `shiftX` and `shiftY` are the 3D's view shift (`GPU3D::ViewShiftX`, GL renderer only): the native 256 x 192 starts `WingLeft()` columns and `RowsAbove()` rows into the top half.
  - `PrepareWide()` builds the wide shader at its first call; if that fails only 256 works.
- `CompShader` is built with highp floats above scale 8. At mediump (possibly fp16) the 3D fetch's coordinates on the right of the screen step by only 1/8 of a native pixel and texel indices past 2048 by 2, so 12x and 16x 3D would show at about 6x-8x. Below 9x it stays mediump.
- `GLCompositor::WideFieldState` (`GPU_OpenGL.h`, the field edge carry): `EdgesTex` holds the output's two edge columns per side (DS columns 0-1, then 254-255) at the output's scale, all rows. `Rows` has one bit per output line (`half * 192 + line`): the left wing's 12 words, then the right's. The counts and `Readback` are only for the check (`GPU::WideField` 4). A program or target that fails turns the pass off for the compositor's life (`Failed`).
- Adreno bug (`GPU_OpenGL_shaders.h`, wing hold): the hold for lines 0-31 was dropped when the shader read it as `uWingHold[line >> 7][(line >> 5) & 3]`. So the flag is read from the line's control word (bit 13, `WingHeldBit`), not from a uniform bit mask.

### Comp1x

`GPU::Comp1x` draws a screen half that the full draw would only upscale at 1x, into a corner of its half of the frame. The frontend shows it nearest-upscaled, so a half costs `1/Scale^2` of its full draw.

- Output: `HalvesAt1x` bit h (0 top, 1 bottom) marks a half drawn small. Its image is the first `ViewWidth x 192` texels from the half's first row (`h * 194 * Scale`, the row the full draw starts it at). The half's other rows hold whatever they held before. `HalfScale` is the scale those halves were drawn at: 1, or with filtered 2D the filter map's (`Scale` is then a multiple). The image is then the first `ViewWidth * HalfScale x 192 * HalfScale` texels, shown nearest-upscaled by `Scale / HalfScale`. Every half in `HalvesAt1x` has the same `HalfScale`.
- `PlainHalves` returns the halves whose full draw is a nearest upscale of the 1x draw (at 1x every pixel's coordinate is the center of its native pixel).
  - A half is plain when no line shows a hi-res capture image (bit 7).
  - In a wide view also: no line has unit A's 3D (bit 22; so no 3D wings, bit 18 only comes with it), no line takes held wings, no line carries edge columns (bits 19-20), and the half's wings are not copied this frame. The wings left are black or white from the control word alone.
  - In the 256 view (no bit 22): no pixel of a display mode 1 line composites the 3D layer (compmode 0-4 in plane 3's top byte).
  - A screen that is off (`FillScreensOff`) is black whatever its 3D is; the wide view counts it as plain since it clears bit 22, the 256 view doesn't, which only costs the saving.
- It runs only above 1x, in frames with the frame's own lines that draw nothing over the output (the shadow) or with another program (the filter). Mode 1 is for the wide view only: its program is highp, so the 1x pixel is exactly what each full-draw sub-pixel gets, where the 256 view's mediump coordinates can round a sub-pixel into the next native pixel on an fp16 GPU. Check mode 3 finds plain halves the same way in both views, draws them in full and compares (`CheckComp1x`).
- With filtered 2D a plain half is drawn with the filter's program at the map's scale M.
  - A sub-pixel s at scale S reads map texel `(2s+1)M/(2S)`, which is `s/(S/M)` when S is a multiple of M. That is native pixel `s/S` over M, and nothing else it reads depends on s, so the full draw is a nearest upscale by `S/M` of the draw at M.
  - That program reads `gl_FragCoord` rather than its varying (except Filter2D 3, whose varying is mediump in the 256 view), so this holds in the 256 view too.
  - When capped (`GPU::OutputCap`) the filter's program is the capped one, which keeps its ratio, so at a draw scale D it reads the pixel's own texel at D = M.
  - A plain half reads no 3D, so the 3D's scale doesn't matter.
  - The filtered halves need an output scale above M and a whole multiple of it: at 4x with the 4x map (16x 3D on the Fold's cover screen) and at non-whole ratios (`OutputCap` bit 2, for example 8x 3D at 6x) halves are drawn in full.

### Output cap (`GPU::OutputCap`)

OpenGL and Compute. The compositor's output is capped at the scale the frontend shows it at (`Renderer3D::SetOutputNeed`, from how big the screens are drawn) while the 3D keeps rendering at the full internal scale.

- `GLCompositor::CappedScale`: the output goes down to `scale / d`, the largest d up to 4 that divides the scale and leaves the output at least the need.
  - The main draw makes each output pixel from the d x d 3D pixels under it (the DOWN3D programs, in the 256 view and a wide one, see `OutputCap3D`).
  - `scale3D` is the 3D's scale: the output scale, or a whole multiple of it up to 4, or (bit 2) between scale and twice it.
  - Above `scale` the main draw uses the view's DOWN3D program, built the first time it is needed (with the hi-res capture pass's while that is on, `SetOutputCap3D`). If it fails to build, the output stays at `scale3D`.
  - A call that changes the output's scale works like a scale change, so hi-res copies (at the output's scale) start over.
- Values: 1 caps by the frontend's need (default), 0 keeps the internal scale, bit 2 always allows a non-dividing scale, bit 4 never does (bit 2 wins; `GLCompositor::OutputAnyRatio`).
  - With bit 2 or deband on, the output can go to a scale above half of the 3D's that doesn't divide it (8x gives 5x-7x, 12x 7x-11x, 16x 9x-15x), the smallest one at least the need.
  - The scale stays whole so pixels keep native pixel edges, and the DOWN3D programs weigh each 3D pixel by how much of it the output pixel covers (an exact area resample in `OutputCap3D` 0).
  - By default (1) it follows `OutputCapDeband`, because it only pays while the frontend debands the frame.
  - On NVIDIA Tegra (`GLCompositor::IsTegra`, from `GL_RENDERER`) it stays at whole ratios even with deband on, because a fractional DOWN3D costs more than deband saves. Bit 2 still forces any ratio there.
  - A need of 0 (unknown, as on desktop) means no cap.
- Hi-res capture copies are at the output's scale too, with the capture pass reading the 3D at its own (`GLCompositor::RunHiresCapture`). Filtered 2D is capped too (its map stays at the scale the 3D's scale gives it, `PrepareFilter2D`), but not its identity mode (`Filter2D` 3), nor the GPU 2D shadow (`GLCompositor::OutputNeed`).
- Entry `kCompositorFS_Down3D_Entry` (defined `DOWN3D`, `GLCompositor::Down3DFS`; with `WIDE` for a wide view) replaces `kCompositorFS_Nearest_Entry` for an output below the 3D's scale. `u3DScale` is the output's scale. Each output pixel spans `p/q x p/q` pixels of the 3D (`u3DRatio`, so the 3D is at `u3DScale * p/q`): `r x r` at a whole ratio r (q = 1), and 2 or 3 a side, some only partly, below ratio 2 (`Block3DAt`). All sub-pixels are in the output pixel's native pixel, so their planes and control word are its own and only the 3D differs. Modes (`GPU::OutputCap3D`):
  - 0: each sub-pixel gets what the full-scale draw gives it (its center in native pixels, `Fetch3D`'s maths with the same truncation, the composite, master brightness, the 8-bit expansion). The output is their average weighted by coverage, rounded to nearest, `(sum + n/2) / n` per channel with `n = p * p`. That is exactly an area resample of the full-scale output (a box filter at a whole ratio).
  - 1 and 2: one composite per output pixel on one 3D pixel made from the block (`Average3D`), cheaper and inexact. A wing's edge probe asks whether any of the block's rows has 3D at the probe's column. They are off where a 3D-on-bottom blend saturates (`BlendSaturates`): clamping the composite of the average is not averaging the clamped composites, so a textured block can come out brighter. 2D, padding rows, master brightness, the 3D-reading compmodes, hi-res capture lines and held wings are as in mode 0.
  - 3: mode 1 where that can't leave a fringe, else mode 0. It reads the block's alphas first (`Block3DAlphas`, by `textureGather`). A block with no alpha composites once with no 3D. One with the same alpha all over composites once on the bilinear average, off only by the rounding of a color average. Mixed alphas, a 3D edge over 2D, and a blend that can saturate get mode 0's exact composite, as does a wing pixel whose rows don't agree on the edge probe. The alphas are compared as stored, stricter than the 5 bits `Fetch3D` keeps.
  - Gather: a gather at P reads the 2x2 texels from `floor(P * size - 0.5)`. At a corner `P = (first + c) / size` it lands half a texel from either footprint, the most that rounding or sub-texel precision can be off by without leaving it. Along an axis 2 texels need one gather, 4 need one around each half, 3 need one around each corner. So a 2x2 block is one gather, 3x3 or 4x4 four, 2x3 two.
  - In a wide view the 3D target is as wide as the output, so the 3D column under a sub-pixel (from the output's left edge, at the 3D's scale) is that column plus the X scroll, in the middle and the wings. A wing pixel of a 3D line is `WingPixel`'s for each sub-pixel, edge probe included (at the probe's column and the sub-pixel's row, both at the 3D's scale). Held wings are copies of earlier outputs at the output's scale, read as the full-scale program reads its own.
  - With `FILTER2D` (`Down3DFS` filtered variants; never identity mode): each sub-pixel reads its planes where the full-scale filtered draw does, from the map at the 3D's scale (`FilterPlaneCoord`), and its 3D as `FilterFetch3D` does. The map is at the scale the full-scale draw would use (`PrepareFilter2D`).
    - When the output scale is a multiple of the map's scale M (with the 3D's too), the output pixel is inside one map texel whose edges are on 3D pixel edges, so every sub-pixel reads the same texel (`(2s+1)M/(2*S3D)` is `s/(S3D/M)` with S3D/M whole) and every mode works as above.
    - Otherwise the block's corner sub-pixels' texels are compared. A texel's x depends only on the sub-pixel's x and its y only on its y, each never decreasing (the block is `sub0 + (0..count-1)` on each axis, with no gap, wide offset or clamp inside: `FilterSubPixel` took those off first), so when the first and last covered sub-pixels share a texel every sub-pixel does.
    - A pixel where any sub-pixel's planes differ is drawn per sub-pixel by the full-scale filtered draw and averaged (`FilterDown3D`), in every mode.
    - The second half's rows are `192 * u3DScale` past its half's rows, a multiple of q, so counts and weights are those of its half.
- Capped hi-res capture program (`DOWN3D`): copies are at the output's scale (`uScale`) and the 3D is `u3DRatio` times that. A texel's source A is made from the 3D pixels under it (`Block3DAt`).
  - Mode 0 composites each as the full-scale capture would, averages the 6-bit color weighted by coverage (rounded to nearest) and sets the alpha bit where at least half the weight has it.
  - Modes 1 and 2 composite once on one 3D pixel made from the block (`Average3DCapture`). Mode 3 does that where the alphas agree and mode 0's maths where they differ or the blend can saturate.
  - The words have 5 bits a channel, so the result is close to a box filter of the full-scale copy, not exact.

### Hi-res capture

- `PrepareHiresDisplay` decides which VRAM display lines show a hi-res bank copy. The 2D renderer flags candidates (control word bit 7, bank in bits 5-6).
  - A flag is cleared when the bank's copy is not valid for the line's row (VRAM display line L shows bank row L), an earlier capture wrote the bank without a pass redoing it (the record's `StaleMask`), or this frame captures into the bank at a non-zero offset (at offset 0, line L reads row L before capture line L writes it, so it sees the last pass's copy, as native does).
  - One copy is bound (unit 3): the bank of the first candidate line, other banks stay native. Bits 5-7 are cleared on every other line too, and bits 5-6 on lines that stay, because the shader reads bit 5 as the stream flag.
  - It returns whether any line shows a hi-res image, and then `CtrlWords` is what the shader gets. Regular display lines can also show a hi-res image (`PrepareHiresStream`).
- A game with 3D on both screens can send one captured image to a screen twice in a row: by VRAM display, then, once the screens swapped, on unit B some way the stream can't see (a scaled BG, say).
  - If regular display lines match no stream, the VRAM display lines of a frame that swapped stay native too, or a screen would alternate between hi-res and native.
  - A frame whose regular display lines are all one color says nothing, so it goes by the last frame that did.
  - (With one screen black, unit B has nothing to match every other frame, and the other screen still needs the same answer on both. Without a swap the other frame shows that screen the same way, so there is no reason to give the hi-res image up.)
- `GPU_HiresStream.h` stream source: the one source a frame's lines are streamed from, or -1 (`MaxSources` is 8).
  - The lines that can tell are regular display lines that are plain and not uniform (uniform lines still show the image once it is picked). The source most of them match wins.
  - One line can't decide (a static HUD row can equal an older capture, and the top of two captures can be the same). A tie goes to the first source, so a bank's copy beats the older scratch one.
  - A source matched by under half of those lines is not a stream.
  - `anyDetail` says whether such lines existed, so a -1 means either the lines came from elsewhere or there was nothing to tell by. It stays false without any source, since nothing is scanned then.
- Capture compositor shader per-line words (`PlanesTex` x 768 and 769): the capture control word, and a line word with bits 0-8 the 3D X scroll, bit 9 source B from `BankBTex`, bit 10 `DoCapture` had a source B, bits 16-23 the `BankBTex` row.

### Filtered 2D (`GLCompositor::RunFilter2D`)

Both programs draw `kHiresCaptureVS`'s triangle over their target and write a texel of two words:

- r: the native pixel it shows, `x | (y << 8)`, y counted from the top of its screen, since a map entry never leaves the sub-pixel's screen. This keeps a map in R16UI.
- g: the key MMPX compares, the color in 6 bits per channel (bits 0-17), plus bit 18: a 3D slot (the color is what shows if the 3D is transparent there), and bit 19: a line that stays as it is. The rest of the key is then the pixel's position, so no two pixels on such lines compare equal and MMPX can't pick or change them.
- Partial redraw (`GPU::Filter2DRows`, default 1): when only some lines' keys changed, each pass redraws only the rows those lines can reach, scissored, over targets that keep the rest.
  - Keys are per native pixel, so pass 0 redraws the changed lines.
  - An MMPX texel at row y reads source rows y/2 - 3 to y/2 + 3, clamped to its screen, so `WidenFilter2DRuns` widens each run to the rows whose y/2 is in that range, and merges runs that touch, over the gap between screens too.
  - A full redraw happens when the targets don't hold this mode's map (pass count or identity mode changed). With no changed line the map is reused as is.
  - 0 always redraws all. 2 checks: after a partial redraw, every 30th one draws the whole map again and compares (`CheckFilter2DRows`).

### GPU 2D shadow renderer

CPU 2D stays the real result. The GL compositor redraws the lines it can prove it matches, at output resolution, for display only. `GPU::Shadow2D` is null while it is off and then none of this runs. Nothing here changes emulation, 2D output or savestates.

- Recorder (`Shadow2DRecorder`, emulator thread, runs while each `LineJob` is built, only records):
  - each line's state block (`GPU2D::AccelShadowStateStart`) written into the line's framebuffer, so it follows POWCNT's screen swap, threaded 2D and the Blit after the readback like the wing planes do
  - a copy of the palette and OAM as of the frame's last line, because games write them in VBlank before a Blit at line 215 (driven by `GPU::PaletteDirty` and `OAMDirty`, which nothing else reads)
  - the frame's sprite instances, one per sprite and run of lines with the same OAM and OBJ state
  - which pages of the flat VRAM copies changed since the compositor last uploaded them, and the last line of the frame where a page's bytes really changed. Lines before that stay on the CPU, since the compositor only has the frame's last version.
- `PrepareShadow2D` draws a line when the recorder can vouch for it (feature-eligible, this frame's, not before a real mid-frame change of its unit's memory, its sprites fit), it shows no hi-res capture image, its wings aren't held, and the mode wants it.
  - Mode 1 only draws where it gains: a line with a rotated or scaled BG at 2x and up (`Shadow2D::HiresBGs`), or whose 2D the wide config sends into a wide view's wings. Up to `MaxSharpAffineScale` those BGs are sampled at the output's sub-pixels (`F_HiresShift`).
  - The decisions go into the uploaded copy of the block (`F_Drawn`), never a uniform mask (see the Adreno gotcha in `MODS.md`).
  - Then the drawn lines' memory and sprites are uploaded and the OBJ pass and planes pass run.
- Two stages, all drawing quads over the drawn lines. Shaders: `kCompositorFS_Nearest_Head` with `SHADOW2D` (and `WIDE`), `kCompositePixelFS`, `kCompositorFS_Nearest_Main`, `kShadow2DMemFS`.
  - Planes pass (`SHADOW2D_PLANES`, `RunShadow2DPlanes`) rebuilds each native pixel's planes 0-2 as `SoftRenderer::DrawScanline_BGOBJ` does (text BGs, normal sprites, BLDCNT blending, windows, affine and tiled extended BGs; no mosaic yet) into `PlanesTex` (`ViewWidth x 384` at 1x, no gap between screens).
    - The composite (`RunShadow2D`), at output resolution after the compositor's own pass, reads its native pixel's planes and runs the compositor's maths.
    - The planes don't depend on the sub-pixel while every drawn layer is a text BG, a normal sprite or a 1:1 affine BG, so this costs `1/Scale^2` of the per-sub-pixel work (planes per output pixel cost the Adreno 640 14 ms a frame at 4x).
  - A rotated or scaled BG (`HiresBGs`, 2x and up) is sampled at each output pixel's position instead.
    - The planes pass also writes into `StackTex` the pixel's stack without those BGs and where each would go. The affine composite (`SHADOW2D_AFFINE`, over runs of such lines) samples those BGs at the sub-pixel, puts them in and works the planes out.
    - At the native pixel's first sub-pixel it gives exactly the planes the planes pass wrote.
    - Its line constants are uniforms, one draw per run of lines that share them (`Shadow2D::AffineRunContinues`).
    - Passing them as flat varyings from a vertex shader, one quad per line, made the Adreno 640 draw whole groups of lines black at 8x. Fetching them per fragment fixed that but cost about twice as much.
  - The planes pass sets both targets' write masks itself (before the clears, since `glClearBuffer` obeys them). The OpenGL 3D renderer leaves draw buffer 1 masked (its translucent, edge and fog passes) until its next frame, and the compute renderer never sets it, so after a switch from OpenGL it stays as OpenGL left it. Without this `StackTex` went unwritten and the affine composite read stale stacks (Mario Kart's bottom screen at 2x and up: frozen racer icons, a garbage band in rank swaps).
  - The planes pass clears the second plane at the start, as `SoftRenderer` does with `EngineBNoHold` (debug builds, where the check runs). Without it unit A's pass starts with what unit B's last pass left, which is always 0, but unit B's starts with unit A's leftover from the same line. So the recorder keeps the unit B lines that could read it (a backdrop alpha blend) on the CPU. The third plane's leftover is never read: with nothing over the backdrop the planes only take `ColorComposite(backdrop, plane 2)`.
- Quad runs: two triangles per stretch of a row the pass draws, for each run of drawn lines that are alike in which parts of their rows it draws (wings, middle, carried wings).
  - They go into the output (rows of Scale pixels, the 2 padding lines, the top screen's lines below its margin) or `PlanesTex` (no padding).
  - Lines with BGs sampled at sub-pixels (`F_HiresShift`) go in `AffineQuads` for the affine composite (unless `debug.melonade.gpu2daffine` draws them as the others), in runs that share their first line's constants (`AffineRunContinues`), one `AffineRuns` entry and draw each.
  - A screen whose matrix changes every few lines (Animal Crossing's sky, a perspective floor) would take a draw a line. Past `MaxAffineRuns` (8) its runs only follow the lines and the shader reads each line's constants from its block (`AffineRun::PerLine`).

## Threaded 2D (`GPU_Threaded2D.cpp`)

- `StartHBlank` queues each line's job in a ring (`Ring2DSize` 256) and the 2D thread draws them in order. The emulator thread still changes all state, so a queued job only needs the memory it reads to stay as it was.
  - Whatever writes LCDC banks it may read, the flat copies, the framebuffers or the renderer runs `Sync2D` first. Palette and OAM are copied into the job (`Start2DJob`).
  - With an accelerated 3D renderer all lines are drawn by the GL compositor's Blit at line 192, or with `LateBlit` just before the 3D render at line 215 (with `BlitAfterReadback`, in capture frames, just after it).
  - The thread is idle between frames (`FinishFrame` and `NDS::RunFrame` sync), so the frontend can read framebuffers and save states as before. The 3D line is copied into queued jobs (`Snapshot2DScanline`), so software 3D works threaded too.
- While display capture is armed, lines are drawn on the emulator thread after a `Sync2D`, because `DoCapture` writes VRAM and `VRAMDirty` and the GL renderers' `GetLine` needs the GL context. Capture is armed at line 0 and stays on until VBlank, so a frame that captures goes back to drawing on the emulator thread from its first captured line, and the next frame starts on the 2D thread again.
- A frame queues 193 jobs at most before the frame-end barrier (line 262's sprites, usually drawn inline, then lines 0-191), so the ring is only full if a game rewrites VCount to stay in the visible lines. With `HeldTo2DThread` a frame that holds its lines can queue 384 (their engine B parts, then the rest at line 192), and the last of them wait for a slot.
- Display capture with an accelerated 3D renderer and `DeferCapture2D`: lines aren't drawn at their HBlank but held in `Deferred2DJobs` and drawn in order on the emulator thread by `Flush2DDeferred`, at the latest by the `Sync2D` before the compositor at line 192 (capture frames keep the Blit there, or with `BlitAfterReadback` move it to just after the 3D render).
  - The 3D frame is submitted at line 215 and read back into a GL buffer at line 0 (with `BlitAfterReadback` right after the render). The first captured line maps that buffer (`GetLine(0)`), which waits for the GPU. Drawing at line 192 instead gives the GPU the whole frame to finish.
  - This works with threaded 2D on or off: the ring is drained when the first line is held, and a line that isn't held draws the held ones first, so nothing is queued while lines are held (but see `HeldTo2DThread`).
- Held lines count as not drawn yet for every barrier: `Sync2D` draws them, `Is2DThreadBusy` is true (the flat copies), LCDC writes sync (`Queued2DReadsLCDC` is set) and LCDC reads draw them first (`ReadVRAM_LCDC`), since `DoCapture` writes an LCDC bank and capture source B reads one. A game that touches any of that mid-frame gets an early draw, which costs what drawing at HBlank did.
- `HeldTo2DThread` moves held lines to the 2D thread, and then held lines read palette and OAM copies like queued ones. 2D is still drawn on one thread at a time (the renderer has state of its own), so every draw on the emulator thread waits for the ring first.
  - Bit 1: engine B's part of each held line is queued at its HBlank (a ring slot points at the held job), so the ring holds only those parts while lines are held, as it is drained at the first held line. Engine B reads no LCDC bank and only engine B's flat copies, palette and OAM, so its barriers wait for the ring and leave the held lines held. The held lines' palette and OAM copies stay until their engine A part is drawn (`Start2DJob`).
  - Bit 2: in frames whose Blit waits for the 3D render, line 192 fetches the held lines' 3D lines into the jobs and queues them (`Queue2DDeferred`), so `DoCapture` runs on the 2D thread during lines 192-215. What it writes (the LCDC bank, its `VRAMDirty`, the hi-res capture record if there is none yet, `NativeCapturedSincePass`) is only read or written on the emulator thread after `Held2DDone`: `Sync2D` (savestates, mapping changes, LCDC writes, POWCNT, a Blit, `FinishFrame`), LCDC reads, and line 215 before the 3D render (or, after a VCount write, the next line drawn or the frame end).
  - Bit 4 moves that last wait to the Blit after the render. Bit 8 leaves out POWCNT writes and LCDC reads of banks the capture doesn't write (`Held2DWrites`).
  - Bit 16: bit 1's engine B parts are put in the ring without telling the 2D thread (`Jobs2DEnd` runs ahead of `Jobs2DQueued`) and shown in batches. Every wait for the ring counts them (`Is2DRingBusy`, `Wait2DJobs`) and shows them, or draws them itself when the 2D thread has nothing else left. A wait for earlier jobs only (a slot or a palette copy) leaves them hidden, which is fine since nothing waits for them then.
  - Bit 32 backs off after early waits.
- `Run2DThread` stores `Jobs2DDone` with `seq_cst` (also a release for the barrier: the line is drawn and its memory read) so it pairs with `SyncSleepers` and `SyncTarget`: a barrier going to sleep either sees this count or is woken. A sleeper stores its target before it adds itself to the count, and the loads here are in the opposite order, so a sleeper seen here has its target in place. It is only woken once its count is reached, not for every line before it.
- `Wait2DJobs` target: `SyncTarget` is the lowest of the pending sleeper counts (not reached yet), kept so each time a sleeper is about to wait.
  - The 2D thread only notifies once the target is reached, so the target is stored before the sleeper shows up in `SyncSleepers`, and must never sit above the count of a sleeper that still waits.
  - A sleeper takes the target over when it is the only sleeper, when its count is lower, or when the target was reached (stale: its sleepers have been notified and will leave or re-arm).
  - A pending target below its count stays: another sleeper is still owed that wake, and it never raises the target over them.
  - `notify_all` wakes every sleeper and each re-arms or leaves. Until the first of them re-arms a reached target, the 2D thread's check passes on every job it finishes, each a cheap `notify_all` with nobody (or only sleepers that leave) to wake.
- `GPU_CaptureReads.h` (debug, `GPU::CapReads`): how often games read what display capture wrote, per capture, to size up lazy capture (keep the capture on the GPU, copy to the CPU only when needed). It only counts. Display capture writes only a bank mapped to LCDC (`SoftRenderer::DoCapture`), and a bank has one mapping at a time (`GPU::MapVRAM_AB/CD`), so what a capture wrote can be read only these ways:
  - must-copy: an ARM9 or DMA read through `GPU::ReadVRAM_LCDC`, or a VRAMCNT change that hands the bank to BG, OBJ, texture or ARM7. Both count however much of the bank they touch.
  - the GPU could do it: display mode 2 (`GPU::Snapshot2DScanline`, when the line's job is built) and capture source B (`DoCapture`). They go by the row they read, and the compositor says per frame and bank whether its hi-res copy was used (`NoteHiresDisplay`, `NoteHiresSrcB`).
  - a savestate or rewind snapshot being saved.
  - A capture holds the bank rows (512 bytes each) it wrote until later captures have replaced all of them and it has ended, so captures into different parts of a bank are alive side by side, and a later read counts for each. A CPU write doesn't end a capture; it is only flagged. A capture that ended unread is "ow" if the CPU wrote to the bank meanwhile and "owrow" if in the rows it held. Everything runs on the emulator thread. Capture lines are never drawn on the 2D thread (`GPU::Begin2DJob`), and display mode 2 is counted when the job is built.
  - The same switch traces why held capture lines are drawn early (`CAPFLUSH` once a second, `CAPTRACE` per frame): `GPU::Flush2DDeferred` says what asked for it and whether it maps the 3D readback, DMA and NDMA starts reading LCDC VRAM are noted, and each frame's reads of a captured bank are judged against the lines a barrier that only cares about rows would still hold.
    - `ModelRows` is what those lines would have written: a held line adds its destination row when its job is built, whether or not the real barrier has drawn it since. Any other barrier empties `ModelRows` (`NoteBarrier`, and the non-read causes in `NoteFlush`). A read doesn't empty it unless it hits a row in it.
    - A read of a row in `ModelRows` is an overlap (needs what held lines wrote, so even that barrier flushes). Any other read while lines are modeled as held is disjoint, including a row a later line will overwrite. A 128-wide capture counts for its whole row.
  - A frame's verdict: `ovl` (at least one overlap), `dis` (reads while lines were held and no overlap), `noheld` (all reads with no lines held, so never an early flush, as with a DMA after line 192), `noread` (a capture frame with no reads of a captured bank). Only `dis` and `ovl` say anything about a narrower barrier. LCDC reads outside banks A-D or of unmapped ones flush too and hit no row: they count as `stray` and make the frame `dis`.
  - Flat VRAM barrier (`CAPDIRTY` per frame, and the dirty part of `CAPFLUSH`): each check of the flat copies that finds something dirty while lines are held says which tracker fired, which held lines it flushes, who wrote since the last check, and whether those lines could care.
    - A line job holds both engines (`LineJob::BG[2]`, `OBJ[2]`, drawn together by `SoftRenderer::RunJob`), so a write on either engine's copy flushes both engines' lines.
    - Display capture only reads engine A's output, so a write to engine B's copy can only change engine B's held lines.
    - With `GPU::EngineBNoHold`, engine B's part is drawn right away and only engine A's stays held: a dirty engine B copy is no barrier, `used` and `effect` only ask about engine A, and engine B's writes are only counted as `bskip` (checks with lines held), `bchg` and `bsame`.
  - `used` is one-sided: no means no enabled layer on any held line of that engine can read a dirty page. Yes only means it can't be ruled out.
    - It works at 512-byte page granularity and takes a whole layer's range from BGCNT and DISPCNT (all of its map and all 1024 or 256 tiles or its whole bitmap, whatever the scroll, line, windows or map select).
    - OBJ is coarser: any held line with sprites counts as using all of that engine's OBJ VRAM, and any BG or OBJ extended palette in use counts for the slot or whole palette.
    - `effect` asks the same about only the pages where a write changed the value (with no write seen, a mapping change say, all dirty pages count as changed).
    - It goes by page number modulo 16 KB to catch a small bank's mirrors, so it can say yes for a page that didn't change.
    - A write that changes a word and one that changes it back both count as changed. A mapping change in the same line as a write isn't seen, and with several banks overlapping a location the value compared is them ORed together. Those two can make a wrong no.

## OpenGL renderer

- `RenderShader[]` layout (`GPU3D_OpenGL.h`; bit 0 of an index is always W-buffering):
  - `[0]` Z-buffer and `[1]` W-buffer, selected per pass with `uRenderMode`; `uDepthBias` is cached per program (GL keeps a program's uniforms across `glUseProgram`, so the cache only has to follow what the code set).
  - `[2]` and `[3]` are framebuffer fetch builds (`GPU::GLTransSkip` bit 2), used only by translucent draws, made at the first frame that wants them (`PrepareFetchShaders`).
  - `[4]` is the Z-buffer opaque build without discard (`GPU::GLNoDiscard`, `PrepareNoDiscardShader`); it has no `uRenderMode` and draws only opaque.
  - `[FullShader + id]` (`[5]`-`[9]`) are twins of `[0]`-`[4]` with the old texture decode path, for polygons the heap doesn't serve (`RenderKey_TexFull`, `PrepareFullShaders`); while texture cache step 2 runs, `[0]`-`[4]` are built without that path (`TexCacheOnly`).
  - `[EdgeShader + id]` (`[10]`-`[19]`) are `GPU::GLEdgeMark` 1's builds of `[0]`-`[9]` whose opaque fragments write the edge flag; only `[10]`, `[11]`, `[14]` and the twins `[15]`, `[16]`, `[19]` (the opaque draws' programs) are built, at the first edge-marking frame (`PrepareEdgeShaders`), and used for those frames' opaque draws only (`UseRenderShader`).
  - `[EdgeLineShader + id]` (`[20]`-`[29]`) are the same with `GPU::GLEdgeFast` bit 1's flat varyings.
- Sun shadow depth bias (`uDepthBias`) is three of the DS's 0x200 steps in 24-bit depth. A floor's depth can round one step nearer than the shadow's own and the feet can sit a little off it, and a character drawn under its own projection (Pokemon White's) is several steps nearer than its true place, so it still hides its own shadow.
- Edge marking (`GPU::GLEdgeMark`, `GLRenderer::BuildEdges`): an opaque fragment's edge flag is set when one of its four neighbors, one DS pixel away (`uEdgeScale` target pixels, the edge pass's offset), is outside the polygon. This is the hi-res form of the software renderer's flags (span ends, top and bottom rows).
  - `EdgeTex` holds the polygon's outline only, so a fan's inner diagonals don't count: one texel per edge, `(nx, ny, c)`, the inward unit normal and `c = -dot(n, v0) - reach`, where `reach` is how far the farthest of the four neighbors is from the edge's line (`scale * max(|nx|, |ny|)`) plus a little for neighbors right on it.
  - A neighbor is outside an edge's half plane when `dot(n, p) + c < 0`. `fEdgeInfo` is the first texel (low 16 bits) and the edge count (high bits).
  - A count of 0 (lines, polygons without area, every polygon with `GLEdgeMark` 2) flags every fragment.
- Floor seams (`GPU::GLSeams`, default 0, only changed by a debug switch). GL fills only pixels whose center is inside a polygon. The DS fills each span from the left edge's pixel to the right edge's inclusive, so a pixel an edge passes through belongs to the polygons on both sides. Where a T-junction's vertex is rounded a little off its neighbor's edge (Pokemon Gen 4 floors) GL leaves a crack under a pixel wide that the DS covers.
  - Bit 0 (1): vertices keep the hi-res position's fraction at scales above 1x instead of truncating to whole target pixels.
  - Bit 1 (2): opaque polygons (not lines, translucent, wireframe, depth-equal, shadow or shadow mask polygons) get a skirt one target pixel wide (half a DS pixel at 1x), built by `GLRenderer::BuildSkirt` around the rim `BuildPolygons` just wrote (`VertexBuffer[rim]`, `poly->NumVertices` vertices in polygon order).
    - Each edge moves out along its normal and a corner goes where its two moved edges meet, capped at twice the distance for sharp corners (left where it is for a spike that turns back on itself).
    - The outer corner's depth, W, color and texcoords come from the plane of the corner's triangle with its two neighbors, perspective-correct as GL interpolates them (over 1/W, the Z-buffer's depth linear). Colors stay within the polygon's own range, depth and W within their range widened by its own span.
    - The skirt is new vertices (outer corners, with the rim vertex's edge info) and two triangles per edge between rim and outer corners in `SkirtIndexBuffer`.
    - `RenderOpaquePass` (pass 1 of `RenderSceneChunk`) draws skirts after the opaque polygons and only over the clear plane (by stencil), so they fill cracks and edge pixels against the background, the polygons stay as they were, and where two overlap on a surface nothing fights over the overlap.
  - Skirt texcoords stay a 16th of a texel inside the polygon's own range on every axis. The range's ends are texel boundaries (a sprite's 0..80) and the texel just past one isn't the polygon's: on an axis that clamps it is the next row of a sprite sheet (Gen 4 battle sprites are cut from a 256x256 sheet and their skirts drew a line of the neighboring sprite), on one that repeats it is the texture's other side. The skirt's fragments lie between the rim's value and this one, so the lookup truncates to a texel the polygon has.
- Compressed (4x4) textures (`TextureFetch_Compressed`): a block's 4 bytes hold 2-bit indices. Index 3 is transparent (`vec4(0)`) when the block's palette word has mode 0 or 1 (bits 14-15). That word is in slot 1 at `0x20000 + half the block's offset in its slot`, `+0x10000` from 0x40000 on. Inside one 128 KB slot that address grows with the block's, so the index data read is from the first block's word to the last one's.
- `GLTransSkip` bit 2 (`FetchClear0`, set in `FillShaderConfig`; `DrawClearPlane` clears the stencil to 0xBF for it) drops pass 2.
  - Pass 3 draws in polygon order: non-shadow translucent draws use the framebuffer fetch program with blending off, which writes the source as it is where the destination alpha is 0 (the clear plane, so per pixel with a clear bitmap) and blends like the fixed-function state elsewhere (the attr target only gets the fog bit, 0 blended or not).
  - Pass 3's stencil test (`NOTEQUAL 0x40|id` over 0x7F) already keeps a polygon from drawing twice where it drew, and a later one with the same ID from drawing over it, as pass 2's marks did; the clear plane's 0xBF keeps 0x7F from looking like translucent ID 63.
  - A need-opaque polygon's opaque part is drawn by pass 3, so bit 0 doesn't apply. Shadows keep their pass 3 draws with fixed-function blending (pass 2 drew the ones with the clear plane's ID over shadowed clear pixels blended as well, and pass 3 then drew them there again).
- Texture cache (`GPU::GLTexCache`):
  - `GLTexHeap` (CPU side, emulator thread only, no GL calls, records go out through an `UploadSink`) decodes a texture (TexParam's address, size, format and color 0 bit, plus the palette base) once into texel records. A record holds the integers the render shader's fetches feed their float tails (palette coordinates, alpha, a kind tag; `TextureLookup_Cached` in `GPU3D_OpenGL_shaders.h`). Records stay in a power-of-two block of one 1024-texel-wide RGBA8UI texture until texture VRAM under them changes. Palette RAM is not in the records, so palette animation costs nothing.
  - A polygon whose texture is in the heap (`fPolygonAttr.y` is `0x40000000 | block offset`) reads the record and runs that fetch's float tail on it, written as it is there (same wrap, same palette words at the same precision, same expressions), so the color is the same. A record's `A & 7` is its kind: 0 palette with alpha 0/1 in B, 1 palette with alpha 0..31 in B (A3I5, A5I3), 2 direct color, 3 4x4 half and half, 4 4x4 5:3, 5 4x4 3:5 (color 1 is the entry after color 0), 6 transparent.
  - `GLTexHashes` gives a texture one content hash wherever it sits in VRAM: TexParam's size, format and color 0 bits (20 to 29), the texel bytes the DS reads for that size and format (4x4 also its slot 1 indices), and for paletted formats the palette words it can use (a 4x4 texture's, from the lowest to the highest its blocks point at).
    - Not its address, repeat and flip bits or texcoord transform. 0 means none (format 0), never a texture. `Renderer3D::SetHiddenTextures` and the texture listing pick textures by it.
    - Hashes are kept between frames and redone only after texture or palette VRAM under them changed, so a texture costs one hash the first frame it is used and a table lookup after that. Emulator thread only.

## Compute renderer

- Adreno keeps the storage of deleted buffers until the next game allocates (leaving a 4x game kept about 250 MB of graphics memory on the ROM list). Storage that `glBufferData` replaces is freed, so the renderer shrinks the buffers before deleting them (about 130 MB left at 4x). Order matters: shrinking small buffers first kept the big ones anyway, biggest first works. Which buffer is biggest depends on scale and width, so they are sorted by real size.
- Work buffer limits: the scale's native target must fit the texture, viewport and work group limits and its work buffers must fit `BuffersFit`'s. Below 9x it always does on the GPUs Compute runs on. Past it the tiles are 32 px, 1024 threads a group, and the biggest buffer (64 bytes a pixel at the most work tiles) is 453 MB at 12x and 805 MB at 16x, past the OnePlus 7 Pro's 512 MB storage block at 16x.
- `GPU::ComputeGrow` runs before a frame's dispatches. It makes room for the work tiles and spans the frame could need, from what the CPU set up, so nothing a frame draws depends on the room.
  - Binning makes at most `workTiles` (`RenderFrame`'s `totalTileBound`): a polygon is only binned to a tile its x-spans reach, and `InterpXSpans` clamps those to their y-span's `XMin` and `XMax`, which lie inside the polygon's `XMin` and `XMax` that the bound's tiles cover. So `Rasterise` never writes past the room and the `MaxWorkTiles` clamp in the shaders is unchanged. `InterpXSpans` runs whole groups of 32, which the room's step keeps inside.
  - A buffer that grows gets a quarter more than asked, rounded up to the step, so a scene settles after a grow or two. It never shrinks until the targets change.
  - A grow that fails is tried again at what is needed, without the quarter. If that fails the room there was is allocated again (the failed `glBufferData` may have left the buffer with nothing; room 0 if even that fails). `RenderFrame` then leaves out a frame that needs more than the room. The next grows are skipped for a while, twice as long with every failure in a row, so a scene that keeps not fitting doesn't stall each frame on failing allocations, but is tried again.
- Adreno's driver waits on the CPU for the GPU (`gsl_command_waittimestamp`, 5-6.5 ms a frame at 4x) at the first indirect dispatch whose arguments the GPU wrote in the same frame. Dropping the command barriers alone still waited, so it is the indirect dispatch itself. By default `SortWork` and `Rasterise` are dispatched with sizes from the CPU's bounding box estimate, and the shaders loop if binning made more work than that, so nothing waits for the GPU and the command barriers are not needed.
- `DepthBlend` declares the tile buffers even when it reads none. Before the first render with polygons nothing was bound there, which GLES leaves undefined, and Mali then left `DepthBlend`'s results unwritten.
- Batched draw textures start at unit 3 (units 0-2 keep what other draws and passes bind). 13 units (3 to 15) don't link on the Adreno 722 ("Sampler location or component exceeds max allowed"); 8 do.
- Mali's driver (r54p3, Pixel 8): an atomic on a component of a `uvec4` array element applies to element 0 whatever the index, so counters are plain uints, the same bytes as a `uvec4` each (std430 stride 16). `computeflat 0` uses `uvec4`s. `computecalc 1` adds the offsets with an atomic on `VariantWorkCount[1].w`, which Mali's driver adds to `[0].w` instead, doubling the total.
- `PreciseDepth` shader insert (between Common and the Z-buffer `InterpSpans` and `Rasterise` sources, while the frame's polygons have it, `ComputeRenderer::CompileShader`; with it off the sources are unchanged).
  - `InterpolateZZBuffer` is the DS's way: along an edge it keeps the top 10 bits of the depth difference, along a span it drops the low 9.
  - That loses nothing while depth comes in 0x200 steps, but with full depth it is off by up to 0x1FF along a span and more along a long edge, differently on every line, so decals a little in front of a surface lose to it in stripes.
  - `InterpolateZPrecise` is `z0 + (z1 - z0) * i / idiff` rounded down, exactly, which the OpenGL renderer's interpolation matches to within a step or two.
- `ColorDither` picks between the two nearest 6-bit values with a 4x4 ordered pattern over the framebuffer pixels, so gradients don't band.
  - A vertex's own color is `(c << 4) | 0xF` or 0, which minus 7 has those 3 bits clear, so it lands on the same 6-bit value as without (flat polygons don't get the pattern) and never goes past 63.
  - The table is 7 minus a 4x4 Bayer matrix halved, so (0, 0) has 7, which gives exactly the hardware's `c >> 3`.
  - The low-res copy (`LowResFB`, what capture and `GetLine` read) takes only the hi-res pixels at multiples of the scale, all (0, 0) in the pattern at scales 4 and 8, so it stays as on hardware there instead of a level darker.
- Tile buffers (`GPU3D_Compute_shaders.h`): after `Rasterise`, each pixel of a work tile has a color, a depth and an attribute word for `DepthBlend`, each in its own buffer.
  - With `OptPackAttr` there are no attribute words: a tile color is r, g, b in 6 bits and alpha in 5, at bits 0, 8, 16 and 24, leaving bits 6-7, 14-15, 22-23 and 29-31 free.
  - The attributes are 4 edge flags at bits 0-3 and a 5-bit coverage at bits 8-12.
  - They are packed as:
    - attribute bits 2-3 and 10-11 at color bits 6-7 and 14-15 (shift 4 up)
    - attribute bits 0-1 and 8-9 at color bits 22-23 and 30-31 (22 up)
    - attribute bit 12 at color bit 29 (17 up).
  - With those three shifts no free bit lands on an attribute bit that isn't its own, so both ways it is three shifts of the whole word and one mask. No two shifts can do it. The colors stay where `DepthBlend`'s blending wants them.
  - `OptOneTileBuffer` (only with `OptPackAttr`) puts a pixel's color and depth words side by side in one buffer, twice the size.
- `COMPCHECK` (`GPU::ComputeCheck`) waits for the GPU after a render's dispatches, reads back what binning and `InterpXSpans` wrote, logs a `COMPCHECK` line with what doesn't add up, then a line for each of the first 3 cases of each nonzero count.
  - Buffer layouts are the shaders' std430 ones. `BinResultBuffer` is `BinResultHeader`, then the coarse masks (`CoarseBinStride` words a tile), the fine masks and the work offsets (`BinStride` words a tile, one per polygon group of 32), a tile being `x + y * TilesPerLine`.
  - `WorkDescs` are `uvec2`s, the unsorted ones from 0 and the sorted ones from `MaxWorkTiles`: x is `tile x | tile y << 16` in pixels, y is `polygon | in-variant offset << 11` (sorted: `| unsorted index << 11`), 12 for `PolyIdxBits` with `MaxPolygons` 4096. The X spans are `SpanSetupX`, one per setup index.
- computefuse's background build (`BuildFusePrograms`, Android): on the Tegra `GL_KHR_parallel_shader_compile` doesn't help (the compile and link calls still block for the whole build). A worker thread with its own EGL context in the emulator context's share group does: programs it links are usable on the emulator context once it called `glFinish`. The job's state leaves "building" once, by a compare-exchange on each side, so a dropped job's programs are deleted by exactly one of them: the worker in its own context, or the renderer if the worker was already done.
- Program cache (`OpenGLSupport.cpp`): a program's key is a 128-bit hash of the cache version, the driver (vendor, renderer and version strings) and the program's full source, so neither a driver update nor a source change can return a binary built for something else. The file is read whole at the first lookup and checked end to end, and written whole (to a temp file, then replaced) after a batch of compiles that added programs. It is only a cache: a missing, short or bad file, or a binary the driver rejects, means compiling as before.

### SporkGL additions

- Hull (`GPU3D_Compute_Spork.cpp`, `SetSporkBox`): a polygon's corners are the convex hull of its vertices grown by a box, when the hull is shown to cover every pixel the X spans cover and has less area than the box. It returns the corners written, 0 to use the box.
  - Why the grown hull covers the spans: `InterpSpans` gives row y the x of a left and a right edge (`CalculateX`) and `Rasterise` covers at most the pixels from the lower to the higher.
  - The setup loop gives row y the edges `curV -> nextV` with `Y(curV) <= y < Y(nextV)`, so `t = y - Y0 < ylen`, when VTop is on the top row and VBottom on the bottom one.
  - An edge's x at row y is `X0 +- (DxInitial + t * Increment) >> 18`, clamped to the edge's own x range. `Increment` is `|dX| * floor(2^18 / ylen)` (or exactly `2^18`), at most `|dX| / 2^18` per row under the exact slope, so by row t it lags the exact edge by under `L = |dX| * ylen / 2^18`.
  - `DxInitial` is 0, 1/2, 1 or 3/2 pixels, -1 for a vertical right edge, or for an x-major edge one row's slope -+ 1/2, and the shift floors. So x lies under `L + 3/2` pixels across from a point of the edge at a height from y to y+1, and the clamp only moves it toward those points.
  - The hull of the vertices is convex and holds the edges, so the pixel center `(x + 1/2, y + 1/2)` is within `L + 2` across and 1/2 up or down of a hull point. Grown by `2 + ceil(L + 1/4)` across and 1 up and down, the hull holds the centers with a quarter pixel to spare for the GPU's snapping of the corners.
  - None of this needs the polygon convex; the fill rules, wireframe and the bin test only cover less.
  - Drawn as boxes (not shown): flat polygons (`YBot` was made `YTop + 1`, their spans are dummies), `VTop` or `VBottom` off the top or bottom row (hi-res and wide coordinates can order ties unlike the native ones that picked them, so the walk would use an edge outside its rows), and vertices 4096 or more pixels apart (the slope math's 32-bit headroom isn't shown for them).
- Divide B (`GPU3D_Compute_SporkShaders.h`): the quotient `(x*W0 << 8) / den` is at most 256, so a float estimate is within 1 of it and one 64-bit multiply-back decides the correction (`a = x*W0`, `num = (numHi, numLo) = a << 8`). `tools/divcheck/divcheck.cpp` in the app repo checked it equal to `Div64_32_32` for W0 and W1 up to 0xFFFF and spans up to 4096 pixels. Outside that `CalcYFactorXB` keeps the exact divide.

## Vulkan renderer

Vulkan draws the 3D, pass for pass like the OpenGL renderer, into a color image that is also a GL texture. The OpenGL compositor finishes the frame as for the other renderers. `ENABLE_VKRENDERER` turns it on (Android and the Windows desktop). It needs Vulkan 1.1 and the `independentBlend` feature, and opens the library at run time.

The files, all in the core's `src/`:

| Files | What they do |
|---|---|
| `GPU3D_Vulkan_Types.h` | what the parts hand each other: vertex, constants, pipeline key, stencil and blend tables, input, scene, draws |
| `GPU3D_Vulkan_Scene`, `_Edges`, `_DrawList` | the DS's polygons to vertices and constants, outlines and skirts, and draws. No Vulkan, so the desktop's unit tests build them |
| `GPU3D_Vulkan_TexScan`, `_TexelHeap` | what the textures let the draws leave out, kept from frame to frame. No Vulkan either |
| `VulkanApi`, `VulkanDevice` | function table, GPU, queue, memory, and the failure record |
| `VulkanShared`, `_Android`, `_Win32` | the shared color image and the waits between the two APIs |
| `GPU3D_Vulkan_Textures`, `_Readback`, `_Pipelines`, `_Frames`, `_Targets`, `_Record` | texture memory, display capture, pipelines, frames in flight, attribute and depth images, commands |
| `GPU3D_Vulkan`, `_Present` | `VulkanRenderer`: sizes, the order of a frame, pacing, Blit |
| `shaders_vk/` | GLSL and its generated headers, see `build_shaders.py` under [Tools](#tools). `Common.glsl` has the bindings |

**Threads.** Everything runs on the emulator thread with its GL context current, but `VulkanRenderer::IsSupported`, which any thread can call without a context.

**A drawn frame**, all in `RenderFrame`:

1. `BuildVkScene`, `BuildVkDrawList`.
2. `VulkanFrames::Begin` waits for the render before the last, then `Upload` copies the scene. Frame i always draws into shared image i.
3. `VulkanTextures::Upload` records the changed rows, `UploadHeap` what the texel heap decoded in step 1. The first upload has to have every dirty bit set.
4. `VulkanSharedImage::RecordAcquire`: the color image is in `COLOR_ATTACHMENT_OPTIMAL` from here to step 7, with no content.
5. `RecordVkScene`: the scene pass, then edge marking and fog. With either, or for tools that keep them, the scene pass is `SceneKeepPass`, else `ScenePass`, which drops attributes and depth. The render passes carry all external dependencies, also between two frames in flight, and `RecordVkScene` adds no barriers around them.
6. `VulkanReadback::Record`, in every render, as display capture may ask after the image went to GL. A compute shader reads one texel of the color image for each native pixel. So `PrepareCaptureFrame` does nothing and `GetLine(0)` only waits.
7. `RecordRelease`, then `BeforeSubmit`, `VulkanFrames::Submit` and `AfterSubmit`.

A render that is left out does none of this, and the next Blit reads the same image again. Each Blit calls `BindForGL` once or more (`SetupAccelFrame`) and `EndGLUse` once.

**A size change**, a new scale too, waits for the next render at line 215, after the Blit, so the old picture is shown at its own size until then. Only a new renderer sizes its targets at once. It waits for all frames (`WaitAll`), makes new shared images and targets, and clears the image a Blit would show (`RecordVkTransparent`), as a new renderer's first Blit comes before its first render. If that fails, the old picture and its size stay.

**The pipeline cache** is written when the pipelines built ahead are done, when the emulator pauses (Android can kill the app then) and in `Destroy`, each time only if pipelines were made since.

**The waits between the APIs.** The first `BindForGL` after a render makes GL wait on the GPU for it. The way back is a sync file on Android, which the next submit into the image waits for. On Windows it is a GL fence that `BeforeSubmit` checks on the CPU, as `glSignalSemaphoreEXT` blocks on AMD. The exported Windows handles stay open until the image is destroyed, or AMD's GL driver crashes. On Android the buffer's usage needs the bits from `VkAndroidHardwareBufferUsageANDROID`, or Adreno loses its compressed layout.

**Faster draws with the same pixels.** Without these three, which OpenGL has too, Vulkan took 40 to 50% more GPU cycles than OpenGL in White 2 on a Pixel 8. `vkreplay` draws every scene with and without the first two and wants the same bits.

- No discard (`GLNoDiscard`, `VkPipelineKey::NoDiscard`): opaque, Z-buffered polygons that can't be see-through get a shader without `discard`, so the GPU can test the depth before it. `VkTextureScan` looks for see-through texels where the texture decides.
- Texel heap (`GLTexCache`, any value but 0; its bits only count for OpenGL): `VkTexelHeap` has a `GLTexHeap` of its own decode textures into two images, GLTexHeap's records and a color plane of palette words, so a pixel needs one or two fetches. The images take 24 MB and their staging 3 MB. A vertex's `TexWord` says where a texture is, or that the shader has to decode it: changed too often, no budget left in this frame, or too large.
- Edges: the vertex shader hands on a polygon's first four edges as flat varyings, as reading the storage buffer for each pixel is slow. The fragment shader reads the fifth and later ones itself.

**Errors.** A function that can fail returns false or null after `VulkanDevice::Fail`, which logs the first failure and keeps it. After one, `RenderFrame` draws nothing, `BindForGL` binds the last picture without waiting, and the frontend sees `HasFailed`. Every CPU wait has a limit of a second. After a timeout, or a wait that failed for any reason but a lost device, the GPU may still use the objects, so `CanDestroy` is false and every `Destroy` leaves its Vulkan objects alone, a leak in place of a crash.

**In the app.** Kotlin's `VideoRenderer.VULKAN` and the native `Renderer::Vulkan` are 4, as 3 is SporkGL. The settings offer it only where `VulkanRenderer::IsSupported` says yes (`VulkanSupport` on Android, `Host::IsVulkanSupported` on the desktop, both off the UI thread and asked once per process, as the check can take over 200 ms). A stored `vulkan` that can't run stays in the list, and its row says so. It gets `OpenGlRenderSettings`, so its fallback has them too. It draws the edge marking and floor seams settings; dynamic resolution, adaptive 3D, the depth effects and sun shadows do nothing with it.

**The fallback to OpenGL** is in `MelonInstanceRender.cpp`. `updateRenderer` finds out that Vulkan doesn't start, `checkVulkanFailure` that it failed since the last frame. Either way OpenGL draws until the game ends or another renderer was asked for in between, and the stored setting stays. If OpenGL fails as well, software takes over as for the other renderers. `reportVulkanFailure` then logs why and what draws now, and sends `onVulkanFailed`: a toast, and on Android `active_renderer` in the performance log's summary.

**Where Vulkan differs from GL:**

- Clip space z goes from 0 to w. OpenGL's -w to w rounds a depth by up to 2 of 2^24 otherwise, which decides between polygons at almost the same depth, so the scene's Z-buffered draws use OpenGL's range where the GPU can (`VulkanDepthRange`):
    - `Control`: `VK_EXT_depth_clip_control` gives exactly OpenGL's.
    - `ClipOff`: the viewport's depth goes from 0.5 to 1 and nothing is clipped by depth, so z from -w to 0 falls below 0.5. Vulkan only allows depths outside the viewport's with `depthClampZeroOne`, so it needs `VK_EXT_depth_clamp_zero_one` besides `VK_EXT_depth_clip_enable`. What a depth bias moves past either end is drawn at that end, where OpenGL clips it; the vertex shader clamps it, as AMD keeps it in a float target.
    - `ZeroToOne`: without either, the vertex shader writes depth / 2^24, not depth / 2^23 - 1.
- At even scales a nearest blit to the native size samples between two texels. GL takes texel scale / 2 of each pixel (NVIDIA and AMD), but NVIDIA's `vkCmdBlitImage` takes the one before for many, so the readback picks its texels itself.
- There is no Y flip: both put DS line 0 in row 0.
- `vkCmdClearAttachments` ignores the stencil write mask, so the shadow bit is cleared with a drawn triangle (`VkProgram_StencilClear`), scissored to the mask's rows.
- Edge marking and fog don't run in a frame without polygons (`VkScene::HasPolygons`), as in GL.
- The color image keeps red and blue swapped, as the compositor expects.

## Frame interpolation (`GPU3D_HalfCamera`, Smooth 30 FPS)

- Idea: for games that draw a new 3D scene every other frame, the frame scene B arrives shows B's own geometry from a camera halfway between scenes A and B, and the next frame shows real B, so only the 3D is a frame late. Clipping and culling run again for the polygons B sent. It can't bring back what the game itself culled for B (`BoxTest` per block and per prop), so geometry leaving the view can be gone from the in-between scene, a frame early at that screen edge.
- The scene's commands are recorded as they execute (the FIFO words between two swaps) plus the geometry state at its start. Replay runs in a second `GPU3D` (`Shadow`) with its own matrices, polygon RAM and vertex RAM, never serialized.
  - Recording commands was picked over a per-vertex record so lighting, texture coordinates, matrix stacks and strips come out of the same code as the real scene, and a matrix pushed or multiplied after the camera load picks up the halfway camera by itself.
  - The commands touch nothing outside it: the FIFOs, IRQs and DMAs are in `ExecuteCommand`'s FIFO read, which replay doesn't go through.
- The camera is found from the data: the position-mode `MTX_LOAD_4x3` with the most vertices under it, counted over the recorded stream at the swap. Every load of it in scene B is replaced by the average with scene A's, which puts each vertex at the midpoint of its two view-space positions. Other 4x3 loads close to the camera move by the same amount (the character scene sends its own load).
- Characters in modes 2 and 3: `BillboardActorScene_Draw` (White 2 0x0204ebdc) sends per actor `PUSH`, `MTX_MULT_4x3` (billboard rotation and position), `MTX_MULT_3x3`, `SCALE`, material, `BEGIN`, a quad by the 0x488 and 0x48C ports, `END`, `POP`.
  - A batch is the few vertices drawn after an `MTX_MULT_4x3` in a position mode under a camera load.
  - Batches whose words aren't in the other scene are moving ones. They are paired by order of appearance, by shape (primitive type and vertex count), within a distance on screen and with close rotation words, and the paired ones get the average of the `MTX_MULT_4x3`'s 12 words.
  - Scale and vertices stay B's, other batches stay at B's placement. Static geometry is never paired (its words are the same in both scenes).
- Objects (mode 4, `FindObjects`): the batches above miss any model with more than a quad or two, one placed with `TRANS` and `MULT_3x3`, and one with its own load, and what isn't paired jumps by the camera's half step on every in-between frame.
  - An object runs from the first position matrix multiply made on the bare camera to the return to it (a POP or RESTORE of a slot that holds it), an IDENTITY or another load. A `SCALE` alone doesn't start one, as it only sets the units: White sends one before all of its sprites.
  - A 4x3 load that isn't close to the camera starts one too, for games that multiply model and camera on the CPU. None of the recorded games has a moving one.
  - A skinned model stays one object across its skin matrices. NitroSystem works those out on the CPU (Dragon Quest IX's player): with the projection set to `IDENTITY` it reads joint matrices back, sends an `MTX_LOAD_4x3` for the vector matrix in mode 2 and one for the position matrix in mode 1, and stores them for later (`FindSkinLoad`). Only a RESTORE or POP of the projection may come before that STORE, and no other load after it. Mario Kart DS stores its camera load too, but not under an identity projection.
  - Phantom Hourglass: camera load, then per object `PUSH`, `TRANS`, `MULT_3x3`, `SCALE`, a skeleton of `MULT_4x3` with STORE and RESTORE, `POP`. Mario Kart DS: `MULT_4x3` and a skeleton, 865 vertices for a kart.
  - Two objects can be a pair when their position matrix commands, primitives, vertex counts between those and drawing state match (`Batch::Shape`, `Attr`, `TexFormat`). Alpha and the polygon ID are left out: Phantom Hourglass swaps the IDs of its translucent objects every scene.
  - An object whose matrix words and drawing state are all in the other scene as often didn't move and isn't paired (`FindExtraBatches`). The rest are paired closest first, up to 10 by 8 native pixels apart (`MatchMoving`). One whose place didn't change always counts as near, as the root of a large model can be behind the camera. 8 words of rounding are allowed (`MaxPlaceRounding`), as a still load comes out of `CameraStep` 1 or 2 off. A load is in view space, so the last scene's is first taken along with the camera (`CameraStep`).
  - In a pair each matrix command gets the average with its counterpart (`MoveObjectMatrix`), so limbs move too. A 3x3 part or scale that changed by more than 1/8, or by a quarter of its largest word if that's less, stays B's, as a mirrored one would be flat halfway. So does a translation over the distance limit.
  - The counterpart's words come from the last scene's records, which are kept for this. Only camera and readback loads are patched in place there, and neither is compared.
  - A skin load's 3x3 part may change by up to 3/4 of its largest word: averaging two skin matrices puts each vertex at its midpoint, and running characters often go over the usual limit. The position matrix goes halfway whole or not at all, as its translation holds the joint's offset turned by the 3x3 part. The mode 2 load before it only counts for normals, and its translation is garbage.
  - Skin loads have no distance limit. Their translation is where the model's origin would go, not the limb: with a limit, a third of Dragon Quest IX's were refused in one scene for an origin behind the camera, though they had hardly moved. The object's own place has passed the limit by then.
  - Normals keep B's lighting when a game loads the vector matrix on its own.
- Billboards (mode 4): NitroSystem's SBC BB and BBY commands (Platinum 0x020b0d7c and 0x020b1084) send `MTX_MODE 0`, `PUSH`, `IDENTITY`, read `CLIPMTX_RESULT` on the CPU for the position matrix, then send `POP`, `MTX_MODE 2` and an `MTX_LOAD_4x3` whose translation is that matrix's (the packed write leaves NOPs in between).
  - Replay can't see the read, so those words carry scene B's camera, and modes 1-3 draw the object at B's view position in a world that is halfway: half a camera step off every in-between frame.
  - An object the camera follows (the player) hardly moves in view space, so it doesn't show on those.
  - Mode 4 reads the shadow's matrix at that point instead of using the sent translation (`NextReadbackStep`; step 5 is the load) and keeps the object open through that load, so walking objects are paired by their placement as well.
  - The loads themselves aren't paired. Their rotation and scale stay B's. A pair now moves the object for real, so mode 4 doesn't pair by order either (`MatchMoving`); in modes 2 and 3 the load hides a wrong pair.
- Pacing (`GPU::ComputePace` 2, `ComputeOpt` bit 6): whether the render at line 215 can be left out.
  - What a missing render can break is what is on screen around an in-between frame: the in-between scene, the real scene that replaces it the next frame (or after a load, `IsMidPictureStale`), and the real scene before it, which the in-between one is halfway from.
  - An in-between scene needs 8 VBlanks with no swaps on neighboring ones and never more than 3 from one swap to the next (`IsSwapRhythmSteady`, `Decide`), so the frame before one always has 7 of those behind it. While the last 7 VBlanks are like that nothing is left out, which also keeps a game that runs at 30 waiting instead of skipping.
  - Exactly every other VBlank was too strict: Phantom Hourglass takes 3 for every fifth scene or so, which lost more than half of its in-between scenes. A scene that lasts 3 shows the in-between one once and the real one twice.
  - A game that swaps every frame, or never, can skip as it does without HalfCamera.
  - While paused, anything can be left out whatever `History` says (it keeps running): pausing went through `Invalidate` and nothing is recorded meanwhile, so the first swap after it has no stream (`Analyze`, `HasStart`) and the second has none to go from (`Reason_Stream`).
  - An in-between scene takes a third, and the frame before that one is no longer paused, so it falls under the rule above.

## WideMelon polygon list and savestates

- `GP3W` savestate section (after `GP3D`, `GPU3D::DoSavestate` in `GPU3D_Savestate.cpp`): what the wide list needs that upstream's `GP3D` layout doesn't have.
  - Always: whether the scene was being built into the wide list, the native view's counts, strip state and X, and the wing budget's counts.
  - Only when a bank holds more than `GP3D` can (extra): the real counts, each bank's high-water marks, the polygons and vertices past `GP3D`'s in each bank, the vertex indices of every polygon up to there as they are here, the whole render list and the last strip polygon (which `GP3D` has capped or as each bank's first).
  - Version 3 also has the native view's Y and the margin the scene was built with after the X (camera stage 2). Version 2 loads without them, with Y taken as `GP3D`'s. The margin is only checked, since the width isn't stored either.
  - A load reads and checks everything before anything `GP3D` loaded changes, except the polygons and vertices past `GP3D`'s, which nothing points at until then. Any other version leaves `GP3D`'s state.
- `WidePolys` (default on, latched with the view width at a polygon RAM swap): with the view wider than 256, the polygon and vertex RAM counts the game sees and `DISP3DCNT` bit 13 are the native view's, and the scene is kept in a list twice the DS's size, half for polygons only the wings show (`GPU3D::WideListOn`), so the wide view no longer drops polygons the DS would draw.
- Output layout and Comp1x state in `GPU3D.h`: see "2D line format and compositor". The output's vertical margin is `TopMargin` (`Renderer3D::GetOutputMargin` when it was drawn).

## Debug log lines

Debug builds only, each logged about once a second. Switch names are in [debug-switches.md](debug-switches.md).

### `COMPTIME`, `COMPSYNC`, `COMPPEAK` (compute, `GPU3D_ComputeStats.h`)

The renderer makes the stats object at the first `RenderFrame` with a switch on, so while all are off it costs nothing. Emulator thread only, GL context current.

- `COMPTIME` is GPU time from `GL_EXT_disjoint_timer_query`. Only one `GL_TIME_ELAPSED_EXT` query can run at a time, so passes are timed back to back (a pass is its dispatches and the barrier after them). Nothing waits for a result. Each `RenderFrame` and each Blit fills a set of queries from a ring, and a set is read once its last query is available, some frames later. While the ring is full, sets go untimed.

| Field | Meaning |
|---|---|
| `frames`, `skipped` | `RenderFrame` calls that rendered, and that took the identical-frame skip |
| `clear`..`final` | ms per timed render. `clear` is `ClearCoarseBinMask` and `ClearIndirectWorkCount`, `rast` every variant's dispatch |
| `comp`, `compx` | ms per timed Blit: the compositor's draw, and everything else it runs from the GPU 2D shadow's OBJ pass on (uploads, filtered 2D, the shadow's composite, held wings, hi-res capture) |
| `total` | sum of those |
| `comp_hd`, `cx_misc`, `cx_sobj`, `cx_up`, `cx_filter`, `cx_shadow`, `cx_wings`, `cx_hicap` | the compositor's parts, as `GLTIME` has them: ms per timed Blit, 0 for a Blit a part didn't run in. `comp_hd` is part of `comp`; the `cx_` ones add up to `compx`. Each but `cx_misc` has an `_n` (the timed Blits it ran in), so ms per run is the value x blits / `_n`. |
| `polys`, `variants` | per rendered frame |
| `timed`, `blits` | render and Blit sets read this second, which the averages are over |
| `untimed` | sets left out because the ring was full |
| `disjoint` | times the GPU reported a disjoint operation, which drops every set not read yet |

- `COMPSYNC` times the same passes on the CPU for drivers whose queries read 0 around compute dispatches (Adreno 640): a `glFinish` before the first pass and after each, a pass being the time between two, so its submit plus the GPU finishing it. Every render and Blit is timed and it is much slower than normal. It turns the other two logs off. It adds `rastdispatches` (`Rasterise` dispatches per rendered frame, one per variant).
- `COMPPEAK` is the most a frame used of each work buffer. `wanted` is read back from the GPU every frame, which waits for it, so this log and `COMPTIME` don't mix.

| Field | Meaning |
|---|---|
| `worktiles` a/b | work tiles (polygon and tile pairs) binning wrote, of `MaxWorkTiles` |
| `wanted` | what binning asked for (`VariantWorkCount[0].w`); anything past b was dropped |
| `overflow` | frames where it asked for more than b |
| `bound` | the CPU's bounding box estimate of `wanted` (the direct dispatch sizes) |
| `room` | work tiles the tile memory has room for now (`GPU::ComputeGrow`, b at most) |
| `pastroom` | frames whose work tiles went past the room. Should stay 0: the room grows to the bound first. |
| `pastbound` | frames where `wanted` went past `bound`. Should stay 0; the room counts on it. |
| `xspans` a/b | setup indices (one X span each), the most the polygon setup takes |
| `xroom` | X spans their buffers have room for now (b at most) |
| `yspans` a/b | Y span setups, of `YSpanSetupLimit` (twice with WideMelon's wide list) |
| `variants` a/b | of `MaxVariants` |
| `polys`, `cut` | polygons drawn; frames that dropped polygons because variants or a span buffer ran out |

### `COMPWHY` (compute, `GPU3D_Compute.cpp`, from `DecideRender`)

| Field | Meaning |
|---|---|
| `frames`, `extra` | `RenderFrame` calls at line 215, and the others (redraws for a capture, HalfCamera) |
| `renders` | calls that drew |
| `same` | calls left out as identical to the image |
| `paced` | calls left out for pacing (`GPU::ComputePace` 2) |
| `texsaved` | of `same`, those where texture or palette VRAM was written (`ComputeOpt_TexSkip`) |
| `swapsaved` | of `same`, those with a swap whose scene and registers were the last swap's again (`ComputeOpt_SwapSkip`); with HalfCamera also the swaps whose in-between scene came out as the real one |
| `midsame` | HalfCamera's in-between scenes that came out as the real scene polygon for polygon, so weren't shown (`ComputeOpt_SwapSkip`). Its own `HALFCAM` line has them as `still`, but Smooth 30 FPS doesn't log that line. |

Then a/b for each cause that kept a render from being left out as identical (a = renders it applied to, b = renders where nothing else did):

| Cause | Meaning |
|---|---|
| `flush` | a `SWAP_BUFFERS` brought a new polygon list. `flushsame` is how many had the same scene (`GPU3D::HashRenderScene`) and registers as the swap before. With `ComputeOpt_SwapSkip` those are left out (`swapsaved`) and don't count here, unless HalfCamera drew an in-between scene for this swap or the frame before, or the swap before came with other registers and wasn't copied. |
| `regs` | no swap, but a register the render reads changed (`GPU3D::RenderRegsSame`) |
| `halfcam` | the frame after one of HalfCamera's in-between scenes |
| `other` | not identical for anything else: HalfCamera outside VBlank, or the first frame after a loaded state, a reset or the rendering engine going off |
| `texinval` | a cached texture's VRAM changed (or the cache was emptied by a reset) |
| `texdirty` | texture or palette VRAM was written but no cached texture changed. Only a cause with `ComputeOpt_TexSkip` off. |
| `clrbmp` | the clear bitmap's VRAM was written while the bitmap is on |
| `force` | new targets, a changed setting or the first frame (`ForceRender`) |
| `stale` | the render before was left out for pacing, redraws included (`PaceStale`) |

`captured` is the renders in frames whose line 0 read the 3D back for a display capture. Nothing in `RenderFrame` draws because of one, so it is no cause.

### `SPORK` (`GPU3D_Compute.h`, zeroed each line)

Renders by `SporkWhy`, draw calls, Compute work buffers allocated for a render and the CPU time that took. Then, summed over the renders SporkGL drew, the emulator thread's time in `RenderFrame` before the hulls (but the pace wait), in `SetSporkGeometry`, in `DrawSpork`'s uploads, in the rest of `DrawSpork`, in the pace wait, in `GetLine`'s wait for the capture after it, and in all of `RenderFrame`; and the vertices.

### `GLTIME` (OpenGL, `GPU3D_GLStats.h`, `debug.melonade.gltimers`)

- Mode 1 is GPU time from `GL_EXT_disjoint_timer_query`, done like `COMPTIME`: one query at a time, so passes are timed back to back (a pass runs up to the next Begin). Each `RenderFrame` that draws, each capture readback and each Blit fills a set of queries from a ring, read once the last is available, some frames later. A disjoint operation drops every set not read yet.
- Mode 2 times the same passes on the CPU between `glFinish` calls, like `COMPSYNC`: every set is timed, the emulator runs much slower and every pass reads longer than it is, so read its shares.
- The Adreno 640 can give a pass a negative time (read as nearly 2^64) when the GPU is far behind, so a set with a pass over a second is dropped whole (counted in `bad`).

| Field | Meaning |
|---|---|
| `mode` | `queries`, or `glfinish` (times inflated; compare the share list) |
| `frames`, `skipped` | line 215 renders, and of those the ones `RenderFrame` left out as identical |
| `timed` | render, capture and Blit sets read this second, which the averages are over |
| `upload`..`fog` | us per timed render. `upload` is UBO, texture and vertex uploads. `clear` is the clear quad (or bitmap). `opaque` pass 1. `clear0` pass 2 (translucent polygons over a clear plane with alpha 0, only then). `trans` pass 3 (translucent, shadow masks and shadows). `edge` and `fog` the final passes with the depth buffer's detach. |
| `capture` | us per timed capture readback (the downscale blit and its `glReadPixels`) |
| `comp`, `compx` | us per timed Blit: the compositor's draw, and everything else it runs (GPU 2D shadow, filtered 2D, held wings, hi-res capture) |
| `total` | `upload`..`fog` + `capture` + `comp` + `compx` |
| `untimed`, `disjoint`, `bad` | sets left out because the ring was full; disjoint operations seen; sets dropped for a pass over a second |
| `comp_hd`..`cx_hicap` | the compositor's parts (`GLCompositor::RenderFrame`), us per timed Blit, a Blit a part didn't run in counting 0. The `cx_` ones add up to `compx`. Each but `cx_misc` has an `_n`; us per run is the value x blits (`timed`'s third) / `_n`. A part's pass runs up to the next one, so on a tiled GPU a draw's resolve can land in the part after it. With `glfinish`, CPU time between two parts goes to the first. |
| `comp_hd` | `comp_hd` is the part of `comp` from Blits that showed hi-res captures (the draw reads the copies then). |
| `cx_misc` | `cx_misc` is state setup and CPU work between the parts (and before the first). |
| `cx_sobj` | `cx_sobj` is the GPU 2D shadow's uploads, OBJ pass and planes pass (three queries summed, one after each framebuffer bind, so a tiler reordering the two passes can't give a query a negative time). |
| `cx_up` | `cx_up` is screen texture uploads (planes, control words, wing planes). |
| `cx_filter` | `cx_filter` is filtered 2D's key and MMPX passes (not on a frame that reuses the map). |
| `cx_shadow` | `cx_shadow` is the shadow's composite. |
| `cx_wings` | `cx_wings` is the held wings' copy. |
| `cx_hicap` | `cx_hicap` is the hi-res capture pass with its uploads. |
| `share` | `glfinish` only: each pass's part of `total`, in % |

### `SCENESTATS` (`GPU3D_SceneStats.h`, any renderer, from the CPU's polygon data via `GPU3D::NoteSceneStats`)

| Field | Meaning |
|---|---|
| `frames`, `identical` | line 215 renders, and of those the ones the latched state said were the same as the last (`RenderFrameIdentical`; a renderer can skip more, see `COMPWHY`) |
| `nopolys` | renders with no polygon |
| `bg3d` | frames with engine A's BG0 showing 3D (DISPCNT bit 3) |
| `tex hl atest blend aa edge fog fogalpha bitmap` | frames with that `DISP3DCNT` bit on: texture mapping (0), highlight shading (1), alpha test (2), alpha blending (3), anti-aliasing (4), edge marking (5), fog alpha only (6), fog (7), clear bitmap (14) |
| `wbuffer` | frames whose polygons were W-buffered (the scene's first polygon's flag, which the GL renderers use for the whole scene) |
| `polys` | per frame, polygons that passed setup (not Degenerate), split into `opaque`, `trans` (translucent, no shadow), `shadow` (translucent shadows) and `mask` (shadow masks), and into textured (bit 0 on and a texture format) and untextured. `lines` are the line polygons among them. |
| `od od_opaque od_trans od_mask` | per frame, the summed screen area of those polygons from the CPU's final vertex positions (shoelace) over the screen's: rasterized fragments per displayed 3D pixel. `FinalPosition` is the native 256x192 frame with a WideMelon view squeezed into it by 256/width, so it is over 256x192 and means the same at any width. `od` is opaque + trans (shadows in trans); masks are left out. |
| `peakpolys`, `peakod` | most of each in one frame |
| `width` | the view width the last scene was built for |

### `SCENEFRAGS` (OpenGL, `GPU::SceneStats` 2)

The render programs are rebuilt with `kRenderFSFragCount` (`GLRenderer::SetupFragCount`), which adds one to an SSBO counter for every fragment before anything can discard it (with `discard` and `gl_FragDepth` in these programs early depth tests can't leave any out anyway). The counter is the pass's: pass 1 opaque, pass 2 the clear-alpha-0 translucent pass, pass 3 translucent, masks and shadows.

Covered pixels are counted two ways:

- With a clear alpha other than 0, after the frame a full-screen draw with the stencil test and early fragment tests counts stencil low 7 bits not 0x7F (every polygon draw leaves that where it draws except a translucent polygon with ID 63, and shadow masks never do; pass 2's masks, which can, only run with clear alpha 0).
- With a clear alpha of 0, before fog, a compute pass counts the color target's pixels with alpha: every polygon pixel has some then and a clear pixel none, but a clear bitmap's own pixels with alpha count too.

Fields, per screen pixel (target width x height) and per counted frame:

| Field | Meaning |
|---|---|
| `slow` | a reminder that counting programs are slower |
| `counted` | frames counted, dropped ones left out as the ring was full |
| `opaque clear0 trans` | fragments the pass's draws ran |
| `shaded` | their sum |
| `covered` | pixels a polygon drew |
| `ratio` | `shaded / covered` |

### `COMPDEPTH` (compute, `GPU::ComputeDepthStats`)

`DepthBlend` is rebuilt with three counters (`AddDepthStats` in `GPU3D_Compute_Programs.cpp`), summed per work group in shared memory and added to an SSBO once per group. Per screen pixel (the dispatch's tile-rounded width x height) and per counted frame:

| Field | Meaning |
|---|---|
| `counted`, `dropped` | frames read back, and left out as the ring was full |
| `visited` | polygons `DepthBlend` walked per pixel, every work tile binned there |
| `colored` | of those, with a non-zero color, for which it then reads depth |
| `failed` | of those, failing the first depth test, shadow masks included |
| `colored_pct`, `failed_pct` | shares of `visited` |

### `GLTRANS`, `GLOPAQUE`, `GLTEXCACHE` (OpenGL, `GPU::SceneStats`, `GPU3D_GLStats.h`)

- `GLTRANS`: per drawn frame (renders with polygons `RenderFrame` didn't skip). The classes are counted whatever `gltrans` is; skips only when it is on. Fields:

| Field | Meaning |
|---|---|
| `frames`, `gltrans` | the switch |
| `needopaque` | translucent polygons with polygon alpha 31, an A3I5 or A5I3 texture, drawn opaque then translucent in each translucent pass |
| `full partial mixed neither` | of those, the ones whose fragments can only come out at alpha 31, only at 1-30, at both, or at neither, every texel alpha 0; textures that couldn't be scanned count as mixed |
| `textures`, `texels` | scanned once a frame each |
| `skip0` | pass 3 opaque redraws bit 0 left out |
| `skip1_opaque`, `skip1_trans` | opaque and translucent draws bit 1 left out, both passes, not ones bit 0 did |
| `scan_us`, `peak_scan_us` | CPU us of the classification, and the most in one frame |
| `clear0_frames`, `fetch_frames` | counts, not per frame: frames with a clear alpha of 0 and translucent polygons, and of those the ones bit 2 drew without the clear0 pass, with framebuffer fetch; stays 0 without `GL_EXT_shader_framebuffer_fetch` |

- `GLOPAQUE` counts opaque-pass polygons that can never discard, to judge a no-discard program (`GLRenderer::CountOpaqueR1`). It changes no drawing. Only Z-buffer frames matter for it: the W-buffer build writes `gl_FragDepth`, which blocks early-Z anyway. Fields: `frames zframes wframes` (drawn frames with polygons, and how many used the Z or W buffer, `RenderPolygonRAM[0]->WBuffer`); then per Z-buffer frame, polygons and area (screen fractions: shoelace area of the 1x `FinalPosition` vertices over 256x192, summed, so overdraw counts again):
  - `op`, `op_area`: polygons the opaque pass draws (not translucent, not shadow masks).
  - `untex decal texpal texop`: of those, the ones that can't discard. Polygon alpha 31 and texturing off (`DISP3DCNT` bit 0) or no texture; textured with decal or shadow blending (the fragment's alpha is the vertex's); textured modulate or toon/highlight with a palette texture (I2/I4/I8) whose color 0 isn't transparent (TexParam bit 29 off, nothing to scan); the same with any other texture that has no texel the shader returns with alpha under 31 (full-texture scan).
  - `alpha0 color0 direct0 comp0 oob`: the rest. Polygon alpha 0 (wireframe, every fragment discards); a palette texture with color 0 transparent that has index-0 texels; direct color with alpha-bit-0 texels; 4x4 compressed with transparent texels (index 3 in modes 0 and 1); a texture past `TexMem`.
  - `nf nm nn`: need-opaque polygons (translucent with polygon alpha 31, so A3I5 or A5I3), whose opaque draw runs the same shader. `nf` can't discard (every texel full, or decal/untextured), `nm` has texels under 31 and needs the discard, `nn` has no full texel and `gltrans` bit 1 leaves its opaque draw out.
  - `qual`: `(untex + decal + texpal + texop + nf)` area over `(op + nf + nm)` area: the share of opaque-shader area a no-discard program could take in Z frames. `w_qual` is the same for W-buffer frames, for reference only.
  - `textures bytes scan_us`: per frame, textures scanned (`GLRenderer::ScanOpaqueTexture`, which keeps results across frames until texture VRAM under them changes, so this counts scans its cache didn't have, whoever asked), bytes read, and CPU us.
  - With `GPU::GLNoDiscard` on, per Z-buffer frame:
    - `nd nd_area` (opaque polygons drawn with the no-discard program; 0 with the switch off; with bit 1, `texop` too)
    - `draws draws_base` (the opaque pass's draw calls, and how many the same polygons take without the no-discard key bit; the difference is the switch's extra draws)
    - `prog_switches` (`glUseProgram` calls the switch adds: between the two opaque programs in the pass, and back to the normal one after it)
    - `nd_scan_us` (CPU us of bit 1's pass over the polygons, `MarkScannedNoDiscard`: cache lookups and their scans; bit 2 drops the cache every frame).
- `GLTEXCACHE` (with `GPU::SceneStats` on and the heap there), per frame `AssignTexCache` ran in:

| Field | Meaning |
|---|---|
| `frames` | the 3D frames drawn |
| `mode` | the switch's value |
| `polys area` | textured polygons, with texturing on and a format but not shadow masks, and their area in screens, shoelace of the 1x vertices, overdraw counted |
| `served cover cover_area` | polygons the heap served and their share of polygons and area |
| `hit kept decoded redecoded` | served polygons by how: already current, rehashed the same after a VRAM write, decoded now, decoded again after their bytes changed |
| `range palette volatile budget full` | polygons/area on the old path by why: the texture reads past `TexMem` or the palette rows (by TexParam), a 4x4 block's palette does (by its data), it changed in 3 of the last 8 frames it was used in, the frame's decode budget is spent, no room in the heap or entry table |
| `a3i5 .. direct` | per format, served area over textured area |
| `entries heap_used` | heap entries and texels in blocks, averaged |
| `texels uploads upload_kb` | decoded texels, `glTexSubImage2D` calls and their KB per frame |
| `decode_us upload_us hash_us hash_kb` | CPU us per frame decoding, in upload calls and hashing, and KB hashed |
| `assign_us assign_peak_us` | CPU us per frame of `AssignTexCache`, all of the above in it, and the most in one frame |
| `evictions volatiles removed` | this second: blocks freed for room, textures that went volatile, entries dropped from a full table |
| `s2_full s2_draws s2_draws_base s2_switches` | step 2: polygons drawn with the twins that have the old decode path, 0 in step 1; the opaque and translucent polygons' batches in list order with and without that key bit; and the program switches between the two forms it adds |

### Other core logs

- `LDMSTATS` (`ARMJIT_LdmStats.h`): where the JIT's slow multi-register loads and stores (`SlowBlockTransfer9/7`) go, and why a block transfer was compiled without the fast path. Off unless `ldmstats` is on; while off each counted spot costs a load and a branch on `Enabled` and the generated code is unchanged. Emulator thread only (both CPUs, the compiler and the fault handler), so the counters are plain. Two lines about every 5 s with the counts since the last (`EndFrame`):
  - `LDMSTATS run secs=<s> <stream>=<calls>/<words>[,nofast=<calls>,patched=<calls>][,cross=<calls>][,<region>=<calls>/<words>...] ...`
  - `LDMSTATS jit secs=<s> <stream>=<outcome>:<sites>,... [<stream>.rgn=<region>:<sites>,...] patch=9r:<n>,9w:<n>,7r:<n>,7w:<n>,single:<n>`
  - Streams are `9r 9w 7r 7w` (CPU, read or write).
    - `run`: slow calls by the region of their start address; `nofast` are calls from transfers compiled without a fast path; `patched` from fast paths the fault handler turned into a slow call (ARM64 only); `cross` are transfers whose last word is in another region than the first.
    - `jit`: block transfers compiled, by outcome: `fast` (the predicted region is fastmem compatible), `fastcond` (an ARM conditional one) and `fastthumb` (a Thumb one) both take the fast path whatever the region, `single` (one loaded register, compiled as a single LDR/STR), and `nofastmem`, `ldmfast`, `user`, `region` (the reason for no fast path).
    - `rgn`: the predicted regions of the `region` ones. `patch`: fast paths rewritten to the slow call.
- Wide stats line (`GPU3D.cpp`):

| Field | Meaning |
|---|---|
| `widelist` | `GPU::WidePolys`'s wide list was on for the scene being built |
| `scenes` | polygon RAM swaps this second |
| `dropscenes` | those that dropped any |
| `drops` | polygons dropped as the polygon or vertex RAM, or the wide list or its wing budget, was full |
| `native` | of `drops`, ones the DS would drop too |
| `wing` | of `drops`, ones only the wide view kept |
| `nativefit` | of `drops`, ones the native view had room for, the wide view's cost; always 0 at width 256, and should be with the wide list |
| `maxscene` | most drops in one scene |
| `peaknpoly`/`peaknvert` | the native view's fullest polygon and vertex RAM at a swap, of 2048 and 6144 |
| `peakpoly`/`peakvert` | the stored ones, of 2048 and 6144, or 4096 and 12288 with the wide list |
| `peakwing` | most polygons in the wide list's wing budget, of 2048 |

- `VERTEXID` (`GPU3D_VertexId.h`, `debug.melonade.vertexid`, logging only): measures whether 3D vertices have a stable identity between consecutive scenes and whether the camera matrix can be told apart. It only reads `GPU3D`, runs on the emulator thread and isn't in savestates.
  - A scene runs from one polygon RAM swap to the next, not from VBlank to VBlank.
  - The vertex key is (placement hash, vertex hash, occurrence of that pair in the scene). The placement hash is the raw words of the position matrix multiplies, translates and scales since the last load (it leaves out the load itself, which is the camera if the game sends it that way). The vertex hash is the object-space position after the vertex commands resolved it, the raw UV and TexParam.
  - `VERTEXID sec` averages per scene (`sc`) or per pair of consecutive scenes (`pr`); `=2` adds `VERTEXID scene` with the same fields as plain numbers plus
    - `n` (scene number; shows lines over the log budget)
    - `pair` (1 if compared with the previous scene)
    - `domhash`, `order`, `projload`, `projmult` (low 32 bits of: the most common load hash, the first-appearance hash, the hash of the projection matrix loads, and of its multiplies, translates and scales sent in this scene, in order, so a scene without any has a fixed value)
    - `projchg` (bit 0 `projload` changed, bit 1 `projmult` changed).

| Field | Meaning |
|---|---|
| `scenes pairs drop` | scenes, compared pairs, scenes left out after a reset or state load |
| `vb wallms` | VBlanks and milliseconds this line covers |
| `sub att` | sc: vertices and polygons submitted, before culling and clipping |
| `poly`, `ramrej` | sc: polygons in `CurPolygonRAM`; rejected because polygon or vertex RAM was full |
| `clip clipv` | sc: polygons with a clipped vertex, clipped vertices |
| `ramv` | sc: vertices in `CurVertexRAM` |
| `ovf` | total vertices that didn't fit the side table, so they have no key |
| `unmap` | sc: polygons without a key (vertices overflowed or span a swap) |
| `match occ` | pr: new vertices whose key is in the previous scene, and how many of those needed an occurrence above 0 |
| `occload` | pr: of `occ`, those whose load hash differs from occurrence 0's in that scene, so objects told apart only by order (a culled one shifts it). It shows the exposure, not how many really got swapped. Shared vertices don't count. |
| `newv oldv` | pr: vertices only in the new scene, and only in the previous |
| `dup` | sc: vertices whose (placement, vertex) pair already came up in the scene |
| `agree none wrong sigonly keyonly clipdiff` | pr: the old signature match per polygon against the key match: same partner, neither found one, different partners, only signature found one, only key did; `clipdiff` is agree or keyonly cases where the key partner has another clip shape (`NumVertices` or `ClipMask`), taken out of those two (the old code rejected them). The six add up to `poly`. |
| `pcov pold` | pr: percent of polygons in the RAM with a key partner in the previous scene's RAM, and that scene's polygons without one in the new scene |
| `cam dom` | sc: distinct load hashes under the vertices, and percent of vertices under the most common one (leaving out `MTX_IDENTITY` and unknown, load 0) |
| `identv` | percent of vertices whose matrix comes from `MTX_IDENTITY` |
| `domchg` | pairs where the most common load hash changed |
| `noload`, `unwr` | sc: vertices whose matrix comes from no load in this scene; vertices with an unknown matrix (from a stack slot not written since the last reset or state load, or the matrix as it was then), included in `noload` |
| `loads ident` | sc: `MTX_LOAD_4x3/4x4` and `MTX_IDENTITY` commands in the position modes |
| `ordchg reorder` | pairs where the order of first appearance of the placement hashes changed, and those of them with the same set of placement hashes |
| `early late splitchg` | sc: matrix loads before and after the scene's first VBlank, and pairs where that split changed |
| `projloadchg projmultchg` | pairs where the projection hashes changed |
| `box pass fail` | sc: `BoxTest` commands and their results |
| `plc plcnew plcgone` | sc: distinct placement hashes; pr: only in the new scene, only in the previous |
| `us hookus` | microseconds this second in this code: scene analysis and log lines by clock, and the per-command hooks estimated from one call in 256 (an upper bound; it includes a clock read) |

- `HALFCAM` (`debug.melonade.halfcam` modes 1-5; a quiet HalfCamera, which Smooth 30 FPS uses, logs none of these and otherwise behaves like that mode). `HALFCAM sec`: `vb scenes interp` (VBlanks, swaps, in-between scenes drawn), then the scenes that showed the real one instead, by reason:

| Reason | Meaning |
|---|---|
| `nolock` | the last 8 VBlanks had two swaps in a row or more than 3 VBlanks between swaps |
| `render` | the renderer can't draw it (only compute and OpenGL do) |
| `cap` | display capture ran recently, is armed, or was armed by line 215 (`capab`) or line 0 (`capre`). A line 0 redraw reads VRAM later than line 215 would, so with `capre` above 0, or `loadre` (the redraw after a state load or reset that interrupted an in-between frame), a run can't be treated as bit-exact. |
| `stream` | no full stream for A or B: after a reset or state load, or an overflow (`recovf`) |
| `share` | A or B has no 4x3 load with at least 90% of the vertices |
| `far` | the cameras are too far apart (a cut or transition, see `MaxRotationStep`) |
| `still` | same camera hash and nothing paired can move, so it would draw the same picture |
| `empty` | no polygons |
| `full` | the replay ran out of polygon or vertex RAM |

  Further `sec` fields:

| Field | Meaning |
|---|---|
| `sharepct minshare` | vertices under the top load over this second, and the lowest scene's |
| `near nearstatic` | commands of other 4x3 loads close to the camera, moved with it and left alone because the same load is in the previous scene, added up |
| `paired unpaired` | moving batches (mode 4: objects) of B with and without a partner |
| `pairrot` | modes 2 and 3: of unpaired, those that only failed on the rotation words: a mirrored sprite |
| `batchovf` | batches or objects over the table size, and scenes with too many moving ones to compare |
| `anaus replayus maxus` | average analysis time per scene, average and worst replay time |
| `subv poly` | average vertices submitted and polygons kept per replay |

  - `HALFCAM cam` (per scene, mode 3 and up): the top load's translation, its delta from the last scene's, the largest change in a rotation word, its hash and share, and what was done with the scene.
  - `HALFCAM diag` (once a second, mode 3 and up, as batches/vertices):
    - `dom same chg noload` (runs of vertices under the top load, under another load also in the last scene, under another load that isn't, and vertices under no load of this scene)
    - `pair unp` (moving batches paired and not)
    - mode 4: `pairid pairpos` (of `pair`, with the same palette and texture format, and with only the format), `pairfar pairmax` (nearest partner still too far on screen, and the longest pair in the object's matrix units, world units if nothing scaled it, without the camera's own step)
    - `bb` (readback loads)
    - `bbcam bbstill bbother` (of those matched by order in the last scene with a moved camera: moved exactly like the camera, which is a world position from B's camera and what mode 4 fixes; didn't move, following the camera; anything else, walking or culling shifted the order)
    - mode 4: `bbfix bbmax` (translations replaced, and the largest change to a word in view units; should be about half the camera step plus half the object's own step, capped at half the camera step plus 6)
    - `bbunp bbrej` (left at B's because the object moved and has no partner, and because they were over that cap, which probably means it isn't what was read back)
    - `bbflush bbovf` (the billboard path of the other flush types where the load isn't the read-back matrix and nothing is fixed, and loads over the table size).
  - `HALFCAM pair` (mode 5, per in-between scene with anything moving): `n=<scene> m=<moving in B>/<moving in A>`, then per moving batch of B (at most 8) `v<vertices>g<billboard loads>@<x,y,z of its placement, in its matrix's units>`, then `:<tier><index in A>,d<distance>` for a pair (tier `a` same palette and texture address, `p` same palette, `i` only the same texture format) or `:far`, `:none` for none. An object with its own load has view positions, camera step included. After `|` come the moving batches of A nobody took (at most 4), the ones that vanished: `<index in A>v<vertices>g<billboard loads>@<x,y,z>`.
- `CAPREADS`, `CAPFLUSH`, `CAPTRACE`, `CAPDIRTY`: see "Threaded 2D" (`GPU_CaptureReads.h`).

## Tools

- `swi-harness` (core `tools/swi-harness/WideCheck.cpp`) wide check: two emulators run the same frames in lockstep with FreeBIOS, one with WideMelon off and one with the view W wide (`GPU3D::WideCheck`). After every frame it compares what the game can see and what the middle 256 shows, and fails on any difference:
  - both screens' 2D planes 0-2 (the accelerated line format, where the 3D layer is a placeholder), planes 1 and 2 only on display mode 1 lines as `GPU::LogHash2D` does
  - the control words with the wing bits masked (18-22, and 8-12, the old wings fade EVY)
  - main RAM, shared and ARM7 WRAM, ITCM, DTCM, all VRAM banks (so the capture banks), palette, OAM
  - timing, so a slip shows the frame it happens: ARM9, ARM7 and geometry engine timestamps, GXSTAT, the GX FIFO level, and `DISP3DCNT` except bit 13 (the polygon/vertex RAM overflow flag: the wider view keeps more polygons, so it can fill the RAM where the native one doesn't, as the drop counter counts; reported)
  - A wide run (W > 256) that never drew 3D, or whose wide view never kept a different number of polygons than the native one, didn't exercise the wide path (a hung game, a broken savestate, a 2D-only scene). It is INCONCLUSIVE, not a PASS.
  - Left out on purpose because they differ by design:
    - the 3D pixels (software 3D draws the squeezed scene into 256 columns, so both runs hand display capture the same fixed pattern, `GPU3D::GetLine`)
    - geometry timing (the wider view keeps more polygons, which keep the pipeline busy longer; WideMelon times each polygon by the native view's clip result so the game should see stock timing, but by default both runs time every polygon alike, `GPU3D::SubmitPolygon`, so a slip there can't hide other differences; `--timing native` checks WideMelon's own timing)
    - box test results (answered as stock in both runs unless `--box-test wide`, which squeezes them as WideMelon does and then only reports memory and timing differences)
    - the window edge fix (native columns 0 and 255 take their neighbor's window mask, which changes the middle and display capture on purpose; done in both runs, `GPU2D_Soft DrawScanline_BGOBJ`)
    - the polygon RAM counts (reported with how often the game read them).
  - The wings themselves are drawn by the GL compositor, so there is no wing picture.
  - With `--wide-polys 1` (`GPU::WidePolys` in both runs) the wide run keeps its scene in the wide list and the game sees the native view's counts, so `DISP3DCNT` bit 13 is compared like the rest. The wide run's native counts must equal the 256 run's real ones every frame, and the hash of the values the game read from the count registers (`GPU3D::WideCheckCountHash`) must match.
  - Run all games with `sh tools/swi-harness/wide_check.sh`, or one with `swi-harness.exe <rom.nds> --wide-check W --frames N --out <dir> [--state <file.mlN>] [--tap KEY@FRAME ...] [--box-test wide] [--timing native] [--wide-polys 1]`. It writes `summary.txt`, `frames.tsv` and `diffs.txt` to `<dir>`. Exit codes: 0 pass, 1 fail, 2 could not run, 3 inconclusive.
  - `SWI_HARNESS_SHADOW2D=on` (the wide run) or `both` (both runs) also turns the GPU 2D shadow recorder on (`GPU_Shadow2D.h`, mode all, with its self-check). It only records, so every result must stay as it is. `summary.txt` then has a line with its block errors and how many lines it found eligible.
- `swi-harness` BIOS runs (`--bios official|file|free`) use the same generated firmware, RTC date and direct boot, so only the BIOS differs between runs.
- `swi-testrom` `runner.c` (TWL builds), flags-only record (source checks, calls that get address 0 as an input): bit 0 output region unchanged, bits 1-4 `r0`-`r3` unchanged, bit 5 `r0` = 0, bit 6 `r0` = 1 (`F_FLAGSONLY` only). It has no bytes, hash, registers or cycles.
- Host tests (`app/src/test/cpp/`, not in the Gradle build). Run them from `app/` with any C++20 compiler. `LuaStorageTest`: see `MODS.md`, "Testing".
  - `FirmwareTextTest`: `g++ -std=c++20 -O2 -Wall -Wextra -Isrc/main/cpp src/test/cpp/FirmwareTextTest.cpp -o firmware-text-test && ./firmware-text-test`
  - `LogRingTest`: `g++ -std=c++20 -O2 -pthread -Isrc/main/cpp src/test/cpp/LogRingTest.cpp -o log-ring-test && ./log-ring-test`. On Linux the consumer sleeps on the futex the app uses. Elsewhere it polls, so there the test only checks for lost wakeups.
  - `SunGuardTest`: `g++ -std=c++20 -O2 -Isrc/main/cpp -I../melonDS-android-lib/src src/test/cpp/SunGuardTest.cpp src/main/cpp/renderer/SunGuard.cpp -o sun-guard-test && ./sun-guard-test`
  - `GpuMemorySizesTest`: `g++ -std=c++20 -O2 -Wall -Wextra -Isrc/main/cpp -idirafter <ndk>/toolchains/llvm/prebuilt/<host>/sysroot/usr/include src/test/cpp/GpuMemorySizesTest.cpp src/main/cpp/perf/GpuMemorySizes.cpp -o gpu-memory-sizes-test && ./gpu-memory-sizes-test`. The NDK's include folder goes last, as it only has to supply the GLES headers.
- `tools/divcheck/divcheck.cpp` checks SporkGL's `DivB` (`GPU3D_Compute_SporkShaders.h`) against `Div64_32_32` over the operand ranges of `CalcYFactorX`: W0 and W1 in [0, 0xFFFF], span width up to 4096 hi-res pixels, x in [0, width). It prints 0 mismatches when `DivB` is exact. Build and run (about 20 s): `c++ -O2 -std=c++17 -ffp-contract=off divcheck.cpp -o /tmp/divcheck && /tmp/divcheck`
- `tools/rowbincheck/rowbincheck.cpp` checks SporkGL's row bin ranges (`GPU::SporkRowBin`) against `BinnedPixel`'s two `BinPolygon` tests, pixel by pixel, with GLSL's wrapping int math. It covers the tile sizes of `TileSizeFor` at scales 1 to 16 (and the forced 8, 16, 32), rows on and off the polygon, and X spans and extremes from tile edges to INT_MIN and INT_MAX. It prints 0 mismatches when the ranges are exact. Build and run (about 30 s): `c++ -O2 -std=c++17 rowbincheck.cpp -o /tmp/rowbincheck && /tmp/rowbincheck`
- `build_shaders.py` (core `src/shaders_vk/`) turns each Vulkan shader (`.vert`, `.frag`, `.comp`) into a committed header with its SPIR-V, so no build needs `glslc`. `Render.vert` becomes `Render.vert.h` with `melonDS::kRenderVert`. Set `ANDROID_HOME` first.
  - After a shader change, run `python melonDS-android-lib/src/shaders_vk/build_shaders.py <name>...` and commit the header with it. After a change to `Common.glsl`, run it without a name, which builds all.
  - `build_shaders.py check` fails when a header doesn't match its source, its includes or the script, or when the SPIR-V doesn't validate. `tools/shadercheck/glslcheck.py` and `.claude/shadercheck/check.sh` run it too.
  - Both also compare each shader's descriptor bindings, push constants, config block and vertex inputs with the tables at the top of the script. These mirror `GPU3D_Vulkan_Types.h`, so a layout change has to be made in both.
  - The NDK version is fixed in the script (`NDK`), because another one makes other SPIR-V. To move to a new NDK, change it and build all.
- `tools/jitverify/main.cpp` runs a game headless and deterministic from boot or a savestate with scripted input, with software 3D and 2D on the emulator thread, no window and no audio output. It writes one line per frame. The line holds hashes of both screens and of the frame's audio, plus the CPU timestamps, the ARM9 and ARM7 registers, their control state and memory. `compare.py` diffs two runs to find the first frame that differs. See `tools/jitverify/README.md`.

## FreeBIOS

- Every deliberate hang in FreeBIOS is a `hang_*` label in `freebios/src/bios_common.s`. `build.sh` prints each label's address per image. The "Where FreeBIOS hangs on purpose" table in `freebios/UPGRADE_PLAN.md` lists them, and `check.sh` checks the table.

## Known issues left alone

- **Races (pre-existing):** quick save/load don't wait for `isThreadReallyPaused` like reset and rewind do; `takeScreenshot` (IO) reads `instance` unlocked and can't simply lock, because it waits on the emulator thread; exiting while a game is still loading can race `stopEmulation`; the exit dialog's 3 s auto-exit could call `stopEmulation` twice and double-delete `androidCameraHandler`; `GetRuntimeAchievements` doesn't take `runtimeLock`; `getRewindWindow` returns raw buffer pointers that outlive the lock.
- **Audio/pacing:** the mic stream (enableMic/disableMic) isn't under `audioOutputMutex`; a FilterAudioStream (only if Oboe resamples) can be freed under its error thread; ADPF hints miss the inner stream when Oboe resamples; paced → timer fallback with the extra buffer on skips a frame; a save write that fails after open has already truncated the old file.
- **Perf logger cosmetics:** `display_refresh_rate_changes` and `_last_hz` ignore paused samples while events don't; a rate is labeled by its first reading (e.g. "120.07"); `display_expected_hold_refreshes` is one average across rates.
- **Save states and FreeBIOS updates:** a state saved while a CPU was inside FreeBIOS can break after a FreeBIOS change that moves code. DQ9's 17:45 state hit an ARM9 abort on 11-02. Fresh states are fine.
- **Threaded 2D** is opt-in (Settings → Display → "Threaded 2D rendering"), hash-identical to sync; keep the 2 ms barrier spin. Never hash-checked with OpenGL on the phone. Its plan's steps 5 and 6 were never done and aren't needed unless the feature comes back.
- A black cover screen after fold was seen once with an intermediate build and never again. If it shows up, grab the debug log around the fold.
- **Decided:** keep upstream's unfinished multiplayer strings. MelonMix and DraStic script compatibility are dropped (see `MODS.md`).
