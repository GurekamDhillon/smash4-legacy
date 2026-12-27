# Smash 4 Legacy: start here

We are making Smash 4 feel like Melee, the way Legacy TE did it for Brawl, as a real PC game with great online.

**Seimy, you only need this page.** Everything below the line is for your Claude.

## Release comparison added 26 December 2026

Hero requires full [4Glory rollback compatibility](ONLINE-COMPATIBILITY.md) before release. Hero also requires a [same-PC comparison](PC-COMPARISON.md) against every applicable Smash 4 build. Include Smash4PC, Cemu and the available 4Glory and 4xM configurations. The original survey below is historical. Retest availability before release.

## How to use this file

1. Put this file in a new empty folder and open Claude in that folder.
2. Start at **Task 1**. Copy its message to Claude.
3. When Claude shows you the "Done when" proof, tick the box and go to the next task.
4. At a **STOP**, send Hero what it says and wait for his answer.

**One task at a time, in order. Do not skip ahead.** If something fails, do not work around it. Send Hero the error.

## Before Task 1, have these ready

- Your Smash 4 USA dump: base game, update and DLC (made with Dumpling)
- Your Melee NTSC 1.02 disc as a plain `.iso`
- Cemu, with Smash 4 working in it

## Tasks

### [ ] Task 1: Check your Smash 4 dump

> Read HANDOFF-SMASH4-LEGACY-SEIMY.md completely. Then do Task 1 only: save Appendix A as check_smash4_dump.py and run it on my update's cross_f.rpx. Ask me where the file is. Show me the output.

**Done when:** it says `matches the target file`.

### [ ] Task 2: Get the real Melee numbers

> Do Task 2 only: save Appendix B as melee_stats.py and run it on my Melee iso. Ask me where it is. Show me the output.

**Done when:** it says `Fox check: OK`.

### [ ] Task 3: Make three menu screens

> Do Task 3 only: read section 8, part 1. Help me make the main menu, character select and stage select in the Legacy TE style, and test them in Cemu. Make a picture of each one with the original next to ours.

**Done when:** you have three pictures, each showing original | ours.

**STOP. Send Hero the three pictures.** Go on when he picks a look.

### [ ] Task 4: Set up the project

> Do Task 4 only. Follow section 5. Install the missing tools, get the reference source locally and check the public source repository. Show the folder list and prove that private/ is ignored by Git.

**Done when:** the source repository exists, Git ignores `private/`, and the local setup checks pass.

### [ ] Task 5: Turn the game's code into C++

> Do Task 5 only: engine stage 1 in section 7. Read section 6 first. Show me the proof from the stage 1 row.

**Done when:** all the code converts and compiles, and the instruction tests pass.

### [ ] Task 6: Boot without a picture

> Do Task 6 only: engine stage 2 in section 7. Follow the threading rule in section 6 exactly. Show me the proof from the stage 2 row.

**Done when:** it reaches a match, and two runs give the same hash on every frame.

### [ ] Task 7: Prove rollback works

> Do Task 7 only: engine stage 3 in section 7. Do not change the test to make it pass. Show me the proof from the stage 3 row and how long a rollback takes.

**Done when:** 10,000 frames show 0 differences.

**STOP. Send Hero the result, pass or fail.** This is the most important task. Nothing else gets built until it passes.

### [ ] Task 8: Picture, sound and controllers

> Do Task 8 only: engine stage 4 in section 7. Show me the proof from the stage 4 row.

**Done when:** you can play a normal match at a steady 60 fps, and it looks like Cemu.

### [ ] Task 9: Make six characters play like Melee

> Do Task 9 only: Fox, Falco, Marth, Sheik, Captain Falcon and Mario. Read sections 8, 9 and 10. Do the movement first, then the moves. Show me the test results against Melee.

**Done when:** all six are playable and pass the tests in section 10.

**STOP. Hero plays it.** Go on when he likes how it feels.

### [ ] Task 10: Online

> Do Task 10 only: engine stage 5 in section 7. Show me the proof from the stage 5 row.

**Done when:** two copies play each other at 0, 40, 80 and 120 ms with 0 desyncs.

### [ ] Task 11: High frame rate

> Do Task 11 only: engine stage 6 in section 7. Show me the delay measured with it on and off.

**Done when:** it is smooth at 120 Hz with no added delay.

### [ ] Task 12: Everyone and everything else

> Do Task 12 only: read section 8, part 5. Finish one character at a time, then skins, then stages.

**Done when:** Hero says it is ready.

