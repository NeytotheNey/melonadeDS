# Per-game mods (WideMelon + Lua)

Three mods, all set per game in ROM details → Mods tab, and stored in `RomConfig.mods` (`RomModsConfig`). Nothing runs unless it is switched on for that game.

- **WideMelon** widens the 3D view past the DS's 256 columns.
- **EXPAND** draws the Pokemon GBA games and the first four Mega Man Battle Network games past the edges of their 240×160 screen.
- **Lua scripts** read and change input and memory, draw on the screens, add screen effects and control a few emulator settings.

New to scripts? Start with [docs/lua-guide.md](docs/lua-guide.md). This file is the quick reference. Exact rules, limits, edge cases and how the code works are in [docs/mods-details.md](docs/mods-details.md), linked as "more". Paths are under `app/src/main/` unless they start with `melonDS-android-lib/`.

## Decisions to keep

- Our own Lua API, no compatibility. MelonMix and DraStic scripts are not supported; port them by hand.
- RetroAchievements hardcore turns Lua fully off, read-only scripts too. WideMelon and EXPAND stay allowed: RA exempts widescreen hacks.
- One linked folder per game. The app reads it and never writes to it or deletes from it.
- Lua 5.4.9 from lua.org, unchanged except `cpp/lua/patched/lstrlib.c`.
- WideMelon is from pruefsumme's `widemelon` branch (GPL-3.0-or-later), reworked. OpenGL, Compute and Vulkan only.

