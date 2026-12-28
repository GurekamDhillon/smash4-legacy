# Credits

## Code in this repository

| Project | What we use | License |
|---|---|---|
| [Melee Unlocked](https://github.com/Hero88go/melee-unlocked) | `net/`, `docs/mu-net-protocol.md`, `recomp/gekko.py`, `recomp/emit.py`, `runtime/ppc/` | GPL-3.0-or-later; files in `net/` and `runtime/ppc/` are GPL-2.0-or-later |
| [Dolphin](https://github.com/dolphin-emu/dolphin) | Exact float rules in `runtime/ppc/`. Its interpreter is the reference in `tests/oracle/` (not copied) | GPL-2.0-or-later |
| [Smash4PC](https://github.com/josiahg2502-glitch/Smash4PC) | Test adapters in `tests/oracle/`; the way `recomp/functions.py` finds functions and switches | MIT, `tests/oracle/LICENSE-smash4pc.txt` |
| zlib (zlib license), zstd (BSD-3-Clause) | Built into `Tarea5.exe`. Not copied here | as named |
| Anton, Russo One, Barlow Condensed | Fonts in `mod/menus/fonts/` | SIL Open Font License 1.1 |
| [Vulkan-Headers](https://github.com/KhronosGroup/Vulkan-Headers) 1.3.231 | `third_party/vulkan/vulkan_core.h` and `vk_platform.h`, the names of the Vulkan functions. Unchanged | Apache-2.0 |
| [zstd](https://github.com/facebook/zstd) 1.5.5 | `third_party/zstd/zstddeclib.c`, unpacks the `.wua`. Unchanged | BSD 3-Clause (or GPL-2.0) |

## Tracker site

| Project | Where we use it | License and notice |
|---|---|---|
| Three.js | `tracker/scene.js`, bundled by `tracker/build.cjs` | MIT, [notice](tracker/public/three-license.txt) |
| Lucide and Feather | `tracker/public/icons.js` | ISC and MIT, [notices](tracker/public/lucide-license.txt) |
| IBM Plex Mono, Manrope, Oxanium | `tracker/public/fonts/` | SIL Open Font License 1.1, [IBM Plex Mono](tracker/public/fonts/ibm-plex-mono-license.txt), [Manrope](tracker/public/fonts/manrope-license.txt), [Oxanium](tracker/public/fonts/oxanium-license.txt) |

## References

| Project | Why |
|---|---|
| [doldecomp/melee](https://github.com/doldecomp/melee) | Melee's mechanics |
| Cemu | Hardware behavior. `tests/gfx` compares with its code from your own copy. Nothing copied |
| [decaf-emu](https://github.com/decaf-emu/decaf-emu) | Where the fields of the Miiverse and background download classes are. Numbers and meaning of the graphics chip's instructions and registers, and GX2's starting state. Nothing copied |
| [WiiUBrew](https://wiiubrew.org/wiki/Error_Codes), [NintendoClients](https://github.com/kinnay/NintendoClients/wiki/Wii-U-Error-Codes) | Meaning of the console's error codes |
| [wut](https://github.com/devkitPro/wut) (zlib) | Layout and behavior of the console's locks and queues |
| Smash4PC | Reference for graphics and shaders |
| rpxrecomp, melee-hd | Ideas |
| Legacy TE, Project M | Look, content and gameplay approach |
| 4XM | Ideas only. No files copied |

Do not take code from `nikhilunni/melee`: it has no license.
