# Debug switch details

Long notes for the switches in [debug-switches.md](debug-switches.md): log fields, bit lists, edge cases and why a default was picked. One heading per switch. Read the quick reference first.

## hash3dfull

Compute and SporkGL. Logs `HASH3DF frame=<n> hash=<hex> size=<w>x<h>` per frame, the same hash as `HASH3D` over the 3D image at full resolution, numbered like `HASH3D`. It reads back the whole image into a ring of 3 buffers (12 MB each at 8x); a frame that finds the ring full logs `dropped=ringfull`. A ring that can't be allocated logs one `HASH3DF alloc_failed` line and stays off. Compare two runs by frame number and skip the `dropped=` lines.

## gltimers

`1`: a `GLTIME` line once a second with the GPU µs of each pass. `2` times them on the CPU between `glFinish` calls instead (slow, compare its `share=` list). `bad=` counts the sets dropped because a pass read over a second (the Adreno 640 can return a negative time, read as nearly 2^64, when the GPU is far behind).

Any non-zero value also turns on the frontend's `FRONTTIME` line (tag `melonade-debug`, once a second per surface, read at each game start). It needs `GL_EXT_disjoint_timer_query` with a counter of more than 0 bits, else it logs one `FRONTTIME: unavailable` line. Fields:

| Field | Meaning |
|---|---|
| surface size | the surface's size |
| `draws/s` | draws per second |
| `new/s` | draws of a frame that surface hadn't drawn yet |
| `samples` | timed draws |
| `pre_us`, `pre_max_us` | mean and max GPU µs of the pre-passes, added up; near 0 on a surface that draws the output another surface made in the same present |
| `draw_us`, `draw_max_us` | the screen draw to the end of the draw, before the swap (the swap's tile resolve isn't in it) |
| `busy` | samples dropped because their queries weren't done three draws later |
| `disjoint` | samples dropped because a disjoint event came |
| `bad` | samples dropped because a range read over a second (as GLTIME's) |
| `skipped/s` | repeats `skiprepeat` didn't draw |
| `unchanged/s` | new frames `skipscreen` didn't draw. `draws/s` plus `skipped/s` plus `unchanged/s` is every frame presented to the surface. |

After it comes a `PASSTIME` line with each pre-pass that ran in the same samples, in the order they first ran, and none when no pass ran: `PASSTIME: surface 1920x1080 SunMarchPrePassShader n=28 min_us=2100 med_us=2300 mean_us=5400 texels=72216; SunBlurHorizontalPrePassShader n=28 ...`. The names are the ones `EFFECTBUILD` logs, with the variant's defines behind a `+`. Fields:

| Field | Meaning |
|---|---|
| `n` | timed runs of the pass |
| `min_us`, `med_us`, `mean_us` | its lowest, median and mean GPU µs. When the GPU is full, a pass's time also counts other GPU work that ran in between (the emulator's), so go by the lowest and the median. |
| `texels` | the texels it drew, on average: its region's width times height, both regions of a filter's pass |

## capread

OpenGL and Compute (SporkGL too). A `CAPREAD` line once a second on the capture readback in `GetLine(0)`, for example `CAPREAD gl buf=0 copies=27 poll=0/0 map=12/40 copy=3800/4100 unmap=3/9`. Each part is the average per copy, then the longest, in µs.

| Field | Meaning |
|---|---|
| `gl`, `compute` | the renderer |
| `buf` | `1` with hardware buffers in use (`capbuf`), else `0` |
| `copies` | readbacks since the last line, `0` when no display capture used the 3D image |
| `poll` | the wait for the readback's fence. Hardware buffers always have one, and all of the wait is in here. The driver's have one only with Compute, and only for up to `capspin` µs. |
| `map` | mapping or locking the buffer. With the driver's buffers it also has the wait for the GPU that `poll` doesn't cover. |
| `copy` | the `memcpy` of 192 KB |
| `unmap` | unmapping or unlocking it |

`CAPWAIT` has the same times in ms per frame, only with Compute: `spin_ms_f` is `poll`, and `wait_ms_f` the other three together.

## widedrops

A `WIDEDROPS` line once a second on polygons dropped because polygon or vertex RAM was full, split into `native` (the DS would drop them too), `wing` (only the wide view kept them) and `nativefit` (the native view had room, so the wide view cost them; should stay 0 with `widepolys`), plus peak polygon and vertex RAM use. See `notes/plans/plan-widemelon.md`.

## logaserror

