<img src="./.github/images/icon.png" alt="The melonadeDS icon: two black screens, one above the other, on bright green" width="128" height="128">

# melonadeDS
Yes its AI.

A fork of the [melonDS Android port](https://github.com/rafaelvcaetano/melonDS-android), itself an Android port of [melonDS](https://melonds.kuribo64.net/), a DS and DSi emulator. Needs Android 10 or newer.

<img src="./.github/images/library_unfolded.png" alt="The game library on an unfolded phone" height="440"> <img src="./.github/images/library.png" alt="The game library in portrait" height="440">

|Library list|Settings|Layout editor|Button styles|
|---|---|---|---|
|![The game library as a list](./.github/images/library_list.png)|![Settings](./.github/images/settings.png)|![Layout editor](./.github/images/layout_editor.png)|![Button styles](./.github/images/button_styles.png)|

# What this fork adds
*  Optimizations for OpenGL and Compute (it's probably faster for your device, idk)
*  Compute for Mali devices (probably)
*  Quickly added Vulkan (not finished) because I had a free reset. Use [WatermelonDS](https://github.com/SapphireRhodonite/WatermelonDS) for a stable Vulkan experience
*  SporkGL renderer (experimental)
*  Edge rendering
*  LUA scripts
*  Frame interpolation for 30fps games
*  Frame pacing optimizations
*  Adaptive 3D (experimental)
*  Added [mGBA](https://mgba.io)
*  GBA screen colors, like the GBA games on Switch Online
*  GBA games on either screen of a dual-screen handheld
*  Rind, the mascot, keeps you company on a foldable's cover screen, or beside a GBA game on a dual-screen handheld (off by default)
*  Game panels on a dual-screen handheld: a live map and chip folder beside Mega Man Battle Network 1 and 2 (off by default)
*  Marathon-inspired UI
*  Dark, light and manila themes
*  Game covers and details
*  Controller button styles
*  Key mapping profiles per game
*  Revamped layout editor
*  [WideMelon](https://github.com/pruefsumme/widemelon) widescreen (also EXPAND from [PokeDaisy](https://gitlab.com/pokedaisy/pokedaisy))
*  Upscaled display capture (White 2 and Golden Sun Dark Dawn titles)
*  Smooth gradients
*  Precise depth
*  Settings and save backups
*  Performance overlay
*  Windows and Linux app
*  Rewind

No local multiplayer or DSi SD cards. Slow on 32 bit devices.

## What some of them look like
Off on the left, on on the right. OpenGL at 4x, same frame on both sides.

|Edge marking|Precise depth (experimental)|
|---|---|
|![A Pokemon Center counter in Pokemon Platinum, without and with dark outlines around the 3D models](./.github/images/compare/edge-marking.png)|![A black ship in Pokemon White 2, its red windows breaking up with the setting off and steady with it on](./.github/images/compare/precise-depth.gif)|
|Draws the outlines games add around 3D models|Fixes overlap flickering in some games. Watch the red windows|

**Smooth gradients**: smooths banding in gradients and backgrounds. Look at the floor.

![The green screen in Pokemon White 2, with visible color bands and with smooth ones](./.github/images/compare/smooth-gradients.png)

# Renderers
|Renderer|Resolution|What it is|
|---|---|---|
|Software (default)|1x|Runs on the CPU. Most accurate to DS hardware, no upscaling or widescreen|
|OpenGL|up to 16x|Runs on the GPU. Less accurate to DS hardware, all Lua screen effects work|
|Compute|up to 8x|Runs on the GPU. Accurate to DS hardware, heavier than OpenGL|
|SporkGL (experimental)|up to 8x|Hybrid of OpenGL and Compute: OpenGL's rasterizer with Compute's pixel code. Same picture as Compute, usually faster, half the GPU memory compared to Compute|
|Vulkan (experimental)|up to 16x|3D only, OpenGL does the 2D and the final frame. Same look as OpenGL. Not finished|

Not sure which to use? Try OpenGL 2x first.

# Devices tested
|Device|GPU|OpenGL speed|
|---|---|---|
|Galaxy Z Fold 8|Adreno 840|60 fps at 8x|
|Pixel 8|Mali-G715|60 fps at 4x|
|Retroid Pocket Duo|Adreno 722|60 fps at 4x|
|OnePlus 7 Pro|Adreno 640|60 fps at 4x|
|Shield TV|Tegra X1+|60 fps at 4x|
|ROG Ally X (SteamOS)|AMD|Works|
|Windows and Linux PC|NVIDIA, AMD|Works|

Average speed in a few games. Heavy games can be slower.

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

Windows and Linux app: [desktop/README.md](desktop/README.md)

Windows, one command in PowerShell: `irm https://raw.githubusercontent.com/NeytotheNey/melonadeDS/main/desktop/install.ps1 | iex`

Linux, one command: `curl -fsSL https://raw.githubusercontent.com/NeytotheNey/melonadeDS/main/desktop/install.sh | bash`

Release builds need `MELONDS_KEYSTORE`, `MELONDS_KEYSTORE_PASSWORD`, `MELONDS_KEY_ALIAS` and `MELONDS_KEY_PASSWORD` in `local.properties`.
