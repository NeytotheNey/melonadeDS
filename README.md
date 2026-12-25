<img src="./.github/images/icon.png" alt="The melonadeDS icon: Rind, a robot bunny" width="128" height="128">

# melonadeDS
Yes its AI.

A fork of the [melonDS Android port](https://github.com/rafaelvcaetano/melonDS-android), itself an Android port of [melonDS](https://melonds.kuribo64.net/), a DS and DSi emulator. Needs Android 10 or newer. The release has an Android APK and a portable 64-bit Windows zip. On Linux and SteamOS, build the desktop app yourself with `./desktop/build-linux.sh`.

The game library, unfolded and in portrait, with placeholder games:

<img src="./.github/images/library_unfolded.png" alt="The game library on an unfolded phone" height="440"> <img src="./.github/images/library.png" alt="The game library in portrait" height="440">

|Library as a list|Settings|Layout editor|Button styles|
|---|---|---|---|
|![The game library as a list](./.github/images/library_list.png)|![Settings](./.github/images/settings.png)|![Layout editor](./.github/images/layout_editor.png)|![Button styles](./.github/images/button_styles.png)|

# What this fork adds
*  Optimizations for OpenGL and Compute (it's probably faster for your device, idk)
*  Compute for Mali devices (probably)
*  Quickly added Vulkan (not finished) because I had a free reset. The Vulkan and SporkGL renderers are both experimental. Use [WatermelonDS](https://github.com/SapphireRhodonite/WatermelonDS) for a stable Vulkan experience
*  Edge rendering
*  LUA scripts
*  Frame interpolation for 30fps games, which moves 3D characters and objects too, not just the camera
*  Adaptive 3D (experimental), which draws the 3D less often when your device can't keep up
*  Covers and game details for DS games from libretro, no account needed
*  Terminal-style menus in a dark (true black), a light and a manila theme, with four accent colors, and an English-only UI
*  Controller button styles, in game and in the layout editor
*  A layout editor with snapping, a grid and aspect-ratio locks
*  WideMelon, a widened 3D view for wide layouts, and per-game Lua scripts (also EXPAND from PokeDaisy)
*  Upscaled display capture, so captured screens stay sharp at higher internal resolutions
*  Smooth gradients, which blends hard color steps before any screen filter
*  GBA screen colors, like the GBA games on Switch Online
*  GBA games on either screen of a dual-screen handheld, with another app on the other one
*  Precise depth (off by default), which fixes flickering ground shadows and decals
*  Frame pacing to the display's vsync, with an optional 60 Hz lock
*  Settings backup and restore, and automatic save backups you can restore from the game's details screen
*  A performance overlay, a performance log and a debug log
*  GBA games with the [mGBA](https://mgba.io) core (save states, rewind, cheats, RetroAchievements and Lua scripts work too)

Not supported: local multiplayer and DSi SD cards. Full speed needs a 64 bit device with JIT and thread rendering on; 32 bit devices have no JIT and run poorly.

# Third-party frontends
ROMs must already be scanned by melonadeDS. Then point the frontend at:
*  Package: `io.github.neytotheney.melonadeds` (`io.github.neytotheney.melonadeds.nightly` for nightly). This is a different package from upstream melonDS (`me.magnum.melonds`), so it installs beside it.
*  Activity: `me.magnum.melonds.ui.emulator.EmulatorActivity`
*  Intent data: the ROM's URI (NDS, GBA, ZIP or 7z), with [read permission granted](https://developer.android.com/reference/android/content/Intent#FLAG_GRANT_READ_URI_PERMISSION). The older `uri` and `PATH` string extras still work but are deprecated.

Pegasus metadata: [melonds.metadata.txt](./.github/pegasus/melonds.metadata.txt), [melonds-nightly.metadata.txt](./.github/pegasus/melonds-nightly.metadata.txt).

If a launched ROM wasn't scanned before, its save goes to `Android/data/io.github.neytotheney.melonadeds/files/saves` instead of next to the ROM.

# Building
You need JDK 21+, the Android SDK, NDK and CMake.

```
git clone --recurse-submodules https://github.com/NeytotheNey/melonadeDS.git
./gradlew :app:assembleGitHubProdDebug -Pandroid.injected.build.abi=arm64-v8a
```

Use `gradlew.bat` on Windows, and `x86_64` instead of `arm64-v8a` for the Android emulator. The APK lands in `app/build/intermediates/apk/gitHubProd/debug/`. To install it with `adb install`, add `-Pandroid.injected.testOnly=false`.

Flavors are `gitHub` (also builds 32 bit ARM) or `playStore`, crossed with `prod` or `nightly`. Debug builds install beside the release app as `io.github.neytotheney.melonadeds.dev` and have optimized native code, so they work for performance tests; add `-PnativeBuildType=Debug` for an unoptimized native build.

Run `./gradlew :app:lint` before you commit. It checks the app with Android Lint and fails only on issues that are not in `app/lint-baseline.xml`; the full report is in `app/build/reports/`. After you fix old issues, run `./gradlew :app:updateLintBaseline` to drop them from the baseline.

There's also a desktop app for Windows and Linux in `desktop/` (see [desktop/README.md](desktop/README.md)). It plays DS games only, no GBA.

The Windows zip is portable. Unzip it to a folder you can write to (not Program Files) and run `melonade-desktop.exe`. It isn't signed, so SmartScreen warns you: click More info, then Run anyway. `portable.txt` keeps the settings in that folder, and saves go next to the ROM. To update, unzip the new version over the old folder.

Release builds need `MELONDS_KEYSTORE`, `MELONDS_KEYSTORE_PASSWORD`, `MELONDS_KEY_ALIAS` and `MELONDS_KEY_PASSWORD` in `local.properties`.
