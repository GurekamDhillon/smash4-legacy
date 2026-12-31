# Paired runtime correctness check

The historical loop fixture uses the scalar transfer implementation at
9285d82. The checkout at e86620c includes the paired transfer change from
f70f3f2. The historical build plan caught this difference before use.
Keep that plan pinned. An isolated copy of the original runtime matched
the original input digests, including line endings. The two runtime
versions share identical headers and conversion tables.

On Windows x64, compile the same local loop harness against each runtime
with Clang 23.1.7, C++20, -O3, x86-64-v3, floating point contraction off,
strict aliasing disabled and S4_CHECK_RETURNS enabled. Compare the
original loop with forwarding only, specialized transfers only and the
combination. Check the recorded state before and after a poll can change
which path is valid. Include aliased data, invalid ranges, second-lane
faults, quantization changes and page crossings.

| Result per runtime | Count |
|---|---:|
| Cases | 221 |
| Comparisons against the original loop | 663 |
| Guarded iterations | 2,043 |
| Fallback iterations | 1,014 |
| Poll cases | 21 |
| Fault cases | 55 |

A separate build recorded the control trace for each case. Compare byte
length and SHA-256 for each trace across the two runtimes. The traces
cover CPU state, dirty flags, memory windows, mapped accesses and poll
snapshots. All 221 matched over 182,570,916 bytes per runtime. Fault
expectations were checked independently in each executable.

This tests a single isolated loop. It does not time a correction, qualify
the historical benchmark or prove a speedup. Keep the title-derived loop,
objects, executables, traces and game data private. The next performance
test still needs a quiet host and a matched build for all seven steps.
