# Credits

## Code in this repository

The project defaults to GPL-3.0-or-later. See [LICENSE](LICENSE). Retain each file's own copyright, license and modification notices.

| Project | What we use | License |
|---|---|---|
| [Melee Unlocked](https://github.com/Hero88go/melee-unlocked) | [Protocol](docs/mu-net-protocol.md), [decoder](recomp/gekko.py), [emitter](recomp/emit.py), parts of `net/` and `runtime/ppc/`, [early input policy](host/early_input_rules.h) adapted from a5a891ee | GPL-3.0-or-later for decoder and emitter. Early input policy and inherited transport and CPU files marked GPL-2.0-or-later retain that grant. The driver wrappers, dispatch and image headers have their own GPL-3.0-or-later notices. |
| [Dolphin](https://github.com/dolphin-emu/dolphin) | Exact float rules in `runtime/ppc/`. Its interpreter is the reference in `tests/oracle/` (not copied) | GPL-2.0-or-later |
| [Smash4PC](https://github.com/josiahg2502-glitch/Smash4PC) | Oracle test adapters and function and switch discovery in `recomp/functions.py` | [MIT notice, Petexy / Linexy](tests/oracle/LICENSE-smash4pc.txt) |
| [Vulkan-Headers](https://github.com/KhronosGroup/Vulkan-Headers) 1.3.231 | `third_party/vulkan/vulkan_core.h` and `vk_platform.h` | [Apache-2.0](third_party/vulkan/LICENSE.txt) |
| [zstd](https://github.com/facebook/zstd) 1.5.5 | `third_party/zstd/zstddeclib.c` unpacks the `.wua`. Retain embedded notices as well. | [BSD-3-Clause](third_party/zstd/LICENSE) option of the dual license |
| fzstd 0.1.1 by Arjun Barrett | Browser archive decompression | MIT notice inside [fzstd.js](tools/check_game/page/fzstd.js) |

## External inputs and build tools

| Component | Scope | Evidence and notices |
|---|---|---|
| ENet and Monocypher | [Session build](tests/session/CMakeLists.txt) compiles externally supplied sources, including Monocypher's Ed25519 module. [Host checks](tests/host/run.py) also compile Monocypher. | ENet MIT, Lee Salzman. Monocypher BSD-2-Clause or CC0-1.0, Loup Vaillant. Record the actual dependency versions and carry their selected notices with any distributed build. |
| libusb | [Optional GameCube adapter](host/gc_usb.h) links externally as documented in [device tests](tests/devices/README.md). | LGPL-2.1-or-later in the reviewed header. Record the exact library, linking method, source and replacement instructions before distribution. |
| zlib and zstd | [Native checker](tools/check_game/build.sh) builds Tarea5.exe using caller-supplied libraries. The [browser build](tools/check_game/build_page.sh) also compiles them into [analyzer.js](tools/check_game/page/analyzer.js) using Emscripten. | zlib license and zstd BSD-3-Clause option. The separate decompressor above does not establish the versions used here. Verify inputs and compiler runtime notices before shipping the checker. |
| OpenCV, NumPy, Playwright and Fontsource | [Menu design tools](mod/menus/source/menus_v9.py) | Local authoring dependencies. [Menu documentation](mod/menus/README.md) identifies excluded source images. |
| esbuild and Playwright | [Tracker build](tracker/build.cjs) and [headless checks](tracker/verify.cjs) | Development dependencies listed in [package.json](tracker/package.json). Retain the Three.js notice with the bundle. |

## Menu graphics and type

The team’s [v9 layers](mod/menus/layers/layout.json) and [vector artwork](mod/menus/vector) cover the main menu and fighter and stage selection. Keep entries marked `in_repo: false`, source captures, fighter cutouts and extracted content private. A layer's presence in the manifest does not establish clearance for a release.

Menu WOFF2 files use SIL Open Font License 1.1. Preserve the notices for [Anton](mod/menus/fonts/LICENSE-anton.txt), [Russo One](mod/menus/fonts/LICENSE-russo-one.txt) and [Barlow Condensed](mod/menus/fonts/LICENSE-barlow-condensed.txt) including both Barlow weights.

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
| Arte’s Kristal proposal, Input Integrity, Slippi, YouGame and Melee Unlocked | [Early input design history](docs/EARLY-INPUTS.md) and [adapter report layout](host/gc_report.h) from Melee Unlocked |
| Cemu | Hardware behavior. `tests/gfx` compares with its code from your own copy. Nothing copied |
| [decaf-emu](https://github.com/decaf-emu/decaf-emu) | Where the fields of the Miiverse and background download classes are. Numbers and meaning of the graphics chip's instructions and registers, and GX2's starting state. Nothing copied |
| [WiiUBrew](https://wiiubrew.org/wiki/Error_Codes), [NintendoClients](https://github.com/kinnay/NintendoClients/wiki/Wii-U-Error-Codes) | Meaning of the console's error codes |
| [wut](https://github.com/devkitPro/wut) (zlib) | Layout and behavior of the console's locks and queues |
| Smash4PC | Reference for graphics and shaders |
| rpxrecomp, melee-hd | Ideas |
| Legacy TE, Project M | Look, content and gameplay approach |
| 4XM and 4Glory | [Compatibility targets](docs/ONLINE-COMPATIBILITY.md) and [comparison controls](tests/release/README.md). Profile names and evidence schemas only. Exclude third-party mod packages, source, artwork and client binaries from the release. |

Do not take code from `nikhilunni/melee`: it has no license.

## Distribution review

Run `python -B tests/test_credits.py` for the source inventory and `python -B tests/test_no_game_files.py` for the separate history scan. Before signing off, compare the actual distribution manifest, linked libraries, generated checker, art provenance and complete notices with the [candidate review](tests/release/README.md). Check any separately deployed logo gallery and reference images independently. Neither source test verifies provenance of renamed content or licenses of external inputs. Keep release review open until the exact candidate has been checked.
