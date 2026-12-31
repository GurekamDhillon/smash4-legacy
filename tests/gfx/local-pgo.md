# Local profile-guided build

This opt-in experiment targets Windows x64, Ninja, Clang and matching
llvm-profdata. Use the full US generated layout with S4_LOCAL_PSQ_ZERO.
The eight generated units, paired transfer helper and fourteen runtime
sources use the same optimization level and floating-point policy as
the control. The normal build helper clears local PGO settings.

## Reproduce in a dedicated directory

Use a Visual Studio developer shell with the LLVM tools on PATH. Set
S4_GENERATED to the private generated directory and supply the same
private headless inputs for each run. The following PowerShell example
assumes the working directory is the repository root.

```powershell
$common = @('-S', '.', '-B', 'private/pgo', '-G', 'Ninja',
  '-DCMAKE_C_COMPILER=clang', '-DCMAKE_CXX_COMPILER=clang++',
  '-DCMAKE_BUILD_TYPE=Release', '-DS4_LOCAL_PSQ_ZERO=ON',
  "-DS4_GENERATED=$env:S4_GENERATED")
cmake @common -DS4_LOCAL_PGO=TRAIN
cmake --build private/pgo --target headless
```

Run the training executable from a private working directory with
LLVM_PROFILE_FILE pointing to a fresh absolute path ending in .profraw.
Let it exit normally. Keep any existing environment settings scoped to
the run. Check the profile with llvm-profdata. From the repository root
use the following commands if the raw file is private/match.profraw.

```powershell
llvm-profdata merge private/match.profraw -o private/match.profdata
llvm-profdata show private/match.profdata
cmake @common -DS4_LOCAL_PGO=USE -DS4_LOCAL_PROFILE=private/match.profdata
cmake --build private/pgo --target headless
```

Run the resulting executable with the full route. Reconfigure with
-DS4_LOCAL_PGO=OFF and rebuild headless for a control. Keep profiles,
programs, inputs and captures private. Retrain after changing source,
generated layout or compiler. An instrumented run is for collection
only. Check for stale profile warnings before using the timings.

## Measurement on e47971b

Clang 23.1.7, Windows x64, Intel UHD 630, US base with update, scripted
GamePad and Pro input from tick zero. For this measurement a private Ninja
build reused existing objects and rebuilt the 23 units with the profile
flags. CMake TRAIN and USE were configured separately and the generated
rules were checked. The USE configuration also compiled the Vulkan,
heap and generated 0820 objects. The unprofiled executable came from 5522873, with
identical runtime source. Training executed the same 14601-frame script
with Vulkan enabled for 2673-3150, 11400-11500 and 13300-13500 and 60
warm-up frames per window. The merged profile covered 3950 functions.
The training route overlaps the measurement. This does not test other
characters, stages or hardware.

The profiled run preceded the control. Both used a warm pipeline cache,
S4_FIXED_COVERAGE=1, S4_THIRD_SCENE=1, S4_WIDE_BLEND=1, S4_HEAP_INDEX=0,
S4_SCENE_CLEARS=0 and S4_FRAME_PHASES=1. Additional headless arguments

```text
--draw card --frames 14601 --from 14600 --draw-from-to 2490-14600 --warm-up 60
--pictures 2940,10580,11480,13144,13349,13351,13430,13763,14600
```

Measured with python tools/match_pacing.py RUN_DIRECTORY --costs.
The values describe headless throughput with reduced scene resolution.
Each run issued all 2,570,960 draws. The deadline is 1000/60 ms.

| Window | Control FPS | PGO FPS | Control p95 ms | PGO p95 ms | Control late | PGO late |
|---|---:|---:|---:|---:|---:|---:|
| 2490-14600 |58.29|58.67|29.101|29.569|4276/12111|4209/12111|
| Combat |65.92|66.43|20.169|20.166|1509/7908|1489/7908|
| Results |33.72|33.23|35.004|35.814|1176/1178|1176/1178|
| Rematch |56.67|57.20|20.788|20.475|1003/1438|964/1438|

One pair cannot establish a reliable speedup. The final frame state
and all 18 sampled TV and GamePad BMPs matched byte for byte, including
13144. Screen change flags agreed. Lit fractions differed on 15 of
12171 rows. There was no Cemu reference. The game and driver alone
averaged 22.359 ms during results with PGO. In the rematch 914 of 964
late frames first exceeded the budget after adding drawing.

A separate Vulkan experiment tried writing tiled RGBA8 texture data
directly into a storage image. The new dispatch count stayed at zero
throughout this route. It was removed. The output suite now checks
repeated packed RGB10A2 writes interpreted as RGBA8 across three layouts.

A separate native-resolution sample-only PGO run drew the same nine
requested frames with --check-restore 400. All 36 seven-frame restores
matched and 18 screenshots were saved. This sparse run checks replay
consistency only. It does not measure native-resolution throughput.
