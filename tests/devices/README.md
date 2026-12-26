# Opt-in GameCube adapter input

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
dumpbin /dependents build/usb-check/usb_contract.exe
~~~

The first command instantiates the native implementation for type checking.
Only the injected transport is linked into the executable. The tests use
memory-only descriptors, claims, reports and error responses. They exercise
port decoding, stale input clearing, timeout bounds, setup failure, contention,
unplug, cleanup and reacquisition. Physical driver compatibility, polling
latency and end-to-end device behavior remain unverified.
