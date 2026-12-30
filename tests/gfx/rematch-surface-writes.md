# Rematch surface writes at frame 13144

Starting from c421470 on Windows x64, Intel UHD 630, a headless
replay drawing only 13104-13164 with one warm-up frame did not report
any overwrite. Drawing the earlier match windows as well reproduced
13 rejected CPU invalidations starting at 13144. The retained color
targets were 2048 and 8192 bytes, both tiled, both dirty. Three writes
overlapped the first and ten overlapped the second. Neither screen
received a new image at 13144 even in the isolated run. A rejected
command alone does not establish a visible difference at that frame.

The fix keeps an exact guest snapshot for aligned color surfaces up to
8 KiB. When CPU bytes change, the renderer reads back dirty pixels,
converts them to guest layout and replaces changed 32-byte lines from
guest memory. It drops the cached target only after writing the combined
result to graphics memory. Larger surfaces retain the rejection path.
As elsewhere in GPU memory, a CPU rewrite with identical bytes cannot
be distinguished from no write.

Two other changes avoid rescanning a surface on eviction and zeroing
the valid prefix of a vertex upload before copying over it.

## Verification

With S4_FIXED_COVERAGE=1, `python -B tests/gfx/aperture.py --output`
passed 2463 checks and `python -B tests/gfx/aperture.py --card` passed
7607. The regression draws a red target over blue guest storage, changes
one pixel in each of two separate lines and samples into a second target.
Expected output is 2 green, 14 blue and 48 red pixels.

## Repeat timing

Use the same three windows and local PSQ zero build configuration as
[the previous Vulkan test](direct-draw-review.md), with 60 warm-up
frames per window, fixed coverage, one-third scene scale, wide blending,
a warm pipeline cache and scene clears disabled. Both processes ran
through frame 13763. Both executed 380071 of 380071 draws, with zero
reported command omissions. Final simulation state matched the earlier
reference. The state logs and screen summaries matched each other.
This does not establish pixel parity against Cemu or physical presentation.

| Window | FPS A | FPS B | Over 16.67 ms A | Over 16.67 ms B | p95 A ms | p95 B ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 2673-3190 | 65.65 | 60.19 | 79/518 | 164/518 | 18.96 | 22.53 |
| 5400-6000 | 63.67 | 56.94 | 167/601 | 277/601 | 21.05 | 25.99 |
| 13163-13763 | 56.16 | 57.34 | 364/601 | 322/601 | 21.95 | 21.67 |
| Combined | 61.36 | 58.02 | 610/1720 | 763/1720 | 21.08 | 24.03 |

Each rate uses total measured frames divided by total measured seconds.
Neither run sustained 60 FPS. The last window still needs tighter frame
times. Drawing took 7.20 and 6.87 ms at the median in that window.
These are sampled intervals, not a continuous full match.
