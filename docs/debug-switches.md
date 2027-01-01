# Debug switches

Debug builds only. A debug switch is a system property `debug.melonade.<name>` that changes or logs one thing, for A/B runs and checks. The code reads them in `app/src/main/cpp/debug/DebugProperties.h`.

This file is the quick reference: one row per switch. Long notes (log fields, bit lists, edge cases, when a default changed and why) are in [debug-switches-details.md](debug-switches-details.md), linked as "more".

## How to set them

| Where | Set | Clear |
|---|---|---|
| adb | `adb shell setprop debug.melonade.<name> <value>` | `adb shell "setprop debug.melonade.<name> ''"` |
| In the app | Settings → Performance → Diagnostics, switch field: `name=value` pairs (the `debug.melonade.` prefix is optional) | remove the pair |
| Desktop | `--set Name=N` (see [Desktop names](#desktop-names); `--list-sets` lists them) | leave it out |

Rules:

1. Set switches before the game starts. Most are read only at game start.
2. Unset or empty means the default. On/off switches take `0` or `1`; their default is the core's (`GPU.h`).
3. A pair typed in the app replaces the property of that name for the next game (`setOverrides`, `DebugSwitches.kt`). Properties it doesn't name still apply.
4. Check that it took: the debug log's `Debug switches` line lists the values in effect.

"A sum of bits" means you add the values of the parts you want: `1` + `2` = `3`.

## Common checks

| Goal | Switches | Pass condition |
|---|---|---|
| A 2D change is exact | `hash2d=1` on both builds | `HASH2D` lines equal frame by frame |
| A 3D change is exact (native res) | `hash3d=1` | `HASH3D` lines equal |
| A 3D change is exact (full res, Compute and SporkGL) | `hash3dfull=1` | `HASH3DF` lines equal by frame number; skip `dropped=` lines |
| SporkGL draws the same as Compute | `sporkgl=2` | 0 mismatches over 1000 renders per scene |
| The fused pass draws the same as Compute | `computefuse=2`, then `6` | 0 mismatches |
| GPU time per pass, OpenGL | `gltimers=1` | read `GLTIME` |
| GPU time per pass, filters and Lua effects | `gltimers=1` | read `PASSTIME`'s lowest and median |
| GPU time per pass, Compute | `computetimers=1` (`computesync=1` on Adreno 640) | read `COMPTIME` (`COMPSYNC`) |
| What the scenes hold | `scenestats=1` | read `SCENESTATS` |

## Checks and logging

| Switch | Default | What it does |
|---|---|---|
| `hash2d` | 0 | `1`: a `HASH2D frame top bottom` line each frame, an FNV-1a hash of both 2D buffers. At 60 FPS the log limit drops about 15% of the lines. |
| `hash3d` | 0 | `1`: a `HASH3D` line each frame, a hash of the 3D image at native res. Costs a blit and a 192 KB readback a frame on GPU renderers. |
| `hash3dfull` | 0 | Compute and SporkGL. `1`: a `HASH3DF` line each frame, a hash of the full-res 3D image. [more](debug-switches-details.md#hash3dfull) |
| `gltimers` | 0 | OpenGL. `1`: a `GLTIME` line each second, GPU µs per pass. `2`: CPU time between `glFinish` calls (slow). Any value also turns on the frontend's `FRONTTIME` and `PASSTIME` lines. [more](debug-switches-details.md#gltimers) |
| `scenestats` | 0 | `1`: a `SCENESTATS` line each second (any renderer), plus `GLTRANS`, `GLOPAQUE` and `GLTEXCACHE` on OpenGL. `2` adds `SCENEFRAGS` (slow). |
| `capread` | 0 | OpenGL and Compute. `1`: a `CAPREAD` line each second that splits the time to read the 3D image back for display capture (fence poll, map, copy, unmap). Not `capreads`. [more](debug-switches-details.md#capread) |
| `capreads` | 0 | `1`: how often games read display capture, and why held capture lines are drawn early (`CAPREADS`, `CAPFLUSH`, `CAPTRACE`, `CAPDIRTY`). Fields in `GPU_CaptureReads.h`. |
| `gpu2dstats` | 0 | `1`: a `GPU2DSTATS eng=A\|B` line each second: BG types, sprite features, mid-frame VRAM, palette and OAM changes. Fields in `GPU_2DStats.h`. |
| `vertexid` | 0 | `1`: a `VERTEXID sec` line each second on vertex identity between scenes. `2` adds `VERTEXID scene`. Fields in `GPU3D_VertexId.h`. |
| `widedrops` | 0 | `1`: a `WIDEDROPS` line each second, polygons dropped because polygon or vertex RAM was full. [more](debug-switches-details.md#widedrops) |
| `shadowlog` | 0 | `1` (or a frame count): `SHADOWSTATS` and `SHADOWLOG` lines for the first 300 frames, listing masks and shadows. |
| `onescreen` | 0 | `1`: the DS does not run (no sound) and each frame is a 240x160 one-screen test pattern, drawn in the layout's top screen at 3:2. Read at game start. A correct image has color bars on top, a gray band with a moving white square below, a black square top left and an orange 1-pixel border on all four sides. |
| `logaserror` | 0 | `1`: all `melonade*` log lines go out at ERROR priority. For the Retroid Pocket Duo, whose logd keeps only errors. [more](debug-switches-details.md#logaserror) |
| `ldmstats` | 0 | JIT. `1`: `LDMSTATS run` and `LDMSTATS jit` lines about every 5 s on multi-register loads and stores. Counting only. Fields in `ARMJIT_LdmStats.h`. |

Always on, no switch: a Compute program that fails to build logs `COMPFAIL` and the 3D is blank. [more](debug-switches-details.md#compfail)

### Shader checks (environment variables)

These are environment variables, not properties, so desktop runs set them in the shell.

| Variable | What it does |
|---|---|
| `MELONADE_SHADER_DUMP=<dir>` | Writes every Compute program's source as it goes to the driver, one file per config. |
| `MELONADE_SHADER_BREAK=<name>` | Makes that program fail to compile, to test the failure path. |

To check a shader change, dump both builds, diff the folders, then run `python tools/shadercheck/glslcheck.py <dir>...`. [more](debug-switches-details.md#shader-checks)

## Threads and capture

| Switch | Default | What it does |
|---|---|---|
| `threaded2d` | setting | `1` or `0` overrides the threaded 2D setting. |
| `glthread` | by GPU | `1` runs the OpenGL renderer's GL work on a thread of its own and logs a `GLTHREAD` line once a second (`docs/code-notes.md`). `0` is direct calls. Unset is on for the Shield TV (a Tegra GPU) and off elsewhere; Android only, and never with adaptive 3D or an active Lua script. |
| `cpusemu` | unset | Comma list of CPU ids to pin the emulator thread to. The thread then leaves out the small cores in the list, unless it has only those. |
| `clockhold` | 1 | `0` turns off the 4 ms wait before a paced frame that keeps the CPU clock up on a device without performance hint sessions (`docs/code-notes.md`). |
| `cpus2d` | unset | Comma list of CPU ids to pin the 2D thread to. |
| `cpusgl` | unset | Comma list of CPU ids to pin the OpenGL thread of `glthread` to. |
| `defercap` | 1 | OpenGL. `0` turns off deferred display capture. |
| `earlyflush` | 1 | `0` turns off the early GPU flush. |
| `bnohold` | 1 | OpenGL and Compute. Draws engine B's part of held capture lines right away and holds only engine A's. `0` is the old path. |
| `blitafterread` | 1 | OpenGL and Compute. In frames that hold capture lines, the Blit moves from line 192 to right after the line-215 3D render. `0` is the old path. |
| `heldworker` | 63 | Threaded 2D, OpenGL and Compute. A sum of bits that moves the drawing of held capture lines to the 2D thread. `0` is the old path and must match byte for byte (`hash2d`). [more](debug-switches-details.md#heldworker) |
| `blitflush` | 1 | Compute. `0`: no GPU flush right after the line-192 Blit in frames that hold capture lines. |
| `lateblit` | 1 | Threaded 2D, OpenGL and Compute. `0` keeps the frame-end 2D barrier and the Blit at line 192. |
| `hirescap` | setting | `0` off, `1` on (overrides "Upscaled display capture"), `log` adds a `HIRESCAP` line, `check` also compares a 1x pass with native VRAM every 30 passes. See `notes/research/hires-capture.md`. |

## Pacing

| Switch | Default | What it does |
|---|---|---|
| `glpace` | 1 | OpenGL and Vulkan. Holds the emulator thread (100 ms at most) while two frames are unfinished on the GPU, so a slow GPU drops fps a little instead of piling up delay. Setting it logs a `GLPACE` or `VKPACE` line. `0` is the old path. [more](debug-switches-details.md#glpace) |
| `glpriority` | 0 | Android, every GPU renderer. `1`: the emulator thread's GL context asks for high priority, and `GLPRIORITY` in the log says what the driver gave. Set it with adb before the app starts. [more](debug-switches-details.md#glpriority) |
| `vkpriority` | 0 | Vulkan. `1`: the renderer asks for a queue of high priority, and `VKPRIORITY` in the log says what the driver gave. Read each time the renderer is made. [more](debug-switches-details.md#vkpriority) |
| `computepace` | 2 | Compute. `0` off. `1` waits before a render until at most one is unfinished. `2` skips the render instead and keeps the last 3D image. Setting it logs a `COMPPACE` line. [more](debug-switches-details.md#computepace) |
| `capspin` | -1 | Compute. `-1` picks by GPU (`0` on Tegra, `6000` elsewhere). `0` sleeps in the capture readback's map. `1`-`20000` polls a fence for up to that many µs first. |
| `capbuf` | -1 | OpenGL and Compute on Android, read when the renderer is made. The buffers display capture reads the 3D image back through: `0` the driver's, `1` hardware buffers, `-1` hardware buffers only if a short test finds them faster and right. The image must stay the same. [more](debug-switches-details.md#capbuf) |
| `adaptive3d` | setting | Prototype. Draws one of every N changed 3D scenes; 2D, audio and the game stay at full speed. `0` off, `1` auto, `2` or `3` force that N (also in fast-forward). `1`-`3` log an `ADAPT3D` line. See `notes/plans/plan-adaptive-3d.md`. [more](debug-switches-details.md#adaptive3d) |
| `dynres` | off | Prototype, OpenGL and Vulkan. The setting is hidden and always off; only this switch turns it on. Lowers and raises the 3D scale between frames, down to half the setting's scale. `0` off, `1` auto, `2` flips every 300 paced frames. `1` and `2` log a `DYNRES` line. [more](debug-switches-details.md#dynres) |

## 2D

| Switch | Default | What it does |
|---|---|---|
| `gpu2d` | setting | OpenGL and Compute, the GPU 2D shadow renderer. `0` off, `1` only lines that gain something, `all` every eligible line, `check` all plus a compare with CPU 2D every 30 frames, `log` adds a `GPU2D` line. Any value replaces "Sharper rotated 2D". See `notes/plans/plan-gpu-2d-shadow.md`. |
| `gpu2dwide` | 0 | `1`: every layer draws past the screen edge. Test only. |
| `gpu2daffine` | 0 | With `gpu2d` or the setting. `1` draws rotated or scaled BG lines with the plain composite (the affine stack is still written). `2` the same without the stack. `-1` lifts the 6x cap on the sharp composite (`Shadow2D::MaxSharpAffineScale`) and lets the setting run above 6x. |
| `filter2d` | setting | OpenGL and Compute. `0` off, `1` on (overrides "Smooth 2D edges"), `2` only the 2x MMPX pass, `3` all passes with identity output, which must match off. See `notes/plans/plan-gpu-2d.md`. |
| `filter2drows` | 1 | With filtered 2D, redraws only the map rows that changed keys can reach. `0` redraws the whole map. `2` compares every 30th partial redraw with a full one (`rowchecks`, `rowmismatches` on the `FILTER2D` line). |

## WideMelon

| Switch | Default | What it does |
|---|---|---|
| `widey` | 1 | `0`: no margin rows above and below the top screen, so a zoomed-out camera letterboxes. See `notes/plans/plan-widemelon.md`. |
| `widelook` | 1 | `0`: the WideMelon camera looks around only inside the zoomed out view, as before ([mods-details.md](mods-details.md#looking-around)). OpenGL, Compute and Vulkan, read when a game starts. A `WIDELOOK` log line shows each change of the rendered view. |
| `widepolys` | 1 | Wide views keep a polygon list twice the DS's size; the game sees the native counts. `0` is the old code exactly. A/B it with `widedrops=1`. Latched at the next polygon RAM swap. [more](debug-switches-details.md#widepolys) |
| `widefield` | 0 | The field edge carry ([mods-details.md](mods-details.md#field-edge-carry)). `0` the game's gate, `1` the rule on every frame, `2` every line of both screens, `3` off. Add `4` for a readback check: `5` or `6` must show 0 mismatches. [more](debug-switches-details.md#widefield) |
| `wideweather` | -1 | White 2's rain and snow in the wings ([mods-details.md](mods-details.md#weather-in-the-wings)). `-1` the game's gate, `0` off, `1` drops the weather check (a clear map then matches `0` byte for byte). [more](debug-switches-details.md#wideweather) |

## OpenGL 3D

The experiments are in `notes/plans/archive/plan-gpu-discovery.md`. All of these except `gltexprobe` must not change the image: A/B them with `hash3d=1`, and `gltimers=1` for the cost.

| Switch | Default | What it does |
|---|---|---|
| `shadowfix` | 1 | `0` clears the shadow mask over the whole screen for every mask, instead of per line like software. |
| `maskdepth` | 1 | `0`: depth-equal shadow masks and shadows use plain `GL_LESS`/`GL_LEQUAL`, without the DS margin. Vulkan ignores it. |
| `equaldepth` | 1 | `0`: the same for all other depth-equal polygons. |
| `gltrans` | 3 | A sum of bits. `1` skips pass 3's opaque redraw after the clear0 pass. `2` skips need-opaque draws their texture can't pass. `4` drops the clear0 pass when clear alpha is 0 and the GPU has framebuffer fetch. A/B `3` against `7`. `0` draws as before. Vulkan ignores `4`. [more](debug-switches-details.md#gltrans) |
| `gledgeskip` | 1 | Leaves out the final pass's edge-marking draw (and the whole final pass with fog off) when nothing set the edge flag. A/B `gledgeskip=0 glclear=0` against the defaults. |
| `gledgemark` | setting | Edge marking. Overrides the "Edge marking" setting (on by default). `0` no edge flags, `1` flags at polygon outlines, `2` flags every opaque fragment (Vulkan treats it as `1`). [more](debug-switches-details.md#gledgemark) |
| `gledgefast` | 2 | A sum of bits that speeds up edge marking. `1` early discard and scissor (no gain, off). `2` flat varyings for polygons with up to 4 edges. `4` makes those programs fail, to test the fallback. [more](debug-switches-details.md#gledgefast) |
| `glclear` | 3 | A sum of bits. `1` clears with `glClearBuffer` instead of a quad. `2` invalidates the attr and depth/stencil targets after the frame. |
| `glnodiscard` | 3 | A sum of bits. `1` draws opaque polygons that can't discard with a program without `discard`. `2` adds textures that need a scan. `4` drops that scan cache every frame: `7` against `3` must hash the same. Vulkan reads `1` and `2`. [more](debug-switches-details.md#glnodiscard) |
| `glbuforphan` | 1 | Orphans `ShaderConfigUBO` before each map, which removes a ~3.5 ms/frame stall on Tegra. `0` is the old path. |
| `glseams` | setting | Closes floor seams (T-junction cracks). A sum of bits: `1` keeps vertex sub-pixel positions, `2` draws a one-pixel skirt under the clear plane. The "Fix floor seams" setting sets `3` or `0`. See `notes/plans/plan-gl-floor-seams.md`. [more](debug-switches-details.md#glseams) |
| `gltexprobe` | 0 | Renders wrong on purpose. Measures how much a texture cache could save. `1`-`4` are probe kinds. Never use it with `hash3d` or image checks. [more](debug-switches-details.md#gltexprobe) |
| `gltexcache` | 449 | Decodes textures once on the CPU into a 16 MB heap. A sum of bits. `0` draws as before; `1` is the A/B baseline. `193` against `65`, or `129` against `1`, is exact. Vulkan only knows `0` and on. [more](debug-switches-details.md#gltexcache) |

## Compositor and output

OpenGL and Compute.

| Switch | Default | What it does |
|---|---|---|
| `compclear` | 0 | `1` clears the output to 0 before the main draw. `2` invalidates it and clears only the padding rows. Both must leave the output the same. |
| `comp1x` | 1 | Composites a screen with nothing the scale adds at 1x and shows it nearest-upscaled. `1` wide views only (exact). `2` the 256 view too (not exact on fp16 GPUs). `3` compares with a 1x draw every 30 frames. `0` draws as before. [more](debug-switches-details.md#comp1x) |
| `compskiphidden` | 1 | Skips DS halves that no surface shows. `0` draws both halves. [more](debug-switches-details.md#compskiphidden) |
| `debandfold` | 1 | Frontend. Debands inside the screen shader instead of in a pre-pass, with a Lua effect on only the bottom screen. `0` is the old pre-pass. The `DEBANDFOLD` line says which path each surface uses. [more](debug-switches-details.md#debandfold) |
| `skiprepeat` | 1 | Frontend. Doesn't draw or swap a surface when nothing it shows changed. `0`, with `skipscreen` `0` too, draws every frame. Check it with `screencap -d` of both displays (`shotdiff.py`). [more](debug-switches-details.md#skiprepeat) |
| `skipscreen` | 1 | Core and frontend. Doesn't draw or swap a surface when a new frame's pictures of the DS screens it shows are the ones of its last draw. `0` turns off the compare too. `2` draws anyway and compares the pixels (`SKIPSCREENCHECK`). [more](debug-switches-details.md#skipscreen) |
| `launchlog` | 0 | Frontend. `1`: a `LAUNCHCARD` line for each game start: when its card showed, the game ran, its first frame was drawn and the card was gone, in ms. Also a `LAUNCHSTEP` line as each step of the start is reached. |
| `covermascot` | unset | Frontend, folds only. Rind on the cover screen during a game: unset follows the setting, `0` off, `1` on, `2` a still picture that isn't redrawn. Read each time he would appear, with `CoverMascot` (session) and `RindView` (frames drawn) lines in logcat. |
| `gbacompanion` | unset | Frontend, dual-screen handhelds only. The panel with map, chip folder, HP and zenny beside Mega Man Battle Network or Battle Network 2 (USA): unset follows the Game panels setting, `1` on, `0` off, so that Rind, the companion app or nothing is there. Read at each check of what belongs there, as on a return to the game or a move. |
| `gbamascot` | unset | Frontend, dual-screen handhelds only. Rind beside a GBA game that shows no panel (`gbacompanion`): unset follows the Companion app setting, `0` off, `1` on in place of a companion app, `2` a still picture. Read as he opens and at each check of his place, with `GbaMascot` (opens, closes) and `RindView` (frames drawn) lines in logcat. |
| `outcap` | 1 | Caps the output at the scale the screens are shown at. A sum of bits: `2` always allows fractional ratios, `4` never does (`2` wins). `0` keeps the output at the internal scale. The `OUTCAP` line gives the ratio and why. See `notes/plans/archive/plan-k4-output-cap.md`. [more](debug-switches-details.md#outcap) |
| `outcapneed` | unset | `1`-`16` overrides the scale the screens need. |
| `outcap3d` | 3 | How a capped output pixel is made from the 3D pixels under it. `0` exact supersample, `1` and `2` cheaper and inexact, `3` exact at edges and clamping blends. |

## Compute renderer

These also apply to SporkGL, which is a mode of the compute renderer.

| Switch | Default | What it does |
|---|---|---|
| `computedirect` | 0 | `1`: CPU-sized `SortWork` and `Rasterise` dispatches instead of GPU-written indirect ones. |
| `computegrow` | 1 | Work buffers start small and grow before a frame that could need more (`COMPGROW` line). `0` gives them full size at the first frame, for memory A/Bs. |
| `computerooms` | 1 | With `computegrow`. Starts the buffers at the size this game grew to before (`compute_rooms.bin`, `COMPROOMS` line). `0` doesn't read or write the file. |
| `computewarm` | 1 | Writes every work buffer byte once under the black screen, so the driver commits the memory early (`COMPWARM` line). `0` leaves it out. [more](debug-switches-details.md#computewarm) |
| `shadercache` | 1 | Loads the 33 programs from binaries seen before (`compute_programs.bin`, 24 MB at most, `COMPSHADER` line). `0` compiles every time. |
| `computetile` | auto | `8`, `16` or `32` forces that tile size. Auto is 8 px up to 4x, 16 px from 5x. |
| `computeopt` | 223 | A sum of bits for exact speedups, to find the one behind a wrong pixel. `0` is the renderer as it was. [more](debug-switches-details.md#computeopt) |
| `computetimers` | 0 | `1`: a `COMPTIME` line, GPU time per pass and of the compositor. |
| `computepeaks` | 0 | `1`: a `COMPPEAK` line, the most of each work buffer a frame used. Slow; don't mix with `computetimers`. |
| `computesync` | 0 | `1`: a `COMPSYNC` line, passes timed on the CPU between `glFinish` calls, for phones whose `COMPTIME` reads 0 (Adreno 640). Much slower; turns off `computetimers` and `computepeaks`. |
| `computewhy` | 0 | `1`: a `COMPWHY` line, frames drawn or left out as identical, and what made each one draw. |
| `computedepth` | 0 | `1`: a `COMPDEPTH` line on `DepthBlend`'s work per pixel. Rebuilds `DepthBlend` with counters, so it runs slower. |

Fields of the `COMP*` lines are in `docs/code-notes.md`, "Debug log lines".

### Mali diagnostics

See `notes/research/compute-on-mali.md`. All but `computecheck` recompile at the next render.

| Switch | Default | What it does |
|---|---|---|
| `computecheck` | 0 | `N`: every Nth render waits for the GPU, reads back binning's buffers and logs a `COMPCHECK` line with counts of what is inconsistent. Slow. [more](debug-switches-details.md#computecheck) |
| `computebin` | 0 | `BinCombined` experiments. `1` only the first 32 invocations test for the coarse mask. `2` no shared mask or barrier. `3` is `2` with plain shifts instead of `bitfieldInsert`. |
| `computecalc` | 0 | `1` brings back the old atomic sorted offsets (Mali doubles the work total). `0` uses a running sum. |
| `computeflat` | 1 | `0` declares the `VariantWorkCount` counters as `uvec4`s again, the Mali control (the driver puts all counts in variant 0). |
| `computessbo` | 0 | `1`: `InterpXSpans` reads the setup indices from a storage buffer instead of a texture buffer. |

## SporkGL

SporkGL is a mode of the compute renderer (`notes/plans/archive/plan-sporkgl.md`). The GPU's rasteriser draws each polygon's hull and a fragment shader runs Compute's per-pixel code. The image must be the same as Compute's. Set these before the game starts.

| Switch | Default | What it does |
|---|---|---|
| `sporkgl` | setting | Overrides Video > Renderer. `0` Compute, `1` SporkGL, `2` check mode (both draw, `SPORKCHECK` and `SPORKDIFF` lines, slow), `3` every other render falls back to Compute, `4` the first program fails on purpose. [more](debug-switches-details.md#sporkgl) |
| `sporkbatch` | auto | Batches draws by program kind. Auto: Adreno only. `1` any GPU, `0` never. [more](debug-switches-details.md#sporkbatch) |
| `sporkrowbin` | 1 | A compute pass writes each row's passing x range, so fragments skip the bin tests. `0` runs the tests per fragment. [more](debug-switches-details.md#sporkrowbin) |

With SporkGL on, a `SPORK` line each second counts renders, fallbacks and their reasons, and CPU time per phase. A GPU that can't run it logs `SporkGL unavailable: <why>` and Compute draws. [more](debug-switches-details.md#spork-log-lines)

## Fused Compute pass

`computefuse` runs Rasterise's per-pixel code inside DepthBlend's walk, one pass per tile, so there is no tile memory and no work list (`notes/plans/archive/plan-compute-fused.md`). The image must be the same as Compute's. Set it before the game starts. Off while SporkGL is on.

| Switch | Default | What it does |
|---|---|---|
| `computefuse` | -1 | `-1` picks by GPU: on for Mali, Tegra and Adreno 800 and up. `0` Compute's passes. `1` fused. `2` check mode (`FUSECHECK` and `FUSEDIFF` lines, slow). Add `4` to cut a chunk every 128 polygons. [more](debug-switches-details.md#computefuse) |

A `FUSE` line each second (every build) counts fused renders and fallbacks. A `FUSEPROG` line logs each program build. [more](debug-switches-details.md#fuse-log-lines)

## JIT

| Switch | Default | What it does |
|---|---|---|
| `ldmfast` | 1 | ARM64 JIT with fastmem. Multi-register loads read guest memory through fastmem. `0` calls the slow path per word. Set at game start. [more](debug-switches-details.md#jit) |
| `ldmdirect` | 1 | A slow multi-register transfer inside one plain memory region is done straight in host memory. `0` for A/Bs. Read on every transfer, so it can change any time. [more](debug-switches-details.md#jit) |
| `jitdispatch` | 1 | ARM64 JIT. A block's exit jumps straight to the next block instead of going back to the `Execute` loop. `0` for A/Bs (`tools/jitverify --jitdispatch 0\|1`). Read at game start. [more](debug-switches-details.md#jit) |

## Frame interpolation

| Switch | Default | What it does |
|---|---|---|
| `halfcam` | setting | OpenGL and Compute, for 30 FPS games. `4` is the one to use: camera, characters and 3D models. `1` camera only, `2` adds sprites, `3` adds batch logging, `5` a per-pair trace. Set, it replaces the Smooth 30 FPS setting, so `0` forces it off. See [code-notes.md](code-notes.md#frame-interpolation-gpu3d_halfcamera-smooth-30-fps). |

The `Debug switches` line shows `halfcam` as `-1` when unset; the setting itself is on the `frame_pacing_smooth_30fps` config line.

## Desktop names

The desktop build takes most core switches as `--set Name=N`.

| Switch | Desktop |
|---|---|
| `heldworker` | `--set HeldTo2DThread=N` |
| `capspin` | `--set CaptureSpinUs=N` |
| `glpace` | `--set GLPace=N`, `--set GLPaceLog=1` |
| `vkpriority` | `--set VKPriority=1` |
| `adaptive3d` | `--set Adaptive3D=N` (forces N; no auto mode) |
| `gpu2d`, `gpu2dwide` | `--gpu2d N` (0, 1, 2 all, 3 all with the line, 4 check), `--gpu2d-wide` |
| `filter2d`, `filter2drows` | `--filter2d-mode N`, `--set Filter2DRows=N`, `--set Filter2DLogging=1` |
| `widedrops` | `--widedrops` |
| `widelook` | none; `--wide-look L,R,T,B` asks for a fixed band |
| `widepolys` | `--set WidePolys=1`; swi-harness `--wide-check W --wide-polys 1` |
| `widefield` | `--set WideField=N`, `--no-wide-field` [more](debug-switches-details.md#widefield) |
| `wideweather` | `--set WideWeather=N` [more](debug-switches-details.md#wideweather) |
| `gledgeskip` | `--set GLEdgeSkip=0` |
| `gledgemark` | `--set GLEdgeMark=N` |
| `gledgefast` | `--set GLEdgeFast=N` |
| `glclear` | `--set GLClearFast=N` |
| `glnodiscard` | `--set GLNoDiscard=N` (`0` off, `1` step 1 only) |
| `glbuforphan` | `--set GLBufOrphan=0` |
| `glseams` | `--set GLSeams=N`, or `--at F:GLSeams=N` mid-run |
| `gltexcache` | `--set GLTexCache=N`; `--at F:reset`, `--at F:state`, `--at F:GLTexCache=N` |
| `compclear` | `--set CompClear=N` |
| `comp1x` | `--set Comp1x=N` (`--linear` keeps it off) |
| `skipscreen` | `--set SkipScreen=N` (default 0, as the desktop draws every frame; `1` only runs the core's compare) |
| `compskiphidden` | `--set CompSkipHidden=N`, `--set CompShownHalves=N` [more](debug-switches-details.md#compskiphidden) |
| `computefuse` | `--set ComputeFuse=N` |
| `hash3dfull` | `--set Hash3DFullLogging=1` (needs `-DMELONADE_DEBUG_TOOLS`) |
| `ldmdirect` | `--ldmdirect` [more](debug-switches-details.md#jit) |
| none | `--set TexUpscale=N`, or `--at F:TexUpscale=N` mid-run. Compute and Vulkan above internal resolution 1x: 3D textures at 4 times their size, `0` off (default), `1` xBRZ, `2` xBRZ with the original cut-out edges. Turning it on builds a 64 MB table (about 50 ms, once per run), and each new picture costs about 80 ns per source texel (on a desktop PC). A texture stays at its own size when it has more than 131072 texels (512x256), while its picture is new again and again (past 4 in a row, each within 8 frames), or when the upscaled textures' room on the GPU is full (512 MB with Compute, a 64 MB image with Vulkan). |

## Adding or changing a switch

Keep this file a quick reference. When you add, rename or remove a switch, or change its default:

1. Give it one row in the table for its area: what it does, its values, how to check it. 3 short sentences at most.
2. Put anything longer under a heading with the switch's name in [debug-switches-details.md](debug-switches-details.md), and end the row with a "more" link to it.
3. Add its desktop flag to [Desktop names](#desktop-names), if it has one.
4. When a default changes, add a row to "When defaults changed" in the details file, with the date and what was measured.
5. Run `python tools/doccheck/switches.py`. It fails when a switch the code reads has no row, a row names a switch the code doesn't read, a cell is over 350 characters, or a "more" link has no heading.
