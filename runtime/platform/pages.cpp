// SPDX-License-Identifier: GPL-3.0-or-later
#include "pages.h"
#ifdef _WIN32
#include <windows.h>
namespace platform {
void* map_pages(size_t bytes) { return VirtualAlloc(nullptr, bytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE); }
void* reserve_pages(size_t bytes) { return VirtualAlloc(nullptr, bytes, MEM_RESERVE, PAGE_NOACCESS); }
bool commit_pages(void* at, size_t bytes) { return at && VirtualAlloc(at, bytes, MEM_COMMIT, PAGE_READWRITE) == at; }
void protect_pages(void* at, size_t bytes) { DWORD old; VirtualProtect(at, bytes, PAGE_NOACCESS, &old); }
size_t page_size() { SYSTEM_INFO i; GetSystemInfo(&i); return i.dwPageSize; }
}
#else
#include <sys/mman.h>
#include <unistd.h>
#ifndef MAP_NORESERVE
#define MAP_NORESERVE 0
#endif
namespace platform {
void* map_pages(size_t bytes) {
  void* p = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
  return p == MAP_FAILED ? nullptr : p;
}
void protect_pages(void* at, size_t bytes) { mprotect(at, bytes, PROT_NONE); }
size_t page_size() { return (size_t)sysconf(_SC_PAGESIZE); }
}
#endif
