# T26 | Smash 4 Legacy | 15 project points

**Updated assignment.** Follow [the shared handoff](agents/START.md) and [T26's current queue](agents/T26.md). The old first PR below has been superseded by Peace's merged stage models. Keep this page for historical setup and reference only.

Start a draft PR for deterministic stage selection today. You can finish the first PR with a full Git clone, Python 3.12 and a C++20 compiler. No game dump, 4XM package, GPU or Discord credentials are needed for that PR.

## 1. Get a clean checkout

Fork [seiiimy/smash4-legacy](https://github.com/seiiimy/smash4-legacy) on GitHub. Keep the repository name. In PowerShell replace YOUR_LOGIN with your GitHub account. Use a complete clone so the file audit can check history.

~~~powershell
git clone https://github.com/YOUR_LOGIN/smash4-legacy.git
cd smash4-legacy
git remote add upstream https://github.com/seiiimy/smash4-legacy.git
git fetch upstream main
git switch -c t26/stage-rules upstream/main
git branch --unset-upstream
git rev-parse HEAD
python --version
python tests/test_legacy_te_inventory.py
python tests/release/test_audit.py
~~~

The reviewed main baseline was 1e98f08. Use current upstream main. Read docs/VISION.md, docs/PLAN.md sections 8–10, game/training.h, game/controls.h, tests/release/README.md and launcher/README.md. Check draft PRs for overlapping work.

On Windows x64 use a Visual Studio 2022 x64 developer shell with Desktop C++ tools, Windows SDK, Clang/LLVM, CMake and Ninja. Run `tools\setup_windows.bat -CheckOnly` for a read-only check. Our reference toolchain used Python 3.12, MSVC 14.44, Windows SDK 10.0.26100.0, Clang 23 and Zig 0.14.1. Use `tests\windows\run.bat` for the broader Windows fixture suite. A missing optional game input should never block a synthetic test. Use Git and Node.js 20+ for Relay.

## 2. Connect your machine

Extract Walter's private ZIP **outside your clone**. Do not give its invite or private shortcuts to an agent or post them in a PR. Only the Markdown handoff belongs in an agent prompt. Inspect relay.cjs, then run Setup.cmd on Windows or `node relay.cjs --setup "/path/to/smash4-legacy"` from the extracted directory. Enter your checkout root and confirm if you agree. Wait for Relay updated. Read README.txt for retry, privacy and removal steps.

Verify your branch in the private Relay journal before pushing. A local commit triggers a short snapshot. For uncommitted edits or an existing custom hook, run `node relay.cjs` from the extracted folder. No continuous watcher. If setup fails, send Hero the error with paths and secrets removed and continue the PR.

## 3. Boundaries and first PR

Own new files in game/modes/, tests/modes/, tools/modes/ and docs/modes/. Keep your test executable standalone. Use an explicit rules object, stable string IDs, controller events and an injected seed. Return selected stage and variant IDs, next action, validation errors and settings for replay. No global RNG or wall clock. Publish a tiny example consumer for Hero and Peace.

Peace keeps game/presentation/, the menu shell, outfits, portraits, remapping and player options. Ask Peace to call your stage and mode API. Seimy owns GPU, art direction and high refresh. Hero owns simulation, fighter behavior, host integration, networking, release sign-off and tracker. Do not edit another owner's files to unblock a missing hook. Supply the interface, a fake consumer and the exact integration request in the draft.

**First PR** — Create game/modes/stages.h and tests/modes/run.py with a portable C++20 test. Use two invented stages and synthetic variants. Include a valid alternate, one disabled, one hidden and one invalid. For the same seed and allowed IDs, two processes must yield the same sequence even if catalogs arrive in different order. Cover empty pools, duplicate IDs, explicit selection, cancel/back, no mutation on error and Vanilla bypass. Reject any mismatch in collision, camera or any one blast boundary. List the first differing field. Prove the seed and selection survive save/restore. No assets required.

## 4. Work queue and acceptance

| Points | Deliverable | Evidence required |
|---:|---|---|
| 4 | Stage selection and variants | First PR above, preview IDs and random/disabled/hidden policies. Later compare spawns, ledges, camera, collision and blast zones to each approved legal base in actual play. |
| 3 | Friendlies and rules | Deterministic rematch, results skip, random and round-robin rotation. Cover ties, disconnects and returning to selection. Implement the For Glory singles preset below and test two peers agree. |
| 3 | Practice | Bind the existing offline training options through an adapter. Test pause, frame advance, percent, shield, input display, DI trails, camera and debug visibility. Reject all practice actions during online competitive play. |
| 2 | Replays | Autosave, save previous and playback selection through a host adapter. Persist profile, rules, stage, seed, inputs and build identity. Reject corrupt, truncated and incompatible records. Test round trips and restarts. |
| 3 | Compatibility | Two points for Legacy and Vanilla direct-session compatibility tests with Hero, one for platform regression. Compare Windows and Linux using identical rules and scripted inputs. Report first divergence. Produce a 4XM feasibility matrix without changing the transport. |

These are 12 open points transferred from Peace and 3 from Hero. Work through independent rows while hardware, content or integration is unavailable. Fixtures can pass their own tests. Mark live checks pending until measured.

## 5. Keep the launcher simple

Legacy is default. Vanilla keeps stock gameplay, saves and assets separate. Direct Connect is a connection choice. For Glory is an online rules preset. Its singles rules are two stocks, five minutes, Final Destination or approved Omega stages, no items and no character customization. Keep the original Vanilla preset distinct from a Legacy match using similar rules. Do not label a private room as Nintendo matchmaking.

4XM is a separate community gameplay mod. First identify the exact version T26 means, its base update, required file overrides, runtime patches, supported characters and stages, and any current community protocol. Document provenance and unresolved items. Use a synthetic manifest for CI. The same mod name is insufficient. Compare effective profile, game revision, mod version and digest, rules, stage data, input format and simulation version before play. Reject unknown profiles, mismatches and silent fallback. Keep pure cosmetic differences separate only after proving they cannot alter simulation. No executable mod loading in this PR.

Test matching Legacy pairs, matching Vanilla pairs, mixed-profile refusal, mismatched rules, stale replays and unknown 4XM builds. Keep 4XM unavailable until two identical validated installations reproduce the same frames. Native PC rollback, original Wii U, Cemu and Pretendo are separate compatibility targets. Do not claim crossplay based on successful discovery, a shared ruleset or a local loopback.

References: [Nintendo online rules](https://www.smashbros.com/wiiu-3ds/en-uk/howto/gamemode1.html), [For Glory formats](https://www.ssbwiki.com/For_Glory), [4XM gameplay demonstration](https://www.youtube.com/watch?v=XLS7_F_S-f0), [Pretendo Wii U server](https://github.com/PretendoNetwork/super-smash-bros-wiiu).

## 6. Private inputs for later live testing

Use your own legally obtained USA Super Smash Bros. for Wii U base title 0005000010144F00 plus update 0005000E10144F00 v304 (1.1.7). For DLC cases include matching 0005000C10144F00 v96 and compare installed content with the other player. Use a complete local .wua or a matching extracted title tree. A save ZIP, DLC and update alone, or only the four archives cannot establish a complete installation.

For extracted titles check the base code/app.xml, code/cross_f.rpx, content/dt00, dt01, ls, resource, movie/ and sound/ trees. Retain the update's code and content/patch tree separately. Run the first command for extracted data only. For a .wua skip to the second command. Substitute your local paths.

~~~powershell
python tools/base_readiness.py --game "D:\Games\Smash4Titles"
python tools/build_game.py --game "D:\Games\Smash4.wua" --folder private/t26 --boot-build --build-only --jobs 1
~~~

The boot build is for functionality, not performance acceptance. Use tools/native-preview/README.md for the scripted diagnostic. Use an optimized build for timing. Local game data, generated code, captures, replay logs and any authorized mod packages stay private. Never share credentials, game keys, dumps or extracted art. You do not need to send anyone your game.

## 7. Submit

~~~powershell
python tests/modes/run.py
python tests/test_legacy_te_inventory.py
python tests/release/test_audit.py
git add -- game/modes/stages.h tests/modes/run.py
git diff --cached --check
git diff --cached --stat
git commit -m "Validate deterministic stage variants and Vanilla bypass"
python tests/test_no_game_files.py
git push -u origin t26/stage-rules
~~~

Stage any additional reviewed test sources explicitly. Stop on a failed audit. Open a draft PR into **seiiimy/smash4-legacy main** titled **[T26] Deterministic stage variants**. List the base and test revisions, exact commands, pass/fail counts, simulated versus live evidence, requested host hooks, remaining blockers and next row. Tag Hero and Peace in the PR description by role. No merge or release sign-off needed to start the next independent row.