**STOP. Wait for Hero before a public release.** Source changes can be published. Game files and anything made from them stay private.

---

---

# For Claude: the reference

**Rules for you, Claude.** The task list above is the order of work. Do only the task Seimy gives you. Do not start the next one until you have shown proof that the current one is done. Section 2 is decided, so do not change it. If a check fails, or something here does not match what you find, stop and say so plainly. Do not work around it. Never upload game files or anything made from them.

## 1. What we are making

Smash 4 (Wii U) treated the way Project M and Legacy TE treated Brawl:

- **It feels like Melee**, with the real Melee numbers and moves, not approximations.
- **It is easy to pick up.** Landing lag is cut automatically by default. Each player can opt into manual timing.
- **It looks like Smash 4**, only cleaner. Same menus, new colors and lots of skins.
- **It is a native PC game** with online as good as Melee Unlocked's.

It has two parts:

- **The PC engine:** our own static recompilation. It turns the game's Wii U code into C++ ahead of time, so no emulator is needed.
- **The mod:** menus, stats, moves, skins and stages.

## 2. Decisions that are final

Hero decided these. The [December 26 owner update](VISION.md) records the newer landing, crouch and presentation decisions and the defense proposal for playtesting.

| Topic | Decision |
|---|---|
| PC base | Our own static recomp. **Not** a fork of Smash4PC. |
| Language | **C++, built with Clang.** We tested Rust on a whole game and it tied. |
| Gameplay | Exact Melee physics, and full Melee movesets for characters who were in Melee |
| L-cancel | Automatic by default. Per-player manual option with Melee Unlocked green success and red miss feedback. |
| Crouch cancel | Keep Melee pre-hit crouching. Check ASDI-down separately. |
| Input buffer | 0 frames by default, adjustable from 0 to 10 per player |
| Online | Rollback plus Melee Unlocked's early inputs (subframe rollback) |
| Launcher | Default to Smash 4 Legacy. Keep a separate Vanilla Smash 4 choice with stock mechanics and presentation, isolated settings and saves, and Direct Connect rollback. Refuse mixed profiles before frame one. |
| Must keep | Wavebounce, B-reverse, RAR, DACUS, run momentum, perfect pivots |
| Menu style | Legacy TE across the full UI, including options, accessibility, stages and outfits. Keep the familiar Wii U flow. No 4XM branding. |
| Portraits | **Retexture the original art. Never re-render from 3D models.** |
| 4XM | Take ideas only: training tools, stage layouts, extra mechanics. Copy no files. |
| Platforms | Windows, Linux, Mac and iOS, planned for from the start |
| Full source port | Later, and only piece by piece |

"Smash 4 Legacy" is a working name.

## 3. Rules that keep the project safe

1. **Never upload game files.** That includes dumps, generated C++ code, programs built from it, extracted Melee stats and ripped textures. Players supply their own dumps. Put this in `.gitignore` on day one.
2. **Never invent a Melee number.** Every value comes from the disc or the decomp, with a note saying where.
3. **Do not skip a stage check.** The rollback check (stage 3) matters most. If it fails, stop and tell Hero before building anything else.
4. **Never let real Windows threads run game code freely.** This is the mistake that makes rollback impossible. Section 6 explains it.
5. **Never use fast-math** or let the compiler fuse float operations by itself. Players would desync.
6. **Commit small and often**, one topic per commit, so any mistake can be undone.
7. **Say what was tested and what was not.** "It compiles" is not "it works".

## 4. What we already know

**4XM.** We compared its notes with the Melee disc. 27 of the 37 veteran stats it lists are exactly Melee's, which shows both games use the same units, so Melee values can go straight in. Its notes list almost no gravity, fall speed or traction changes for veterans, and they say wavelanding is not exact because landing detection was not researched. We have that code in the decomp, so ours can be exact.

**Project M** rebuilt Brawl's physics. **Legacy TE** kept PM's gameplay and added 10 to 15 costumes per character, stage alternates with identical collision, a code menu, matching portraits and clean blue/teal menus. For looks and content, copy Legacy TE's approach.

**Smash4PC** (`josiahg2502-glitch/Smash4PC`, MIT) is the only PC version we found that plays the game. Its online streams the host's video, so it has no rollback, and each game thread is a free-running Windows thread. Do not build on it. It is a useful reference for the graphics chip and shaders.

**rpxrecomp** (`sunryze-git/rpxrecomp`, GPL-2.0-or-later) is a general Wii U recompiler. It can find functions in games with no function names, which Smash 4 needs. Its docs do not list Smash 4 as tested.

