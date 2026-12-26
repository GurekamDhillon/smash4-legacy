# Native startup handoff for Seimy

**Resumen.** La actualización arranca en Windows con cuatro archivos de la
base. Las pulsaciones virtuales cambian los comandos de dibujo y audio. Las
dos pantallas siguen vacías. Falta validar una partida con la base completa
y terminar el renderizador. Conserva los archivos y registros en `private/`.

## Reproduce locally

Use an x64 Visual Studio developer shell with Python, Clang, CMake and Ninja
on PATH. Start at the repository root. Use your own USA v304 program and
data. Keep the originals outside the output directory. Choose one route.

**Complete title.** Supply a complete `.wua` or the parent directory of
matching extracted base and update folders. This runs a short idle replay.

```text
python tools/build_game.py --folder private/complete --game "<complete title>" --boot-build --jobs 2 --frames 380
```

**Partial diagnostic.** Build from the verified update RPX, then mount the
update directory and the four original archives `dt00`, `dt01`, `ls` and
`resource`. The ordinary launcher rejects an update without a base.

```text
python tools/build_game.py --folder private/full --rpx "<update>/code/cross_f.rpx" --build-only --boot-build --jobs 2
python tests/driver/probe_controls.py --game "<update folder>" --probe-base-files "<archive folder>" --frames 380
```

For a local engine-only edit in the configured partial tree, use
`cmake --build private/full/build/game --target headless --parallel 2`.
An incremental relink retains the configured revision string. Reconfigure
before recording evidence for another commit. Boot builds use unoptimized
generated units and return checks. Measure speed separately.

## Evidence and limits

The Windows x64 diagnostic used an incremental build labeled
`49861c19897e2c09d39df89d330378c94cc927eb-changed`. Commit `d19dc13`
contains the mutex pool and screen instrumentation. Runtime lock allocation
now survives replacement of the default application heap.

| Check | Observed |
| --- | --- |
| Synthetic thread and memory workload | 1,185 checks passed and 1,000 seven-frame comparisons matched |
| Synthetic GX2 aperture and scan tests | 112 layouts and 2,225,084 checks passed, including CPU scanout |
| Four 380-frame diagnostics | Idle traces matched. Five seven-frame restores matched. After a virtual GamePad press at frame 240, audio differed at 357 and graphics commands at 361. |
| Longer partial boot | 2,400 frames completed. The guest submitted 371,244 direct and 27,274 indexed draws. All 4,314 inspected TV and GamePad sources were zero. |

The longer run requested system resources, the opening movie and menu music
absent from the mounted files. A zero missing-import count only confirms
registration. Unsupported operations and offline services remain. No menu,
match, hardware control, live audio, cross-platform parity or release has
been verified by this diagnostic.

## Next work

Run the complete title with a match input script and confirm the same memory
hashes in independent runs. Preserve proof of reaching the match. For a
picture, connect a renderer at `gfx::sink` and retain the existing hash path.
The isolated CPU helper in `runtime/gfx/scanout.h` handles RGBA8 clears and
screen copies. It rejects draw calls. Draws need shader execution, texture
sampling, rasterization and target state. Read the
[probe and renderer notes](../tests/driver/probe_controls.md)
for the direct scan path and restore requirements. Keep game-derived code,
media and raw logs local.
