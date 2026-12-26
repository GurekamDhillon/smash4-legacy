# Native launcher

Open `Smash4Legacy.pyw` at the repository root with Python 3.12 and Tk, or run `python -m launcher.client`. Run this yourself when you want a window. The command line checks below are headless.

**Legacy** is selected on each normal start. It targets Melee-style movement, defense and landing recovery with the Legacy TE presentation. **Vanilla** selects regular Wii U gameplay with rollback. Its network path sends the stock pad state through without Legacy action, timing, assist, or hitlag callbacks. Both modes agree on the profile before frame one. There is no fallback between them.

The launcher is a development build. The controls test the common headless native boot, a two-process rollback run, or the actual pre-match peer connection. The current player cannot render a retail match. A successful peer check stops after the two sides acknowledge each other. No test result unlocks an unsupported play button.

## Local setup

- The profile paths are `private/launcher/legacy/` and `private/launcher/vanilla/`. Each owns its settings, save input directory and reports. The boot check reads the selected save directory. Game saves are not written by headless startup.
- Select a complete US WUA or parent folder of matching US base and v304 update. Use the [build directions](../docs/HANDOFF-NATIVE.md) and `private/full` as the build folder. The game location is configured per mode. The common executable and unmodified input dump can be shared. Never modify the original title to install Legacy.
- Use the [network build instructions](../tests/session/README.md) and build `session_trial`, `headless` and `s4_direct` in `build/session`. Use the synthetic fixture for these network tests, separate from the local game build. A player does not need another person's game files.

## Check two peers

Choose the same mode and build. One person chooses P1 and the other chooses P2. Each enters their own local UDP port and the other person's IPv4 address and port. Generate one new invitation, share it privately and have both players select **Check peer**. Each attempt uses one specified endpoint. A timeout does not imply a gameplay failure. An invite, profile or build mismatch must never advance to play. The screen does not store the remote address or the invite in settings.

**Test local rollback** exercises a mixed-mode rejection followed by a same-mode two-game simulation with 80 ms of artificial delay. To repeat without opening the launcher, use either of the following commands.

```text
python -m launcher.client --rollback-check
python -m launcher.client --profile vanilla --rollback-check
```

Use `--full-check` in place of `--rollback-check` for the complete 300-frame local test matrix. These are simulations. Both launch paths still need a rendered match, a stock comparison, separate save and content checks, real pads and an independent-machine direct match with rollback and rematch.
