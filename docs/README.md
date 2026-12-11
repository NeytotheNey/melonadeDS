# Docs

Notes for working on melonadeDS. The user-facing overview is the [README](../README.md) at the root, and the mods (WideMelon and Lua) are documented in [MODS.md](../MODS.md).

- [debug-switches.md](debug-switches.md): what the `debug.melonade.*` switches do and how to set them without adb.
- [debug-switches-details.md](debug-switches-details.md): the long notes behind debug-switches.md: log fields, bit lists, when each default changed.
- [lua-guide.md](lua-guide.md): writing a first Lua script, step by step, and the common mistakes.
- [examples/lua/](examples/lua/): example Lua scripts (tilt-shift, HD-2D for White, the wide camera) that MODS.md points to.
- [backgrounds/](backgrounds/): the handheld-shell SVG backgrounds and `make_shells.py`, which makes them.
- [mods-details.md](mods-details.md): the long notes behind MODS.md: exact API rules, limits, edge cases and how WideMelon and the camera work.
- [coding-standards.md](coding-standards.md): the rules coding and review agents work to, and how reviewers weigh a rule break.
- [code-notes.md](code-notes.md): non-obvious facts about the code, and known issues left alone.

The maintainer's private notes (plans, research, shelved work and phone measurements) are in `notes/`, a clone of the private repo https://forgejo.numserv.net/ney/melonadeDS-docs.git that this repo ignores (`git clone https://forgejo.numserv.net/ney/melonadeDS-docs.git notes`), so numbers these docs cite from `PERF-NOTES.md` exist only there. `notes/bench.csv` holds one row per benchmark run (commit, device, settings, FPS, 1% low, power, temperatures), filled in from each run's perf logger summary. Add and query rows with `python3 tools/bench.py` (see its `--help`).