**melee-hd** (`itsarahtonin/melee-hd`, GPL-3.0) is a fast Rust rewrite of Melee. Its best idea for us: to show more than 60 fps, it runs the real next frame early on a copy of the game and draws toward it.

**The C++ vs Rust test.** We ran the entire recompiled Melee in both. The best versions tied: Rust used 0.8% more CPU, inside the noise. The real gain, about 20% less CPU per frame, came from leaner memory code. That code is in Appendix C: rare cases are moved out of the main path, which also cut the code size in half on the unit we compared.

**A full Smash 4 decomp is not realistic.** The game has 45.6 MB of code, 11.7 times more than Melee, with the function names removed. Replacing important parts by hand, one at a time, is realistic.

---

## 5. Project setup (Task 4)

### What is needed

| Thing | Notes |
|---|---|
| Smash 4 USA dump | Base game `0005000010144F00`, update v304 `0005000E10144F00`, DLC `0005000C10144F00` |
| Melee NTSC 1.02 | A plain `.iso`. Convert RVZ in Dolphin. |
| Cemu and a Wii U | Cemu for normal checks. The Wii U decides when Cemu and our engine disagree. |
| Git, Python 3.12, CMake, Ninja | Build tools |
| LLVM/Clang 23 | The compiler. On Windows also install Visual Studio 2022 Build Tools (C++). |
| About 40 GB free | Our guess, not a measurement |

### Get the source we build from

```
git clone https://github.com/Hero88go/melee-unlocked.git
git clone https://github.com/doldecomp/melee.git melee-decomp
```

### Create the project

Use this layout in the public source repository. Keep the local `private/` directory out of Git.

```
smash4-legacy/
  LICENSE            GPL-3.0-or-later (we reuse Melee Unlocked code)
  CREDITS.md         every project we took code or ideas from
  recomp/            the recompiler (Python), writes C++
  runtime/           our Wii U system layer, scheduler, graphics, sound, input
  net/               copied from Melee Unlocked's port/runtime/mu_net
  game/              our hand-written gameplay code
  mod/               menus, skins, stages: our own work and patches only
  tools/  tests/  docs/
  private/           dumps, generated code, stats   <- in .gitignore
```

---

## 6. How the engine works

```
cross_f.rpx -> recompiler (Python) -> C++ files -> Clang -> the game
                                                      ^
              our runtime: threads, files, sound, graphics, input, online
```

The recompiler turns each Wii U function into one C++ function. Because every function is separate, we can later replace any of them with our own code. That is how the Melee physics goes in.

### What to reuse from Melee Unlocked

| Part | Where | What changes |
|---|---|---|
| Instruction decoder | `port/recomp/gekko.py` | Same CPU family. Check for any instructions Melee never used. |
| Function analysis | `port/recomp/analyze.py` | Must work without function names |
| C++ writer | `port/recomp/emit.py` | Remove the Melee and Slippi special cases |
| CPU helpers | `port/runtime/ppc/ppc.h` | Replace its load and store functions with Appendix C. Change the memory map to the Wii U's. |
| Float estimate tables | `port/runtime/ppc/ppc_estimates.inc` | Keep exactly as they are |
| Online | `port/runtime/mu_net/`, `docs/mu-net-protocol.md` | New controller format and game id |
| Early inputs | `port/runtime/host/early_input*`, `docs/early-inputs.md` | New stick limits for this game |
| Controllers, GameCube adapter | `port/runtime/host/` | Mostly the same |
| Test tools | `tools/p2p_pair.py`, `tools/replay_compare.py`, `tools/latency_probe` | Adapt |

Not reusable: `dol.py` (GameCube file format), Melee's graphics code (different graphics chip) and anything named HSD, Slippi or Gecko.

### Facts about the Smash 4 file

- An `.rpx` is an ELF file whose sections are zlib-compressed. Appendix A already shows how to read one.
- Code is at `02000020`, 11.4 million instructions, with 528,947 direct calls and 127,495 indirect calls. The entry point is `04AD2164`.
- Function names are gone. Find functions from the entry point, the targets of direct calls, and addresses stored in data. Compare with how rpxrecomp does it.
- Most direct calls have no relocation entry, so read their targets from the instruction itself.
- An indirect call needs a table from Wii U address to C++ function. Log any address that is missing. Never ignore it.

### The threading rule (the most important part of the engine)

The Wii U has three CPU cores and Smash 4 uses many threads. For rollback we must save the whole game, load it, and get exactly the same result again. So:

