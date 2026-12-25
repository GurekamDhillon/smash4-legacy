"""Cuts Dolphin's CPU state and interpreter headers down to what the test needs, from a checkout.
Same steps as Smash4PC tests/CMakeLists.txt (MIT, LICENSE-smash4pc.txt)."""
import pathlib, sys
core, here, out = map(pathlib.Path, sys.argv[1:])
h = (core / "Core/PowerPC/Interpreter/Interpreter.h").read_text()
for a, b in ((" : public CPUCoreBase", ""), (" override;", ";"), ("private:", "public:")):
    h = h.replace(a, b)
(out / "Core/PowerPC/Interpreter/Interpreter.h").write_text(h)
p = (core / "Core/PowerPC/PowerPC.h").read_text()
state = p[p.index("// TLB cache"):p.index("#ifdef _M_X86_64\n#ifdef __GNUC__")]
macros = p[p.index("// Easy register access macros."):p.index("void RoundingModeUpdated")]
state = state.replace("InstructionCache iCache;", "NoopCache iCache;").replace("Cache dCache;", "NoopCache dCache;")
(out / "Core/PowerPC/PowerPC.h").write_text(
    (here / "PowerPC.h.in").read_text().replace("@powerpc_state@", state).replace("@powerpc_macros@", macros))
