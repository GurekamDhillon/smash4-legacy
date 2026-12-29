# Movement and combat test inventory

Run `python -B tools/mechanic_coverage.py` and `python -B tests/test_mechanic_coverage.py` from the repository root. Neither command launches the game or writes to the tracker.

[The table](mechanics.tsv) groups the 95 Movement and Combat checks by the closest named source case. Read the scope column before relying on a link. The source contract covers [plan sections 2, 9 and 10](PLAN.md), the Legacy gameplay paragraph in [the shared goal](agents/GOAL.md) and the two current course stages. A change to those inputs requires review of the table and its scope fingerprint. Proposal-only features and other tracker stages are outside this inventory.

| Evidence | What was found |
| --- | --- |
| fixture | A C++ function and a source anchor in its body. Cases use tests/game unless marked host or rollback. Several checks can share one narrow assertion. |
| script | An input route in tests/game/scripts.py. Section 10 also requires 14 route templates, including separate pivot, RAR, B-reverse, wavebounce and DACUS routes. |
| harness | A named trace-comparison regression in tests/game/test_motion.py. |
| gap | No sufficiently direct case identified here. This includes decisions that need a person. |

The checker looks for source text. It cannot establish that an assertion runs or covers every behavior. Exit zero means a structurally complete inventory, even with known gaps. Keep mechanic-coverage open until an independent review resolves those gaps.

## Rules to preserve during review

The current map has 82 fixture links, three scripts and three harness links. Seven checks still lack a direct test. Five require observed move behavior (timing, hitboxes, damage and angles, grab and throw, and specials). Hero must also judge pivot feel and compare stock and Legacy defense. The paired control test supplies two impacts. The throw test supplies release speeds. Neither observes an actual collision.

- Default to Legacy. Vanilla must bypass the changes. Check the zero-frame default and independent 0 to 10 frame settings. Test automatic landing reduction, manual timing per player, red misses, green success and unchanged genuine autocancel landings.
- Keep PM-style DACUS at the proposed two-frame boundary pending feel review. Test turns and special momentum in both directions, including early, held, expired and excluded inputs. Verify every approved special separately before declaring roster coverage.
- Check all 32 combinations of jump-cancel grab, jump-cancel up smash, glide toss, teeter cancel and taunt cancel. A switch that gates a press still needs proof that the intended action occurs.
- Legacy removes global rage, the freshness bonus, early hitstun escape, ledge trumping and actionable air dodges. The hitstun and dodge fixtures cover only parts of these requirements. Keep pre-hit crouch reduction separate from ASDI-down on contact.
- Run the [frame comparisons](../tests/game/README.md) on independently prepared traces, including all five aerial landings, several fixed-hit damage levels and each fighter's move list. Repeat transitions through corrections. Only Hero can judge pivot feel and approve the final balance.