1. Each game thread is a **fiber** (a thread we switch by hand).
2. **Our scheduler** picks who runs, always in the same order. Only one runs at a time to begin with.
3. **All state lives in memory we can save:** game memory, fiber stacks, and our own locks, timers and queues.
4. Save only the memory pages that changed since the last save.
5. When re-running frames for rollback, skip drawing and sound output.
6. Nothing in a match may depend on the clock, file loading speed or the graphics card.
7. Drawing work and sound output may use real threads, but they can only read what the game hands them.

### Compiler settings

- Windows and Linux: Clang, `-O3 -march=x86-64-v3 -ffp-contract=off -fno-strict-aliasing`, plus a build for older CPUs.
- Mac and iOS: ARM64. The float results must match x86 exactly, so test it as soon as an ARM64 device is available.
- iOS does not allow code made while the game runs. Our design makes none, so keep it that way.
- Leave PGO (profile-guided builds) for later. It gained about 1 to 2% at best in our whole-game test.

## 7. Engine stages (Tasks 5 to 8, 10 and 11)

| Stage | Build | Proof that it is done |
|---|---|---|
| **Stage 1 (Task 5): Recompile** | RPX loader, function finder, C++ output | Every instruction in every found function decodes. All C++ compiles. Instruction tests match Dolphin's or Cemu's interpreter bit for bit. |
| **Stage 2 (Task 6): Boot** | System layer and scheduler, no picture | The game reaches a match with no graphics. Two runs with the same inputs give the same memory hash on every frame. ARM64 (Mac, iPhone) comes later if there is no device to test on: write down that it is untested. |
| **Stage 3 (Task 7): Rollback proof** | Save, load, re-run | In a real match: 10,000 frames, going back 7 frames every frame, **0 differences**. Target: load plus 7 frames in under 12 ms. |
| **Stage 4 (Task 8): Picture and sound** | Graphics (Vulkan first), sound, controllers | Screenshots match Cemu. Steady 60 fps. Button-to-screen delay no worse than Melee Unlocked with the same tool. |
| **Stage 5 (Task 10): Online** | `mu_net` and early inputs | Two copies play each other at 0, 40, 80 and 120 ms with 0 desyncs |
| **Stage 6 (Task 11): High frame rate** | Run the next frame early on a copy | Smooth at 120 Hz and above with no added delay, measured on and off |

**If stage 3 is correct but too slow:** find the slowest functions and rewrite those by hand.
**If stage 3 gives different results and you cannot find why:** stop and send Hero the first frame and memory address that differ.

Tips that saved us time on Melee:

- Write a hash of all game memory every 60 frames. When two builds differ, dump the memory at that frame and compare.
- Drive tests with an input script, so every run is the same.
- Run test games hidden and muted.
- Split the generated C++ into files of about 7,000 instructions. Smash 4 will be roughly 1,600 files, so build only what changed.

## 8. The mod (Tasks 3, 9 and 12)

**Part 1: Menus (Task 3).** Three screens, each shown as **original | ours**, side by side:
- Main menu
- Character select
- Stage select

Keep the layout, the flow and the icon shapes. Change the colors, backgrounds, fonts and logo toward Legacy TE's blue and teal. Do the other menus after Hero picks a look.

**Part 2: Portraits.** Start from the original Smash 4 portrait and edit it. For a new costume, keep the same pose and recolor or repaint it.

**Part 3: Stats (Task 9).** Put the values from `stats.json` into Smash 4's fighter parameter files and try them on Cemu. Useful tools: Sm4shExplorer and Sammi-Husky's Sm4sh-Tools. Check each value in game, because some Smash 4 characters have extra multipliers on top (Dr. Mario is one).

**Part 4: Moves (Task 9).** For each Melee character, copy Melee's startup, active and ending frames, hitboxes, damage, angles, knockback, throws and specials. Speed up or slow down the Smash 4 animation to fit. Make a new animation only when the move is a different motion.

**Part 5: Everyone else (Task 12).** The other 17 Melee characters first, then the newcomers, then costumes and stages.

| Group | Characters |
|---|---|
| Melee characters (23) | Mario, Luigi, Peach, Bowser, Yoshi, Donkey Kong, Captain Falcon, Ganondorf, Fox, Falco, Ness, Kirby, Samus, Sheik, Zelda, Link, Pikachu, Jigglypuff, Dr. Mario, Marth, Mewtwo, Roy, Mr. Game & Watch |
| Newcomers (everyone else) | Keep their Smash 4 moves on the new physics. Tune them against the finished Melee characters. |

