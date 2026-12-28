# Section 10 movement checks

The comparison uses private frame exports. The driver smoke test needs only
the generated synthetic guest. Keep the plan, scripts, captures and results
in an ignored private directory. A passing comparison cannot grant approval
or establish move inventory completeness independently of its input plan.

## Smoke tests

From the repository root after compiling the fixture and motion_contract,
run the following. Drop the executable extension on non-Windows builds.

```text
python tests/game/test_motion.py -v
python tests/game/motion.py fixture build/driver-fixture/out/motion_contract.exe build/driver-fixture/gen/image.bin
```

The second check generates 24 movement scripts and a generic attack example.
The C++ parser must agree on every script ID. It runs each script twice for
120 ticks from one checkpoint, comparing frame, swaps, memory, registered
threads, graphics commands and audio. This synthetic guest has no fighters.
The checks below require actual exports from two independently identified
builds with the same starting conditions.

## Private plan

Prepare an independently reviewed JSON plan. Use the six pilot codes
Fx, Fc, Ms, Sk, Ca and Mr for pilots. For veterans use all 23 codes in
tools/melee_stats.py. For extended add every newcomer to the veterans.
Each fighter needs its own move inventory and calibrated timing. Here is
the shape of one entry. Replace the example IDs, timing and changes with
the intended comparison data. A partial pilot list fails validation.

```json
{
  "scope": "pilots",
  "candidate": "0123456789abcdef0123456789abcdef01234567",
  "frames": 120,
  "stage": "stage-and-rules-v1",
  "fixed_hit": "opponent-distance-attack-v1",
  "references": {
    "movement": "reference-build-id",
    "tech": "approved-technique-traces-v1",
    "moves": "reference-build-id",
    "newcomer": "approved-newcomer-traces-v1"
  },
  "fighters": {
    "Fx": {
      "timing": {"jump": 4, "descent": 24, "attack": 20, "run": 20, "turn": 3},
      "moves": {
        "example": {
          "setup": "standing",
          "changes": [[5, 1, "a", 0, 0, 0, 0, 0, 0], [6, 1, "none", 0, 0, 0, 0, 0, 0]]
        }
      }
    }
  }
}
```

- Pin the candidate's full 40-character lowercase revision. IDs for builds,
  events, setups, actions, moves and fighters use 1 to 48 ASCII letters,
  digits, underscores or hyphens. Freeze stage, spawn, facing, opponent,
  hit settings, stick calibration, input buffer, rule switches and starting
  state under these IDs before recording. Use right-facing player one.
- Cases start neutral on tick zero. Movement starts at tick five. Set jump
  to ticks from jump input to airborne, descent to ticks after takeoff,
  attack to ticks from jump press to aerial input, run to ticks from dash
  to a running action, and turn to ticks from dash to the opposite flick.
  Use the actual measurements for that fighter. Retiming updates the
  affected scripts. Capture enough ticks for full recovery, from 60 to 3600.
- Move changes have frame, port, buttons joined with +, left x/y, right x/y
  and left/right triggers in driver script units. Apply in frame then port
  order. Player one uses GameCube and player two uses Pro. System buttons
  are excluded. Inputs hold until replaced. Supply explicit scripts for
  variants, specials, throws and follow-ups using distinct move IDs.
- The same player-two attack drives the three launch cases at 0, 50 and 100
  damage. The adapter must set damage and starting context before tick zero.
  Compare the five additional techniques to separate approved design traces.
  Newcomers require their own approved target traces with the revised physics.

## Record and compare

```text
python tests/game/motion.py prepare private/plan.json private/run-01
python tests/game/motion.py compare private/plan.json private/run-01
```

Prepare creates a fresh directory with input.txt and request.json for each
fighter and case. Run each script through the reference and candidate adapters
between commands. Write reference.json and candidate.json in that same case
directory. Each contains exactly header and rows.

Populate the header from the actual run. Its fields must match request.json's
header plus role (reference or candidate) and build (pinned ID for that role).
Use the 16-digit lowercase driver script ID including leading zeroes. Emit one
row after each tick in the same world coordinates, units and action vocabulary
on both sides. An example of the neutral row follows.

```json
{
  "frame": 0, "pads": [0,0,0,0,0,0,0,0,0,0,0,0,0,0],
  "x": 0, "y": 0, "vx": 0, "vy": 0, "damage": 0, "facing": 1,
  "grounded": true, "actionable": true, "action": "idle",
  "phase": "ready", "events": []
}
```

Pads are observed inputs applied to each tick. Write the integer button mask
and six integer analog values per player, in port order. Report actual event
edges. Each request's expected_events must occur in order after input starts.
Use phase ready outside the measured action and startup, active and recovery
inside it. Active can recur within a multi-hit window. Use the move ID as an
event during that window. Capture until ready and actionable again.

The comparison checks every tick including action transitions, phase, event
order, positions, velocities and damage with no numeric tolerance. It reports
the first differing field or incomplete record. It rejects mismatched build
and setup IDs, changed scripts, wrong applied inputs, stationary movement,
missing actions, incomplete windows and non-finite values. A summary on stdout
records the tested scope, revision, per-fighter move IDs and counts. Match
those IDs to the independent release inventory. The comparison trusts the
adapters to report observations accurately. It does not certify hitbox geometry,
visual parity, player feel or release readiness.

## Combined combat regression

The default run includes synthetic jump squat, fall and fast-fall boundaries.
For both ports on the 23 private veterans, use the table prepared by
`game/prepare.py` and run from the repository root.

```text
clang++ -std=c++20 -O2 -ffp-contract=off -I runtime/ppc tests/game/fall.cpp -o private/fall.exe
private/fall.exe private/params.txt
clang++ -std=c++20 -O2 -ffp-contract=off -I runtime/ppc tests/game/jump_squat.cpp -o private/jump_squat.exe
private/jump_squat.exe private/params.txt
clang++ -std=c++20 -O2 -ffp-contract=off -I runtime/ppc tests/game/ground_motion.cpp -o private/ground_motion.exe
private/ground_motion.exe private/params.txt
```

Jump squat sweeps release ticks on both sides of takeoff in both facing
directions with button, main stick and C-stick starts, then corrects the
final eligible input. The fall test corrects seven ticks. Both use scripted
fighter events.

Ground motion checks Wait and Walk in both directions on each port, including
traction at the walk limit, excess momentum, floor scaling and a corrected
input with a restored floor snapshot. It uses scripted callbacks. The
fixture cap of 3 matches fighter attribute +0x34 for the 23 reference rows.
The game still needs to supply the real tilt timer, apply the output,
and verify first grounded frames against independent match traces.

With Clang on PATH, run `python -B tests/game/validate_combat.py` for the
adapter, hitstun, guard and peer tests. Add `--sources ROSTER MOVES STATS`
with paths under private/ to compare roster landings, jump squats, falls
and veteran takeoffs. The synthetic fall and jump cases run first as controls.
Use the local verified source inventory, linked move report and Melee rules
JSON in that order. The suite checks scripted events and scalar outputs.
It cannot certify a real match, collision timing or fighter parity.
