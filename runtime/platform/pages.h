// Big blocks of zeroed memory from the system. SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
namespace platform {
void* map_pages(size_t bytes);              // nullptr when there is not enough address space
void protect_pages(void* at, size_t bytes); // any access stops the program: used under thread stacks
size_t page_size();
}
