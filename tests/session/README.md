# Local native session check

Use a Windows x64 developer shell after building the synthetic engine fixture.
Pass a local third_party directory with the ENet and Monocypher source trees.
The tested layout is the Windows Melee Unlocked checkout's port/third_party.
The test contains no vendored binaries, user identity or matchmaking dependency.
Both clients must report the same full revision as the headless reference.
On a Unix host use the same CMake project with Clang, a compatible ENet
tree containing unix.c, iconv, getentropy and threads. Unix sessions use
ephemeral identity keys. The persistent Windows file path is disabled there.
For separate build layouts supply --bin-dir and --headless-dir to pair.py.

```powershell
$revision = git rev-parse HEAD
$generated = (Resolve-Path build/driver-fixture/gen).Path
cmake -S tests/session -B build/session -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ "-DS4_DEPENDENCIES=$dependencies" "-DS4_GENERATED=$generated" "-DS4_REVISION=$revision" -DS4_CHECK_RETURNS=ON
cmake --build build/session --target session_trial headless --parallel 2
python tests/session/pair.py --frames 300 --report build/session-check.json
```

The two executables each read just one player's script. They use independent
ephemeral identities and real UDP sockets bound to 127.0.0.1 only. Only the
input channel receives the additional one-way wall-clock delay. Control
traffic and ENet acknowledgments use the local connection's own timing.
The test moves no inputs through the Python parent. That process compares
each confirmed output to a third simulation with both scripts.

Three negative controls change one player's action buffer, the manual
L-cancel mask and a guest scratch word independently. Both processes
keep their sockets open until they have each
reported a refusal. The parent then releases them to exit. Each normal
peer checks corrected action consumption against its own linear input script.
A run fails if either peer accepts any change. Normal sessions require
matching input transcripts, a matching final state check, zero mismatches,
all frames, audio for both devices, and independent agreement after a rematch.
The 80 ms control disables provisional input. A provisional report samples
the scripted controller ahead of a commit, with deliberate corrections.
Across the six runs the fixture covers all four player timing combinations.
It schedules synthetic aerial landings every 12 ticks from tick 5. Each
client checks its corrected landing lag and feedback against its own linear
script. The parent compares every confirmed action and checks the complete
green or red fade, including zero feedback in automatic mode. The summary
counts these events by player in `synthetic_landings`. No fighter graphics
or real landing transitions are exercised here.
No live hardware, external connection, game content or actual latency measurement
is involved. Do not use this test as release or real-match acceptance.
