# Private Task 12 evidence audit

The release identity also covers [the private same-PC comparison](../../docs/PC-COMPARISON.md). Include `shootout.json` for the exact candidate. Both cache groups must meet the target for every control.

Run from the repository root with Python 3.12. The script reads a private
review folder. It never stages files, publishes a build or grants approval.
Keep that entire folder, the catalog and all measurements out of distribution.
The repository's source audit remains a separate check.

~~~powershell
python tests/release/test_audit.py -v
$rev = git rev-parse HEAD
$inputs = @('--catalog', 'private/catalog.json', '--candidate', 'private/review', '--revision', $rev)
python tests/release/audit.py @inputs --measure
python tests/release/audit.py @inputs
~~~

The first audit command checks the technical records and prints a **private**
identity object for binding a review to an exact revision and inventory. The
second checks that identity and the two manually recorded decisions. Use
`--details` locally for the first failing row. Default output contains counts,
the revision on success and a generic failure reason on error. Exit 1 means
an incomplete or inconsistent review. Exit 0 with `identity_only` is a
measurement. Exit 0 with `records_consistent` indicates consistent documents.
Every response keeps `release_authorized` false.

## Independent catalog

Supply the owner-reviewed scope outside the candidate folder. Its schema is
`s4-catalog-1`. The following shape shows one partial fighter row. The actual
file must include every veteran code from `tools/melee_stats.py`, all planned
newcomers, every move ID, all costume slots and all legal and alternate stages.
The six pilot codes form a subset of the 23 veteran codes. The catalog
establishes the complete newcomer list. Check it against the original roster
before review. The tool cannot detect an omission from both inputs.

~~~json
{
  "schema": "s4-catalog-1",
  "fighters": {
    "Unit": {
      "moves": ["action1", "action2"],
      "costumes": ["c0", "c1", "c2", "c3", "c4", "c5", "c6", "c7", "c8", "c9"]
    }
  },
  "stages": {"arena": ["alt1"]},
  "targets": ["windows-x64"],
  "regressions": ["match1", "match2"]
}
~~~

Use unique case-insensitive IDs of 1–48 ASCII letters, digits, hyphens or
underscores. Avoid reserved device names. Each fighter needs at least ten
slots. A stage without alternates takes an empty list. Include at least one
alternate in the full matrix.

## Private review folder

~~~text
fighters/<fighter>/<slot>/{costume,portrait,stock}.<extension>
stages/<stage>/{legal,<alternate>}/{collision,camera,blast}.<extension>
traces/<tested-platform>/<regression>-0.txt
traces/<tested-platform>/<regression>-1.txt
motion.json
platforms.json
reviews.json
CREDITS.md
LICENSE
NOTES.md
candidate.json
decisions.json
~~~

- Each slot contains exactly three nonempty regular files with a single
  alphanumeric extension each. Match the fighter and slot IDs to the source
  export. The checker rejects duplicate bytes, missing files, ambiguous
  components, extra catalog entries, links and unexpected directories.
  Its digest binds bytes to their exact locations. Review the visual match,
  portrait pose and source provenance by hand before recording decisions.
- Export each stage's collision, camera and blast zones separately using
  the same canonical representation. The three alternate exports must
  match the legal stage byte for byte. This compares the supplied exports.
  Verify that the runtime loads those exports independently.
- Save the UTF-8 JSON output of `tests/game/motion.py compare` for the
  extended roster as `motion.json`. The checker compares every move ID,
  all 24 movement cases per fighter, duration, revision and differences.
  Do not substitute the script fixture for a real comparison.
- Include the actual credits, license and release notes for review.
  For `reviews.json`, record the candidate `revision`, an empty
  `open_defects` list once resolved, and a `checks` object. Each of
  `credits`, `licenses`, `source_audit`, `integration` and `presentation`
  needs an object with integer `checked` greater than zero, `failed`
  equal to zero and a nonempty `record` reference to the local review.
  Run `python tests/test_no_game_files.py` against the exact source revision.
  A human still needs to verify the review references and distribution files.

## Native platform runs

In `platforms.json`, enter a row for each of `windows-x64`, `linux-x64`,
`mac-arm64` and `ios-arm64`. Include every platform in the catalog's targets
when it is part of the release under review. All targets need a passing row.
A planned platform outside the target list may be marked `untested` with its
`revision` and a nonempty `reason`. Never convert a failed run to untested.

Each tested row has the following shape with the actual 40-character lowercase
revision and the exact build line value from the native headless log.

~~~json
{
  "status": "passed",
  "scope": "real-match",
  "revision": "<full commit>",
  "build": "<compiler and flags>",
  "runs": {
    "match1": {"frames": 10000, "differences": 0},
    "match2": {"frames": 600, "differences": 0}
  }
}
~~~

For each regression use two straight headless logs with identical input,
start time and bounds. The recorded frame count excludes the preroll.
The existing rollback parser checks completeness, sequence, swap counts,
metadata and each frame. After matching repeats, the audit compares every
platform against the first, ignoring only compiler and platform labels.
It also binds the parsed traces into the private identity. Both Apple
targets identify themselves as `apple arm64` today. Check machine provenance
and real-match status manually. A trace alone cannot establish either.

## Manual decisions

After measurement save the four identity fields with
`"schema": "s4-candidate-1"` in `candidate.json`. Keep `decisions.json`
pending until Hero has reviewed the playtest and the release separately.

~~~json
{"pilot_playtest": null, "release": null}
~~~

Each actual decision record carries the same four identity fields plus
`action` matching the enclosing key, `by` naming the reviewer, `decision`
and a `record` reference to the original decision. The audit accepts only
explicit `approved` records from Hero for both actions on this candidate.
The checker cannot authenticate a human. Keep the original references and
confirm authorization directly before public delivery. Earlier manual stops,
measured latency, the real rollback result and live online results still
need their own reviews.
