# Acknowledgements

melonadeDS exists because other people shared their work. This file names the projects we build on, and what we use from each one. Thank you to everyone listed here, and to everyone who contributed to their projects.

If we missed you or got something wrong, please open an issue and we'll fix it.

## Built on

### melonDS

By Arisotura and the melonDS team. <https://melonds.kuribo64.net> (GPL-3.0-or-later)

The DS and DSi emulator at the heart of this app. We also follow later melonDS work in our core, such as the 2D accuracy fixes that came with their "blackmagic3" merge. A fix for a sound memory leak by OrCat Studios is from there too.

### melonDS-android and melonDS-android-lib

By Rafael Caetano (rafaelvcaetano). <https://github.com/rafaelvcaetano/melonDS-android> and <https://github.com/rafaelvcaetano/melonDS-android-lib> (GPL-3.0)

The Android port of melonDS. This app is a fork of the first, and our core is a fork of the second.

### mGBA

By Jeffrey Pfau and the mGBA contributors. <https://mgba.io> (MPL-2.0)

The core that runs Game Boy Advance games. The exact source we build: <https://github.com/mgba-emu/mgba/tree/d93e4449b8b2ed334e70bd1eb629d3a4484851cb>.

## Code and fixes taken from

### WideMelon

By pruefsumme. <https://github.com/pruefsumme/widemelon> (GPL-3.0-or-later)

The widescreen 3D view. Ours is ported from that branch and reworked.

### PokeDaisy

By Lidor Itzhari. <https://gitlab.com/pokedaisy/pokedaisy> (GPL-3.0)

- EXPAND for DS games, which makes the wide view follow Pokémon games. The code that reads what the game is doing is copied from PokeDaisy. The camera's scene zoom, the wide Gen 4 battles and the 2D bars that carry on past the screen edge in the field follow its code and rules.
- EXPAND for GBA games, which draws the Pokémon GBA games past the 240x160 screen. The code that draws it is copied from PokeDaisy (commit `821c0380`), with small edits.

### WatermelonDS

By SapphireRhodonite. <https://github.com/SapphireRhodonite/WatermelonDS> and its core, <https://github.com/SapphireRhodonite/melonDS-android-lib> (GPL-3.0)

