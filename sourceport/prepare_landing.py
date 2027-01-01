# SPDX-License-Identifier: GPL-3.0-or-later
"""Build two optional, local-only landing adapters for the v304 host."""
import argparse
import hashlib
from pathlib import Path

PINS = {
    "code_0002.cpp": "cd30744a318d4ad53c9d574bdc40d6c4442a0c116fcd44c1ecfca146ddc3ee45",
    "code_0524.cpp": "0698769ff80a20df746ff0fe32aecd3755590702c6365173fcf69475f6da8f04",
}
DECLARATIONS = """namespace driver::neutral {
void query(unsigned,unsigned,unsigned);
void commit(unsigned,unsigned,unsigned);
void adjust(unsigned,unsigned,double&);
}
"""


def replace_once(source, function, old, new):
    start = source.index("void f_" + function + "(ppc::Context& __restrict c, uint8_t* __restrict m) {")
    end = source.index("\n}", start)
    body = source[start:end]
    if body.count(old) != 1:
        raise ValueError(f"unexpected code in {function}")
    return source[:start] + body.replace(old, new) + source[end:]


def instrument(name, data):
    if hashlib.sha256(data).hexdigest() != PINS[name]:
        raise ValueError(f"{name} differs from the tested v304 program")
    text = data.decode("utf8")
    if name == "code_0002.cpp":
        for fn, ret, selector, callback in (
            ("0200E898", "200EED8", "2100000d", "query(c.r[31], key, c.r[3])"),
            ("0200E898", "200EBD0", "11000002", "query(c.r[31], key, c.r[3])"),
            ("0200F470", "200F508", None, "adjust(c.r[30], key, c.f[1].ps0)"),
        ):
            call = f"c.lr = 0x{ret}u; ppc::call(c, m, c.ctr & ~3u); ppc::returned(c, 0x{ret}u);"
            guard = (f"key==0x{selector}u" if selector is not None
                     else "key>=0x300001cu && key<=0x3000020u")
            hooked = ("{ const unsigned key=c.r[4]; " + call +
                      f" if ({guard}) driver::neutral::{callback};" + " }")
            text = replace_once(text, fn, call, hooked)
    else:
        store = "ppc::st16(c, m, (c.r[31] + 160u), c.r[3]);"
        text = replace_once(text, "02E882AC", store, store +
                            " driver::neutral::commit(c.r[31],ppc::ld32(c,m,c.r[31]+180u)>>16,c.r[3]);")
    return (DECLARATIONS + text).encode("utf8")


def prepare(source, folder):
    if source.resolve() == folder.resolve():
        raise ValueError("the original program must remain unchanged")
    files = {name: instrument(name, (source / name).read_bytes()) for name in PINS}
    folder.mkdir(parents=True, exist_ok=True)
    for name, data in files.items():
        output = folder / name
        temp = output.with_suffix(".tmp")
        with temp.open("xb") as stream:
            stream.write(data)
        temp.replace(output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--generated", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()
    prepare(args.generated, args.out)
