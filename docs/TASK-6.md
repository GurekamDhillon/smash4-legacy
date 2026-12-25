# Task 6: boot without a picture

**Status: started early, with Seimy's OK, while Task 5 waits for the game file. The scheduler, the locks and a
first save state work with a small test game. Smash 4 has not run. Task 6 is not done, and Task 7's proof needs a
real match.**

## What is written

| Part | Where |
|---|---|
| Fibers for Windows, Linux, Mac and iOS (x86-64 and ARM64) | `runtime/sched/fiber_switch.S` |
| Scheduler | `runtime/sched/scheduler.*` |
| Mutex, condition, event, semaphore, message queue, in guest memory | `runtime/sched/sync.*` |
| Save and load: changed pages, registers, thread stacks | `runtime/state/save.*` |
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
| 32 checks of the rules: priorities, locks, timeouts, cancel, save in the middle of a deep call | **PASS** |
| Two separate runs, hash of all memory and threads on each of 2,000 frames | **Same** |
| 10,000 frames, going back 7 on every one, with wrong controller guesses in between | **0 different** |
| The Windows build (in Wine) and the ARM64 build (in qemu), 2,000 frames | **Same hashes as Linux x86-64** |
| Faults added on purpose: stacks not saved, a page not marked, core order not saved, a real clock | **All 4 caught** |

Instruction results on ARM64 (in qemu) also match Dolphin: 1,237,200 comparisons, 0 different.

## Not known yet

- **Speed in the real game.** The test game changes 15 pages a frame and Smash 4 will change far more, so its
  times say nothing about the 12 ms target.
- **How close the order is to the console.** It is always the same, but it is ours. `SLICE_TICKS` is our guess.
- What the console does in a few corners (who gets a lock first among equals, `OSSignalEventAll`) comes from the
  wut documentation, not from hardware.
- `HOST_STACK` (512 KB a thread) may be too small for the game. Going over it stops the program.
- Mac and iOS use the same ARM64 code, but were not run. On Windows, the two copies of guest memory reserve about 2.8 GB.

## Next in Task 6

The console's system functions the game calls: memory, files, threads, and graphics and sound calls that do nothing
yet. The list comes from `report.json` once the game file has been read.
