# Adding a GBA companion

A companion is a panel for one GBA game. It shows on the screen that the game leaves free on a dual-screen handheld while **Game panels** is on (Settings, Companion; off by default), and it has live data of the running game: a map with the player's place, HP, money, a chip folder. This guide goes through adding one, in the order of the work. You need Kotlin and C++, but no experience with the memory of GBA games.

Mega Man Battle Network 1 and 2 have a companion, and they are the example all through this guide. A companion has two halves:

- The native half reads the game's memory and gives plain numbers, pictures and texts: `app/src/main/cpp/companion/`.
- The Kotlin half knows what they mean and draws them: `app/src/main/java/me/magnum/melonds/ui/emulator/companion/`, called the companion package below.

What they do together while a game runs is in [code-notes.md](code-notes.md), under "What goes on the free built-in panel" and "Rind as the companion". The general code rules are in [coding-standards.md](coding-standards.md).

## The rules

- **Read only.** A companion never writes to the game's memory.
- **The game's art, names and texts come from the player's ROM while it runs.** They are never in the repo, and also not as constants copied pixel by pixel or word by word. Addresses, sizes and formats are fine. So are colors, and a frame drawn in our own code that looks like the game's.
- **Nothing the game hides.** Battle Network shuffles the folder at the start of a battle, and the shuffled list is in memory. Its first entries are the next chips the player will draw, which the game doesn't tell. So the companion only uses the list to see which chips are gone, and shows them in the order of the folder. Ask this about everything you find: could the player know it by now?
- **No slow work on the emulator thread, and no waiting.** Your `read()` runs there between two frames. It copies a few numbers and is done. Everything that takes time (drawing, decoding, texts) goes into the calls that run on another thread.
- **Shared code only for what a real game uses.** Start in your own files. Move something to the shared classes when a second game needs it, not before.
- **No ROMs, saves, states or pictures of games in the repo**, and no address you only guess.

## 1. Build the tools

`tools/companion/` has three small tools. Each prints its usage with `--help`.

| Tool | What it does |
|---|---|
| `companion-play` | Runs a game without a window: keys in; pictures, memory and states out |
| `companion-values` | Prints what the game's companion reads, with the app's own native classes |
| `search.py` | Searches the memory files of `companion-play`, or a ROM |

They need the submodules `app/src/main/cpp/mgba` and `melonDS-android-lib`, CMake, GCC and Python 3.

On Windows, GCC comes from MSYS2 (MinGW), and you also need Ninja. Put MinGW's `bin` folder first on the `PATH`, then run this in PowerShell or Git Bash:

```
cmake -G Ninja -S tools/companion -B build-companion
cmake --build build-companion
```

On Linux:

```
cmake -S tools/companion -B build-companion
cmake --build build-companion
```

Work on copies of your ROM and states, in a folder outside the repo. The tools only read them. On Windows give the copies names in plain letters, as `companion-play` and `companion-values` can't open a path such as `Pokémon.gba`. The app's states of a GBA game are the files that end in `.gba.ml0`, `.gba.ml1` and so on, by default beside the ROM.

## 2. Find the values

The way to an address is always the same. Find moments in which you know the value because it is on the screen. Write the memory of each moment. Then look for the addresses that have the right value in all of them.

The GBA has two parts of RAM that matter here: 256 KB of main RAM from `0x02000000` on, and 32 KB of internal RAM from `0x03000000` on. Numbers are little endian. Most are 16 or 32 bits, at an address that is a multiple of 2 or 4.

This is the real search for zenny, HP and the folder of Battle Network 2 (USA). `game.ml2` is a state of the app, from the field.

### Play to the moments

```
build-companion/companion-play --state game.ml2 game.gba out none:1:field start:4 none:60:menu
```

This runs one frame and writes the moment `field`, holds Start for 4 frames, waits 60 frames, and writes the moment `menu`. Each name gives three files in `out/`: `.png` is the screen, `.mem` is the memory, and `.state` is the state, to go on from there. The `.mem` file has the main and the internal RAM only, not the colors and tiles on the screen.

Always look at the picture. You don't know in advance how long a game takes, so go in short steps: play a bit, look, and continue from the last `.state` with `--state out/menu.state`. The same start with the same keys always gives the same result. Without `--state` the game boots, and `--save game.sav` gives it a battery save.

