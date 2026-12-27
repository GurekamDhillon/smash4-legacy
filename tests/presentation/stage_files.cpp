// SPDX-License-Identifier: GPL-3.0-or-later
// Exported stage files, read back in C++. Every value is made up, and the files are in a temporary folder.
#include "../../game/presentation/stage_files.h"
#include "cases.h"
#include <random>

using namespace presentation;
namespace {
namespace fs = std::filesystem;
struct Folder {
    fs::path path = fs::temp_directory_path() / ("s4-geometry-" + std::to_string(std::random_device{}()));
    std::string collision = "s4-geometry-1\n00000001 collision 0 pieces 0\nc28c0000 collision 0 piece 0 vertices 0 0\n"
                            "00000000 ledges 0 count 0\nc2200000 spawns 0 starts 0 0\n42200000 spawns 0 starts 1 0\n";
    std::string camera = "s4-geometry-1\nc3200000 camera 0 0 left\n";
    std::string blast = "s4-geometry-1\nc35c0000 blast 0 0 left\n435c0000 blast 0 0 right\n433e0000 blast 0 0 top\nffffffff blast 0 0 bottom\n";

    Folder() { fs::create_directories(path); }
    ~Folder() { fs::remove_all(path); }
    std::optional<Geometry> read() const {
        const std::pair<const char*, const std::string&> files[] = {{"collision.txt", collision}, {"camera.txt", camera}, {"blast.txt", blast}};
        for (const auto& [name, text] : files) std::ofstream(path / name, std::ios::binary) << text;
        return read_geometry(path);
    }
};

void every_value() {
    const auto g = Folder().read();
    CHECK(g.has_value());
    if (!g) return;
    CHECK(g->collision == std::vector<Field>{{"0 pieces 0", 1}, {"0 piece 0 vertices 0 0", 0xC28C0000}});
    CHECK(g->ledges == std::vector<Field>{{"0 count 0", 0}});       // a real stage can have none, and says so
    CHECK(g->spawns == std::vector<Field>{{"0 starts 0 0", 0xC2200000}, {"0 starts 1 0", 0x42200000}});
    CHECK(g->camera == std::vector<Field>{{"0 0 left", 0xC3200000}});
    CHECK(g->blast.size() == 4 && g->blast[3] == Field{"0 0 bottom", 0xFFFFFFFF});
}

void damaged_files() {
    const auto refused = [](auto change) { Folder f; change(f); return !f.read(); };
    CHECK(refused([](Folder& f) { f.collision.clear(); }));
    CHECK(refused([](Folder& f) { f.camera.replace(0, 13, "s4-geometry-2"); }));
    for (const char* line : {"c35c000 blast 0 0 left", "c35c00000 blast 0 0 left", "C35C0000 blast 0 0 left", "0xc35c00 blast 0 0 left",
                             "c35c0000 wind 0 0 left", "c35c0000 blast", "c35c0000 blast ", "c35c0000", "c35c0000  0 0 left", "c35c0000xblast 0 0 left", "", "\r"})
        CHECK(refused([&](Folder& f) { f.blast += std::string(line) + "\n"; }));
    Folder f;
    CHECK(f.read().has_value());
    fs::remove(f.path / "blast.txt");
    CHECK(!read_geometry(f.path) && !read_geometry(f.path / "nowhere"));
}
} // namespace

int main() {
    return run_cases("stage file", {{"every value comes back", every_value}, {"damaged files", damaged_files}});
}
