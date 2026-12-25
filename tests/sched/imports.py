"""Lists the system calls a test program declares."""
import re, sys
text = open(sys.argv[1]).read()
for line in text.splitlines():
    if line.startswith("extern"):
        for name in re.findall(r"extern [\w ]+?[ *](\w+)\(", line):
            if name != "lock_add":
                print(name)
