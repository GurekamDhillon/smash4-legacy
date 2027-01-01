// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone. Run from a scratch directory. No title files or device required.
// clang++ -std=c++20 -Iruntime/ppc tests/driver/save_snapshot.cpp runtime/files/disk.cpp -o save_snapshot
#include "../../runtime/files/content.h"
#include "../../runtime/files/disk.h"
#include "../../runtime/os/os.h"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>

namespace fs = std::filesystem;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "save snapshot check failed at %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

// Supply only guest memory, a bounded bump allocator and exact ASCII names.
// All host I/O, journaling, load, flush and store come from the real disk.cpp.
namespace {
std::array<uint8_t, 2 << 20> ram{};
uint32_t cursor;
ppc::Context cpu{};
}
namespace content {
bool same_name(const std::string& a, const std::string& b) { return a == b; }
}
namespace ppc {
uint8_t* span(uint32_t address, uint32_t bytes, bool) {
    const uint32_t offset = address - disk::BASE;
    CHECK(offset <= ram.size() && bytes <= ram.size() - offset);
    return ram.data() + offset;
}
}
namespace os {
uint32_t rd32(uint32_t a) {
    const auto* p = ppc::span(a, 4, false);
    return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
}
void wr32(uint32_t a, uint32_t v) {
    auto* p = ppc::span(a, 4, true);
    for (unsigned i = 0; i < 4; ++i) p[i] = uint8_t(v >> (24 - 8 * i));
}
void wr64(uint32_t a, uint64_t v) { wr32(a, uint32_t(v >> 32)); wr32(a + 4, uint32_t(v)); }
void fill(Context&, uint32_t a, uint8_t v, uint32_t n) { std::memset(ppc::span(a, n, true), v, n); }
void copy(Context&, uint32_t to, uint32_t from, uint32_t n) {
    std::memmove(ppc::span(to, n, true), ppc::span(from, n, false), n);
}
uint32_t heap_create(Context&, uint32_t at, uint32_t, uint32_t) { cursor = at; return at; }
uint32_t heap_alloc(Context&, uint32_t, uint32_t n, int32_t align) {
    CHECK(align > 0);
    const uint32_t p = (cursor + uint32_t(align) - 1) & ~uint32_t(align - 1);
    ppc::span(p, n, true);
    cursor = p + n;
    return p;
}
void heap_free(Context&, uint32_t, uint32_t) {}
[[noreturn]] void stop(Context&, const char*) { std::abort(); }
}

namespace {
const fs::path root = "snapshot-test-work";
const fs::path profile = root / "profile";
const fs::path leaf = profile / "common" / "save_data" / "sample.bin";
constexpr auto marker = "smash4-legacy-saves.txt";
std::string problem;

std::string bytes(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    CHECK(in.good());
    return {std::istreambuf_iterator<char>(in), {}};
}
auto tree() {
    std::map<fs::path, std::pair<fs::file_time_type, std::string>> result;
    // Directory timestamps can settle after child creation on Windows.
    // Compare entry names, types, file contents and file modification times.
    for (const auto& e : fs::recursive_directory_iterator(root))
        result.emplace(e.path(), e.is_directory() ? std::make_pair(fs::file_time_type{}, std::string("D")) :
                                                   std::make_pair(fs::last_write_time(e.path()), "F" + bytes(e.path())));
    return result;
}
uint32_t child(uint32_t parent, const char* name, uint32_t kind) {
    const int n = disk::find(parent, name);
    CHECK(n > 0 && disk::kind(n) == kind);
    return uint32_t(n);
}
void write(uint32_t node, const std::string& s) {
    CHECK(disk::resize(cpu, node, uint32_t(s.size())));
    std::memcpy(ppc::span(disk::data(node), disk::size(node), true), s.data(), s.size());
}
std::string read(uint32_t node) {
    return {reinterpret_cast<const char*>(ppc::span(disk::data(node), disk::size(node), false)), disk::size(node)};
}
void rejected(const fs::path& path) {
    const auto before = tree();
    disk::format(cpu);
    problem.clear();
    CHECK(!disk::load(cpu, path.string().c_str(), problem, true) && !problem.empty());
    disk::flushed(cpu, disk::ROOT);
    CHECK(!disk::pending());
    CHECK(disk::store(problem));
    CHECK(tree() == before);
}
}

