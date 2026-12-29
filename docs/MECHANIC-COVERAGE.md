# Movement and combat test inventory

Run `python -B tools/mechanic_coverage.py` and `python -B tests/test_mechanic_coverage.py` from the repository root. Neither command launches the game or writes to the tracker.

[The table](mechanics.tsv) groups the 95 Movement and Combat checks by the closest named source case. Read the scope column before relying on a link. The source contract covers [plan sections 2, 9 and 10](PLAN.md), the Legacy gameplay paragraph in [the shared goal](agents/GOAL.md) and the two current course stages. A change to those inputs requires review of the table and its scope fingerprint. Proposal-only features and other tracker stages are outside this inventory.

| Evidence | What was found |
| --- | --- |
| fixture | A C++ function and a source anchor in its body. Cases use tests/game unless marked host or rollback. Several checks can share one narrow assertion. |
| script | An input route in tests/game/scripts.py. Section 10 also requires 14 route templates, including separate pivot, RAR, B-reverse, wavebounce and DACUS routes. |
| harness | A synthetic trace-comparison regression in tests/game/test_motion.py, tests/game/test_move_routes.py or tests/game/test_hitboxes.py. |
| gap | No sufficiently direct case identified here. This includes decisions that need a person. |

The checker looks for source text. It cannot establish that an assertion runs or covers every behavior. Exit zero means a structurally complete inventory, even with known gaps. Keep mechanic-coverage open until an independent review resolves those gaps.

## Rules to preserve during review

The current map has 82 fixture links, three scripts, eight harness links and two gaps. Hero must judge pivot feel and compare stock and Legacy defense. All eight harness links still require independent gameplay evidence.

Run `python -B tests/game/test_move_routes.py` to exercise the four move comparisons. The tests use 17 synthetic matching pairs and 83 single-field changes. They check whether a recorder mismatch would be detected in timing, damage and launch vectors, grab and throw events, and special move events. All four still need independently recorded gameplay. The throw fixture supplies release speeds and the paired control test supplies impacts. Neither observes an actual collision.

### Hitbox capture contract

Run `python -B tests/game/test_hitboxes.py` for synthetic regressions. For a private single-move sweep, run `python -B tests/game/hitboxes.py plan.json reference.json candidate.json`. Prepare the plan first, then record each build independently using the same input script. Keep all three files private. See [example()](../tests/game/test_hitboxes.py) for the exact JSON structure.

- Use schema `s4-hitboxes-1` and pin the attacker, target, stage, move and 16-character lowercase hex script ID in all files. The plan also pins the reference label, full lowercase candidate Git revision, frame count and distance and height axes. Give each capture its matching role and build. The comparator checks these labels. Verify actual build provenance and applied inputs separately.
- Record the entire grid with 2–8 values per axis. Begin with the target to the right or directly above or below the attacker, at equal depth. The initial target origin minus attacker origin gives the exact X distance and Y height. Use exactly representable offsets. Capture 3–3,600 contiguous zero-based frames per trial, including inactive frames before and after the attack. Limit the sweep to 20,000 frames and each file to 16 MiB.
- Each frame includes both world origins and up to 64 capsules per side with stable IDs, XYZ endpoints and positive radii. Equal endpoints represent a sphere. Use a neutral target with visible hurtboxes throughout. Report engine-confirmed hitbox and hurtbox ID pairs explicitly each tick, including empty lists. Capture at least one contact trial and one whiff. Geometry alone cannot establish a hit.
- Matching is exact by setup, frame and ID. Geometry drift, extra or missing active ticks, and contact differences fail the comparison. A matching sweep only validates agreement between the supplied records. Real collision behavior, coverage of every required move and human review remain open.

### Gameplay review

- Default to Legacy. Vanilla must bypass the changes. Check the zero-frame default and independent 0 to 10 frame settings. Test automatic landing reduction, manual timing per player, red misses, green success and unchanged genuine autocancel landings.
- Keep PM-style DACUS at the proposed two-frame boundary pending feel review. Test turns and special momentum in both directions, including early, held, expired and excluded inputs. Verify every approved special separately before declaring roster coverage.
- Check all 32 combinations of jump-cancel grab, jump-cancel up smash, glide toss, teeter cancel and taunt cancel. A switch that gates a press still needs proof that the intended action occurs.
- Legacy removes global rage, the freshness bonus, early hitstun escape, ledge trumping and actionable air dodges. The hitstun and dodge fixtures cover only parts of these requirements. Keep pre-hit crouch reduction separate from ASDI-down on contact.
- Run the [frame comparisons](../tests/game/README.md) on independently prepared traces, including all five aerial landings, several fixed-hit damage levels and each fighter's move list. Repeat transitions through corrections. Only Hero can judge pivot feel and approve the final balance.
