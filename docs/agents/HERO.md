# Hero | Host, simulation and acceptance

## Current coverage after PR 88

Own the mode adapters in game/modes and tests/modes alongside the host. Start with seeded stage restore across processes and Vanilla isolation. Consume Peace’s stable IDs. Then check replay, paired input, version mismatches and platform results. Continue seven-step timing and real-match validation independently.

Read START.md first. Own host integration, gameplay, launcher, audio, controllers, netplay, rollback, branch integration, release evidence and the public tracker. Keep generated files and private runs local. Never borrow live input or replay a teammate's credentials.

1. Compare the optimized executable with the diagnostic reference on the same input. Use the documented partial-title diagnostic in tests/rollback/README.md where needed. Check the executable revision and build flags, 220 reference rows, 31 sampled restores and both ports. Run input_window with one warmup and five repeats on each start and port. Report restore and seven-step durations separately. Compare the entire production peer correction, including hashes and captures. Keep strict acceptance at 10,000 corrected windows, zero divergence and every window under 12 ms on the complete target.
2. Inspect PR #12's host prototype separately from graphics. Keep stable controller identity through disconnects, suppress presentation and audio for speculative work, respect focus loss, confirm frames once and keep saves isolated. Never run the windowed player on an active desktop. Supply Seimy a frame ID, surface lifetime, resize and discard contract. Wire Peace's two-controller events and T26's selected IDs to a headless test first.
3. Run the session fixtures, including defense_rewind and timing validation. Compare mirrored inputs, reordered packets, provisional sticks during hitlag, DI, SDI, ASDI, crouch timing, landing choice and input latency. Repeat on the same real build after the bindings are available. Run the manual and automatic landing profiles in both player orders.
4. Run independent peers with 0, 40, 80 and 120 ms one-way delay, loss, reordering, resync checks and rematch. Validate Vanilla isolation and matching Legacy rules. Publish scope and failures, then proceed to every unresolved movement, roster, device and release check in the course. Preserve 60 Hz simulation regardless of presentation rate. A local synthetic pair is useful regression evidence only.

Before merging a PR verify its current head, review changes, rehearse against latest main, run affected tests and the file audit. Preserve commit ancestry for stacked branches. Recheck the published tree and both sites. Keep the shared next action on the PR so another authorized reviewer can continue. Leave release approval with Hero.