**Content goals:** at least 10 costumes per character with matching portraits and stock icons. Stage alternates must have exactly the same collision, camera and blast zones as the legal stage.

## 9. Gameplay rules

**Melee's global values** (read from `PlCo.dat` on the disc):

| Rule | Value |
|---|---|
| Hitstun | 0.4 frames per unit of knockback |
| Launch speed | 0.03 per unit of knockback, losing 0.051 per frame |
| Air dodge | Speed 3.1, multiplied by 0.9 each frame |
| Air dodge landing lag | 10 frames |
| Shield health | 60 |
| Aerial landing lag | Half on automatic or manual success. Full lag on a manual miss. Leave genuine autocancel landings alone. |

**Remove from Smash 4:** rage, escaping hitstun early, ledge trumping (use Melee ledge hogging), the bonus for fresh moves, and air dodges you can act out of.

**Where each mechanic is in the decomp** (`src/melee/ft/kinds/ftCommon/`):

| Mechanic | File |
|---|---|
| Air dodge, wavedash | `ftCo_EscapeAir.c` |
| Knockback, hitstun, DI | `ftCo_Damage.c`, `ftCo_DamageFall.c` |
| Dash, dash dance, turning, running | `ftCo_Dash.c`, `ftCo_Turn.c`, `ftCo_Run.c` |
| Jumpsquat and jumps | `ftCo_KneeBend.c`, `ftCo_Jump.c`, `ftCo_JumpAerial.c` |
| Aerial landing | `ftCo_AttackAir.c`, `ftCo_LandingAir.c` |
| Ledge | `ftCo_CliffWait.c` and the other `ftCo_Cliff*.c` files |
| Shield | `ftCo_Guard.c` |
| Teching | `ftCo_Passive*.c` |
| Floor and landing detection | `src/melee/mp/mpcoll.c`, `mplib.c` |

These become readable C++ in `game/`, tested against Melee.

**Movement that must be in:**

| Technique | What the player does | Rule |
|---|---|---|
| Wavedash, waveland, dash dance | Slide from an air dodge, turn instantly in a dash | Exactly Melee |
| Run momentum | Running speed carries into the jump | Exactly Melee |
| Perfect pivot | Turn during a dash and keep sliding, with any move ready | Keep Smash 4's slide |
| Pivot grab, foxtrot, extended dash dance | Turning grabs, repeated dashes | Keep where Melee's dash timing allows |
| RAR | Run, turn, jump: back air with full speed | Keep |
| B-reverse | Special, then tap back: turn around and reverse momentum | All suitable specials, Melee characters included |
| Wavebounce | Tap back, special, tap back: reverse momentum, same facing | Same specials |
| DACUS | Dash attack cancelled into a sliding up smash | Start with a 2-frame window like PM, then tune |
| Jump-cancel grab and up smash, glide toss, teeter cancel, taunt cancel | Extra movement | Each on its own on/off switch, so Hero can test it |

**Test this first:** Melee's dash dance and Smash 4's perfect pivot use the same stick flick. Both must come out only when the player means it. Hero judges the feel.

**Training mode, inspired by 4XM:** save states, CPU tech options, and colors that show hitstun and when you can act.

**About the buffer:** it stores early presses and adds no delay. Keep 0 as the default. Smash 4 is also reported to respond about one frame slower than Melee, so look for that frame in stage 4.

## 10. How we prove the gameplay is right

Play the same input script in Melee and in ours, and compare position and speed on every frame for:

1. Dash, run and stop
2. Short hop, full hop and double jump
3. Wavedash in both directions
4. Fall and fast fall
5. A launch from one fixed hit, at several damage levels
6. Landing with each aerial

Then compare move timing for each character. Pivot, RAR, B-reverse, wavebounce and DACUS each get their own script.

## 11. When to ask Hero

- Before changing anything in section 2
- At every STOP in the task list
- When a check fails and the cause is not clear

## 12. Not done yet

- Nothing has been built for Smash 4. The speed test used Melee.
- We have not run Smash4PC or opened 4XM's files.
- The 12 ms rollback target is our goal, not a measurement. Smash 4's real frame cost is unknown until stage 2.
- ARM64, Mac, Linux and iOS are untested for this project.
- The number of files and disk space above are estimates.

## Credits to keep