In the menu this game had 100 of 100 HP and 0 zenny. From here a battle was played in short steps, with a moment at its start (`hit0`, 100 HP) and two after hits (`hit1`, 90 HP, and `hit2`, 70 HP). In another try the battle was won with 90 HP. After it came the field (`field2`) and the menu (`menu2`), now with 90 of 100 HP and 150 zenny.

### Zenny: a known number

```
python tools/companion/search.py find out/menu.mem=0 out/menu2.mem=150 --bits 32
```

```
out/menu.mem: 17244 left
out/menu2.mem: 2 left
0x02000E34  main RAM      0 150
0x020089C4  main RAM      0 150
```

Two are left, and both are 0 and then 150. One is the value, the other could be a copy. To find out, change one and see what the game does with it:

```
build-companion/companion-play --state out/field2.state game.gba out poke32:0x02000E34:4321 start:4 none:60:poke1
build-companion/companion-play --state out/field2.state game.gba out poke32:0x020089C4:4321 start:4 none:60:poke2
```

In `poke1.png` the menu says 4321 zenny. In `poke2.png` it still says 150. So `0x02000E34` is the zenny.

Don't look right after the poke only. Wait a second or two in the game and look again. A copy that is only for the display changes the screen too, but the game soon puts the real number back. And after a poke of the real one, the number on the screen can take a moment to count towards it.

### HP: one number in two places

```
python tools/companion/search.py find out/menu.mem=100 out/menu2.mem=90
```

This leaves three: `0x02000DE0`, `0x02001130` and `0x02009A78`. The same test with `poke16` and 77 shows 77 HP in the menu only for the first one.

But that isn't the HP in a battle. There the search needs moments of the battle:

```
python tools/companion/search.py find out/hit0.mem=100 out/hit1.mem=90 out/hit2.mem=70
```

It leaves `0x02008A94` and `0x0200EFA6`. After a poke of the second one the battle still shows 90 HP, and the address itself is back at 90 half a second later: it is the number on the display, which follows the first. After a poke of the first one the display goes to the new number and stays there. So this game has HP in two places, and the companion has to know whether there is a battle. Expect this for anything that a battle changes.

### A value you can't see

Without a number, compare the moments with each other. A test is then `any`, `changed`, `same`, `up` or `down`, against the file before. For the HP in the battle this works too:

```
python tools/companion/search.py find out/menu.mem=any out/hit0.mem=changed out/hit1.mem=down out/hit2.mem=down out/won.mem=up out/menu2.mem=same
```

It leaves 4 of 147456 values, and two of them are the ones from above. It takes more moments than a known number, as a lot of the memory changes all the time.

A value that is 0 in all your moments can't be found like this, as most of the memory is 0. Play until it changes. Or look near a value you already have, above all in a series, where the distances often stay nearly the same: the zenny are 0x58 bytes after the HP in the first Battle Network and 0x54 bytes after it in the second.

### Which scene

The companion has to know whether the game shows the field, a battle or a menu. For the games that it knows, `BattleNetworkWide` already tells the scene, by how the picture is set up. In another game look for a byte that has one number for each scene. Take two moments of each scene, as different as you can, and put the same scenes next to each other. Here `room` and `roommenu` are the field and the menu in another place, from another state:

```
python tools/companion/search.py find out/field.mem=any out/room.mem=same out/menu.mem=changed out/roommenu.mem=same out/hit0.mem=changed out/won.mem=same --bits 8
```

It leaves 825, as pictures and tiles in the RAM also change with the scene. The first one looks like what you want, with small numbers and a different one for each scene:

```
0x02000DC0  main RAM      8 8 24 24 12 12
```

That is only a candidate. Compare it with all your other moments: the title screen, a text, a fade, the results of a battle, the start after a reset. Take the byte that is right in all of them. This one is, but it turns to 12 a little before the battle shows, so look at the moments of a change too. If you have only the field and battles, `field=any battle1=changed battle2=same field2=changed` works too, but it leaves far more.

### The folder: a known list

You don't know a chip's ID yet, but you can read the codes on the screen. The folder starts with the codes A A A B B J J J. Letters are often numbers from A = 0 on:

```
python tools/companion/search.py list out/menu.mem 0 0 0 1 1 9 9 9
```

```
out/menu.mem: 1 found
0x02000AB2  main RAM      every 4 bytes
```

One place, with a code every 4 bytes. So a slot has 4 bytes and the code is its second half. The first half, from `0x02000AB0` on, is the chip's ID. A poke of 25 to the first code makes it a Z in the game's folder menu.

If nothing is found, try single bytes (`--bits 8`), start at 1 instead of 0, or take a list with other numbers in it.

