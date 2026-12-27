# December 26 owner update

Use this with [the handoff plan](PLAN.md). The later decisions here supersede the two original rules for crouch canceling and manual landing timing.

## Cross-client release requirement

Support [4Glory rollback](ONLINE-COMPATIBILITY.md) even when the negotiated session needs a different timing policy. Keep the faster native path independent. Require evidence from real clients before release.

## Keep

- The [launcher](../launcher/README.md) starts on Legacy. Vanilla is a distinct stock Wii U option with Direct Connect rollback. Share the unmodified source and transport, isolate saves and settings, and reject mixed-mode sessions. Vanilla never loads Legacy gameplay, timing helpers, custom menus or cosmetics. Verify both on real hardware and never treat a local peer test as a match.

- A fast Smash 4 roster and identity, with Melee physics, the veteran moveset work, short landing recovery, precise movement and the competitive features of Project M and Legacy TE. Use the Melee decomp and a verified NTSC 1.02 disc as the primary gameplay references.
- Wavedash, waveland, dash dance, shield drops, ledgedashes, reverse aerial rush, B-reverse, wavebounce, DACUS, perfect pivots and the individual switches and per-player buffer in the original plan. Validate combinations, both facings and interruptions. Use [the movement tests](../game/TECHNIQUES.md) as isolated input checks.
- Automatic L-cancel by default, plus a per-player manual option with green success and red miss feedback matching Melee Unlocked. Preserve true autocancel windows. [Landing rules](../game/L-CANCEL.md) include flash and timing details. Default players should never need an extra input or see a miss.
- Melee pre-impact crouch canceling. Keep a late ASDI-down separate. Include real ground, ledge, slope, wall, tech, slide-off and floor-contact tests.
- Rollback and early subframe input correction, LAN simulation with impairment, and independent online clients. Repeat with mixed landing profiles and a stick change during hitlag. Do not grant release credit for a boot trace or a two-process simulation alone.

## Proposed for comparison

Use [Melee defense](../game/DEFENSE.md) together, including eligible non-tumble steering, timed SDI, separate held ASDI and no extra launch speed modifier. This is a recommendation pending a visible comparison. Keep Wii U behavior as a control. Do not adopt a second game's entire hitstun, rage, shield, throw, buffering or tech rules by default. Verify exceptions from actual data. Treat one follow-up tick for pivots as a playtest setting.

## Legacy TE is the whole presentation reference

Compare the title, mode selection, options, fighter and stage selection, HUD, pause, results, training, replays and accessibility screens. Use the local 2.5 package and owner's banner for art direction. Keep the initial three private comparisons and approval milestone from the plan. Use the [project overview](https://unofficialsmashlegacy.weebly.com/legacy-te.html) and [owner's trailer link](https://www.youtube.com/watch?v=tDY6wK1F1p8) to identify references. Check actual screens privately before claiming visual parity.

Run `python tools/legacy_te_inventory.py --help` for the local archive inventory. The examined 2.5 archive contained 42 costume tables with 623 mapped entries, 222 stage packages across 60 filename stems and 659 portraits. Package counts are poor proxies for distinct stages and costumes. Do not count them as completed port assets. No license for copying third-party packs into the repository has been established.

| Area | Reference behavior to compare |
|---|---|
| Controls and access | Remapping from fighter select, visible focus, rumble, tags, controller-only use, activation choices, back, reset item, reset page and scrolling |
| Players | Tag outfits and controls, team glow, team colors, shoulder jumps through outfits, original-pose portraits and matching stocks |
| Stages | Enabled, random and disabled alternates, hidden choices, return to fighter select, legal layouts, camera and blast-zone equality |
| Friendlies | Rematch, random and round-robin rotation, result skipping, autosave and saving the previous replay |
| Practice | Input and percent controls, shield options, collision, hitboxes, ledges, camera, DI trails, frame step and FPS |
| Competition | Restrict debug tools, match rule checks, shared settings, stable rollback and reproducible tests |

## Continue from the branch

The [major blockers](https://smash4-legacy.pages.dev/#blockers) show the next verification for each area. Run the bounded `tools/base_readiness.py` check before a title build. The short `tests/driver/probe_controls.py --quick` check and offline `--review` mode shorten iteration. Retain the full four-process comparison for acceptance.

See [native startup](HANDOFF-NATIVE.md) for build commands and the blank-screen diagnosis. Prioritize complete base mounting, the first supported rendered frame, then a repeatable two-player match. Preserve both contributors' branches, keep local dumps and generated guest code private, and merge only reviewed source. Follow the [live checks](https://smash4-legacy.pages.dev/#tests) by evidence type. Counts reflect test coverage and can change as the scope grows.