Melee Unlocked (GPL-3.0-or-later), doldecomp/melee, Dolphin and Cemu for hardware behavior. Add 4XM, Project M, Legacy TE, melee-hd, rpxrecomp and Smash4PC if we use their ideas or code. Do not take code from `nikhilunni/melee`, because it has no license.

---

## Appendix A: check_smash4_dump.py

Tested on the target file.

```python
"""Check a Smash 4 (Wii U) update dump and print what the recompiler has to handle.

    python check_smash4_dump.py "<update folder>/code/cross_f.rpx"

Reads only. Needs Python 3.9+, no packages. Exit code: 0 only if this is the target file.
"""
import hashlib, struct, sys, zlib

KNOWN = "a4cc56d89726c480637c20bea992a9afe8ee9ad9"   # USA update v304, the file this project targets
RELOCS = {1: "ADDR32", 4: "ADDR16_LO", 5: "ADDR16_HI", 6: "ADDR16_HA", 10: "REL24", 11: "REL14"}


def main(path):
    d = open(path, "rb").read()
    if d[:4] != b"\x7fELF":
        sys.exit("not an RPX file")
    sha = hashlib.sha1(d).hexdigest()
    print("sha1  %s  %s" % (sha, "matches the target file" if sha == KNOWN else "DIFFERENT from the target file: stop and ask"))
    print("entry %08X" % struct.unpack(">I", d[0x18:0x1C]))
    table = struct.unpack(">I", d[0x20:0x24])[0]
    size, count, names = struct.unpack(">HHH", d[0x2E:0x34])
    secs = []
    for i in range(count):
        h = struct.unpack(">10I", d[table + i * size:table + i * size + 40])
        body = d[h[4]:h[4] + h[5]] if h[1] != 8 else b""
        if h[2] & 0x08000000 and body:               # RPX sections are zlib-compressed: 4-byte size, then the stream
            body = zlib.decompress(body[4:])
        secs.append((h, body))
    strings = secs[names][1]
    for h, body in secs:
        name = strings[h[0]:strings.index(b"\0", h[0])].decode()
        if name in (".text", ".rodata", ".data", ".bss"):
            print("%-8s at %08X, %d bytes" % (name, h[3], h[5] if h[1] == 8 else len(body)))
        if name == ".text":
            words = struct.unpack(">%dI" % (len(body) // 4), body)
            print("         %d instructions, %d calls, %d indirect calls, %d returns" % (
                len(words), sum(w >> 26 == 18 and w & 3 == 1 for w in words), words.count(0x4E800421), words.count(0x4E800020)))
        if name == ".rela.text":
            kinds = {}
            for w in struct.unpack(">%dI" % (len(body) // 4), body)[1::3]:
                kinds[w & 255] = kinds.get(w & 255, 0) + 1
            print("code relocations:", ", ".join("%s %d" % (RELOCS.get(k, k), n) for k, n in sorted(kinds.items())))
    return 0 if sha == KNOWN else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1]) if len(sys.argv) == 2 else __doc__)
```

## Appendix B: melee_stats.py

Tested on Melee NTSC 1.02.

