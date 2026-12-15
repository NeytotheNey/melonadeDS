# Writing a Lua script

This guide walks you through a first Lua script for melonadeDS. A script runs alongside one game. It can draw on the screens, read and change input and memory, and add screen effects. Every function is listed in [MODS.md](../MODS.md#api); this guide shows how the parts fit together.

## 1. Make the folder

A game reads its scripts from one folder that you pick. Make a folder on the phone, for example `Scripts/platinum`, and put a file named `hello.lua` in it.

Each `.lua` file at the top of the folder is one script. Subfolders hold modules and images; see [Script folder and the Mods tab](../MODS.md#script-folder-and-the-mods-tab).

## 2. Write the script

Copy this into `hello.lua`:

```lua
-- description: Hello. Shows the frame number; hold L to make it bigger.
-- option: color type=choice values=white,yellow default=white label="Text color"

local COLORS = { white = 0xFFFFFFFF, yellow = 0xFFFFFF00 }
local color = COLORS[melon.options.color]

function on_load(game_code)
    local starts = (melon.storage.get("starts") or 0) + 1
    melon.storage.set("starts", starts)
    melon.log("started " .. starts .. " times in " .. game_code)
end

function on_frame()
    local size = 1
    if melon.input.held() & melon.KEY.L ~= 0 then
        size = 2
    end
    melon.draw.text("bottom", 4, 4, "frame " .. melon.frame(), color, 0xC0000000, size)
end
```

What each part does:

| Part | What it does |
|---|---|
| `-- description:` | The text the Mods tab shows under the script's name. |
| `-- option:` | A setting the player can change. The script reads it as `melon.options.color`. |
| The code outside functions | Runs once, when the script loads. |
| `on_load(game_code)` | Runs once at game start, after the code outside functions. |
| `on_frame()` | Runs before every frame. Draw here, or in `on_frame_end()`. |
| `melon.storage` | Data that is kept between sessions, here a count of game starts. |
| `melon.draw.text` | Draws on the bottom screen, at DS pixel 4, 4. The color `0xC0000000` is a dark, partly see-through box behind the text. |

## 3. Turn it on

1. Open the game's details and go to the Mods tab.
2. Under Scripts, tap Script folder and pick your folder.
3. Switch `hello.lua` on. New scripts start switched off.
4. Start the game. The frame number shows at the top-left of the bottom screen.

## 4. Change and test it

The app reads a script only at game start. After you edit the file, stop the game and start it again.

On the PC build, this is faster. Run the script against a game for a fixed number of frames, then save the window with the drawings:

```
melonade-desktop --lua-script hello.lua --frames 600 --window-shot shot.bmp game.nds
```

`--screenshot` saves only the game image, without the script's drawings.

When a script has an error, or uses too much time or memory, the app switches it off and shows `Script hello.lua was switched off: <reason>`. The pause menu's Mods entry shows the same reason.

To see `melon.log` lines on the phone, turn on Settings → Performance → Diagnostics → Record debug log. The lines go to logcat with the tag `melonade-lua`:

```
adb logcat -s melonade-lua
```

### GBA games

A GBA game runs scripts too. Link a folder in its Mods tab in the same way. A GBA game has one screen, `"top"`, of 240×160 pixels, and no touch screen. Calls a GBA game can't use, such as `melon.gpu` or `melon.input.touch`, are nil. To write one script for both systems, test the system first:

```lua
if melon.game.system() == "gba" then
    melon.draw.text("top", 4, 4, "GBA frame " .. melon.frame(), 0xFFFFFFFF)
else
    melon.draw.text("bottom", 4, 4, "DS frame " .. melon.frame(), 0xFFFFFFFF)
end
```

The PC build runs only DS games, so test a GBA script on the phone. The list of what changes on a GBA game is in [MODS.md, GBA games](../MODS.md#gba-games).

## 5. Common mistakes

| Mistake | Fix |
|---|---|
| `1 << melon.KEY.L` | `melon.KEY.L` is already a mask. Use `held & melon.KEY.L ~= 0`. |
| A color like `0xFF0000` draws nothing. | Colors are `0xAARRGGBB`. Add the alpha: `0xFFFF0000` is opaque red. |
| Drawings flash or don't show. | Draw in `on_frame` or `on_frame_end`, every frame. A frame shows only what was drawn for it. |
| Reading `0x04000000` and up raises an error. | I/O registers can't be read, because reads change hardware state. Read RAM instead. |
| A long loop switches the script off. | Each call has a budget of 1M instructions. Spread the work over several frames. |
| Changes don't show. | Restart the game. Edits apply at the next game start. |

## 6. Where to go next

- [MODS.md, API](../MODS.md#api): every `melon` function, with its arguments and defaults.
- [mods-details.md](mods-details.md): exact rules and limits for each function.
- The examples in [examples/lua/](examples/lua/):
  - `wide_camera_test.lua` reads input and controls the WideMelon camera.
  - `tilt_shift_test.lua` fades a screen effect on and off with key combos.
  - `hd2d_white.lua` combines depth effects and texture lists for Pokémon White.
