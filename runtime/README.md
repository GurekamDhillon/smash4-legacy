# runtime

Our Wii U system layer: scheduler, graphics, sound and input.

- `ppc/`: the processor. Registers, memory, and what each instruction does. Done in Task 5.
- `sched/`: the scheduler and the console's locks and queues.
- `state/`: save and load for rollback.
- `platform/`: memory from Windows, Linux or Mac.

Read the threading rule in section 6 of the plan, and [docs/TASK-6.md](../docs/TASK-6.md), before changing any of it.

**Rule for system functions.** They run on a game thread, whose stack can be put back to an older version. When
such a function waits, it must not own heap memory (`std::string`, `std::vector`), hold a host lock or have a file
half read. State that matters goes in guest memory or `sched::State`. Never read a clock.