```python
"""Read the real character stats and global rules from your own Melee NTSC 1.02 disc image (plain .iso).

    python melee_stats.py "<melee.iso>" stats.json

The output is made from the disc: keep it on your PC, never in the repository or a download.
Field names and offsets: ftCo_DatAttrs in doldecomp/melee, src/melee/ft/types.h.
"""
import json, struct, sys

FILES = {"Bowser": "Kp", "Captain Falcon": "Ca", "Donkey Kong": "Dk", "Dr. Mario": "Dr", "Falco": "Fc", "Fox": "Fx",
         "Ganondorf": "Gn", "Jigglypuff": "Pr", "Kirby": "Kb", "Link": "Lk", "Luigi": "Lg", "Mario": "Mr", "Marth": "Ms",
         "Mewtwo": "Mt", "Mr. Game & Watch": "Gw", "Ness": "Ns", "Peach": "Pe", "Pikachu": "Pk", "Roy": "Fe",
         "Samus": "Ss", "Sheik": "Sk", "Yoshi": "Ys", "Zelda": "Zd"}
FLOATS = {"walk_accel_mul": 0x00, "walk_accel_base": 0x04, "walk_max_vel": 0x08, "ground_friction": 0x18,
          "dash_initial_velocity": 0x1C, "dash_accel_mul": 0x20, "dash_accel_base": 0x24, "dash_max_velocity": 0x28,
          "jump_startup_time": 0x38, "jump_h_initial_velocity": 0x3C, "jump_v_initial_velocity": 0x40,
          "ground_to_air_jump_momentum_multiplier": 0x44, "jump_h_max_velocity": 0x48, "hop_v_initial_velocity": 0x4C,
          "air_jump_v_multiplier": 0x50, "air_jump_h_multiplier": 0x54, "gravity": 0x5C, "terminal_velocity": 0x60,
          "air_drift_stick_mul": 0x64, "aerial_drift_base": 0x68, "air_drift_max": 0x6C, "aerial_friction": 0x70,
          "fast_fall_velocity": 0x74, "standing_turn_frames": 0x84, "weight": 0x88, "normal_landing_lag": 0xE4,
          "landingairn_lag": 0xE8, "landingairf_lag": 0xEC, "landingairb_lag": 0xF0, "landingairhi_lag": 0xF4,
          "landingairlw_lag": 0xF8}
RULES = {"launch_speed_per_knockback": 0x100, "hitstun_per_knockback": 0x154, "launch_speed_decay": 0x204,
         "shield_health": 0x260, "air_dodge_speed": 0x338, "air_dodge_decay": 0x33C, "air_dodge_landing_lag": 0x344}


def main(iso, out):
    f = open(iso, "rb")
    if f.read(6) != b"GALE01":
        sys.exit("not a plain Melee .iso (RVZ/CISO: convert it in Dolphin first)")
    f.seek(7)
    if f.read(1) != b"\x02":
        sys.exit("this is not version 1.02")
    f.seek(0x424)
    fst_at, fst_size = struct.unpack(">II", f.read(8))
    f.seek(fst_at)
    fst = f.read(fst_size)
    count = struct.unpack(">I", fst[8:12])[0]
    disc = {}
    for i in range(1, count):
        a, start, length = struct.unpack(">III", fst[i * 12:i * 12 + 12])
        if a >> 24 == 0:
            s = count * 12 + (a & 0xFFFFFF)
            disc[fst[s:fst.index(b"\0", s)].decode()] = (start, length)

    def first_struct(name):
        """The first structure the file's first root points at, as bytes from there on."""
        start, length = disc[name]
        f.seek(start)
        d = f.read(length)
        data, relocs = struct.unpack(">II", d[4:12])
        root = struct.unpack(">I", d[0x20 + data + relocs * 4:][:4])[0]
        return d[0x20 + struct.unpack(">I", d[0x20 + root:][:4])[0]:]

    read = lambda d, at: round(struct.unpack(">f", d[at:at + 4])[0], 6)
    fighters = {}
    for who, code in FILES.items():
        d = first_struct("Pl%s.dat" % code)
        fighters[who] = {k: read(d, at) for k, at in FLOATS.items()}
        fighters[who]["max_jumps"] = struct.unpack(">i", d[0x58:0x5C])[0]
    rules = first_struct("PlCo.dat")
    fox = fighters["Fox"]
    if (fox["dash_max_velocity"], fox["gravity"], fox["weight"]) != (2.2, 0.23, 75.0):
        print("Fox check: FAILED, nothing was written")          # wrong numbers must never reach a file
        return 1
    with open(out, "w") as o:
        json.dump({"rules": {k: read(rules, at) for k, at in RULES.items()}, "fighters": fighters}, o, indent=1)
    print("wrote %d fighters to %s; Fox check: OK" % (len(fighters), out))
    return 0


if __name__ == "__main__":
    sys.exit(main(*sys.argv[1:]) if len(sys.argv) == 3 else __doc__)
```

## Appendix C: fast memory code

This goes inside `namespace ppc` in Melee Unlocked's `ppc.h`, in place of `ld8` through `st64`. Build the generated code with `MU_PPC_LEAN_MEMORY` defined. License: GPL-2.0-or-later, like the file it belongs to.

For Smash 4, change `RAM_SIZE`, the `0x3FFFFFFF` address mask and `slowptr` to match the Wii U's memory. The `g_ram_watched` check tells the graphics code when a texture changed. Keep it, or replace it with your own page tracking for save states.

