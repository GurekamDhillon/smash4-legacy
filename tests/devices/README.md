# Opt-in GameCube adapter input

## Two local players on Windows

The default player uses XInput and keyboard. To build the optional adapter
backend, point CMake at a local libusb source checkout with `msvc/config.h`
and `libusb/` (link tested with 1.0.27). For an existing local build:

~~~text
cmake -S . -B private/full/build/game -DS4_PLAYER_LIBUSB="<path to libusb source>"
python tools/play.py private/full "<local title directory>" --gc-pads private/ports.txt
~~~

Only the windowed player links libusb. USB enumeration requires the runtime
flag. Use one compatible adapter (057e:0337) with interface 0 available.
The two lines of the calibration file select P1 then P2. Give each seat a
different physical port from 1 to 4. List six measured centers (LX LY CX CY
L R), four stick distances from center to minimum, then six distances from
center to maximum. Use unsigned decimal bytes with positive travel within
the device range. These two rows are synthetic parser examples:

~~~text
4 128 128 128 128 0 2 80 90 70 60 90 80 60 75 150 155
1 128 128 128 128 0 2 80 90 70 60 90 80 60 75 150 155
~~~

The worker requests a 2 ms transfer timeout. Both seats use one snapshot.
After 20 ms without a fresh packet, stale input expires. A pad removal
releases that seat even when the pad reconnects before the next step.
Losing focus clears held input and discards in-flight packets. A transport
failure ends play with a nonzero exit code. Reconnect the adapter before
restarting. No controller substitution happens during the session.

### Checking a pair during normal play

Append `--gc-check` to the Python play command above. The native player
accepts `--gc-check yes` with `--gc-pads` and `--game`. Use normal pacing
without recording or playing a replay. The aggregate appears in the local
player log after successful play. Keep the log and calibration file private.

For each seat, move both sticks to their limits in each direction and
fully press and release both triggers. The low and high masks use bits
0 through 5 for LX, LY, CX, CY, L and R. A complete sweep has `3F` in
both masks. Hold a button on each pad together and check for a positive
simultaneous count. Only fresh packets delivered to completed simulation
steps count. Unplug one controller at a time, leave the adapter connected,
reconnect with all buttons released, then press a button. Look for
`reconnected 1` on that seat. Focus loss or a gap over 20 ms interrupts
the sequence. Repeat with the other two ports and verify in a match that
the correct player responds to each input and the other seat keeps working.

These totals contain no raw reports or device identifiers. They cover
the entire session, including menus. They cannot establish match behavior,
measured calibration accuracy or latency on their own.

The injected transport and guest tests exercise timing and reconnects.
Physical input, actual device latency and live two-player play remain open.

## Using the reader directly

The host supplies a libusb context, a selected device from that context,
the intended interface number and measured four-port calibration. Include
host/gc_usb.h and link the application against libusb. Keep the context
alive until the reader closes. Start the reader only after device selection.
The reader owns its handle and claim, while the application retains its
original device reference. Use one calling thread per reader.

~~~cpp
host::gc_usb::Reader<> reader;
using host::gc_usb::Result;
const auto result = reader.start(selected_device, interface_number);
if (result == Result::Ok) {
    host::gc_usb::Snapshot sample;
    if (reader.read(calibration, sample, 2) == Result::Ok) {
        // Consume sample.pads and sample.status together on this input tick.
    }
    const int release_status = reader.close();
    // Report a nonzero release_status to the host.
}
~~~

Keep a reader open across input ticks. The example shows one read. Each
call performs at most one synchronous transfer, so schedule it away from
the simulation and audio callbacks. Read a live device only for new input.
Use the recorded input history during replay.

- The adapter must report 057e/0337. The selected active HID or vendor
  interface must have a single default setting and one interrupt endpoint
  in each direction. Addresses come from the descriptors. An unsupported
  layout fails closed. There is no fallback to guessed endpoint numbers.
- Startup sends the single 0x13 streaming command with a 50 ms transfer
  timeout after a successful interface claim. A busy interface remains
  with its owner. The reader performs no enumeration, kernel driver detach,
  device reset, rumble or automatic recovery.
- Reads use a 1–50 ms transfer timeout, default 2 ms. A successful 37-byte
  0x21 report supplies one snapshot for all four ports. A disconnected port
  returns a neutral pad. Every unsuccessful call clears the entire output.
- A clean Timeout yields no sample and retains the claim. Bad calibration
  or an invalid timeout also keeps the reader open. A transfer error,
  malformed report or unplug releases the claim and closes the handle.
  Reopening requires a new explicit start. Explicit close returns the
  interface release result and closes even when release fails. Destruction
  also closes an active reader.

## Pass input to the menus and the match

Include `host/gc_inputs.h` and wrap the selected reader once. Bind the chosen
seats before starting capture. Both seat and port indices are zero based.

