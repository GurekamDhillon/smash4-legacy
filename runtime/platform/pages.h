// Big blocks of zeroed memory from the system. SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
namespace platform {
void* map_pages(size_t bytes);              // nullptr when there is not enough address space
#ifdef _WIN32
// A reservation has a stable address but no committed pages until first use.
void* reserve_pages(size_t bytes);
bool commit_pages(void* at, size_t bytes);
#endif
void protect_pages(void* at, size_t bytes); // any access stops the program: used under thread stacks
size_t page_size();
}
