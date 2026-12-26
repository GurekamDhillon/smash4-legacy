"""Make a private build overlay. The generated cache remains the control."""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
import hashlib
import json
from pathlib import Path
import re

IMAGE = "a4cc56d89726c480637c20bea992a9afe8ee9ad9"
CONTROL = "b71418a6bb6bd3b0271ea893cc4d45d1a234be902cee9de9a4042c426704eaaf"
UNIT = "code_0002.cpp"
OPS = {
    "0200F628": "read_float", "0200F648": "write_float",
    "0200F73C": "add_float", "0200F764": "sub_float", "0200F78C": "mul_float",
    "0200F7F0": "read_word", "0200F810": "write_word",
    "0200F8F8": "increment", "0200F920": "decrement",
    "0200F948": "add", "0200F970": "subtract", "0200F998": "multiply", "0200F9C0": "divide",
}
DEFINITION = re.compile(r"^void f_([0-9A-F]{8})\(ppc::Context& __restrict [^\n]+\n.*?^\}", re.S | re.M)


def overlay(text):
    control, native, entries = [], [], []
    seen = set()

    def replace(match):
        address = match[1]
        if address not in OPS:
            return match[0]
        if address in seen:
            raise ValueError("duplicate slot definition " + address)
        seen.add(address)
        op = "sourceport::Op::" + OPS[address]
        symbol = "f_" + address
        control.append(match[0])
        native.append(f"void {symbol}(ppc::Context& __restrict c, uint8_t* __restrict m) {{\n"
                      f"  sourceport::slot<{op}>(c, m);\n}}")
        entries.append(f'  {{"{address}", {op}, baseline::{symbol}, port::{symbol}}},')
        return native[-1]

    transformed = DEFINITION.sub(replace, text)
    if seen != OPS.keys():
        raise ValueError("missing slot definitions " + str(sorted(OPS.keys() - seen)))
    originals = "\n".join(control)
    if hashlib.sha256(originals.encode()).hexdigest() != CONTROL:
        raise ValueError("slot control changed, revalidate before substituting")
    heading = '// Private build output. Do not distribute.\n#include "slot_bank.h"\n'
    comparison = "\n".join([heading, '#include "compare.h"', 'namespace baseline {', originals,
                            '}', 'namespace port {', *native, '}', 'int main() {',
                            '  const Pair cases[] = {', *entries, '  };', '  return compare(cases);', '}'])
    return heading + transformed, comparison + "\n"


def prepare(generated, out):
    generated, out = generated.resolve(), out.resolve()
    if out == generated or generated in out.parents:
        raise ValueError("keep the build overlay outside the generated cache")
    if json.loads((generated / "report.json").read_text(encoding="utf-8"))["sha1"] != IMAGE:
        raise ValueError("source slots require the checked US update")
    unit, test = overlay((generated / UNIT).read_text(encoding="utf-8"))
    out.mkdir(exist_ok=True, parents=True)
    for name, body in [(UNIT, unit), ("compare.cpp", test)]:
        target = out / name
        if target.is_symlink() or target.resolve().parent != out:
            raise ValueError("unexpected build output link")
        temporary = target.with_suffix(".tmp")
        with temporary.open("x", encoding="utf-8", newline="\n") as stream:
            stream.write(body)
        temporary.replace(target)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--generated", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    prepare(args.generated, args.out)