Debug, info and warning lines under the `melonade*` tags (the native and core lines, `OUTCAP`, `DEBANDFOLD`, `FRONTTIME` and the debug log's markers) go to logcat at ERROR priority, with the same tag and text, so the `threadtime` level letter is `E` instead of `D`, `I` or `W`. It exists for the Retroid Pocket Duo, whose user build's logd keeps only error lines and can't be changed without root. Read at each game or firmware start (native and Kotlin), before the launch's configuration dump and before the console is built, so lines before the first start keep their level.

## COMPFAIL

Every build. One of Compute's 33 programs that doesn't compile or link logs `COMPFAIL step=N of 33 ...: <driver message>`, and `COMPSHADER` counts them in `failed=`. SporkGL's programs don't count here: one that fails gives the `SporkGL unavailable` line and Compute draws. While one is missing the 3D isn't drawn: the 3D image and the low-res one a capture reads are cleared to transparent once, so the 3D is blank, and one `COMPFAIL ... the 3D isn't drawn` line is logged, rather than dispatching a program that isn't there.

## Shader checks

Debug builds, environment variables.

- `MELONADE_SHADER_DUMP=<dir>` writes every program's source as it goes to the driver, named by its defines, scale, tile size, opt mask, WideMelon width and margin, the Mali diagnostics' modes, `precisedepth` (`_p`), the polygon list size (`_n`) and `computedepth` (`_d`). Only Compute's 33 programs, not SporkGL's.
- `MELONADE_SHADER_BREAK=<name>` (a dump's name without its config, e.g. `shader_FinalPass`) makes that program fail to compile. With the start of its config (`shader_FinalPass_s8`) it breaks only batches whose dump names start so, to break a later batch, e.g. after `--at 150:scale=8`.

To check a shader change:

1. Dump both builds' sources at the same configs, for example `--scale 4`, `8` and `12` with `--set ComputeOpt=223`, `95` and `0`.
2. Diff the folders. That shows what each program's source gained.
3. Run `python tools/shadercheck/glslcheck.py <dir>...`. It runs every dump through the NDK's glslc as GLSL ES 3.20 (`GLSLC` if set, else the newest NDK under `ANDROID_HOME`, else `glslc` on the PATH). It fails any program that uses a compute built-in (`gl_GlobalInvocationID` and the like) before its `layout(local_size_*) in;` line. Mali-G715 rejects that and Nvidia accepts it, so the desktop alone won't show it. It ends with the check of the Vulkan shaders' headers (`build_shaders.py` in [code-notes.md](code-notes.md#tools)), and exits with 1 if anything failed.

To test the failure path, use the break hook. Expect `COMPFAIL` with the driver's message, `failed=1`, the not-drawn line, and a blank 3D layer.

## heldworker

Threaded 2D, OpenGL and Compute. A sum of bits, default `63` since 11-16 (`0` is the old path). Moves the drawing of held capture lines off the emulator thread onto the 2D thread.

| Bit | Needs | Effect |
|---|---|---|
| 1 | `bnohold` | queues engine B's part of each held line at its HBlank |
| 2 | `blitafterread` | queues the held lines at line 192, so they and display capture run on the 2D thread during lines 192-215. The emulator thread waits for them at line 215 or at anything that touches LCDC VRAM before then. Does nothing while `capreads` is on. |
| 4 | 2 | waits at the Blit after the line-215 render instead |
| 8 | 2 | doesn't wait at a POWCNT write or an LCDC read of a bank their capture doesn't write |
| 16 | 1 | hands the engine B parts over 16 lines at a time, so the 2D thread sleeps instead of spinning |
| 32 | 2 | backs off by itself for 120 frames when the emulator thread had to wait for the lines before the Blit in 2 of the last 8 frames (a game reading its own capture in VBlank, like Golden Sun Dark Dawn) |

The output must match `0` byte for byte (`hash2d`). `63` doesn't regress on the Fold, OnePlus or Pixel (PERF-NOTES "Held 2D lines on the 2D thread").

## glpace

OpenGL, default 1, `0` is the old path. OpenGL's version of Compute's `computepace 1`. A fence goes in after each Blit's compositor draws, and the next Blit holds the emulator thread (100 ms at most) while two frames are unfinished. A GPU that overruns then drops fps a little instead of the driver queue piling up delay until presented fps collapses (the OnePlus 7 Pro's GPU 2D shadow stall). While the GPU keeps up it never waits, and a frame that maps a capture readback has already waited for more.

Setting it logs a `GLPACE` line once a second: `waits`, `wait_ms`, `maxwait_ms`, `timeouts`, `stale` (fences over half a second old, dropped unsignaled) and `maxpending`.

The Vulkan renderer paces the same way. Its line is `VKPACE`, which also comes with `glpace 0`. Each `x_ms=total/longest` is time the emulator thread spent in one second:

| Field | What it waits for |
|---|---|
| `wait_ms`, `maxwait_ms` | the pacing itself |
| `begin_ms` | Vulkan's render before the last |
| `gldone_ms` | OpenGL to be done with the image that is drawn next (on Android the GPU waits for that instead) |
| `submit_ms`, `handoff_ms` | the submit, and the calls that pass the image to OpenGL and back |
| `readback_ms` | the picture a display capture reads |

`same` counts renders left out because nothing changed.

Kept on by default after the 11-17 A/B on all three phones (free while the GPU keeps up; see `PERF-NOTES.md`, "OpenGL render pacing").

## capbuf

With `-1`, the first OpenGL or Compute renderer of the app's process reads test pictures back, 3 through the driver's buffer and 9 through a hardware buffer. It logs `Capture readback: GL buffer 2300 us, hardware buffer 250 us (right picture), using the hardware buffer`: the shortest map, copy and unmap of each. Hardware buffers are used if all 9 pictures were right and they save at least 150 µs. `(wrong picture)` and `(no lock)` say why one was refused.

`1` skips that test, so on a device that fails it (the Shield TV) old parts of the picture can show in captures. Use it only for tests. The numbers and why are in [code-notes.md](code-notes.md#threaded-2d-gpu_threaded2dcpp).

When a hardware buffer can't be made, the log says `Capture readback: no hardware buffer, <call> failed` and the driver's buffers stay. `CAPREAD`'s `buf` tells which ones are in use.

## glpriority

The context is made when the app's process starts, so force-stop the app first; a pair typed in the app comes too late. The Duo's log drops the `GLPRIORITY` line, as it comes before `logaserror` is read.

It is for a GPU that is full: the frame then doesn't queue behind the presenter's draws, and `glpace` holds the emulator thread less. The price is a less smooth system UI, so it is off until it is measured with the Vulkan renderer.

## vkpriority

It uses `VK_EXT_global_priority`. Where the driver doesn't have it or refuses, the renderer runs with a normal queue, and the line says `got the default` with the driver's error code (`-7`: no extension, `-1000174001`: not permitted). `got high` means the driver accepted it: AMD's on Windows does although it doesn't list high priority for that queue. NVIDIA is never asked (`-7` too), as its Windows driver crashes instead of refusing.

It is for a GPU that is full: the 3D then waits less behind other programs' work, the system drawing the screens included. The game runs faster and shows fewer new frames. On the Duo at 8x, one run each, White 2 went from 47 to 52 emulated FPS and from 40 to 34 shown. `glpriority` does the same for the OpenGL half of the frame, and works on its own or with this one.

## computepace

Keeps the emulator from queueing 3D renders faster than the GPU finishes them (`GPU::ComputePace`).

- `0` off (the old behavior).
- `1` waits before a render (100 ms at most, sleeping in `glClientWaitSync`) until at most one earlier render is unfinished.
- `2` (the default in every build) skips the render instead while two or more are unfinished, and keeps the last 3D image. It waits like `1` when a display capture may read the render, when `halfcam` or Smooth 30 FPS is on and the game swaps every 2 or 3 frames (see `computeopt` 64), or when the last render is half a second old.

Setting it also logs a `COMPPACE` line once a second. `capspin` doesn't change this wait, which always sleeps.

## adaptive3d

OpenGL, Vulkan and Compute, a prototype (`notes/plans/plan-adaptive-3d.md`). Unset by default, so the Settings > Performance > Adaptive 3D (Experimental) setting decides. Set to any value (`0` included), it overrides the setting.

It draws one of every N 3D scenes that changed and keeps showing the last 3D image in between, while 2D, audio and the game stay at full speed. `2` or `3` force that divisor, during fast-forward too, for A/B runs.

`1` is auto:

- The divisor starts at 1.
- It goes up a step when 12 of the last 60 frames took the emulator thread over 16.7 ms. From 2 to 3 it needs two such windows in a row.
- It comes down a step after 600 frames in a row under 16.7 ms.
- At divisor 2 and 3, a frame counts as over when it took over 16.7 ms and it and the frame before average over 16.7 ms too.
- 2 over frames in the 30 after a step down put it back up and double that wait (up to 3600). A step down that lasts the wait resets it to 600.
- Auto only follows frames paced at normal speed (fps limited, not fast-forward, not the first frame after a pause). Other frames put it back to divisor 1 and start it over.

Setting it to 1-3 logs an `ADAPT3D` line once a second:

| Field | Meaning |
|---|---|
| `mode` | the mode in effect (the switch, else the setting) |
| `div` | the divisor in effect |
| `over` | paced frames whose work took over 16.7 ms, since the last line. Single frames at every divisor, not auto's pair rule, so `over=14` at `div=2` with no step up can be normal. |
| `maxwork_ms` | the longest paced frame's work since the last line |
| `ups`, `downs` | the auto mode's steps |
| `renders` | scenes drawn |
| `skipped` | scenes left out |
| `flushes` | a left-out scene drawn once the game missed its usual swap |
| `refused` | scenes that would have been left out but couldn't be: a capture, a forced render, the depth output wanted, and so on |
| `late` | frames whose pacing check found an earlier frame still unfinished on the GPU, a sign the GPU is behind. Needs `glpace` or `computepace` on (the defaults); stays 0 with them off. |
| `why` | the guards behind the refusals as `name:count` pairs (`-` when none), listed below |

`why` names: `line` not line 215 or a redraw; `targets`, `seams`, `needsdepth`, `sun` GL's new targets, seams toggle, missing depth and new sun shadows; `textures` new hidden, light, UI or focus textures; `depthwanted` the frontend wants depth; `keep` a color buffer kept for the Blit; `captured` the frame captured; `armed` the next capture is armed; `halfcam` HalfCamera busy; `old` the last render half a second old; `force` compute's forced render.

## dynres

OpenGL and Vulkan, a prototype (`notes/plans/plan-dynamic-res.md`). It lowers and raises the 3D internal resolution (the scale) between frames, between the setting's scale and its floor, half of it rounded up. The Settings > Performance > Dynamic resolution (Experimental) setting is hidden until the feature is finished, and it always reads as off. So it is off by default, and only this switch turns it on. Not on the desktop.

`0` is off. `1` is auto:

- It goes one step down the setting's scales (1 to 8, 12, 16) when 12 of the last 60 frames took the emulator thread over 16.7 ms.
- It goes one step up after 10 quiet blocks in a row. A block is 60 paced frames. A block with at most 2 frames over 16.7 ms is quiet; a block with 3 or more starts the count over at 0.
- A step up has the same 30-frame probe as adaptive 3D's auto mode. A failed probe doubles the wait (10, 20, 40, then 60 blocks at most). A step up that lasts its wait's length in blocks sets it back to 10.
- A step, up or down, and a reset start a new block and a new count.
- After each of auto's steps, a grace of 11 paced frames (the frame the new scale is applied in and the 10 after it) doesn't count toward the window, the probe or the blocks. A switch makes those frames slow (8x to 16x on a Pixel 8: 54-147 ms for the switch frame, then a few over 16.7 ms).

`2` flips between the setting's scale and the floor every 300 paced frames, to measure a switch.

Only frames paced at normal speed count; other frames leave the scale where it is. A change of the scale setting or of the renderer starts it over at the setting's scale. It is ignored, with one `DYNRES ignored` line, while adaptive 3D is on (setting or switch) or the renderer isn't OpenGL or Vulkan.

`1` and `2` log a `DYNRES` line once a second:

| Field | Meaning |
|---|---|
| `mode` | the mode in effect |
| `scale` | the scale in effect |
| `user` | the setting's scale |
| `floor` | the lowest scale |
| `over`, `maxwork_ms` | as on the `ADAPT3D` line. They include the grace frames, so a switch's cost shows there. |
| `downs`, `ups` | the auto mode's steps (0 in flip mode) |
| `switch_ms` | the longest scale change (the `updateRenderer` call that applied it) since the last line, 0 when none; Vulkan's happens in the frame's render instead and counts in `maxwork_ms` |

## widepolys

`notes/plans/archive/plan-widemelon-polylist.md`. Default 1 since 11-14; `0` is the code before it exactly. With the view wider than 256, the game sees the native view's polygon and vertex RAM counts and DISP3DCNT bit 13, and the scene is kept in a list twice the DS's size, half of it for polygons only the wings show. Latched at the next polygon RAM swap.

Savestates add a `GP3W` section only while it's on (old builds skip it; a state saved with a bank over 2048 shows one garbage frame there). Compute builds its programs for 4096 polygons on wide targets with it on (12-bit polygon indices in the work descriptors). A/B it with `widedrops=1`. Desktop: `--set WidePolys=1`; swi-harness: `--wide-check W --wide-polys 1`, `WIDEPOLYS=1` for `wide_check.sh`. See also `docs/code-notes.md`, "WideMelon polygon list and savestates".

## gledgemark

E1, default 1 since 11-15: edge marking (DISP3DCNT bit 5), which GL never drew before E1. The Video setting "Edge marking" (`video_edge_marking`, on by default, hidden for software) sets it at every renderer update; this switch overrides the setting.

- `0` no edge flags (and Compute's final pass leaves edge marking out too).
- `1` opaque fragments set the flag when a neighbor one DS pixel away is outside their polygon's outline.
- `2` every opaque fragment has the flag.

Depth-equal (decal) polygons are compared at their own depth: attr G also records whether the opaque draw was moved nearer by the depth-equal margin (`equaldepth`), and the edge pass adds that back.

Known gaps: a depth-writing translucent pixel keeps the depth bias bit of the opaque pixel under it; concave polygons (rare on the DS) over-flag along a reflex edge's extended line.

## gledgefast

E1 speedups, a sum of bits, default 2 since 11-15 (`0` for A/Bs). Exact against `0` on the desktop, the OnePlus 7 Pro and the Pixel 8.

- `1`: the edge pass discards unflagged pixels early and is scissored to the opaque polygons' box. No gain on Adreno or Mali (11-15), so it's off.
- `2` (with `gledgemark=1`): polygons with up to 4 edges get them as flat varyings instead of texel fetches. OnePlus opaque pass -11%, Pixel 8 neutral at 8x and -9% at 16x. If its programs don't build, it logs once and uses the texture for the renderer's life.
- `4` makes those programs fail on purpose, to test that fallback.

Caveat: GLSL ES doesn't promise the same float results in two programs, so `2` against `0` could differ by a stray pixel on some driver. None seen so far.

## glnodiscard

R1, a sum of bits, default 3 since 11-13 (`0` draws as before).

- `1` draws opaque polygons that can't discard a fragment with a program built without `discard`, so the GPU can test depth early (alpha 31, not a shadow or mask, and untextured, decal, or a palette texture without a transparent color 0).
- `2` adds textures that need a scan (direct, 4x4, palettes with color 0 transparent but unused), cached until texture VRAM under them changes.
- `4` drops that cache every frame: `7` against `3` must hash the same.

Any nonzero value turns step 1 on, so `2` acts as `3`. Z-buffer frames only. With `scenestats=1` the `GLOPAQUE` line counts the polygons, extra draws and program switches.

## glseams

Floor seams (`notes/plans/plan-gl-floor-seams.md`), a sum of bits, default 0 (`0` draws as before). Closes the thin dark cracks GL leaves at T-junctions, as in Pokemon Platinum, Diamond and SoulSilver floors.

- `1` keeps the hi-res vertex positions' fraction at scales above 1x instead of truncating them to whole target pixels.
- `2` gives opaque polygons (not lines, translucent, wireframe, depth-equal, shadow or shadow mask polygons) a skirt a target pixel wide, half a DS pixel at 1x, with depth, color and texcoords extrapolated from each polygon's planes. It is drawn after the opaque pass and only over the clear plane (by stencil), to copy the DS's inclusive edges. With `2`, no pixel a polygon drew changes.

The app's "Fix floor seams" setting (Display → Accuracy, OpenGL and Vulkan only) sets `3` or `0`, also mid-game. When the switch is set, it overrides the setting for the whole game.

## gltexcache

T2 (`notes/plans/archive/plan-t2-texcache.md`), a sum of bits, default 449 since 11-14. `0` draws as before and makes no GL objects; `1`, the default from 11-13, is the A/B baseline. Textures are decoded once on the CPU into a 16 MB texel heap, kept until texture VRAM under them changes, and the render programs read that instead of decoding VRAM per fragment.

| Bit | Effect |
|---|---|
| 2 | decodes every used texture again every frame (check) |
| 4 | a tiny budget and heap, so both paths mix |
| 8 | no budget and no volatile rule |
| 16 | step 1: one program with both paths (`17` against `1`) |
| 32 | makes step 2's twin programs fail, to test the fallback |
| 64 | step 3: branchless wrap |
| 128 | step 4: a color plane for palette textures, re-resolved when their palette changes |
| 256 | with 128: builds the cache-only programs without the record path |

`193` against `65`, or `129` against `1`, is exact with animated palettes too. `gltexprobe` wins while it's nonzero. Any change of the value starts the heap over.

With `scenestats=1`, a `GLTEXCACHE` line once a second: the share the heap served (`cover`, `cover_area`), how (`hit`, `kept`, `decoded`, `redecoded`), why the rest fell back (`range`, `palette`, `volatile`, `budget`, `full`), step 2's twins and extra draws (`s2_*`), step 4's color plane (`color*`, `pal_*`, `resolves`), plus heap use and CPU µs. Field comments are above `GLTexCacheStats` in `melonDS-android-lib/src/GPU3D_GLStats.h`.

## comp1x

K2c, default 1 since 11-11 (`0` draws as before). A screen with nothing the scale adds (no 3D, no wings, no hi-res capture lines) is composited at 1x and shown nearest-upscaled.

It runs only with the "None" filter, no deband and no Lua tilt-shift, bloom or vignette on every surface, and not with GPU 2D lines. With filtered 2D such a screen is drawn at the filter map's scale instead.

- `1` in a wide view only, where it's pixel-exact.
- `2` the 256 view too, whose mediump full draw rounds differently on fp16 GPUs (the RTX 5090 too), so the image changes there.
- `3` checks against a 1x draw every 30 frames (`COMP1X mismatch` lines).

With `scenestats` or `gltimers` on, a `COMP1X` line once a second counts the frames at 1x and why the others weren't.

## debandfold

Frontend (`notes/plans/archive/plan-deband-outcap.md` part A), default 1 since 11-15 (`0` is the old deband pre-pass). Debands inside the Sharp or Linear screen shader instead of a pre-pass over every frame texel, while no Lua effect's pass runs and the screens draw fewer pixels than the frame has texels. With such passes, only the bottom screen's draw debands in its shader, when the surface folds without them too and the draw covers fewer pixels than the pass would draw texels for it; `DEBANDFOLD` then says `pre-pass, the bottom screen in the screen shader`, and the `texels` of `DebandPrePassShader` in `PASSTIME` get fewer. Read by the Kotlin renderer at each game start, so it's not in the perf log's active switches. The `DEBANDFOLD` logcat line says which path each surface uses whenever that changes.

## skiprepeat

Frontend (F1 in `notes/plans/plan-retroid-perf.md`), default 1 since 12-08 (Duo Compute 4x title: GPU ms/frame -11%, fps +12%). `0` for A/Bs draws every frame presented, as before, when `skipscreen` is `0` too.

On, it doesn't draw or swap a surface when the frame presented is the one it last drew and nothing it draws changed, so SurfaceFlinger keeps showing that buffer. Anything else draws: a new frame (see `skipscreen`), an invalid frame, a new or resized surface or view, a failed swap, a settings, layout or screen-area change, the WideMelon camera's window moving, a Lua tilt-shift, bloom, depth of field, shading or sun change, a background loading or being placed, and the first frame of each game.

Read by the Kotlin renderer at each game start, so it's not in the perf log's active switches. The perf log's display samples don't change: a skipped draw is a sample with `new_frame` 0 like any repeat, and its `render_ms` is the shorter CPU time. A render where every surface skipped stays out of the mean that sets how long the presenter waits for a new frame. With `gltimers` on, `FRONTTIME`'s `skipped/s` counts them. Check it with `screencap -d` of both displays (`shotdiff.py`), as for any frontend change.

## skipscreen

Core and frontend, default 1. With two displays, the bottom screen's surface was drawn 60 times a second though its picture rarely changes.

The compositor (`GLCompositor::PictureId`, OpenGL, Compute and Vulkan) gives each screen of a frame a picture id. The same id means the same pixels, 0 means unknown. A screen keeps its id only when it has no 3D, hi-res capture, held wings or GPU 2D shadow lines, and its lines, control words and every setting that shapes the output equal those of a kept copy. A screen that changes on every frame is copied on every 8th frame only, so a skip can start up to 8 frames after it stops changing. Software, GBA and one-screen frames have no ids.

`DSRenderer` (`DrawnPictures`) skips a new frame when all screens the surface shows have the ids of its last draw. The frame's size, its `comp1x` fields and the background must be the same too. Lua drawings on a shown screen or any Lua effect, now or in the last draw, force a draw, and so does everything `skiprepeat` lists. A moving WideMelon camera window forces a draw of every surface.

- `0`: no compare in the core, no skip in the app.
- `2`: a check. It draws where `1` would skip, reads the surface back before the swap and compares it with the last draw that `1` would make too. A `SKIPSCREENCHECK` line (tag `melonade-debug`) comes once a second per surface: its size, `draws`, `compared` draws, `different` ones and `max_pixels`, the most pixels that differed in one draw. Both must be 0. It's slow, as every draw is read back.

Read at each game start by both sides. With `gltimers` or `scenestats` on, a `SKIPSCREEN` line (tag `melonade`) comes once a second: `frames`, `sametop` and `samebottom` (frames where that screen kept its id), and `cpu_us` and `cpu_max_us`, the mean and longest CPU time of the compare and copy per frame. `FRONTTIME`'s `unchanged/s` counts the skipped draws.

## outcap

K4 (`notes/plans/archive/plan-k4-output-cap.md`), a sum of bits, default 1 (`0` keeps the output at the internal scale). Caps the compositor's output at the scale the screens are shown at.

- While deband is on, the cap also takes scales that don't divide the internal one (8x gives 6x for a need of 6).
- With deband off it stays at a whole fraction (8x stays 8x for a 6x screen), since the smaller frame only pays for itself through deband's cost.
- NVIDIA Tegra GPUs stay on whole ratios even when deband is on (`whole (Tegra)`), unless bit `2` forces fractional ratios.
- Bit `2` (`outcap=3`) always takes those scales, bit `4` (`outcap=5`) never does; `2` wins.

The need is the largest `ceil(screen size / native size)` over the screens of every surface, applied once it holds for 30 frames. A need of 0 (unknown, as on desktop) is no cap. `outcapneed=N` overrides it (1-16).

`outcap3d` sets how an output pixel is made from the 3D pixels under it: `0` the exact supersample, `1` and `2` cheaper and inexact, `3` (the default) exact at edges and blends that can clamp, off only by a color average's rounding elsewhere. With `outcap3d` 1 or 2 the 3D is off by more where a 2D layer blends additively over textured 3D (3D on bottom with EVA + EVB above 16), because the blend clamps. Hi-res capture follows the same mode.

`OUTCAP` lines are logged only on a change: each surface's need and the max sent (`melonade-debug`, `DSRenderer`, `FrameRenderCoordinator`), the need pending and accepted after the 30 frames (`melonade-debug`), and the output scale with why it isn't capped (`melonade`, `GLCompositor::LogOutputCap`).

## computewarm

Default 1. At the first frame after the targets are set up, writes every byte of the new work buffers once on the GPU, so the driver commits their memory under the black screen and not at a game's first heavy render. A grow writes the grown buffers the same way. Every build queues it ahead of the render; debug builds also wait for it and log a `COMPWARM` line with its ms and bytes, and `COMPGROW`'s touch. `0` leaves it out.

Whatever it is set to, debug builds log a `COMPSLOW` line (20 a run at most) for a 3D render over 30 ms, with its CPU time by phase and how many programs it was the first to dispatch (`GPU::ComputeWarm`).

Related: `computegrow` grows the tile memory and X span buffers from 6 of 16 layers and a 16th of the spans, a quarter over what a frame asked; each grow logs `COMPGROW` with the ms the allocation calls took. `computerooms` keys its sizes by cart game code and header CRC, scale, width, tile size and layout, keeps 512 entries at most (least recently used dropped), and writes when a buffer grows; debug builds log `COMPROOMS` with the key, whether it was found, the rooms and the ms of their allocation. `shadercache` keys a configuration by scale, WideMelon width and `computeopt` layout; debug builds log `COMPSHADER` per batch with hits, misses, rejected binaries, ms and bytes loaded and saved.

## computeopt

Which of the changes that cut GPU work without changing a pixel are on, as a sum of bits, for A/B runs and to find the one behind a wrong pixel (`GPU::ComputeOpt`).

Useful values: 223 is the default (every build), all but 32 and 256. 95 is the default with the tile memory's old three buffers. 479 is the default with one tile buffer. 255 and 511 are 223 and 479 with 32 on. 0 is the renderer as it was.

Turning any of 1 to 8 or 128 off, or 256 on where one buffer fits, costs a second shader compile at the first frame. Debug builds log a `COMPTILES` line with the buffer count (3, 2 or 1) whenever the targets are built.

| Bit | Effect |
|---|---|
| 1 | `Rasterise` skips the perspective divide on linear spans with z-buffering |
| 2 | `Rasterise` reads only the polygon and span words the coverage test needs until a pixel is covered |
| 4 | `DepthBlend` stores the second layer only where the final pass reads it (its color with anti-aliasing, its depth and attributes with fog as well) |
| 8 | `Rasterise` drops a dead branch and a multiply by 1/16 |
| 16 | a frame with the same polygons is no longer drawn again just because texture or palette VRAM was written, only when that changed a cached texture or the clear bitmap |
| 32 | a frame isn't drawn again either when the game swapped buffers but sent exactly the scene of the swap before, with the same registers (compared value by value, `COMPWHY`'s `swapsaved`). Off by default: it costs frame-time spikes. |
| 64 | with `halfcam` or Smooth 30 FPS on, `computepace` 2 can skip a render as it does without them, except around an in-between frame and while the game swaps every 2 or 3 frames (off: it always waits, as before) |
| 128 | `Rasterise` stores a pixel's edge flags and coverage in the free bits of its color, so the tile memory is two buffers of 4 bytes a pixel and not three |
| 256 | (needs 128; off by default, it measured no faster) the two buffers are one, with color and depth side by side. Where that is bigger than `GL_MAX_SHADER_STORAGE_BLOCK_SIZE` at a scale it stays two. |

`computetile` also costs a second shader compile at the first frame. A size that can't work for a target falls back to the default with one log line.

## computecheck

Mali diagnostics. Every Nth render with polygons waits for the GPU, reads back binning's buffers, the `WorkDescs` and the X spans, and the setup indices through the texture buffer (a small extra program). It logs a `COMPCHECK` line with counts of what is inconsistent:

- work total against the CPU bound and the mask bits
- work tiles off screen, past the polygon count or outside the polygon's box
- masks against `WorkDescs`, and the sorted list
- X spans outside their polygon
- texture buffer texels against the CPU's
- `countmismatch`: one for each of `maskbits`, `realsum` and `offsetsum` that isn't the written total

Then up to 3 lines of cases for each count over 0. Slow on the frames it checks. `0` is off (default); a value that isn't a number over 0 is 1 (`GPU::ComputeCheck`, `ComputeRenderer::RunCheck`). Every Compute start also logs one `COMPGL` line with the GL vendor, renderer, versions and `GL_MAX_TEXTURE_BUFFER_SIZE`.

## sporkgl

Unset follows Video > Renderer ("SporkGL (Experimental)" is `1`, Compute `0`). Set, it overrides the setting while the compute renderer runs, also after a mid-game change of the setting.

- `0` Compute.
- `1` SporkGL.
- `2` check mode: both draw every render, and a compare logs `SPORKCHECK` once a second (renders compared, mismatched renders, mismatches per word, the first mismatching pixel) and a `SPORKDIFF` line for each of the first 8 mismatching pixels of a render. It waits for the GPU, so it is slow. The image on screen, and `hash3dfull`'s hash, are Compute's.
- `3` SporkGL with every other render falling back to Compute.
- `4` SporkGL whose first program fails on purpose, to test the session fallback.

## sporkbatch

`notes/plans/archive/plan-spork-hull.md` candidate 1. Unset batches SporkGL's draws on Adreno only (`GL_RENDERER` contains "Adreno"); `1` batches on any GPU, `0` never, for A/Bs.

Why: at the White 2 title, GPU cycles per frame batched against not are 0.70, 0.74 and 0.37 on the Adreno 640, 722 and 840; the Mali-G715 gains nothing (fragment active +4%).

Batched, a draw takes each run of polygons of one program kind: each distinct texture and sampler pair in the draw gets a texture unit of its own, units 3 to 10, and a new draw starts when the kind changes or the 8 units run out. Not batched, a draw takes each run of one variant. The same polygons, triangles and order, so the image is the same (`sporkgl=2` with `sporkbatch=1`, and `hash3dfull`). Batched programs have their own source, so the shader cache keeps both.

The `SPORK` line's `batch` field gives the path used and why:

| Value | Meaning |
|---|---|
| `1:gpu`, `0:gpu` | picked by the GPU |
| `1:switch`, `0:switch` | picked by the switch |
| `0:fallback` | batching was picked by the GPU but its programs didn't build, so SporkGL draws per variant after one Warn line. With `sporkbatch=1` that failure turns SporkGL off instead. |
| `-` | before SporkGL's programs are first built |

`rdraws` counts the real draws.

## sporkrowbin

`notes/plans/archive/plan-spork-hull.md` candidate 2. Unset or `1` reads the bin test per row on every GPU; `0` runs the test per fragment, for A/Bs.

On, a compute pass after InterpSpans writes, for each X span row, the x range where both of the fragment's bin tests (coarse and fine tile) pass. The fragment shader reads that one word instead of running the tests (two `BinPolygon` calls and up to 8 span loads per covered fragment).

Why, at the White 2 title:

| Device | Result, on against off |
|---|---|
| Retroid Pocket Duo (Adreno 722) | GPU cycles per frame 0.934 and 0.907; ship build: GPU cycles per frame 0.927, energy per frame 0.960, emulator thread ms per frame 1.015 |
| OnePlus 7 Pro (Adreno 640) | GPU cycles per frame 0.936, fps 48.9 to 52.1 |
| Pixel 8 (Mali-G715, SporkGL 8x) | title fps 48.5 to 55.9 (1.152), fragment-queue cycles per frame 0.835, emulator thread 0.937, energy per render 0.877; overworld fps 1.121, fragment cycles 0.863; memory equal (`rowbins` 852 KB) |
| Adreno 840 | not measured |

Same image (`sporkgl=2` and `hash3dfull` on the 722, the 640 and the Mali-G715; the host proof is `tools/rowbincheck`).

The `SPORK` line's `rowbin` field gives the path and why:

| Value | Meaning |
|---|---|
| `1:default` | the switch unset |
| `1:switch`, `0:switch` | picked by the switch |
| `0:limit` | a texel per X span could pass `GL_MAX_TEXTURE_BUFFER_SIZE`; one Warn line |
| `0:fallback` | the pass didn't build with the switch unset; one Warn line. With `sporkrowbin=1` that failure turns SporkGL off instead. |
| `-` | before SporkGL's programs are first built |

As with batching, on a driver where the pass doesn't build, each new shader batch (a resize, for example) tries again and logs the Warn line again. `SPORKMEM`'s `rowbins` gives the buffer's bytes. With `computesync` or `computetimers` the pass is timed as `bin` when SporkGL draws the render; in check mode (`sporkgl=2`) it runs without a timer of its own.

## SPORK log lines

### `SPORK`

SporkGL on (by the setting or a nonzero value) logs a `SPORK` line once a second: `renders` drawn by SporkGL, `fallback` drawn by Compute, and by reason:

| Reason | Meaning |
|---|---|
| `unavailable` | no programs or targets |
| `clearbitmap` | DISP3DCNT bit 14 |
| `tiles` | Compute's binning would cut the render at its work tile limit |
| `bin` | `computebin` 2 or 3, or a tile size whose binning SporkGL doesn't copy |
| `check` | `computecheck` is on |
| `forced` | `sporkgl=3` |

`draws` and `rdraws` are the draw calls and the draw calls per render.

The CPU fields are debug builds only, in ms of the emulator thread per render SporkGL drew in that second (steady clock, a few reads per render). A render that returns before it is drawn is not counted in them, nor in `renders`.

| Field | Meaning |
|---|---|
| `setupms` | `RenderFrame` before the hulls, without `pacems`: the setup loop, and before it the texture cache, the frame checks and the clear bitmap |
| `hullms` | the hulls (`SetSporkGeometry` for every polygon, in a loop after the setup loop) |
| `upms` | the vertex, index and variant table uploads |
| `drawms` | the rest of `DrawSpork` (GL state, the clears, the draw loop's GL calls) |
| `pacems` | the `computepace` wait before the render |
| `capms` | `GetLine`'s wait for the capture readback after it (the `capspin` poll and the map) |
| `renderms` | all of `RenderFrame` (with the hulls, the draws and `pacems`, not `capms`); in check mode Compute's passes too |
| `rverts` | the hull corners per render (each polygon's corners, at most 14, drawn as indexed `GL_TRIANGLES`, 3 indices per triangle) |

`renderms` minus the other fields but `capms` is the rest after the hulls: the span and polygon uploads, InterpSpans' and the final pass's GL calls, the fence.

### Memory and `SPORKMEM`

Compute's work buffers (tile memory, final tile memory, bin results, work descriptions) stay at 4 bytes in SporkGL mode until a fallback needs them. On the `SPORK` line, `work` is 1 while they have their storage, `allocs` counts the renders that allocated them in that second, and `allocms` is the CPU time those allocations took.

A `SPORKMEM` line gives the bytes: once at the first SporkGL render after the targets change (`why=targets`, `ms=-1`), and at each allocation (`why=alloc`, `ms` its CPU time). `spork` is SporkGL's targets plus the most its vertex and index buffers can hold (they get the size each render uses) plus `rowbins` (the `sporkrowbin` ranges, 4 bytes per X span of room, 0 with that path off). `compute` is Compute's work buffers, then each buffer, `worktiles`, `layers` and `allocated` (whether they have their storage now).

A failed allocation skips those frames and is tried again after 16 renders that need Compute's passes, then 32, doubling up to 512. This wait is separate from the wait after a failed grow.

### `SporkGL unavailable`

A GPU without `GL_EXT_shader_framebuffer_fetch` or with no fragment storage block, a program that doesn't build, an incomplete framebuffer, or targets that can't be made: one `SporkGL unavailable: <why>. Drawing with Compute` line (release builds too), then Compute until `GPU::SporkGL` goes to 0 (the setting goes to Compute, or the renderer is made again). The `COMPGL` line shows `fetch=` and `maxfragssbo=`.

## computefuse

Unset (`-1`, the default) decides by GPU from `GL_RENDERER`: fused on any Mali, on Tegra, and on Adreno 800 and up (the model number after "Adreno", so "Adreno (TM) 840" is on). Compute's passes on Adreno 7xx and older, other GPUs (PowerVR, Xclipse, desktop GPUs) and unknown ones. The `COMPGL` line has `fuseauto=0|1`, what unset does on this GPU.

Set, it overrides:

- `0` Compute's passes.
- `1` fused.
- `2` check mode: Compute draws as before, then `FuseBin` and the fused pass run again into a copy of `ResultValue` (24 bytes a pixel, made at the first check). A compare logs `FUSECHECK` once a second (renders compared, mismatched renders, mismatches per word, the first mismatching pixel) and a `FUSEDIFF` line for each of the first 8 mismatching pixels of a render (`fused=` and `compute=` are the six words, `chunks=` the render's chunks). It waits for the GPU, so it is slow. The image on screen, and `hash3dfull`'s hash, are Compute's.
- Add `4` (`5`, `6`) to cut a chunk every 128 polygons, which tests the chunk state carry on any GPU. `3` and `7` are check mode too.

In check mode `FUSECHECK` also has `cut` (renders whose Compute binning wanted more work tiles than its limit, read back from the GPU, so Compute dropped polygons) and `cutmismatched` (those of them that mismatched: expected, as the fused pass draws every polygon; not in `mismatched`, no `FUSEDIFF`).

Texture units: each texture and sampler pair of a render gets a unit, in polygon order, up to min(32, `GL_MAX_COMPUTE_TEXTURE_IMAGE_UNITS`) (16 on the Adreno 722). When they run out, a new chunk (one more dispatch) starts; a later chunk reloads the six words and a 4-byte state word a pixel (made at the first render with two chunks).

Exactness: `computefuse=2` and `6` with 0 mismatches, and `hash3dfull=1` runs of `computefuse=0` and `1` equal frame by frame. The desktop's `hash3dfull` (`--set Hash3DFullLogging=1`) needs a build with `-DMELONADE_DEBUG_TOOLS`.

## FUSE log lines

### `FUSE`

Once a second, every build.

| Field | Meaning |
|---|---|
| `renders` | drawn fused (checked, in mode 2) |
| `overbound` | of them, past Compute's work tile bound (the polygons' tile bound over the work tile limit, where Compute's binning may drop polygons; `FuseBin` draws them all) |
| `fallback` | drawn by Compute's passes, split by the reasons below |
| `clearbitmap` | DISP3DCNT bit 14 |
| `chunks` | more than 8 chunks by units; the `+4` cuts don't count; such a render starts no build |
| `debug` | `computecheck` or `computedepth` on |
| `unavailable` | a program didn't build |
| `building` | a render that would draw fused, but its variant's programs are still building on the worker thread (see `FUSEPROG`), or a render without polygons whose programs aren't built. Check mode skips these renders. |
| `rchunks`, `maxchunks` | chunks per fused render, mean and most |
| `pairs` | the most texture and sampler pairs in a render |
| `units` | texture units |
| `kinds` | a bit for each program kind drawn (`SporkKindOf`'s numbers: 0 untextured, 1-2 untextured toon/highlight, 3 decal, 4 modulate, 5-6 textured toon/highlight, 7 shadow mask) |
| `tilemem` | tile memory bytes |

In mode 1 the tile memory keeps a 4-byte placeholder (so a fallback render never binds a buffer without storage) until a fallback render grows it (a `COMPGROW` line). When a job finishes (built or loaded from the cache) it goes back to the placeholder (`tilemem=0`); a later job for another variant can grow it again through its fallback renders. The renderer's stop logs the last partial second.

### `FUSEPROG`

`FUSEPROG <program> ok=0|1 ms= cached=0|1 bg=0|1`: each program built or loaded (`FuseBin` and the `FusedTile` variants Z/W, toon/highlight), through the compute program cache (`shadercache`, `cacheDir/compute_programs.bin`). `cached=1` loaded the driver's binary at once.

They are built on demand. A render that would draw fused (or check) needs `FuseBin` and the `FusedTile` variant for its depth mode and DISP3DCNT bit 1, and a job builds the ones of those two that aren't ready yet. A variant no render needs is never built, so most games build `FuseBin` and one or two `FusedTile` variants (White 2's title uses Z and W). A render without polygons never starts a build. Only one job runs at a time: a render that needs another variant meanwhile is drawn by Compute (`building`), and a render after the job is done starts that variant's job. A resize, `computefuse` 0 or deleting the renderer drops them all. A dropped job's worker can't be stopped, so no other worker starts until it ends, not even in the next game. A job made meanwhile loads its cached programs at once and draws with them if none is missing; otherwise it waits (`building`) and then builds the rest.

On Android the programs the cache doesn't have build on a worker thread (`FuseBuild`) with its own GL context, so the emulator thread doesn't wait (a cold `FusedTile` on the Shield takes ~27 s). Compute's passes draw meanwhile (`building` on the `FUSE` line) and the lines are logged when the job is done. `bg=1`: built on the worker, `ms` its build time. The desktop builds them on the emulator thread (`bg=0`), and so does Android after `FUSE no worker context (<step>, EGL 0x<error>), building on the emulator thread`.

Each background job also logs `FUSEREADY variant=Z_toon|Z_highlight|W_toon|W_highlight ms= renders= bg=`: the variant, ms from the job's start (a wait for a dropped job's worker included) to the render that picked it up, and the renders not drawn fused while the job was open (any reason; in mode 2 the renders not checked).

One that fails logs `FUSE unavailable: <program> didn't build: <driver message>. Drawing with Compute` and Compute draws until `computefuse` goes to 0. `MELONADE_SHADER_BREAK=shader_BinCombined_FuseBin` tests that path.

## widefield

Default 0 (the game's gate). The field edge carry ([mods-details.md](mods-details.md#field-edge-carry)). In a wide view on OpenGL and Compute, the wings of flagged rows repeat the screen's last two columns on that side as shown; the CPU 2D line flags them in control word bits 19 (left) and 20 (right).

- `0` follows the app's gate (a known Pokemon cart's overworld, the top screen wider than 256).
- `1` applies PokeDaisy's rule on every frame with no game gate: unit A on the top screen, a text BG1-3 over BG0, shown, not a fog layer, its own edge pixel seen through the windows and black, or the BG at both edges.
- `2` flags every line of both screens, to test the carry alone.
- `3` is off.
- Add `4` for a readback check: a `WIDEFIELD check pixels=N mismatches=N` line per carried frame and a `WIDEFIELD` line every 60 frames with the carried frames and rows. The phone exactness check is `5` or `6` with 0 mismatches.

## wideweather

Unset by default (the game's gate). White 2's rain and snow in the wings ([mods-details.md](mods-details.md#weather-in-the-wings)). Unset or `-1` follows the app's gate: White 2 (USA / Europe, rev 0), the field shown with no menu screen and no battle, its weather u16 not 0, the top screen and the renderer's output wider than 256, OpenGL or Compute. `0` is off. `1` drops the weather check, so the layer is drawn on any field map (on a clear map the frames match `0` byte for byte).

## gltrans

T1, a sum of bits, default 3 (`0` draws as before).

- `1` skips pass 3's opaque redraw of need-opaque polygons after the clear0 pass.
- `2` skips need-opaque draws their texture can't pass (a CPU scan).
- `4` (T1c) drops the clear0 pass when the clear alpha is 0 and the GPU has `GL_EXT_shader_framebuffer_fetch`. Without the extension (desktop, maybe Mali) `4` changes nothing.

A/B it as `3` against `7`. With `scenestats=1` the `GLTRANS` line's `fetch_frames` counts the frames drawn that way.

## gltexprobe

A measurement probe for T2 that renders wrong on purpose, default 0. It bounds how much GPU time a decoded texture cache could save.

- `1` the texture lookup is one `texelFetch` from the palette texture, alpha 1.
- `2` a constant with no fetch.
- `3` is `1` after the old wrap.
- `4` the wrap plus two dependent fetches like T2's.

Never for `hash3d` or image checks.

## compskiphidden

Skips compositing DS halves that no active display surface shows (`GPU::CompShownHalves`, reported by the frontend). Both halves are still drawn for check modes, held-wing copies, rewind captures and screenshots.

## JIT

- `ldmfast` (ARM64 JIT with fast memory): multi-register loads (`LDM`, Thumb `POP` and `LDMIA`) read guest memory straight through fastmem like single loads, instead of calling `SlowBlockTransfer9/7` per word. A load that faults is patched to the old slow call. Cycles don't change. Set at game start; changing it later throws the compiled blocks away. User-mode `LDM ^` always takes the slow path. No effect on x64.
- `ldmdirect`: a slow multi-register transfer whose words all fall in one plain region (ITCM, DTCM, main RAM for the ARM9; main RAM or ARM7 WRAM, DS only, for the ARM7) is done straight in host memory instead of a full bus access per word. Same values, invalidation and cycles, so the image should hash the same.
- `jitdispatch`: a block's exit finds the next block and jumps to it in generated code (`Compiler::Gen_DispatchStubs`) instead of returning to the `Execute` loop. It falls back to the loop for IRQs, halts, idle loops, the frame's target or a missing block. Same checks in the same order, so emulation should be identical. No effect on x64.

## When defaults changed

The experiment codes are the ones in `notes/plans/archive/plan-gpu-discovery.md` and the other plans.

| Switch | Experiment | Default since | Measured |
|---|---|---|---|
| `filter2drows` | K3 | 1 since 11-11 | |
| `comp1x` | K2c | 1 since 11-11 | |
| `compclear` | K2a | still 0 | |
| `gltrans` | T1 | 3 | |
| `gledgeskip` | E2 | 1 since 11-12 | |
| `glclear` | D1 | 3 since 11-12 | `gltimers=1`'s `clear` part shows the cost |
| `glnodiscard` | R1 | 3 since 11-13 | |
| `gltexcache` | T2 | 449 since 11-14 (1 from 11-13) | |
| `widepolys` | | 1 since 11-14 | |
| `gledgemark`, `gledgefast` | E1 | 1 and 2 since 11-15 | see their sections |
| `debandfold` | part A | 1 since 11-15 | |
| `outcap` | K4 | 1 | |
| `bnohold`, `blitafterread`, `heldworker` | | 1, 1, 63 since 11-16 | |
| `jitdispatch` | | 1 since 11-16 | about 1% fewer cycles, frame pacing unchanged |
| `glpace` | | 1 since 11-17 | free while the GPU keeps up |
| `skiprepeat` | F1 | 1 since 12-08 | Duo Compute 4x title: GPU ms/frame -11%, fps +12% |
| `glbuforphan` | | 1 since 12-09 | Shield TV 8x single-screen overworld: 53.5 to 59.6 fps |
| `skipscreen` | | 1 since 12-25 | Duo OpenGL 6x White 2 title: 57.3 to 60.1 fps, 1% low 39.2 to 60.0; the compare costs 0.11 to 0.15 ms a frame |
