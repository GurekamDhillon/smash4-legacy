# runtime

Our Wii U system layer: scheduler, graphics, sound and input.

- `ppc/`: the processor. Registers, memory, and what each instruction does. Done in Task 5.
- The rest starts in Task 6. Read the threading rule in section 6 of the plan first.

`ppc/` needs these from Task 6: `fatal`, `call`, `set_function`, `lookup`, `loop_poll`, `spr_read`,
`spr_write` and `region`. `tests/program/host.cpp` has the smallest working version.
