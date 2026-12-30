# Vulkan list submission and GPU memory reads

Based on 2f9f741. [Smash4PC's submission logic](https://github.com/josiahg2502-glitch/Smash4PC/blob/main/runtime/src/gpu/vulkan/draw.cpp#L977-L1027)
inspired the split between native sequential draws and converted draws.
This implementation uses the existing Legacy vertex spans and upload ring.
Native lists preserve the first vertex and instance count. CPU-expanded
lines already start at zero. Both skip building, uploading and binding
an identity index buffer. Converted strips, quads and indexed draws keep
the existing path.

GPU memory tracks each 32-byte line with one valid mask and one lost
mask. A read first checks whether guest bytes have changed. An unchanged
line with missing requested bytes still fails. Fully owned ranges use
a block copy and mixed ranges retain guest bytes outside the valid mask.

With S4_FIXED_COVERAGE=1, run `python -B tests/gfx/aperture.py --output`
and `python -B tests/gfx/aperture.py --card`. CPU passed 2462 checks
and Vulkan passed 7606. New cases cover all 32 partial-write offsets,
loss and recovery, and a nonzero first vertex between converted strips.

## Timed samples on Intel UHD 630

Same headless configuration and three ranges as the
[post-blend timing runs](repeat-match-review.md#timing-after-the-signed-blend-fix).
The final row combines both changes. Each row is one run.

| Variant | 2673-3190 FPS | 5400-6000 FPS | 13163-13763 FPS | Combined FPS | Rematch late / 601 | Rematch p95 ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Prior build, follow-up control | 59.72 | 50.52 | 12.52 | 25.09 | 601 | 129.58 |
| Line masks only | 51.65 | 51.21 | 50.72 | 51.17 | 470 | 28.76 |
| Line masks and direct draws | 50.74 | 49.83 | 51.55 | 50.70 | 530 | 24.90 |

The combined build executed 380071 of 380071 draws and matched the
previous state at 13763. The surface overwrite warning at 13144
remains. In the rematch, the game averaged 11.372 ms, drawing 7.549 ms
and waiting 0.476 ms. Total time averaged 19.397 ms against a 16.667 ms
budget. Across all three windows 1265 of 1720 frames exceeded budget.

The follow-up control had a severe wait spike (10.71 ms per frame
over the card report versus 0.38 ms with both changes). Its cause is
unknown. Do not infer a speedup from that comparison. Previous control
runs averaged 54.87-55.15 FPS overall and 47.62-48.80 in the rematch.
The new run is slower overall than those earlier runs. A consistent
performance gain and stable 60 FPS remain unproven.

## Native-size rematch probe

Run the same input through 13349 with fixed coverage, scene clears
disabled, no scaling, and `--draw both --frames 13350 --from 13349
--draw-from-to 13349-13349 --warm-up 0 --pictures 13349`. All 249
draws were issued. CPU and Vulkan agreed on all 234 comparable draws.
The TV and GamePad bitmaps were each byte-identical to the earlier
signed-blend reference. The frame logs differed only in the revision
field. This checks one frame, with no Cemu or physical display comparison.

Next isolate the CPU invalidation of a previously drawn color surface
at 13144 in the scanout INVALIDATE handler. Verify the affected range
and the next sampling operation before changing ownership rules.
