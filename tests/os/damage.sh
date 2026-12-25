#!/bin/sh
# Damaged archives must give a message, never a crash or wrong data.   damage.sh <run> <image> <pads> <quit> <own> <game.wua>
set -eu
t=$(mktemp -d); wua=$6; crashed=0; refused=0; same=0
python3 - "$wua" "$t" <<'P'
import pathlib, random, struct, sys
d = pathlib.Path(sys.argv[1]).read_bytes(); t = pathlib.Path(sys.argv[2]); r = random.Random(1)
(t / "00").write_bytes(d[:len(d) // 2]); (t / "01").write_bytes(b""); (t / "02").write_bytes(d + b"x")
parts = [struct.unpack(">QQ", d[len(d) - 144 + i * 16:len(d) - 128 + i * 16]) for i in range(4)]
for i in range(3, 40):                                   # one wrong byte: in the blocks, their list, the names or the tree
    b = bytearray(d); at, n = parts[i % 4]; k = at + r.randrange(n); b[k] ^= 1 << r.randrange(8); (t / ("%02d" % i)).write_bytes(b)
P
for f in "$t"/[0-9][0-9]; do
  set +e; "$1" "$2" 1 $3 $4 $5 check "$f" "$f-saves" > "$t/out" 2>&1; code=$?; set -e
  case $code in 0) same=$((same + 1));; 1|2|3) refused=$((refused + 1));; *) crashed=$((crashed + 1)); echo "code $code on $(basename "$f")";; esac
done
rm -r "$t"
echo "40 damaged archives: $refused noticed, $same with no effect on what was read, $crashed crashes"
[ $crashed = 0 ]
