# For Claude

## Current coverage • 29 December 2026

Use [START](docs/agents/START.md) for ownership. Seimy keeps graphics and takes every remaining Peace and T26 check listed in [SEIMY](docs/agents/SEIMY.md). Hero handles all other work and final integration. Preserve existing branches, credits, approvals and opt-outs. Peace and T26 can link existing work and should hold duplicate implementation unless reassigned.

Follow [team coordination](AGENTS.md) for the shared port. If asked to stop, stop immediately. During active work run `python tools/agent_sync.py` at session start and before crossing team boundaries or handing off. Use the current role guide and later decisions in docs/VISION.md. The original plan's single-agent sequence below is historical. Preserve Seimy's directives on her assignments.

Read `docs/PLAN.md` first, then `docs/PROGRESS-2026-12-24.md`. The task list in the plan is the order of work.

- Do only the task Seimy asks for. Show the proof before starting the next one.
- Section 2 of the plan is decided. Do not change it without asking Hero.
- At a STOP, or when a check fails, say so plainly. Do not work around it.
- Never commit or upload game files, generated C++, `stats.json` or ripped textures. They live in `private/`. Run `python tests/test_no_game_files.py` before every push.
- Every Melee number comes from the disc or the decomp, with a note saying where.
- No fast-math. Build with `-ffp-contract=off`.
- Read the game straight from the `.wua`. Do not unpack all of it: disk space is short.
- Talk to Seimy in Spanish. Messages for Hero are in English.
- Do the work for Seimy in the background. Do not take over the mouse or keyboard.

Before Task 5, run `tools/check_symtab.py` on `cross_f.rpx`. If the symbol table has sized functions, their boundaries do not need to be guessed.
