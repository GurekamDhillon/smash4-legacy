"""Writes the import sections for the system functions and variables the guest declares."""
import re, sys
whole = open(sys.argv[1]).read()
names = re.findall(r"API\([^,]+, (\w+),", whole.split("#define API")[1])
names += [n for n in ("OSReport", "OSVReport", "OSTicksToCalendarTime", "OSCalendarTimeToTicks") if n in whole]
data = {"MEMAllocFromDefaultHeapEx": 4, "MEMAllocFromDefaultHeap": 4, "MEMFreeToDefaultHeap": 4, "__gh_FOPEN_MAX": 4, "_iob": 1600, "__atexit_cleanup": 4, "__cpp_exception_init_ptr": 4, "__cpp_exception_cleanup_ptr": 4}
SOCKETS = """bind freeaddrinfo getaddrinfo gethostbyname getsockname htonl htons inet_ntoa inet_pton mw_socket ntohl ntohs recv recvfrom select send sendto
    sendto_multi set_resolver_allocator setsockopt shutdown socket_lib_finish socket_lib_init socketclose socketlasterr""".split()
def module(n):
    space = re.search(r"__Q\d_2nn(\d)(\w+)", n)       # a C++ name says its library: Finalize__Q2_2nn3actFv is in nn_act
    if space:
        name = "nn_" + space[2][:int(space[1])]
        return "nn_olv2" if name == "nn_olv" else name
    if n in SOCKETS or n.startswith("NSSL"):
        return "nsysnet"
    if n.startswith("ACP"):
        return "nn_acp"
    if n.startswith(("WBC", "WENC")):
        return "padscore"
    for start, m in (("SAVE", "nn_save"), ("GX2", "gx2"), ("VPAD", "vpad"), ("KPAD", "padscore"), ("WPAD", "padscore"), ("HPAD", "nn_hpad"), ("ProcUI", "proc_ui"), ("AX", "snd_core"), ("MIX", "snd_user"),
                     ("AOC_", "nn_aoc"), ("TEMP", "nn_temp"), ("__sti___11_uds", "nn_uds"), ("curl_", "nlibcurl"), ("mw_curl", "nlibcurl")):
        if n.startswith(start):
            return m
    return "coreinit"
for n in names:
    if n != "r":
        print('  .section .fimport_%s, "ax", @progbits\n  .globl %s\n  .type %s, @function\n%s: .space 8\n  .size %s, 8' % (module(n), n, n, n, n))
for n, size in data.items():
    if n in whole:
        print('  .section .dimport_coreinit, "aw", @progbits\n  .globl %s\n  .type %s, @object\n%s: .space %d\n  .size %s, %d' % (n, n, n, size, n, size))
print('  .section .note.GNU-stack, "", @progbits')
