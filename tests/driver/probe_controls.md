# Diagnostic controller comparison

Run from the checkout root with a previously built private headless program and
the owner's extracted title directories. The optional archive folder must hold
`dt00`, `dt01`, `ls` and `resource`. Other files there are excluded from the mount.
The default build folder is `private/full`. Pass `--build private/other` to use
another local build that records its full source revision.

```text
python tests/driver/test_probe_controls.py -v
python tests/driver/probe_controls.py --game "<extracted update folder>" --probe-base-files "<partial archive folder>"
python tests/driver/probe_controls.py --game "<extracted update folder>" --probe-base-files "<partial archive folder>" --quick
python tests/driver/probe_controls.py --review private/controls-<run>
```

Use `--quick` for an exploratory change to the input path. This runs one idle
process and one with taps. Both start at frame zero. Memory hashing starts
one frame before the first tap so there is a common baseline. At 380 frames
and tap 240 this records 282 rows across two processes. The full check logs
1,520 rows across four processes. Quick mode leaves independent repeatability
and rewind results null. Use the default mode for those checks.

Use `--review` by itself to recheck a prior local run. It reads the scripts,
diagnostic traces and graphics totals and compares them with the saved result.
It leaves the files untouched and reports historical evidence only. No game
process starts and the current build remains untested.

The first command runs synthetic checks. The default live check starts four
low-priority headless processes in sequence. All four use a virtual GamePad and a second
idle GameCube controller. No physical device or save folder is opened. Use
`--pad gamecube` or `--pad pro` to change the first player in all four runs.

1. Run the idle script twice. Compare every frame, build metadata, script
   identifier and graphics totals.
2. Repeat the idle script while restoring and replaying seven frames every
   75 frames. Check the exact restore count and require identical results.
3. Run a script with eight-frame button presses starting at frame 240. It
   repeats Plus, A, A at 58-frame intervals. Require a different script
   identifier, matching initial state and identical traces before the first
   press. Report the first differing frame and count for each output.

`--frames` defaults to 420. `--tap` sets the first press. `--every` sets the
rewind interval. `--timeout` is a limit in seconds for each process.
The script creates a fresh ignored `private/controls-*` directory with the
input files, diagnostic traces, stderr logs and a structured result. Logs may
contain private paths. Leave them local.

Exit 0 indicates a command or audio hash change and all checks required by
the selected mode. Only full mode verifies idle repeatability and rewind.
Exit 3 means the checks completed without such a change. Other failures stop
the check. A change in guest memory alone can come from the controller state
itself. The report always leaves gameplay and replay acceptance false.
An incomplete-title diagnostic cannot establish that a match started.

## What the graphics diagnostic measures

The driver hashes a stream of GX2 commands. During an incomplete-title probe,
`runtime/driver/headless.cpp` installs `inspect` around the normal sink for
each forward step. Replayed frames use the original sink. The observer
follows bounded big-endian display lists and counts unsupported list reads
as skipped. Direct scan marks use `os::active_scan` in `runtime/os/gx2.cpp`
to find the current TV or GamePad buffer. The source check reads up to
32 MiB each step. For supported RGBA8 images it checks the raw pitch times
height region, including row padding. Even varied bytes can be stale data.
Swaps, draw calls and source-byte counts establish no rendered pixels.

In one 2,400-frame local incomplete-title probe, the guest requested 2,157
swaps and submitted 371,244 direct and 27,274 indexed draws. All 4,314 TV
and GamePad source regions inspected were zero. Reading those regions
cannot provide a screenshot of the scene.

## CPU scanout scope

`runtime/gfx/scanout.h` supplies a small standalone `gfx::Scanout`. Feed
each packet to `submit(words, count)` at the moment the sink receives it.
After a swap, `presented(1)` and `presented(4)` expose the TV and GamePad
source images respectively until the next swap or a rejected packet. A null
result means no image is available. Copy needed pixels before the next swap.
The caller must start with a fresh instance after a state restore.

The helper handles full-target RGBA8 clears, direct scan marks and explicit
color-buffer-to-screen copies. It reads visible pixels from packed, aligned,
microtiled and mode-4 macrotiled sources up to 1920 by 1080, without screen
scaling. It stores up to four clear targets outside guest memory. It rejects
draws, display lists, generic surface copies, cache invalidations, unsupported
formats and invalid source layouts. A rejected stream stays invalid. The
helper is isolated from the normal headless hash path.

Run `python tests/gfx/aperture.py` on Windows with the existing synthetic
driver fixture objects and an x64 developer shell. This relinks only the test
and GX2 source. It verifies known pixel coordinates, screen rotation, source
reuse before a swap, invalid packets and rejection after an unresolved draw.

## Where to connect a renderer

1. Chain a renderer after `driver::start` assigns `gfx::sink` in
   `runtime/driver/driver.cpp`. Forward the original packet to the existing
   hash function unchanged. `runtime/gfx/commands.h` defines the packet layout.
2. Consume packets in submission order. Copy mutable guest data when the
   packet arrives, before the guest reuses a display list, vertex buffer,
   shader, uniform or texture. Bound list traversal and fail unsupported
   decoding explicitly. The probe only reads the subset required for counts.
3. Maintain color and depth targets, shader state, vertex fetch, textures,
   samplers, blend and viewport state. Execute draw, indexed draw, clear,
   copy and resolve operations in a software rasterizer or graphics backend.
   Keep renderer results separate from guest memory. Tiling arithmetic in
   `runtime/gfx/aperture.h` can address supported input textures.
4. At `TO_SCREEN`, select the explicitly supplied source or resolve a direct
   mark through `os::active_scan` before `SWAP` advances the current index.
   Present the corresponding rendered target on `SWAP`. Suppress presentation
   during rewind and invalidate or reconstruct renderer state after restore.
5. Verify with a synthetic known-color clear and textured draw, check screen
   rotation and restored state, then confirm the same input hashes with the
   renderer disabled and enabled. A real title still needs a local visual
   check before identifying a menu or a match.
