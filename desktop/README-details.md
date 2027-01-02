# PC build details

Long notes for [README.md](README.md): how the code does it, exact rules, limits and edge cases. One heading per flag or topic. Read README.md first.

## How it works

The Windows and Linux app, growing out of the desktop test frontend: it runs the
same core and the same OpenGL, Compute and Vulkan renderers as the Android app (`melonDS-android-lib`), in an
SDL2 window, and the app's own native code around them: `MelonInstance` with its saves, savestates,
frame queue, game state reads and the rest of `melonade-shared` (`app/src/main/cpp/SharedNative.cmake`).

Like the app it runs on two main threads, each with its own GL context (shared through SDL): the
emulator thread (`src/EmulatorThread.cpp`, a port of the app's `emulate()`) runs the frames and
hands them over through the app's `FrameQueue`, and the UI thread presents them, both on the main window's monitor's vsyncs
with [frame pacing](README.md#frame-pacing) on (`src/VsyncSource.cpp` waits for them on a thread of its own). A third context is for
the thread that builds the Lua effects' programs (`src/render/EffectBuildThread.cpp`). The desktop's
side of the shared code is `src/DesktopPlatform.cpp` (the core's Platform layer, with
`src/PlatformBase.cpp`, which `tools/jitverify` shares, and the app's `PlatformCommon.cpp`), `src/DesktopEventMessenger.cpp` and
`src/DesktopLog.cpp`.

The renderers are written for GLES 3.2 (`#version 320 es` shaders, GLES-only extensions), so the
window gets a real **OpenGL ES 3.2 context** through the GPU driver's WGL ES profile (NVIDIA, AMD
and Intel all have one) instead of a desktop GL one. The core is compiled against the same Khronos
GLES 3.2 headers as on Android (`gl/khronos`), with the functions loaded at run time by
`gl/pc_gl_loader.cpp`, since Windows has no GLES library to link. Nothing in the renderers changes.
The one exception is a start [from Steam](#the-context-under-steam) in a desktop session.

## Building

`desktop/build.sh`
which leaves `build-desktop/melonade-desktop.exe` with `SDL2.dll` and `gamecontrollerdb.txt` next to it
(`BUILD_DIR=dir` builds elsewhere, for example while that exe is running), and the download in
`build-desktop/release/`: the folder `melonadeDS/` with the exe (stripped of its symbols), `SDL2.dll`, `gamecontrollerdb.txt`,
`licenses/` and `portable.txt`, and `melonadeDS-<version>-windows-x64.zip`, which holds that folder. The folder is deleted and made
new each time, and the script stops when the exe has the repo's or the home folder's path in it. The exe is
a GUI program (no console window); the fonts, the icon and the version info are inside it (`src/resources.rc`; the
version is the app's `versionName` from `buildSrc/src/main/kotlin/AppConfig.kt`, the icon `src/app.ico`, made from the
app's launcher icon by `tools/desktop-icon/make_icon.py`), and so are the app's shaders ([Screen filters](README.md#screen-filters)) and its
built-in backgrounds ([Layouts and backgrounds](README.md#layouts-and-backgrounds)). It needs only system DLLs and `SDL2.dll`.

### Building on Linux

`desktop/build-linux.sh` reads the distro from `/etc/os-release` and checks cmake, ninja, pkg-config, the C and C++ compilers and,
through `pkg-config`, `sdl2` (on new distros from sdl2-compat), `libcrypto`, `egl`, `glesv2`, and the libraries for what Windows has
built in: `libcurl` (HTTP), `libsecret-1` (the saved login and key), `fontconfig` (the CJK fonts), `libwebp` with `libwebpdemux` (WebP
art, an animated one's first frame), `libsystemd` (sd-bus, for the [desktop portal](#the-desktop-portal-on-linux) and [the computer's sleep](#going-to-sleep)), `x11` (the
headers `SDL_syswm.h` includes) and `libdrm` (the display's vblanks, see
[The vsync source on Linux](#the-vsync-source-on-linux)). The C++ compiler must be GCC 13 or newer: the code is C++20 and parses and prints doubles with `std::from_chars` and `std::to_chars` (libstdc++ 11), and
`app/src/main/cpp/RewindManager.h` uses `size_t` without `<cstddef>`, which only libstdc++ 13's headers bring in. The script compiles
the same code once to check. It fetches the three submodules the build uses (`melonDS-android-lib`,
`app/src/main/cpp/enet` and `app/src/main/cpp/mgba`) when they're missing. `--windows` needs the `x86_64-w64-mingw32-` gcc, g++ and windres, and downloads SDL2's
MinGW release into `~/.cache/melonadeDS-deps/`, checked by its SHA-256. It builds but doesn't run the Windows tests. On Debian and
Ubuntu it uses the `-posix` compilers (the win32 thread model's have no `std::condition_variable`). Ubuntu 24.04's MinGW-w64 11.0.1
has no `libonecore.a`, which the core links for the JIT's memory mapping, so there the link fails.

`--install [PREFIX]` runs `cmake --install` for the app's own files (`--component melonade`, so not the enet submodule's library and
headers) into PREFIX, `~/.local` by default: `bin/melonade-desktop`; `share/melonadeDS/` with the menu fonts (`fonts/roboto/`,
`fonts/material-symbols/`, each with its license) and `gamecontrollerdb.txt`; `share/icons/hicolor/256x256/apps/melonade-desktop.png`
(`src/app.png`, the 256 x 256 image of `src/app.ico`); and `share/applications/melonade-desktop.desktop`, which starts the game library.
The menu entry's `Exec=` is the installed binary's full path in quotes (`desktop/InstallDesktopEntry.cmake` writes it at install time
from the prefix), so the menu starts it even when `~/.local/bin` isn't on the session's `PATH`; a prefix with `"`, `` ` ``, `$`, `\` or
`%` stops the install, as the entry would need escapes for them.
The binary finds the fonts and `gamecontrollerdb.txt` in `../share/melonadeDS/` from its own folder, else in the source tree's
`desktop/third_party/` (the path is compiled in), so a build that isn't installed runs from `build-desktop-linux/` as before. On
Linux the profile is `~/.config/melonadeDS` (or `$XDG_CONFIG_HOME/melonadeDS`).

An installed build (one with that `../share/melonadeDS/`) doesn't write next to its binary, as `~/.local/bin` or `/usr/bin` isn't
its own folder: the log (`melonade.log`) goes in the profile folder, the Compute program cache in `$XDG_CACHE_HOME/melonadeDS`
(`~/.cache/melonadeDS`) and F12's screenshots in the pictures folder's `melonadeDS/` (`XDG_PICTURES_DIR` from `user-dirs.dirs`, else
`~/Pictures`). A relative `XDG_CACHE_HOME` or `XDG_CONFIG_HOME` is ignored, as the XDG spec says. Without `HOME` there's no disk cache
(the log says so, and the Compute programs are built at each start) and no F12 screenshots; a cache folder that can't be made is logged
and the run goes on without one. With a `portable.txt` next to the binary all three stay there, as on Windows; `--log` and
`--cache-dir` still win. A scripted run's temporary profile goes when the run ends, and an installed build's log with it: pass `--log` to keep it. A
build that isn't installed keeps them next to the binary in `build-desktop-linux/`, so a scripted run's log is still there after
the run, and each build folder keeps its own Compute cache.

### Building on SteamOS

SteamOS's root is read-only, has no compiler or library headers, and an update drops what was installed there. So when something is
missing on SteamOS, the script runs CMake in a rootless podman container (SteamOS comes with podman); it changes nothing in the
system. The submodules are fetched, and `--test`'s tests and the finished binary run, outside it. The container writes only to the
repo, and those files belong to you. `--install` copies the files to PREFIX outside it, through any folder symlinks there; PREFIX must
be writable, so not `/usr`.

The image, `localhost/melonade-desktop-build`, is Arch's base image moved to SteamOS's own package repos with the host's pacman
settings and keys. It takes 1.5 GB of disk. Its tag is SteamOS's `BUILD_ID` and a checksum of the recipe, so the first build after a
SteamOS update makes a new image, removes the old one and compiles everything again. Valve's repos can be ahead of your SteamOS, so
the image can have a newer glibc or library than the system; the script then prints a warning that names it. If the app doesn't start,
update SteamOS and build again.

To free the space, run this; the next build makes the image again:

    podman images --format '{{.Repository}}:{{.Tag}}' | grep '^localhost/melonade-desktop-build:' | xargs -r podman rmi

An image build that was interrupted can leave a container: `podman ps -a --external` lists it as `archlinux-working-container`, and
`podman rm -f` with its ID removes it.

### The desktop portal on Linux

The Linux build talks to the XDG desktop portal (`org.freedesktop.portal.Desktop` on the session bus, KDE's or GNOME's) through
sd-bus (`src/Portal.cpp`) for three things. The file and folder dialogs are its `FileChooser.OpenFile`, with the Windows dialogs'
titles, filters and start folder; the dialog's parent is the X11 window, and on Wayland it has none (SDL2 gives no xdg-foreign
handle). While it's open the window's events are still read, so the compositor doesn't mark it as not responding; presses, text and
motion are dropped, releases kept. A quit, or the portal leaving the bus, ends the wait; a quit is a cancel. Each call times out after 3 s. `desktop_theme` `system` reads `org.freedesktop.appearance` `color-scheme` (1 is dark) when the theme is applied. A deleted
slot's state goes through `Trash.TrashFile`. Without a portal, or when its dialog fails, the app's own
[file browser](#the-file-browser) opens instead. Response 2 counts as failed only within a second of the call: the portal sends it when
its backend can't start, but GTK's dialog also sends it when its window is closed. The theme is light and a slot is deleted for good. The log says which.

## Tests

It's a console program with the app's Kotlin tests ported for the desktop's pure logic: the WideMelon
camera (`src/camera/`: `WideCameraTest`, `WideCameraControllerTest`, `LookAroundTest`, `FrameGuardTest`, `WidescreenLaunchCameraTest`,
`LuaWideCameraRequestsTest`), the screens' placement (`src/layout/LayoutGeometry`: `ScreensDrawingTest`), what each effect pass draws (`src/render/PassRegions`: `PassRegionsTest`), the Lua scripts' side
of the app (`src/lua/`: the header parser, options, folder content and sync, saved data, the arbiters) and the game settings' script list
(`RomConfig`), a game's crest, tint and blurred cover (`src/ui/`: `CrestPattern`, `GameTint`, `CoverBackdrop`), with the same expected values, plus the RetroAchievements client's pure parts (`src/achievements/AchievementsLogic`: the
console's memory as `rc_client` reads it, the ping's rich presence shim, the events' copies, the badges' file names and the popups'
titles), which need only `rc_client.h`'s types. It's built from those sources alone, with no window, GL or core, and lives in `tests/` (a tiny harness in
`tests/Test.h`, no test library).

The core's Vulkan renderer is tested there up to its draw list, which has no Vulkan in it. What needs a GPU is in `tests/gpu/`, a program
of its own that only builds by name: `cmake --build build-desktop --target vktest` (`build-desktop-linux` on Linux). `MELONADE_VK_GPU` picks the GPU by its number; on
Linux `DRI_PRIME` has to move OpenGL to the same one. The tests also check for messages of the Vulkan validation layer when it's
installed; with `VK_ADD_LAYER_PATH` set to its folder they know it's there. `RendererTests` runs the whole renderer on a console without a game. The
target `vkreplay` (`tools/vkreplay/`) draws a dumped 3D frame with Vulkan and compares it with OpenGL's images.

## Running

### Console output

It's a GUI program: started from bash or cmd it writes to their
console (test runs only: `--hidden`, `--frames`, `--ui-script`, `--verbose`, `--help`; a run to play lets go of the console, so
Ctrl+C there can't end the game), or to the files it's redirected to (`> out.txt 2> err.txt`, as the `logs/` scripts do).
Windows PowerShell treats a GUI program differently: it neither waits for it nor redirects `>` or `*>`
(the file stays empty), but it does both when the output is piped, so use
`& .\melonade-desktop.exe ... 2>&1 | Out-File out.txt`, or
`Start-Process -Wait -NoNewWindow -RedirectStandardOutput out.txt -RedirectStandardError err.txt`.

### Save file and BIOS

FreeBIOS and a generated firmware are used unless `--bios DIR` points at `bios9.bin`, `bios7.bin`
(and `firmware.bin`). The save goes next to the ROM as `.sav` unless `--sav` says otherwise (an empty
one is made if it's missing, as the app does, and the app's `SaveManager` writes it; `--sav` is for the command line's game
only, and in a test run, with its temporary profile, a game without one gets a copy of its save there), and the
Compute program cache and log (`melonade.log`) next to the exe.

A save is written to a new file next to the old one (`<save>.<process id>.tmp`), put on the disk, and then renamed over the old one, so
a crash or a power cut leaves the old save or the new one, never a cut one. A link to a save stays a link. On a full disk the old save
stays and the write is tried again until there is room, or until the game closes. The save is written in place, as on Android, only when
the folder or its file system refuses the new file or the rename. On Windows a program that has the save open, such as a virus scanner
or a backup, can refuse the rename too, so it's tried again for 0.2 s first. One that lets nobody else write the save is waited for as long,
and nothing is written while it still does.

An app that is killed during a write leaves that new file behind. The game's next start on this computer settles it, once the file is ten
minutes old and no process has its id: it's deleted when it's empty, cut or the same as the save, and becomes a [save backup](#save-backups)
of its time when it's whole and different, as it may be newer. The save itself stays as it is. A leftover on a network drive or one that
can't be judged stays too. The same goes for the GBA slot's save, and for the new file of a backup's write (`<backup>.tmp` in
`save-backups`, judged by its age alone), which becomes the backup it was to be.

A save that is there but can't be read stops the start with a message, or leaves the GBA slot empty with one: the game would take it for an
empty save and write over it. A GBA slot that stays empty for another reason (its ROM is missing or damaged, or its save can't be made)
says so too.

A pause, loading a state, a rewind, a reset or the game's end in the middle of a save lets the game finish it first, at full speed and for 8 s at
most; for all but a pause a toast tells when that takes over half a second (`EmulatorThread::PostAfterSave`). A `--ui-script` hold doesn't wait.

A save that can't be written shows a toast, and another one once it's written after all. A game that ends (Exit game, Quit, the window's
close button, or the core stopping it) has its save written first; when that fails, a dialog names the file and offers another try or to
stop without it, and Back goes on with the game, unless the core stopped it. A test run (`--hidden`) that is closed from outside,
or ends by `--frames` or its script, doesn't ask.

### Firmware

Without a dump of your own the DS starts with a generated firmware (`src/FirmwareProfile.cpp`): Settings > BIOS and firmware > Internal
firmware settings has the player it tells games about, the app's settings. Nothing changed, it's the core's own firmware, with the
nickname melonDS. A profile made from now on gets a random MAC address at its first start and keeps it (never in a run with `--hidden`, `--frames` or
`--fixed-time`, which has to repeat); an older one stays with the
core's fixed one, as a changed address makes games think they're on another DS, which can upset their timed events.

What a game writes into the firmware is kept in the profile folder (`src/FirmwareStore.cpp`), a second after the last change and at the
game's end: the generated firmware's Wi-Fi settings in `wfcsettings.bin`, the app's file, and for a dump its Wi-Fi settings and user data
in `firmware-ds-XXXXXXXX.bin` or `firmware-dsi-XXXXXXXX.bin`, named by the dump's CRC-32. They're laid over the dump at each start, and
`firmware.bin` itself is only read. A damaged file is left out (`wfcsettings.bin` keeps its intact access points, and the damaged one stays as `.bad`), and one that can't be written is
given up on until the next change or the game's end, with a toast, so neither holds up a start or the computer's sleep. The DSi's `nand.bin` is the console's storage, which a DSi game writes to.

**Boot DS firmware** and **Boot DSi firmware** in the library's More menu start your own firmware without a game. They need the BIOS folders
of the settings, whether Use custom BIOS and firmware is on or not. No save, backup, state, rewind, cheat, script or play time goes with it.

### Wi-Fi

The DS's Wi-Fi goes through melonDS's user-mode network (Slirp), as in the app: the DS sees the access point melonAP and reaches the
internet through the computer, with no rights or setup. A game online can also reach this computer's own services (as 10.64.0.1) and the
home network, as on Android. It runs on a thread of its own (`src/NetSetup.cpp`), which starts with the DS's first
packet, as a name lookup without an answer can take many seconds; a stopping game waits 0.3 s for it at most. `--no-sync` and hidden runs
have no network; the test switch `MELONADE_TEST_WIFI=1` gives them one.

### Local multiplayer

The Multiplayer page (`--open pause/multiplayer`, DS games only, not the firmware) hosts a session or joins one, found in
the network or by the host's IP address. The session is the core's `LAN` (`src/net/LAN.cpp`), so melonDS's own PC app can take part. The
page is `src/ui/MultiplayerScreen.cpp`, its logic `src/Multiplayer.cpp`. A session ends with the game.

- The host's firewall must allow UDP 7063 (the search) and 7064 (the game). Guests need 7064 too when three or more play and a guest
  creates the game's room, as guests then talk to each other directly.
- Several copies on one PC work when the copy that hosts the session also creates the room in the game: only one copy can have port 7064.
- While a session is on, or the DS is online, fast forward, rewind and loading states are refused. Saving a state works.
- A paused host stops its guests' games too.

### Adaptive 3D

The app's setting, on the shared code (`MelonInstance::updateAdaptive3D`): half and third rate always draw every second or third 3D scene,
and Auto only once the emulator thread can't hold full speed, never while fast forwarding or in the first frame after a pause. OpenGL,
Compute and Vulkan only. `--set Adaptive3D=N` sets the core's switch, which the setting's modes write over.

### Save backups

**Save backups** (`src/SaveBackups.cpp`, its rules in `src/SaveBackupNames.cpp`): the app's (`SaveBackupManager.kt`), with its folder, names,
rules and settings, so both apps can share one save folder. `Game.sav` is copied to `save-backups/Game.sav.20261119-114707.bak` next to
it before the core opens it at a game's start, and after each savestate load (`--state`, `--at`, the slots, the hotkey and Lua's
`melon.state.load`). A load first writes what the game had saved, and the backup is made before the game runs on, so nothing writes the
`.sav` meanwhile. A save equal to the newest backup isn't copied again, an empty one never, and one that can't be read whole makes no backup.
The oldest beyond "Backups to keep per game" go when the next one is made. A backup that fails is only logged (`save backup: ...`), and
the game starts all the same. The save is the one in use: `--sav`'s, or a test run's copy in its temporary profile. The GBA slot's game
has none, as in the app.

A game's settings list its backups with their dates and sizes, read off the UI thread. A chosen one is restored once asked: the current
save is backed up first, or nothing is changed, and the backup then replaces it in one step (a temporary file and a rename). Each is put on
the disk itself before the next step, so a power cut can't take both. It's refused while a game uses that save, and a game doesn't start
while its save is being restored: a toast says so. A save that is a link stays one, as the file it leads to is replaced; nothing is restored
through a link that leads nowhere or to something that can't be read. A save state's file is written through a link the same way. A game
doesn't start with such a save link either, since it would make a new, empty save where the real one belongs (a drive that is away).

## Command-line flags

The long notes of the flag rows in [README.md](README.md#command-line-flags).

### `--wide-camera`

Syntax: `--wide-camera on|off`, `--wide-camera-max W|max`, `--wide-camera-zoom Z`

The [WideMelon camera](README.md#widemelon-camera) for the run, over the game's settings and never stored: on or off (it needs `--wide` or the game's widescreen or EXPAND), its widest view (an even 256-768, `max` 768), and the zoom it starts at (1-3, 1 native; clamped to the widest view).

### `--wide-look`

Syntax: `--wide-look L,R,T,B`

`-205,205,0,0` is a pan to the right end with a 342 wide view. The camera asks for nothing itself meanwhile. The window shows the part of the view that's centered on the native screen, so check the whole of it with `--screenshot`.

### `--wide-shift`

Syntax: `--wide-shift X,Y`

Debug, OpenGL, Compute and Vulkan: the core's view shift (`SetViewShift`), the native 256 x 192 moved X columns right and Y rows down inside the `--wide` / `--wide-margin` view, so it starts at column (W-256)/2+X and row M+Y of the top half (clamped to the view), on top of the sun guard band's own shift. The window shows the most of the view that's centred on the native screen (`frameGuardFor`), so check the whole of it with `--screenshot` or `--depth-raw`.

### `--lua-script`

Syntax: `--lua-script FILE.lua`

A Lua script the command line's game runs instead of its own scripts, for the run only (never stored; repeatable, in order), as the app runs a game's scripts ([Lua scripts](README.md#lua-scripts)): the first one's folder gives them their modules and images (`require`, `melon.image.load`), their `melon.storage` is kept with the game's, and options changed meanwhile aren't saved. A script that can't be read is reported as switched off.

### `--tilt-shift`

Syntax: `--tilt-shift TOP,BOTTOM,CENTER,WIDTH,RADIUS[,SATURATION,CONTRAST[,COLOR]]`

The Lua tilt-shift's passes over the top screen, for tests, over any script's tilt-shift for the run: the blur's strength above and below the sharp band (0-1), the band's center and width (fractions of the screen's height), the radius in DS pixels (up to 64), and the color boost with what it follows (the app's `TiltShift`).

### `--bloom`

Syntax: `--bloom STRENGTH[,THRESHOLD,RADIUS[,VIGNETTE,SIZE]]`

The Lua bloom's and vignette's passes over the top screen, for tests, over any script's bloom for the run (as `--haze`, `--dof`, `--shade` and `--sun` are over the scripts' haze, depth of field, shading and sun), clamped as `melon.screen.bloom` and `vignette` clamp them: the glow's strength (0-2), the luma it starts at (0-1, 0.7 left out) and its radius in DS pixels (0-8, 3), then the vignette's strength (0-1) and where it starts as a fraction of the half-diagonal (0-1, 0.6); both strengths at 0 is none (the app's `Bloom`). As Lua's default `only_3d`, only the 3D glows, not 2D drawn over it such as text boxes: the glow asks the core for each frame's depth, which only `--renderer gl` and `vulkan` hand out, and without it every bright pixel glows. Only `--window-shot` shows them.

### `--bloom-lights`

Syntax: `--bloom-lights [THRESHOLD[,STRENGTH]]`

With `--bloom`, bloom's `lights = true`: the pixels of the light textures (`--light-textures`, flag 32) glow by their brightest channel from THRESHOLD (0-1, 0.65) at STRENGTH times the rest of the glow (0-4, 1), and those at least THRESHOLD bright stay lit under `--shade` and `--sun`. The value is optional: the next argument is only taken when it's a whole THRESHOLD or THRESHOLD,STRENGTH. Asks the core for each frame's depth, as `--bloom` does, and does nothing without it.

### `--haze`

Syntax: `--haze STRENGTH[,START,FALLOFF[,RRGGBB]]`

The Lua haze over the top screen's 3D, for tests, clamped as `melon.screen.haze` clamps it: how far the farthest 3D goes towards the color (0-1), the raw depth where it starts and how far past that it reaches full strength (0-1, 0.9968 and 0.0008, tuned for Pokémon White's field), and the color as hex RRGGBB (DCE6F0). 2D over the 3D and what's behind the 3D stay as they are. It asks the core for each frame's depth, which only `--renderer gl` and `vulkan` hand out; without it there's no haze. Only `--window-shot` shows it.

### `--dof`

Syntax: `--dof STRENGTH,RADIUS[,RANGE,FALLOFF[,FOCUS_X,FOCUS_Y[,FOCUS_DEPTH]]]`

The Lua depth of field's passes over the top screen, for tests, clamped as `melon.screen.depth_of_field` clamps them: its strength (0-1) and radius in DS pixels (0-12), the sharp range around the focus and the falloff past it relative to the focus's distance from the camera, as `|1 - s / d|` (0-1, 0.045 and 0.33), and the focus point in DS pixels of the top screen (128,96) or a focus depth (0-1) instead. With `--focus-textures` and no focus depth it focuses on those textures' biggest polygon, and the point is the fallback. It asks the core for each frame's depth (`MelonInstance::setDepthWanted`), which only `--renderer gl` and `vulkan` hand out. Only `--window-shot` shows it.

### `--shade`

Syntax: `--shade STRENGTH[,RADIUS,RANGE[,RRGGBB]]`

The Lua shading over the top screen's 3D, for tests, clamped as `melon.screen.shade` clamps it: how far the most shaded pixels go towards the tint (0-1), the radius in DS pixels the depth is blurred over (1-16, 8), how much farther than that blurred depth a pixel is when it's fully shaded in raw depth (0-1, 0.0008, tuned for Pokémon White's field), and the tint as hex RRGGBB (33384F). 2D over the 3D and what's behind the 3D stay as they are. It runs before `--dof`, which blurs it with the rest. It asks the core for each frame's depth, which only `--renderer gl` and `vulkan` hand out; without it there's no shading. Only `--window-shot` shows it.

### `--sun`

Syntax: `--sun STRENGTH[,LENGTH,STEPS,BIAS[,SOFTNESS[,RRGGBB[,DX,DY,DZ[,UX,UY,UZ[,NEAR]]]]]]`

The Lua sun shadows over the top screen's 3D, for tests, clamped as `melon.screen.sun` clamps them: how far shadowed pixels go towards the tint (0-1), how far the march reaches in the camera's view-space units (1-1024, 96) in how many steps (1-128, 64), the bias in units (0-64, 1), the softness in DS pixels (0-8, 1.5), the tint as hex RRGGBB (33384F), the direction towards the sun (0.50,0.83,0.26) and the world's up (0.0006,0.607,0.794) in view space, both normalized, and how far from the camera 3D has to be to cast, in units (0-1024, 0: everything casts) (defaults tuned for Pokémon White's field). The core gets the direction and up as well and draws the characters' own shadows into the depth's flags (flag 16), as `melon.screen.sun` has it. 2D over the 3D and what's behind the 3D stay as they are. It runs after `--shade` and before `--dof`, which blurs it with the rest. It asks the core for each frame's depth, which only `--renderer gl` and `vulkan` hand out, and needs the frame's depth camera (`--camera-shown` shows it); without either there are no shadows. Only `--window-shot` shows it.

### `--sun-guard`

Syntax: `--sun-guard G`

`--sun`'s guard band, as `melon.screen.sun`'s `guard` asks for it (`MelonInstance::setFrontendSunGuard`): while `--sun` is on and no script's sun is, OpenGL and Vulkan render G more DS pixels past the sides of the top screen the sun's march can leave it through, as columns on the left or right and rows above or below (0-128, rounded up to even on each side unless all four are guarded, kept within WideMelon's 768 wide and 128 margin rows around `--wide`'s view; above `--scale 4` each side gets G * 4 / scale rounded up to even, at most G, so 64 is 44 at 6x and 32 at 8x, as `sunGuardForScale` has it), which the filters and the sun's march take in but the window doesn't show, so casters just off screen still cast. The sides come from the sun's direction and the last frame's valid depth camera (all four until there is one); a `SUNGUARD left right top bottom` line on stderr gives each change. Each frame carries its own (`Frame::topScreenGuard`, per side), which the window crops and the output cap leaves out. A side's lower guard only applies after 3 s, as the script's does.

### `--depth-shot`

Syntax: `--depth-shot FILE.png`

When `--frames` or `--ui-script` ends the run, the last frame's top screen depth (OpenGL and Vulkan only; the core's depth for the Lua post effects, asked for by this flag alone) as a grayscale PNG: the 3D from near (dark) to far (light) over the range it covers, 2D on top black, transparent 3D white. It prints the depth range, how many distinct depth values the 3D has (and how many of them 16 bits would tell apart), and how many pixels carry each flag.

### `--depth-raw`

Syntax: `--depth-raw FILE.png`

The same frame's depth texture as it is, top row first, for scripts: RGB the 24-bit depth (high byte in R), A the flags (1 2D on top, 2 transparent 3D, 4 W-buffered, 8 drawn under another camera than the frame's, such as White's characters, 16 in such a character's sun shadow while `--sun` or `melon.screen.sun` is on, 32 drawn by a light texture's polygon from `--light-textures` or `melon.gpu.light_textures`, 64 with 1 and depth 0 drawn by a UI texture's polygon from `--ui-textures` or `melon.gpu.ui_textures`). Asks for the depth as `--depth-shot` does, and prints a `depth camera:` line with the camera that frame came with, as `--camera-shown` writes it.

### `--camera-dump`

Syntax: `--camera-dump FILE`

Debug: a JSON line per 3D scene the core latches, with the scene's polygon count, each projection matrix (raw 20.12, in the DS's order, which is OpenGL's column-major one) and viewport (x0, y0, x1, y1, width, height, y0 the bottom row) its polygons were built under with how many polygons each, the polygons past the core's table of 16, and the one the core picked for the depth (`pick`, an index into `uses`, -1 for none) with whether it's `valid` (`GPU3D::SetCameraLogging`, off otherwise).

### `--camera-shown`

Syntax: `--camera-shown FILE`

Debug: a JSON line per newly presented frame with the depth camera it came with (`FrameView`, as the app's `PresentFrameWrapper.depthCamera`): `seq` the frame queue's sequence, `top` the top screen's width, margin rows and sun guard band's left, right, top and bottom in DS pixels (`Frame::topScreenWidth`, `topScreenMargin` and `topScreenGuard`), `depth` whether the frame has depth, `valid`, `proj` the projection's 16 floats column-major (GLSL's `mat4` of them times the view-space position is the clip position) and `vp` the viewport's left, top, width and height in DS pixels from the native top screen's top-left corner. The core's `DepthCamera` in `GPU3D.h` says how to rebuild positions from them. While the [WideMelon camera](README.md#widemelon-camera) shows a window, `wide` is that window of the shown frame (show width, frame width, x, width, frame height, y, height, and how far the frame's middle is right of and below the native screen's, in DS pixels) and `wings` the frame's top screen lines with 3D wings.

### `--list-textures`

Syntax: `--list-textures FILE`

Debug: a line per texture of each frame the OpenGL or Vulkan renderer draws (`Renderer3D::SetTextureListing`): the frame, its content hash (what `--hide-textures`, `--light-textures`, `--ui-textures`, `--focus-textures` and `melon.gpu.hide_textures`, `light_textures`, `ui_textures` and `focus_textures` take), its TexParam without the repeat, flip and transform bits, its TexPalette, format and size, how many polygons used it and how many were translucent, the first one's alpha and polygon ID, and the polygons' box in the frame's 3D pixels, with `hidden` when the hidden textures left them out, `light` when the light textures marked them, `ui` when the UI textures did and `focus` when the focus textures listed them. White's blob shadows are the 16x16 format 2 texture drawn at alpha 19, ID 2, and its speech bubble tails the 8x8 format 3 one at ID 63.

### `--light-textures`

Syntax: `--light-textures HASH,...`

The OpenGL and Vulkan renderers flag the pixels these textures' polygons draw as lights (flag 32 in the depth's flags, see `--depth-raw`), as `melon.gpu.light_textures` has it (hex content hashes from `--list-textures`, at most 64); a script's own list wins over it. White's lit windows at night are `84D7B868`.

### `--ui-textures`

Syntax: `--ui-textures HASH,...`

The depth hands the pixels these textures' polygons draw over as 2D on top (depth 0, flags 1 and 64, see `--depth-raw`), as `melon.gpu.ui_textures` has it, so every depth effect leaves them and takes nothing from them (hex content hashes from `--list-textures`, at most 64; OpenGL and Vulkan only); a script's own list wins over it. White's speech bubble tails are `BE2606E4`.

### `--focus-textures`

Syntax: `--focus-textures HASH,...`

`--dof` focuses on the polygon of these textures that covers the biggest box on screen, as `melon.gpu.focus_textures` has it (hex content hashes from `--list-textures`, at most 64; OpenGL and Vulkan only), eased from scene to scene and held 8 frames once it's gone; a script's own list wins over it, and `--dof`'s focus depth over both. White's female player is `A762276B`.

### `--layout`

Syntax: `--layout NAME|ID`

The [layout](README.md#layouts-and-backgrounds) for the run, over the game's own and the settings' (never stored): a layout's name in any case or its id from `layouts.json`, `default` (the app's Default), or the desktop's `vertical`, `horizontal`, `top`, `bottom`; an unknown one lists them and quits. It also means the screens together, unless `--detach` is given too (then it's the layout for when they're together again, and its detached windows' layouts).

### `--open`

Syntax: `--open SCREEN`

Open a menu screen at the start: `library` (or `start`), `library/details` or `library/settings` (the first game's details or game settings once the scan is done), `library/settings/mods` (its Mods tab, at the Lua scripts), `pause`, `pause/save`, `pause/load`, `pause/layout`, `pause/mods`, `pause/mods/options/ID` (a script's options by its id, from 0), `pause/cheats` (the running game's cheat folders; not in hardcore), `cheats` (the games with cheats), `pause/multiplayer` (the Multiplayer page; DS games only), `pause/achievements` (the RetroAchievements list, once the game's achievements have loaded, or after about 600 frames when they don't), `settings` (its menu), `settings/video` (or `display`, `controls`, `audio`, `performance`, `library`, `saves`, `achievements`, `cheats`, `emulation`, `appearance`: the page that has them now, see [Settings screen](#settings-screen)), `settings/achievements/login` (the RetroAchievements login panel; not with `--no-ra`), `layouts` (the global layout's list), `layout-editor` (the [layout editor](README.md#layout-editor) on the layout in use), `layout-editor/new`, `layout-editor/ID` (a custom layout by its id), `input`, `keyboard`; with a game, once its first frame is shown.

### `--state`

Syntax: `--state F`

Load a savestate after the reset (a DS game takes DS-mode states only; point `--sav` at a copy, the state replaces the save). A GBA game takes only GBA states of its own ROM (`GbaStateFile`), and its clock is always the computer's. States from the app and from `--at F:save=` load the app's way (`MelonInstance::loadState`, which also sets the RTC again); older desktop states without the RetroAchievements section load as the core's part.

### `--rom-config`

Syntax: `--rom-config KEY=VALUE`

Over the booted game's own settings for this run, never stored: `console=default|ds|dsi`, `mic=default|none|blow|device`, `gba-slot=none|gba-rom|rumble-pak|memory-expansion|motion-pak-homebrew|motion-pak-retail`, `gba-rom=FILE.gba`, `name=TEXT`, `layout=ID|global` (like `--layout`, a layout picked while it holds stays in the run), `key-mapping=ID|default` (a [profile](#key-mapping-profiles)'s id in `input_profiles.json`; one picked while it holds stays in the run too), and the widescreen fields by the app's names: `wideViewWidth=W|off|default` (`off` holds against `widescreen_default`), `wideCamera=on|off`, `wideCameraMaxWidth=W|default`, `wideCameraReturnToCenter=on|off`, `wideCameraZoom=Z|default`, `wideCameraZoomOnText=on|off`, and `gbaExpand=on|off` for a GBA game; repeat it for more. The `--wide` flags beat it.

### `--fixed-time`

Syntax: `--fixed-time [YYYY-MM-DD[THH:MM[:SS]]]`

The RTC starts at that date and time (2000-2099) instead of now, so runs can be compared; the bare flag starts it at 2026-01-01 12:00. A loaded state sets it again. Games that follow the clock change with it: Pokemon Black and White's day and night, and their seasons by month.

### `--metadata-base-url`, `--thumbnails-base-url` and `--dat-url`

Syntax: `--metadata-base-url URL`, `--thumbnails-base-url URL`, `--dat-url URL`, `--gba-thumbnails-base-url URL`, `--gba-dat-url URL`

The sync's hosts for this run (a local test server): `URL/dorequest.php`, `URL/API/API_GetGame.php` and `URL/Images/...` in place of retroachievements.org and media.retroachievements.org; `URL/Named_Boxarts/<name>.png` and `URL/Named_Titles/<name>.png` for the DS games' libretro thumbnails; their DAT's address. The two `--gba-` flags are the same for GBA games, which otherwise use the real hosts.

### `--frames`

Syntax: `--frames N`

Quit after N frames and print frame time stats: the game's frames, plus the UI's while no game frame runs (the start screen, a menu over the paused game), how many presented frames had a screen at 1x (GPU::Comp1x), and with [frame pacing](README.md#frame-pacing) on, a `pacing` line.

### `--screenshot` and `--window-shot`

Syntax: `--screenshot F.bmp` / `--window-shot F.bmp`

Save the last frame (internal resolution) / the window, menus included, when `--frames` or `--ui-script` ends the run; detached, the windows as `F_top.bmp` and `F_bottom.bmp`. The window shot has the Lua drawings; the frame only with `video_lua_drawings_in_state_pictures` on, as the app's save state pictures.

### `--at`

Syntax: `--at F:key=KEY`

A hotkey before frame F, as if typed in the main window (`key=F9`, `key=ctrl+r`); what it changes is saved as when typed.

## Settings

### Run-only settings

Options that set a setting (`--renderer`, `--scale`, `--filter`, `--linear`, `--deband`, `--ds-colors`, `--screen-shadow`, `--vsync`,
`--frame-buffer`, `--smooth30`, `--no-audio`, `--detach`, `--rom-folder`, `--setting`, `--lua-script`, `--lua-option`) apply to that run only and are never written; a hotkey that changes one of
them during that run changes it for the run only too. Hotkeys change and save the others. `--layout` and `--background` are the run's
too: a layout picked while one is given (F2, the pause menu) changes the run's, and nothing is stored. `--layout`
also means the screens together for that run, unless `--detach` is given too.

### `input_layout_id`

The global [layout](README.md#layouts-and-backgrounds) (the app's key; default the app's Default, `00000000-0000-0000-0000-000000000000`); F2 and the pause menu change it when the one in use is the global one. Before it's set, an older profile's `desktop_layout` (`vertical`, `horizontal`, `top`, `bottom`, which the desktop no longer writes) still picks that arrangement.

## Menus

Dear ImGui (`third_party/imgui`) with its SDL2 and OpenGL3 backends, drawn into the main window after
the game frame; with detached screens the second window shows only its screen. Nothing is drawn while
no menu, toast or keyboard is up, so the window shows the game exactly as before. The screens are in
`src/ui/`, one file each, on a small stack (`ui/Ui.cpp`): Back closes the top one.

### Look

**Look**: the app's Terminal look (`ui/common/terminal/` in the app, `src/ui/Terminal*` here): the colors of `TerminalColors.kt`, light,
dark and manila (`desktop_theme`), in the accent of `terminal_accent`. Titles are in Jersey 10, whose pixels are always whole pixels of the
screen, so its sizes go in steps; the rest is JetBrains Mono. `terminal_effects` says how much moves; idle menus aren't drawn. The
RetroAchievements popups keep the app's older look (Material 3 colors, Roboto), as in the app. Laid out for 1280x720 and scaled with the
window (a 1080p TV is 1.5x), never smaller than the monitor's own scale; a narrow window gets fewer columns.

### Menu input

**Input**: keyboard (arrows, Enter, Esc or Backspace = back, Delete = clear, Y, I and M = the controller's Y, Select and
Start, X = its X where that only clears a search, Q/W or Page Up/Down = tabs), mouse, and
controllers (D-pad or left stick, A = choose, B = back, X = clear, Y and Select = what a screen's hints say, L/R = tabs, Start or
Guide = back to the game, or with no game the library's menu), A and B where each pad's face layout puts them.
While a menu is open the game is paused and gets no input; keys and buttons held when it closes stay
away from the game until they're released. The F-key hotkeys still work in the menus.

**Dragging** with a finger or the left mouse button scrolls every list and page (`src/ui/DragScroll.cpp`), and a row of tabs too wide for
its place sideways. Past 12 reference pixels it's a drag, which presses nothing; a flick goes on for a moment, except with
`terminal_effects` `off`, and a press on that list only stops it. Sliders and scroll bars are dragged themselves. A window with ImGui's
`NoScrollWithMouse` is left out, and a row with its own sideways scroll takes part through `DragScroll::Strip`.

### Game details

**Game details** (`src/ui/GameDetailsScreen.cpp`; Select, `I`, or a click on DETAILS in the library): the game's art or crest, title and
developer, Play (a zip or 7z says it's unpacking meanwhile) over Game settings, and the facts: what RetroAchievements says, when it was
last played and for how long, game code, region, size, file, folder, RetroAchievements hash and its game settings that aren't the default, then where the
details and the art came from. The facts are beside the buttons in a window wider than tall, else under them; Down from Game settings
scrolls them. Back goes back to the game. Play and Game settings only take a press that began on this screen, so the press that opened
it can't start the game (the app's `CarriedOverKeyFilter`).

### Game settings

**Game settings** (`src/ui/GameSettingsScreen.cpp`; from the details, the library's buttons for it, or holding confirm or
the mouse on a game for half a second, the app's long press): the app's ROM settings for what the desktop applies when the game
boots. The game's art or crest, its name and PLAY (which has the focus; Start presses it from anywhere) are over two tabs, switched with
L / R. Configuration has Display name (the on-screen keyboard; X goes back to the banner's title), Boot system (Default, which follows
Settings > BIOS and firmware > Console, DS or DSi; locked to DSi for a DSiWare title, as the app does), Double CPU speed (off by default, no effect in DSi mode; the emulated ARM9 runs at twice its clock from the game's start, for games that slow down) and GBA slot (None by default as in the app, GBA
ROM with its file through the file dialog and its save next to it as `--gba` does, Rumble Pak, Memory expansion, or a [Motion Pak](#motion-pak), Homebrew or Retail; the file is
kept while another slot is chosen), Layout (the game's own, the app's `layoutId`, or "Use global layout", its default; the list as
in Settings), Key mapping (Default, or one of the [profiles](#key-mapping-profiles)), Microphone source (Default, which follows Settings > Audio, or the game's own), [Save backups](#save-backups) and Reset to defaults, for both tabs. Mods has Widescreen (the app's Mods tab section, its rows, words and options: Use widescreen, which turns on at `widescreen_default`'s ratio, else 16:9, and shows as on while
that default applies; switched off, the game stays off whatever the default is; its
Aspect ratio, 16:10, 16:9, 20:9 or 21:9; Camera, and while it's on Zoom out up to, the widths past the shown one of 426, 448, 512, 640
and 768, with the app's note when the stored one isn't wider, Return to center when moving and Auto zoom in on text; with the
software renderer in the settings, the app's note that it shows the normal width, the width kept for OpenGL and Compute; the app's
wide layout pick is left out, as the desktop picks its layouts its own way), Lua scripts (see Mods below).
They're kept by the ROM's
RetroAchievements hash, so they survive the file being moved or renamed and every copy of the game shares them (by path for a ROM
rc_hash refuses). Changes are stored at once and apply the next time the game starts, from the
library or the command line. The command line beats them: `--rom-config` for the run, then `--console`, `--arm9-double`, `--gba` and the `--wide` flags.
`--open library/settings` opens the first game's, `--open library/settings/mods` its Mods tab with the focus on the script folder.
PLAY only takes a press that began on this screen, as on the details.

A GBA game's Mods tab has the Lua scripts and, for a game it knows, [EXPAND](#expand-in-a-window) with its Camera, Return to center when moving and Auto zoom in on text, and its Configuration only the display name (X goes back to RetroAchievements' title or the file name), Key mapping, Save backups and Reset to
defaults. Its settings are kept by the MD5 of the whole ROM.

### Launch card

**Launch card** (`src/ui/LaunchCard.cpp`, its times and places in `src/ui/LaunchCardLayout.cpp`), the app's: with Effects on Full, a game
that starts from the menus shows its crest on its color. The card holds, splits at the hinge, and its halves move and grow to where the
game shows its screens, each in its own window when they're detached; a one-screen layout gets the whole card. It only follows the start
and holds nothing back: with the game's first frame it goes the rest of its way in 250 ms at most and closes over the running game. It's
cut short when the screens turn out to be somewhere else, when a menu opens over the game, or when no frame comes within 3 seconds. The
start itself keeps the UI thread busy for 30 to 70 ms, within the time the card holds still. A zip or 7z has its unpacking box first.

A game from the command line has the card too, as a game another program starts has it in the app. Test runs (`--hidden`, `--frames`,
`--ui-script`, `--verbose`) and `--unthrottled` have none, as it would make their pictures vary; the environment variable
`MELONADE_TEST_LAUNCH_CARD=1` asks for it.

### Pause menu

**Pause menu** (the Pause binding: Esc, Guide, or Select + Start held; `src/ui/PauseScreen.cpp`), the app's: the game's last frame in two
inks, cut into strips (`src/ui/FrozenFrame.cpp`), beside the menu, or over it in a window narrower than 600 or taller than wide
(`src/ui/PauseLayout.cpp`). The menu shows at once, and the frame comes in a pass or more later. L / R switch the tabs, B goes to the Game tab
first and then resumes, and Start resumes.

- **Game**: Resume, Save state and Load state (the States tab in that mode, on the quick slot or the newest state), Rewind (while it's on:
  the [rewind window](#rewind) in the menu's place), Swap screens (which resumes), Exit game, and the quick slot and slots 1 to 3: a used one loads, an empty one opens the States tab on it.
- **States** (`--open pause/save`, `pause/load`): see [Save state and Load state](#save-state-and-load-state).
- **Tools**: [Cheats](#cheats) (not in hardcore), Mods (while the game runs [Lua scripts](README.md#lua-scripts)), Achievements (while it has some), the
  [performance overlay](#performance-overlay)'s switch, [Key mapping](#key-mapping-profiles) (the game's own, not over the firmware), Detached screens (not in SteamOS Game Mode), Layout (the list of layouts, the one in use marked; a pick is stored where that one came from: the game's own layout,
  the run's `--layout`, or the global one, and a line over the list says which), Edit layout (the [layout editor](README.md#layout-editor)
  on the layout in use; "New layout from this one" for a built-in one).
- **System**: Settings, Reset, Exit (to the library), Quit melonadeDS.

A screen opened from the menu goes back to the tab it was opened from. Over the [firmware](#firmware) there is no States tab, nor the Game tab's
states and rewind.

### Mods

**Mods** (the app's Mods tab and its pause menu dialogs, `src/ui/GameSettingsScreen.cpp`, `src/ui/ModsScreen.cpp`, the shared option
controls in `src/ui/LuaOptionControls.cpp`): a game's Mods tab has a Lua scripts section after Widescreen: Script folder (the Windows
folder picker; another folder starts the script list over, the same one keeps the switches), Remove folder, a row to pick the folder
again when it can't be read, then each `.lua` file at the folder's top with its description (and how many option lines were skipped)
and its switch. Under a switched-on script with options are its options: a switch, a slider (Left / Right move a step, the mouse drags
it), a choice (Left / Right go through the values, confirm opens the list) or a layout ("Don't change" or one of the layouts, from a
list), under the header's section headings. A script that saved data has "Saved data: N KB", which clears it once asked. The list is
brought in step with the folder when the screen opens, and the changes apply when the game next starts. In the pause menu, Mods lists
the session's scripts with their description or why they're off (an error, switched off, or why the file couldn't be read, which can't
be switched on) and a switch that stops or starts one for this session only; Options opens a script's options, and Save and restart
saves them to the game's settings and restarts it with them. `--open pause/mods` and `--open pause/mods/options/ID` (a script's id,
from 0 in the list's order) open them over a running game.

### Cheats

**Cheats** (the app's cheat screens; `src/cheats/`, `src/ui/CheatsScreen.cpp`, `src/ui/CheatFormScreen.cpp`, `src/ui/CheatImportScreen.cpp`)
are Action Replay codes for DS games, and GameShark, Action Replay, CodeBreaker and address:value codes for GBA games. They belong to a DS
game by the game code and the checksum of the ROM's header (the CRC32 of its first 0x200 bytes, without the last inversion), so another
region or revision has cheats of its own. A GBA game's checksum is the whole ROM's CRC32, as a ROM hack often keeps its base game's header.

- **Settings > Cheats** (`--open settings/cheats`): Enable cheats (`cheats_enabled`, off by default), Games with cheats (`--open cheats`),
  Import cheats and Delete imported cheats. The app has the list of games too, but nothing in it opens it.
- **A game's cheats** (the pause menu's Tools > Cheats, `--open pause/cheats`, or a game in that list): its folders, then a folder's cheats
  with a switch each. Add cheat folder and New cheat make your own; a game that isn't in the database gets there with its first folder. Y or
  the button at a row's end opens a cheat's options (its whole description, Edit, Delete), X deletes a cheat or a folder once asked, and
  L / R go a page further. Enabled cheats lists what's on by folder; one switched off there stays in sight until you leave.
- **Your own codes** are pairs of eight hex digits. What you type or paste is put in that shape, and Save refuses a code that isn't whole or
  whose E command copies more data than the code has. A GBA code has a line each: `XXXXXXXX YYYYYYYY`, `XXXXXXXX YYYY` or `XXXXXXXX:YY`
  (also 4 or 8 value digits); mGBA tells the kinds apart (`src/cheats/GbaCheats.cpp`, the app's `GbaCheatCode`).
- **Import cheat file** (only a GBA game's Cheats in the pause menu) reads mGBA's `.cheats` or libretro's `.cht` into a new folder of your own
  with the file's name, all off, as the app does. A cheat whose code can't be read is skipped, and a folder of that name stops the import.
- **Import cheats** (DS games) takes an `.xml` database (`codelist`, `game`, `folder`, `cheat`) or an R4 card's `usrcheat.dat` (UTF-8, GBK, Big5 or
  Shift JIS, as its header says; not the encrypted ones). It runs on a thread of its own with a dialog that shows how far it is, which can go
  to the background or cancel it. It's one transaction: the new cheats, all off, replace the imported ones at its end, and a damaged file, a
  cancel or a crash leaves everything as it was. Your own cheats stay with their switches, also those in an imported folder. A file may have
  256 MB, 65536 games and 2 million cheats at most. In a hidden run the app's file browser opens in the profile folder instead of the dialog.
- **In the game**: the codes that are on are read before its first frame, on a connection of their own that no import holds up, and again after
  every change, the setting's too, and when a hardcore session becomes softcore (a login that fails after the start, a logout). The core swaps
  them in between two frames. A code it can't run is left out, and `cheats: N on` says how many it got. Nothing undoes what a code
  already wrote to the game's memory, and a game saves what a cheat changed: the [save backup](#save-backups) from its start is the way back.

`cheats.db` in the profile folder has the app's tables: `game` (name, code, checksum), `cheat_folder`, `cheat_database` (0 is your own
cheats, any other an imported file) and `cheat` (name, description, code, enabled). `gba_game` is the desktop's own: the games that are GBA ones, so a cheat never
reaches a game of the other system. `Cheats` reads and changes it on a worker thread, in the
order asked; the import has a connection of its own, and write-ahead logging lets the worker read meanwhile. 5000 games with 200000 cheats
import in about a second on the ROG Ally, and only the rows in sight are drawn.

### Save state and Load state

**Save state / Load state** (the pause menu's States tab, `src/ui/StatesScreen.cpp`): the app's nine slots next to the ROM (`<rom>.ml0`, the quick slot, to
`.ml8`, so states move between phone and PC), saved and loaded through `MelonInstance` on the
emulator thread. A GBA game's slots are `<rom>.gba.ml0` to `.gba.ml8`, also the app's names and format (`GbaStateFile`), saved and loaded
through `GbaCore`, so a DS and a GBA game with one name share no slot. Loading a state takes its save into memory only (`SaveManager::SyncFromState`), so
the `.sav` on disk isn't touched until the game saves again. Each slot has a screenshot (a 256x384
PNG, top over bottom, as the app's, or a GBA game's 240x160 frame), kept in the profile's `ss_screenshots` folder like the app keeps
them in its own files; they don't travel with the states. The screenshot is read from the frame the
game is paused on, since the app's `ScreenshotRenderer` only takes one as the next frame runs. The slots are listed again
before each save, load and delete, in case a sync tool changed them while the menu was open. Saving over a used slot and
loading ask first (the quick save and quick load hotkeys don't), and Y, X, Delete or holding a used slot for half a second deletes it, once asked, to the recycle bin (on Linux the trash, through the [desktop portal](#the-desktop-portal-on-linux)) with its screenshot.

### Rewind

**Rewind** (`src/ui/RewindScreen.cpp`, the app's `RewindWindowUi`; from the pause menu's Game tab or the Rewind hotkey, which has no
default binding): the states the core kept while the game ran, oldest first with the newest in focus, each with both screens and how long
ago it was (a GBA game's have its one screen). A goes back to one and the game goes on from there, without the states after it; B or a click beside the window goes back to
the game as it was. The states are the app's (`RewindManager`: one every `rewind_period` seconds, the oldest making room), and they're
the emulator thread's, so the window gets copies of the pictures and asks for a state by its frame (`src/RewindStates.cpp`). Going back is a
savestate load, but in a DS game without a [save backup](#save-backups), as in the app; a GBA game's save gets one, as after a state load: scripts get `on_state_loaded`, the achievements' progress goes back too, and the `.sav` stays as it is until the game
saves. A reset drops the states.

The states get at most a quarter of the computer's memory (`RewindStateCount`): about 9 MB each in DS games (17 MB with the GBA slot's Memory expansion) and 21 MB in DSi games, on Windows
21 MB in both, as it sets a state's whole buffer aside; a GBA game's take about 1 MB, on Windows 5 MB. A longer choice stays stored, and the settings page says how far back it really
goes in DS and DSi games. At least one state is kept, also with a save period longer than the length. When memory runs out earlier (a new state
has to leave 128 MB for the rest of the app), the window stays at the size it has. Nothing is kept or offered in [hardcore](#hardcore-rules).

### Performance overlay

**The performance overlay** (`src/ui/PerformanceOverlay.cpp`, its values in `src/overlay/`): the app's, with its settings, texts and
corners, over the chosen DS screen in whichever window shows it, or over the other screen where a layout leaves that one out. Settings >
Performance > Performance overlay (`--open settings/performance/overlay`) sets it up under an example, and the pause menu's Tools tab turns
it on and off. Menus and P hide it, and it starts over after them.

- FPS is the emulator thread's count over its last 30 frames (left out until it has them after a start or a pause), the 1% low the mean of the slowest 1% of the last 10 seconds' frames, and the
  graph the last 240 frames around a line at the DS's 16.7 ms. A frame's time runs from its start to the next one's, as in the app.
- CPU is the process's share of all cores and RAM its resident memory. GPU load, GPU memory, clock and temperature are the graphics card's, for
  every program on it (the app counts its own GPU memory), for the card this process has used the most. The CPU's temperature comes from
  its hwmon chip, else a thermal zone, else the battery's sensor stands in, else the graphics card's. A value that can't be read is left
  out, and its switch says so.
- On Linux the card's values come from `/sys` where the driver has them (amdgpu has all), and `/proc/self/fdinfo` tells which card it is.
- On Windows (`src/overlay/WindowsGpu.cpp`) the `GPU Engine` counters tell which card it is and its load, that of its busiest engine as in
  the Task Manager, and `GPU Adapter Memory` its dedicated memory in use. The temperature and the clock, that of the engine the app uses
  the most, come from the graphics kernel (`D3DKMTQueryAdapterInfo`), where the driver gives them. The CPU's clock and temperature need a
  driver or admin rights there, so they're left out.
- A thread of its own reads them once a second (0.3 to 1.3 ms on Linux, 1.1 to 1.9 ms on Windows, whose first start takes half a second
  more), and the letters are laid out once per reading, so a frame only draws the finished list. Menus and a pause park the thread, and
  switching the overlay off ends it; then nothing is read or kept. Quitting waits a quarter of a second for a reading and leaves a stuck
  one behind. `MELONADE_TEST_OVERLAY_LOG=1` prints each reading.

### The file browser

`src/ui/FileBrowserScreen.cpp`: the app's own screen for picking a folder, a ROM, a GBA ROM, a cheat database or file, or a background image in
[SteamOS Game Mode](#steamos-game-mode), and on a Linux desktop whose [portal](#the-desktop-portal-on-linux) can't open a dialog (not
when its dialog is cancelled). It starts in the folder in use, or at home. A opens a folder or picks a file; a folder is picked with
Use this folder. Up one folder goes up, B goes back to the folder shown before and then leaves, and L / R go to home and to the drives
mounted under `/run/media`. By touch, the Back box leaves. Only files of the kind asked for are listed, and
names that start with a dot are left out. Each folder is read on a thread of its own that nothing waits for, so a network drive whose
server is gone shows "Reading" while Back, Up one folder and the tabs keep working; what it still gives after that is dropped.

### Settings screen

**Settings** (`src/ui/SettingsScreen.cpp`, its pages and their icons in `src/ui/SettingsPages.cpp`): the app's menu of
pages in groups, beside the open page from 520 reference pixels wide, else the menu first and then a page. A or Right goes from the menu
to the page; Left or B goes back, but on a value Left and Right change it (without wrapping around) and A opens the list of all its
values. L / R steps through the pages. Settings opens on its menu, and `--open settings/NAME` on the page:

| NAME | Page | |
|---|---|---|
| `video` | Display | the renderer (Vulkan only where it runs), internal resolution, the renderer settings, Smooth textures (only shown with Compute and Vulkan), Widescreen by default (not on Software), the screen filter in the app's list and order, smooth gradients, DS and GBA screen colors, screen shadow, and frame pacing: VSync, Force 60 Hz, Triple buffering (off limits while VSync is off) and Frame interpolation (not on Software) |
| `display` | Screens | together or detached, the global layout's list, swap, fullscreen and its mode, each detached screen's fit, the bottom window's title bar and on-top |
| `controls` | Controls | the input setup, rumble |
| `audio` | Audio | on or off, volume in 10% steps, mute while fast forwarding, latency, interpolation, bitrate, the microphone source |
| `performance` | Performance | JIT, fast-forward speed, [Adaptive 3D](#adaptive-3d), and the [performance overlay](#performance-overlay)'s own page |
| `library` | Game library | the ROM folders (A changes one through the folder picker, X removes it), Add a ROM folder, Rescan the library |
| `saves` | Saves and rewind | the [save backups](#save-backups): when a game starts, when a save state is loaded, how many are kept; and [rewind](#rewind): on or off, the time between states, how far they go back, the window's edge, and the memory they can take |
| `achievements` | RetroAchievements | the [account and its settings](#settings--retroachievements), and the [details and art](#game-library-settings) of the games |
| `cheats` | Cheats | on or off, the games with cheats, importing a database and deleting it, see [Cheats](#cheats) |
| `emulation` | BIOS and firmware | console, the internal [firmware](#firmware)'s own page (`--open settings/emulation/firmware`), custom BIOS and its folders through the folder picker (X clears one), boot screen, a random MAC address for your own firmware, and the clock |
| `appearance` | Appearance | theme, accent, effects and crests, with a preview beside or over them where there's room; a change shows at once |

A change is saved at once and applied to a running game where the core allows it; the rows that wait for the next game say so, and a toast
says it when a game runs.

### Buttons and hotkeys

**Buttons and hotkeys** (Settings > Controls) opens the list of [key mapping profiles](#key-mapping-profiles): Default, yours, and New profile,
which asks for a name, copies Default and opens the copy. A profile's options button (Right, then A) has Edit, Rename, Duplicate and Delete.

A profile's own page (`--open input` for Default's) has one device at a time in tabs (L / R: the keyboard, the controllers plugged
in, the ones `input.json` knows), each DS button and hotkey with its primary and its alternate binding in two boxes. A waits for the next
input of that device for 5 s (several held together make a combo, taken when one is let go; Esc or B on the other kind of device, or
the mouse on Cancel, cancels), X or Delete clears, and the top rows set a controller's face layout and reset the device to its defaults (asked twice).

## Game library

### Views

The home screen (`src/ui/LibraryScreen.cpp`, with its parts in the other `Library*.cpp` files; the app's `ui/romlist/`) shows the games in
the ROM folders one of two ways (`rom_list_view_mode`: `grid`, which is the big picture and also what an old `mosaic` opens, or `list`):

- **Big picture**: the shown game's cover over a blurred copy of it, or its crest when it has none (`terminal_crests` off: its banner icon,
  or its title's first letters). Its name goes up the left side in big letters and moves down slowly (`SideName.cpp`): outlined in the
  game's color in the dark theme, black in the light one. Another game wipes over it. Under it a strip has a chip for every game; the
  shown one is a bit bigger. The last game's blurred cover stays until the next one is read.
- **List**: a row a game with its cover or crest, its title, when it was played, its file name, and a button for its settings.

A window wider than tall has a panel at the right with the game's title, facts and PLAY, and a line under the games with its place, the
filter and order, and the buttons' hints. A tall window has them below the games, without the hints. The big picture has a button for the
game's settings by PLAY: the row GAME SETTINGS under it, or in a tall window the box SETTINGS at its left. A low window (under 560 reference
pixels) has a smaller strip, and the four buttons at the top lie over the name. `terminal_effects` at `low` keeps the wipe and stops the name; `off` stops
both. The moving name is the one thing that keeps an idle menu drawing, and it stands still while the window doesn't have the focus.

Only the rows and chips in sight are drawn and have their art read, so a library of thousands scrolls as one of six. A game without a
banner title shows its file name; one with a display name of its own (its game settings) shows that. The game shown last
(`desktop_library_focus`, its path) and the view are kept for the next run. An empty library says why: no folders yet (Add a ROM folder,
Open ROM), nothing found in them (Add a ROM folder, Rescan, Open ROM), or nothing matching the search or filter (Show all).

### Library buttons

| Button | Key | In the library |
|---|---|---|
| A | Enter | plays the shown game; held for half a second, opens its settings |
| X | X | the search (the title and the file name), typed on the on-screen keyboard; Done goes to the first result, B or CLOSE ends it, Delete too |
| Y | Y | Sort and filter: alphabetically or recently played (chosen again, the order turns around); all, played or not played (not saved, as in the app) |
| L / R | Q / W | the other view |
| Select | I | the game's details |
| Start | M | More, a small menu under the last button: Settings, ROM folders, Rescan the library, Open ROM, [Boot DS firmware and Boot DSi firmware](#firmware), Quit |

The D-pad moves between games; up from the strip or the first row goes to the four buttons for the search, sort, view and More, and down
comes back. With the mouse or touch a press on another game shows it and one on the shown game, its picture or PLAY starts it; a held
press opens its settings, as do the big picture's button by PLAY and the one in a list row. The strip and the list can be dragged, and a
swipe over the picture goes to the next game.

### Scanning

**Scanning** (`src/Library.cpp`) runs on a worker thread when the library is first shown (not for a game started from the command
line), when the folders change, and on Rescan. It walks the folders and their subfolders for `.nds`, `.dsi`, `.gba`, `.zip` and `.7z` files,
and reads each new or changed one (its size or last write time differs) as the app's ROM processors do (`src/RomFile.cpp`): the
header's game code, region and DSiWare flag (a header too short or ARM9/ARM7 code over 0x3BFE00 bytes is not a ROM), the banner's
title in Windows' display language with English to fall back on (the app reads English only; `MELONADE_BANNER_LANGUAGE=0`-`7` picks
one for a test), its developer line, its icon (the shared `RomIconBuilder`; one of a single color counts as none) and the
RetroAchievements hash (rcheevos' `rc_hash` Nintendo DS method, the one the app's `RomProcessor` copies). A GBA ROM has a title and a game code
in its header and no banner, so its name is the file's, and its hash is the MD5 of the whole ROM, none above 32 MiB. An archive's ROM is the first
`.nds`, `.dsi` or `.ids` file in it, or without one the first `.gba`; a zip is only decompressed as far as those reads go, a 7z is decoded whole (the LZMA SDK decodes
whole blocks). Unchanged files aren't opened again, files that are gone drop out (unless their folder isn't there at all, a drive
unplugged), and online-only files (OneDrive's cloud files) are listed with no metadata instead of being downloaded, then read once
they're on the disk. A file that can't be read (a damaged archive, one too big for memory, a locked file) is listed without details
and read again at the next scan; an archive whose ROM claims more than 1 GB isn't decompressed at all. While `--rom-folder` sets the
folders for a run, the saved folders' rows stay in the database, only hidden. A zip's names without the UTF-8 flag are read as code page
437, and a file whose name UTF-8 can't hold (a lone surrogate) is skipped. A box over the games shows the progress ("SCANNING 12 / 40"). Quitting
stops a scan or an unpack at the next block it reads, a 7z decode included. One stuck on a network share that doesn't answer gets
2 seconds, as does the metadata sync's hashing; then the app finishes the rest of the quit and ends without it. On a FUSE
share (sshfs) that took a read and never answered it, Linux still lists the ended process until the share answers or is unmounted.
Japanese, Korean and Chinese titles draw with Windows' own fonts, merged into the menus'. On Linux fontconfig picks them (Noto Sans CJK
first, else the system's choice for each language); without a CJK font installed (`noto-fonts-cjk`,
`fonts-noto-cjk`, `google-noto-sans-cjk-fonts`), those titles show as boxes.

### GBA games in the library

A GBA game has the tag GBA in the list. Its cover and details come as a DS game's do ([Metadata and art](#metadata-and-art)), from lists of its own.
A DS and a GBA game with one name in one folder would use one `.sav`, so neither starts. The library says so before that, on both games
("Same save name as ..."): in the list, beside the shown game, in its details and in its settings (`src/SaveClash.cpp`).

### library.db

**library.db** (SQLite, in the profile folder, so a hidden run's is temporary) holds a `roms` table (path, the archive's entry, the
file's size and time, what was read, the icon as 32x32 RGBA, the whole ROM's `crc32`/`md5`/`sha1`, which the metadata sync fills), a
`play_history` table (last played, by path, so it outlives rescans and covers games started from the command line) and, since schema
version 2, a `rom_config` table: each game's own settings by its `game` key, the ROM's RetroAchievements hash (or its path when rc_hash
refuses it), one row per field that differs from the default under the app's `RomConfigDto` names and values (`runtimeConsoleType` =
`DS`/`DSi`, `doubleArm9Clock` = `true`, `customName`, `gbaSlotConfig.type` = `GbaRom`/`RumblePak`/`MemoryExpansion`/`MotionPakHomebrew`/`MotionPakRetail`, `gbaSlotConfig.gbaRomPath`, `layoutId`, and its
`mods` widescreen fields: `mods.wideViewWidth`, `mods.wideOff`, `mods.wideCamera`, `mods.wideCameraMaxWidth`, `mods.wideCameraReturnToCenter`,
`mods.wideCameraZoom`, `mods.wideCameraZoomOnText`, `mods.gbaExpand`, numbers and `true`/`false` as text, a value that doesn't read counting as the default;
rows with other keys are left alone). `runtimeMicSource` = `NONE`/`BLOW`/`DEVICE`, and
`mods.wideOff` = `true` for a game switched off whatever `widescreen_default` says. The widescreen fields needed no new schema version. A game booted from outside the library is read for its hash before it boots.
Schema version 3 adds the metadata sync's tables (see below). The version is `PRAGMA user_version`; a new version is a new entry in
`LibraryDb.cpp`'s migrations, run once when the file opens, so an older `library.db` gets the new tables the first time this build opens it.

Schema version 4 adds `roms.read_checked`: a row's `scanned_at` when the build that stored it checks every read. Older builds could store
a wrong RetroAchievements hash when a read failed or a quit cut it short. Their rows have 0 there, or the time of an earlier read when
they read a changed file again, and the next scan that finds such a file reads it once more. Until then the row stays as it was, a
missing folder's too, and a game started from it is read for its hash before it boots. When a file that didn't change gets another hash,
its settings move to the new key; they're copied while another file still has the old key, and a new key's own settings are never replaced.
A file that can't be read again keeps its row until a scan can. An older build opens a version 4 file as it opens its own and ignores the
column.

Schema version 5 adds `play_history.play_time`, in milliseconds.

Schema version 6 adds `roms.system` and removes no row. An archive that an older build stored as "not a DS ROM" is read once more, as it may
hold a GBA game. An older build uses a version 6 file as it is: it doesn't list the GBA games it could read, forgets the rows of all `.gba` files at its next
scan, and keeps the play times and the games' settings. The next scan of this build lists the GBA games again.

### Playing

**Playing** a game from the library, the Open ROM dialog or the command line records when it was played, and applies its game
settings (the console and the GBA slot; the log says `game settings: ... (by <hash>); boots as DS (<why>)`). A zip or 7z is unpacked into
the profile's `rom-cache` folder first (on the worker, under a box over the menus whose Cancel, or B, drops it; the command line's on the spot), named for the
archive, its entry, size and time so a changed archive is unpacked again; the cache keeps the last three. The save and the slots go
next to the archive, as for a plain ROM.

The play time (`src/PlayTime.cpp`, the app's `PlayTimeTracker.kt`) is the real time a game runs unpaused, so fast forward doesn't count
more, and neither a menu, P nor the computer's sleep counts. It's added to `library.db` when the game stops, every 5 minutes, and at a pause
once 30 seconds are unsaved, on a thread of its own. While another process has the file locked it's kept and tried again; only quitting
waits for that, for a second at most. The library and the details show it from the first moment on ("Under 1 min").

## Metadata and art

### When a sync runs

The library's details and art (`src/MetadataSync.cpp`) come from RetroAchievements as the app gets them (`RomMetadataSyncWorker`,
`RomMetadataSyncPlanner`), with the libretro thumbnails as the fallback that needs no
account. A sync runs on a worker thread after each library scan, when a Web API key is saved, on Refresh metadata and with `--sync-now`,
never while a game runs: a game starting stops it (its requests are cancelled, a key test's too) and the library coming back asks for it
again. A scan that finishes while a sync runs leaves it as it is; one that waits to try again starts over at once, as in the app. Removing the key
stops only the RetroAchievements part of a running sync.

A sync makes no requests until the player said yes to them (`download_covers` in `settings.json`); it only computes the ROMs' hashes. The
library asks "Download game covers?" once its scan is done and has found a game, at most once a run, and not in hidden or `--no-sync`
runs. Closed without an answer (B, Esc), it asks again at the next start. Settings > RetroAchievements > Download game covers changes the
answer: on starts a sync at once, and off stops the running one and cancels its requests. Covers on disk show either way. The setting before
it, `desktop_libretro_thumbnails`, is only read: turned off it counts as a no, and anything else as no answer. Test the key makes its one
request whatever the answer is, as the player asks for it.

### ROM hashes

**ROM hashes**: each ROM's CRC32, MD5 and SHA1, once per file (one pass over the decompressed ROM; online-only files are skipped),
into `roms`.

### Hash library

**Hash library**: RetroAchievements' connect API `hashlibrary` for DS (18) and DSi (78) when the library has a DS game, and for GBA (5) when it has a GBA game and there's a
Web API key or the libretro thumbnails are on. Each is replaced at most once a day and needs no key.
It says which game id each ROM's RetroAchievements hash is, and which hashes RetroAchievements doesn't know.

### RetroAchievements requests

**RetroAchievements**, with a Web API key: `API_GetGame` once per distinct game for the life of the install (rows with
`fetch_status` 0 ok or 1 not found aren't asked again; 2 failed is retried every sync), half a second apart, in batches of 20 with the
art after each batch: box art, else the title screen, else the icon, plus the title screen beside box art, which no view shows now, from
`media.retroachievements.org`, two downloads at a time in random order. The app's rules: a 429 stops the run and it tries again a
minute later (then 2, 4, ...; nine runs in all), counting only while no game runs; a 5xx, a 404, a redirect, no connection or an answer that isn't game data marks that game
failed and stops the same way; another 4xx or a malformed answer marks the game failed and goes on; 401/403 (the key) stops for good.
Three "not found" in a row trigger one control call for game 1: an answer means they stand, anything else counts them as failed and
stops. An image that fails for good (404, too large, not an image) has its path cleared, which moves the game to its next kind; three
image failures in a row (or a 429) stop the art for the run, so a blocked or broken media host can't clear the library's paths.

### libretro thumbnails

**libretro thumbnails**, for games RetroAchievements has no box art or title screen for: the
No-Intro DAT of the game's system from libretro-database (downloaded the first sync with a DS or a GBA game, kept in the profile's `libretro` folder, again after Refresh
metadata once it's two weeks old), each ROM's name by its CRC32, else by its game code (a trimmed ROM's CRC32 never matches the
full-size dump) with its region's and the retail release preferred, then `Named_Boxarts/<name>.png` and `Named_Titles/<name>.png` with
each of ``&*/:`<>?\|"`` in the name made `_`. They come from the libretro-thumbnails repository on GitHub
(`raw.githubusercontent.com/libretro-thumbnails/Nintendo_-_Nintendo_DS/master`, `Nintendo_-_Game_Boy_Advance` for GBA games): `thumbnails.libretro.com` answered 404 for the DS
folder on 2026-11-21. Many games have no title screen there, so a missing image doesn't count as a failure; it's remembered
(`libretro_art`, until a refresh two weeks later) only once an image of the same run was saved, and ten missing in a row with none
saved stop the run, so a blanket 404 can't mark the whole library. Three other failures in a row, or a 429, stop it as above.
All of this counts for each system by itself, so one system's DAT or images failing leaves the other's games alone; only a 429 stops both.

### Art files

Art goes in `<profile>\media\ra\<game id>\<box|title|icon>.png` and `<profile>\media\libretro\<name> ~<hash>\<box|title>.png`, and
stays until Clear downloaded art. The libretro folder is the thumbnail's name made safe for Windows (control characters, leading spaces,
trailing dots and spaces dropped, so `.` and `..` have none and are skipped; a reserved device name such as `CON` or `COM1.txt` gets a
`_` in front; at most 120 bytes) with the name's hash after it, so no two names share one; a GBA game's has `gba_` in front and another hash, so it never shares a DS game's, and the final path is checked to be in
`media\libretro`. An image over 4096 pixels a side or 4 megapixels in all doesn't count as an image (its size is read before it's
decoded). WebP, which RetroAchievements allows and stb_image can't read, is decoded with Windows' WIC when Windows has a WebP decoder
(Windows 11, and 10 with the WebP Image Extensions); without one, a WebP is skipped without counting as a failure or clearing its path.
Linux decodes WebP with libwebp, and its HTTP requests go through libcurl with the same timeouts, size caps and redirect rules as
WinHTTP's (at most 10 redirects, none from https to http).
Requests have a two-minute deadline in all (ten for the DAT), so a server sending a byte at a time can't hold the sync. The menus key each image's texture to the file's save stamp, so art replaced on disk (a game whose image changed, or art cleared and
downloaded again) shows the new image at once. A tile prefers RetroAchievements' box art, then its title screen, then libretro's box art and title screen,
and the RetroAchievements icon last. The menus read images with stb_image on a worker thread, shrunk to at most 512 pixels a side, and
make their textures as they're first drawn (the ones not drawn for a while go once there are more than 160). The game's title falls
back on RetroAchievements' when the banner has none, as the app's `displayTitle`.

### Details screen

The **details screen** lists RetroAchievements' publisher, developer, genre and release date (by its granularity: "Aug 22, 2005", "Nov
2005" or "2007"), and two credit lines: where the details came from, as the app's sheet tells them apart ("Metadata from
RetroAchievements · cached 3 days ago", "· due for a refresh", "Not found on RetroAchievements · checked today", "No metadata from
RetroAchievements yet · last tried today", "Hash not found on RetroAchievements", "Can't be looked up on RetroAchievements", "No
RetroAchievements Web API key set", "RetroAchievements metadata not downloaded yet"), and where the art came from with the credits.

### Game library settings

The Game library section of **Settings > RetroAchievements** (where the app has it too) has the RetroAchievements Web API key (from retroachievements.org, under Settings; typed on the on-screen keyboard
as dots, or pasted with Ctrl+V; X removes it), stored in `settings.json`'s `desktop_ra_web_api_key` encrypted with Windows' DPAPI for
the Windows user, so the file alone gives it to no one (on Linux it's in the desktop's keyring, see [Login](#login)); Test the key (one `API_GetGame` call for game 1); Download game covers
(`download_covers`, see [When a sync runs](#when-a-sync-runs)); Refresh metadata (rows fetched over two weeks ago, or whose image failed, fetched again, and libretro
images found missing that long ago asked for again); Clear downloaded art (the sync stops and the media folder is deleted; the next
sync downloads the art again with no API calls); and a status line ("Art: 5 of 7 games, last synced Nov 21, 01:01 AM", and what it's
doing). Requests carry the User-Agent `melonadeDS-desktop/<version>` and nothing about the user; the key is never logged.

## RetroAchievements

### How it runs

The achievements while playing (`src/achievements/`) run on rcheevos' `rc_client` (the app's vendored rcheevos, 12.3 by its `rc_version.h`), not on the
app's `RetroAchievementsManager` and its `rc_runtime`, which stays empty on the desktop. `rc_client` loads a game's achievements,
leaderboards and rich presence by its RetroAchievements hash (the library's: `rc_hash`'s DS method, or a GBA ROM's whole MD5), runs them each frame and sends
the unlocks, scores and pings itself. It needs rcheevos' server API (`src/rapi`), which the app's `rcheevos` target leaves out: the
desktop builds it as `rcheevos-rapi` (`desktop/CMakeLists.txt`). Settings > RetroAchievements has the login and the settings; the running
game shows popups and indicators and the pause menu has the achievement list (all below). The events are also printed (`ra: ...` lines on stdout, a tracker's every change left out) and `rc_client`'s own log goes to the log at
INFO (`ra: ...` on stderr).

`Achievements` (`src/achievements/Achievements.h`, which documents its API and threads) owns the one client:

### Server calls

**Server calls** go to a queue served by two worker threads with their own HTTP client (`Http.h`, POST to `dorequest.php` with a
form body), apart from the metadata sync's, which a game starting cancels. Every request's callback runs once, also when the network
fails (as `rc_client`'s retryable error, so an unlock is retried and the disconnected and reconnected events come) and at exit, where
the requests in flight get two seconds before they're cancelled. The User-Agent is `melonadeDS-desktop/<version>` with `rc_client`'s
clause (`Achievements::USER_AGENT_PRODUCT`). Only the request's `r=` value is ever logged: the bodies hold the token or the password.

### Login

**The login**: with a password (its token is saved as `desktop_ra_token`, DPAPI-encrypted like the Web API key, and the name as
`ra_username`), and with the saved token at the start. An expired or refused token logs out, keeps the name and forgets the token; a
logout forgets it and unloads the game. On Linux the token and the Web API key go into the Secret Service (KWallet, GNOME Keyring)
through libsecret, as items keyed by the app, the profile folder and the settings key, so each `--profile` keeps its own;
`settings.json` holds only the marker `secret-service`. Logging out or removing the key deletes the item, and a temporary profile's
items go with it at exit. When no Secret Service answers, the login or key is kept for the run only, and the log says so once
(`secret: the Secret Service didn't answer ...`).

### A session per game

**A session per game**: started as the game boots. Hardcore is decided then and stays for the session: logged in (or logging in) at
its start, and `ra_hardcore_enabled` (off by default) or `--ra-hardcore`. A login made while a game runs loads it in softcore.
Unofficial achievements, encore and spectator mode are off. `rc_client` keeps leaderboards off in softcore by itself (this copy has no
switch for it: `allow_leaderboards_in_softcore` is never set). With `ra_rich_presence` off (on by default), a softcore session's
pings leave out the rich presence (the `m=` field); hardcore always sends it.

### Emulator thread reads

**The emulator thread** runs `rc_client_do_frame` after each frame and `rc_client_idle` every 200 ms while the game is paused
(`EmulatorThread`'s `OnIdle`, a timed wait in its pause that changes nothing once it resumes); those are the only places `rc_client`
reads the console (background reads are off): main RAM at `0x00xxxxxx` and the ARM9's DTCM at `0x01xxxxxx`, wrapped byte by byte as
the app's `peekDsMemory` reads them, nothing else. In a GBA game it reads the app's GBA map (`peekGbaMemory`) through
`GbaCore::refreshMemoryView`, which fetches the save memory's address again each time, as mGBA moves it.

### Savestates

**Savestates** keep `rc_client`'s progress in the app's `RCHV` section, same format (`RetroAchievementsManager::SetProgressHandler`):
a state from the app mostly carries over, a state without the section or with progress that doesn't fit resets it, and a reset
(Ctrl+R) resets it too. A GBA state has the same section in its own file format (`GbaStateFile`), with the same rules.

### Hardcore rules

**Hardcore rules**, as the app's `EmulatorSession`. Whether a game is hardcore is decided as it boots
(`Achievements::WouldStartHardcore`, the rule `BeginSession` uses a moment later; a token login that fails in between leaves the game
softcore with the scripts still off). While the session is hardcore (`Achievements::IsHardcoreSession`: hardcore at its start, and not
logged out or with a failed login since):

- **No state loads**: the pause menu has no Load state, its States tab has only Save and its quick slots only save, the quick-load
  hotkey toasts "Loading states is off in hardcore mode", `Host::LoadSlot` refuses, `--open pause/load` opens the
  pause menu alone, and the command line's `--state` and `--at N:state` are skipped with `ra: --state ignored in hardcore mode` (and
  `ra: --at N:state ignored ...`) on stderr. Saving states, fast forward and the WideMelon camera stay.
- **No rewind**: the core keeps no states (`GameSession`'s configuration), the pause menu has no Rewind, the hotkey toasts "Rewind is off
  in hardcore mode", and `Host::LoadRewind` refuses. A session that falls back to softcore keeps states from then on.
- **No Lua**: no script starts (the session gets an empty launch), `--lua-script` is skipped with `ra: --lua-script ignored in hardcore
  mode`, the pause menu has no Mods, and a game's settings show "Lua scripts are off while hardcore mode is on." over their script rows,
  disabled (options left out) whenever a game started now would be hardcore.
- **No cheats**: none are loaded as the game boots, the pause menu has no Cheats, and `SessionCheats` looks once more right before it hands
  codes to the core.
- **Stopping with unlocks still unsent** (`HasPendingUnlocks`, between `rc_client`'s disconnected and reconnected events), in any
  session: Exit game, Quit melonadeDS and closing the window ask "Some unlocks haven't reached RetroAchievements yet." with Stop
  anyway and Keep playing (focused). A hidden run, which can't show the question, quits without asking on a window close.

### Settings > RetroAchievements

**Settings > RetroAchievements** (`--open settings/achievements`): the account ("Not logged in", "Your RetroAchievements login expired.", or
"Logged in as NAME" with the hardcore and softcore points, and Log out, asked first), then Hardcore mode (`ra_hardcore_enabled`, off),
Rich presence (`ra_rich_presence`, on; shown on and disabled while hardcore is on, by the switch or `--ra-hardcore on`), and the
Challenge, Progress and Leaderboard indicators (`ra_active_challenge_indicators`, `ra_progress_indicators`, `ra_leaderboard_indicators`,
all on; each hides its indicators at once). Hardcore and rich presence apply when a game starts; changed while one runs, a toast says to
restart it. Log in opens a panel over it (`--open settings/achievements/login`): Username and Password (the on-screen keyboard, the
password as dots), then Log in once both are filled; a failure toasts `rc_client`'s message and stays, a success toasts and goes back.
The password is cleared once it's sent and never printed. With `--no-ra` the page says RetroAchievements is off for the run and has only
the [game library's settings](#game-library-settings), which are under the indicators otherwise.

### Popups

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

### Indicators

**Indicators** stack at the top left (8 from the edges, 6 apart, at most 260 wide) for as long as `rc_client` shows them: a challenge
(the badge and the achievement's title, while it can be earned; Challenge indicators), the progress of one achievement at a time
(its badge and "12/50"; Progress indicators), and each leaderboard's tracker (a timer and its value; Leaderboard trackers), plus
"Leaderboard attempt started" with the leaderboard's title for 3 seconds when one starts (also Leaderboard trackers). The switches
apply at once. Where the column would overlap the popup (a narrow window), it starts 8 under the popup, moving with its fade. A game
that stops takes its indicators and the popups still waiting with it; an unlock, a completed set or a score that a menu held back shows
as a toast instead.

### Where popups and indicators draw

Both draw over the game without taking any input, in the main window only when the screens are detached, and in `--window-shot` and the `shot` script step but never in the game's own frame (`--screenshot`, `--at F:shot`, the
`screenshot` step, F12). While a popup is up the window is drawn every pass, as with a toast; an indicator alone is drawn with each frame
the game presents. A menu that fills the window (the pause menu, Settings) holds them back: nothing of them is drawn or timed, and the
popup that was up, like "Leaderboard attempt started", has its whole time again once the game is in sight (`src/ui/ScreenStack.cpp`). Under
the layout list and the layout editor, which show the game, they go on. Nothing is allocated between events: the text is fitted once per popup and scale and kept.

### Achievement list

**The achievement list** (`src/ui/AchievementsScreen.cpp`, the app's `AchievementList`; Achievements in the pause menu,
while the session has a loaded game with achievements; `--open pause/achievements`) is always dark and at most 640 wide, as the app's.
On top are the game's icon and title, Hardcore or Softcore, "X of Y unlocked · P of Q points" for the whole game and its bar; a tab per
set when the game has more than one (core first, L / R); then the set's achievements in `rc_client`'s progress grouping, a section each
in this order, empty ones left out: Not sent yet, Active challenges, Recently unlocked, Almost there, Locked, Unlocked, Unsupported. A
row has the badge (the locked one while it's locked and not being tried), the title with a warning sign when it can be missed, two lines
of description, the points, Unlocked or Locked (neither for one that isn't sent yet or is being tried), and a locked one's measured
progress as a bar of cells. Confirm shows all of a row's text and its View achievement button (Down from the row), and hides them again.
The button opens `https://retroachievements.org/achievement/<id>` in the default browser (in exclusive fullscreen a toast says to leave
it first; a hidden run only prints `ui: open URL`). Only the rows near the ones in sight are drawn. The list is copied out of
`rc_client`'s lists when it opens and again on an unlock, a reset or a state load, closes by itself on a logout or when the session ends,
and Back returns to the pause menu.

### Badges

**Badges** (`src/achievements/BadgeCache.h`) are kept by URL in `<profile>\media\ra\badges\<the URL's file name>` (letters, digits, `-`,
`_` and `.` only, an image's extension, at most 100 bytes); the game's icon is the library's `media\ra\<game id>\icon.png` when the sync
saved one. They're looked for and downloaded on two threads of their own (their own HTTP client, so two downloads at most), never on the
UI or emulator thread, checked as images before they're saved, and a URL that fails isn't tried again in the run. Until one's there a
trophy on a grey square stands in. Each is printed once: `ra: badge NAME downloaded`, `... from the cache`, or why it failed. Clear
downloaded art (Settings > RetroAchievements) deletes them with the rest of the media folder, and once it's gone the cache forgets everything
(`MetadataSync::OnArtCleared`; a download still in flight saves nothing), so they're downloaded again.

### RetroAchievements flags

The flags, all for the run only: `--no-ra` (no client at all, and a RetroAchievements page without its settings), `--ra-hardcore on|off` (over the
Hardcore switch for every game of the run; the page says so under the switch, which then changes only the stored setting), `--ra-host
URL` (`rc_client_set_host`, a test server) and `--ra-user NAME --ra-token TOKEN` (logged in with that token, never saved; the tab shows
it logged in, and Log out leaves the saved login alone). `--ra-hardcore on` without a login is softcore: hardcore needs a login at the
game's start.

### Fake server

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

## Input

### Bindings

Every DS button and hotkey has a primary and an alternate binding per device, like the app's `InputConfig`: the keyboard has one
profile, each controller model (its SDL GUID) one of its own, made from the defaults the first time it's plugged in. A binding is a key,
a controller button, a stick or trigger pushed one way, or a combo of up to three of them. Controller combos fire once all their parts
were held for half a second, so a game's own combos (Select + Start, Pokemon's L + R + Start + Select reset) still reach it; keyboard
combos fire at once. While a combo is on, its parts don't reach the game. They live in `input.json` in the profile folder, with the app's
`Input` names (`A`, `START`, `PAUSE`, `FAST_FORWARD_HOLD`, `QUICK_SAVE`, `HINGE`, `MICROPHONE`, `RESET`, ...) and the desktop's own (`TOUCH_TAP`, `DETACH_SCREENS`,
`SCREENSHOT`, `FULLSCREEN`); `InputProfiles.cpp` has the default tables.

### Key mapping profiles

The bindings in `input.json` are **Default**, which every game plays with unless it has a profile of its own. A profile is a full, named copy of
the bindings of every device, so later changes to Default don't reach it. They are made and edited under Settings > Controls > Buttons and
hotkeys, and a DS or GBA game gets one with Key mapping in its settings, or on the pause menu's Tools tab, where the change applies once the
menus close, with nothing held across it. The game's settings keep the profile's id (`controllerProfileId`, the app's name for it).

- A profile decides everything the keys and buttons do in the game: the DS buttons, the hotkeys, the touch cursor, and which of the fixed
  keys it takes. The menus' A and B follow the face layout Default has for the controller.
- A controller first plugged in after the profile was made plays with Default's bindings there, until the first change on its page in the
  profile, which copies them.
- A game whose profile was deleted plays with Default, and its settings say so.
- They live in `input_profiles.json` next to `input.json`: a list of `{"id", "name", "devices"}` with `devices` in `input.json`'s form, up to
  100 profiles with names up to 40 letters. When either file is damaged or has lines this version can't
  use, a copy of it is kept with `.bad` at the end of its name (then `.bad2` and so on) before the next change is saved.
- The app's profiles can't be copied over, as they hold Android's key codes.

### Controllers

Controllers are SDL GameControllers, with the mappings in `gamecontrollerdb.txt` next to the exe (and one in the profile folder, if
there is one, on top), opened as they're plugged in. Their face buttons are read by position, and each pad's face layout says where
the DS's A is: Nintendo (east = A, south = B, north = X, west = Y; the default for Switch pads) or positional (south = A, east = B, west =
X, north = Y, as an Xbox pad's labels say; the default for Xbox, PlayStation and other pads). The menus follow it too. Every joystick SDL sees is logged
(`joystick N:` with its name, GUID, USB ids and whether it's a game controller, after a `joystick hints:` line), and one SDL
has no mapping for gets a toast ("... has no controller mapping"), since it can't be bound. The input setup opens on the page of
the device used last.

SDL reads DualSense, DualShock 4 and Switch Pro pads through its HIDAPI drivers (on by default; the `joystick hints:` line shows
any set outside), which give rumble, gyro and their own button layout. On Linux that needs read and write access to the pad's
`/dev/hidraw*` node, which a udev rules package gives: `steam-devices` on Arch (multilib), Debian, Ubuntu, Fedora and openSUSE, or
`game-devices-udev` (AUR) on Arch. A hidraw node that no rule matches is root's only (mode 600). The rules match these pads by their
USB ids, so when one is plugged in, udev gives the person at the seat access to its new node; the root-only nodes there before any
pad is plugged in belong to other devices. Without the rules SDL falls back to the kernel's joystick device, with fewer features.

### Right stick and rumble

The right stick moves a touch cursor over the bottom screen, drawn in whichever window shows it, and the Touch binding taps where it
is; it stays a few seconds after it stops. A pad whose profile binds the right stick to something else doesn't move it. While the
[WideMelon camera](README.md#widemelon-camera) is on, the right stick pans the camera instead, and its click (R3) switches it between the camera
and the touch cursor with a toast ("Right stick: camera", "Right stick: touch cursor"); each game starts on the camera. The click goes
to nothing else then, so the Touch binding's alternate (R3) doesn't tap meanwhile; the right trigger still does. Rumble (a game
with the Rumble Pak in the GBA slot) goes to the pad that played last, through `SDL_GameControllerRumble`; `desktop_rumble` turns it off.

Lua's `melon.input.stick()` has the raw axes of the pad pushed furthest: -1 to 1, right and down positive, no dead zone.

### Motion Pak

While a running game has a Motion Pak (Homebrew or Retail) in its GBA slot, `src/MotionInput` hands the core an acceleration and a rotation each
pass of the frame loop. They come from the first of these that's there:

1. The motion sensors of the pad that played last, else of the first pad with some, through SDL. Only then are they on. Steam's virtual pad has
   none. The axes are the app's: DS X = pad X, DS Y = -pad Z, DS Z = pad Y.
2. The computer's own sensor on Linux (`src/BuiltInMotion`), as handhelds have: under `/sys/bus/iio/devices`, a device with an accelerometer and a
   gyroscope, else the first of each, whatever their numbers and names. The kernel's mount matrix turns it to the screen's axes (right, up,
   out of the screen), which are the DS's; a turned screen isn't followed. A thread of its own reads it (about 4 ms a reading on a ROG Ally), none in a menu or a pause.
3. A DS lying flat.

The log's `motion:` line says which. A hidden run has only `--ui-script`'s `motion` step.

## WideMelon camera

### How the camera renders

The app's WideMelon camera (`src/camera/`, ports of `WideCamera.kt`, `WideCameraController.kt`, `LookBand.kt`,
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
(`updateWideCamera`), and the scripts' `melon.wide` requests come in through `DesktopEventMessenger` ([Lua scripts](README.md#lua-scripts)). As in the app they do
nothing while the camera is off (no `--wide-camera on` or game setting), and the camera eases to them in wall-clock time, so a short
unthrottled run shows only part of the move, and only `--window-shot` shows the camera's window (`--screenshot` is the whole frame).

For [looking around](../docs/mods-details.md#looking-around) the controller reads `MelonInstance::getLookLimits` and asks for the band with
`setLookBand`, both on the UI thread. `FrameView::ViewOffsetX` and `Y` say where a frame was drawn, and the camera places its window by
that. What draws without a window (the frames before the camera's first, save state pictures) and the filters and Lua passes take the part
centered on the DS screen (`FrameView::NativeGuard`). With a widest view no wider than the shown one the camera is on only while the core
can look around. Otherwise the right stick stays the touch cursor.

### Camera input

Input, while it's on and no menu is over the game: the right stick pans (see [Input](README.md#input) for R3), the D-pad and the left stick count
as the player moving (Return to center when moving), the Wide camera zoom hotkey steps out a quarter at a time to the widest view and
back to 1x, and the step it picks is remembered in the game's settings (`mods.wideCameraZoom`) to start from next time. The mouse on the
top screen's picture drags it (left button) and zooms with the wheel (each notch a pinch of 1.08, away from you in), as a finger does on
the phone; neither is remembered. A menu opening over the game, a pause or the window losing the focus lets go of what was held.

### EXPAND in a window

A GBA game's `mods.gbaExpand` (Game settings > Mods, only for a game `GbaWideView::isKnown` has), or `--wide` with any width but 256, turns
it on as the game boots; `EXPAND:` lines on stdout say the view and the margins, which grow by 22 while the camera pans. `GbaExpandView` (`src/camera/GbaExpand.cpp`) makes the view
from the window's drawable size, and `GameSession::FollowWindowShape` makes it again after a resize. So `--window 1720,800` shows
344 x 160 and `--window 720,1280` 240 x 426. `--wide-camera`, `--wide-camera-zoom` and the camera's rows of the game's settings apply;
`--wide-margin` and `--wide-camera-max` don't, as the widest view is 2x or what 768 x 640 leaves.

`--screenshot`, F12 and `--at N:shot=` save the whole drawn frame, as for a wide DS game. The save slots' pictures and the
picture beside the pause menu are the game's own 240 x 160, wherever the camera is, as rewind's. The Keep aspect fit fills the window, as the view has its shape to
3 game pixels; Integer scale can leave bars.

The Mods tab knows a game by the CRC32 the metadata sync stored, else it reads the ROM once in the background (`ReadRomCrc32`), so the
row can come a moment after the tab. An online-only file isn't read, so its row waits until the library has read the game.

## Lua scripts

### Which scripts

**Which scripts.** A game's settings keep its script folder (`mods.luaScriptFolder`, a path) and its scripts with their switches and
option values (`mods.luaScripts`, the app's `RomModsConfigDto` JSON) in `library.db`'s `rom_config`. At each boot the list is brought in
step with the folder (`LuaScriptFolderSync`: new scripts start off, gone ones are dropped, an unreadable or suddenly empty folder keeps
the list) and stored if it changed. Then the enabled scripts are read (1 MB each), their headers parsed and their option values
resolved. The game settings' Lua scripts section links the folder and switches scripts on ([Menus](README.md#menus), Mods); `--lua-script` runs
scripts for one run. As in the app, a mod can sit in its own subfolder (`pokemon-battle-info/battle_info.lua`): a subfolder `.lua` file
is a script when its first line is a `-- description:` header, it's known by its path with `/`, and it takes its modules and images
from its own folder; a listing that isn't whole keeps the known subfolder scripts and says so on stderr (MODS.md, "Script folder and
the Mods tab").

### What they get

**What they get.** The folder's modules and PNGs, within `LuaScriptFolderContent`'s caps (an image's size is read with WIC first, so
one over 1024 a side or past the 4M pixel budget is never decoded); their saved `melon.storage` from
`<profile>/lua-data/<game code>/<script>.bin` (homebrew by a hash of the game's settings key); and `melon.state` loads, which the app
refuses under RetroAchievements hardcore as the app does (where no script runs at all). A script that can't be read is reported as switched off
with the app's reason, as a toast and on stderr, like a script that stops on an error.

### Storage

**Storage.** Snapshots are written on a thread of the session's own whenever native says some are waiting (every 10 s of changes, a
`flush()`, a pause), and on the spot before the next boot reads them and when the game stops or the app quits.

### Requests

**Requests.** Each `melon.screen`, `melon.emu` and `melon.wide` request goes through the app's arbiters (`src/lua/requests/`,
`src/camera/LuaWideCameraRequests`) on the UI thread: the newest running script wins, a stopped script's requests go away, and the
session's end puts everything back. The effects go to the presenter, where a `--tilt-shift`, `--bloom` or `--haze`, `--dof`, `--shade`
or `--sun` given for the run wins over the scripts' effect of that kind. The swap is the windows' swap for the session only
(`desktop_swap_screens` stays the player's), fast forward is the toggle (a held Tab isn't touched), and a layout goes between `--layout`
and the game's own ([Layouts and backgrounds](README.md#layouts-and-backgrounds)). The player's own swap, fast forward toggle or layout pick ends
a script's hold on it, as in the app. `show_controls` has nothing to show here (no touch controls), so it changes nothing. A state a
script loads is logged (the app resets its achievement indicators there). Events still on their way from a session that ended are
dropped, so a stopping script can't reach the next game.

## Sound

The game's sound plays through an SDL audio callback, ported from the app's Oboe output: the callback steers the buffered sound
towards a target by nudging the SPU's resampling ratio by up to 0.5% (the app's drift control), primes before it plays, fades in and out
of gaps, and trims what fast forward leaves. Since a PC runs a frame in a few milliseconds and its frames come in bunches when one is
slow, the emulator thread moves each frame's sound into a ring of its own (8192 frames) instead of the callback reading the SPU's
(2048), with targets of 1500, 2000 and 2800 frames (31, 42 and 58 ms) for low, medium and high latency (256, 512 and 1024 frames a
callback). Fast forward is the app's: silent while muted (the default), sped up and pitched up at its speed when it isn't, and silent
when it's unlimited. As in the app, the emulator runs 60 frames a second, a little faster than the DS's 59.83 Hz (paced to the display or
on the timer, see [Frame pacing](README.md#frame-pacing)), so the ratio's base is 60 / 59.83 (the app's `OboeCallback::updateOutputSkew`), times
the speed for fast forward, and the drift control takes up the rest, such as a 59.94 Hz monitor's. `--audio-log` prints the fill, the
filtered fill, the ratio, underruns and overflows once a second.

### Going to sleep

On Linux systemd freezes the user's processes some seconds before the machine is really off, and the sound card meanwhile plays its ring buffer
(0.7 s with PipeWire's defaults) over and over. So the app (`src/SleepWatch.cpp`) holds a `delay` inhibitor lock from logind on the
system bus and listens for its `PrepareForSleep`. When a sleep is announced it silences the game, pauses it, and lets go of the lock once
it has played silence for the longest buffer of the cards that are open (`/proc/asound/card*/pcm*p/sub*/hw_params`) plus 0.1 s for the
sound server. That's about 0.8 s with a game running, next to nothing with a paused one or none, and never more than 2 s. The log says
`sleep: the computer may sleep after 785 ms`.

A game that's saving runs on, muted, until its save is in the file, which the writer thread then writes 1 s after the game's last change
(it's 1 to 2 s otherwise, too long for some saves made just before a sleep). A save the game still changes 0.9 s into the sleep stays out of
the file until after the wake, so a game that runs never leaves a half one there: the old save is whole, and the new one is only lost if the
computer never wakes. The hold itself doesn't wait for the end of a save, as a pause by the player does, but it comes after a load, rewind, reset or exit that does.

On wake the game goes on, unless it was paused or has a menu over it, once the window shows pictures without a wait again, or after 5 s:
the desktop can take a few seconds until it shows anything. logind or the bus going away during the sleep counts as the wake. Without a
system bus or logind nothing changes, and when logind refuses the lock the game still pauses, but the sleep doesn't wait for it.

On Windows the same happens at `WM_POWERBROADCAST` with `PBT_APMSUSPEND`, which comes before sleep and hibernation. A hidden window on a
thread of its own gets it, and doesn't answer until the game is held and its save is in the file, 1.95 s at most, as Windows waits about
2 s. That window is also registered with `RegisterSuspendResumeNotification`, as modern standby only tells programs that ask. The game goes
on at `PBT_APMRESUMEAUTOMATIC` or `PBT_APMRESUMESUSPEND`, or 30 s after the hold when neither came, since a timer that runs means that the
computer is awake.

### Shutting down and signing out

The app ends as with Quit, but without a question, and a save the game is in the middle of is finished first, at full speed. On Windows
the hidden window above gets `WM_ENDSESSION` and answers once everything is written, after 4.5 s at most, as Windows may end the process
after 5 s; a shutdown that is called off changes nothing. On Linux `SIGTERM` is a Quit, so it can stop at a question about an unlock that
wasn't sent; the game is paused behind it and its save written. When the X server is gone first, Xlib would end the process at once, so
the app (`src/DisplayLoss.cpp`) lets the game finish its save and writes the files before that, in 10 s at most.
A lost Wayland compositor is a Quit.

### Microphone

Settings > Audio > Microphone source, or a game's own in its settings: None, Blow (the core's recording of blowing, over and over) or Device
microphone (the system's default recording device). The setting applies to a running game at once, unless the game has its own. The app
starts at Blow; here it's None, as some games (Phantom Hourglass, Nintendogs) listen from their start. Toggle microphone (unbound) switches it for the game that runs.

`src/MicInput` opens the device only while a game listens to it, and closes it in a menu, a pause, the computer's sleep and at the end. A game listens
while the core reads its samples, about every 32 ms; 1.5 s without a read close the device, also when the DS sleeps with its lid closed, and
the next read opens it again. A thread of its own opens and closes it, SDL's callback resamples to the core's rate into a ring without
locks, and the emulator thread takes what's there, or silence. So the game runs on with a device that's missing, unplugged or slow to open; only the
sound output, if it's opened at that very moment, can wait for it inside SDL. A toast says once a game that the device can't be opened, and it's
tried again when one is plugged in or the game goes on. The log's `microphone:` lines say when it opened and closed.

## Frame pacing

### The vsyncs

**The vsyncs** come from a thread of their own (`src/VsyncSource.cpp`, the desktop's Choreographer) that waits for each vertical
blank of the monitor the main window is on (DXGI's `IDXGIOutput::WaitForVBlank`), and picks the monitor again within a few vsyncs when
the window moves to another one. Its times are on the app's clock (`monotonicNanos()`: MinGW's `CLOCK_MONOTONIC` reads
QueryPerformanceCounter, as `std::chrono::steady_clock` does). Detached, the second window's monitor isn't followed.

### The vsync source on Linux

On Linux the thread waits for the DRM vblanks (`drmWaitVBlank`, libdrm) of the output that shows the main window, and hands on the
kernel's time of each vblank (`CLOCK_MONOTONIC`), so a late wake doesn't move the grid. The compositor stays DRM master; any client
that can open the card may wait for its vblanks, and the seat's user can (logind's ACL on `/dev/dri/card*`). A card opened while it
had no master (the compositor switched away) gives the master role straight back. Only the cards that sysfs shows driving a display
(`/sys/class/drm/card1-DP-4/status` and `enabled`) are opened, so a sleeping GPU stays asleep. Of their connected connectors on a
running CRTC, the output is the only one whose kernel name (`DP-4`) is a word of SDL's display name (sdl2-compat's Wayland name
`... DP-4-DP1080P60`, its X11 name `DP-4 22"`), else the only one at the display's mode. SDL2 on Xorg names a display by its monitor
(`DELL U2720Q 27"`), so there the mode decides, and two monitors at the same mode find none. When the main window goes to another
monitor (`SDL_WINDOWEVENT_DISPLAY_CHANGED`) the thread finds the output again within 16 vsyncs, and after a failed wait (the output off
or gone) it opens the card again after a pause of 16 ms. While no output matches it reads the cards again once a second, or at once
when the window goes to another monitor.

While no output can be used (no card this user can open, as in a sandbox; the display on a GPU without DRM, as NVIDIA without
`nvidia-drm.modeset=1`, unless another card's output has its mode; no single match), or after 3 failed waits in a row (simpledrm has no
vblanks), the time each swap of the main window returns (swap interval 1) is the vsync instead, and the DRM vblanks take over again
once a wait works; never both. Each change of source is one line: `vsync: DRM vblanks of /dev/dri/card1 DP-4 (1280x720 at 60 Hz)`, or
`vsync: the main window's swaps (...)` with the reason. With VSync off, the timer runs the game, as on Windows without a vsync
thread. The swaps are the weaker source: under a full CPU load their times scatter by up to 8 ms, and pacing locked 71% of frames
where the DRM vblanks held 99%. The test switch `MELONADE_TEST_VSYNC_SOURCE` forces a source for a run: `swap` the swaps, `timer` the
timer, `bad-crtc` DRM waits on a CRTC that isn't there, which fail, so the swaps take over.

On Wayland the compositor keeps the monitor's mode: exclusive fullscreen is the monitor's own mode with the picture scaled, so Force
60 Hz changes nothing there. An X11 run under XWayland doesn't change it either: XWayland can't set the monitor's mode.

### The emulator thread

**The emulator thread** (`src/EmulatorThread.cpp`) does what the app's `emulate()` does: at normal speed, with VSync on and a refresh
within 0.5% of 60, 120, 180 or 240 Hz, each frame starts on the grid (`VsyncFramePacer`) and is due a frame later, or two with Triple
buffering (`frame_pacing_buffer`); otherwise, the timer runs it at 60 fps. The first frame after a pause starts at once and pacing locks
on again after it. Fast forward runs on the timer at its speed, `--unthrottled` as fast as it can.

### The UI thread

**The UI thread** presents once per vsync, as the app's render thread does on each Choreographer callback: the newest frame due on that
vsync (within half a refresh), waiting for the one being emulated until the next vsync less twice the mean present when it can still be
due, or the previous frame again. The main window swaps with interval 1, the second window with 0. The frame queue's own wait is a timed
condition variable, which winpthreads wakes on the system timer's 15.6 ms ticks whatever `timeBeginPeriod` asks, so the desktop waits
on an event the emulator thread sets after each frame and a high-resolution timer instead (`EmulatorThread::WaitForFrame`). On this PC's
NVIDIA driver a swap with interval 1 waits for the vblank, which makes the mean present a refresh, so nothing is waited for and each
pass presents right after its vsync. The menus with no game running (or over a paused one) still draw about 60 times a second: the
vsyncs closer than that to the last one drawn are left out.

A step of the UI thread's loop that takes half a second or more, during which the picture stands still, is one line in the log:
`ui: showing the picture (the window's swap) took 1.0 s`. On XWayland that's what a compositor that shows nothing looks like: each
swap, or the drawing after it, waits a second or more. After a sleep of the computer the time the process was frozen counts too.

### Force 60 Hz

**Force 60 Hz** (`frame_pacing_lock_60hz`) only does something in exclusive fullscreen: the mode taken is the monitor's resolution at
the lowest refresh rate that's a multiple of 60 it has (60, then 120, ...), so the frames can lock to it; a monitor with none keeps its
own mode. Windowed and borderless, the monitor's rate is what it is (a 144 or 165 Hz monitor doesn't lock, and the timer runs the game).
It's off by default (on in the app): it only helps a 144 or 165 Hz monitor without G-Sync or FreeSync, where 60 fps can't land evenly
on the refreshes; with variable refresh any rate is smooth.

### The pacing line

Hidden and unthrottled runs never pace: no vsync thread, swap interval 0, as before. With it on, the run's summary has a line such as
`pacing: 600 frames at normal speed, 100.0% paced, 99.8% locked, divisor 1, refresh 16.6739 ms (59.974 Hz), 0 on the timer; present
loop on 605 vsyncs, 4 missed`: the frames at normal speed, how many were paced and locked to the grid, the last frame's refreshes per
frame, the measured refresh, the frames the timer ran with VSync on, and how many vsyncs the UI thread was too busy to present on.

## Screen filters

### How the screens are drawn

The screens are drawn the way the app's `DSRenderer` draws them, through ports of its code in `src/render/`: `ScreenRenderer` (the
screen quads, the screen shadow, deband in the screen shader where that's cheaper than the pre-pass, GPU::Comp1x's 1x shader and the
output cap's need; one per window, as the app has one per surface), `VideoFilterPipeline` (the filter's pre-passes in order at their
scale, deband as a pre-pass, the 1x expand pass, the Lua shading, sun shadows, depth of field, haze, bloom, vignette and tilt-shift passes) and `Shader` (the app's `Shader` and `ShaderFactory`). The
filters are the app's twelve (`VideoFiltering`; the settings list leaves out Scanlines as the app's does), with smooth gradients
(deband), the DS and GBA screen colors (Pokefan531's color profiles) and the screen shadow. Where the screens go, and the background under them, come
from the [layouts](README.md#layouts-and-backgrounds). `--window-shot` shows the filtered screens with their background, `--screenshot` the raw frame
as before.

### Lua drawings

A Lua script's `melon.draw` drawings (the frame's overlay texture, `FrameQueue::updateOverlay`) go on as `DSRenderer` puts them: each screen,
then its drawings, so a screen drawn over the other covers the other's drawings too. They're never filtered: the app's `OverlayShader`, nearest
and premultiplied (`GL_ONE, GL_ONE_MINUS_SRC_ALPHA`), at the screen's opacity, over the native 256 x 192 of that screen (`ScreenDrawing.overlay`):
with the WideMelon camera that rect in the window, cut to the picture, and for the desktop's own placements and a detached window's fit the
native screen in the middle of the shown one. Over a GBA game's picture go their first 240 x 160 pixels. Each window draws its own screen's. `--screenshot`, the `screenshot` step, F12 and the slots'
pictures blend them over the frame only with `video_lua_drawings_in_state_pictures` on, as the app's save state pictures
(`ScreenshotRenderer`): nearest from the 2x drawings, averaged 2 x 2 at 1x.

### Shader files

The shaders aren't copied by hand. `shaders/` holds what the app's `common/opengl/shaders/*.kt` and `VideoFilterShaderProvider.kt` give: a `.vert`
and a `.frag` for every shader (the tilt-shift and bloom ones built on each `get()` too), and `shaders.json` with each shader's texture filtering
and the filter table (each filter's screen shader, its pre-passes with their scale and `nativeResolutionOnly`, and whether it can fold
deband in). The build embeds the folder in the exe (`EmbedShaders.cmake` makes `generated/shader_files.inc`). The app's JVM unit test
`DesktopShaderExportTest` writes them, from PowerShell at the repo root:

    .\gradlew.bat :app:testGitHubProdDebugUnitTest "-Pandroid.injected.build.abi=x86_64" "-Pmelonade.exportShaders" --tests "me.magnum.melonds.common.opengl.DesktopShaderExportTest"

and every unit test run without `-Pmelonade.exportShaders` fails when the files here differ from the Kotlin, or one is left over from a
shader that's gone, so they can't drift. After changing a shader or the filter table in the app, export them and commit `shaders/`
with the change. Their license notices (2xBR and HQx are GPL 2 or later, MMPX MIT) are in `licenses/shaders.txt`, which `build.sh`
copies into the release's `licenses/`. The shaders are GLSL ES 1.00 and 3.00. The loader gives those without a `#version` the `#version 100` they mean, adds the app's
defines (`COLOR_CORRECTION`, `GBA_COLOR_CORRECTION`, `DEBAND`) on the line after `#version`, as `ShaderFactory` does, and makes one change of its own
(`ForDesktop` in `src/render/Shader.cpp`): the app's precision block (`#ifdef GL_FRAGMENT_PRECISION_HIGH` highp, else mediump) becomes
plain `precision highp float;`, the branch phones take. NVIDIA's ES driver doesn't define that macro, so without it those shaders ran
at 16-bit mediump there, and 2xBR, whose color compares need highp, drew as no filter at all. Deband folds into the screen shader
whenever the app's would (its `debug.melonade.debandfold` default); the desktop has no switch for it.

## Layouts and backgrounds

### How the screens are placed

The screens are placed by the app's layouts (`src/layout/`, ports of `domain/model/layout`, `impl/dtos/layout`, `DefaultLayoutProvider.kt`,
`UILayoutProvider.kt`, `ScreensDrawing.kt` and `WideTopScreen.kt`) and drawn as `DSRenderer` draws them (`src/render/ScreenRenderer.cpp`):
each screen at its rect with its opacity, the bottom one over the top one when the layout puts it on top, a wide layout's top screen
letterboxed (or a normal layout's grown for WideMelon), the swap putting the DS top screen in the layout's bottom rect, and the layout's
background under them, then the screen shadows. The Lua effects (`--bloom`, `--haze`, `--shade`, `--sun`, `--dof`, `--tilt-shift`) are
pre-passes over the frame's DS top screen half before it's placed, as the app's, so they go wherever that screen goes (the swap, a
detached window, any layout) with its opacity, and never touch the background or the bottom screen; a layout that leaves the top screen out
still runs them. Every layout places the screens for the shown frame, without the sun's guard band (`--sun-guard`), and leaves the band out.

### The list

**The list** (Settings > Screens > Layout, a game's settings, the pause menu, F2, `--layout`), as the app's: its **Default** layout, built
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

### layouts.json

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
pair). The [layout editor](README.md#layout-editor) and the list's rename, copy and delete write it, each change at once, through a `.tmp` file that
replaces it in one step; a file that didn't parse is never written over (the editor says so, and saving does nothing).

### Detached windows

**Detached windows** each get a one-screen layout by the screen they show (it goes with the screen when they're swapped): the layout's
`detached.top` or `detached.bottom` variants, picked by the same rule for that window's size (with the screen centered as the app's
`buildSingleScreenLayout` when there's none of its orientation), with their own background and the screen's place, size and opacity. A
layout without them shows the screen at the window's fit (`desktop_fit_top`, `desktop_fit_bottom`: keep aspect, integer, stretch, F10) as
before, with the background the together layout has for that window's size.

### Backgrounds

**Backgrounds** (`src/render/Backgrounds.cpp`) come by the layout's `backgroundId`: the app's fourteen built-in ones (`app/src/main/assets/
backgrounds`, embedded in the exe by `EmbedBackgrounds.cmake` from the app's own files, so they can't drift; the app's `BuiltInBackgrounds`
order, names and ids, so a phone layout with Crimson shows Crimson here) and the user's from `backgrounds.json` in the profile folder (the
app's file: `id`, `name`, `uri`; the `uri` is a path or a `file:///` URI here, a phone's `content://` ones can't be opened and show nothing),
or `--background` for a run. They're placed as `BackgroundLayer.getBackgroundCoords` places them in the six modes (stretch; fit center, top, left,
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

### SVG backgrounds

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

## Layout editor

### Ways in

**Ways in.** The layout lists (Settings > Screens > Layout, a game's settings, the pause menu's Layout) start with New layout, which
starts from the Default as the app's does; a custom layout's options button (Right from its row, or the mouse) has Edit, Rename, Copy
(asks the copy's name, as the app's) and Delete (asked first, with Cancel picked: the app deletes at once with an Undo). The built-in layouts have no options,
as the app's Default has none. The pause menu's Edit layout opens the layout in use; with a built-in one in use it's New layout from this
one, which starts from what the window shows (the arrangement on whole pixels, placed for a 256-wide frame so WideMelon grows it as it
does a normal layout; asked again after a swap or a resize, and back after an undone Reset), is saved with those screens even when
nothing was changed, and once saved takes the built-in's place where that came from (the game's own, the run's or the global one). `--open layout-editor`, `layout-editor/new` and `layout-editor/ID` open it for
hidden checks (over the pause menu with a game, over the layouts list without). Deleting the global layout puts the Default back in
`input_layout_id`, as the app falls back; a game whose own layout is gone uses the global one, as before.

### What it shows

**What it shows.** The window being edited shows the layout as it's edited, drawn by the renderer: the game's frame where the screens
are (paused, as under every menu) with the layout's background, or with no game the background under the app's stand-ins (blue for the
top screen, red for the bottom, half see-through until picked). The selected screen gets the app's corner handles; a bar at the top has
the menu button, the layout's name (and "not saved"), which variant is edited and the selected screen's size and place.

### Which variant it edits

**Which variant.** The one made for the window's drawable size, as the app edits the one for the current display. A layout without one
shows what the window would (another size's variant scaled, or the default layout), and the first change makes a variant for this size
from it, which the bar says ("the 1080 x 2340 variant scaled; the first change makes one for this size"). Only what's changed is written
into a variant: its screens, its background, its widescreen ratio; the on-screen buttons, the other variants and layouts and every field
the desktop doesn't know stay as they were, byte for byte. A window resized while the editor is open goes on with the variant for its new
size, also under one of its cards. **Detached**, it edits the focused window's one-screen layout (the `detached` pair's `top` or
`bottom`, by the screen it shows), and the menu's Edit the other window switches; the second window shows the layout itself and the main
window a copy of it to work on. A layout whose `detached` pair didn't parse (kept in the file as it was) can't be edited detached: the
editor says so and doesn't open, and editing it together leaves the pair alone.

### The screen's panel

**The screen's panel** (the app's item panel, docked on the side away from the screen): size (a pixel a step; width and height when
free), aspect ratio, the top screen's widescreen ratio (Off, 16:10, 16:9, 20:9, 21:9: the variant's `wideAspect`, the top screen widened
as the app's Wide chip does), scale (1x, 2x, 3x where they fit, and Fit), opacity (5% steps), above the other screen, center horizontally
and vertically, swap places with the other screen, remove this screen (the menu adds it back), Done.

### The editor menu

**The menu** (the app's): Properties (the name on the on-screen keyboard, and the orientation and buttons' opacity the phone uses),
Background (the app's built-ins and the user's from `backgrounds.json`, None, the six modes, and Add an image file, which goes into
`backgrounds.json` with its path, relative for an image in the profile folder; that's the file dialog, after the frame, so it needs a mouse or keyboard except in
[Game Mode](#steamos-game-mode), and isn't offered in a hidden run), Snap to grid and Grid size, Add the top or bottom screen when one was removed, Undo, Edit the other
window (detached), Revert changes (to the layout as saved last), Reset to default (no variants of its own; detached, no detached pair),
Save, Save and exit, Exit without saving (asked when there are unsaved changes). A layout without a name asks for one before it's saved,
with the app's "My Layout". Back with nothing selected leaves, asking first (Keep editing, Discard, or Save, which also exits) when
something's unsaved.

### Snapping

**Snapping** (`LayoutEditorSnapping.kt`, on with Snap to grid, the default as in the app): a dragged screen's nearer edge goes to the
nearest line: the grid every 16, 32 or 48 reference pixels out from the window's middle, the window's edges, the place that centers it,
and the other screen's edges and middle within 5% of its size; a corner handle snaps the dragged corner the same way. The D-pad never
snaps (as the app's), and with snapping on the left stick and Shift+arrows step to the next of those lines instead of 16 pixels, so a
controller can line screens up too.

### Where it differs from the app

**Where it differs from the app.** Its changes show at once (the app's dialogs have OK and Cancel), and
the list asks before a delete instead of offering an Undo. It has no on-screen buttons to add or place (a PC draws none; the ones in a
layout stay as they are), no floating menu button to drag (the bar's button stays put), and no folds. Swap places and the editor for the
detached windows are the desktop's own. The game behind it is paused, as under every menu. The pause menu's edit of a built-in layout
makes a new one from what it shows, where the app only edits custom layouts.

## Windows and detached screens

### Window size and fullscreen

The process is per-monitor DPI aware: window sizes are real pixels on every monitor, and Windows
doesn't blur-scale them on a high-DPI one. A first run opens the windows at `--window-scale` (2) times
the monitor's scale, so at 150% a 2x window is 3x in pixels, the size it had before; `--hidden` runs
keep the plain window scale. The main window remembers its size, position and monitor
(found again by name). A place is fitted to its monitor's usable area with its title bar and borders, and centered when its monitor is gone or its title bar would be off every monitor. F11 toggles
fullscreen on the focused window: the main window goes borderless or exclusive
(`desktop_fullscreen_mode`, exclusive at the monitor's own mode, or with Force 60 Hz at a multiple of 60 Hz, see
[Frame pacing](README.md#frame-pacing)), the second one always borderless on its own monitor. Settings > Screens has the main window's
as a switch, which shows the window's real state (also after the desktop's own window menu changed it), and its mode, which a
fullscreen window takes at once. A change by the window manager is remembered like F11's. Both rows are left out in SteamOS Game Mode,
where the app is always fullscreen.

### Wayland and X11

On Linux SDL picks Wayland or X11. sdl2-compat (SDL3), which new distros ship as their SDL2, uses Wayland when the session has
it, and X11 (XWayland) with `SDL_VIDEODRIVER=x11`; SDL2 2.32 itself tries X11 first, so it runs on XWayland unless
`SDL_VIDEODRIVER=wayland`. Started from Steam in a desktop session (`SteamGameId` is set), the app asks for X11 first, because Steam
Input seems to find the focused game through X11: with a Wayland window it keeps its desktop layout on, and the pad's buttons arrive as keys.
A driver set in `SDL_VIDEODRIVER` wins. Wayland doesn't let an app set or
read its windows' positions or switch a monitor's mode, and this is the protocol's rule, not a bug. So on Wayland each window remembers
only its size: the compositor places it, and a position saved by an X11 or Windows session stays in `settings.json` for the next
one. Exclusive fullscreen leaves the monitor in its mode and acts as borderless, and Force 60 Hz changes nothing. The windows
carry the app ID `melonade-desktop`, the menu entry's name, so the taskbar shows its icon and name. With sdl2-compat the windows
are sized in pixels on a scaled monitor as on Windows (SDL scales them to the display); where the drawable is bigger than its
window (`SDL_VIDEO_WAYLAND_SCALE_TO_DISPLAY=0`, or SDL2 itself), the menus are scaled by the difference, so they fit the same, and
the window sizes are held in SDL's points but saved in pixels (`windows: 1.50 pixels a window unit` in the log), so a profile opens at
the same size with either.
A known limit: started detached on KWin, F9 twice in one run can leave the main window at its together size when detached again,
as the compositor sends back the size it had before.

### The context under Steam

Steam's in-game overlay draws into the app's GLX swaps, but not over an ES context: nothing shows, while Steam still gives the overlay the
pad, so the app seems to ignore every input. That was seen on Linux, and Windows' WGL swaps are treated the same. Started from Steam on
Windows, or on X11 in a Linux desktop session, the app therefore asks for a desktop OpenGL 4.5 core context (`src/GLProfile.cpp`).
`GL_ARB_ES3_2_compatibility` lets it run the same `#version 320 es` shaders. It's tried with a hidden window and two small shaders
first. When that fails, or the app's own contexts do, the app uses ES and says so in a `GL:` line. The Compute program cache holds both
contexts' programs, as its keys have the GL version. Game Mode and starts outside Steam keep the ES context. `--desktop-gl` asks for
the desktop one without Steam.

### Detached

Detached (F9, `--detach`), the top and bottom screens each get a window, "melonadeDS: top" (the main
window) and "melonadeDS: bottom". Each has its own size, place, monitor and fullscreen, remembered
separately (the main window has one place for together and one for detached), and each screen its own
layout from the layout in use ([Layouts and backgrounds](README.md#layouts-and-backgrounds)) or, without one, its own
fit: keep aspect (black bars), integer scale (the biggest whole multiple, bars all around), or stretch.
With `--wide` the top screen's aspect follows the wide width. Swap screens (F1) keeps the windows
where they are and swaps what they show; the fit goes with the screen. Touch comes from the mouse in
whichever window shows the bottom screen. Closing the second window goes back to together; closing
the main one quits. The second window can have no title bar (`desktop_bottom_no_title`; drag it by
the black bars or with Alt held, resize it at its edges) and stay on top (`desktop_bottom_on_top`).

### SteamOS Game Mode

Game Mode runs the app inside gamescope, which the app tells by `GAMESCOPE_WAYLAND_DISPLAY` (gamescope sets it for what it starts).
gamescope shows one window and none of the desktop's dialogs, so there:

- Files and folders are picked in the app's own [file browser](#the-file-browser).
- The app always starts borderless fullscreen, unless `--window` is given. The stored window places are Desktop Mode's: they're
  neither used nor written.
- Detached screens are together for the run (`desktop_screens`, F9, `--detach`), and the settings and the pause menu leave their rows
  out. The stored setting stays as it was.

### One context, two windows

Both windows draw the same frame with one GL context, made current on each in turn. Only the main
window waits for vsync (`frame_pacing_vsync`); the second swaps with interval 0, so detaching doesn't halve the frame rate.
WGL sets the swap interval per window on NVIDIA, which the frontend checks when it detaches (it
prints which); on a driver that keeps it per context it's set before each swap instead.
`--hidden` runs never go fullscreen and save no window places unless `--save-window-places` asks.

## Differences from the app

### JIT

The JIT is on by default, as in the app, but without the app's fast memory (`--fastmem` turns that on). On Windows with a
Ryzen 7 7800X3D it was 13 to 83% faster than the interpreter in six games, with the software renderer and with OpenGL. The
`enable_jit` setting or `--no-jit` turns it off. The app runs the ARM64 JIT, which the x86-64 one here doesn't test.

### Drawing, layouts and pacing

The screens are drawn with the app's filters, deband, layouts and backgrounds ([Screen filters](README.md#screen-filters), [Layouts and
backgrounds](README.md#layouts-and-backgrounds)) and paced to the display's vsync as the app's frames are ([Frame pacing](README.md#frame-pacing),
the grid following the main window's monitor only), but not with its on-screen controls (a PC has none to touch). The layout editor edits the screens only, and differs from the app's in the ways [its section](README.md#layout-editor) lists. A window picks or scales a layout's variant by its own rule, SVG backgrounds draw no
`<text>`, and WebP or HEIF background images aren't read. The app draws a background with whatever blending the previous frame left on,
so a translucent pixel of a background comes out darker on the phone; the desktop draws it opaque. The built-in backgrounds are opaque
(or fully transparent), so they look the same. Force 60 Hz picks the mode exclusive fullscreen takes (60 Hz, else
120, 180, ...), where the app asks for the phone's 60 Hz mode for its window; windowed and borderless it does nothing here.

### Game settings and camera

The pause menu has no Game settings, so a game's own microphone source waits for its next start, where the app's applies at once. Widescreen has no wide layout pick; the app's long press is holding confirm or the
mouse for half a second here. They're kept by RetroAchievements hash, where the app keeps them with each ROM file. The WideMelon camera's
zoom has no default controller button (the app's is R3, which switches the right stick here), and the mouse stands in for drag and pinch.