[more](docs/mods-details.md#decisions-to-keep)

## Script folder and the Mods tab

- Pick the folder in the Mods tab. New scripts start switched off. Edits apply at the next game start.
- Scripts are every top-level `.lua` file, plus a `.lua` file in a subfolder whose first line is `-- description: ...`. Other `.lua` files are modules.
- A script in a subfolder loads its modules and images from its own folder, so a mod folder is self-contained.
- `require("lib.util")` loads `lib/util.lua` (or `lib/util/init.lua`). Scripts can't be required. [more](docs/mods-details.md#require)
- The pause menu's Mods entry switches scripts off and on for this session only, and opens each script's options.
- A GBA game's Mods tab has the scripts and, for the games it knows, [EXPAND](#expand-for-gba-games). WideMelon is for DS games.

[more](docs/mods-details.md#which-files-are-scripts)

### Script header

The leading comment block declares a description and options. The player sets the options in the Mods tab or the pause menu.

```
-- description: Shows battle info on the bottom screen
-- option: speed type=number min=1 max=10 step=1 default=5 label="Aim speed"
-- option: hud type=toggle default=true label="Show HUD"
-- option: mode type=choice values=easy,normal,hard default=normal label="Difficulty"
-- option: map_layout type=layout label="Layout while the map is open"
-- section: Camera
-- option: zoom type=number min=1 max=4 step=0.5 default=2 label="Zoom"
```

| Part | Rule |
|---|---|
| Options | 16 at most. `-- section: Title` puts a heading over the options after it. |
| Key | `[a-z_][a-z0-9_]{0,31}`, each key once |
| Label | 60 characters at most |
| `type=number` | Plain decimals, `min` < `max`, 1000 steps at most. `step` defaults to 1. |
| `type=choice` | 8 values at most, 24 characters each |
| `type=layout` | No default. "Don't change" is a valid pick. |
| Default | `min`, `false` or the first choice when left out |

A bad line is skipped, and the Mods tab says how many lines were skipped. [more](docs/mods-details.md#script-header)

### Folder content caps

| Cap | Value |
|---|---|
| Folder depth | 4 levels, 64 folders, 4096 files |
| Names | `[A-Za-z0-9_-]` only, for folders, modules and images |
| Scripts | 1 MB each |
| Modules | 1 MB each, 2 MB and 256 files in total |
| PNG images | 1024×1024 each, 128 files and 4M pixels in total |

Mods that share a folder share these caps. [more](docs/mods-details.md#folder-content-caps)

## Lua runtime

Each script runs in its own Lua state on the emulator thread. The limits keep a buggy script from freezing the game. They are not a defense against a hostile script.

| Limit | Value |
|---|---|
| Memory | 32 MB per script |
| Instructions | 1M per call; 10M for the main chunk plus `on_load` |
| Work budget | 20 steps per instruction, spent by pattern matching, table functions, drawing, storage and `require` |
| Libraries | `base`, `table`, `string`, `math`, `utf8` only. No `io`, `os`, `package` or `debug`. |

A script that raises an error or hits a limit is switched off for the session, with a message. `pcall` can't catch a spent limit. When a script stops, every setting it changed goes back to the player's value. [more](docs/mods-details.md#limits)

### Callbacks

| Callback | When |
|---|---|
| `on_load(game_code)` | At game start, after the main chunk |
| `on_frame()` | Before each frame. Input changes apply to this frame. |
| `on_frame_end()` | After each frame. `press` and `release` apply to the next frame. |
| `on_state_loaded()` | Before the next frame after a savestate, rewind or script state load |
| `on_unload()` | When the game stops, resets or the script is switched off |

Reset reloads every running script: `on_unload`, a fresh state, the main chunk, `on_load`.

## API

All functions are in the global `melon` table. A wrong argument type raises an error.

### GBA games

A GBA game runs scripts with the same engine, limits, options, storage and states. A call that a GBA game can't use is nil, so `if melon.gpu then` tests for it. A DS script stops at its first such call, with an error that names it.

| Part | On a GBA game |
|---|---|
| Not there (nil) | `melon.gpu`, `melon.wide`, `melon.mem.arm7`; `melon.screen` effects and `swap`; `melon.input.touch`, `set_touch`, `clear_touch`; `melon.KEY.X`, `Y`, `TOUCH` |
| `melon.game` | `system()` is `"gba"`. `state()` is always nil. |
| `melon.mem` | One bus. Save memory, ROM and DMA register writes raise an error, see [melon.mem](#melonmem). |
| `melon.draw` | One 240×160 screen, `"top"`. `"bottom"` raises an error. |
| `melon.storage` | Keyed by the game code, so a ROM hack shares data with its base game: Pokemon Unbound and FireRed are both `BPRE`. A DS and a GBA game with the same code share it too. |

[more](docs/mods-details.md#gba-games)

### melon

| Function | What it does |
|---|---|
| `frame()` | The frame number. In `on_frame_end`, the frame that just ran. |
| `log(...)` | Writes to logcat (tag `melonade-lua`) while the debug log is on. Script errors are always logged. [more](docs/mods-details.md#melonlog) |
| `KEY` | Key masks: A, B, SELECT, START, RIGHT, LEFT, UP, DOWN, R, L, X, Y, TOUCH. They are masks, not bit numbers: use `melon.KEY.R` as is, not `1 << melon.KEY.R`. |
| `options` | The header options as a table of typed values. A layout option is a boolean (picked or not). Undeclared keys are nil. |

### melon.game

| Function | What it does |
|---|---|
| `code()` | The game code |
| `title()` | The game title |
| `system()` | `"ds"` (a DSi game too) or `"gba"` |
| `state()` | For a Pokemon game the app knows: `"field"`, `"text"`, `"battle"`, `"fade"`, `"menu"` or `"off"`. nil for other games. [more](docs/mods-details.md#melongamestate) |

### melon.input

| Function | What it does |
|---|---|
| `held()` | The player's held keys as a mask. A set bit is a pressed key. |
| `press(mask)`, `release(mask)` | Presses or releases keys for one frame. The final mask is `(player & ~release) \| press`. [more](docs/mods-details.md#meloninput) |
| `touch()` | Returns `x, y, down`. |
| `set_touch(x, y)`, `clear_touch()` | Holds a touch at a point until `clear_touch()`. |
| `stick(side)` | `"left"` or `"right"`. Returns `x, y`. Reading the right stick also pans the WideMelon camera; take the pan over with `melon.wide.pan`. |

### melon.mem

| Function | What it does |
|---|---|
| `read8(addr)`, `read16(addr)`, `read32(addr)` | Reads ARM9 memory through the NDS bus, like Action Replay cheats. |
| `read_s8(addr)`, `read_s16(addr)`, `read_s32(addr)` | The same, signed. |
| `write8(addr, v)`, `write16(addr, v)`, `write32(addr, v)` | Writes ARM9 memory. |
| `arm7.*` | The same functions for the ARM7. |

Reads in `0x04xxxxxx` (I/O) raise an error, because I/O reads change hardware state. On a GBA game, reads and writes at `0x0D000000` and up (save memory), writes at `0x08000000` to `0x0CFFFFFF` (ROM) and writes to the DMA registers (`0x040000B0` to `0x040000DF`) raise an error too. [more](docs/mods-details.md#melonmem)

### melon.screen

The effects apply to the DS top screen, whichever way the screens are swapped. Each call keeps its effect until the script changes it, so it is safe to call every frame. The newest running script wins, and a stopping script's effects go away. Effects marked "OpenGL and Vulkan" read the 3D depth: they do nothing on Compute and Software, and start one frame late. The first time in a game, an effect can start up to about a second late.

| Function | What it does |
|---|---|
| `swap(bool)` | Swaps the screens. |
| `show_controls(bool)` | Shows or hides the on-screen controls. |
| `set_layout(key)` | Switches to the layout the player picked in the `type=layout` option `key`. `nil` goes back to the player's layout. [more](docs/mods-details.md#melonscreenset_layout) |
| `tilt_shift(top, bottom[, opts])` | Blurs above and below a sharp band, with an optional color boost. `opts`: `center` 0.5, `width` 0.3, `radius` 6, `saturation` 1, `contrast` 1, `color` nil. [more](docs/mods-details.md#melonscreentilt_shift) |
| `bloom(strength[, opts])` | A glow on bright parts, `strength` 0 to 2. `opts`: `threshold` 0.7, `radius` 3, `only_3d` true (OpenGL and Vulkan), `lights` false (OpenGL and Vulkan), `light_threshold` 0.65, `light_strength` 1. [more](docs/mods-details.md#melonscreenbloom) |
| `vignette(strength[, opts])` | Darkens towards the corners. `opts`: `size` 0.6. [more](docs/mods-details.md#melonscreenvignette) |
| `haze(strength[, opts])` | OpenGL and Vulkan. Fades far 3D towards a pale color. `opts`: `color` 0xDCE6F0, `start` 0.9968, `falloff` 0.0008 (raw depth, tuned per game). [more](docs/mods-details.md#melonscreenhaze) |
| `depth_of_field(strength[, opts])` | OpenGL and Vulkan. Blurs 3D by its distance from a focus. `opts`: `radius` 4, `focus_x` 128, `focus_y` 96, `focus_depth` nil, `range` 0.045, `falloff` 0.33. [more](docs/mods-details.md#melonscreendepth_of_field) |
| `shade(strength[, opts])` | OpenGL and Vulkan. Soft contact shadows at the base of walls and under roofs. `opts`: `radius` 8, `range` 0.0008, `color` 0x33384F. [more](docs/mods-details.md#melonscreenshade) |
| `sun(strength[, opts])` | OpenGL and Vulkan. Shadows cast in one direction, by the scene and by characters. `opts`: `direction`, `up`, `length` 96, `steps` 64, `bias` 1, `softness` 1.5, `color` 0x33384F, `near` 0, `guard` 0. [more](docs/mods-details.md#melonscreensun) |

The passes run in this order after the video filter: `shade`, `sun`, `depth_of_field`, then haze, bloom and vignette, then `tilt_shift`. They work on the finished frame, so `tilt_shift`, `vignette` and a bloom without `only_3d` change 2D too. None of them changes `melon.draw`. [more](docs/mods-details.md#bloom-vignette-and-haze-together)

Examples: `docs/examples/lua/hd2d_white.lua`, `tilt_shift_test.lua`, `tilt_shift_platinum.lua`, `tilt_shift_white2.lua`.

### melon.gpu

OpenGL and Vulkan only. Each function takes a table of up to 64 texture content hashes, such as `0xC9FDE257`. `nil` or `{}` clears the list. The list stays until the script changes it, and the newest running script with a non-empty list wins. The desktop's `--list-textures` shows the hashes.

| Function | What it does |
|---|---|
| `hide_textures(hashes)` | Leaves those polygons out completely. The game sees no difference. [more](docs/mods-details.md#melongpuhide_textures) |
| `light_textures(hashes)` | Marks those polygons as lights, for bloom's `lights` option. [more](docs/mods-details.md#melongpulight_textures) |
| `ui_textures(hashes)` | Marks those polygons as UI drawn in 3D, so every depth effect leaves them alone. [more](docs/mods-details.md#melongpuui_textures) |
| `focus_textures(hashes)` | `depth_of_field` focuses on the largest of those polygons on screen, such as the player's sprite. [more](docs/mods-details.md#melongpufocus_textures) |

Known hashes in Pokémon White: lit windows `0x84D7B868`, speech bubble tails `0xBE2606E4`, the female player `0xA762276B`.

### melon.wide

The WideMelon camera. `x` is the window's offset from the frame's center in DS pixels (positive is right), `y` the same downwards, and `zoom` the window's width over the layout's width (1 is native). These do nothing while the camera is off.

| Function | What it does |
|---|---|
| `camera()` | Returns `x, zoom, y` as shown now. `0, 1, 0` with the camera off. |
| `set_zoom(z)` | Replaces the player's zoom, from 1 to the widest view. `nil` hands it back. |
| `pan(x[, y])` | Replaces the player's pan. `nil` hands it back. Leave `y` out to keep the player's vertical pan. |
| `hold_native(bool)` | While true, the window stays at 1x in the middle (for menus, text and battles). |

Example: `docs/examples/lua/wide_camera_test.lua`. [more](docs/mods-details.md#melonwide)

### melon.emu

| Function | What it does |
|---|---|
| `fast_forward(bool)` | Turns fast-forward on or off. It stays off during multiplayer or online play. |

### melon.state

Savestate slots 1 to 4 for each script. They are kept in memory only: they survive a reset but not the end of the session, and never touch the player's slots.

| Function | What it does |
|---|---|
| `save(slot)` | Returns true, or false and an error. One save per 30 frames. |
| `load(slot)` | Loads after every script's `on_frame`, once the game has finished a save it is in the middle of. `on_state_loaded` runs before the next `on_frame`. |
| `has(slot)` | Whether the slot holds a state. |

[more](docs/mods-details.md#melonstate)

### melon.storage

Saved data for each script that is kept between sessions: 256 KB at most, encoded. Keys are strings up to 256 bytes. Values are strings, numbers, booleans and tables up to 16 deep.

| Function | What it does |
|---|---|
| `get(key)` | Returns a copy of the value, or nil. |
| `set(key, value)` | Stores a copy. `nil` deletes the key. Going over 256 KB is an error that `pcall` can catch. |
| `keys()` | Returns the keys. |
| `clear()` | Deletes all keys. |
| `flush()` | Saves the data at the end of this frame. |
| `size()` | Returns the bytes used and the limit. |

The Mods tab shows the saved data's size and can clear it. [more](docs/mods-details.md#melonstorage)

### melon.image

| Function | What it does |
|---|---|
| `load(path)` | Loads a PNG from the script's folder. Returns an image, or nil and an error. |
| `new(w, h, argb)` | Makes an image from a string of 4 bytes per pixel (`0xAARRGGBB`, little-endian). |

An image's `img:size()` returns `w, h`. [more](docs/mods-details.md#melonimage)

### melon.draw

Draw only in `on_frame` or `on_frame_end`. A frame shows only what was drawn for it, so there is no `clear()`. `screen` is `"top"` or `"bottom"`. Coordinates are DS pixels (256×192). A GBA game has only `"top"`, in GBA pixels (240×160); drawings past x 239 or y 159 don't show. Colors are `0xAARRGGBB`, so `0xFF0000` has alpha 0 and draws nothing.

| Function | What it does |
|---|---|
| `pixel(screen, x, y, color)` | One pixel. |
| `line(screen, x1, y1, x2, y2, color)` | A line. Both ends are drawn. |
| `rect(screen, x, y, w, h, color[, filled])` | A rectangle. The outline is inside the rectangle. |
| `circle(screen, cx, cy, r, color[, filled])` | A circle, outline or filled. |
| `text(screen, x, y, str, color[, bg[, size]])` | Text in melonDS's OSD font, `size` 1 to 4. Returns the width in DS pixels. |
| `image(screen, x, y, img[, opts])` | An image. `opts`: `scale` 1 (0.5 to 8, in steps of 0.5), `src` `{x, y, w, h}`, `alpha` 1. |

Each script can draw 4096 commands and 64 KB of text per frame. The performance overlay, when shown, covers a corner of one screen (the top-left of the top screen by default). [more](docs/mods-details.md#melondraw)

## WideMelon

WideMelon renders the 3D view wider than the DS's 256 columns. It squeezes the game's geometry, so what the game would clip at the sides lands in the extra columns (the "wings"). The game itself sees the native view. Width is even, 256 to 768. It works on OpenGL, Compute and Vulkan; Software stays at 256.

- Turn it on in the Mods tab ("widescreen"). Pick a wide layout there, or leave it on Automatic.
- In the layout editor, the top screen's Wide chip gives each layout variant its own ratio: 16:10, 16:9, 20:9 or 21:9. [more](docs/mods-details.md#wide-layouts)
- The wings follow unit A's 3D line by line. A 2D-only line gets black wings.

Known limits: some games pop polygons in at the edges, 3D HUDs stay 256 wide, and BoxTest makes the wide view visible to the game. [more](docs/mods-details.md#known-limits)

How it works: [more](docs/mods-details.md#how-it-works)

### Camera

The camera lets the player zoom out to see more of the wide render. It only changes what is shown: the game's own camera never moves. Settings are in the Mods tab, under widescreen.

| Setting | Default | What it does |
|---|---|---|
| Camera | off | Turns the camera on. |
| Zoom out up to | 512 | The widest view: 426, 448, 512, 640 or 768 DS pixels. One no wider than the screen is shown leaves only looking around. |
| Return to center when moving | on | Walking eases the view back to the middle. |
| Auto zoom in on text | on | In known Pokemon games, a text box zooms in to 1x. |

| Control | What it does |
|---|---|
| Right stick | Looks around, unless the right stick is mapped to an input. |
| Camera Zoom hotkey (right stick click by default) | Goes to the next zoom step, 0.25 apart, then back to 1x after the widest. |
| One finger on the top screen | Looks around, when the top screen doesn't overlap the touch screen. |
| Two fingers on the top screen | Zooms. |

The view looks around at every zoom, 1x too, up to 248 columns past the sides of the DS screen and 96 rows above and below it. At an internal resolution where the GPU can't draw a view that big, it moves only inside the zoomed out view. [more](docs/mods-details.md#looking-around)

The last zoom picked is kept per game. The view goes to 1x by itself when the frame has no wings, the screens are swapped, or a script holds native. [more](docs/mods-details.md#camera)

### Pokemon features

For the Pokemon games the app knows (Gen 4 and Gen 5), WideMelon follows the game. These are from PokeDaisy (GPL-3.0), except Weather in the wings, which is ours. Credits are in [ACKNOWLEDGEMENTS.md](ACKNOWLEDGEMENTS.md).

| Feature | What it does |
|---|---|
| Scene zoom | Battles and menus zoom in to 1x. Text boxes too, with "Auto zoom in on text". The field never does. [more](docs/mods-details.md#pokemon-camera) |
| Gen 4 wide battles | The battle background and HP boxes are drawn past the screen edge. [more](docs/mods-details.md#gen-4-wide-battles) |
| Weather in the wings | White 2's rain and snow also fall in the wings. Debug switch `wideweather`. [more](docs/mods-details.md#weather-in-the-wings) |
| Field edge carry | On the overworld, 2D bars that reach the screen edge carry on into the wings. Debug switch `widefield`. [more](docs/mods-details.md#field-edge-carry) |

The list of known games is in [Pokemon game state](docs/mods-details.md#pokemon-game-state).

### MegaMan Battle Network 5

Double Team DS (USA) is a 2D game, which WideMelon alone leaves with black wings. For this game the wings show the map on the net and in the real world, and the backdrop in battles. The battlefield stays 6 panels wide. It is on whenever widescreen is, except with Smooth 2D edges. Other screens keep black wings. [more](docs/mods-details.md#megaman-battle-network-5)

### Kirby Super Star Ultra

The levels of the USA version go on into the wings, up to the level's own ends. It is on whenever widescreen is, except with Smooth 2D edges. Menus and other screens keep black wings, and new enemies can appear inside the right wing. [more](docs/mods-details.md#kirby-super-star-ultra)

### Mario Kart DS

In the USA version, racers, items, trees and other objects show in the wings too, and above and below with the camera zoomed out. The game skips what is outside its own screen, so while the view is wider WideMelon changes that check in the game's memory. It is on whenever widescreen is. [more](docs/mods-details.md#mario-kart-ds)

### Super Mario 64 DS

In the USA version (Rev 1), trees, coins, enemies and other objects show in the wings too, and above and below with the camera zoomed out. It works like Mario Kart DS's and is on whenever widescreen is. Objects that wait while they are off screen start to move once they are in the wide view. [more](docs/mods-details.md#super-mario-64-ds)

### Golden Sun: Dark Dawn

In the USA version, characters, plants, rocks and other objects show in the wings too. It works like Mario Kart DS's and is on whenever widescreen is. The game's 3D is on the touch screen, so swap the screens to see it wide. Battles keep black wings, and on some maps, mostly crowded ones, the characters only show in the middle. [more](docs/mods-details.md#golden-sun-dark-dawn)

### Zelda: Spirit Tracks

In the USA version (Rev 1), houses, trees, people and other objects show in the wings too, and above and below with the camera zoomed out. It works like Mario Kart DS's and is on whenever widescreen is. The game's 3D is mostly on the touch screen, so swap the screens to see it wide. Objects far out in the wings wait until they come near the DS's own view. [more](docs/mods-details.md#zelda-spirit-tracks)

## EXPAND for GBA games

EXPAND shows more of a GBA game than its 240×160 screen: the map goes on past the edges, and a battle's background spreads to the sides, in the Pokemon games its boxes too. The code that draws the Pokemon games is PokeDaisy's (GPL-3.0). Credits are in [ACKNOWLEDGEMENTS.md](ACKNOWLEDGEMENTS.md). The code for the Mega Man Battle Network games is our own.

- It is off until you turn it on in the game's Mods tab. The row shows only for a game it knows: Ruby, Sapphire, Emerald, FireRed, LeafGreen and some ROM hacks, Pokemon Unbound among them, and Mega Man Battle Network 1 (USA), 2 (USA), 3 White (Europe) and 4 Red Sun (USA). A game is known by the CRC32 of its whole ROM, so a patched ROM counts as another game.
- The view takes the shape of the window, or on Android of the layout's screen. The built-in GBA layouts then give the screen all the room above the buttons, or in landscape all of it, under the buttons. Wider than 3:2 adds columns at the sides, taller adds rows above and below.
- The camera is WideMelon's, with the same controls: Camera, Return to center when moving and Auto zoom in on text. It zooms out to 2x, or less when the view reaches 768×640. The right stick and a drag look around at every zoom, 1x too, up to one whole view away from the player. Text (unless its auto zoom is off), battles and menus go back to 1x in the middle.
- In the Mega Man Battle Network games, full menus and the jack-in have black sides, and the battlefield stays 6 panels wide. The games draw characters only up to about 60 pixels past their screen, so zoomed out some are missing.
- The game itself doesn't change: save states, the save and achievements are the same with EXPAND on or off. The 240×160 of the game's own screen are its own picture, except while FireRed shows its preview of a forest or cave, which EXPAND dims. Script drawings stay on those 240×160: they move with them, and are cut off where the view ends.

[more](docs/mods-details.md#expand-for-gba-games)

## Testing

`LuaStorageTest.cpp` builds with any C++17 compiler, for example from `app/` with MSYS2's MinGW, in an empty folder of your choice:

```
gcc -c -O1 -Isrc/main/cpp/lua $(ls src/main/cpp/lua/l*.c | grep -v -e /lua.c -e /luac.c -e /lstrlib.c) src/main/cpp/lua/patched/lstrlib.c
g++ -std=c++17 -O1 -Isrc/main/cpp/lua -Isrc/main/cpp src/test/cpp/LuaStorageTest.cpp src/main/cpp/scripting/LuaStorage.cpp *.o -o lua-storage-test
./lua-storage-test
```

The desktop tests run the engine against a fake core (`desktop/tests/LuaEngineTests.cpp`) and test the drawings' picture blend (`LuaDrawTests.cpp`). The Android emulator has no GLES 3.2, so there it can only check the Mods tab and layout UI of a DS game. WideMelon output needs the desktop build (`--wide W`, `--wide-margin M`) or a phone. Not phone-tested yet: the wings' window handling, and script drawings in savestate pictures.

## Remaining

- On-disk script savestate slots, if anyone asks.
- WideMelon on the software renderer is shelved.
- A WideMelon improvement pass, mainly 2D in the wings.
- Smaller idea: a pause-menu widescreen/layout toggle (the core handles a width change).

## Keeping this file short

When you add or change a mod feature or a `melon` function:

1. Give each function one row in its table: what it does, its arguments, its defaults. 3 short sentences at most.
2. Put the exact rules and the code facts under a heading in [docs/mods-details.md](docs/mods-details.md), and end the row with a "more" link to it.
3. Run `python tools/doccheck/mods.py`. It fails when a `melon` function has no row, a row names a function the code doesn't have, a table cell is over 350 characters, or a "more" link has no heading.
