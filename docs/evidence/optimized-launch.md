# Optimized host and fresh launch checks

## Headless match

The Windows x64 runtime at f38729a linked to 1,525 previously built
local game objects, using Clang Release, x86-64-v3, checked returns and
write tracking. Use the full US installation with update v304 and the
two-seat GamePad and Pro script with identity `38B97129C0872D9C`.
Keep the title, generated files, inputs and result logs private.

Use the headless target with the selected Legacy profile, the matching
image, the extracted game root and the recorded script. Set
`S4_FRAME_PHASES=1` only for this diagnostic. Include
`--frames 3352 --from 3132 --time 0 --check-restore 7` and a new log.
Check the build identity against the pinned host. Compare every column
of each frame from 3132 to 3351 to the same range in the independent
reference. Reject mismatched script, start time, initial memory, missing
system functions, missing rows, any restore difference or an incomplete
footer.

The run reached frame 3352. All 478 seven-frame restores matched. All
220 recorded match frames matched the independent reference, including
the frame and picture counts and the memory, thread, drawing and sound
digests. The median single forward simulation step over this window was
6.9006 ms. Timing came from a loaded host. This test checks deterministic
replay, without changing the predicted input. It cannot certify the
[correction deadline](../../tests/rollback/PROFILING.md).

The selected profile starts with the ordinary title rules. This run
does not demonstrate a live Legacy fighter callback, a displayed Vulkan
match, physical input or a peer connection.

## Fresh source package

The reviewed source archive at 55ee520 contains 747 files and occupies
8,595,744 bytes. Its SHA-256 digest is
`e4ed0190029e81f493cf8df7ed93e3b72b82ddea7d3e2888135317b51fcf44a5`.
The headless sources match f38729a. The only intervening runtime edit
propagates windowed player save errors.

Use a clean temporary directory, the source installer from
[profile_upgrade.py](../../tests/release/profile_upgrade.py) and isolated
Python 3.12 processes. Run the missing game and missing native build
checks for each profile before providing the locally built headless
target and matching image under the extracted private tree. Use this
source installation's `Profile.boot` and a complete local US game. Never
point the test at existing user save folders.

Check the trace with the launcher's 60-frame validator and compare its
reported revision with the pinned host. A fresh save directory must
contain only the ownership marker created by the filesystem runtime.
The marker is expected even for a read-only gameplay diagnostic. It is
not evidence of saved match progress.

Both profiles booted from the reviewed source package. Four missing
input checks passed first. With the checked host and local image supplied,
both 60-frame traces were byte identical. The Vanilla launch left all
Legacy files unchanged. The source upgrade rehearsal also preserved
the six earlier profile files. A complete playable match, creation of
real gameplay saves and an upgrade preserving those saves remain open.
