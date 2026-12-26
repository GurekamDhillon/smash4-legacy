# Optional manual L-cancel

Automatic is the default. A successful manual cancel and an automatic cancel
both use half the aerial's landing lag, truncated to whole frames with a minimum
of one. For example, a 19-frame landing takes 9 frames in either case. The
parameter table retains its fractional 9.5 for other calculations. A manual
miss takes all 19 frames. Only manual mode produces a flash.

Keep one `gameplay::LCancel` per fighter in the rollback state. Set the rule
with `configure(manual)` and read it with `manual()`. On each simulation tick,
call `push(pad, hitlag)` on the same canonical pad used by the simulation.
Call `land(parameters, aerial)` **once** on entry to a lagged aerial landing.
Ordinary landings, aerial auto-cancel windows and air dodges bypass that call.
A paused game takes no new input tick. On a new stock, `reset()` clears the
timer and tint while preserving the selected mode.

Read `flash()` as often as needed when drawing the fighter. The four floats
give the target RGB and mix amount. A zero amount leaves the fighter unchanged.
The [software presentation sink](RUNTIME.md#confirmed-software-flashes)
uses explicit visible fighter coverage. The caller decides visibility for
spectators and remote clients. This helper owns no draw calls or game hooks.

## Reference behavior

Checked against the local Melee Unlocked source at `5b9a1668` and its
`sourceport/extern/melee` checkout at `039c4bf4c`.

- `src/melee/ft/fighter.c` in the decomp combines digital L, R, Z and the
  stronger analog trigger into a single shoulder bit. A fresh press sets the
  age to zero. Holding another shoulder through a release cannot refresh it.
  `Fighter_procInput_Inner1` retains pressed bits during hitlag. A new edge
  in hitlag therefore counts through the last held-over input tick.
- `src/melee/ft/kinds/ftCommon/ftCo_LandingAir.c` tests the age against
  the exclusive input limit when a lagged aerial enters landing. For stock
  settings ages 0 through 6 succeed, including the landing tick. Age 7 misses.
  The lag calculation uses the current fighter's matching aerial attribute.
- `port/runtime/host/lcancel.cpp` supplies the stock window, calibration
  defaults and the Melee Unlocked renderer's two-color feedback. Analog
  pressure must be **greater than** 0.30 after normalization. With the
  reference minimum of 30 and travel of 150, raw 75 misses and 76 succeeds.
  Calibrate once at adapter decode. GameCube Z maps to `PAD_ZR`. Digital ZL
  and ZR on Pro and GamePad are the corresponding Legacy control choices.
- The renderer mode `MU_LCFLASH_MU_BOTH` gives green (0.12, 1, 0.12) on
  success and red (1, 0.06, 0.05) on a miss. The amount is 0.85 on ticks
  0–6, then 75%, 50% and 25% of that value on ticks 7–9. It clears at 10.
  Tick 6 is the first fade sample with a multiplier of 1. The separate
  20XX TE color overlay in the decomp has its own palette and timing.

## Reproduce the checks

From an x64 developer PowerShell in the repository root with Clang available,
the standalone test needs only synthetic pads and fighter values.

```powershell
New-Item -ItemType Directory -Path build/compat-check -Force | Out-Null
clang++ -std=c++20 -O2 -ffp-contract=off -Wall -Wextra -Werror -I runtime/ppc tests/game/l_cancel.cpp -o build/compat-check/l_cancel.exe
if ($LASTEXITCODE -eq 0) { & .\build\compat-check\l_cancel.exe }
```

For the differential test, set `MU_ROOT` to a local Melee Unlocked checkout.
This links its unmodified L-cancel helper to a synthetic fighter view and a
test tint receiver. It opens no controllers, window or game files.

```powershell
$rt = Join-Path $env:MU_ROOT 'port/runtime'
clang++ -std=c++20 -O2 -ffp-contract=off -DNOMINMAX -D_CRT_SECURE_NO_WARNINGS -DS4_COMPARE_MU_LCANCEL -I runtime/ppc -I "$rt/host" -I "$rt/ppc" -I "$rt/hle" -I "$rt/gx" -I "$rt/abi" tests/game/l_cancel.cpp "$rt/host/lcancel.cpp" -o build/compat-check/l_cancel_mu.exe
if ($LASTEXITCODE -eq 0) { & .\build\compat-check\l_cancel_mu.exe }
```

The standalone run passed 3,191 checks, including all 256 raw trigger values
per side through the adapter and wire codec. The differential run passed 300
additional comparisons of all four tint components across five aerials, five
input ages and twelve ticks each. The separate adapter checks exercise TV and
GamePad compositing on synthetic pixels. In-game landing eligibility, actor
assignment and the final appearance still require a running match.
