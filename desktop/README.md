# melonadeDS for PC

The Windows app, growing out of the desktop test frontend (`docs/plan-desktop-app.md`): it runs the
same core and the same OpenGL and Compute renderers as the Android app (`melonDS-android-lib`), in an
SDL2 window, and the app's own native code around them: `MelonInstance` with its saves, savestates,
frame queue, game state reads and the rest of `melonade-shared` (`app/src/main/cpp/SharedNative.cmake`).
Its menus ([below](#menus)) are Dear ImGui screens made for a TV and a controller first, starting on the [game library](#game-library).

Like the app it runs on two threads, each with its own GLES context (shared through SDL): the
emulator thread (`src/EmulatorThread.cpp`, a port of the app's `emulate()`) runs the frames and
hands them over through the app's `FrameQueue`, and the UI thread presents them, both on the main window's monitor's vsyncs
with [frame pacing](#frame-pacing) on (`src/VsyncSource.cpp` waits for them on a thread of its own). The desktop's
side of the shared code is `src/DesktopPlatform.cpp` (the core's Platform layer, with
`src/PlatformBase.cpp`, which `tools/jitverify` shares), `src/DesktopEventMessenger.cpp` and
`src/DesktopLog.cpp`.

The renderers are written for GLES 3.2 (`#version 320 es` shaders, GLES-only extensions), so the
window gets a real **OpenGL ES 3.2 context** through the GPU driver's WGL ES profile (NVIDIA, AMD
and Intel all have one) instead of a desktop GL one. The core is compiled against the same Khronos
GLES 3.2 headers as on Android (`gl/khronos`), with the functions loaded at run time by
`gl/pc_gl_loader.cpp`, since Windows has no GLES library to link. Nothing in the renderers changes.

## Building

Needs MSYS2 with the MinGW-w64 toolchain and SDL2, plus CMake and Ninja:

    pacman -S mingw-w64-x86_64-gcc mingw-w64-x86_64-SDL2

Then, from Git Bash or an MSYS2 shell:

    desktop/build.sh

which leaves `build-desktop/melonade-desktop.exe` with `SDL2.dll` and `gamecontrollerdb.txt` next to it
(`BUILD_DIR=dir` builds elsewhere, for example while that exe is running), and a ready-to-zip folder in
`build-desktop/release/melonadeDS-<version>/`: the exe, `SDL2.dll`, `gamecontrollerdb.txt` and `licenses/`. The exe is
a GUI program (no console window); the fonts, the icon and the version info are inside it (`src/resources.rc`; the
version is the app's `versionName` from `buildSrc/src/main/kotlin/AppConfig.kt`, the icon `src/app.ico`, made from the
app's launcher icon by `tools/desktop-icon/make_icon.py`), and so are the app's shaders ([Screen filters](#screen-filters)) and its
built-in backgrounds ([Layouts and backgrounds](#layouts-and-backgrounds)). It needs only system DLLs and `SDL2.dll`.

`gl/pc_gl_loader.h/.cpp` are generated from `gl/khronos/GLES3/gl32.h` by `gl/gen_gl_loader.py`;
run it again only if that header changes.

### Tests

`build.sh` also builds `melonade-desktop-tests.exe` and runs it after the exe; a failing test stops the script before the
release folder. It's a console program with the app's Kotlin tests ported for the desktop's pure logic: the WideMelon
camera (`src/camera/`: `WideCameraTest`, `WideCameraControllerTest`, `WidescreenLaunchCameraTest`,
`LuaWideCameraRequestsTest`), the screens' placement (`src/layout/LayoutGeometry`: `ScreensDrawingTest`), the Lua scripts' side
of the app (`src/lua/`: the header parser, options, folder content and sync, saved data, the arbiters) and the game settings' script list
(`RomConfig`), with the same expected values, plus the RetroAchievements client's pure parts (`src/achievements/AchievementsLogic`: the
console's memory as `rc_client` reads it, the ping's rich presence shim, the events' copies, the badges' file names and the popups'
titles), which need only `rc_client.h`'s types. It's built from those sources alone, with no SDL, GL or core, and lives in `tests/` (a tiny harness in
`tests/Test.h`, no test library). To run it by hand, from PowerShell:

    & .\build-desktop\melonade-desktop-tests.exe            # all of them
    & .\build-desktop\melonade-desktop-tests.exe WideCamera  # only the suites or tests whose name contains this

It prints each failure with its file and line and a count, and exits with 1 if any test failed. To build only the
tests: `cmake --build build-desktop --target melonade-desktop-tests`.

## Running

    melonade-desktop [options] [game.nds|.dsi|.zip|.7z]

Without a ROM it opens the game library. A zip or 7z is unpacked into the profile's `rom-cache` folder first (its save and slots stay
next to the archive). It's a GUI program: started from bash or cmd it writes to their
console (test runs only: `--hidden`, `--frames`, `--ui-script`, `--verbose`, `--help`; a run to play lets go of the console, so
Ctrl+C there can't end the game), or to the files it's redirected to (`> out.txt 2> err.txt`, as the `logs/` scripts do).
Windows PowerShell treats a GUI program differently: it neither waits for it nor redirects `>` or `*>`
(the file stays empty), but it does both when the output is piped, so use
`& .\melonade-desktop.exe ... 2>&1 | Out-File out.txt`, or
`Start-Process -Wait -NoNewWindow -RedirectStandardOutput out.txt -RedirectStandardError err.txt`.

FreeBIOS and a generated firmware are used unless `--bios DIR` points at `bios9.bin`, `bios7.bin`
(and `firmware.bin`). The save goes next to the ROM as `.sav` unless `--sav` says otherwise (an empty
one is made if it's missing, as the app does, and the app's `SaveManager` writes it; `--sav` is for the command line's game
only, and in a test run, with its temporary profile, a game without one gets a copy of its save there), and the
Compute program cache and log (`melonade.log`) next to the exe. `--help` lists every option; the
main ones:

| Option | |
|---|---|
| `--renderer soft\|gl\|compute` | 3D renderer, Compute by default |
| `--scale N` | internal resolution (default 4) |
| `--wide W` | WideMelon top screen width (256 = off), over the game's own widescreen setting for the run (every game booted in it) |
| `--wide-margin M` | with `--wide` and the camera off, M more 3D rows above and below the top screen (camera stage 2, 0-128) |
| `--wide-camera on\|off`, `--wide-camera-max W\|max`, `--wide-camera-zoom Z` | the [WideMelon camera](#widemelon-camera) for the run, over the game's settings and never stored: on or off (it needs `--wide` or the game's widescreen), its widest view (an even 256-768, `max` 768), and the zoom it starts at (1-3, 1 native; clamped to the widest view) |
| `--wide-shift X,Y` | debug, OpenGL only: the core's view shift (`GLRenderer::SetViewShift`), the native 256 x 192 moved X columns right and Y rows down inside the `--wide` / `--wide-margin` view, so it starts at column (W-256)/2+X and row M+Y of the top half (clamped to the view), on top of the sun guard band's own shift. The window shows the most of the view that's centred on the native screen (`frameGuardFor`), so check the whole of it with `--screenshot` or `--depth-raw` |
| `--dither`, `--hires-capture`, `--filter2d`, `--smooth30`, `--better-polygons`, `--precise-depth` | the app's renderer settings (the ones the settings screens have are overrides of their settings; `--smooth30` is Frame interpolation, `frame_pacing_smooth_30fps`) |
| `--vsync on\|off`, `--frame-buffer on\|off` | [frame pacing](#frame-pacing) (`frame_pacing_vsync`) and its Triple buffering (`frame_pacing_buffer`) for the run |
| `--filter NAME` | the [screen filter](#screen-filters) for the run (`video_filtering`): `none`, `linear`, `xbr2`, `hq2x`, `hq4x`, `quilez`, `lcd`, `scanlines`, `scale2x`, `fxaa`, `sharp`, `mmpx`, the app's `VideoFiltering` names in any case; `--linear` is `--filter linear` |
| `--deband on\|off`, `--ds-colors on\|off`, `--screen-shadow on\|off` | smooth gradients (`video_deband`), the DS screen colors (`video_ds_screen_colors`) and the screen shadow (`video_screen_shadow`) for the run |
| `--tilt-shift TOP,BOTTOM,CENTER,WIDTH,RADIUS[,SATURATION,CONTRAST[,COLOR]]` | the Lua tilt-shift's passes over the top screen, for tests, over any script's tilt-shift for the run: the blur's strength above and below the sharp band (0-1), the band's center and width (fractions of the screen's height), the radius in DS pixels (up to 64), and the color boost with what it follows (the app's `TiltShift`) |
| `--bloom STRENGTH[,THRESHOLD,RADIUS[,VIGNETTE,SIZE]]` | the Lua bloom's and vignette's passes over the top screen, for tests, over any script's bloom for the run (as `--haze`, `--dof`, `--shade` and `--sun` are over the scripts' haze, depth of field, shading and sun), clamped as `melon.screen.bloom` and `vignette` clamp them: the glow's strength (0-2), the luma it starts at (0-1, 0.7 left out) and its radius in DS pixels (0-8, 3), then the vignette's strength (0-1) and where it starts as a fraction of the half-diagonal (0-1, 0.6); both strengths at 0 is none (the app's `Bloom`). As Lua's default `only_3d`, only the 3D glows, not 2D drawn over it such as text boxes: the glow asks the core for each frame's depth, which only `--renderer gl` hands out, and without it every bright pixel glows. Only `--window-shot` shows them |
| `--bloom-all` | with `--bloom`, every bright pixel glows, 2D included, as `only_3d = false` does, and the glow needs no depth |
| `--bloom-lights [THRESHOLD[,STRENGTH]]` | with `--bloom`, bloom's `lights = true`: the pixels of the light textures (`--light-textures`, flag 32) glow by their brightest channel from THRESHOLD (0-1, 0.65) at STRENGTH times the rest of the glow (0-4, 1), and those at least THRESHOLD bright stay lit under `--shade` and `--sun`. The value is optional: the next argument is only taken when it's a whole THRESHOLD or THRESHOLD,STRENGTH. Asks the core for each frame's depth, as `--bloom` does, and does nothing without it |
| `--haze STRENGTH[,START,FALLOFF[,RRGGBB]]` | the Lua haze over the top screen's 3D, for tests, clamped as `melon.screen.haze` clamps it: how far the farthest 3D goes towards the color (0-1), the raw depth where it starts and how far past that it reaches full strength (0-1, 0.9968 and 0.0008, tuned for Pokémon White's field), and the color as hex RRGGBB (DCE6F0). 2D over the 3D and what's behind the 3D stay as they are. It asks the core for each frame's depth, which only `--renderer gl` hands out; without it there's no haze. Only `--window-shot` shows it |
| `--dof STRENGTH,RADIUS[,RANGE,FALLOFF[,FOCUS_X,FOCUS_Y[,FOCUS_DEPTH]]]` | the Lua depth of field's passes over the top screen, for tests, clamped as `melon.screen.depth_of_field` clamps them: its strength (0-1) and radius in DS pixels (0-12), the sharp range around the focus and the falloff past it relative to the focus's distance from the camera, as `|1 - s / d|` (0-1, 0.045 and 0.33), and the focus point in DS pixels of the top screen (128,96) or a focus depth (0-1) instead. With `--focus-textures` and no focus depth it focuses on those textures' biggest polygon, and the point is the fallback. It asks the core for each frame's depth (`MelonInstance::setDepthWanted`), which only `--renderer gl` hands out. Only `--window-shot` shows it |
| `--shade STRENGTH[,RADIUS,RANGE[,RRGGBB]]` | the Lua shading over the top screen's 3D, for tests, clamped as `melon.screen.shade` clamps it: how far the most shaded pixels go towards the tint (0-1), the radius in DS pixels the depth is blurred over (1-16, 8), how much farther than that blurred depth a pixel is when it's fully shaded in raw depth (0-1, 0.0008, tuned for Pokémon White's field), and the tint as hex RRGGBB (33384F). 2D over the 3D and what's behind the 3D stay as they are. It runs before `--dof`, which blurs it with the rest. It asks the core for each frame's depth, which only `--renderer gl` hands out; without it there's no shading. Only `--window-shot` shows it |
| `--sun STRENGTH[,LENGTH,STEPS,BIAS[,SOFTNESS[,RRGGBB[,DX,DY,DZ[,UX,UY,UZ[,NEAR]]]]]]` | the Lua sun shadows over the top screen's 3D, for tests, clamped as `melon.screen.sun` clamps them: how far shadowed pixels go towards the tint (0-1), how far the march reaches in the camera's view-space units (1-1024, 96) in how many steps (1-128, 64), the bias in units (0-64, 1), the softness in DS pixels (0-8, 1.5), the tint as hex RRGGBB (33384F), the direction towards the sun (0.50,0.83,0.26) and the world's up (0.0006,0.607,0.794) in view space, both normalized, and how far from the camera 3D has to be to cast, in units (0-1024, 0: everything casts) (defaults tuned for Pokémon White's field). The core gets the direction and up as well and draws the characters' own shadows into the depth's flags (flag 16), as `melon.screen.sun` has it. 2D over the 3D and what's behind the 3D stay as they are. It runs after `--shade` and before `--dof`, which blurs it with the rest. It asks the core for each frame's depth, which only `--renderer gl` hands out, and needs the frame's depth camera (`--camera-shown` shows it); without either there are no shadows. Only `--window-shot` shows it |
| `--sun-guard G` | `--sun`'s guard band, as `melon.screen.sun`'s `guard` asks for it (`MelonInstance::setFrontendSunGuard`): while `--sun` is on and no script's sun is, OpenGL renders G more DS pixels past the sides of the top screen the sun's march can leave it through, as columns on the left or right and rows above or below (0-128, rounded up to even on each side unless all four are guarded, kept within WideMelon's 768 wide and 128 margin rows around `--wide`'s view; above `--scale 4` each side gets G * 4 / scale rounded up to even, at most G, so 64 is 44 at 6x and 32 at 8x, as `sunGuardForScale` has it), which the filters and the sun's march take in but the window doesn't show, so casters just off screen still cast. The sides come from the sun's direction and the last frame's valid depth camera (all four until there is one); a `SUNGUARD left right top bottom` line on stderr gives each change. Each frame carries its own (`Frame::topScreenGuard`, per side), which the window crops and the output cap leaves out. A side's lower guard only applies after 3 s, as the script's does |
| `--sun-guard-sides auto\|all` | which sides the guard band of `--sun-guard` or a script's `guard` goes on: `auto` (the default) the ones the sun's march can leave the screen through, `all` all four, as before sides were picked |
| `--lua-script FILE.lua` | a Lua script the command line's game runs instead of its own scripts, for the run only (never stored; repeatable, in order), as the app runs a game's scripts ([Lua scripts](#lua-scripts)): the first one's folder gives them their modules and images (`require`, `melon.image.load`), their `melon.storage` is kept with the game's, and options changed meanwhile aren't saved. A script that can't be read is reported as switched off |
| `--lua-option KEY=VALUE` | `melon.options`' KEY for every `--lua-script` whose header declares it (repeatable): the value is checked as a stored one is (`LuaScriptOption.resolve`: a number goes onto the slider's steps, and one that doesn't fit gets the default); for the run only |
| `--output-cap` | the windows' screen size goes to the core after each present (GPU::OutputCap, as the app's surfaces send it), so the frame is drawn no bigger than the screens are shown; without it the frame stays at the internal resolution |
| `--window-shot-linear` | the window shot drawn with the linear filter, whatever the run's filter |
| `--depth-shot FILE.png` | when `--frames` or `--ui-script` ends the run, the last frame's top screen depth (OpenGL only; the core's depth for the Lua post effects, asked for by this flag alone) as a grayscale PNG: the 3D from near (dark) to far (light) over the range it covers, 2D on top black, transparent 3D white. It prints the depth range, how many distinct depth values the 3D has (and how many of them 16 bits would tell apart), and how many pixels carry each flag |
| `--depth-raw FILE.png` | the same frame's depth texture as it is, top row first, for scripts: RGB the 24-bit depth (high byte in R), A the flags (1 2D on top, 2 transparent 3D, 4 W-buffered, 8 drawn under another camera than the frame's, such as White's characters, 16 in such a character's sun shadow while `--sun` or `melon.screen.sun` is on, 32 drawn by a light texture's polygon from `--light-textures` or `melon.gpu.light_textures`, 64 with 1 and depth 0 drawn by a UI texture's polygon from `--ui-textures` or `melon.gpu.ui_textures`). Asks for the depth as `--depth-shot` does, and prints a `depth camera:` line with the camera that frame came with, as `--camera-shown` writes it |
| `--camera-dump FILE` | debug: a JSON line per 3D scene the core latches, with the scene's polygon count, each projection matrix (raw 20.12, in the DS's order, which is OpenGL's column-major one) and viewport (x0, y0, x1, y1, width, height, y0 the bottom row) its polygons were built under with how many polygons each, the polygons past the core's table of 16, and the one the core picked for the depth (`pick`, an index into `uses`, -1 for none) with whether it's `valid` (`GPU3D::SetCameraLogging`, off otherwise) |
| `--camera-shown FILE` | debug: a JSON line per newly presented frame with the depth camera it came with (`FrameView`, as the app's `PresentFrameWrapper.depthCamera`): `seq` the frame queue's sequence, `top` the top screen's width, margin rows and sun guard band's left, right, top and bottom in DS pixels (`Frame::topScreenWidth`, `topScreenMargin` and `topScreenGuard`), `depth` whether the frame has depth, `valid`, `proj` the projection's 16 floats column-major (GLSL's `mat4` of them times the view-space position is the clip position) and `vp` the viewport's left, top, width and height in DS pixels from the native top screen's top-left corner. The core's `DepthCamera` in `GPU3D.h` says how to rebuild positions from them. While the [WideMelon camera](#widemelon-camera) shows a window, `wide` is that window of the shown frame (show width, frame width, x, width, frame height, y, height in DS pixels) and `wings` the frame's top screen lines with 3D wings |
| `--list-textures FILE` | debug: a line per texture of each frame the OpenGL renderer draws (`Renderer3D::SetTextureListing`): the frame, its content hash (what `--hide-textures`, `--light-textures`, `--ui-textures`, `--focus-textures` and `melon.gpu.hide_textures`, `light_textures`, `ui_textures` and `focus_textures` take), its TexParam without the repeat, flip and transform bits, its TexPalette, format and size, how many polygons used it and how many were translucent, the first one's alpha and polygon ID, and the polygons' box in the frame's 3D pixels, with `hidden` when the hidden textures left them out, `light` when the light textures marked them, `ui` when the UI textures did and `focus` when the focus textures listed them. White's blob shadows are the 16x16 format 2 texture drawn at alpha 19, ID 2, and its speech bubble tails the 8x8 format 3 one at ID 63 |
| `--hide-textures HASH,...` | the OpenGL renderer leaves out the polygons of these textures, as `melon.gpu.hide_textures` has it (hex content hashes from `--list-textures`, at most 64); a script's own list wins over it |
| `--light-textures HASH,...` | the OpenGL renderer flags the pixels these textures' polygons draw as lights (flag 32 in the depth's flags, see `--depth-raw`), as `melon.gpu.light_textures` has it (hex content hashes from `--list-textures`, at most 64); a script's own list wins over it. White's lit windows at night are `84D7B868` |
| `--ui-textures HASH,...` | the depth hands the pixels these textures' polygons draw over as 2D on top (depth 0, flags 1 and 64, see `--depth-raw`), as `melon.gpu.ui_textures` has it, so every depth effect leaves them and takes nothing from them (hex content hashes from `--list-textures`, at most 64; OpenGL only); a script's own list wins over it. White's speech bubble tails are `BE2606E4` |
| `--focus-textures HASH,...` | `--dof` focuses on the polygon of these textures that covers the biggest box on screen, as `melon.gpu.focus_textures` has it (hex content hashes from `--list-textures`, at most 64; OpenGL only), eased from scene to scene and held 8 frames once it's gone; a script's own list wins over it, and `--dof`'s focus depth over both. White's female player is `A762276B` |
| `--set Name=Value` | a core debug switch on `GPU`, e.g. `--set LateBlit=0` (`--list-sets`) |
| `--frames N` | quit after N frames and print frame time stats: the game's frames, plus the UI's while no game frame runs (the start screen, a menu over the paused game), how many presented frames had a screen at 1x (GPU::Comp1x), and with [frame pacing](#frame-pacing) on, a `pacing` line |
| `--screenshot F.bmp` / `--window-shot F.bmp` | save the last frame (internal resolution) / the window, menus included, when `--frames` or `--ui-script` ends the run; detached, the windows as `F_top.bmp` and `F_bottom.bmp`. The window shot has the Lua drawings; the frame only with `video_lua_drawings_in_state_pictures` on, as the app's save state pictures |
| `--open SCREEN` | open a menu screen at the start: `library` (or `start`), `library/details` or `library/settings` (the first game's details or game settings once the scan is done), `library/settings/mods` (its settings at the Lua scripts), `pause`, `pause/save`, `pause/load`, `pause/layout`, `pause/mods`, `pause/mods/options/ID` (a script's options by its id, from 0), `pause/achievements` (the RetroAchievements list, once the game's achievements have loaded, or after about 600 frames when they don't), `settings`, `settings/video` (or `display`, `emulation`, `audio`, `controls`, `library`, `achievements`), `settings/achievements/login` (the RetroAchievements login panel; not with `--no-ra`), `layouts` (the global layout's list), `layout-editor` (the [layout editor](#layout-editor) on the layout in use), `layout-editor/new`, `layout-editor/ID` (a custom layout by its id), `input`, `keyboard`; with a game, once its first frame is shown |
| `--layout NAME\|ID` | the [layout](#layouts-and-backgrounds) for the run, over the game's own and the settings' (never stored): a layout's name in any case or its id from `layouts.json`, `default` (the app's Default), or the desktop's `vertical`, `horizontal`, `top`, `bottom`; an unknown one lists them and quits. It also means the screens together, unless `--detach` is given too (then it's the layout for when they're together again, and its detached windows' layouts) |
| `--background FILE\|NAME` | the background for the run, over the layout's: an image (PNG, JPEG, BMP, GIF) or SVG file, a background's name (`crimson`, `pearl-tech`, `Pearl Tech`, or a user background's name from `backgrounds.json`) or id, or `none` |
| `--background-mode MODE` | how it's placed for the run: `stretch`, `fit-center`, `fit-top`, `fit-left`, `fit-bottom`, `fit-right` (the app's `BackgroundMode`, `FIT_CENTER` style too) |
| `--export-layouts FILE` | write the profile's `layouts.json` again to FILE, as the desktop saves it (the app's format, unknown fields kept), and quit; for round-trip checks |
| `--rom-folder DIR` | a folder for the game library, repeated for more; for the run only, in place of the saved `rom_search_dirs`, never written |
| `--rom-config KEY=VALUE` | over the booted game's own settings for this run, never stored: `console=default\|ds\|dsi`, `gba-slot=default\|none\|gba-rom\|rumble-pak\|memory-expansion`, `gba-rom=FILE.gba`, `name=TEXT`, `layout=ID\|global` (like `--layout`, a layout picked while it holds stays in the run), and the widescreen fields by the app's names: `wideViewWidth=W\|off`, `wideCamera=on\|off`, `wideCameraMaxWidth=W\|default`, `wideCameraReturnToCenter=on\|off`, `wideCameraZoom=Z\|default`, `wideCameraZoomOnText=on\|off`; repeat it for more. The `--wide` flags beat it |
| `--pretend-title-art`, `--pretend-wide-tiles N` | every game counts as having title-screen art, so the Mosaic view makes one in six of them wide by ROM hash, as the app does; `--pretend-wide-tiles N` makes one in N of the games with title art (downloaded, or pretended) wide by path instead, for a test library of copies of a few ROMs |
| `--no-sync` | no network at all for the run: the [metadata sync](#metadata-and-art) makes no requests (the art on disk still shows, and the ROMs' hashes are still computed) |
| `--sync-now` | scan the library and sync at the start, without the library screen (with `--open settings/library`, say), with RetroAchievements' hash library fetched whatever its age |
| `--ra-web-api-key KEY` | a RetroAchievements Web API key for this run only, never stored |
| `--no-ra` | no [RetroAchievements](#retroachievements) this run: no login, no requests, no achievements |
| `--ra-hardcore on\|off` | RetroAchievements hardcore for the run's games, over `ra_hardcore_enabled` (a game is hardcore only when its session starts logged in) |
| `--ra-host URL` | RetroAchievements' server for the run (a test server such as `tools/fake-ra-server.py`): `URL/dorequest.php` |
| `--ra-user NAME --ra-token TOKEN` | log in to RetroAchievements as NAME with TOKEN for the run, over the saved login; never saved |
| `--metadata-base-url URL`, `--thumbnails-base-url URL`, `--dat-url URL` | the sync's hosts for this run (a local test server): `URL/dorequest.php`, `URL/API/API_GetGame.php` and `URL/Images/...` in place of retroachievements.org and media.retroachievements.org; `URL/Named_Boxarts/<name>.png` and `URL/Named_Titles/<name>.png` for the libretro thumbnails; the DAT's address |
| `--sync-backoff S` | a sync that stopped early tries again after S seconds, then twice that (default 900, the app's 15 minutes), for tests |
| `--ui-script F` | drive the menus from a file, see [UI scripts](#ui-scripts) |
| `--state-dir DIR` | the command line's game's savestate slots (`.ml0`-`.ml8`) in DIR instead of next to the ROM, for tests (without it, a test run keeps them in its temporary profile) |
| `--unthrottled`, `--hidden`, `--no-audio`, `--gpu-sync` | for benchmarks and scripted runs (both of the first two leave frame pacing off); with `--gpu-sync` the run's summary adds a `present` line, each game frame's present with its GPU work (the screen filters and the Lua passes) |
| `--virtual-pad xbox\|switch\|ps\|generic` | an SDL virtual controller of that model (generic: a joystick SDL has no mapping for), the one controller a hidden run takes; `--ui-script`'s `pad` and `axis` steps drive it through SDL's own events, and its rumble is printed |
| `--audio-log`, `--audio-wav F.wav`, `--audio-trace F.csv` | the sound: the ring's fill and ratio once a second, what the callback plays (before the volume), every callback's and frame's fill |
| `--console ds\|dsi`, `--dsi-bios DIR` | the console for this run (`console_type`, `dsi_bios_dir`); DSi needs `--bios` too |
| `--sharper-rotated-2d`, `--gl-seams`, `--no-edge-marking` | the app's renderer settings, like `--filter2d` |
| `--gba rumble` | the Rumble Pak in the GBA slot for the command line's game, over its game settings (a game's own GBA slot setting does it from the menus) |
| `--profile DIR` | the profile folder (see [Settings](#settings)); a scripted run (`--hidden` or `--frames`) without one gets a fresh temporary profile |
| `--setting KEY=VALUE` | a setting for this run only, e.g. `--setting desktop_fit_bottom=integer` |
| `--detach` | start with [detached screens](#windows-and-detached-screens) |
| `--window W,H[,X,Y]`, `--window2 W,H[,X,Y]` | the main / second window's size in pixels (and desktop position) for this run |
| `--state F` | load a savestate after the reset (DS-mode states only; point `--sav` at a copy, the state replaces the save). States from the app and from `--at F:save=` load the app's way (`MelonInstance::loadState`, which also sets the RTC again); older desktop states without the RetroAchievements section load as the core's part |
| `--press F[-L]:KEYS` | hold keys (`a`, `start`, `up`, ... joined by `+`) over frames F..L, for scripted runs |
| `--fixed-time [YYYY-MM-DD[THH:MM[:SS]]]` | the RTC starts at that date and time (2000-2099) instead of now, so runs can be compared; the bare flag starts it at 2026-01-01 12:00. A loaded state sets it again. Games that follow the clock change with it: Pokemon Black and White's day and night, and their seasons by month |
| `--touch F[-L]:X,Y` | touch at X,Y in the drawable pixels of the window that shows the bottom screen over frames F..L, through the same mapping as the mouse |
| `--at F:key=KEY` | a hotkey before frame F, as if typed in the main window (`key=F9`, `key=ctrl+r`); what it changes is saved as when typed |
| `--game-state` | print the app's Pokemon game state scene (`app/src/main/cpp/gamestate`, the camera's auto zoom) whenever it changes, the GPU 2D shadow's mode, which a Gen 4 game's battles turn on and off, and the field edge carry, which the overworld turns on and off |
| `--no-wide-battles` | with `--wide`, Gen 4 Pokemon battles stop at the edge (by default they're drawn wide on gl and compute, as in the app) |
| `--no-wide-field` | with `--wide`, the Pokemon overworld's wings don't carry the screen's edge (by default they do on gl and compute, as in the app; docs/mods-details.md, "Field edge carry") |

Keys and buttons are the input mapping's ([Input](#input)); by default the keyboard has arrows = D-pad, X = A, Z = B, S = X,
A = Y, Q = L, W = R, Enter = Start, Right Shift (or Backspace) = Select, Esc = the pause menu, Tab (hold) or \` (on/off) =
fast forward, Ctrl+S / Ctrl+L = quick save / load (slot 0), F1 = swap screens, F9 = screens together/detached, F11 (or
Alt+Enter) = fullscreen of the focused window, F12 = screenshot, and the mouse on the bottom screen touches. These stay fixed:
P = pause, Ctrl+R = reset, F5/F6/F7 = software/OpenGL/Compute, F3/F4 = scale down/up, F2 = the next layout, F8 = the linear filter on and off,
F10 = fit of the focused detached window. Keys and controllers work whichever window has the focus.

### Settings

Settings live in `settings.json` in the profile folder: `%APPDATA%\melonadeDS\` by default, the exe's
folder when a `portable.txt` sits next to the exe, or `--profile DIR`. A scripted run (`--hidden` or
`--frames`) without `--profile` gets a fresh temporary profile that's removed when it ends, so test
runs never read or change the real one, visible or not. Keys the app has use its preference names and value types (list settings are strings);
desktop-only ones start with `desktop_`. Keys the desktop doesn't know are kept.

Options that set a setting (`--renderer`, `--scale`, `--filter`, `--linear`, `--deband`, `--ds-colors`, `--screen-shadow`, `--vsync`,
`--frame-buffer`, `--smooth30`, `--no-audio`, `--detach`, `--rom-folder`, `--setting`, `--lua-script`, `--lua-option`) apply to that run only and are never written; a hotkey that changes one of
them during that run changes it for the run only too. Hotkeys change and save the others. `--layout` and `--background` are the run's
too: a layout picked while one is given (F2, the pause menu) changes the run's, and nothing is stored. `--layout`
also means the screens together for that run, unless `--detach` is given too.

| Key | Values | |
|---|---|---|
| `video_renderer` | `software`, `opengl`, `compute` | F5-F7 (desktop default `compute`) |
| `video_internal_resolution` | `"1"`-`"16"` | F3/F4 (default `"4"`) |
| `video_filtering` | `none`, `linear`, `xbr2`, `hq2x`, `hq4x`, `quilez`, `lcd`, `scanlines`, `scale2x`, `fxaa`, `sharp`, `mmpx` | the [screen filter](#screen-filters); F8 turns linear on and off |
| `video_deband` | `true`, `false` | smooth gradients (default off, as in the app); on Compute it also turns on the color dithering, as in the app |
| `video_ds_screen_colors` | `true`, `false` | the DS screen colors (default off; the app took its switch out and reads it as off whatever is stored) |
| `video_screen_shadow` | `true`, `false` | a soft shadow around the screens (default off, as in the app) |
| `video_hires_capture`, `video_filter_2d`, `video_sharper_rotated_2d`, `video_edge_marking`, `video_precise_depth`, `video_gl_seams` | `true`, `false` | the renderer settings, applied to a running game at once (desktop defaults: edge marking on, the rest off) |
| `video_lua_drawings_in_state_pictures` | `true`, `false` | the app's "Show script drawings in save state pictures": Lua scripts' `melon.draw` drawings in the slots' pictures, and here in `--screenshot`, the `screenshot` step and F12 too (default off, as in the app; no menu entry yet, `--setting` for a run) |
| `frame_pacing_vsync` | `true`, `false` | [frame pacing](#frame-pacing): the main window waits for vsync and the game's frames are paced to its monitor (default on, as in the app; `--vsync`). An older profile's `desktop_vsync` is carried over to it once and no longer written |
| `frame_pacing_buffer` | `true`, `false` | Triple buffering: paced frames are due a refresh later (default on, as in the app; `--frame-buffer`) |
| `frame_pacing_smooth_30fps` | `true`, `false` | Frame interpolation: in-between 3D scenes in 30 fps games, OpenGL and Compute only (default off, as in the app; `--smooth30`) |
| `frame_pacing_lock_60hz` | `true`, `false` | Force 60 Hz: exclusive fullscreen runs the monitor at a multiple of 60 Hz (default off, unlike the app: switching a PC monitor's mode blanks it and moves other windows) |
| `enable_jit` | `true`, `false` | from the next game on (desktop default off) |
| `console_type` | `ds`, `dsi` | from the next game on; DSi needs the custom BIOS and both folders below |
| `use_custom_bios`, `bios_dir`, `dsi_bios_dir`, `show_bios` | | the custom BIOS and firmware (off: FreeBIOS) and the boot screen, from the next game on |
| `fast_forward_speed_multiplier` | `"-1"` (unlimited), `"1.5"`, `"2"`, `"3"`, `"4"`, `"8"` | |
| `sound_enabled` | `true`, `false` | |
| `volume` | 0-256 | |
| `audio_latency` | `low`, `medium`, `high` | the callback's size and the buffered sound, see [Sound](#sound) |
| `mute_fast_forward_audio` | `true`, `false` | (default on, as in the app) |
| `desktop_rumble` | `true`, `false` | controllers rumble when the game does |
| `input_layout_id` | a layout's id | the global [layout](#layouts-and-backgrounds) (the app's key; default the app's Default, `00000000-0000-0000-0000-000000000000`); F2 and the pause menu change it when the one in use is the global one. Before it's set, an older profile's `desktop_layout` (`vertical`, `horizontal`, `top`, `bottom`, which the desktop no longer writes) still picks that arrangement |
| (`layouts.json`, `backgrounds.json`) | | the custom layouts and the user's backgrounds, the app's files, next to `settings.json`, see [Layouts and backgrounds](#layouts-and-backgrounds) |
| `layout_editor_snap_to_grid`, `layout_editor_grid_size` | `true`, `false`; `SMALL`, `MEDIUM`, `LARGE` | the [layout editor](#layout-editor)'s snapping and its grid (16, 32 or 48 reference pixels), the app's keys and values (default off, `MEDIUM`) |
| `desktop_screens` | `together`, `detached` | F9 |
| `desktop_swap_screens` | `true`, `false` | F1 |
| `desktop_fit_top`, `desktop_fit_bottom` | `aspect`, `integer`, `stretch` | each screen's fit when detached, F10 |
| `desktop_fullscreen_mode` | `borderless`, `exclusive` | what F11 does to the main window |
| `desktop_bottom_no_title`, `desktop_bottom_on_top` | `true`, `false` | the second window without a title bar, always on top |
| `desktop_theme` | `system`, `light`, `dark` | the menus' theme; `system` follows Windows' app mode |
| (`input.json`) | | the input mapping, in a file of its own next to `settings.json`, see [Input](#input) |
| `rom_search_dirs` | a list of folders | the game library's ROM folders (the app's key; its values are content URIs, these are paths) |
| `rom_list_view_mode` | `list`, `grid` | the library's view (the app's key; desktop default `grid`, the app's `list`) |
| `rom_sorting_mode`, `rom_sorting_order` | `alphabetically`, `recently_played`; `ascending`, `descending` | the library's sort, as the app stores it |
| `desktop_recent_roms` | a list of paths | the games opened last, newest first (10): where the Open ROM dialog starts |
| `desktop_window`, `desktop_window_detached`, `desktop_window2` | `{w, h, x, y, display, display_index, maximized, fullscreen}` | the window places, saved on exit once they came from the file or you moved, resized, maximized or fullscreened the window (a default size, shaped by `--layout`, `--wide` or `--window-scale`, isn't saved) |

### Menus

Dear ImGui (`third_party/imgui`) with its SDL2 and OpenGL3 backends, drawn into the main window after
the game frame; with detached screens the second window shows only its screen. Nothing is drawn while
no menu, toast or keyboard is up, so the window shows the game exactly as before. The screens are in
`src/ui/`, one file each, on a small stack (`ui/Ui.cpp`): Back closes the top one.

- **Look**: the app's Material 3 colors (`app/src/main/res/values*/colors.xml`), light and dark
  (`desktop_theme`), Roboto (the app has no font of its own, so Android's) and Material Symbols
  Outlined icons. Laid out for 1280x720 and scaled with the window (a 1080p TV is 1.5x), never smaller
  than the monitor's own scale; a narrow window gets fewer columns.
- **Input**: keyboard (arrows, Enter, Esc or Backspace = back, Delete = clear, Q/W or Page Up/Down = tabs), mouse, and
  controllers (D-pad or left stick, A = choose, B = back, X = clear, L/R = tabs, Start or Guide = back to the game, or with no game
  the library's menu), A and B where each pad's face layout puts them.
  While a menu is open the game is paused and gets no input; keys and buttons held when it closes stay
  away from the game until they're released. The F-key hotkeys still work in the menus.
- **Library** (no game running): see [Game library](#game-library).
- **Game details** (a game chosen in the library): its icon, title, developer, file, game code, region, size, when it was last played,
  its RetroAchievements hash and its game settings that aren't the default, with Play focused (a zip or 7z says it's unpacking
  meanwhile) and Game settings beside it. Back goes back to the game's tile. Play and Game settings only take a press that began on
  this screen, so the press that opened it can't start the game (the app's `CarriedOverKeyFilter`).
- **Game settings** (`src/ui/GameSettingsScreen.cpp`; from the details, a featured mosaic tile's menu button, or holding confirm or
  the mouse on a tile for half a second, the app's long press): the app's ROM settings for what the desktop applies when the game
  boots. Display name (the on-screen keyboard; X goes back to the banner's title), Boot system (Default, which follows Settings >
  Emulation > Console, DS or DSi; locked to DSi for a DSiWare title, as the app does) and GBA slot (None by default as in the app, GBA
  ROM with its file through the Windows file dialog and its save next to it as `--gba` does, Rumble Pak, Memory expansion; the file is
  kept while another slot is chosen), Layout (the game's own, the app's `layoutId`, or "Use global layout", its default; the list as
  in Settings), Widescreen (the app's Mods tab section, its rows, words and options: Use widescreen, which turns on at 16:9; its
  Aspect ratio, 16:10, 16:9, 20:9 or 21:9; Camera, and while it's on Zoom out up to, the widths past the shown one of 426, 448, 512, 640
  and 768, with the app's note when the stored one isn't wider, Return to center when moving and Auto zoom in on text; with the
  software renderer in the settings, the app's note that it shows the normal width, the width kept for OpenGL and Compute; the app's
  wide layout pick is left out, as the desktop picks its layouts its own way), Lua scripts (see Mods below), then Reset to defaults.
  They're kept by the ROM's
  RetroAchievements hash, so they survive the file being moved or renamed and every copy of the game shares them (by path for a ROM
  rc_hash refuses). The app's microphone source is listed as "Coming later" (phase 6), and its Motion Paks are
  left out until the desktop reads a controller's gyro. Changes are stored at once and apply the next time the game starts, from the
  library or the command line. The command line beats them: `--rom-config` for the run, then `--console`, `--gba` and the `--wide` flags.
  `--open library/settings` opens the first game's, `--open library/settings/mods` scrolled to its Lua scripts.
- **Pause menu** (the Pause binding: Esc, Guide, or Select + Start held; over the last frame, dimmed): Resume, Save state, Load state,
  Detached screens, Swap screens, Layout (the list of layouts, the one in use marked; a pick is stored where that one came from: the
  game's own layout, the run's `--layout`, or the global one, and a line over the list says which), Edit layout (the [layout
  editor](#layout-editor) on the layout in use; "New layout from this one" for a built-in one), Mods (while the game runs
  [Lua scripts](#lua-scripts)), Settings, Reset, Quit to library, Quit.
- **Mods** (the app's Mods tab and its pause menu dialogs, `src/ui/GameSettingsScreen.cpp`, `src/ui/ModsScreen.cpp`, the shared option
  controls in `src/ui/LuaOptionControls.cpp`): a game's settings have a Lua scripts section after Widescreen: Script folder (the Windows
  folder picker; another folder starts the script list over, the same one keeps the switches), Remove folder, a row to pick the folder
  again when it can't be read, then each `.lua` file at the folder's top with its description (and how many option lines were skipped)
  and its switch. Under a switched-on script with options are its options: a switch, a slider (Left / Right move a step, the mouse drags
  it), a choice (Left / Right go through the values, confirm opens the list) or a layout ("Don't change" or one of the layouts, from a
  list), under the header's section headings. A script that saved data has "Saved data: N KB", which clears it once asked. The list is
  brought in step with the folder when the screen opens, and the changes apply when the game next starts. In the pause menu, Mods lists
  the session's scripts with their description or why they're off (an error, switched off, or why the file couldn't be read, which can't
  be switched on) and a switch that stops or starts one for this session only; Options… opens a script's options, and Save and restart
  saves them to the game's settings and restarts it with them. `--open pause/mods` and `--open pause/mods/options/ID` (a script's id,
  from 0 in the list's order) open them over a running game.
- **Save state / Load state**: the app's nine slots next to the ROM (`<rom>.ml0`, the quick slot, to
  `.ml8`, so states move between phone and PC), saved and loaded through `MelonInstance` on the
  emulator thread. Loading a state takes its save into memory only (`SaveManager::SyncFromState`), so
  the `.sav` on disk isn't touched until the game saves again. Each slot shows a screenshot (a 256x384
  PNG, top over bottom, as the app's), kept in the profile's `ss_screenshots` folder like the app keeps
  them in its own files; they don't travel with the states. The screenshot is read from the frame the
  game is paused on, since the app's `ScreenshotRenderer` only takes one as the next frame runs. Saving over a used slot asks
  first, and X (Delete) on a used slot deletes it, once asked, to the recycle bin with its screenshot.
- **Settings**: seven tabs (L / R): Video (renderer, internal resolution, the renderer settings, the screen filter in the app's list and
  order, smooth gradients, DS screen colors, screen shadow, the app's Frame pacing section: VSync, Force 60 Hz, Triple buffering, greyed
  out while VSync is off, and Frame interpolation, greyed out on Software; then JIT), Display (screens together or detached, the global layout's list, swap, each detached
  screen's fit, the bottom window's title bar and on-top, fullscreen mode, theme), Emulation (console, custom BIOS and its folders through the Windows folder picker, boot screen, fast-forward
  speed), Audio (on/off, volume, latency, mute while fast forwarding), Controls (the input setup, rumble) and Library (the ROM folders:
  A changes one through the folder picker, X removes it, then Add a ROM folder and Rescan the library) and Achievements (the
  [RetroAchievements](#retroachievements) account, hardcore, rich presence and the indicators). A change is saved at
  once and applied to a running game where the core allows it; the rows that wait for the next game say so, and a toast says it
  when a game runs. `--open settings/audio` opens a tab.
- **Buttons and hotkeys** (Settings > Controls, `--open input`): one device at a time (L / R: the keyboard, the controllers plugged
  in, the ones `input.json` knows), each DS button and hotkey with a primary and an alternate binding. A waits for the next input of
  that device for 5 s (several held together make a combo, taken when one is let go; Esc or B on the other kind of device cancels),
  X clears, and the top rows reset the device to its defaults (asked twice) and set a controller's face layout.
- **On-screen keyboard**: a grid for text fields with a controller alone (the physical keyboard types
  too); `--open keyboard` shows a test field.

### UI scripts

`--ui-script F` drives the menus from a file, one step per line (blank lines and `#` comments skipped):

| Step | |
|---|---|
| `up`, `down`, `left`, `right`, `confirm`, `back`, `tab-next`, `tab-prev`, `menu`, `clear` | the menus' input, as a controller sends it (`menu` = Start, `clear` = X) |
| `text STRING` | typed into the text field being edited |
| `key NAME` | a key pressed and released, as typed (`key escape`, `key return`, `key f9`) |
| `pad NAME` | a controller button pressed and released, as SDL names it (`pad start`, `pad guide`, `pad b`); with `--virtual-pad`, on that pad |
| `pad-down NAME`, `pad-up NAME`, `key-down NAME`, `key-up NAME` | a button or key held over the next steps, or let go (combos, holds); `key-repeat NAME` sends a repeated KEYDOWN, as a held key does |
| `mouse-down X Y`, `mouse-up X Y` | the pointer moved to X,Y of the main window and the left button pressed there or let go (a `wait` between the two holds it: a long press) |
| `mouse-move X Y` | the pointer moved to X,Y of the main window, the left button still held after a `mouse-down` (a drag: several of them, then `mouse-up`) |
| `wheel N` | the mouse wheel turned N notches where the pointer is (positive: away from you) |
| `axis NAME VALUE` | a stick or trigger of the `--virtual-pad` (`axis rightx 20000`, `axis righttrigger 32767`) |
| `wait N` | N passes of the frame loop (UI frames while a menu is up) |
| `sleep MS` | MS milliseconds of real time, the game running on unless it's held |
| `frame N` | the game run to its frame N and held there (paused before frame N runs) |
| `shot F.bmp` | the window as drawn now, menus included (detached: `F_top.bmp`, `F_bottom.bmp`) |
| `screenshot F.bmp` | the game's last frame at the internal resolution |
| `wait-scan` | until the library's scan, and a zip or 7z being unpacked to play, are done |
| `wait-sync` | until the metadata sync has nothing to do (while a game runs, it waits for the game) and the art it published is drawn |
| `quit` | the end of the run (the run also ends after the last step) |

It starts on the library, or once the game's first frame is shown. Each step gets a press and a
release, two passes of the loop. `--window-shot` is taken when the script ends the run. With a ROM,
point `--sav` at a copy and `--state-dir` at a test folder, so slot saves never touch the real ones:

    # save to slot 3 at frame 1100, load it again at frame 1400
    frame 1100
    key escape
    down
    confirm
    right
    right
    down
    confirm
    frame 1400
    pad start
    down
    down
    confirm
    ...

### Game library

The home screen (`src/ui/LibraryScreen.cpp`, the app's launcher from `docs/plan-launcher.md`): the games in the ROM folders as a
**List** (banner icon, title, developer and file name, when it was last played), a **Grid** (9:10 cards with the banner icon on a card
tinted with its colors, the title on two lines, region and developer tags) or a **Mosaic**, cycled with L / R or the List / Grid / Mosaic
buttons (`rom_list_view_mode`: `list`, `grid` or `mosaic`, the app's values). Above them: Sort (Title A-Z and Z-A, Recently played and
Least recently played, as the app sorts), Filter (All, Played, Not played; not saved, as in the app), Search (the title and the file
name, typed on the on-screen keyboard; X clears it) and a menu (Open ROM, ROM folders, Rescan the library, Settings, Quit), which Start
or Guide opens too. The D-pad moves between games with the focus ring, up from the first row reaches the controls, left and right stop
at the edges, and the view scrolls with the focus. A press on a game opens its details when it's let go; held for half a second (the
mouse too) it opens the game's settings instead. The game the focus was on (`desktop_library_focus`, its path) and the view are kept
for the next run. Every view draws only the rows on screen (`ImGuiListClipper`) and makes each icon's texture the first time it's
drawn, so a library of hundreds of games scrolls as one of six. A game without a banner title shows its file name and an italic "No
metadata"; one with a display name of its own (its game settings) shows that. An empty library says why: no folders yet (Add a ROM
folder, Open ROM), nothing found in them (Add a ROM folder, Rescan), or nothing matching the search or filter (Show all games).

The **Mosaic** (`src/ui/MosaicLayout.cpp`, a port of the app's `MosaicLayout.kt`) packs square-ish cells (at least 150 wide and 150
tall at 720p, so seven columns there, never fewer than four) like CSS's dense grid, under a label for the order ("A TO Z", "RECENTLY
PLAYED"). The two most recently played games lead as 2x2 featured tiles whatever the sort, with a Continue or Recent label, when they
were played and a menu button for the game's settings; the first one also has a Continue pill that starts it at once. Down on a
featured tile goes into its pill (or menu button), up comes back out, and left and right move between the two. A game with title-screen
art on disk (`LibraryEntry::HasTitleArt`) gets a 2x1 tile if its RetroAchievements hash, hashed as Kotlin's `String.hashCode`, is a
multiple of six, so the same games are wide on the phone and the PC and a filter or sort doesn't reshuffle them (`--pretend-title-art`
and `--pretend-wide-tiles N` widen the choice for tests). A tile with art has it filling the tile, cut to fit, with the title on a scrim
(a wide tile shows the title screen, its top screen when the image has both); one without shows the banner icon on its tinted card
with the title under it. The packing is redone when the tiles' sizes or the number of columns change (art arriving that changes no
tile's size moves nothing), and the clipper draws the bands (rows no tile crosses) that are on screen.

**Scanning** (`src/Library.cpp`) runs on a worker thread when the library is first shown (not for a game started from the command
line), when the folders change, and on Rescan. It walks the folders and their subfolders for `.nds`, `.dsi`, `.zip` and `.7z` files,
and reads each new or changed one (its size or last write time differs) as the app's ROM processors do (`src/RomFile.cpp`): the
header's game code, region and DSiWare flag (a header too short or ARM9/ARM7 code over 0x3BFE00 bytes is not a ROM), the banner's
title in Windows' display language with English to fall back on (the app reads English only; `MELONADE_BANNER_LANGUAGE=0`-`7` picks
one for a test), its developer line, its icon (the shared `RomIconBuilder`; one of a single color counts as none) and the
RetroAchievements hash (rcheevos' `rc_hash` Nintendo DS method, the one the app's `RomProcessor` copies). An archive's ROM is the first
`.nds`, `.dsi` or `.ids` file in it; a zip is only decompressed as far as those reads go, a 7z is decoded whole (the LZMA SDK decodes
whole blocks). Unchanged files aren't opened again, files that are gone drop out (unless their folder isn't there at all, a drive
unplugged), and online-only files (OneDrive's cloud files) are listed with no metadata instead of being downloaded, then read once
they're on the disk. A file that can't be read (a damaged archive, one too big for memory, a locked file) is listed without details
and read again at the next scan; an archive whose ROM claims more than 1 GB isn't decompressed at all. While `--rom-folder` sets the
folders for a run, the saved folders' rows stay in the database, only hidden. A zip's names without the UTF-8 flag are read as code page
437, and a file whose name UTF-8 can't hold (a lone surrogate) is skipped. The header shows the progress ("Scanning 12 of 40"). Quitting
stops a scan or an unpack at the next block it reads, a 7z decode included. Japanese, Korean and Chinese titles draw with Windows' own
fonts, merged into Roboto.

**library.db** (SQLite, in the profile folder, so a hidden run's is temporary) holds a `roms` table (path, the archive's entry, the
file's size and time, what was read, the icon as 32x32 RGBA, the whole ROM's `crc32`/`md5`/`sha1`, which the metadata sync fills), a
`play_history` table (last played, by path, so it outlives rescans and covers games started from the command line) and, since schema
version 2, a `rom_config` table: each game's own settings by its `game` key, the ROM's RetroAchievements hash (or its path when rc_hash
refuses it), one row per field that differs from the default under the app's `RomConfigDto` names and values (`runtimeConsoleType` =
`DS`/`DSi`, `customName`, `gbaSlotConfig.type` = `GbaRom`/`RumblePak`/`MemoryExpansion`, `gbaSlotConfig.gbaRomPath`, `layoutId`, and its
`mods` widescreen fields: `mods.wideViewWidth`, `mods.wideCamera`, `mods.wideCameraMaxWidth`, `mods.wideCameraReturnToCenter`,
`mods.wideCameraZoom`, `mods.wideCameraZoomOnText`, numbers and `true`/`false` as text, a value that doesn't read counting as the default;
rows with other keys are left alone). The widescreen fields needed no new schema version. A game booted from outside the library is read for its hash before it boots.
Schema version 3 adds the metadata sync's tables (see below). The version is `PRAGMA user_version`; a new version is a new entry in
`LibraryDb.cpp`'s migrations, run once when the file opens, so an older `library.db` gets the new tables the first time this build opens it.

**Playing** a game from the library, the Open ROM dialog or the command line records when it was played, and applies its game
settings (the console and the GBA slot; the log says `game settings: ... (by <hash>); boots as DS (<why>)`). A zip or 7z is unpacked into
the profile's `rom-cache` folder first (on the worker, so the menus keep drawing; the command line's on the spot), named for the
archive, its entry, size and time so a changed archive is unpacked again; the cache keeps the last three. The save and the slots go
next to the archive, as for a plain ROM.

### Metadata and art

The library's details and art (`src/MetadataSync.cpp`) come from RetroAchievements as the app gets them (`RomMetadataSyncWorker`,
`RomMetadataSyncPlanner`, `docs/plan-launcher.md` sections 2 and 3), with the libretro thumbnails as the fallback that needs no
account. A sync runs on a worker thread after each library scan, when a Web API key is saved, on Refresh metadata and with `--sync-now`,
never while a game runs: a game starting stops it (its requests are cancelled, a key test's too) and the library coming back asks for it
again. A scan that finishes while a sync runs, or while one waits to try again, leaves it as it is (the app's KEEP). Removing the key
stops only the RetroAchievements part of a running sync, and turning the libretro thumbnails off only theirs. In order:

1. **ROM hashes**: each ROM's CRC32, MD5 and SHA1, once per file (one pass over the decompressed ROM; online-only files are skipped),
   into `roms`.
2. **Hash library**: RetroAchievements' connect API `hashlibrary` for DS (18) and DSi (78), replaced at most once a day, needs no key.
   It says which game id each ROM's RetroAchievements hash is, and which hashes RetroAchievements doesn't know.
3. **RetroAchievements**, with a Web API key: `API_GetGame` once per distinct game for the life of the install (rows with
   `fetch_status` 0 ok or 1 not found aren't asked again; 2 failed is retried every sync), half a second apart, in batches of 20 with the
   art after each batch: box art, else the title screen, else the icon, plus the title screen for the mosaic's wide tiles, from
   `media.retroachievements.org`, two downloads at a time in random order. The app's rules: a 429 stops the run and it tries again 15
   minutes later (then 30, 60, ...; five runs in all, as the app's `MAX_RUN_ATTEMPTS`), counting only while no game runs; a 5xx, a 404, a redirect, no connection or an answer that isn't game data marks that game
   failed and stops the same way; another 4xx or a malformed answer marks the game failed and goes on; 401/403 (the key) stops for good.
   Three "not found" in a row trigger one control call for game 1: an answer means they stand, anything else counts them as failed and
   stops. An image that fails for good (404, too large, not an image) has its path cleared, which moves the game to its next kind; three
   image failures in a row (or a 429) stop the art for the run, so a blocked or broken media host can't clear the library's paths.
4. **libretro thumbnails** (Settings > Library, on by default), for games RetroAchievements has no box art or title screen for: the
   No-Intro DS DAT from libretro-database (downloaded the first sync, kept in the profile's `libretro` folder, again after Refresh
   metadata once it's two weeks old), each ROM's name by its CRC32, else by its game code (a trimmed ROM's CRC32 never matches the
   full-size dump) with its region's and the retail release preferred, then `Named_Boxarts/<name>.png` and `Named_Titles/<name>.png` with
   each of ``&*/:`<>?\|"`` in the name made `_`. They come from the libretro-thumbnails repository on GitHub
   (`raw.githubusercontent.com/libretro-thumbnails/Nintendo_-_Nintendo_DS/master`): `thumbnails.libretro.com` answered 404 for the DS
   folder on 2026-11-21. Many games have no title screen there, so a missing image doesn't count as a failure; it's remembered
   (`libretro_art`, until a refresh two weeks later) only once an image of the same run was saved, and ten missing in a row with none
   saved stop the run, so a blanket 404 can't mark the whole library. Three other failures in a row, or a 429, stop it as above.

Art goes in `<profile>\media\ra\<game id>\<box|title|icon>.png` and `<profile>\media\libretro\<name> ~<hash>\<box|title>.png`, and
stays until Clear downloaded art. The libretro folder is the thumbnail's name made safe for Windows (control characters, leading spaces,
trailing dots and spaces dropped, so `.` and `..` have none and are skipped; a reserved device name such as `CON` or `COM1.txt` gets a
`_` in front; at most 120 bytes) with the name's hash after it, so no two names share one, and the final path is checked to be in
`media\libretro`. An image over 4096 pixels a side or 4 megapixels in all doesn't count as an image (its size is read before it's
decoded). WebP, which RetroAchievements allows and stb_image can't read, is decoded with Windows' WIC when Windows has a WebP decoder
(Windows 11, and 10 with the WebP Image Extensions); without one, a WebP is skipped without counting as a failure or clearing its path.
Requests have a two-minute deadline in all (ten for the DAT), so a server sending a byte at a time can't hold the sync. The menus key each image's texture to the file's save stamp, so art replaced on disk (a game whose image changed, or art cleared and
downloaded again) shows the new image at once. A tile prefers RetroAchievements' box art, then its title screen, then libretro's box art and title screen,
and the RetroAchievements icon last. The menus read images with stb_image on a worker thread, shrunk to at most 512 pixels a side, and
make their textures as they're first drawn (the ones not drawn for a while go once there are more than 160). The game's title falls
back on RetroAchievements' when the banner has none, as the app's `displayTitle`.

The **details screen** lists RetroAchievements' publisher, developer, genre and release date (by its granularity: "Aug 22, 2005", "Nov
2005" or "2007"), and two credit lines: where the details came from, as the app's sheet tells them apart ("Metadata from
RetroAchievements · cached 3 days ago", "· due for a refresh", "Not found on RetroAchievements · checked today", "No metadata from
RetroAchievements yet · last tried today", "Hash not found on RetroAchievements", "Can't be looked up on RetroAchievements", "No
RetroAchievements Web API key set", "RetroAchievements metadata not downloaded yet"), and where the art came from with the credits.

**Settings > Library** has the RetroAchievements Web API key (from retroachievements.org, under Settings; typed on the on-screen keyboard
as dots, or pasted with Ctrl+V; X removes it), stored in `settings.json`'s `desktop_ra_web_api_key` encrypted with Windows' DPAPI for
the Windows user, so the file alone gives it to no one; Test the key (one `API_GetGame` call for game 1); Use libretro thumbnails
(`desktop_libretro_thumbnails`); Refresh metadata (rows fetched over two weeks ago, or whose image failed, fetched again, and libretro
images found missing that long ago asked for again); Clear downloaded art (the sync stops and the media folder is deleted; the next
sync downloads the art again with no API calls); and a status line ("Art: 5 of 7 games, last synced Nov 21, 01:01 AM", and what it's
doing). Requests carry the User-Agent `melonadeDS-desktop/<version>` and nothing about the user; the key is never logged.

### RetroAchievements

The achievements while playing (`src/achievements/`) run on rcheevos' `rc_client` (the app's vendored rcheevos, 12.3 by its `rc_version.h`), not on the
app's `RetroAchievementsManager` and its `rc_runtime`, which stays empty on the desktop. `rc_client` loads a game's achievements,
leaderboards and rich presence by its RetroAchievements hash (the library's, `rc_hash`'s DS method), runs them each frame and sends
the unlocks, scores and pings itself. It needs rcheevos' server API (`src/rapi`), which the app's `rcheevos` target leaves out: the
desktop builds it as `rcheevos-rapi` (`desktop/CMakeLists.txt`). Settings > Achievements has the login and the settings; the running
game shows popups and indicators and the pause menu has the achievement list (all below). The events are also printed (`ra: ...` lines on stdout, a tracker's every change left out) and `rc_client`'s own log goes to the log at
INFO (`ra: ...` on stderr).

`Achievements` (`src/achievements/Achievements.h`, which documents its API and threads) owns the one client:

- **Server calls** go to a queue served by two worker threads with their own HTTP client (`Http.h`, POST to `dorequest.php` with a
  form body), apart from the metadata sync's, which a game starting cancels. Every request's callback runs once, also when the network
  fails (as `rc_client`'s retryable error, so an unlock is retried and the disconnected and reconnected events come) and at exit, where
  the requests in flight get two seconds before they're cancelled. The User-Agent is `melonadeDS-desktop/<version>` with `rc_client`'s
  clause (`Achievements::USER_AGENT_PRODUCT`). Only the request's `r=` value is ever logged: the bodies hold the token or the password.
- **The login**: with a password (its token is saved as `desktop_ra_token`, DPAPI-encrypted like the Web API key, and the name as
  `ra_username`), and with the saved token at the start. An expired or refused token logs out, keeps the name and forgets the token; a
  logout forgets it and unloads the game.
- **A session per game**: started as the game boots. Hardcore is decided then and stays for the session: logged in (or logging in) at
  its start, and `ra_hardcore_enabled` (off by default) or `--ra-hardcore`. A login made while a game runs loads it in softcore.
  Unofficial achievements, encore and spectator mode are off. `rc_client` keeps leaderboards off in softcore by itself (this copy has no
  switch for it: `allow_leaderboards_in_softcore` is never set). With `ra_rich_presence` off (on by default), a softcore session's
  pings leave out the rich presence (the `m=` field); hardcore always sends it.
- **The emulator thread** runs `rc_client_do_frame` after each frame and `rc_client_idle` every 200 ms while the game is paused
  (`EmulatorThread`'s `OnIdle`, a timed wait in its pause that changes nothing once it resumes); those are the only places `rc_client`
  reads the console (background reads are off): main RAM at `0x00xxxxxx` and the ARM9's DTCM at `0x01xxxxxx`, wrapped byte by byte as
  the app's `PeekMemory` reads them, nothing else.
- **Savestates** keep `rc_client`'s progress in the app's `RCHV` section, same format (`RetroAchievementsManager::SetProgressHandler`):
  a state from the app mostly carries over, a state without the section or with progress that doesn't fit resets it, and a reset
  (Ctrl+R) resets it too.

**Hardcore rules**, as the app's `EmulatorSession`. Whether a game is hardcore is decided as it boots
(`Achievements::WouldStartHardcore`, the rule `BeginSession` uses a moment later; a token login that fails in between leaves the game
softcore with the scripts still off). While the session is hardcore (`Achievements::IsHardcoreSession`: hardcore at its start, and not
logged out or with a failed login since):

- **No state loads**: the pause menu has no Load state, the states screen stays on its Save tab (switching to Load toasts "Loading
  states is off in hardcore mode"), the quick-load hotkey toasts the same, `Host::LoadSlot` refuses, `--open pause/load` opens the
  pause menu alone, and the command line's `--state` and `--at N:state` are skipped with `ra: --state ignored in hardcore mode` (and
  `ra: --at N:state ignored ...`) on stderr. Saving states, fast forward and the WideMelon camera stay.
- **No Lua**: no script starts (the session gets an empty launch), `--lua-script` is skipped with `ra: --lua-script ignored in hardcore
  mode`, the pause menu has no Mods, and a game's settings show "Lua scripts are off while hardcore mode is on." over their script rows,
  disabled (options left out) whenever a game started now would be hardcore.
- **Stopping with unlocks still unsent** (`HasPendingUnlocks`, between `rc_client`'s disconnected and reconnected events), in any
  session: Quit to library, Quit melonadeDS and closing the window ask "Some unlocks haven't reached RetroAchievements yet." with Keep
  playing (focused) and Stop anyway. A hidden run, which can't show the question, quits without asking on a window close.

**Settings > Achievements** (`--open settings/achievements`): the account ("Not logged in", "Your RetroAchievements login expired.", or
"Logged in as NAME" with the hardcore and softcore points, and Log out, asked first), then Hardcore mode (`ra_hardcore_enabled`, off),
Rich presence (`ra_rich_presence`, on; shown on and disabled while hardcore is on, by the switch or `--ra-hardcore on`), and the
Challenge, Progress and Leaderboard indicators (`ra_active_challenge_indicators`, `ra_progress_indicators`, `ra_leaderboard_indicators`,
all on; each hides its indicators at once). Hardcore and rich presence apply when a game starts; changed while one runs, a toast says to
restart it. Log in opens a panel over it (`--open settings/achievements/login`): Username and Password (the on-screen keyboard, the
password as dots), then Log in once both are filled; a failure toasts `rc_client`'s message and stays, a success toasts and goes back.
The password is cleared once it's sent and never printed. With `--no-ra` the tab says RetroAchievements is off for the run and nothing
else. The Web API key stays on the Library tab.

**Popups** (`src/ui/RaOverlay.cpp`, the app's `AchievementUpdatesUi`) come at the top center of the main window, queued and one at a
time, 5.5 seconds each with a 150 ms fade in and out: a card (at most 420 wide, 16 less than the window on each side) with an image on
the left, a small label, a title and a line or two of text. An unlock ("Achievement unlocked", the title without a trailing `[m]`, the
description, the badge); the game loaded ("Achievements loaded", " · Hardcore" in hardcore, "Unlocked: X/Y", the game's icon), "This
game has no achievements", "Failed to load achievements"; "RetroAchievements login expired"; a game or set completed ("Mastered" in
hardcore, "Completed" in softcore, with the player's name); a leaderboard score sent ("<score> • Rank N of M" once the server's rank
comes, or "Submitted: <score>" when none comes within 3 seconds) or failed ("Attempt failed"); "Can't reach RetroAchievements" and
"RetroAchievements is back" (`rc_client`'s disconnected and reconnected events; both dropped when it's back before "Can't reach" was
shown) and a server error's message. Each is printed as `ui:
ra popup "LABEL" "TITLE"` when it's queued.

**Indicators** stack at the top left (8 from the edges, 6 apart, at most 260 wide) for as long as `rc_client` shows them: a challenge
(the badge and the achievement's title, while it can be earned; Challenge indicators), the progress of one achievement at a time
(its badge and "12/50"; Progress indicators), and each leaderboard's tracker (a timer and its value; Leaderboard trackers), plus
"Leaderboard attempt started" with the leaderboard's title for 3 seconds when one starts (also Leaderboard trackers). The switches
apply at once. Where the column would overlap the popup (a narrow window), it starts 8 under the popup, moving with its fade. A game
that stops takes its indicators and the popups still waiting with it.

Both draw over the game without taking any input, also under the pause menu and its dimming, in the main window only when the screens
are detached, and in `--window-shot` and the `shot` script step but never in the game's own frame (`--screenshot`, `--at F:shot`, the
`screenshot` step, F12). While a popup is up the window is drawn every pass, as with a toast; an indicator alone is drawn with each frame
the game presents. Nothing is allocated between events: the text is fitted once per popup and scale and kept.

**The achievement list** (`src/ui/AchievementsScreen.cpp`, the app's `AchievementList`; Achievements in the pause menu, with a trophy,
while the session has a loaded game with achievements; `--open pause/achievements`): the game's icon, title, "X of Y unlocked · P of Q
points" for the whole game and a Hardcore or Softcore chip on top; a tab per set when the game has more than one (core first, L / R);
then the set's achievements in `rc_client`'s progress grouping, a section each in this order, empty ones left out: Not sent yet, Active
challenges, Recently unlocked, Almost there, Locked, Unlocked, Unsupported. A row has the badge (the locked one while it's locked), the
title with a Missable chip, two lines of description, a locked one's progress bar and measured value, and the points. It's virtualized
per section and moves with the controller, keyboard and mouse like the library's list. Confirm opens
`https://retroachievements.org/achievement/<id>` in the default browser (in exclusive fullscreen a toast says to leave it first; a hidden
run only prints `ui: open URL`). It's copied out of `rc_client`'s lists when it opens and again on an unlock, a reset or a state load,
closes by itself on a logout or when the session ends, and Back returns to the pause menu.

**Badges** (`src/achievements/BadgeCache.h`) are kept by URL in `<profile>\media\ra\badges\<the URL's file name>` (letters, digits, `-`,
`_` and `.` only, an image's extension, at most 100 bytes); the game's icon is the library's `media\ra\<game id>\icon.png` when the sync
saved one. They're looked for and downloaded on two threads of their own (their own HTTP client, so two downloads at most), never on the
UI or emulator thread, checked as images before they're saved, and a URL that fails isn't tried again in the run. Until one's there a
trophy on a grey square stands in. Each is printed once: `ra: badge NAME downloaded`, `... from the cache`, or why it failed. Clear
downloaded art (Settings > Library) deletes them with the rest of the media folder, and once it's gone the cache forgets everything
(`MetadataSync::OnArtCleared`; a download still in flight saves nothing), so they're downloaded again.

The flags, all for the run only: `--no-ra` (no client at all, an Achievements tab with nothing on it), `--ra-hardcore on|off` (over the
Hardcore switch for every game of the run; the tab says so under the switch, which then changes only the stored setting), `--ra-host
URL` (`rc_client_set_host`, a test server) and `--ra-user NAME --ra-token TOKEN` (logged in with that token, never saved; the tab shows
it logged in, and Log out leaves the saved login alone). `--ra-hardcore on` without a login is softcore: hardcore needs a login at the
game's start.

**The fake server**, `tools/fake-ra-server.py` (Python's standard library; its header lists what it answers), stands in for
retroachievements.org: every hash is "Fake Game", with A1 unlocking 300 frames after its achievements start, A2 never, A3 with a
measured progress, a leaderboard that starts 60 frames in and submits 600 frames in, and a constant rich presence line. `--log FILE`
writes a JSON line per request (the password and token redacted, the `h` hardcore flag), `--fail-awards N` answers the first N
unlocks with HTTP 503, `--delay-ms MS [--delay-api r1,r2]` holds replies, and `--scenario full` adds a challenge achievement, a
masterable core set and a bonus subset (its header has the frames). `tools/ra-late-award-server.py` holds a mastering unlock's reply,
for the stop-before-the-reply case. From PowerShell:

    python -I tools\fake-ra-server.py --port 8765 --log ra.jsonl
    & .\build-desktop\melonade-desktop.exe --hidden --frames 900 --ra-host http://127.0.0.1:8765 --ra-user test --ra-token t0k3n `
        --ra-hardcore on "game.nds" 2>&1 | Out-File out.txt

A1's unlock is printed as `ra: achievement triggered 101 at frame 300: ...`. The first ping comes 30 seconds after the game loads (then
every two minutes), so a run that should show one needs about 2000 frames. The token `expired` gets the expired answer, the password
`wrong` the refused one.

### Input

Every DS button and hotkey has a primary and an alternate binding per device, like the app's `InputConfig`: the keyboard has one
profile, each controller model (its SDL GUID) one of its own, made from the defaults the first time it's plugged in. A binding is a key,
a controller button, a stick or trigger pushed one way, or a combo of up to three of them. Controller combos fire once all their parts
were held for half a second, so a game's own combos (Select + Start, Pokemon's L + R + Start + Select reset) still reach it; keyboard
combos fire at once. While a combo is on, its parts don't reach the game. They live in `input.json` in the profile folder, with the app's
`Input` names (`A`, `START`, `PAUSE`, `FAST_FORWARD_HOLD`, `QUICK_SAVE`, ...) and the desktop's own (`TOUCH_TAP`, `DETACH_SCREENS`,
`SCREENSHOT`, `FULLSCREEN`); `Input.cpp` has the default tables.

Controllers are SDL GameControllers, with the mappings in `gamecontrollerdb.txt` next to the exe (and one in the profile folder, if
there is one, on top), opened as they're plugged in. Their face buttons are read by position, and each pad's face layout says where
the DS's A is: Nintendo (east = A, south = B, north = X, west = Y; the default for Switch pads) or positional (south = A, east = B, west =
X, north = Y, as an Xbox pad's labels say; the default for Xbox, PlayStation and other pads). The menus follow it too. Every joystick SDL sees is logged
(`joystick N:` with its name, GUID, USB ids and whether it's a game controller, after a `joystick hints:` line), and one SDL
has no mapping for gets a toast ("... has no controller mapping"), since it can't be bound. The input setup opens on the page of
the device used last.

| | Keyboard | Controller |
|---|---|---|
| D-pad, A, B, X, Y, L, R | arrows, X, Z, S, A, Q, W | D-pad (or the left stick), the face buttons by the layout, LB, RB |
| Start, Select | Enter, Right Shift (or Backspace) | Start, Back |
| Tap the touch screen | (the mouse) | right trigger (or the right stick's click) |
| Pause menu | Esc | Guide, or Select + Start held |
| Fast forward hold / on-off | Tab / \` | left trigger / none |
| Quick save / load (slot 0) | Ctrl+S / Ctrl+L | Select + RB held / Select + LB held |
| Swap screens | F1 | the left stick's click |
| Detach screens, screenshot, fullscreen | F9, F12, F11 (or Alt+Enter) | none |
| Rewind | (comes later; it shows a toast) | |
| Wide camera zoom (`CAMERA_ZOOM`) | none | none (the right stick's click switches the stick, below) |

The right stick moves a touch cursor over the bottom screen, drawn in whichever window shows it, and the Touch binding taps where it
is; it stays a few seconds after it stops. A pad whose profile binds the right stick to something else doesn't move it. While the
[WideMelon camera](#widemelon-camera) is on, the right stick pans the camera instead, and its click (R3) switches it between the camera
and the touch cursor with a toast ("Right stick: camera", "Right stick: touch cursor"); each game starts on the camera. The click goes
to nothing else then, so the Touch binding's alternate (R3) doesn't tap meanwhile; the right trigger still does. Rumble (a game
with the Rumble Pak in the GBA slot) goes to the pad that played last, through `SDL_GameControllerRumble`; `desktop_rumble` turns it off.

### WideMelon camera

The app's WideMelon camera (`docs/plan-widemelon.md`; `src/camera/`, ports of `WideCamera.kt`, `WideCameraController.kt`,
`LuaWideCameraRequests.kt` and `WidescreenLaunch.kt`), wired as the app's `EmulatorActivity`, `EmulatorViewModel` and
`FrameRenderCoordinator` wire it. A game's widescreen settings (Game settings, or the `--wide` flags) are resolved when it boots
(`ResolveWidescreenLaunch`; the software renderer is never wide): the width it's shown at, and with the camera on its widest view. The
core renders only as wide as the player's zoom needs, at the next zoom step (`GetRenderWidth`), with margin rows above and below so the
widest window fills the screen (`GetRenderMargin`); a zoom-out asks for a wider frame at once and a zoom-in for a narrower one once it has
eased in, through `MelonInstance::setWideView`, which takes it before the next frame (a `wide camera: render zoom` line on stdout each
time). The camera moves once per presented frame on the UI thread (`WideCameraController::OnFrame`, with the frame's top screen wing
lines and the known Pokemon games' scene from `MelonInstance::pollGameScene`), and its window is only where the top screen's quad reads
from: the filters and the Lua passes run over the whole frame, and the quads are filled again only when the window moves. Every layout
shows it: the app's layouts through `GetScreensDrawing`, the desktop's own arrangements and a detached window's fit shaped for the shown
width at 192 rows, whatever width the core renders at. Touch on the bottom screen goes through the drawn native rect as before, also
when a layout swaps it into the wide rect (the camera stays at 1x then). The window goes to the scripts' `melon.wide.camera()`
(`updateWideCamera`), and the scripts' `melon.wide` requests come in through `DesktopEventMessenger` ([Lua scripts](#lua-scripts)). As in the app they do
nothing while the camera is off (no `--wide-camera on` or game setting), and the camera eases to them in wall-clock time, so a short
unthrottled run shows only part of the move, and only `--window-shot` shows the camera's window (`--screenshot` is the whole frame).

Input, while it's on and no menu is over the game: the right stick pans (see [Input](#input) for R3), the D-pad and the left stick count
as the player moving (Return to center when moving), the Wide camera zoom hotkey steps out a quarter at a time to the widest view and
back to 1x, and the step it picks is remembered in the game's settings (`mods.wideCameraZoom`) to start from next time. The mouse on the
top screen's picture drags it (left button) and zooms with the wheel (each notch a pinch of 1.08, away from you in), as a finger does on
the phone; neither is remembered. A menu opening over the game, a pause or the window losing the focus lets go of what was held.

### Lua scripts

A game's Lua mods run as in the app ([MODS.md](../MODS.md) has the rules and the API). The shared `LuaEngine` runs them inside
`MelonInstance`, and `src/lua/LuaSession.cpp` does what the app's `AndroidEmulatorManager` and `EmulatorViewModel` do around it, with the
app's Kotlin side ported in `src/lua/`.

- **Which scripts.** A game's settings keep its script folder (`mods.luaScriptFolder`, a path) and its scripts with their switches and
  option values (`mods.luaScripts`, the app's `RomModsConfigDto` JSON) in `library.db`'s `rom_config`. At each boot the list is brought in
  step with the folder (`LuaScriptFolderSync`: new scripts start off, gone ones are dropped, an unreadable or suddenly empty folder keeps
  the list) and stored if it changed. Then the enabled scripts are read (1 MB each), their headers parsed and their option values
  resolved. The game settings' Lua scripts section links the folder and switches scripts on ([Menus](#menus), Mods); `--lua-script` runs
  scripts for one run. As in the app, a mod can sit in its own subfolder (`pokemon-battle-info/battle_info.lua`): a subfolder `.lua` file
  is a script when its first line is a `-- description:` header, it's known by its path with `/`, and it takes its modules and images
  from its own folder; a listing that isn't whole keeps the known subfolder scripts and says so on stderr (MODS.md, "Script folder and
  the Mods tab").
- **What they get.** The folder's modules and PNGs, within `LuaScriptFolderContent`'s caps (an image's size is read with WIC first, so
  one over 1024 a side or past the 4M pixel budget is never decoded); their saved `melon.storage` from
  `<profile>/lua-data/<game code>/<script>.bin` (homebrew by a hash of the game's settings key); and `melon.state` loads, which the app
  refuses under RetroAchievements hardcore as the app does (where no script runs at all). A script that can't be read is reported as switched off
  with the app's reason, as a toast and on stderr, like a script that stops on an error.
- **Storage.** Snapshots are written on a thread of the session's own whenever native says some are waiting (every 10 s of changes, a
  `flush()`, a pause), and on the spot before the next boot reads them and when the game stops or the app quits.
- **Requests.** Each `melon.screen`, `melon.emu` and `melon.wide` request goes through the app's arbiters (`src/lua/requests/`,
  `src/camera/LuaWideCameraRequests`) on the UI thread: the newest running script wins, a stopped script's requests go away, and the
  session's end puts everything back. The effects go to the presenter, where a `--tilt-shift`, `--bloom` or `--haze`, `--dof`, `--shade`
  or `--sun` given for the run wins over the scripts' effect of that kind. The swap is the windows' swap for the session only
  (`desktop_swap_screens` stays the player's), fast forward is the toggle (a held Tab isn't touched), and a layout goes between `--layout`
  and the game's own ([Layouts and backgrounds](#layouts-and-backgrounds)). The player's own swap, fast forward toggle or layout pick ends
  a script's hold on it, as in the app. `show_controls` has nothing to show here (no touch controls), so it changes nothing. A state a
  script loads is logged (the app resets its achievement indicators there). Events still on their way from a session that ended are
  dropped, so a stopping script can't reach the next game.

### Sound

The game's sound plays through an SDL audio callback, ported from the app's Oboe output: the callback steers the buffered sound
towards a target by nudging the SPU's resampling ratio by up to 0.5% (the app's drift control), primes before it plays, fades in and out
of gaps, and trims what fast forward leaves. Since a PC runs a frame in a few milliseconds and its frames come in bunches when one is
slow, the emulator thread moves each frame's sound into a ring of its own (8192 frames) instead of the callback reading the SPU's
(2048), with targets of 1500, 2000 and 2800 frames (31, 42 and 58 ms) for low, medium and high latency (256, 512 and 1024 frames a
callback). Fast forward is the app's: silent while muted (the default), sped up and pitched up at its speed when it isn't, and silent
when it's unlimited. As in the app, the emulator runs 60 frames a second, a little faster than the DS's 59.83 Hz (paced to the display or
on the timer, see [Frame pacing](#frame-pacing)), so the ratio's base is 60 / 59.83 (the app's `OboeCallback::updateOutputSkew`), times
the speed for fast forward, and the drift control takes up the rest, such as a 59.94 Hz monitor's. `--audio-log` prints the fill, the
filtered fill, the ratio, underruns and overflows once a second.

### Frame pacing

The app's frame pacing (`docs/code-notes.md`), with the same code (`app/src/main/cpp/renderer/FramePacing.cpp`): each game frame starts on
the display's vsync grid and carries the vsync it's due on, so frames reach the screen evenly instead of drifting against the refresh.
`frame_pacing_vsync` turns it on (Settings > Video > VSync, `--vsync`; on by default, as in the app).

- **The vsyncs** come from a thread of their own (`src/VsyncSource.cpp`, the desktop's Choreographer) that waits for each vertical
  blank of the monitor the main window is on (DXGI's `IDXGIOutput::WaitForVBlank`), and picks the monitor again within a few vsyncs when
  the window moves to another one. Its times are on the app's clock (`monotonicNanos()`: MinGW's `CLOCK_MONOTONIC` reads
  QueryPerformanceCounter, as `std::chrono::steady_clock` does). Detached, the second window's monitor isn't followed.
- **The emulator thread** (`src/EmulatorThread.cpp`) does what the app's `emulate()` does: at normal speed, with VSync on and a refresh
  within 0.5% of 60, 120, 180 or 240 Hz, each frame starts on the grid (`VsyncFramePacer`) and is due a frame later, or two with Triple
  buffering (`frame_pacing_buffer`); otherwise, the timer runs it at 60 fps. The first frame after a pause starts at once and pacing locks
  on again after it. Fast forward runs on the timer at its speed, `--unthrottled` as fast as it can.
- **The UI thread** presents once per vsync, as the app's render thread does on each Choreographer callback: the newest frame due on that
  vsync (within half a refresh), waiting for the one being emulated until the next vsync less twice the mean present when it can still be
  due, or the previous frame again. The main window swaps with interval 1, the second window with 0. The frame queue's own wait is a timed
  condition variable, which winpthreads wakes on the system timer's 15.6 ms ticks whatever `timeBeginPeriod` asks, so the desktop waits
  on an event the emulator thread sets after each frame and a high-resolution timer instead (`EmulatorThread::WaitForFrame`). On this PC's
  NVIDIA driver a swap with interval 1 waits for the vblank, which makes the mean present a refresh, so nothing is waited for and each
  pass presents right after its vsync. The menus with no game running (or over a paused one) still draw about 60 times a second: the
  vsyncs closer than that to the last one drawn are left out.
- **Force 60 Hz** (`frame_pacing_lock_60hz`) only does something in exclusive fullscreen: the mode taken is the monitor's resolution at
  the lowest refresh rate that's a multiple of 60 it has (60, then 120, ...), so the frames can lock to it; a monitor with none keeps its
  own mode. Windowed and borderless, the monitor's rate is what it is (a 144 or 165 Hz monitor doesn't lock, and the timer runs the game).
  It's off by default (on in the app): it only helps a 144 or 165 Hz monitor without G-Sync or FreeSync, where 60 fps can't land evenly
  on the refreshes; with variable refresh any rate is smooth.
- **Frame interpolation** (`frame_pacing_smooth_30fps`, `--smooth30`) is the app's in-between 3D scenes for 30 fps games, OpenGL and
  Compute only (`--halfcam N` sets its debug mode).
- Hidden and unthrottled runs never pace: no vsync thread, swap interval 0, as before. With it on, the run's summary has a line such as
  `pacing: 600 frames at normal speed, 100.0% paced, 99.8% locked, divisor 1, refresh 16.6739 ms (59.974 Hz), 0 on the timer; present
  loop on 605 vsyncs, 4 missed`: the frames at normal speed, how many were paced and locked to the grid, the last frame's refreshes per
  frame, the measured refresh, the frames the timer ran with VSync on, and how many vsyncs the UI thread was too busy to present on.

### Screen filters

The screens are drawn the way the app's `DSRenderer` draws them, through ports of its code in `src/render/`: `ScreenRenderer` (the
screen quads, the screen shadow, deband in the screen shader where that's cheaper than the pre-pass, GPU::Comp1x's 1x shader and the
output cap's need; one per window, as the app has one per surface), `VideoFilterPipeline` (the filter's pre-passes in order at their
scale, deband as a pre-pass, the 1x expand pass, the Lua shading, sun shadows, depth of field, haze, bloom, vignette and tilt-shift passes) and `Shader` (the app's `Shader` and `ShaderFactory`). The
filters are the app's twelve (`VideoFiltering`; the settings list leaves out Scanlines as the app's does), with smooth gradients
(deband), the DS screen colors (Pokefan531's color profile) and the screen shadow. Where the screens go, and the background under them, come
from the [layouts](#layouts-and-backgrounds). `--window-shot` shows the filtered screens with their background, `--screenshot` the raw frame
as before.

A Lua script's `melon.draw` drawings (the frame's overlay texture, `FrameQueue::updateOverlay`) go on as `DSRenderer` puts them: each screen,
then its drawings, so a screen drawn over the other covers the other's drawings too. They're never filtered: the app's `OverlayShader`, nearest
and premultiplied (`GL_ONE, GL_ONE_MINUS_SRC_ALPHA`), at the screen's opacity, over the native 256 x 192 of that screen (`ScreenDrawing.overlay`):
with the WideMelon camera that rect in the window, cut to the picture, and for the desktop's own placements and a detached window's fit the
native screen in the middle of the shown one. Each window draws its own screen's. `--screenshot`, the `screenshot` step, F12 and the slots'
pictures blend them over the frame only with `video_lua_drawings_in_state_pictures` on, as the app's save state pictures
(`ScreenshotRenderer`): nearest from the 2x drawings, averaged 2 x 2 at 1x.

The shaders aren't copied by hand. `shaders/` holds what `ShaderProgramSource.kt` and `VideoFilterShaderProvider.kt` give: a `.vert`
and a `.frag` for every shader (the tilt-shift and bloom ones built on each `get()` too), and `shaders.json` with each shader's texture filtering
and the filter table (each filter's screen shader, its pre-passes with their scale and `nativeResolutionOnly`, and whether it can fold
deband in). The build embeds the folder in the exe (`EmbedShaders.cmake` makes `generated/shader_files.inc`). The app's JVM unit test
`DesktopShaderExportTest` writes them, from PowerShell at the repo root:

    .\gradlew.bat :app:testGitHubProdDebugUnitTest "-Pandroid.injected.build.abi=x86_64" "-Pmelonade.exportShaders" --tests "me.magnum.melonds.common.opengl.DesktopShaderExportTest"

and every unit test run without `-Pmelonade.exportShaders` fails when the files here differ from the Kotlin, or one is left over from a
shader that's gone, so they can't drift. After changing a shader or the filter table in the app, export them and commit `shaders/`
with the change. Their license notices (2xBR and HQx are GPL 2 or later, MMPX MIT) are in `licenses/shaders.txt`, which `build.sh`
copies into the release's `licenses/`. The shaders compile on the desktop's GLES 3.2 context as they are (GLSL ES 1.00 and 3.00). The loader adds the app's
defines (`COLOR_CORRECTION`, `DEBAND`) on the line after `#version`, as `ShaderFactory` does, and makes one change of its own
(`ForDesktop` in `src/render/Shader.cpp`): the app's precision block (`#ifdef GL_FRAGMENT_PRECISION_HIGH` highp, else mediump) becomes
plain `precision highp float;`, the branch phones take. NVIDIA's ES driver doesn't define that macro, so without it those shaders ran
at 16-bit mediump there, and 2xBR, whose color compares need highp, drew as no filter at all. Deband folds into the screen shader
whenever the app's would (its `debug.melonade.debandfold` default); the desktop has no switch for it.

### Layouts and backgrounds

The screens are placed by the app's layouts (`src/layout/`, ports of `domain/model/layout`, `impl/dtos/layout`, `DefaultLayoutProvider.kt`,
`UILayoutProvider.kt`, `ScreensDrawing.kt` and `WideTopScreen.kt`) and drawn as `DSRenderer` draws them (`src/render/ScreenRenderer.cpp`):
each screen at its rect with its opacity, the bottom one over the top one when the layout puts it on top, a wide layout's top screen
letterboxed (or a normal layout's grown for WideMelon), the swap putting the DS top screen in the layout's bottom rect, and the layout's
background under them, then the screen shadows. The Lua effects (`--bloom`, `--haze`, `--shade`, `--sun`, `--dof`, `--tilt-shift`) are
pre-passes over the frame's DS top screen half before it's placed, as the app's, so they go wherever that screen goes (the swap, a
detached window, any layout) with its opacity, and never touch the background or the bottom screen; a layout that leaves the top screen out
still runs them. Every layout places the screens for the shown frame, without the sun's guard band (`--sun-guard`), and leaves the band out.

**The list** (Settings > Display > Layout, a game's settings, the pause menu, F2, `--layout`), as the app's: its **Default** layout, built
for each window size (the app's `DefaultLayoutBuilder`: both screens stacked as big as they fit in a window taller than wide, the top screen
at two thirds of the width with the bottom one beside it at the top in a wider one), then the desktop's own four arrangements, **Top over
bottom**, **Side by side**, **Top screen only** and **Bottom screen only** (the test frontend's, placed exactly as before: the screens as big as
they fit at their shape, WideMelon's width and its camera margin rows included, on fractional pixels, with no background; ids are `nameUUIDFromBytes` of
`melonade-desktop-layout:<vertical|horizontal|top|bottom>`, so they keep theirs everywhere, and they're never written to `layouts.json`),
then the custom layouts from `layouts.json` in the profile folder in the file's order (an unnamed one is "Unnamed layout", numbered when there
are several, as the app's `LuaLayoutChoice`). Which one shows: the run's `--layout`, else the game's own (`RomConfig.layoutId`; one that's no
longer in the file falls back; `--rom-config layout=` stands in for it for the run), else the global one (`input_layout_id`), else the Default; a Lua script's layout (`melon.screen.set_layout`) goes
between the run's and the game's, as the app's `LuaLayoutRequests`, until the player picks one (F2, the pause menu, the global layout setting). A fresh profile gets the app's Default, which in the default window
(two screens tall) is the same as Top over bottom; scripted runs that relied on the old default in a window wider than tall (`--window
1280,720`, `--wide`) pass `--layout vertical` to keep it.

**layouts.json** is the app's file (`InternalLayoutsRepository`, `SettingsBackupFormat.LAYOUTS_FILE`, a list of `LayoutConfigurationDto`), so
the one from the phone's settings backup (`app/layouts.json`) can be copied into the profile folder and one written here loads on the phone.
Everything in it is kept, the on-screen buttons the desktop never draws included, and so is any field this build doesn't know: each object
keeps them and writes them back. The desktop writes it the way the app's settings backup has it (keys sorted, floats as Kotlin prints them),
so the two phone files in `perf_logs/2026-11-07-filter2d` come out byte for byte the same through `--export-layouts`. As the app does, an old
layout's top-level `wideAspect` moves into its variants that have screens placed. A layout the app couldn't read either (a required field
missing) is left out of the list and written back as it was; a file that doesn't parse at all is never written over. Reading is capped (1000
layouts, 1000 variants, 256 components, 32 MB, nesting depth 64). The desktop's one addition is a layout's `detached` pair (`{"top": [...],
"bottom": [...]}`, variant entries like `layoutVariants`, each with the window's one screen), which the app's Gson DTOs skip as an unknown
field (checked with the app's own compiled `LayoutConfigurationDto` and Gson 2.14: it reads such a file, and a save on the phone drops the
pair). The [layout editor](#layout-editor) and the list's rename, copy and delete write it, each change at once, through a `.tmp` file that
replaces it in one step; a file that didn't parse is never written over (the editor says so, and saving does nothing).

**Which variant a window gets.** The app keeps a variant per screen size it was edited on and only uses one made for exactly the current
size and orientation, else its default layout. A window can be any size, so the desktop's rule is:

1. variants made for a second display (the phone's external display or dual screens) are left out;
2. one made for exactly the window's drawable size and orientation (landscape when wider than tall) is used as it is;
3. otherwise the closest one of the same orientation (the nearest aspect ratio, then the nearest size, then the first in the file) is scaled
   to fit the window, keeping its shape, and centered (every rect's edges rounded, so screens that touch keep touching); its background stays
   as it was set, since a background is placed against the whole window;
4. with none of that orientation, the app's default layout for the window's size, as the app does for a size it has no variant for.

A variant that only sets a background (no components) gets the default layout's screens, as the app's `populateLayoutIfRequired`. A layout's
`orientation` (the app turns the phone to it) and its buttons' opacity mean nothing on a window.

**Detached windows** each get a one-screen layout by the screen they show (it goes with the screen when they're swapped): the layout's
`detached.top` or `detached.bottom` variants, picked by the same rule for that window's size (with the screen centered as the app's
`buildSingleScreenLayout` when there's none of its orientation), with their own background and the screen's place, size and opacity. A
layout without them shows the screen at the window's fit (`desktop_fit_top`, `desktop_fit_bottom`: keep aspect, integer, stretch, F10) as
before, with the background the together layout has for that window's size.

**Backgrounds** (`src/render/Backgrounds.cpp`) come by the layout's `backgroundId`: the app's fourteen built-in ones (`app/src/main/assets/
backgrounds`, embedded in the exe by `EmbedBackgrounds.cmake` from the app's own files, so they can't drift; the app's `BuiltInBackgrounds`
order, names and ids, so a phone layout with Crimson shows Crimson here) and the user's from `backgrounds.json` in the profile folder (the
app's file: `id`, `name`, `uri`; the `uri` is a path or a `file:///` URI here, a phone's `content://` ones can't be opened and show nothing),
or `--background` for a run. They're placed as `DSRenderer.getBackgroundCoords` places them in the six modes (stretch; fit center, top, left,
bottom, right: the image as big as it fits, centered or against that edge), made when the background, its mode or (for an SVG) the window's
size changes, on a worker thread of the decode's own (an SVG takes 0.1 to 0.3 s at 1080p with nanosvg and up to a second at 4K, which the
app spends on its GL thread): meanwhile the frames go on, a resized window keeps the one it had, placed for its new size, an SVG made for a size
the window has already left is made again, and a window shot waits for it. Nothing else ever waits for a decode: one that's no longer wanted
(the background changed, the app quits) is told to stop and let go of. A PNG, JPEG, BMP or GIF is decoded with stb_image (a private copy without the library art's
4096-pixel cap; up to 16384 a side and 48 megapixels), shrunk by halves as the app's `BitmapFactory` `inSampleSize` does for the window, and
premultiplied as Android uploads a bitmap, so transparent parts show black as in the app. A user's file is read on the decode's worker too
(at most 256 MB, an SVG at most 16 MB) and taken as an image by its PNG, JPEG, GIF or BMP signature before anything else; an SVG's bytes are
kept for the re-rasterizing, an image's aren't (it's placed again for a new size, not decoded again), and a background that couldn't be shown
isn't tried again until it's picked again. A relative path in `backgrounds.json` is in the profile folder; `file:` URIs may have `localhost`
or a UNC host (`file://server/share/x`). WebP and HEIF, which the phone also reads, aren't.

**SVG backgrounds** are rasterized with nanosvg (`third_party/nanosvg`) at the size the app's `SvgRasterSize` gives (the fit modes the
largest bitmap of the SVG's shape that fits the window, the stretch mode the window's size; the built-in ones have no shape of their own, so
they're drawn for the window's size with its pixels as their units, in every mode). nanosvg reads a subset of SVG that the built-in
backgrounds go past, so `src/render/SvgBackground.cpp` rewrites the document before it parses it, leaving the library as released: `<use>`
becomes a copy of what it refers to, a nested `<svg>` a group with its viewBox's transform, a shape filled with a `<pattern>` is drawn as the
pattern's tile repeated over it, each tile clipped to its cell as SVG clips it (the layers above and below drawn separately and composited),
gradients in bounding-box units on rects, circles and ellipses become user-space ones with the box as their transform (nanosvg takes their
plain-number coordinates as pixels and draws radial ones as circles), and a `fill-opacity` or `stroke-opacity` on a gradient fill goes into
its stops (nanosvg applies it to plain colors only). Against Edge's renders of the same files at 1280x720 and 600x900, the fourteen differ
by 1 to 2.5 levels on average (antialiasing and gradient steps). A document that would split into more than 24 layers, need more than 20000
pattern tiles or parse more than 64 MB in all is given up with a logged error, and a decode that's no longer wanted (the background changed,
the app quits) stops at its next stage, layer, tile or row. `<text>` isn't drawn (nanosvg has none), so Pearl Tech misses its two small
decals' words ("MLN-01", "HANDLE WITH CARE").

### Layout editor

A port of the app's layout editor (`ui/layouteditor`) for the screens (`src/ui/LayoutEditor*.cpp`, `src/layout/LayoutEditing.cpp` for
the geometry and snapping, `src/layout/LayoutEditSession.cpp` for the layout being edited), with the layout management around it.

**Ways in.** The layout lists (Settings > Display > Layout, a game's settings, the pause menu's Layout) start with New layout, which
starts from the Default as the app's does; a custom layout's options button (Right from its row, or the mouse) has Edit, Rename, Copy
(asks the copy's name, as the app's) and Delete (asked first: the app deletes at once with an Undo). The built-in layouts have no options,
as the app's Default has none. The pause menu's Edit layout opens the layout in use; with a built-in one in use it's New layout from this
one, which starts from what the window shows (the arrangement on whole pixels, placed for a 256-wide frame so WideMelon grows it as it
does a normal layout; asked again after a swap or a resize, and back after an undone Reset), is saved with those screens even when
nothing was changed, and once saved takes the built-in's place where that came from (the game's own, the run's or the global one). `--open layout-editor`, `layout-editor/new` and `layout-editor/ID` open it for
hidden checks (over the pause menu with a game, over the layouts list without). Deleting the global layout puts the Default back in
`input_layout_id`, as the app falls back; a game whose own layout is gone uses the global one, as before.

**What it shows.** The window being edited shows the layout as it's edited, drawn by the renderer: the game's frame where the screens
are (paused, as under every menu) with the layout's background, or with no game the background under the app's stand-ins (blue for the
top screen, red for the bottom, half see-through until picked). The selected screen gets the app's corner handles; a bar at the top has
the menu button, the layout's name (and "not saved"), which variant is edited and the selected screen's size and place.

**Which variant.** The one made for the window's drawable size, as the app edits the one for the current display. A layout without one
shows what the window would (another size's variant scaled, or the default layout), and the first change makes a variant for this size
from it, which the bar says ("the 1080 x 2340 variant scaled; the first change makes one for this size"). Only what's changed is written
into a variant: its screens, its background, its widescreen ratio; the on-screen buttons, the other variants and layouts and every field
the desktop doesn't know stay as they were, byte for byte. A window resized while the editor is open goes on with the variant for its new
size, also under one of its cards. **Detached**, it edits the focused window's one-screen layout (the `detached` pair's `top` or
`bottom`, by the screen it shows), and the menu's Edit the other window switches; the second window shows the layout itself and the main
window a copy of it to work on. A layout whose `detached` pair didn't parse (kept in the file as it was) can't be edited detached: the
editor says so and doesn't open, and editing it together leaves the pair alone.

**Controls.**

| | Mouse | Controller | Keyboard |
|---|---|---|---|
| Pick a screen | click it (nothing: let go) | L / R | Tab, Shift+Tab, Q / W |
| Move | drag it | D-pad: a pixel; left stick: 16 pixels, repeating while held | arrows: a pixel; Shift+arrows: 16 |
| Resize | drag a corner handle (the opposite corner stays); the wheel | LT / RT: 16 pixels of width, repeating while held | - and +: 16; Shift: 1 |
| The screen's panel | | A | Enter |
| Undo | | X | Ctrl+Z |
| Remove the selected screen | | (its panel) | Delete (undoable; the menu adds it back) |
| The menu | the menu button | Start (over one of the editor's cards: the card closes) | M |
| Back | | B: the panel, then the screen, then leave | Esc |

Start never goes back to the game past the editor, and F2 (the next layout) and the detach hotkey (F9) are held off while it's open,
with a toast, so nothing changes the layout choice or the windows under it.

A held stick or trigger steps at once, then after 400 ms every 50 ms, as the app's repeating buttons. Resizing keeps the screen's aspect
ratio, guessed from its shape as the app does (4:3, 16:9, a wide variant's own ratio for its top screen, or free). The controls keep the
screen's corner that's nearest a corner of the window in place; a dragged handle keeps the opposite corner.

**The screen's panel** (the app's item panel, docked on the side away from the screen): size (a pixel a step; width and height when
free), aspect ratio, the top screen's widescreen ratio (Off, 16:10, 16:9, 20:9, 21:9: the variant's `wideAspect`, the top screen widened
as the app's Wide chip does), scale (1x, 2x, 3x where they fit, and Fit), opacity (5% steps), above the other screen, center horizontally
and vertically, swap places with the other screen, remove this screen (the menu adds it back), Done.

**The menu** (the app's): Properties (the name on the on-screen keyboard, and the orientation and buttons' opacity the phone uses),
Background (the app's built-ins and the user's from `backgrounds.json`, None, the six modes, and Add an image file, which goes into
`backgrounds.json` with its path; that's the Windows file dialog, after the frame, so it needs a mouse or keyboard and isn't offered in a
hidden run), Snap to grid and Grid size, Add the top or bottom screen when one was removed, Undo, Edit the other
window (detached), Revert changes (to the layout as saved last), Reset to default (no variants of its own; detached, no detached pair),
Save, Save and exit, Exit without saving (asked when there are unsaved changes). A layout without a name asks for one before it's saved,
with the app's "My Layout". Back with nothing selected leaves, asking first (Save and exit, Exit without saving, Keep editing) when
something's unsaved.

**Snapping** (`LayoutEditorSnapping.kt`, on with Snap to grid, off by default as in the app): a dragged screen's nearer edge goes to the
nearest line: the grid every 16, 32 or 48 reference pixels out from the window's middle, the window's edges, the place that centers it,
and the other screen's edges and middle within 5% of its size; a corner handle snaps the dragged corner the same way. The D-pad never
snaps (as the app's), and with snapping on the left stick and Shift+arrows step to the next of those lines instead of 16 pixels, so a
controller can line screens up too.

**Where it differs from the app.** Its changes show at once and can be undone (the app has no undo; its dialogs have OK and Cancel), and
the list asks before a delete instead of offering an Undo. It has no on-screen buttons to add or place (a PC draws none; the ones in a
layout stay as they are), no floating menu button to drag (the bar's button stays put), and no folds. Swap places and the editor for the
detached windows are the desktop's own. The game behind it is paused, as under every menu. The pause menu's edit of a built-in layout
makes a new one from what it shows, where the app only edits custom layouts.

### Windows and detached screens

The process is per-monitor DPI aware: window sizes are real pixels on every monitor, and Windows
doesn't blur-scale them on a high-DPI one. A first run opens the windows at `--window-scale` (2) times
the monitor's scale, so at 150% a 2x window is 3x in pixels, the size it had before; `--hidden` runs
keep the plain window scale. The main window remembers its size, position and monitor
(found again by name). A place is fitted to its monitor's usable area with its title bar and borders, and centered when its monitor is gone or its title bar would be off every monitor. F11 toggles
fullscreen on the focused window: the main window goes borderless or exclusive
(`desktop_fullscreen_mode`, exclusive at the monitor's own mode, or with Force 60 Hz at a multiple of 60 Hz, see
[Frame pacing](#frame-pacing)), the second one always borderless on its own monitor.

Detached (F9, `--detach`), the top and bottom screens each get a window, "melonadeDS: top" (the main
window) and "melonadeDS: bottom". Each has its own size, place, monitor and fullscreen, remembered
separately (the main window has one place for together and one for detached), and each screen its own
layout from the layout in use ([Layouts and backgrounds](#layouts-and-backgrounds)) or, without one, its own
fit: keep aspect (black bars), integer scale (the biggest whole multiple, bars all around), or stretch.
With `--wide` the top screen's aspect follows the wide width. Swap screens (F1) keeps the windows
where they are and swaps what they show; the fit goes with the screen. Touch comes from the mouse in
whichever window shows the bottom screen. Closing the second window goes back to together; closing
the main one quits. The second window can have no title bar (`desktop_bottom_no_title`; drag it by
the black bars or with Alt held, resize it at its edges) and stay on top (`desktop_bottom_on_top`).

Both windows draw the same frame with one GL context, made current on each in turn. Only the main
window waits for vsync (`frame_pacing_vsync`); the second swaps with interval 0, so detaching doesn't halve the frame rate.
WGL sets the swap interval per window on NVIDIA, which the frontend checks when it detaches (it
prints which); on a driver that keeps it per context it's set before each swap instead.
`--hidden` runs never go fullscreen and save no window places unless `--save-window-places` asks.

A scripted check, e.g. comparing renderers on the same frame:

    for r in soft gl compute; do
        build-desktop/melonade-desktop.exe --renderer $r --frames 1200 --unthrottled --hidden --no-audio \
            --sav /tmp/test.sav --screenshot $r.bmp game.nds
    done

## Differences from the app

- **No JIT by default.** In this core the x86-64 JIT runs slower than the interpreter (Pokemon
  Platinum's intro, 2400 frames: interpreter 342 fps, JIT with fast memory 175, JIT without 66), so
  the PC build interprets unless `--jit` / `--fastmem` ask for it. The app runs the ARM64 JIT,
  which this doesn't test.
- The screens are drawn with the app's filters, deband, layouts and backgrounds ([Screen filters](#screen-filters), [Layouts and
  backgrounds](#layouts-and-backgrounds)) and paced to the display's vsync as the app's frames are ([Frame pacing](#frame-pacing),
  the grid following the main window's monitor only), but not with its on-screen controls (a PC has none to touch). The layout editor edits the screens only, and differs from the app's in the ways [its section](#layout-editor) lists. A window picks or scales a layout's variant by its own rule, SVG backgrounds draw no
  `<text>`, and WebP or HEIF background images aren't read. The app draws a background with whatever blending the previous frame left on,
  so a translucent pixel of a background comes out darker on the phone; the desktop draws it opaque. The built-in backgrounds are opaque
  (or fully transparent), so they look the same. Rewind and
  RetroAchievements are compiled in (shared code) but not set up yet. Force 60 Hz picks the mode exclusive fullscreen takes (60 Hz, else
  120, 180, ...), where the app asks for the phone's 60 Hz mode for its window; windowed and borderless it does nothing here.
- DS mode only (no DSi NAND), no multiplayer, Wi-Fi, mic or camera.
- The library reads banner titles in Windows' display language (English when the banner has none in it); the app reads English.
- The game settings have no microphone source yet, and widescreen has no wide layout pick; the app's long press is holding confirm or the
  mouse for half a second here. They're kept by RetroAchievements hash, where the app keeps them with each ROM file. The WideMelon camera's
  zoom has no default controller button (the app's is R3, which switches the right stick here), and the mouse stands in for drag and pinch.
- A hidden run (`--hidden`) takes no input from real controllers, only `--ui-script`'s and its `--virtual-pad`'s, and never
  opens the file or folder dialog.
- The sound goes through a deeper buffer than the app's, with larger targets (see [Sound](#sound)).
- The process opts out of Windows 11's power throttling, which otherwise cuts the frame rate to a
  third when the window isn't in front.
