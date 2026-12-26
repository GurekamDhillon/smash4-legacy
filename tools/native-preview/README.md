# Native visual test | Seimy to Hero

The full USA archive reached a two-player match on Windows x64 using the optional CPU preview. The baseline is [seimy/next at cd69310](https://github.com/seiiimy/smash4-legacy/tree/cd69310e282adf82c08a50cfd5f8316dee85d983). The build script applies the diagnostic changes to private copies of runtime sources.

## Reproduce the run

1. Use a local boot build configured with Ninja and the owner's own USA base and v304 update. The tested build directory is `private/complete`, with generated code at -O0. Keep all generated files under private/. It includes no generated game code, executable, archive, raw logs, screenshots or saved states.
2. From the repository root in the x64 Visual Studio developer shell with LLVM 23, Python 3.12 Git and Ninja on PATH, build the separate diagnostic as follows.

~~~powershell
python tools/native-preview/build_preview.py private/complete
~~~

3. From `private/complete`, run the viewer below with the archive path as its argument. It launches a scripted match, creates a new local output directory, and displays sampled frames. The first capture takes several minutes. Closing the viewer stops the test.

~~~powershell
python ../../tools/native-preview/replay.py "<path to your local .wua>"
~~~

To test without opening a window, use a fresh output directory. The following example assumes the working directory is `private/complete` and the archive path is in the WUA environment variable.

~~~powershell
$env:S4_PREVIEW="1500 1900 2760 2940 3000 3050 3100 3160 3230 3520"
./build/game/cpu-preview.exe --image generated/image.bin --game "$env:WUA" --script ../../tools/native-preview/GamePad-Pro.txt --frames 3650 --log preview-frames.txt
~~~

The executable writes BMP files to `screens` in the current directory. Compare independent runs in different directories. The initial menu appears at sampled frame 1500, selection at 1900, and GO at 2940. Luigi and Meta Knight appear with the clock at 1:59.38, then 1:57.55 at 3050 and 1:55.71 at 3160. Each number is the zero-based simulation frame. Screenshots are private.

## Scope for review

Eight samples produced an image in this test. Frames 3230 and 3520 after a Plus input at 3190 yielded zero nonblack pixels. These are failed samples. The viewer labels the frame it is showing and leaves the last successful capture on screen. There is no continuous real-time output. Both fall in paused stretches. The mesh path only accepted a camera looking straight ahead, within about 8 degrees, and the pause camera is tilted. `mesh.h` now accepts any perspective camera. `tests/preview/run.py` checks this with synthetic cameras. It still has to be confirmed on the game with the command below. The single-frame observer does not yet preserve earlier offscreen passes or GPU surface history.

- The CPU observer forwards commands to the existing hash sink. It observes the previous frame for bindings, clears its own image and depth buffer, and renders requested frames from draw packets on the guest thread. It never writes pixels to guest memory. It uses the renderer headers as they were at 17b258d, so its pictures stay comparable, and does not benefit from later work in `runtime/gfx/`. The original TV and GamePad memory counters still report zeros.
- The preview extends the existing shader interpreter, texture decoding, alpha blending and CPU geometry path. It uses observed vertex layouts, matrix slots and bone weights. Matching streamed buffers by vertex count is heuristic. The preview uses simplified lighting and fixed projection assumptions. It skips unsupported passes, including some full-screen effects. Missing textures can appear gray. It cannot establish Cemu fidelity, continuous playback, 60 fps, low latency or rollback acceptance.
- The runtime now treats a uniform at location minus one as "this shader has no such uniform", so the preview no longer needs its own rule for it. The preview still reserves 4 MiB for each host fiber instead of 512 KiB. Retest that change independently before merging. The alternate Ninja file leaves the ordinary headless executable alone.
- This preview is for trusted local builds. Keep it isolated while reviewing shader bounds, stream bindings and save-state compatibility. No online or hardware controller acceptance is claimed. The original source license applies.

## Checking the pause

~~~powershell
python tools/native-preview/check_pause.py private/complete "$env:WUA"
~~~

It rebuilds the preview, plays the two scripts side by side in the background, and samples paused and unpaused frames in both. For every sample it prints how many draws were left out and why. Frames 2940 and 3160 must stay equal to earlier pictures. Results stay in `private/pause-check-*`.

## Comparing runs

From two fresh private directories, use absolute paths to the executable, image and input script. Set the same S4_PREVIEW list as above, pass --log frames.txt and capture both output streams in console.txt. Keep each screens directory with its logs. From the repository root run the following command.

~~~powershell
python tools/native-preview/verify_native.py private/run-a private/run-b
~~~

The comparison checks reproducibility and lists missing images even if both runs agree. samples.csv records the original observations, before the camera change. New runs should show a picture at 3230 and 3520.
