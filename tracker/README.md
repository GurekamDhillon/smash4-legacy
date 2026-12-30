# Smash 4 Legacy tracker

The overview shows the weighted project estimate alongside the passed check count.
Open work has one next action per check. Build and connect comes first, blockers stay visible,
then validation and sign-off follow. A simulated result can still require live implementation.
Use [build work](https://smash4-legacy.pages.dev/#tests?work=build) or filter by lead with
`&lead=Hero` or `&lead=Seimy`. Queue order never changes weights, evidence or approval rules.

[Public progress](https://smash4-legacy.pages.dev/) · [Major blockers](https://smash4-legacy.pages.dev/#blockers) · [DI lab](https://smash4-legacy.pages.dev/#defense) · [Test list](https://smash4-legacy.pages.dev/#tests)

Use a current Node.js with npm. From this folder run `npm install`, `npm run build` and `npm test`. The build bundles Three.js and copies its license. The animated track loads near the viewport. Reduced motion and machines without WebGL get keyboard-accessible checkpoint links. A manual pause persists across visits.

Run `node verify.cjs` for isolated local checks and `node verify.cjs --live` for the deployed site. These use a disposable muted Playwright browser, Edge on Windows, and the public image sources. QA captures go to ignored private storage. Report images can be regenerated from the corresponding local synthetic run with `node reports.cjs`.

## Live data

When the Relay feed is unavailable, GitHub supplies the 50 most recently
updated pull requests. One additional read of Relay's public archive has
a 1.8 second timeout. The tracker restores missing merged entries only
when the archive's main head appears in GitHub's recent main history
and each merge appears in the archive's main commits. Live PR status
always takes precedence. The archive supplies display history only. It
cannot change scores, branch heads, online status or open PRs.

The visible tracker checks for changes every 30 seconds. It also refreshes
after tab resume, browser history restoration or network reconnection. A
failed or partial refresh gets one early retry after five seconds. If the
first request is still running on wake, one follow-up runs when it settles.
Background tabs suspend the timer. Hover over the refresh button to see
the public main and Hero commit IDs and any unavailable inputs. A report
timestamp records the last evidence change and may be older than a PR.
The GitHub fallback explicitly requests the 50 most recently updated PRs.
An older report cannot replace a newer on-screen result.

The progress API and browser share `scoreModel` in `public/refresh.mjs`. Increment
it when changing the scoring rules, weights or ownership. If the feed's version
differs, the tab reloads its current URL once per target version. If storage or
navigation is unavailable, or the versions still differ, the tracker displays
a warning and keeps its previous estimate until versions agree. Tabs opened
before this version check was introduced need one manual reload.

Pages Functions run from this directory with `public` as the only static root. Keep the local Wrangler configuration, Relay namespace ID, access credentials and personal shortcuts out of Git. Existing installations already have a configuration. The local private-config helper is for initial setup only.

The public progress endpoint reads GitHub main and hero/full-build, the Relay project feed and read-only project 1 records for all four members. It merges published commits by SHA. The private endpoint checks a separate read-only credential against the two existing viewer digests or the viewer digests from Peace’s and T26’s one-time registrations and returns the filtered activity summaries for 24 hours. The client keeps the credential in its session and immediately removes the URL fragment. Never post those links. Unpublished branch and member details stay out of the public response.

The headline sums weighted workstreams in public/team-score.mjs. Hero owns 36 points, Seimy 36, Peace 13 and T26 15. T26 owns stages, friendlies, practice, replay and compatibility. The original 44% report covers Seimy’s former 50 points. We anchor those 22 points to the first report in 9f88051. Of her current 46 checks, 22 had passed and 11 had started. Each improvement over that snapshot gets its proportion of the remaining 14 points, up to 36. A reported estimate never verifies a check. This assumes the message refers to her original half. Update seimyOriginalPercent only for reports on that same original basis. Remove that field when superseded by a reviewed breakdown. Only passed checks affect the verified counter.

Run node test-team.mjs from tracker/ to verify exclusive ownership, totals and every release gate. Peace’s merged work feeds the public tracker through main. Hero, Seimy, Peace and T26 each have a separate Relay slot. A machine appears when it reports. The private view shows eligible local commits before a push.

Relay also supplies individual GitHub commits on current open PRs, including drafts. The activity timeline shows each SHA once across stacked PRs and integrated branches. Linked authors receive their own activity. A commit without a linked account appears as a PR update for the submitter until merge, with no claim of personal authorship. The PR file list already contributes to the estimate, so draft commits affect only activity. A superseded branch tip cannot supply these updates.

Build-first estimate adopted after PR #139. Replaying that same report changes 71.1% to 78.6%, with the same 72 verified checks. The 7.5 points are a model change. Code and isolated tests keep their original shares. Connecting components and testing them together accounts for 25 additional points per 100 of feature weight. The next 15 points cover connection to the actual title, split evenly between partial observations and two reviewed demonstrations where eligible. The last 10 require acceptance. Standalone hardware and approval requirements remain in the course. Each team keeps its original allocation.

Within each group, one pass earns one check. On active checks, the estimate uses the higher of recent activity and a documented milestone. The report records a source revision, proof path and note for code (40%), fixture (50%), integration with a simulated host (75%) or a partial title run (82.5%). The milestone survives outages and expiring activity and earns no verified passes. Remove the milestone when superseded or invalidated. Activity on an active check starts at 0.25 estimated credit plus 0.15 for a relevant non-merge commit within seven days and 0.10 per member with recent matching local activity. Each member counts once per active check. Local activity remains capped at 0.30 per active check across all devices, up to 0.70 total including the GitHub signal. Repeated pushes do not multiply credit. These values are checklist estimates, not elapsed time. Public results refresh while the page is visible. Private local activity depends on each machine reporting to Relay.

An active gameplay or presentation check can earn 90% at the demonstrated milestone.
Final validation earns the last 10% of that check. A reviewer must
check two distinct full-game Legacy runs of the specific feature and record the
observations and remaining validation in `docs/evidence/<check-id>.md` at the cited
proof revision (`demo.proofRevision`). Keep the original capture files private. Record only receipt digests and
safe results. All demonstrations share the report's `demoRevision`. On revision
changes, recheck them or revert to the last supported milestone. Simulations, a
partial boot, activity, timing claims, network tests and approvals cannot earn this
milestone. The tracker checks the record format. The reviewer checks the underlying
evidence. A demonstrated feature moves to validation and remains open.

Only recorded evidence can change verification. A newer reviewed report can travel through GitHub for the same pinned course. A criteria change requires review of the full JSON, a new fingerprint, updated negative tests and a redeploy. No build can reach 100% while a required check is missing, failed, stale, blocked or unsigned.

The DI visualization isolates turn caps, speed influence and base displacement. It is a teaching tool. Collision, movement feel, actual gameplay and two-host network verification remain separate release checks.

Legacy and Relay use the same live-team estimator over a validated report. The public feed exposes scores, public check IDs and anonymous project activity. Private records stay server-side. Unreviewed activity can estimate a pending check at 10% for a specific local topic, 15% for a current PR file or 20% for a merged PR file. Repeated signals do not stack. A title alone cannot start a check. A reviewed milestone supersedes lower estimates. A task belongs to one scope regardless of who implemented it. The activity timeline identifies the actual public author separately.

### Local work and first pushes

Both views accept up to 20 fixed topics per snapshot. Specific tests for
player responses, rematch timing, correction cost, early input and replay
comparison use the same checkpoints before and after the first push.
The optional Relay helper uses the tracked upstream first. For a new Smash
branch it can compare to a known public main revision present locally and
select files touched by the last 128 non-merge commits outside remote refs.
It leaves the upstream count unknown. A missing or invalid base supplies no
commit topics. Existing opt-in reporters need the current helper for this
fallback. No reporter is required for public PR and merge activity.

The project total sums unrounded workstream values before truncating to one
decimal. Each owner card truncates separately. Its breakdown shows three
decimals. All 282 checks must pass on one approved revision for 100%.

An activity update may leave the score unchanged. The same checkpoint can
already have stronger evidence, or a gain can be smaller than a tenth of a
point. Private labels never promote a checkpoint to verified.
