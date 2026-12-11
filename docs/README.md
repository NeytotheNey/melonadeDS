# Docs

Notes for working on melonadeDS. The user-facing overview is the [README](../README.md) at the root, and the mods (WideMelon and Lua) are documented in [MODS.md](../MODS.md).

- [plan-audio.md](../notes/plans/plan-audio.md): the audio pass. Steps 1, 2 and 4 done (no phone listening check on record yet), step 3 and the rest open.
- [plan-optimization.md](../notes/plans/plan-optimization.md): build flags, hot spots and the JIT. -O3 and ThinLTO on (armv8.2 opt-in), late Blit and held 2D lines done, dispatcher stub on, linking shelved; PGO built but off by default (11-17, opt-in with `-PnativePgo=use`). Left: scheduler and DMA, and Part 3 (fast-forward frame skip and a CPU boost).
- [plan-vulkan.md](../notes/plans/plan-vulkan.md): a Vulkan 3D renderer. Plan only, waiting on its gate.
- [plan-gpu-2d.md](../notes/plans/plan-gpu-2d.md): filtered, hi-res and wide 2D, with a GPU renderer as a display-only shadow of CPU 2D. Steps 1 (counters) and 2 (filtered 2D) done; step 3 in progress.
- [plan-gpu-2d-shadow.md](../notes/plans/plan-gpu-2d-shadow.md): step 3, the GPU shadow 2D renderer. Increments 1, 4 and 5 done and phone-checked, and the OnePlus stall in mode `all` is fixed; next is affine BGs (increment 2).
- [plan-compute-efficiency.md](../notes/plans/plan-compute-efficiency.md): less GPU time, memory and battery from the Compute renderer. Phase 1 (timers, frame queue trim, render pacing, program cache) built and merged; its open list and Phase 2 (shader work) remain.
- [plan-compute-fused.md](../notes/plans/plan-compute-fused.md): can Compute match OpenGL's cost and become the default? Feasibility (12-07), then the fused per-tile pass (`computefuse`), merged 12-10 (on by default per GPU), with its programs built off the frame path and one startup shader batch.
- [plan-retroid-perf.md](../notes/plans/plan-retroid-perf.md): exact CPU and GPU savings on the Retroid Pocket Duo (Adreno 722). F1 (skip repeat draws) and F2 (GPU timers, deband ring early-out) merged; SporkGL came out of it.
- [plan-sporkgl.md](../notes/plans/plan-sporkgl.md): SporkGL, a third renderer that runs Compute's raster and blend code in a fragment shader with framebuffer fetch, exact to Compute. Merged as an experimental setting, with batched draws, row bins and the blocking pace wait (12-10). Memory still loses to Compute.
- [plan-spork-hull.md](../notes/plans/plan-spork-hull.md): a cheaper SporkGL hull draw on the Duo. Candidates tried 12-08 to 12-09; none is left, and the next direction is the user's call.
- [plan-adaptive-3d.md](../notes/plans/plan-adaptive-3d.md): draw the 3D scene less often when the device can't hold 60 fps. Merged 12-04 as the setting "Adaptive 3D (Experimental)" in Settings > Performance; the `adaptive3d` debug switch overrides it. Phone tests and the desktop build are still open.
- [plan-dynamic-res.md](../notes/plans/plan-dynamic-res.md): lower the 3D scale when the device can't hold 60 fps, and raise it again later. OpenGL only. Prototype on `feature/dynamic-res`, local and not pushed.
- [plan-gpu-discovery.md](../notes/plans/plan-gpu-discovery.md): where the GPU's cycles go on OpenGL and Compute, and the experiments behind debug switches (T1, K4, E1, E2/D1, R1, T2). Merged; a short "Left open" list remains.
- [plan-t2-texcache.md](../notes/plans/plan-t2-texcache.md): the OpenGL texture cache (T2), as built.
- [plan-k4-output-cap.md](../notes/plans/plan-k4-output-cap.md): the output-resolution cap (K4), as built.
- [plan-deband-outcap.md](../notes/plans/plan-deband-outcap.md): cheaper Deband and the cap's part B, as built. Open: the external-display check.
- [plan-widemelon.md](../notes/plans/plan-widemelon.md): improving WideMelon, mainly 2D in the wings. Steps 1 to 3 and camera stages 1 and 2 merged; wide 2D waits for the GPU 2D renderer.
- [plan-expand-parity.md](../notes/plans/plan-expand-parity.md): everything PokeDaisy's EXPAND does that WideMelon doesn't yet (game-aware auto zoom, field and battle 2D in the margins), in phases. Phases 1 (game-aware auto zoom) and 3 (Gen 4 wide battles) merged. From Phase 2, the field edge carry (increment 1) and White 2's rain and snow in the wings merged 12-09; increment 2 (Platinum fog) waits on a save state.
- [plan-widemelon-polylist.md](../notes/plans/plan-widemelon-polylist.md): the bigger polygon list (WidePolys, on since 11-14), as built.
- [plan-precise-depth.md](../notes/plans/plan-precise-depth.md): the White 2 Castelia pier depth fights, what was ruled out, and the Precise depth setting. Merged; Compute with it on is broken on Adreno and ships as Experimental.
- [plan-gl-floor-seams.md](../notes/plans/plan-gl-floor-seams.md): the "Fix floor seams" setting for GL's T-junction cracks. Merged; the phone runs are open.
- [plan-desktop-app.md](../notes/plans/plan-desktop-app.md): melonadeDS as a Windows app, in phases. Phases 0 to 5 merged (shared native layer, app shell, game library, presentation, Lua mods, RetroAchievements), and the desktop also builds on Linux (#52). Phase 6 (the rest) is next. How to build and run it: [desktop/README.md](../desktop/README.md).
- [plan-dual-screen.md](../notes/plans/plan-dual-screen.md): dual-screen devices such as the Retroid Pocket Duo. Steps 1 to 3 merged (#42) and checked on the Duo; small leftovers are in `notes/HANDOFF.md`.
- [plan-pc-mod-runner.md](../notes/plans/plan-pc-mod-runner.md): running per-game Lua mods on the PC.
- [plan-launcher.md](../notes/plans/plan-launcher.md): the game library and RetroAchievements views. Built, including picking a match by hand (12-10, display only); the sync status line is open.
- [plan-shield.md](../notes/plans/plan-shield.md): the NVIDIA Shield TV (Tegra X1+, ARMv8.0), the slowest CPU we've tested. Steps 0 to 4 done and merged 12-10 (#55), with ARMv8.0 as the default build.
- [plan-swi-test-rom.md](../notes/plans/plan-swi-test-rom.md): the clean-room SWI test ROM for FreeBIOS. Built and run; the DSi follow-ups are open.
- [HD2D-Plan.md](../notes/plans/HD2D-Plan.md): an HD-2D look (bloom, real depth of field, light) driven by Lua mods, first target Pokémon White's field. Phase 1 (Lua bloom and vignette) done and checked on the Fold; phase 2 (real depth of field, OpenGL) done and checked on the desktop and the Fold; phase 3 (light: haze, 3D-only bloom, depth shading, sun shadows, lamps and windows) steps A to E and the sun guard band merged and checked on the Fold.
- [hires-capture.md](../notes/research/hires-capture.md): upscaled display capture. Phase 1 done, Phase 2 (bitmap BGs) open.
- [pokemon-battle-ram.md](../notes/research/pokemon-battle-ram.md): Pokemon battle RAM layout for the battle info mod.
- [plan-visible-wilds.md](../notes/plans/plan-visible-wilds.md): wild Pokémon walking around in the overworld instead of random battles, for every DS Pokémon game. White 2 prototype in `mods/visible-wilds` works on the phone. Parked; PR 40 is not for merge.
- [blackmagic3.md](../notes/research/blackmagic3.md): what we borrowed from upstream's blackmagic3 instead of porting it. Done.
- [polish.md](../notes/research/polish.md): the finished cleanup pass over `material3`: leftovers and two device-free check recipes (its rules moved to coding-standards.md).
- [test-engine-b-nohold.md](../notes/research/test-engine-b-nohold.md): the engine B no-hold test. Done and passed; on in release since 11-16. Kept for its rerun recipe.
- [debug-switches.md](debug-switches.md): what the `debug.melonade.*` switches do and how to set them without adb.
- [debug-switches-details.md](debug-switches-details.md): the long notes behind debug-switches.md: log fields, bit lists, when each default changed.
- [lua-guide.md](lua-guide.md): writing a first Lua script, step by step, and the common mistakes.
- [examples/lua/](examples/lua/): example Lua scripts (tilt-shift, HD-2D for White, the wide camera) that MODS.md points to.
- [backgrounds/](backgrounds/): the handheld-shell SVG backgrounds and `make_shells.py`, which makes them.
- [mods-details.md](mods-details.md): the long notes behind MODS.md: exact API rules, limits, edge cases and how WideMelon and the camera work.
- [coding-standards.md](coding-standards.md): the rules coding and review agents work to, and how reviewers weigh a rule break.
- [code-notes.md](code-notes.md): non-obvious facts about the code, and known issues left alone.
- [comment-triage.tsv](../notes/research/comment-triage.tsv): the comment blocks of two or more lines that broke rule 11 before the comment trim, with a category, an action and a one-line replacement. Line numbers are from app commit 04a637df and core commit 70ce3750.
- [plan-comment-trim.md](../notes/plans/plan-comment-trim.md): applying that list. Done (app and core PRs merged 12-10).
- [ideas.md](../notes/ideas.md): loose feature ideas, not planned.
- [frame-interpolation.md](../notes/research/frame-interpolation.md): smoothing 30 FPS games. The halfway-camera approach is merged as the "Frame interpolation (Experimental)" setting (was "Smooth 30 FPS games") on OpenGL and Compute.
- [compute-on-mali.md](../notes/research/compute-on-mali.md): the Compute renderer on Mali. Fixed (a driver bug with atomics on `uvec4` arrays) and offered on every GLES 3.2 GPU since 11-13.
- [shelved/compute-on-mali-upstream.md](../notes/shelved/compute-on-mali-upstream.md): the same Mali fix on an upstream branch, not posted.
- [shelved/widemelon-software.md](../notes/shelved/widemelon-software.md): WideMelon on the software renderer. Shelved.
- [shelved/d3-edgefog.md](../notes/shelved/d3-edgefog.md) and [shelved/r2-fragdepth.md](../notes/shelved/r2-fragdepth.md): two GPU discovery experiments that didn't pay, with their patches.

The maintainer's private notes are in `notes/`, a clone of a private repo that this repo ignores: `notes/PERF-NOTES.md` (phone measurements), `notes/HANDOFF.md` (what's next), `notes/HISTORY.md` (one entry per session), `notes/HANDOFF-gpu-2d.md` (GPU 2D test notes and leftovers), `notes/BUILD-NOTES.md` (build, install and devices), the plans in `notes/plans/`, and research and shelved work. Links into `notes/` work only on the maintainer's PC, so numbers these docs cite from `PERF-NOTES.md` exist only there. `notes/bench.csv` holds one row per benchmark run (commit, device, settings, FPS, 1% low, power, temperatures), filled in from each run's perf logger summary. Add and query rows with `python3 tools/bench.py` (see its `--help`).
