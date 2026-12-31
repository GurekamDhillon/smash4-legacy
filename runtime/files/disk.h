// The save data, as a small disk inside guest memory: going back also undoes what the game wrote.
// The real folder on the PC changes only in store(), which the host calls once those frames are final.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <string>

namespace ppc { struct Context; }
namespace disk {
constexpr uint32_t BASE = 0x08000000, SIZE = 0x08000000;   // between the game's code and its data; unused by it
constexpr uint32_t NODES = 2048, ROOT = 0;
enum : uint32_t { NONE = 0, FILE_ = 1, FOLDER = 2 };

void format(ppc::Context& c);
uint32_t kind(uint32_t node);
uint32_t size(uint32_t node);
std::string name(uint32_t node);
int find(uint32_t folder, const std::string& name);        // -1: not there
int next(uint32_t folder, uint32_t from);                  // the folder's first entry numbered `from` or more
int create(ppc::Context& c, uint32_t folder, const std::string& name, uint32_t kind);   // -1: no room
bool resize(ppc::Context& c, uint32_t node, uint32_t size);     // false: no room. New bytes are zero
uint32_t data(uint32_t node);                              // guest address of its bytes
bool remove(ppc::Context& c, uint32_t node);
bool move(ppc::Context& c, uint32_t node, uint32_t folder, const std::string& name);
uint32_t room();
bool good_name(const std::string& name);                   // can be a file name on every system

// Each direct child directory of ROOT is a separate save quota. Call resize
// before an in-place write too, so the previous data survives until commit.
uint32_t quota(uint32_t node);
void flushed(ppc::Context& c, uint32_t folder);
void rollback(ppc::Context& c, uint32_t folder);
bool pending();
// Read-only mounts import a snapshot into guest memory. They never create a
// directory or marker, and store() cannot write guest changes back to them.
bool load(ppc::Context& c, const char* folder, std::string& problem, bool read_only = false);
bool store(std::string& problem);
}  // namespace disk
