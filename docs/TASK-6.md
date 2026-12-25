# Task 6: boot without a picture

**Status: started early, with Seimy's OK, while Task 5 waits to be compiled. The scheduler, save states and the first
136 system functions work with test programs. Smash 4 has not run. Task 6 is not done, and Task 7's proof needs a real
match.**

## What is written

| Part | Where |
|---|---|
| Fibers for Windows, Linux, Mac and iOS (x86-64 and ARM64) | `runtime/sched/fiber_switch.S` |
| Scheduler | `runtime/sched/scheduler.*` |
| Mutex, condition, event, semaphore, message queue, in guest memory | `runtime/sched/sync.*` |
| Save and load: changed pages, registers, thread stacks | `runtime/state/save.*` |
| System functions: threads, locks, alarms, time, heaps, block copies, messages, start and end | `runtime/os/` |
| Function table, MEM1 and the foreground bucket | `runtime/ppc/dispatch.cpp` |

## How it follows the threading rule

1. Each game thread is a fiber.
2. One runs at a time. Cores 0, 1 and 2 take turns; each runs its most important ready thread until it waits or has
   gone round 1024 loops. Threads that spin on another core therefore work.
3. All thread state is in one plain block plus the stacks, both at fixed addresses. Locks live in guest memory.
4. Saves copy only changed 4 KB pages.
5. Time is counted, never read from a clock.

## What was tested

The test game (`tests/sched/game.c`) has 8 permanent threads and short-lived ones. Its results depend on the order
threads run in: shared float sums, an unprotected counter, a spin loop between two cores.

| Test | Result |
|---|---|
| 33 checks of the rules: priorities, locks, timeouts, cancel, save in the middle of a deep call | **PASS** |
| Two separate runs, hash of all memory and threads on each of 2,000 frames | **Same** |
| 10,000 frames, going back 7 on every one, with wrong controller guesses in between | **0 different** |
| The Windows build (in Wine) and the ARM64 build (in qemu), 2,000 frames | **Same hashes as Linux x86-64** |
| Faults added on purpose: stacks not saved, a page not marked, core order not saved, a real clock | **All 4 caught** |

Instruction results on ARM64 (in qemu) also match Dolphin: 1,237,200 comparisons, 0 different.

## System functions

The game imports 841 things from 27 modules. **136 are written, all from `coreinit` (194).** One that is missing stops
the program and prints its name; nothing pretends to work.

`tests/os/run.sh` runs a program made for the console's processor through the recompiler:

| Test | Result |
|---|---|
| `printf` and calendar, 411 lines, against a PowerPC Linux C library (qemu) | **Identical** |
| 671 checks: heaps (2 x 20,000 random steps), threads, locks, alarms, queues, atomics, copies | **PASS**, built with -O2 and -O0 |
| 2,000 frames with heaps, alarms and locks in use, going back 7 on every one with wrong guesses | **0 different** |
| ARM64 (qemu) and Windows (Wine), same 2,000 frames | **Same output and hashes** |
| 10 faults added on purpose | **All caught.** One was missed at first, so the test was made stricter |

The memory hash only covers pages marked as written, so it cannot notice a write that forgot to mark its page. The test
reads those blocks directly. Keep this in mind when the hash is used to compare two players.

From `coreinit`, 58 are left: 35 for files, and the rest for hardware and settings (`IM`, `MCP`, `UC`, registers,
shared fonts, drivers).

Choices to check when the game runs: libraries such as `erreula` answer "not found"; the size of the main heap is
everything after the game's data, which is more than on the console.

## Not known yet

- **Speed in the real game.** The test game changes 15 pages a frame and Smash 4 will change far more, so its
  times say nothing about the 12 ms target.
- **How close the order is to the console.** It is always the same, but it is ours. `SLICE_TICKS` is our guess.
- What the console does in a few corners (who gets a lock first among equals, `OSSignalEventAll`) comes from the
  wut documentation, not from hardware.
- `HOST_STACK` (512 KB a thread) may be too small for the game. Going over it stops the program.
- Mac and iOS use the same ARM64 code, but were not run. On Windows, the two copies of guest memory reserve about 2.8 GB.

## Next in Task 6

Files (`FS`, `SAVE`), read straight from the `.wua`, with loading times that do not depend on the disk. Then graphics and
sound calls that do nothing yet, and network modules that answer "not available".
