# Seven-frame correction measurements

These are headless diagnostics on incomplete title content. Both controllers changed state in every measured trial. No live match, display, sound device, remote PC or release credit is claimed.

The optimized Windows WATCH build at 7b842f5 was checked against a separate 10,780-frame run at 45ec3d8. The reference repeated seven frames every 600 frames, with zero differences in 17 restores. The reader required explicit cross-revision comparison. The table uses nearest-rank restore plus seven simulation steps, excluding captures and hashing.

| Starting ticks | Attempts per player and start | Matched points | Minimum | Median | Worst | Steps alone at least 12 ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 3000, 3060, 3120 | 3 | 144 | 59.19 ms | 70.84 ms | 83.64 ms | 18/18 |
| 10650, 10710, 10770 | 2 | 96 | 95.32 ms | 121.09 ms | 259.16 ms | 12/12 |

Each trial compares seven corrected outputs and the following advance. Repeated trials reuse the same starts. The diagnostics ran at below-normal priority with overlapping work. The timing difference between intervals is insufficient to attribute the cost to a particular game event. Compare isolated runs before estimating a speedup.

For reproduction, follow [the profiling guide](PROFILING.md) with the same two-controller route, stride 60, three windows, and the repeat count in the table. The reference must cover every sampled frame and include its restore summary. Keep all private inputs and title logs off the repository.

## Hardware math trial

A second experiment compared the optimized executable reporting f05a8df against a private relink with hardware FMA enabled for two floating-point-heavy compilation units (819 and 820). Both kept automatic contraction disabled. Order was candidate, stock, stock, candidate. Each run covered the first three starts above with four attempts per player per start. All 768 sampled points matched the same independent reference. All 96 trials missed the target.

The four medians were 76.54, 75.08, 102.26 and 86.66 ms respectively. Pooled nearest-rank medians were 80.91 ms for the candidate and 84.05 ms for stock. The paired ordering reversed and background load varied, so this does not establish a reproducible improvement. The candidate remains private and the portable default is unchanged.