int main() {
    CHECK(fs::create_directory(root));  // never reuse existing files
    rejected(root / "absent");
    CHECK(fs::create_directory(profile));
    disk::format(cpu);
    CHECK(disk::load(cpu, profile.string().c_str(), problem, true));
    CHECK(disk::create(cpu, disk::ROOT, "common", disk::FOLDER) > 0);
    disk::flushed(cpu, disk::ROOT);
    CHECK(!disk::pending() && disk::store(problem) && fs::is_empty(profile));

    // A writable control must really create the marker, folders and bytes.
    disk::format(cpu);
    CHECK(disk::load(cpu, profile.string().c_str(), problem));
    CHECK(fs::is_regular_file(profile / marker));
    const int q = disk::create(cpu, disk::ROOT, "common", disk::FOLDER);
    CHECK(q > 0);
    const int dir = disk::create(cpu, q, "save_data", disk::FOLDER);
    CHECK(dir > 0);
    const int file = disk::create(cpu, dir, "sample.bin", disk::FILE_);
    CHECK(file > 0);
    const std::string initial("A\0BC", 4);
    write(file, initial);
    disk::flushed(cpu, q);
    CHECK(disk::pending() && !fs::exists(leaf));
    CHECK(disk::store(problem) && !disk::pending() && bytes(leaf) == initial);

    const auto before = tree();
    disk::format(cpu);
    CHECK(disk::load(cpu, profile.string().c_str(), problem, true));
    CHECK(!disk::pending() && disk::find(disk::ROOT, marker) < 0);
    const auto quota = child(disk::ROOT, "common", disk::FOLDER);
    const auto folder = child(quota, "save_data", disk::FOLDER);
    const auto imported = child(folder, "sample.bin", disk::FILE_);
    CHECK(read(imported) == initial);
    write(imported, "guest only");
    disk::flushed(cpu, quota);
    CHECK(read(imported) == "guest only" && !disk::pending());
    CHECK(disk::store(problem) && tree() == before);
    CHECK(disk::remove(cpu, imported));
    CHECK(disk::create(cpu, folder, "replacement.bin", disk::FILE_) > 0);
    disk::flushed(cpu, quota);
    CHECK(disk::find(folder, "sample.bin") < 0 && !disk::pending());
    CHECK(disk::store(problem) && tree() == before);

    // Reattaching in writable mode must persist an edit to the original file.
    disk::format(cpu);
    CHECK(disk::load(cpu, profile.string().c_str(), problem));
    const auto old = child(child(child(disk::ROOT, "common", disk::FOLDER), "save_data", disk::FOLDER),
                           "sample.bin", disk::FILE_);
    CHECK(read(old) == initial);
    write(old, "persisted");
    disk::flushed(cpu, disk::quota(old));
    CHECK(disk::pending() && disk::store(problem) && !disk::pending() && bytes(leaf) == "persisted");

    // A failed mount must sever the previous writable destination even if
    // the caller did not first reset the guest disk.
    write(old, "unsaved");
    disk::flushed(cpu, disk::quota(old));
    CHECK(disk::pending());
    const auto persisted = tree();
    CHECK(!disk::load(cpu, (root / "absent").string().c_str(), problem, true));
    CHECK(!disk::pending() && disk::store(problem) && tree() == persisted);

    CHECK(fs::create_directory(root / "unmarked"));
    CHECK(std::ofstream(root / "unmarked" / "other.bin") << "untouched");
    rejected(root / "unmarked");
    CHECK(fs::create_directory(root / "unmarked" / marker));
    rejected(root / "unmarked");
    CHECK(std::ofstream(leaf.parent_path() / "sample.bin.s4part") << "partial");
    rejected(profile);
    CHECK(fs::is_directory(fs::symlink_status(root)) && fs::canonical(root).parent_path() == fs::canonical("."));
    fs::remove_all(root);
    std::puts("PASS save snapshots: read-only edit/delete/create, writable persistence, empty and invalid inputs");
}