~~~cpp
host::gc_usb::Inputs<> inputs(reader);
auto* p1 = inputs.bind(0, 2, 20000);
auto* p2 = inputs.bind(1, 1, 20000);
~~~

This example uses a 20 ms report expiry. Reject a null binding. For one
local player bind only that seat. The reader must outlive `inputs`, which
must outlive all consumers. A changed physical adapter requires a fresh
reader selection and bindings.

Call `inputs.capture(calibration, 2)` once per read on the device thread.
The call feeds both seats from one snapshot. A clean timeout leaves the
original timestamp intact. Expired reports and hot reconnects force a
neutral commit. Reopening a reader also releases both bound seats on the
next capture, even when the old handle returns and the first read times out.
Handle invalid calibration, reader loss or rejected samples
before continuing. No transfer runs inside a sampler.

Feed each selected provider to a `launcher::io::Sampler` for raw menu
controls. During a Legacy match use `host::menu::MappedDevice` between
the provider and its match sampler. During Vanilla play use the original
provider. Never poll both consumers for the same seat at the same time.
The headless integration test covers these input boundaries up through
Legacy match selection and per-player mapping. It does not open a player
window or start physical input.

## Reproduce the isolated Windows x64 check

From the repository root in a Visual Studio x64 developer PowerShell with
Clang on PATH, set $usb to the directory containing libusb.h. In the local
Melee Unlocked source tree it is port/third_party/libusb/libusb.

~~~powershell
$usb = (Resolve-Path "$meleeRoot\port\third_party\libusb\libusb").Path
New-Item -ItemType Directory -Path build/usb-check -Force | Out-Null
clang++ -std=c++20 -fsyntax-only -Wall -Wextra -Werror -DS4_USB_CHECK_NATIVE -Iruntime/ppc "-I$usb" tests/devices/usb_contract.cpp
if ($LASTEXITCODE) { throw "Native USB adapter syntax check failed" }
clang++ -std=c++20 -Wall -Wextra -Werror -O2 -ffp-contract=off -fno-strict-aliasing -Iruntime/ppc "-I$usb" tests/devices/usb_contract.cpp -o build/usb-check/usb_contract.exe
if ($LASTEXITCODE) { throw "Injected USB adapter test build failed" }
& .\build\usb-check\usb_contract.exe
if ($LASTEXITCODE) { throw "Injected USB adapter test failed" }
clang++ -std=c++20 -Wall -Wextra -Werror -Iruntime/ppc "-I$usb" tests/host/gc_reconnect.cpp -o build/usb-check/gc_reconnect.exe
if ($LASTEXITCODE) { throw "GameCube reconnect fixture failed to build" }
& .\build\usb-check\gc_reconnect.exe
if ($LASTEXITCODE) { throw "GameCube reconnect fixture failed" }
dumpbin /dependents build/usb-check/usb_contract.exe
~~~

The first command instantiates the native implementation for type checking.
Only the injected transport is linked into the executable. The tests use
memory-only descriptors, claims, reports and error responses. They exercise
four-port decoding, stale input clearing, timeout bounds, setup failure,
contention, unplug, cleanup, reacquisition, two-player menu selection and
independent early, revised and final samples. Physical driver compatibility,
polling latency and end-to-end device behavior remain unverified.

## Compare switch closure to first visible response

Use a common clock for the physical switch and photodiode. Keep the same PC,
probe, controller, display, refresh, screen position, action and settings.
Vary press phase across the frame. Record every trial, including slow ones.
Keep timestamps and device IDs private. Export one CSV per game with this header.

```
game,revision,capture,probe,controller,display,refresh_mHz,action,trial,press_us,photon_us
```

Use `mu` and `s4`, full lowercase commit IDs, distinct capture IDs, refresh
in millihertz and non-overlapping integer microsecond edges. Number the
same count of presses from 1 in each file, at least 30. A missed response
invalidates the capture. Keep the raw recording for independent review.

```
python tests/devices/latency.py private/mu.csv private/s4.csv
```

Positive deltas mean slower response. Review the median and worst case as
well as the p95 comparison. The histogram uses the shootout format.
The report cannot verify the physical setup. Only after reviewing the raw
captures may a reviewer add `physical: true` and `matchedSetup: true` to
the comparison metrics for the tracker. A higher p95 blocks the check.

### High-refresh response

Capture the same S4 build twice for each action. Keep the controller,
probe, display, game settings and number of trials fixed. Give each run
its own capture ID. Use standard refresh first and 120 Hz or above second.
Repeat at the higher supported display rate. Record actual rates in mHz.

```
python tests/devices/latency.py --refresh private/off.csv private/on.csv
python tests/devices/test_latency.py
```

The report lists every slower statistic in microseconds. Inspect the raw
switch and photon edges and confirm the selected modes independently.
The comparison alone cannot certify device latency or distinct frames.