### Names and pictures: in the ROM

`search.py` also takes a ROM, which the game sees from `0x08000000` on. The first chips do 40, 60, 80 and 30 damage:

```
python tools/companion/search.py list game.gba 40 60 80 30
```

This finds one place, `0x0800E47C`, with a number every 32 bytes. So there is a table with 32 bytes for each chip. With only 40, 60 and 80 there are eight places, so take enough numbers.

The rest of an entry you find by looking at its bytes. Numbers from `0x08000000` to `0x09FFFFFF` are pointers, here to the icon, the picture and its colors. Pictures are mostly tiles of 8x8 pixels with 4 bits a pixel, and colors are 16 bits each, with red in the lowest 5. Many games also compress their art, and then you need the code to unpack it. `BattleNetworkChips` and `BattleNetworkMenuArt` show how to read tables, texts, tiles and tile maps, and `BattleNetworkRom.h` how to do it without leaving the ROM.

The names are not in such an entry. They are in a table of texts, in an alphabet of the game's own. You don't know its numbers, but the letters mostly follow each other, so the pattern of a word is enough: in "annon" the n comes twice, and the o is one after it. `word` looks for such a pattern, in small or in capital letters. For Cannon:

```
python tools/companion/search.py word game.gba annon
```

This finds 71 places. In all but one a is 11, so that is the alphabet. Three of them, from `0x0872877A` on, are 9 bytes apart: Cannon, HiCannon and M-Cannon, the first chips in the order of their IDs. In a hex editor you see the texts one after the other, each with the same byte at its end, here `E7`. The capital letters and the signs you get from names that you know.

Before the texts is a table of 16-bit numbers, one for each ID, with the distance from the start of the table to the text. The first text comes right after the table, so the table's first number is also its size. Here the table is at `0x08728570`. Its first number is 0x200, and its second one, for ID 1, is 0x209, which leads to Cannon at `0x08728779`. To check that you have the start, look for a pointer to it, which the game's code needs:

```
python tools/companion/search.py find game.gba=0x08728570 --bits 32
```

The desktop version of mGBA is a good help here. It shows a running game's tiles, maps, colors and memory.

## 3. Prove them

One right value in one state is not proof. An address counts when

- you saw it change with the game, or you changed it and saw that on the screen,
- it was right in several states, best from different places in the game,
- it was right as a battle starts, in it, after it, and after a reset and a new start from the save (for that use `--save` without `--state`, as a state brings its own save, which replaces yours),
- you know when it is wrong. Many values are stale in some scenes: the last battle's HP stays in memory after it.

A cheat list on the web is a start, not proof. Many are for another version of the game, and they often have the address for only one of two places. An address also belongs to one version of a game: the European ROM can have everything somewhere else.

Leave out what you could not prove.

## 4. The native reader

Make a class of your game's own that extends `GbaCompanion` (read `GbaCompanion.h`, it is short). `BattleNetworkCompanion` is the example. You write:

- **`create()`**: gives your companion for the CRC32 of your ROM and null for any other. If no companion knows a ROM, `companion-values` prints its CRC32. The constructor is the only place where you have the ROM, so copy what you need of it. The ROM can be null or too short: the tests do that, and players have broken files. Check every offset.
- **An enum of the values**: what each number is. Kotlin has the same list, kept in order by hand.
- **`read()`**: on the emulator thread, after a frame, only when the panel asked. Take the numbers from `memory.ram` and put them into `values`. `memory.ram` is main RAM without its start, so `0x02000E34` is `ram[0xE34]`. Decide first which scene the game is in, and keep the old values when it is one where they are wrong.
- **`drawPicture()` and `getText()`**: on another thread, by a kind and an ID of your choice. Return false or null for all you don't have. Hold the lock while you use something that `read()` writes, as `drawMap()` does. Texts must be ASCII.

Everything from the game's memory can be nonsense, as in the title screen or a hacked game. Check it before you use it as an index, a size or a count.

Then run it with the same moments as before:

```
build-companion/companion-values game.gba out/field.state out/hit0.state out/hit1.state out/field2.state
```

It prints a column for each state, and a `*` marks what changed. Compare it with the pictures. These are the app's own classes, so what is right here is right in the app. `--picture` and `--text` show the other two calls:

```
build-companion/companion-values game.gba out/field.state --picture 1 1 16 16 icon.png --text 0 1
```

## 5. The Kotlin game

