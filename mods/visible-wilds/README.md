# Visible wild Pokémon (prototype)

For Pokémon White 2, USA/Europe (`IRDO`, rev 0) only. Wild Pokémon walk around in the grass and caves near you, and
walking into one starts a battle with it. Random grass battles are off while it runs (an option turns them back on).

## How it works

Lua can read and write memory but can't call the game's functions, so the mod is two parts:

- `src/payload.c` is a small piece of Thumb code. `tools/build_payload.py` builds it with the Android NDK's clang
  into `vw/payload.lua`, a list of words.
- `visible_wilds.lua` copies those words to `0x023C0000` and patches one call in the field's code to point at them.
  That spot is above the end of the game's main arena (`0x023A8B04` to `0x023E0000`), which the game never allocates.

The patched call is the BL to `EventTrainerEye_CheckAll` in `FieldEventProvider_Grid_CheckForEvent`
(`0x0218157A`). The field runs it every frame while the player can move, and whatever event it returns gets started.
The payload's `vw_hook` does its work there, then calls `EventTrainerEye_CheckAll` as the game would have:

- **Spawning:** it picks a tile a few steps from the player. If the game could start a random encounter there, it rolls
  the game's own encounter for that tile (`CreateEncounterManager` and `FieldEncounter_GenWilds`, so the season,
  swarms, the lead's ability and repels all count). If that species has a field model, it spawns as a field actor
  (`CreateNewActorByEntity`) with the random-walk move code.
- **Battles:** when the player walks into one, it returns `EventWildBattleCall_CreateStatic` with that species,
  level and form, and deletes the actor.
- **Despawning:** ones more than 9 tiles away are deleted, and the next spawn replaces them.

The field's code is an overlay that gets loaded again after battles and menus, which undoes the patch, so the
script checks it every frame and patches it again. It only patches when the original instruction is there.
A second known call nearby (`EncounterSystem_Update`, which the script turns into NOPs to stop random battles)
has to match as well, so it never writes into some other overlay that happens to be loaded at that address.

Addresses and layouts come from the pokebw2 decomp (github.com/fuddlesworth/pokebw2, `config/w2_us`), which matches
this ROM byte for byte.

## Building

```powershell
python tools\build_payload.py
```

It uses `C:\Tools\android-sdk\ndk\28.0.13004108\toolchains\llvm\prebuilt\windows-x86_64\bin` unless `--llvm` or
`LLVM_BIN` points elsewhere. Copy `visible_wilds.lua` and the `vw` folder to the game's script folder.

`tools/test/chase.lua` is a test helper: run it next to the mod with `--lua-script` on the desktop build, and it walks
the player into the nearest spawned Pokémon.

## Known limits

- Only species with a field model in the ROM's walking table can show up: 546 species, all of Gen 1 to 4 and about
  50 of Gen 5. Rolls for the rest (Patrat, Purrloin, Sewaddle and so on) are skipped, so routes show fewer kinds
  of Pokémon than they really have.
- Grid maps only. Rail maps, the ones the game moves the player along a rail instead of a grid, don't call the hook
  (`FieldEventProvider_NoGrid_CheckForEvent` would need its own patch).
- They walk with the game's random walk inside a 3x3 area around where they spawned, so they can step out of the
  grass.
- No water spawns, no double battles in dark grass and no shaking grass. Battles use the static encounter setup.
- The debug text on the bottom screen is on by default.
