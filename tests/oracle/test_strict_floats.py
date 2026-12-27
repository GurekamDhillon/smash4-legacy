"""Small controls without any Dolphin or game tables."""
from pathlib import Path
import sys
import unittest
sys.path.insert(0, str(Path(__file__).resolve().parent))
from strict_floats import coefficients, flags


class StrictTests(unittest.TestCase):
    def test_flags(self):
        core = "clang++ -O3 -c a.cpp -o a.o"
        self.assertEqual(flags(core), "missing")
        strict = core + " -ffp-contract=off"
        self.assertEqual(flags(strict), "off")
        for option in ["-Ofast", "-ffast-math", "-ffp-contract=fast", "/fp:fast",
                       "-funsafe-math-optimizations", "@unknown.rsp", "-mllvm fast"]:
            self.assertEqual(flags(strict + " " + option), "unknown")

    def test_tables(self):
        def record(name, values):
            return name + " = {" + ", ".join(map(str, values)) + "};\n"
        source, target = "", ""
        for op in ("fres", "frsqrte"):
            source += record(op + "_expected", [x for i in range(32) for x in (i, 100 + i)])
            flip = op == "frsqrte"
            order = [(i ^ 16 if flip else i) for i in range(32)]
            target += record(op + "_expected_base", order)
            target += record(op + "_expected_dec", [-(i+100) if flip else i+100 for i in order])
        self.assertEqual(coefficients(target, source), {"fres": 32, "frsqrte": 32})
        self.assertEqual(coefficients(target.replace("-116,", "-117,", 1), source)["frsqrte"], 31)
        with self.assertRaises(ValueError):
            coefficients(target, source + source)


if __name__ == "__main__":
    unittest.main()