Make a package for your game in the companion package. `battlenetwork/` is the example. It has:

- **A state and a reader** (`BattleNetworkReader.kt`): the reader turns the numbers into a data class with real names and types. It runs off the main thread, so it can load pictures and texts, with `loadCompanionPicture()` and `MelonEmulator.getGbaCompanionText()`. Keep what you loaded, as it is called ten times a second. Return null while there is nothing to show yet.
- **The game** (`BattleNetworkGame.kt`), a `CompanionGame`: the number of values, the screens, the boxes, and which screen a state opens by itself, as the folder does in a battle.
- **Screens**: `MapScreen` (with a `MapReader`) and `GridScreen` are ready to use. For another one, extend `CompanionScreen`. Its `getContent()` says what is drawn, so that nothing is redrawn without a change.
- **Boxes**: the three at the bottom, each with a label, a value and the screen that a tap opens. The value is null while you don't know it.
- **A look**: a `CompanionTheme` with your game's colors and a `CompanionPainter`. `PlainPainter` works for any game. For a look of your own, extend `CompanionPainter` as `ResultsPainter` does, and take the art from the ROM. Draw a mockup and agree on it before you write one.
- **Strings**: what TalkBack says goes into `app/src/main/res/values/strings.xml`. Short labels that the game has itself, such as HP, are plain text in the code.

## 6. The single lines

A new game needs one entry in each of these:

| Where | What |
|---|---|
| `GAMES` in `app/src/main/cpp/companion/GbaCompanion.cpp` | your native class |
| `app/src/main/cpp/GbaCore.cmake` | its `.cpp` files; the app, the desktop version and the tools take them from there |
| `melonade-desktop-tests` in `desktop/CMakeLists.txt` | the same files, as `GbaCompanion.cpp` is a part of the tests |
| `CompanionGames.kt` in the companion package | your `CompanionGame` with the ID that the native class gives; the next free number |
| `gbacompanion` in [debug-switches.md](debug-switches.md) | the game's name |
| `game_panels_summary` in `app/src/main/res/values/strings.xml` | the game's name, as the setting tells which games have a panel |

The JNI, `GbaCore` and the activity don't change.

## Another game of a series

If the series is already there, look first at how much is the same. Battle Network 2 is mostly one more row in `BattleNetworkCompanion::GAMES`, with other addresses and another alphabet, and one more object in `BattleNetworkGame.kt`. Give it its own ID, as each game picks its own look. Of the single lines above it still needs the ones in `CompanionGames.kt` and `debug-switches.md`, and it needs its own tests and code notes. The native class and its files are there already.

Find and prove every address again, and expect rules to be different too: in the second game chips given up for ADD count as used, and there are up to three folders. Don't check the folder only in the first battles: the lessons early in the story can use one from the ROM instead of the player's.

The map comes from `app/src/main/cpp/BattleNetworkWide.cpp`. Its `GAMES` has the CRC32 of each ROM whose map it knows. If yours is not there, start with that.

## Before the pull request

- `companion-values` is right for states from all over the game, and gives an error and no crash for a ROM of another game.
- Tests: the native reader on made-up memory in `desktop/tests/` (`BattleNetworkWideTests.cpp`), also with broken memory and without a ROM. The Kotlin logic in `app/src/test/`, beside the tests of the other companions. No data of the game in either.
- `./gradlew :app:testGitHubProdDebugUnitTest` and `./gradlew :app:lint` are fine, and there are no new compiler warnings.
- On a dual-screen handheld, with Game panels on in the Companion settings: play from the start of the game into a battle and out of it, load a state, reset, and start another game. Look at every screen with nothing in it as well.
- `python tools/doccheck/switches.py` is fine, and facts about your game that the code doesn't show are in [code-notes.md](code-notes.md).

If the panel stays empty, look at the number of values first. `valueCount` in Kotlin must be the native number, and nothing is logged when it isn't.

## What the shared parts can't do yet

Change these when your game needs it, and keep the other games as they are.

- `read()` gets main RAM and the video memory, but not the 32 KB of internal RAM.
- The order of the values is kept by hand in the native enum and in the Kotlin reader.
- There are always three boxes, and only one screen can open by itself.
- `MapScreen` takes the middle of the game's screen as the player's place, and the color of the map's first pixel for what is around the map.
- `GridScreen` has a fixed "Used" for a cell that is used up.
- A look with whole pixels, such as `ResultsPainter`, needs a view of at least 310x240.
- Only GBA games can have one, as DS games use both screens.
