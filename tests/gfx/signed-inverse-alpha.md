# Signed inverse source alpha

A signed RGB10A2 target used source weight one and destination weight
one minus source alpha. With source alpha -1 the Vulkan path doubled
the background. The CPU caps normalized blend weights at one. For
this RGB-only equation, bound the input after the guest alpha test.
Keep alpha writes, alpha-to-mask and other blend equations unchanged.
The shader key includes the affected target mask.

On Windows x64 with Intel UHD 630, the new synthetic test failed on
the previous Vulkan path. With the fix, 2425 CPU and 7569 Vulkan
checks passed. Both real probes used native resolution, experimental
fixed coverage and no scene clears, based on 21123ad plus this fix.

| Frame | Warm-up | Draws issued | CPU/Vulkan comparisons | Differences above threshold |
| --- | ---: | ---: | ---: | ---: |
| 13349 | 0 | 249/249 | 234 | 0 |
| 13351 | 2 | 747/747 | 234 | 0 |

Previously frame 13349 draw 205 had 69.91% of one intermediate target
above threshold. The comparator stops after the first visible mismatch
per frame, so fixing one can increase the comparison count. Thresholds
are unchanged. Both probes exited successfully, reported zero missing
system functions and preserved the earlier simulation states.
These samples do not establish console accuracy or sustained frame rate.
