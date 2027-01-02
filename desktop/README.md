# melonadeDS for PC

The Windows and Linux app. It runs the same core and the same OpenGL, Compute and Vulkan renderers as the Android app, and the app's own native code (`melonade-shared`), in an SDL2 window.
Its menus ([below](#menus)) are Dear ImGui screens made for a TV and a controller first, starting on the [game library](#game-library).

This file is the quick reference. Long notes (how the code does it, exact rules, limits, edge cases) are in [README-details.md](README-details.md), linked as "more". [How it works](README-details.md#how-it-works) covers the two threads, the OpenGL ES 3.2 context and the shared code.

## Building

Needs MSYS2 with the MinGW-w64 toolchain and SDL2, plus CMake and Ninja. MSYS2 now installs sdl2-compat as SDL2, which needs `SDL3.dll` too, so take the last SDL2 package from its mirror:

    pacman -S mingw-w64-x86_64-gcc
    pacman -U https://mirror.msys2.org/mingw/mingw64/mingw-w64-x86_64-SDL2-2.32.10-1-any.pkg.tar.zst

Then, from Git Bash or an MSYS2 shell:

    desktop/build.sh

| Output | What it holds |
|---|---|
| `build-desktop/melonade-desktop.exe` | The exe, with `SDL2.dll` and `gamecontrollerdb.txt` next to it. `BUILD_DIR=dir` builds elsewhere. |
| `build-desktop/release/melonadeDS/` | The download's folder: the exe, `SDL2.dll`, `gamecontrollerdb.txt`, `licenses/` and `portable.txt`, which keeps the [profile](#settings) in it. Each build deletes and remakes it. |
| `build-desktop/release/melonadeDS-<version>-windows-x64.zip` | That folder as a zip. Unzipped over an older one, it keeps the settings and library there. |

The exe is a GUI program (no console window). The fonts, the icon, the version info, the shaders and the built-in backgrounds are inside it. It needs only system DLLs and `SDL2.dll`. [more](README-details.md#building)

`gl/pc_gl_loader.h/.cpp` are generated from `gl/khronos/GLES3/gl32.h` by `gl/gen_gl_loader.py`;
run it again only if that header changes.

### Install on Windows

One command in PowerShell gets the tools and the source, builds the app and installs it:

    irm https://raw.githubusercontent.com/NeytotheNey/melonadeDS/main/desktop/install.ps1 | iex

It says what it downloads and asks before it does. It needs no administrator rights and 2 GB of free disk. The tools (its own MSYS2; one you already have isn't used) and the source go into `%LOCALAPPDATA%\melonadeDS-build`, the app into `%LOCALAPPDATA%\Programs\melonadeDS`, with a Start menu shortcut. Run the command again to update; it stops if you changed the source there. The app is portable, so its [settings and library](#settings) are in its folder; an update keeps them.

If your user name has letters like é, set another folder for the tools and the source first: `$env:MELONADE_DIR = 'C:\melonadeDS-build'`.

To remove it all, with the app's settings and any games or saves you put in its folder:

    Remove-Item -Recurse -Force "$env:LOCALAPPDATA\melonadeDS-build", "$env:LOCALAPPDATA\Programs\melonadeDS", "$env:APPDATA\Microsoft\Windows\Start Menu\Programs\melonadeDS.lnk"

### Install on Linux

One command gets the source, builds it and installs the app:

    curl -fsSL https://raw.githubusercontent.com/NeytotheNey/melonadeDS/main/desktop/install.sh | bash

It shows the command that installs the missing packages and asks before it runs it. The source goes into `~/.local/src/melonadeDS`, the app into `~/.local`. Run the command again to update; it stops if you changed the source there. It needs 1 GB of free disk plus the packages (on SteamOS plus about 2 GB for the build container).

### Build on Linux

One script, from any folder:

    ./desktop/build-linux.sh [option]

It checks the tools and libraries first. When one is missing, it prints the install command for Arch, Debian/Ubuntu, Fedora or openSUSE and stops; it never runs sudo. [more](README-details.md#building-on-linux)

On SteamOS the same command builds in a podman container, as the system is read-only. The first run makes the container's image, which needs the network and about 2 GB of disk. [more](README-details.md#building-on-steamos)

| Option | What it does |
|---|---|
| (none) | Builds `build-desktop-linux/melonade-desktop` (Release). |
| `--test` | Also builds and runs `melonade-desktop-tests` and `melonade-desktop-core-tests` (the ones that need the whole core). The exit code is the tests'. |
| `--windows` | Cross builds `build-desktop-windows/melonade-desktop.exe` with MinGW-w64, `SDL2.dll` next to it. It downloads SDL2's MinGW release once. Not on SteamOS. |
| `--install [PREFIX]` | Also installs into PREFIX, `~/.local` by default: the binary in `bin/`, the fonts and `gamecontrollerdb.txt` in `share/melonadeDS/`, the icon and the menu entry in `share/`. [more](README-details.md#building-on-linux) |
| `--check` | Builds nothing. Prints the command that installs the missing packages, if any. |
| `--help` | Prints the options. |

On Linux one part of the Windows app is still missing: the window frame's size (the window manager draws the frame).

### Tests

`build.sh` also builds `melonade-desktop-tests.exe` and runs it after the exe; a failing test stops the script before the
release folder. It holds the app's Kotlin tests ported for the desktop's pure logic, with no window, GL or core. [more](README-details.md#tests)

To run it by hand, from PowerShell:

    & .\build-desktop\melonade-desktop-tests.exe            # all of them
    & .\build-desktop\melonade-desktop-tests.exe WideCamera  # only the suites or tests whose name contains this

It prints each failure with its file and line and a count, and exits with 1 if any test failed. To build only the
tests: `cmake --build build-desktop --target melonade-desktop-tests`.

## Running

    melonade-desktop [options] [game.nds|.dsi|.gba|.zip|.7z]

- Without a ROM it opens the game library.
- A zip or 7z is unpacked into the profile's `rom-cache` folder first (its save and slots stay next to the archive).
- It's a GUI program. Started from bash or cmd, test runs write to that console. In PowerShell, pipe the output: `& .\melonade-desktop.exe ... 2>&1 | Out-File out.txt`. [more](README-details.md#console-output)
- FreeBIOS and a generated firmware are used unless `--bios DIR` points at the official files.
- The save goes next to the ROM as `.sav` unless `--sav` says otherwise. [more](README-details.md#save-file-and-bios)
- The save is copied to the `save-backups` folder next to it when a game starts and when a savestate is loaded, as in the app. A game's settings restore a copy. [more](README-details.md#save-backups)
- The Compute program cache, the log (`melonade.log`) and F12's screenshots (`screenshots/`) go next to the exe. An installed Linux build (not portable) puts the log in the profile folder, the cache in `~/.cache/melonadeDS` and the screenshots in `~/Pictures/melonadeDS`. [more](README-details.md#building-on-linux)

### Command-line flags

One row per flag the code parses. `--help` lists them too. Flags that set a setting apply to the run only ([Settings](#settings)).

#### Renderer and video

| Flag | What it does |
|---|---|
| `--renderer soft\|gl\|compute\|vulkan` | 3D renderer, Compute by default. `vulkan` is experimental and goes on with `gl` when it fails |
| `--scale N` | internal resolution (default 4) |
| `--dither`, `--hires-capture`, `--filter2d`, `--smooth30`, `--better-polygons`, `--precise-depth` | the app's renderer settings (the ones the settings screens have are overrides of their settings; `--smooth30` is Frame interpolation, `frame_pacing_smooth_30fps`) |
| `--sharper-rotated-2d`, `--gl-seams`, `--no-edge-marking` | the app's renderer settings, like `--filter2d` |
| `--no-high-res-coords` | Compute: native-resolution vertex coordinates |
| `--filter2d-mode N` | filtered 2D as `debug.melonade.filter2d`: `0` off, `1` on, `2` the 2x map only, `3` identity |
| `--gpu2d N` | the GPU 2D shadow renderer (gl/compute): `0` off, `1` lines that gain, `2` all, `3` all with the `GPU2D` log line, `4` check |
| `--gpu2d-wide` | with `--gpu2d`, every 2D layer draws past the edge (`debug.melonade.gpu2dwide` 1) |
| `--gpu2d-affine N` | with `--gpu2d`, rotated BGs drawn with the plain composite: `1` with the affine stack still written, `2` without it, `-1` lifts the 6x cap on sharp rotated BGs (`debug.melonade.gpu2daffine`) |
| `--filter NAME`, `--linear` | the [screen filter](#screen-filters) for the run (`video_filtering`): `none`, `linear`, `xbr2`, `hq2x`, `hq4x`, `quilez`, `lcd`, `scanlines`, `scale2x`, `fxaa`, `sharp`, `mmpx`, the app's `VideoFiltering` names in any case; `--linear` is `--filter linear` |
| `--deband on\|off`, `--ds-colors on\|off`, `--screen-shadow on\|off` | smooth gradients (`video_deband`), the DS screen colors (`video_ds_screen_colors`) and the screen shadow (`video_screen_shadow`) for the run |
| `--vsync on\|off`, `--frame-buffer on\|off` | [frame pacing](#frame-pacing) (`frame_pacing_vsync`) and its Triple buffering (`frame_pacing_buffer`) for the run |
| `--halfcam N` | `debug.melonade.halfcam` N, 1-5 (3 and up log `HALFCAM` lines): Frame interpolation's debug mode. It replaces `--smooth30` |
| `--output-cap` | the windows' screen size goes to the core after each present (GPU::OutputCap, as the app's surfaces send it), so the frame is drawn no bigger than the screens are shown; without it the frame stays at the internal resolution |
| `--no-threaded2d` | 2D on the emulator thread |
| `--no-threaded-soft` | software 3D on the emulator thread |
| `--jit`, `--no-jit`, `--fastmem` | the x86-64 JIT on or off for the run (`enable_jit`; on by default); `--fastmem` is the JIT with fast memory, as the app runs it |
| `--ldmdirect 0\|1` | JIT: slow block transfers in one plain region straight in host memory (default 1) |

#### WideMelon

| Flag | What it does |
|---|---|
| `--wide W` | WideMelon top screen width (256 = off), over the game's own widescreen setting for the run (every game booted in it). For a GBA game any other width turns [EXPAND](#expand) on, 256 off |
| `--wide-margin M` | with `--wide` and the camera off, M more 3D rows above and below the top screen (camera stage 2, 0-128) |
| `--wide-camera on\|off`, `--wide-camera-max W\|max`, `--wide-camera-zoom Z` | the [WideMelon camera](#widemelon-camera) for the run, never stored: on or off, its widest view (even 256-768, `max` 768) and the zoom it starts at (1-3). [more](README-details.md#--wide-camera) |
| `--wide-look L,R,T,B` | OpenGL, Compute and Vulkan: a view with at least L, R, T and B more columns and rows at the left, right, top and bottom than the `--wide` view (-256 to 256, negative for fewer), as the camera asks for while it looks around. [more](README-details.md#--wide-look) |
| `--wide-shift X,Y` | debug, OpenGL, Compute and Vulkan: the native 256 x 192 moved X columns right and Y rows down inside the `--wide` / `--wide-margin` view (`SetViewShift`). Check the whole of it with `--screenshot` or `--depth-raw`. [more](README-details.md#--wide-shift) |
| `--no-wide-battles` | with `--wide`, Gen 4 Pokemon battles stop at the edge (by default they're drawn wide on gl and compute, as in the app) |
| `--no-wide-field` | with `--wide`, the Pokemon overworld's wings don't carry the screen's edge (by default they do on gl and compute, as in the app; docs/mods-details.md, "Field edge carry") |
| `--game-state` | print the app's Pokemon game state scene (`app/src/main/cpp/gamestate`, the camera's auto zoom) whenever it changes, the GPU 2D shadow's mode, which a Gen 4 game's battles turn on and off, and the field edge carry, which the overworld turns on and off |
| `--widedrops` | log a `WIDEDROPS` line once a second (WideMelon's dropped polygons) |

#### Lua scripts and effects

| Flag | What it does |
|---|---|
| `--lua-script FILE.lua` | a Lua script the command line's game runs instead of its own scripts, for the run only (never stored; repeatable, in order), as the app runs a game's scripts ([Lua scripts](#lua-scripts)). [more](README-details.md#--lua-script) |
| `--lua-option KEY=VALUE` | `melon.options`' KEY for every `--lua-script` whose header declares it (repeatable): the value is checked as a stored one is (`LuaScriptOption.resolve`: a number goes onto the slider's steps, and one that doesn't fit gets the default); for the run only |
| `--tilt-shift TOP,BOTTOM,CENTER,WIDTH,RADIUS[,SATURATION,CONTRAST[,COLOR]]` | the Lua tilt-shift's passes over the top screen, for tests, over any script's tilt-shift for the run (the app's `TiltShift`). [more](README-details.md#--tilt-shift) |
| `--bloom STRENGTH[,THRESHOLD,RADIUS[,VIGNETTE,SIZE]]` | the Lua bloom's and vignette's passes over the top screen, for tests, over any script's bloom for the run. Only the 3D glows, which needs `--renderer gl` or `vulkan`. Only `--window-shot` shows them. [more](README-details.md#--bloom) |
| `--bloom-all` | with `--bloom`, every bright pixel glows, 2D included, as `only_3d = false` does, and the glow needs no depth |
| `--bloom-lights [THRESHOLD[,STRENGTH]]` | with `--bloom`, the pixels of the light textures (`--light-textures`, flag 32) glow too, as bloom's `lights = true`. The value is optional. [more](README-details.md#--bloom-lights) |
| `--haze STRENGTH[,START,FALLOFF[,RRGGBB]]` | the Lua haze over the top screen's 3D, for tests (`melon.screen.haze`). It needs each frame's depth, which only `--renderer gl` and `vulkan` hand out. Only `--window-shot` shows it. [more](README-details.md#--haze) |
| `--dof STRENGTH,RADIUS[,RANGE,FALLOFF[,FOCUS_X,FOCUS_Y[,FOCUS_DEPTH]]]` | the Lua depth of field's passes over the top screen, for tests (`melon.screen.depth_of_field`). It needs each frame's depth, which only `--renderer gl` and `vulkan` hand out. Only `--window-shot` shows it. [more](README-details.md#--dof) |
| `--shade STRENGTH[,RADIUS,RANGE[,RRGGBB]]` | the Lua shading over the top screen's 3D, for tests (`melon.screen.shade`). It needs each frame's depth, which only `--renderer gl` and `vulkan` hand out. Only `--window-shot` shows it. [more](README-details.md#--shade) |
| `--sun STRENGTH[,LENGTH,STEPS,BIAS[,SOFTNESS[,RRGGBB[,DX,DY,DZ[,UX,UY,UZ[,NEAR]]]]]]` | the Lua sun shadows over the top screen's 3D, for tests (`melon.screen.sun`). It needs each frame's depth (`--renderer gl` or `vulkan`) and its depth camera. Only `--window-shot` shows it. [more](README-details.md#--sun) |
| `--sun-guard G` | `--sun`'s guard band (0-128): OpenGL and Vulkan render G more DS pixels past the sides of the top screen, so casters just off screen still cast. The window doesn't show the band. [more](README-details.md#--sun-guard) |
| `--sun-guard-sides auto\|all` | which sides the guard band of `--sun-guard` or a script's `guard` goes on: `auto` (the default) the ones the sun's march can leave the screen through, `all` all four, as before sides were picked |

#### Depth, camera and textures (debug)

| Flag | What it does |
|---|---|
| `--depth-shot FILE.png` | when `--frames` or `--ui-script` ends the run, the last frame's top screen depth (OpenGL and Vulkan only) as a grayscale PNG. It prints the depth range and how many distinct depth values the 3D has. [more](README-details.md#--depth-shot) |
| `--depth-raw FILE.png` | the same frame's depth texture as it is, top row first, for scripts: RGB the 24-bit depth (high byte in R), A the flags. [more](README-details.md#--depth-raw) |
| `--camera-dump FILE` | debug: a JSON line per 3D scene the core latches, with its projection matrices, viewports and the one the core picked for the depth. [more](README-details.md#--camera-dump) |
| `--camera-shown FILE` | debug: a JSON line per newly presented frame with the depth camera it came with, and the WideMelon camera's window while it shows one. [more](README-details.md#--camera-shown) |
| `--list-textures FILE` | debug: a line per texture of each frame the OpenGL or Vulkan renderer draws, with its content hash, which the `--*-textures` flags and `melon.gpu` take. [more](README-details.md#--list-textures) |
| `--hide-textures HASH,...` | the OpenGL and Vulkan renderers leave out the polygons of these textures, as `melon.gpu.hide_textures` has it (hex content hashes from `--list-textures`, at most 64); a script's own list wins over it |
| `--light-textures HASH,...` | the OpenGL and Vulkan renderers flag the pixels these textures' polygons draw as lights (flag 32), as `melon.gpu.light_textures` has it. At most 64 hashes. A script's own list wins over it. [more](README-details.md#--light-textures) |
| `--ui-textures HASH,...` | the depth hands the pixels these textures' polygons draw over as 2D on top (flags 1 and 64), as `melon.gpu.ui_textures` has it. OpenGL and Vulkan only, at most 64 hashes. A script's own list wins over it. [more](README-details.md#--ui-textures) |
| `--focus-textures HASH,...` | `--dof` focuses on the polygon of these textures that covers the biggest box on screen, as `melon.gpu.focus_textures` has it. OpenGL and Vulkan only, at most 64 hashes. A script's own list wins over it. [more](README-details.md#--focus-textures) |
| `--set Name=Value` | a core debug switch on `GPU`, e.g. `--set LateBlit=0` (`--list-sets`) |
| `--list-sets` | list the switches `--set` knows, and quit |

#### Layouts, windows and profile

| Flag | What it does |
|---|---|
| `--layout NAME\|ID` | the [layout](#layouts-and-backgrounds) for the run, over the game's own and the settings' (never stored): a name, an id, `default`, `vertical`, `horizontal`, `top` or `bottom`. It also means the screens together, unless `--detach` is given too. [more](README-details.md#--layout) |
| `--background FILE\|NAME` | the background for the run, over the layout's: an image (PNG, JPEG, BMP, GIF) or SVG file, a background's name (`crimson`, `pearl-tech`, `Pearl Tech`, or a user background's name from `backgrounds.json`) or id, or `none` |
| `--background-mode MODE` | how it's placed for the run: `stretch`, `fit-center`, `fit-top`, `fit-left`, `fit-bottom`, `fit-right` (the app's `BackgroundMode`, `FIT_CENTER` style too) |
| `--export-layouts FILE` | write the profile's `layouts.json` again to FILE, as the desktop saves it (the app's format, unknown fields kept), and quit; for round-trip checks |
| `--detach` | start with [detached screens](#windows-and-detached-screens) |
| `--window W,H[,X,Y]`, `--window2 W,H[,X,Y]` | the main / second window's size in pixels (and desktop position) for this run |
| `--window-scale N` | the default window size in DS screens (1-8, default 2), times the monitor's scale unless `--hidden` ([Windows and detached screens](#windows-and-detached-screens)) |
| `--save-window-places` | save the window places with `--hidden` too (tests) |
| `--profile DIR` | the profile folder (see [Settings](#settings)); a scripted run (`--hidden` or `--frames`) without one gets a fresh temporary profile |
| `--setting KEY=VALUE` | a setting for this run only, e.g. `--setting desktop_fit_bottom=integer` |
| `--open SCREEN` | open a menu screen at the start, such as `library`, `pause/save`, `settings/video` or `layout-editor/new`. With a game, once its first frame is shown. [more](README-details.md#--open) |

#### Game, console and saves

| Flag | What it does |
|---|---|
| `--console ds\|dsi`, `--dsi-bios DIR` | the console for this run (`console_type`, `dsi_bios_dir`); DSi needs `--bios` too |
| `--arm9-double` | the emulated ARM9 at twice its clock for this run, whatever the game's "Double CPU speed" says; nothing in DSi mode |
| `--bios DIR` | the official `bios9.bin`, `bios7.bin` (and `firmware.bin`) in DIR, for the run (`bios_dir`, `use_custom_bios`); without it, FreeBIOS and a generated firmware |
| `--boot-screen` | boot through the firmware instead of directly (`show_bios`); needs `--bios` |
| `--gba ROM\|rumble` | a GBA ROM in slot 2, or `rumble`: the Rumble Pak in the GBA slot for the command line's game, over its game settings (a game's own GBA slot setting does it from the menus) |
| `--sav FILE` | the command line's game's save file (default: the ROM's path with `.sav`, or in a test run a copy of it in the profile). [more](README-details.md#save-file-and-bios) |
| `--state F` | load a savestate after the reset (a DS game takes DS-mode states only; point `--sav` at a copy, the state replaces the save). [more](README-details.md#--state) |
| `--state-dir DIR` | the command line's game's savestate slots (`.ml0`-`.ml8`, a GBA game's `.gba.ml0`-`.gba.ml8`) in DIR instead of next to the ROM, for tests (without it, a test run keeps them in its temporary profile) |
| `--rom-config KEY=VALUE` | over the booted game's own settings for this run, never stored: `console`, `mic`, `gba-slot`, `gba-rom`, `name`, `layout`, `key-mapping`, `gbaExpand` and the widescreen fields. Repeat it for more. The `--wide` flags beat it. [more](README-details.md#--rom-config) |
| `--fixed-time [YYYY-MM-DD[THH:MM[:SS]]]` | the RTC starts at that date and time (2000-2099) instead of now, so runs can be compared. The bare flag starts it at 2026-01-01 12:00. [more](README-details.md#--fixed-time) |

#### Library and metadata sync

| Flag | What it does |
|---|---|
| `--rom-folder DIR` | a folder for the game library, repeated for more; for the run only, in place of the saved `rom_search_dirs`, never written |
| `--no-sync` | no network at all for the run, the DS's [Wi-Fi](README-details.md#wi-fi) included: the [metadata sync](#metadata-and-art) makes no requests and the library doesn't ask about covers (the art on disk still shows, and the ROMs' hashes are still computed) |
| `--sync-now` | scan the library and sync at the start, without the library screen (with `--open settings/achievements`, say), with RetroAchievements' hash library fetched whatever its age. It makes no requests while Download game covers is off (`--setting download_covers=true` turns it on for the run) |
| `--ra-web-api-key KEY` | a RetroAchievements Web API key for this run only, never stored |
| `--metadata-base-url URL`, `--thumbnails-base-url URL`, `--dat-url URL` | the sync's hosts for this run (a local test server), in place of retroachievements.org, the DS games' libretro thumbnails and their DAT's address. [more](README-details.md#--metadata-base-url---thumbnails-base-url-and---dat-url) |
| `--gba-thumbnails-base-url URL`, `--gba-dat-url URL` | the same two for GBA games |
| `--sync-backoff S` | a sync that stopped early tries again after S seconds, then twice that (default 60), for tests |

#### RetroAchievements flags

| Flag | What it does |
|---|---|
| `--no-ra` | no [RetroAchievements](#retroachievements) this run: no login, no requests, no achievements |
| `--ra-hardcore on\|off` | RetroAchievements hardcore for the run's games, over `ra_hardcore_enabled` (a game is hardcore only when its session starts logged in) |
| `--ra-host URL` | RetroAchievements' server for the run (a test server such as `tools/fake-ra-server.py`): `URL/dorequest.php` |
| `--ra-user NAME --ra-token TOKEN` | log in to RetroAchievements as NAME with TOKEN for the run, over the saved login; never saved |

#### Scripted and test runs

| Flag | What it does |
|---|---|
| `--frames N` | quit after N frames and print frame time stats. [more](README-details.md#--frames) |
| `--screenshot F.bmp` / `--window-shot F.bmp` | save the last frame (internal resolution) / the window, menus included, when `--frames` or `--ui-script` ends the run. [more](README-details.md#--screenshot-and---window-shot) |
| `--window-shot-linear` | the window shot drawn with the linear filter, whatever the run's filter |
| `--ui-script F` | drive the menus from a file, see [UI scripts](#ui-scripts) |
| `--press F[-L]:KEYS` | hold keys (`a`, `start`, `up`, ... joined by `+`) over frames F..L, for scripted runs |
| `--touch F[-L]:X,Y` | touch at X,Y in the drawable pixels of the window that shows the bottom screen over frames F..L, through the same mapping as the mouse |
| `--at F:ACTION` | before frame F: `reset`, `state` (the `--state` loaded again), `save=FILE` (a savestate), `scale=N`, `renderer=soft\|gl\|compute\|vulkan`, `shot=FILE` (as `--screenshot`), `key=KEY` (a hotkey) or a `--set` switch `NAME=VALUE`. [more](README-details.md#--at) |
| `--unthrottled`, `--hidden`, `--no-audio`, `--gpu-sync` | for benchmarks and scripted runs (both of the first two leave frame pacing off); with `--gpu-sync` the run's summary adds a `present` line, each game frame's present with its GPU work (the screen filters and the Lua passes) |
| `--desktop-gl` | a desktop OpenGL context instead of the ES one, as a start from Steam gets, except in SteamOS Game Mode. [more](README-details.md#the-context-under-steam) |
| `--lan-host PLAYERS`, `--lan-join ADDRESS` | host a multiplayer session as the command line's DS game starts, or join the one at that address, for tests. Every 5 s it logs the players, the round trip, the frame rate and the time spent in receives. |
| `--virtual-pad xbox\|switch\|ps\|generic` | an SDL virtual controller of that model (generic: a joystick SDL has no mapping for), the one controller a hidden run takes; `--ui-script`'s `pad` and `axis` steps drive it through SDL's own events, and its rumble is printed |
| `--mic-wav F.wav` | what the device microphone hears, over and over, in place of the real one, which a hidden run never opens. For games whose microphone source is the device. [more](README-details.md#microphone) |
| `--audio-log`, `--audio-wav F.wav`, `--audio-trace F.csv` | the sound: the ring's fill and ratio once a second, what the callback plays (before the volume), every callback's and frame's fill |
| `--log FILE` | the core log file (default `melonade.log` next to the exe; an installed Linux build's is in the profile folder) |
| `--cache-dir DIR` | the Compute program cache folder |
| `--verbose` | debug log lines on the console too |
| `--help`, `-h` | list the options and the default keys, and quit |

### Keys

Keys and buttons are the input mapping's ([Input](#input)). Keys and controllers work whichever window has the focus. The defaults:

| Key | What it does |
|---|---|
| Arrows, X, Z, S, A, Q, W | D-pad, A, B, X, Y, L, R |
| Enter, Right Shift (or Backspace) | Start, Select |
| Esc | the pause menu |
| Tab (hold) or \` (on/off) | fast forward |
| Ctrl+S / Ctrl+L | quick save / load (slot 0) |
| F1 | swap screens |
| F9 | screens together/detached |
| F11 (or Alt+Enter) | fullscreen of the focused window |
| F12 | screenshot |
| The mouse on the bottom screen | touches |

These are fixed, unless the key is bound to something in the input setup:
P = pause, Ctrl+R = reset, F5/F6/F7 = software/OpenGL/Compute, F3/F4 = scale down/up, F2 = the next layout, F8 = the linear filter on and off,
F10 = fit of the focused detached window.

### Settings

- Settings live in `settings.json` in the profile folder: `%APPDATA%\melonadeDS\` by default, the exe's folder when a `portable.txt` sits next to the exe, or `--profile DIR`. When that folder can't be written to, a visible start says that settings and the library will be lost.
- A scripted run (`--hidden` or `--frames`) without `--profile` gets a fresh temporary profile that's removed when it ends, so test runs never read or change the real one, visible or not.
- Keys the app has use its preference names and value types (list settings are strings); desktop-only ones start with `desktop_`. Keys the desktop doesn't know are kept.
- Flags that set a setting apply to that run only and are never written. Hotkeys change and save the others. [more](README-details.md#run-only-settings)

| Key | Values | |
|---|---|---|
| `video_renderer` | `software`, `opengl`, `compute`, `vulkan` | F5-F7, but not for `vulkan` (desktop default `compute`) |
| `video_internal_resolution` | `"1"`-`"16"` | F3/F4 (default `"4"`) |
| `video_filtering` | `none`, `linear`, `xbr2`, `hq2x`, `hq4x`, `quilez`, `lcd`, `scanlines`, `scale2x`, `fxaa`, `sharp`, `mmpx` | the [screen filter](#screen-filters); F8 turns linear on and off |
| `video_deband` | `true`, `false` | smooth gradients (default off, as in the app); on Compute it also turns on the color dithering, as in the app |
| `video_ds_screen_colors` | `true`, `false` | the DS screen colors (default off; the app took its switch out and reads it as off whatever is stored) |
| `video_gba_screen_colors` | `true`, `false` | softer colors for GBA games (default off, the app's key) |
| `video_screen_shadow` | `true`, `false` | a soft shadow around the screens (default off, as in the app) |
| `widescreen_default` | `off`, `16:10`, `16:9`, `20:9`, `21:9` | widescreen for games without a choice of their own, from their next start (default `off`) |
| `video_hires_capture`, `video_filter_2d`, `video_sharper_rotated_2d`, `video_edge_marking`, `video_precise_depth`, `video_gl_seams` | `true`, `false` | the renderer settings, applied to a running game at once (desktop defaults: edge marking and upscaled display capture on, the rest off) |
| `desktop_smooth_textures` | `off`, `xbrz`, `xbrz_outlines` | Smooth textures: 3D textures at 4 times their size with xBRZ, or xBRZ with the original cut-out outlines, applied to a running game at once (default `off`). Compute and Vulkan only, above internal resolution 1x. Very large or constantly changing textures stay as they are. `--set TexUpscale=N` wins over it |
| `video_lua_drawings_in_state_pictures` | `true`, `false` | the app's "Show script drawings in save state pictures": Lua scripts' `melon.draw` drawings in the slots' and rewind's pictures, and here in `--screenshot`, the `screenshot` step and F12 too (default off, as in the app; no menu entry yet, `--setting` for a run) |
| `enable_rewind` | `true`, `false` | [rewind](README-details.md#rewind) (default off, as in the app) |
| `rewind_period`, `rewind_window` | 1-60; 1-90 | the seconds between two states, and how far back they go in steps of ten seconds (defaults 10, and 15 or with under 6.5 GB of memory 7, as in the app). The states get at most [a quarter of the memory](README-details.md#rewind) |
| `rewind_window_position` | `top`, `bottom` | the edge the rewind window is at (default `bottom`) |
| `frame_pacing_vsync` | `true`, `false` | [frame pacing](#frame-pacing): the main window waits for vsync and the game's frames are paced to its monitor (default on, as in the app; `--vsync`). An older profile's `desktop_vsync` is carried over to it once and no longer written |
| `frame_pacing_buffer` | `true`, `false` | Triple buffering: paced frames are due a refresh later (default on, as in the app; `--frame-buffer`) |
| `frame_pacing_smooth_30fps` | `true`, `false` | Frame interpolation: in-between 3D scenes in 30 fps games, not with Software (default off, as in the app; `--smooth30`) |
| `frame_pacing_lock_60hz` | `true`, `false` | Force 60 Hz: exclusive fullscreen runs the monitor at a multiple of 60 Hz (default off, unlike the app: switching a PC monitor's mode blanks it and moves other windows) |
| `enable_jit` | `true`, `false` | from the next game on (default on) |
| `adaptive_3d` | `"0"` off, `"1"` auto, `"2"` half rate, `"3"` third rate | [Adaptive 3D](README-details.md#adaptive-3d): draws the 3D scene less often, not with the software renderer (default off, as in the app) |
| `console_type` | `ds`, `dsi` | from the next game on; DSi needs the custom BIOS and both folders below |
| `use_custom_bios`, `bios_dir`, `dsi_bios_dir`, `show_bios` | | the custom BIOS and firmware (off: FreeBIOS) and the boot screen, from the next game on |
| `firmware_settings_nickname`, `_message`, `_language`, `_colour`, `_birthday` | text; text; `"0"`-`"5"`; 0-15; `DD/MM` | the generated [firmware](README-details.md#firmware)'s player, from the next game on (defaults `melonDS`, none, `"1"` English, 0, `01/01`) |
| `internal_mac_address`, `internal_randomize_mac_address` | `00:09:BF:XX:XX:XX`; `true`, `false` | the generated firmware's [MAC address](README-details.md#firmware), and a new one at every start (default off) |
| `custom_randomize_mac_address` | `true`, `false` | a new MAC address at every start with your own firmware (default off) |
| `sync_rtc_to_device` | `true`, `false` | the DS clock moves forward to the computer's when the game goes on after a pause or a sleep, by 5 s or more and never backward (default on, as in the app; never with `--fixed-time`) |
| (`wfcsettings.bin`, `firmware-*.bin`) | | what games change in the [firmware](README-details.md#firmware), next to `settings.json` |
| `cheats_enabled` | `true`, `false` | the [cheats](README-details.md#cheats) that are on reach the game (the app's key, default off) |
| (`cheats.db`) | | the imported cheats and your own (SQLite), next to `settings.json` |
| `fast_forward_speed_multiplier` | `"-1"` (unlimited), `"1.5"`, `"2"`, `"3"`, `"4"`, `"8"` | |
| `perf_overlay_enabled` | `true`, `false` | the [performance overlay](README-details.md#performance-overlay) (default off, as in the app) |
| `perf_overlay_screen`, `perf_overlay_position` | `top`, `bottom`; `top_left`, `top_right`, `bottom_left`, `bottom_right` | the DS screen it's on and its corner there (defaults `top`, `top_left`) |
| `perf_overlay_look`, `perf_overlay_layout`, `perf_overlay_text_size` | `minimal`, `full`; `single_line`, `stacked`; `small`, `medium`, `large` | (defaults `minimal`, `single_line`, `medium`) |
| `perf_overlay_opacity` | 0-100 | its background's opacity in percent (default 60) |
| `perf_overlay_fps`, `_one_percent_low`, `_cpu`, `_gpu`, `_ram`, `_gpu_memory`, `_temperature`, `_frame_time_graph` | `true`, `false` | the values it shows (default all but `perf_overlay_gpu_memory`) |
| `sound_enabled` | `true`, `false` | |
| `volume` | 0-256 | |
| `audio_latency` | `low`, `medium`, `high` | the callback's size and the buffered sound, see [Sound](#sound) |
| `audio_interpolation` | `none`, `linear`, `cosine`, `cubic` | smooths the DS's samples (default `none`, as in the app) |
| `audio_bitrate` | `auto`, `bit10`, `bit16` | `auto` is 10 bits for DS games and 16 for DSi games (default `bit16`, unlike the app's `auto`) |
| `mute_fast_forward_audio` | `true`, `false` | (default on, as in the app) |
| `mic_source` | `none`, `blow`, `device` | what games hear, applied to a running game at once (the default here is `none`, the app's is `blow`), see [Microphone](README-details.md#microphone) |
| `desktop_rumble` | `true`, `false` | controllers rumble when the game does |
| `input_layout_id` | a layout's id | the global [layout](#layouts-and-backgrounds) (the app's key; default the app's Default). F2 and the pause menu change it when the one in use is the global one. [more](README-details.md#input_layout_id) |
| (`layouts.json`, `backgrounds.json`) | | the custom layouts and the user's backgrounds, the app's files, next to `settings.json`, see [Layouts and backgrounds](#layouts-and-backgrounds) |
| `layout_editor_snap_to_grid`, `layout_editor_grid_size` | `true`, `false`; `SMALL`, `MEDIUM`, `LARGE` | the [layout editor](#layout-editor)'s snapping and its grid (16, 32 or 48 reference pixels), the app's keys and values (default on, `SMALL`) |
| `desktop_screens` | `together`, `detached` | F9 |
| `desktop_swap_screens` | `true`, `false` | F1 |
| `desktop_fit_top`, `desktop_fit_bottom` | `aspect`, `integer`, `stretch` | each screen's fit when detached, F10 |
| `desktop_fullscreen_mode` | `borderless`, `exclusive` | how the main window goes fullscreen (F11, or Settings > Screens > Fullscreen); changed while it is, it switches at once |
| `desktop_bottom_no_title`, `desktop_bottom_on_top` | `true`, `false` | the second window without a title bar, always on top |
| `desktop_multiplayer_address` | an IPv4 address | the last one typed on the Multiplayer page |
| `desktop_theme` | `system`, `light`, `dark`, `manila` | the menus' theme, `manila` a light one on cream yellow; `system` follows Windows' app mode, or on Linux the desktop portal's color scheme (light without a portal) |
| `terminal_accent` | `melon`, `orange`, `cyan`, `pink` | the color of the menus' controls (the app's key, default `melon`) |
| `terminal_effects` | `full`, `low`, `off` | how much the menus move: everything, only short wipes, or nothing (the app's key, default `full`) |
| `terminal_crests` | `true`, `false` | crests for games without art (the app's key, default `true`) |
| (`input.json`, `input_profiles.json`) | | the input mapping and its profiles, in files of their own next to `settings.json`, see [Input](#input) |
| `rom_search_dirs` | a list of folders | the game library's ROM folders (the app's key; its values are content URIs, these are paths) |
| `save_backup_on_game_start`, `save_backup_on_state_load` | `true`, `false` | the [save backups](README-details.md#save-backups) (the app's keys, default on) |
| `save_backups_to_keep` | `"3"`, `"5"`, `"10"`, `"20"`, `"50"` | the newest backups kept per game (the app's key, default `"10"`, never fewer than 3) |
| `rom_list_view_mode` | `grid`, `list` | the library's view, as the app stores it: `grid` is the big picture (the default here; an old `mosaic` opens it too) |
| `rom_sorting_mode`, `rom_sorting_order` | `alphabetically`, `recently_played`; `ascending`, `descending` | the library's sort, as the app stores it |
| `desktop_recent_roms` | a list of paths | the games opened last, newest first (10): where the Open ROM dialog starts |
| `desktop_window`, `desktop_window_detached`, `desktop_window2` | `{w, h, x, y, display, display_index, maximized, fullscreen}` | the window places, saved on exit once they came from the file or you moved, resized, maximized or fullscreened the window (a default size, shaped by `--layout`, `--wide` or `--window-scale`, isn't saved) |

### Menus

Dear ImGui screens in `src/ui/`, one file each, on a small stack (`ui/Ui.cpp`): Back closes the top one. Nothing is drawn while no menu, toast or keyboard is up. [more](README-details.md#menus)

| Screen | What it has |
|---|---|
| Look | The app's Terminal look, light, dark and manila (`desktop_theme`), in one of four accents: Jersey 10 and JetBrains Mono, square boxes. Laid out for 1280x720 and scaled with the window. [more](README-details.md#look) |
| Menu input | Keyboard, mouse and controllers. While a menu is open the game is paused and gets no input. The F-key hotkeys still work in the menus. [more](README-details.md#menu-input) |
| Library | No game running: see [Game library](#game-library). |
| Game details | Select or a click on DETAILS in the library: the game's art and title, Play and Game settings, and its facts (codes, size, file, when it was last played and for how long, its game settings that aren't the default). [more](README-details.md#game-details) |
| Game settings | The game with PLAY, over two tabs (L / R): Configuration (display name, boot system, layout, microphone, GBA slot, save backups) and Mods (widescreen and Lua scripts). A GBA game has fewer rows, and [EXPAND](#expand). They're kept by the ROM's RetroAchievements hash and apply the next time the game starts. [more](README-details.md#game-settings) |
| Launch card | A starting game's crest on its color, which splits into the two screens (Effects on Full). [more](README-details.md#launch-card) |
| Pause menu | Esc, Guide, or Select + Start held: Resume and four tabs (L / R), Game, States, Tools and System, beside the frozen game. Start resumes from anywhere in it. [more](README-details.md#pause-menu) |
| Mods | The Lua scripts on a game's Mods tab: the script folder, each script's switch and options. The pause menu's Mods starts or stops a script for this session only. [more](README-details.md#mods) |
| Multiplayer | Wireless play of DS games over the home network, with other copies: `--open pause/multiplayer`. [more](README-details.md#local-multiplayer) |
| Cheats | Action Replay codes for DS games: an XML or usrcheat.dat database, and your own cheats and folders. For GBA games your own codes, and .cheats and .cht files. Settings > Cheats, and the pause menu's Tools tab for the running game. Off in hardcore. [more](README-details.md#cheats) |
| Save state / Load state | The app's nine slots next to the ROM (`<rom>.ml0`, the quick slot, to `.ml8`; `<rom>.gba.ml0` to `.gba.ml8` for a GBA game), each with a screenshot, on the pause menu's States tab. Saving over a used slot and loading ask first; Y, X or Delete deletes one. [more](README-details.md#save-state-and-load-state) |
| Rewind | The states the game kept every few seconds, in a row at the bottom or top edge: pick one to go back to it. Off until Settings > Saves and rewind has it on. [more](README-details.md#rewind) |
| Performance overlay | FPS, 1% low, CPU, GPU, memory and temperature over one of the DS screens, with a frame time graph. Settings > Performance, or the switch on the pause menu's Tools tab. [more](README-details.md#performance-overlay) |
| Settings | A menu of eleven pages beside the open one, or one of them at a time in a narrow window. L / R steps through the pages and a change is saved at once. `--open settings/audio` opens a page. [more](README-details.md#settings-screen) |
| Buttons and hotkeys | Settings > Controls: the key mapping profiles, Default first. Opening one (`--open input` for Default) shows each DS button and hotkey with a primary and an alternate binding, one device at a time. [more](README-details.md#buttons-and-hotkeys) |
| File browser | Picks files and folders with a controller alone in SteamOS Game Mode, or when Linux has no desktop portal. [more](README-details.md#the-file-browser) |
| On-screen keyboard | A grid for text fields with a controller alone (the physical keyboard types too); `--open keyboard` shows a test field. |

### UI scripts

`--ui-script F` drives the menus from a file, one step per line (blank lines and `#` comments skipped):

| Step | |
|---|---|
| `up`, `down`, `left`, `right`, `confirm`, `back`, `tab-next`, `tab-prev`, `menu`, `clear`, `extra`, `details` | the menus' input, as a controller sends it (`menu` = Start, `clear` = X, `extra` = Y, `details` = Select) |
| `hold-confirm` | A held for 0.7 seconds, then let go: what holding it does |
| `text STRING` | typed into the text field being edited |
| `key NAME` | a key pressed and released, as typed (`key escape`, `key return`, `key f9`) |
| `pad NAME` | a controller button pressed and released, as SDL names it (`pad start`, `pad guide`, `pad b`); with `--virtual-pad`, on that pad |
| `pad-down NAME`, `pad-up NAME`, `key-down NAME`, `key-up NAME` | a button or key held over the next steps, or let go (combos, holds); `key-repeat NAME` sends a repeated KEYDOWN, as a held key does |
| `mouse-down X Y`, `mouse-up X Y` | the pointer moved to X,Y of the main window and the left button pressed there or let go (a `wait` between the two holds it: a long press) |
| `mouse-move X Y` | the pointer moved to X,Y of the main window, the left button still held after a `mouse-down` (a drag: several of them, then `mouse-up`) |
| `wheel N` | the mouse wheel turned N notches where the pointer is (positive: away from you) |
| `motion AX AY AZ RX RY RZ` | a controller held like this from here on, for a Motion Pak: m/s² and rad/s on SDL's axes (`motion 0 9.81 0 0 0 0` lies flat) |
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
    right
    confirm
    frame 1400
    menu
    down
    right
    confirm
    confirm
    ...

### Game library

The home screen (`src/ui/LibraryScreen.cpp`, with its parts in the other `Library*.cpp` files; the app's library).

| Part | What it does |
|---|---|
| Views | A big picture of one game over a strip of all of them, or a list; L / R switches. The game's title, facts and PLAY are beside them, or below in a tall window; the big picture has a button for the game's settings by PLAY, the list one in each row. [more](README-details.md#views) |
| Buttons | A plays, held for half a second it opens the game's settings. X searches, Y sorts and filters, Select opens the details, Start opens the menu under the last button (settings, ROM folders, rescan, Open ROM, quit). [more](README-details.md#library-buttons) |
| Scanning | Runs on a worker thread (`src/Library.cpp`) over the ROM folders for `.nds`, `.dsi`, `.gba`, `.zip` and `.7z` files. Unchanged files aren't opened again. [more](README-details.md#scanning) |
| `library.db` | SQLite in the profile folder: the ROMs, the play history and each game's own settings (`rom_config`). [more](README-details.md#librarydb) |
| Playing | Records when the game was played and for how long, and applies its game settings. A zip or 7z is unpacked into the profile's `rom-cache` folder first. [more](README-details.md#playing) |

### Metadata and art

The library's details and art (`src/MetadataSync.cpp`) come from RetroAchievements as the app gets them, with the libretro thumbnails as the fallback that needs no account. A sync runs on a worker thread, never while a game runs, and makes no requests before the player said yes to "Download game covers?". [more](README-details.md#when-a-sync-runs)

| Step | What it does |
|---|---|
| 1. ROM hashes | Each ROM's CRC32, MD5 and SHA1, once per file, into `roms`. [more](README-details.md#rom-hashes) |
| 2. Hash library | RetroAchievements' hash library for DS and DSi, and for GBA, at most once a day, no key needed. It maps each ROM's hash to a game id. [more](README-details.md#hash-library) |
| 3. RetroAchievements | With a Web API key: `API_GetGame` once per game, then the art. A 429 stops the run and it tries again later. [more](README-details.md#retroachievements-requests) |
| 4. libretro thumbnails | For games RetroAchievements has no box art or title screen for: box art and title screens by the names in the No-Intro DS and GBA DATs. [more](README-details.md#libretro-thumbnails) |

- Art goes in the profile's `media` folder and stays until Clear downloaded art. [more](README-details.md#art-files)
- The details screen lists RetroAchievements' publisher, developer, genre and release date, and where the details and art came from. [more](README-details.md#details-screen)
- Settings > RetroAchievements has the Web API key (stored encrypted with Windows' DPAPI, on Linux in the desktop's keyring), Test the key, Download game covers, Refresh metadata and Clear downloaded art. [more](README-details.md#game-library-settings)

### RetroAchievements

The achievements while playing (`src/achievements/`) run on rcheevos' `rc_client`. Settings > RetroAchievements has the login and the settings. The running game shows popups and indicators, and the pause menu has the achievement list. [more](README-details.md#how-it-runs)

| Part | What it does |
|---|---|
| Server calls | A queue served by two worker threads. Only the request's `r=` value is ever logged. [more](README-details.md#server-calls) |
| Login | With a password, or the saved token at the start. The token is stored DPAPI-encrypted (on Linux, in the desktop's keyring). [more](README-details.md#login) |
| Sessions | One per game, started as it boots. Hardcore is decided then and stays for the session. [more](README-details.md#a-session-per-game) |
| Memory reads | `rc_client` reads main RAM and the ARM9's DTCM, only on the emulator thread. [more](README-details.md#emulator-thread-reads) |
| Savestates | Keep `rc_client`'s progress in the app's `RCHV` section. [more](README-details.md#savestates) |
| Hardcore rules | No state loads and no Lua while the session is hardcore. Stopping with unlocks still unsent asks first. [more](README-details.md#hardcore-rules) |
| Settings > RetroAchievements | The account, Hardcore mode, Rich presence and the three indicator switches. [more](README-details.md#settings--retroachievements) |
| Popups | At the top center of the main window, one at a time, 5.5 seconds each. [more](README-details.md#popups) |
| Indicators | Challenges, progress and leaderboard trackers at the top left. [more](README-details.md#indicators) |
| Achievement list | In the pause menu while the game has achievements: a section per progress group. Confirm on a row shows all of it and a button to its web page. [more](README-details.md#achievement-list) |
| Badges | Downloaded on two threads of their own and kept in the profile's `media\ra\badges`. [more](README-details.md#badges) |
| Flags | `--no-ra`, `--ra-hardcore`, `--ra-host`, `--ra-user` with `--ra-token`, all for the run only. [more](README-details.md#retroachievements-flags) |
| Fake server | `tools/fake-ra-server.py` stands in for retroachievements.org in tests. [more](README-details.md#fake-server) |

### Input

Every DS button and hotkey has a primary and an alternate binding per device, like the app's `InputConfig`. A binding is a key,
a controller button, a stick or trigger pushed one way, or a combo of up to three of them. They live in `input.json` in the profile folder. [more](README-details.md#bindings)
A game can have a key mapping profile of its own, a named copy of these, kept in `input_profiles.json`. [more](README-details.md#key-mapping-profiles)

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
| Rewind (`REWIND`) | none | none |
| Toggle lid (`HINGE`), toggle microphone (`MICROPHONE`), reset (`RESET`) | none (Ctrl+R resets too) | none |
| Wide camera zoom (`CAMERA_ZOOM`) | none | none (the right stick's click switches the stick, below) |

- Controllers are SDL GameControllers, with the mappings in `gamecontrollerdb.txt`. Each pad's face layout says where the DS's A is. [more](README-details.md#controllers)
- On Linux, DualSense and Switch Pro pads (rumble, gyro, their own layout) need read and write access to their `/dev/hidraw*` node, which a udev rules package gives: `steam-devices` on Arch (multilib; or `game-devices-udev` from the AUR), Debian, Ubuntu, Fedora and openSUSE. [more](README-details.md#controllers)
- The right stick moves a touch cursor over the bottom screen. While the [WideMelon camera](#widemelon-camera) is on, it pans the camera, and R3 switches between the two. [more](README-details.md#right-stick-and-rumble)
- Rumble goes to the pad that played last; `desktop_rumble` turns it off.
- A Motion Pak in the GBA slot moves with that pad's motion sensors, or with a Linux handheld's own. [more](README-details.md#motion-pak)

### WideMelon camera

The app's WideMelon camera (`src/camera/`), set up when a game boots from its widescreen settings or the `--wide` flags. The software renderer is never wide. [more](README-details.md#how-the-camera-renders)

| Input | What it does |
|---|---|
| Right stick | looks around (see [Input](#input) for R3) |
| D-pad, left stick | count as the player moving (Return to center when moving) |
| Wide camera zoom hotkey | steps out a quarter at a time to the widest view and back to 1x; the game's settings remember the step |
| Mouse on the top screen | the left button drags, the wheel zooms; neither is remembered |

It [looks around](../docs/mods-details.md#looking-around) at every zoom, 1x too, also where the widest view leaves no room to zoom out. At an internal resolution where the GPU can't draw a view that big, it moves only inside the zoomed out view.

The camera eases in wall-clock time, so a short unthrottled run shows only part of a move. Only `--window-shot` shows the camera's window. [more](README-details.md#camera-input)

### EXPAND

A known GBA game's scene past its 240x160 screen ([MODS.md](../MODS.md#expand-for-gba-games)), off until its settings or `--wide` turn it on. The window's shape gives the view, also while you resize it, and the camera above works on it. [more](README-details.md#expand-in-a-window)

### Lua scripts

A game's Lua mods run as in the app ([MODS.md](../MODS.md) has the rules and the API). The shared `LuaEngine` runs them inside
`MelonInstance`, or `GbaCore` for a GBA game, and `src/lua/LuaSession.cpp` does what the app's `AndroidEmulatorManager` and `EmulatorViewModel` do around it, with the
app's Kotlin side ported in `src/lua/`.

| Part | What it does |
|---|---|
| Which scripts | The game's settings keep its script folder and switches in `library.db`. The list is brought in step with the folder at each boot. `--lua-script` runs scripts for one run. [more](README-details.md#which-scripts) |
| What they get | The folder's modules and PNGs, their saved `melon.storage`, and `melon.state` loads (not under RetroAchievements hardcore). [more](README-details.md#what-they-get) |
| Storage | Snapshots are written on a thread of the session's own, and on the spot before the next boot and at the end. [more](README-details.md#storage) |
| Requests | Each `melon.screen`, `melon.emu` and `melon.wide` request goes through the app's arbiters: the newest running script wins. [more](README-details.md#requests) |

### Sound

The game's sound plays through an SDL audio callback, ported from the app's Oboe output. It nudges the SPU's resampling ratio by up to 0.5% to keep the buffered sound near a target. [more](README-details.md#sound)

| `audio_latency` | Target | Callback size |
|---|---|---|
| `low` | 1500 frames (31 ms) | 256 frames |
| `medium` | 2000 frames (42 ms) | 512 frames |
| `high` | 2800 frames (58 ms) | 1024 frames |

Fast forward is the app's: silent while muted (the default), sped up and pitched up at its speed when it isn't, and silent
when it's unlimited. `--audio-log` prints the fill, the ratio, underruns and overflows once a second.

The game pauses while the computer goes to sleep and goes on when it wakes, unless you had paused it. [more](README-details.md#going-to-sleep)

### Frame pacing

The app's frame pacing (`docs/code-notes.md`), with the same code (`app/src/main/cpp/renderer/FramePacing.cpp`): each game frame starts on
the display's vsync grid and carries the vsync it's due on, so frames reach the screen evenly instead of drifting against the refresh.
`frame_pacing_vsync` turns it on (Settings > Display > VSync, `--vsync`; on by default, as in the app).

| Part | What it does |
|---|---|
| The vsyncs | A thread of their own (`src/VsyncSource.cpp`) waits for each vertical blank of the main window's monitor: DXGI on Windows, DRM on Linux, where the main window's swaps take over when no DRM output can be used. [more](README-details.md#the-vsyncs) |
| The emulator thread | At normal speed, with VSync on and a refresh near a multiple of 60 Hz, each frame starts on the grid. Otherwise the timer runs it at 60 fps. [more](README-details.md#the-emulator-thread) |
| The UI thread | Presents once per vsync: the newest frame due on that vsync. [more](README-details.md#the-ui-thread) |
| Force 60 Hz | Only in exclusive fullscreen: the monitor's lowest refresh rate that's a multiple of 60. Off by default. Not on Wayland, where the monitor keeps its mode. [more](README-details.md#force-60-hz) |
| Frame interpolation | `frame_pacing_smooth_30fps`, `--smooth30`: the app's in-between 3D scenes for 30 fps games, not with Software (`--halfcam N` sets its debug mode). |
| The pacing line | Hidden and unthrottled runs never pace. Otherwise the run's summary has a `pacing:` line. [more](README-details.md#the-pacing-line) |

### Screen filters

- The screens are drawn the way the app's `DSRenderer` draws them, through ports of its code in `src/render/`. [more](README-details.md#how-the-screens-are-drawn)
- The filters are the app's twelve (`VideoFiltering`), with smooth gradients (deband), the DS and GBA screen colors and the screen shadow.
- `--window-shot` shows the filtered screens with their background, `--screenshot` the raw frame.
- A Lua script's `melon.draw` drawings are never filtered. [more](README-details.md#lua-drawings)
- `shaders/` holds the app's shaders, exported from the Kotlin, and the build embeds the folder in the exe. [more](README-details.md#shader-files)

After changing a shader or the filter table in the app, export them and commit `shaders/`
with the change. From PowerShell at the repo root:

    .\gradlew.bat :app:testGitHubProdDebugUnitTest "-Pandroid.injected.build.abi=x86_64" "-Pmelonade.exportShaders" --tests "me.magnum.melonds.common.opengl.DesktopShaderExportTest"

Every unit test run without `-Pmelonade.exportShaders` fails when the files here differ from the Kotlin.

### Layouts and backgrounds

The screens are placed by the app's layouts (`src/layout/`) and drawn as `DSRenderer` draws them. The Lua effects run over the DS top screen before it's placed, so they go wherever that screen goes. [more](README-details.md#how-the-screens-are-placed)

| Part | What it does |
|---|---|
| The list | The app's Default, the desktop's four arrangements, then the custom layouts from `layouts.json`. The run's `--layout` wins, then the game's own, then the global one. [more](README-details.md#the-list) |
| `layouts.json` | The app's file, so a phone's settings backup copy loads here and one written here loads on the phone. Unknown fields are kept. [more](README-details.md#layoutsjson) |
| Detached windows | Each gets a one-screen layout from the layout's `detached` pair, else the window's fit. [more](README-details.md#detached-windows) |
| Backgrounds | The app's fourteen built-in ones, the user's from `backgrounds.json`, or `--background`. Decoded on a worker thread. [more](README-details.md#backgrounds) |
| SVG backgrounds | Rasterized with nanosvg, after a rewrite of what nanosvg can't read. `<text>` isn't drawn. [more](README-details.md#svg-backgrounds) |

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

### Layout editor

A port of the app's layout editor (`ui/layouteditor`) for the screens (`src/ui/LayoutEditor*.cpp`, `src/layout/LayoutEditing.cpp` for
the geometry and snapping, `src/layout/LayoutEditSession.cpp` for the layout being edited), with the layout management around it.

| Part | What it does |
|---|---|
| Ways in | New layout in the layout lists, a custom layout's options button, the pause menu's Edit layout, or `--open layout-editor`. [more](README-details.md#ways-in) |
| What it shows | The layout as it's edited, drawn by the renderer, with a bar at the top. [more](README-details.md#what-it-shows) |
| Which variant | The one made for the window's drawable size; the first change makes one. Detached, the focused window's one-screen layout. [more](README-details.md#which-variant-it-edits) |
| The screen's panel | Size, aspect ratio, widescreen ratio, scale, opacity, order, centering, swap and remove. [more](README-details.md#the-screens-panel) |
| The menu | Properties, Background, Snap to grid, Add a screen, Undo, Revert, Reset, Save and Exit. [more](README-details.md#the-editor-menu) |
| Snapping | On by default, with the small grid: edges go to the grid, the window's edges and middle, and the other screen's edges. [more](README-details.md#snapping) |
| Differences | A delete that asks, swap places and the detached editor are the desktop's own. No on-screen buttons. [more](README-details.md#where-it-differs-from-the-app) |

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

### Windows and detached screens

- The process is per-monitor DPI aware. A first run opens the windows at `--window-scale` (2) times the monitor's scale. [more](README-details.md#window-size-and-fullscreen)
- The main window remembers its size, position and monitor.
- F11 toggles fullscreen on the focused window: the main window goes borderless or exclusive (`desktop_fullscreen_mode`), the second one always borderless. Settings > Screens > Fullscreen does the same for the main window, without a keyboard.
- Detached (F9, `--detach`), the top and bottom screens each get a window, each with its own place and layout or fit. Closing the second window goes back to together. [more](README-details.md#detached)
- Only the main window waits for vsync, so detaching doesn't halve the frame rate. [more](README-details.md#one-context-two-windows)
- In SteamOS Game Mode (gamescope) the app always starts fullscreen, detached screens stay together and files are picked in the app's own browser. [more](README-details.md#steamos-game-mode)
- `--hidden` runs never go fullscreen and save no window places unless `--save-window-places` asks.
- With sdl2-compat (SDL3) the app uses Wayland when the session has it; SDL2 2.32 itself picks X11 (XWayland) unless `SDL_VIDEODRIVER=wayland`. On Wayland the compositor places the windows: they remember only their size, and a position saved in an X11 or Windows session is kept for it. Exclusive fullscreen and Force 60 Hz don't switch the monitor's mode there; exclusive acts as borderless. X11 (`SDL_VIDEODRIVER=x11`) keeps positions. Started from Steam, the app uses X11 there too, for Steam Input, and a desktop OpenGL context, for Steam's overlay; `SDL_VIDEODRIVER=wayland` turns both off. [more](README-details.md#wayland-and-x11)

A scripted check, e.g. comparing renderers on the same frame:

    for r in soft gl compute; do
        build-desktop/melonade-desktop.exe --renderer $r --frames 1200 --unthrottled --hidden --no-audio \
            --sav /tmp/test.sav --screenshot $r.bmp game.nds
    done

## Differences from the app

- The JIT runs without fast memory unless `--fastmem` asks for it. [more](README-details.md#jit)
- The screens are drawn with the app's filters, deband, layouts and backgrounds, but not with its on-screen controls. [more](README-details.md#drawing-layouts-and-pacing)
- No camera. The microphone is off by default.
- GBA games (mGBA) have the in-game save, save backups and the nine savestate slots, and one picture that fills the window. They have no
  layouts here yet, so a script's layout options aren't shown and its `set_layout` changes nothing.
- The library reads banner titles in Windows' display language (English when the banner has none in it); the app reads English.
- The game settings are kept by RetroAchievements hash, and a change waits for the game's next start. [more](README-details.md#game-settings-and-camera)
- A hidden run (`--hidden`) takes no input from real controllers, only `--ui-script`'s and its `--virtual-pad`'s, and never
  opens the file or folder dialog.
- The sound goes through a deeper buffer than the app's, with larger targets (see [Sound](#sound)).
- The process opts out of Windows 11's power throttling, which otherwise cuts the frame rate to a
  third when the window isn't in front.

## Keeping this file short

When you add or change a command-line flag, a setting or a feature:

1. Give each flag one row in its table: what it does, its values, its default. 3 short sentences at most.
2. Put the exact rules and the code facts under a heading in [README-details.md](README-details.md), and end the row with a "more" link to it.
3. Run `python tools/doccheck/desktop.py`. It fails when the code parses a flag that has no row, a row names a flag the code doesn't parse, a table cell is over 350 characters, or a "more" link has no heading.
