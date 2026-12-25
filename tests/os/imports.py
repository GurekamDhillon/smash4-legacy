"""Writes the import sections for the system functions and variables the guest declares."""
import re, sys
text = open(sys.argv[1]).read().split("#define API")[1]
names = re.findall(r"API\([^,]+, (\w+),", text) + ["OSReport", "OSVReport", "OSTicksToCalendarTime", "OSCalendarTimeToTicks"]
data = {"MEMAllocFromDefaultHeapEx": 4, "MEMAllocFromDefaultHeap": 4, "MEMFreeToDefaultHeap": 4, "__gh_FOPEN_MAX": 4, "_iob": 1600, "__atexit_cleanup": 4, "__cpp_exception_init_ptr": 4, "__cpp_exception_cleanup_ptr": 4}
for n in names:
    if n != "r":
        print('  .section .fimport_coreinit, "ax", @progbits\n  .globl %s\n  .type %s, @function\n%s: .space 8\n  .size %s, 8' % (n, n, n, n))
for n, size in data.items():
    print('  .section .dimport_coreinit, "aw", @progbits\n  .globl %s\n  .type %s, @object\n%s: .space %d\n  .size %s, %d' % (n, n, n, size, n, size))
print('  .section .note.GNU-stack, "", @progbits')
