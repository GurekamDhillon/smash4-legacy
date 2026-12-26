# Building a source port in stages

The default build translates the player's Wii U executable ahead of time. The
launcher chooses Legacy or Vanilla independently of how the executable was
built. Both profiles need a faithful stock simulation underneath them.

## The first replacement

Use `--source-slots` with [build_game.py](../tools/build_game.py) to opt in.
It needs the checked US v304 update. It keeps the generated cache intact and
switches one translation unit in the local build directory. The original and
replacement entry points use the same symbols, covering direct calls and the
indirect dispatch table. A different program hash, missing or duplicate
definition, or different control implementation stops the build. The
[overlay](../sourceport/prepare.py) and the generated comparison contain local
game material in their outputs. Keep output directories private.

[The C++ module](../sourceport/slot_bank.h) reads and writes numeric slots,
performs integer arithmetic and updates floats. It keeps the existing CPU
interface for callers. The names describe observed storage operations. There
is no evidence yet that a particular slot belongs to a fighter.

The comparison runs before the program links. It compares all CPU bytes, the
16 KiB test memory and the full rollback dirty-page map after each operation.
The 2,048 vectors per routine include all bank and high-nibble combinations,
page-spanning writes, wrapped offsets, integer overflow, divide by zero,
infinities, signed zero, subnormals and NaNs. Both checked builds matched all
26,624 vectors with generated code at -O0 and -O3 on Windows x64. These are
the same cases at two optimization levels. They share the runtime's CPU
helpers, so an error common to both implementations can survive this test.

The local x64 toolchain check used Git 2.28.0.windows.1, Python 3.12.9,
CMake 4.2.3, Ninja 1.13.0.git.kitware.jobserver-pipe-1, Clang 23.1.7,
MSVC headers 14.44.35207 and Windows SDK 10.0.26100.0. CMake built and ran
the standalone `source_slot_check.exe` target and compiled the replacement
translation unit in both configurations.

## Evidence required for each change

1. Preserve a standard build from the same revision, image, compiler flags
   and inputs. Run `python tests/test_source_overlay.py` and
   `python tests/test_compare_source.py` to test the guards without a game.
2. Run `cmake --build <build-directory> --target check_source_slots` on the
   opted-in configuration. A passing check allows linking. Repeat with both
   optimization settings. A source change invalidates the build check.
3. Run both builds with the same input script and full logging from frame
   zero. Use `python tools/compare_source.py standard.txt hybrid.txt` on
   the two logs. The comparison reports the first diverging frame and fields.
   Use clean builds of the same revision for sign-off. Local diagnostic
   traces with incomplete game data remain diagnostic.
4. For Vanilla, compare actual input response, movement, hit resolution,
   camera, timer and results with an independently recorded Wii U reference.
   Include replays, stage transitions and controller timing. Keep discarded,
   incomplete and unsupported recordings in the denominator report.
5. For Legacy, document intentional differences from Vanilla. Replay the
   same match with prediction disabled and with delays, corrections,
   disconnects and a rematch. Require identical confirmed states. Separately
   verify visuals, audio and measured latency with real players and hardware.

The 13 entry points describe implementation scope. Function sizes vary, and
the analyzer's boundaries can change. They carry no percentage of match or
release approval. A fully source-based build still needs native equivalents
for every required guest path and independent gameplay validation.
