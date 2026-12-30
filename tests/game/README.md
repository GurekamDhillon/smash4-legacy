# Section 10 movement checks

The comparison uses private frame exports. The driver smoke test needs only
the generated synthetic guest. Keep the plan, scripts, captures and results
in an ignored private directory. A passing comparison cannot grant approval
or establish move inventory completeness independently of its input plan.

## Attack timing, geometry and corrected hits

From the checkout root, use local base and update folders plus the independent
reference directory containing reports/source-ticks.json. Keep the inputs private.

```text
clang++ -std=c++20 -O1 -ffp-contract=off -I runtime/ppc tests/game/attack_stream.cpp -o private/stream.exe
python -B tests/game/attack_stream.py --game BASE --update UPDATE --reference REFERENCE --runner private/stream.exe
python -B tests/game/fixed_host.py --compiler clang++
```

The stream check replays resolved single-path commands, including replacements
and selective removals. At each tick it compares active slots and 30 synthetic
overlap probes per volume against an independent distance calculation. The
host adapter replays the first eligible integer-damage hit on either seat with
changed contact across seven ticks. Damage reactions use a supplied knockback.
Bone translations, spherical hurt volumes and contact eligibility are scripted.
Recovery, first actionable frames, dynamic script branches, live bone poses and
actual hurtbox contacts need separate game captures.

The fixed-contact peer check compares the production input path and resimulation
with a direct run and a scalar reference. Its guest clock, contact and movement
integration are scripted. Neither test measures real-match speed.

## Recheck both seats against the roster trace

After exporting the CSV with `roster_trace.py`, run the scalar reference
from the repository root with the same roster and move data. Supply the
local NTSC 1.02 disc used to derive the original movement attributes.

```
python tests/game/compare_roster_trace.py private/roster.json private/moves.json PATH_TO_LOCAL_ISO private/trace.csv
```

This checks the order and values of all 168,480 seat samples, including
dash, run, braking, landing, flash and replay visits. The schedule covers
1,620 scripted trials with two seven-tick corrections per trial. This
compares the host simulation with a separate calculation. It cannot
establish agreement with live fighter states or approve roster slots.

## Smoke tests

The combat suite includes synthetic tests for air drift on both seats,
cardinal and directional launch decay and isolated rage and fresh move modifiers.
Directional tests use supplied 3:4:5 velocities, perpendicular DI and a
seven-tick correction. They do not verify the in-game launch resolver.
Add `--drift-disc PATH` to a run with `--sources ROSTER MOVES STATS` to
compare horizontal acceleration and velocity against the owner's local
NTSC 1.02 Melee disc data. The independent speed limit is missing from
the exported stats, so the disc is needed for this optional comparison.
Keep it local. These checks do not establish live move or hitbox behavior.

`throw_launch.cpp` exercises the two victim slots with supplied release
velocities. It checks a crouched hit interrupted by a grab, steering,
unsteerable launches with C-stick displacement, duplicate releases and
seven-tick corrections. The generic move timer observes the attacking
fighter. A passing attack window alone cannot demonstrate a throw.
Live validation needs the grab and release callbacks, the victim's
pre-hit pose, damage, velocity, forced state and first tumble tick at
both low and high percent under the same controls.

For repeated local combat checks, run `python tests/game/validate_combat.py --incremental`.
The optional `--sources` still requires three reports under `private/`.
Ninja builds one object at a time under `build/combat-ninja/` and tracks
Clang, flags, sources and included headers. Every check runs on every call.
Missing Ninja or a concurrent run uses fresh temporary builds. A failed
compile stops validation. Omit `--incremental` for a clean build, including
after restoring files with older timestamps or changing SDK installations.

On a 58-fighter private inventory the clean and incremental runs repeated
the same 6,561 scripted pairs, 3,280,500 restores and 3,827,844 takeoffs.
All fifteen result lines agreed with direct compilation. A local cold run
took 98.4 seconds and an unchanged rebuild took 79.2 seconds under heavy
load. This is a validation saving only. All simulations still run.

### Resolving special moves

`python -B tools/hero_specials.py --game BASE --update UPDATE --reference REFERENCE`
groups stock body motions by fighter, direction and ground or air. The
source inventory has at least one link in 414 of 464 such groups. The
`unresolved_families` field divides the remaining 50 into disjoint groups.

| Cause | Groups | Required follow-up |
| --- | ---: | --- |
| Motion without a matching body script | 32 | Check shared actions and native dispatch |
| Missing canonical animation label | 6 | Trace the label used in play |
| No unique motion | 5 | Verify aliases and the motion table |
| Duplicate motion IDs, equal six signed fields | 4 | Resolve the selected row at runtime |
| Duplicate motion IDs, different fields | 1 | Identify the branch and parameters in play |
| Separate weapon script | 2 | Confirm the fighter creates and owns the weapon |

The checks for Luma and the bike require one matching weapon animation,
one motion ID and a bounded script. They cannot prove the fighter actually
uses the weapon or identify a body script. Duplicate rows also remain
unresolved when all six compared fields agree.

From the repository root after compiling the fixture and motion_contract,
run the following. Drop the executable extension on non-Windows builds.

```text
python tests/game/test_motion.py -v
python tests/game/motion.py fixture build/driver-fixture/out/motion_contract.exe build/driver-fixture/gen/image.bin
```

The second check generates 25 movement scripts including both initial dash
directions and a generic attack example.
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

For both initial dash directions and run-stop, set the optional top-level
JSON field "mirror_dash" to true. This requests 25 movement scripts per
fighter. Use a clear flat floor, standing-right for dash-run-stop (+X) and
standing-left for dash-run-stop-left (-X). Start at rest facing forward in
each direction. Keep the fighter grounded and record until fully stopped,
actionable and position stable after release. Increase frames if needed.
The comparator checks the dash and run intervals for forward motion and
requires the stop event at or after release. Omitted or false retains the
24-script schedule and original checks, which cannot verify both directions.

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

The two-player dash case exercises multiple reversals, one seat losing
the turn window before the other, and a late remote correction. The
fighter supplies the legal windows. The test also replays Vanilla without
the custom turns. The SHFFL case runs jump squat, release, ascent, an
eligible aerial input, fast-fall boundaries and landing in one sequence.
It revises the descent repeatedly and checks each port with automatic
and manual landing reduction. Aerial eligibility, tilt age and contact
are scripted. Confirm those transitions on the live fighter before
accepting either check.

The training feedback test tracks both players across hitstun, release
and their first eligible action. It replays an incorrect knockback value
from the impact tick and compares all nine corrected tints to a straight
run. The impact and action windows are scripted. Verify the colors on the
rendered training overlay separately.
