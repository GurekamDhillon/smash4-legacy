# Task 6: boot without a picture

**Status: started early, with Seimy's OK, while Task 5 waits to be compiled. The scheduler, save states and the
first 387 system functions work with test programs. Smash 4 has not run. Task 6 is not done, and Task 7's proof needs a real
match.**

## What is written

| Part | Where |
|---|---|
| Fibers for Windows, Linux, Mac and iOS (x86-64 and ARM64) | `runtime/sched/fiber_switch.S` |
| Scheduler | `runtime/sched/scheduler.*` |
| Mutex, condition, event, semaphore, message queue, in guest memory | `runtime/sched/sync.*` |
| Save and load: changed pages, registers, thread stacks | `runtime/state/save.*` |
| System functions: threads, locks, alarms, time, heaps, block copies, messages, start and end | `runtime/os/` |
| Files of the game, read from the `.wua` without unpacking it | `runtime/files/content.*` |
| Save data: a small disk in guest memory, copied to a folder on the PC | `runtime/files/disk.*` |
| Graphics calls, and layouts of pictures in memory | `runtime/os/gx2.cpp`, `runtime/gfx/` |
| Controllers, `proc_ui` | `runtime/os/pads.cpp` |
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

The game imports 841 things from 27 modules. **387 are written:** 168 of `coreinit` (194), 156 of
`gx2` (158), 28 of `padscore` (30), 11 of `nn_save` (12), and all of `vpad`, `proc_ui` and `nn_hpad`. One that is
missing stops the program and prints its name. Some do nothing on purpose, such as rumble and picture scaling.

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

From `coreinit`, 26 are left: hardware and settings (`IM`, `MCP`, `UC`, registers, shared fonts, drivers), and three file
functions whose behavior we do not know well enough: `FSAppendFile`, `FSMount`, `FSUnmount`. Also `SAVERollbackQuota`.

## Files

- **The game** is read in 64 KB blocks straight from the `.wua`. The update's files go over the base game's.
- **Loading time is counted, not measured:** 0.1 ms a command plus 100 MB a second. The same on every PC, so slow disks
  cannot make two players differ. A read error stops the program with a message instead of telling the game.
- **Save data lives in guest memory** (128 MB at 08000000, which the game does not use). Going back undoes writes too.
  The folder on the PC changes only when the host calls `disk::store`, once those frames are final. Each file is written
  next to the old one and then swapped. Only an empty folder, or one we made, is accepted.
- One player account, `80000001`. No SD card.

| Test (`files_guest.c`, with a made-up base game, update and older update) | Result |
|---|---|
| Every file, read whole and in random pieces, against its checksum; folders, errors, saves, full disk | **PASS** |
| The same archive made by the real ZArchive tool | **PASS** |
| Saves found again by a second run; deleted files gone from the folder | **PASS** |
| Reading and saving while going back 7 frames on every one | **0 different** |
| ARM64 (qemu) and Windows (Wine) | **Same output and hashes** |
| 40 damaged archives | 38 noticed, 2 had no effect on what was read, **0 crashes** |
| 14 faults added on purpose | **All caught.** Two were missed at first, so the test was made stricter |

Not tested: the real Smash 4 `.wua`, and its speed. `node` numbers and saves must be equal for both players online, so
Task 8 has to compare the game file and agree on one set of saves.

## Graphics calls

- **Nothing is drawn yet, and nothing is thrown away.** Every call becomes a short command (`runtime/gfx/commands.h`),
  written into the game's display list or handed to `gfx::sink`. Task 8 draws from these. Shaders are passed on as they
  are; nobody translates them yet.
- The commands are ours, not the chip's. Each is meant to be no longer than the chip's own, so the game's lists keep
  fitting. If one ever does not fit, the program stops and says so.
- The screen shows a frame every 1001/60000 of a second of counted time. The graphics chip is always done at once.
- Missing: `GX2AllocateTilingApertureEx` and `GX2FreeTilingAperture`, which let the game write into a tiled picture.

| Test | Result |
|---|---|
| Sizes, alignments, textures, samplers and state against **Cemu's own code** (`tests/gfx`): 59 functions and random input, 59,000,000 comparisons | **0 different** |
| Screen clock, display lists, buffers, controllers (`screen_guest.c`, 343 checks) | **PASS** |
| A small game loop with all of it, going back 7 frames on every one | **0 different** |
| 16 faults added on purpose | **All caught** |

Cemu is a good reference, not the console: where Cemu is wrong, we are too. Left out of the comparison: multisampled
"packed line" pictures, pictures too big for the console, and a negative highest mipmap, which Cemu does not handle.
The comparison found two mistakes of ours in color buffers, both fixed.

## Controllers

- The host sets up to 8 controllers between runs (`os::set_pad`): GamePad, Pro Controller or **GameCube adapter**, with
  its analog triggers. No code here reads a real device yet.
- New data comes 200 times a second. That rate, and a stick counting as a button from half way, are our choices.
- No rumble, touch screen, motion or Wii Remotes.

Choices to check when the game runs: `proc_ui` runs its exit callbacks on one core; the game is told there is no GPU
time to measure, so it should not lower its resolution; libraries such as `erreula` answer "not found"; the size of the main heap is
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

Sound (`snd_core`, `snd_user`), `zlib125`, and network modules that answer "not available". Then the first try to boot,
on a PC that has the game.