- The fix for The World Ends with You's opening cinematic is taken from their core (commit `845587e0`).
- The check for whether a display is one of a handheld's built-in screens is from their app.
- SapphireRhodonite also contributed external display support, settings backup and restore, and input improvements to melonDS-android ([pull request 1479](https://github.com/rafaelvcaetano/melonDS-android/pull/1479)), which we have through the fork.

### UD Nightly

By Umberto-DEV. <https://github.com/Umberto-DEV/melonDS-android> and its core, <https://github.com/Umberto-DEV/melonDS-android-lib> (GPL-3.0)

Fixes for the JIT and the DS's DTCM memory, which make many games run faster and stop a crash. They are taken from their core (commits `fd758240`, `20cf21d7`, `3ad4e940`, `f76940fc`, `ac5e6ba0` and `137c4ba7`).

The fixes for loud microphone input, for changing the microphone source during a game, and for incomplete DSiWare title data follow theirs.

### melonDS DS

By JesseTG. <https://github.com/JesseTG/melonds-ds> (GPL-3.0)

The DSi direct boot setup is adapted from its code. It came to us through melonDS-android.

## Ideas and reference

### WatermelonDS

By SapphireRhodonite. <https://github.com/SapphireRhodonite/WatermelonDS>

Drawing the output no bigger than the screen shows it, while the 3D stays at the full internal resolution, is an idea from WatermelonDS. It came from reading their code.

### PitahayaDS

By Zachy (Chiispiitas). <https://github.com/Chiispiitas/PitahayaDS> (GPL-3.0)

Sorting the software renderer's polygons into bands of lines, so that a line checks only the polygons near it, is an idea from PitahayaDS.

### Algorithms

- Scale2x filter: based on the [Scale2x (EPX) algorithm](https://www.scale2x.it/algorithm) by Andrea Mazzoleni.
- FXAA filter: based on the algorithm by Timothy Lottes (NVIDIA).
- Quilez filter: based on ["Improved texture interpolation"](http://www.iquilezles.org/www/articles/texture/texture.htm) by Iñigo Quílez.
- Smooth gradients: after mpv's deband, itself based on flash3kyuu, with the "Hash without Sine" function by Dave Hoskins (MIT).

## Libraries and assets

The app lists its open source licenses in Settings > About > Licenses.

### Screen filters and colors

| Name | By | License |
|---|---|---|
| 2xBR | Hyllian | GPL-2.0-or-later |
| HQ2x and HQ4x | guest(r) | GPL-2.0-or-later |
| [MMPX](https://casual-effects.com/research/McGuire2021PixelArt/) | Morgan McGuire and Mara Gagiu, adapted for GLSL by hunterk | MIT |
| LCD | Gigaherz | Public domain |
| Scanlines | Themaister | Public domain |
| Sharp (sharp-shimmerless) | zadpos (Woohyun Kang) | Public domain |
| DS screen colors (nds-color) | Pokefan531, from hunterk's Color Mangler | Public domain |

### Fonts and icons

| Name | By | License | Used for |
|---|---|---|---|
| [Jersey 10](https://github.com/scfried/soft-type-jersey) | The Soft Type Project Authors | OFL-1.1 | Menus |
| [JetBrains Mono](https://github.com/JetBrains/JetBrainsMono) | The JetBrains Mono Project Authors | OFL-1.1 | Menus |
| [Roboto](https://github.com/googlefonts/roboto-3-classic) | The Roboto Project Authors | OFL-1.1 | Desktop achievement popups |
| [Material Symbols](https://github.com/google/material-design-icons) | Google | Apache-2.0 | Desktop menu icons |

### Game data

The app downloads these for the game library; they aren't part of it.

| Name | By | License | Used for |
|---|---|---|---|
| [libretro-database](https://github.com/libretro/libretro-database) | libretro, with names from No-Intro and details from [GameTDB](https://www.gametdb.com) | CC BY-SA 4.0 | Names and details of DS games |
| [libretro-thumbnails](https://github.com/libretro-thumbnails/Nintendo_-_Nintendo_DS) | libretro and contributors | The art belongs to the games' publishers | Covers and title screens |

### Libraries in the app and the core

| Name | By | License | Used for |
|---|---|---|---|
| [Lua](https://www.lua.org) | Lua.org, PUC-Rio | MIT | Per-game scripts |
| [rcheevos](https://github.com/RetroAchievements/rcheevos) | RetroAchievements.org | MIT | RetroAchievements |
| [Oboe](https://github.com/google/oboe) | Google | Apache-2.0 | Audio output |
| [FAAD2](https://github.com/knik0/faad2) | M. Bakker and Nero AG | GPL-2.0-or-later | AAC audio decoding |
| [ENet](https://github.com/lsalzman/enet) | Lee Salzman | MIT | Networking |
| [compose-markdown](https://github.com/jeziellago/compose-markdown) | Jeziel Lago | MIT | Markdown text |
| [Markwon](https://github.com/jeziellago/Markwon) | Dimitry Ivanov | Apache-2.0 | Markdown text, used by compose-markdown |
| [Dolphin](https://dolphin-emu.org) code emitters | Dolphin Emulator Project | GPL-2.0-or-later | The core's JIT |
| [Teakra](https://github.com/wwylele/teakra) | Weiyi Wang | MIT | DSi DSP emulation |
| DraStic free BIOS | Gilead Kutnick | BSD-2-Clause | Replacement DS BIOS |
| [libslirp](https://gitlab.freedesktop.org/slirp/libslirp) | Danny Gasparovski and contributors | BSD-3-Clause and MIT | Network stack |
| [inih](https://github.com/benhoyt/inih) | Ben Hoyt | BSD-3-Clause | INI files, part of mGBA |
| [FatFs](http://elm-chan.org/fsw/ff/) | ChaN | FatFs License | FAT file systems |
| [blip_buf](http://www.slack.net/~ant/) | Shay Green | LGPL-2.1-or-later | Audio buffer |
| [xxHash](https://github.com/Cyan4973/xxHash) | Yann Collet | BSD-2-Clause | Hashing |
| [xBRZ](https://sourceforge.net/projects/xbrz/) | Zenju | GPL-3.0-only | Smooth 3D textures |
| [Tiny AES in C](https://github.com/kokke/tiny-AES-c) | kokke | Unlicense | AES |
| SHA-1 in C | Steve Reid | Public domain | SHA-1 |

### Libraries in the desktop build

| Name | License | Used for |
|---|---|---|
| [SDL2](https://www.libsdl.org) | zlib | Window and input |
| [Dear ImGui](https://github.com/ocornut/imgui) | MIT | Menus |
| [SQLite](https://www.sqlite.org) | Public domain | Game library |
| [miniz](https://github.com/richgel999/miniz) | MIT | Zip files |
| [LZMA SDK](https://www.7-zip.org) | Public domain | 7z files |
| [stb_image](https://github.com/nothings/stb) | Public domain or MIT | Images |
| [nanosvg](https://github.com/memononen/nanosvg) | zlib | SVG backgrounds |
| [picojson](https://github.com/kazuho/picojson) | BSD-2-Clause | Settings file |
| [SDL_GameControllerDB](https://github.com/mdqinc/SDL_GameControllerDB) | zlib | Controller mappings |
| [Vulkan-Headers](https://github.com/KhronosGroup/Vulkan-Headers) by Khronos | Apache-2.0 | The Vulkan renderer |
