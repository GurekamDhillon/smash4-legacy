# ARM64 first resume and stack switching

The macOS and iOS results cover an isolated scheduler fixture. Neither result establishes OS startup, memory availability on a device, graphics, sound or a playable game.

## Reproduction

Use Python 3.12 in an isolated environment. Install `unicorn==2.1.4` in that environment and put Clang, llvm-readobj and llvm-objdump with the ARM64 backend on PATH. From the repository root run

```sh
python -B -m unittest discover -s tests/release -p "test_apple*.py" -v
```

Require five successful tests and **zero skips**. A missing emulator or tool may leave the optional test skipped even when the process exits successfully. No title, SDK, controller, display or sound device is needed.

## What ran at 4fc2eb4

The fixture cross-compiles the scheduler's own stack preparation helper and assembly switch for arm64-apple-macos11 and arm64-apple-ios15. It checks the object platform, entry and frame layout before running the instructions in a CPU emulator. The first resume starts from nonzero memory. The test checks all 176 prepared bytes, a 16-byte guard, the initial return address and stack alignment. Two stacks then exchange control 1,024 times per target, changing the expected return address and FP rounding mode. Each exchange checks x19 through x29, the saved halves of d8 through d15, x18, the return PC and the incoming and outgoing stack pointers. Both targets passed. The companion object tests reject incorrect platforms, altered instructions and a renamed entry point.

Next run native builds on Apple hardware. Exercise device suspension separately from fiber resumption and compare confirmed gameplay across machines before publishing any compatibility claim.