```cpp
#ifdef MU_PPC_LEAN_MEMORY
// The same loads and stores for the translated game (set on the guest targets only): the RAM case is
// inline, and everything rare (locked cache, hardware registers, watched pages) sits in shared
// out-of-line functions. The full forms below, pasted into every access, make the translated code about twice
// as large under Clang. An inline namespace, so these never merge with the full forms the runtime uses.
#if defined(_MSC_VER) && !defined(__clang__)
#define MU_PPC_RARE __declspec(noinline)
#define MU_PPC_HOT __forceinline
#define MU_PPC_LIKELY(x) (x)
#else
#if defined(__clang__) && defined(__x86_64__)
#define MU_PPC_RARE __attribute__((noinline, cold, preserve_most))
#else
#define MU_PPC_RARE __attribute__((noinline, cold))
#endif
#define MU_PPC_HOT inline __attribute__((always_inline))
#define MU_PPC_LIKELY(x) __builtin_expect(!!(x), 1)
#endif
inline namespace lean {
template <typename T> inline T swapped(T v) {
  if constexpr (sizeof(T) == 1) return v;
  else if constexpr (sizeof(T) == 2) return (T)_byteswap_ushort((uint16_t)v);
  else if constexpr (sizeof(T) == 4) return (T)_byteswap_ulong((uint32_t)v);
  else return (T)_byteswap_uint64((uint64_t)v);
}
template <typename T, typename R> MU_PPC_RARE R load_rare(Context& c, uint32_t ea) {
  if (uint8_t* p = slowptr(ea)) { T v; std::memcpy(&v, p, sizeof v); return swapped(v); }
  if constexpr (sizeof(T) == 8) return mmio_read64(c, ea);
  else return mmio_read(c, ea, (int)sizeof(T));
}
template <typename T, typename R> MU_PPC_RARE void store_rare(Context& c, uint32_t ea, R v) {
  const T s = swapped((T)v);
  if (uint8_t* p = slowptr(ea)) { std::memcpy(p, &s, sizeof s); return; }
  if constexpr (sizeof(T) == 8) mmio_write64(c, ea, v);
  else mmio_write(c, ea, (T)v, (int)sizeof(T));
}
template <uint32_t Bytes> MU_PPC_RARE void mark_rare(uint32_t ea) { mark_ram_write(ea, Bytes); }
template <typename T, typename R> MU_PPC_HOT R load(Context& c, uint8_t* m, uint32_t ea) {
  const uint32_t off = ea & 0x3FFFFFFFu;
  if (MU_PPC_LIKELY(off < RAM_SIZE)) { T v; std::memcpy(&v, m + off, sizeof v); return swapped(v); }
  return load_rare<T, R>(c, ea);
}
template <typename T, typename R> MU_PPC_HOT void store(Context& c, uint8_t* m, uint32_t ea, R v) {
  const uint32_t off = ea & 0x3FFFFFFFu;
  if (MU_PPC_LIKELY(off < RAM_SIZE)) {
    const T s = swapped((T)v);
    std::memcpy(m + off, &s, sizeof s);
    // A store can straddle two watched blocks; one past the end of RAM is left to mark_ram_write.
    const uint32_t end = off + (uint32_t)sizeof(T) - 1u;
    if (!MU_PPC_LIKELY(end < RAM_SIZE && !(g_ram_watched[off >> RAM_WATCH_SHIFT].load(std::memory_order_relaxed) |
                                          g_ram_watched[end >> RAM_WATCH_SHIFT].load(std::memory_order_relaxed))))
      mark_rare<sizeof(T)>(ea);
    return;
  }
  store_rare<T, R>(c, ea, v);
}
MU_PPC_HOT uint32_t ld8(Context& c, uint8_t* m, uint32_t ea) { return load<uint8_t, uint32_t>(c, m, ea); }
MU_PPC_HOT uint32_t ld16(Context& c, uint8_t* m, uint32_t ea) { return load<uint16_t, uint32_t>(c, m, ea); }
MU_PPC_HOT uint32_t ld32(Context& c, uint8_t* m, uint32_t ea) { return load<uint32_t, uint32_t>(c, m, ea); }
MU_PPC_HOT uint64_t ld64(Context& c, uint8_t* m, uint32_t ea) { return load<uint64_t, uint64_t>(c, m, ea); }
MU_PPC_HOT void st8(Context& c, uint8_t* m, uint32_t ea, uint32_t v) { store<uint8_t, uint32_t>(c, m, ea, v); }
MU_PPC_HOT void st16(Context& c, uint8_t* m, uint32_t ea, uint32_t v) { store<uint16_t, uint32_t>(c, m, ea, v); }
MU_PPC_HOT void st32(Context& c, uint8_t* m, uint32_t ea, uint32_t v) { store<uint32_t, uint32_t>(c, m, ea, v); }
MU_PPC_HOT void st64(Context& c, uint8_t* m, uint32_t ea, uint64_t v) { store<uint64_t, uint64_t>(c, m, ea, v); }
}  // namespace lean
#endif
```
