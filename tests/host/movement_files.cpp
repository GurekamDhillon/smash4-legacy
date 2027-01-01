// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone C++20 regression. Run inside an isolated temporary directory.
#include "../../runtime/driver/movement_files.h"
#include <cstdio>
#include <fstream>
#include <string>

#define CHECK(condition) do { if (!(condition)) { \
  std::fprintf(stderr, "failed at line %d\n", __LINE__); return 1; \
} } while (false)

int main() try {
  namespace fs = std::filesystem;
  using driver::movement_files::allowed;
  using driver::movement_files::separate;
  CHECK(fs::create_directory("synthetic-table-test"));
  fs::current_path("synthetic-table-test");
  constexpr auto table = "settings/local file.txt";
  fs::create_directories("settings");
  fs::create_directories("other");
  fs::create_directories("pictures");
  std::ofstream(table) << "synthetic reference";
  std::ofstream("other/local file.txt") << "independent log";
  fs::create_hard_link(table, "alias.txt");

  CHECK(allowed(nullptr, {.log=table}));
  CHECK(allowed(table, {.log="fresh.log"}));
  CHECK(allowed(table, {.log="other/local file.txt", .writable_saves="other"}));
  CHECK(!allowed(table, {.log=table}));
  CHECK(!allowed(table, {.log="other/../settings/./local file.txt"}));
  CHECK(!allowed(table, {.log="alias.txt"}));
  CHECK(!allowed("alias.txt", {.log=table}));
  CHECK(!allowed("missing", {.log="new.txt"}));
  CHECK(!allowed(table, {.writable_saves="settings"}));
  CHECK(!allowed(table, {.writable_saves="."}));
  CHECK(allowed(table, {.writable_saves="new-saves"}));
  fs::create_directories("saves/profile");
  std::ofstream("saves/smash4-legacy-saves.txt") << "synthetic test";
  CHECK(allowed(table, {.writable_saves="saves"}));
  fs::create_hard_link(table, "saves/profile/game.s4part");
  CHECK(!allowed(table, {.writable_saves="saves"}));
  fs::remove("saves/profile/game.s4part");
  CHECK(allowed(table, {.writable_saves="saves"}));
  std::error_code link_error;
  fs::create_directory_symlink(fs::absolute("settings"), "saves/linked", link_error);
  if (!link_error) CHECK(!allowed(table, {.writable_saves="saves"}));
  CHECK(!allowed(table, {.windowed_player=true, .cache="alias.txt"}));
  CHECK(allowed(table, {.windowed_player=true, .cache="new-cache"}));
  CHECK(allowed(table, {.windowed_player=true, .shader_dump="settings"}));
  CHECK(allowed(table, {.draw="vulkan", .shader_dump="other"}));
  fs::create_hard_link(table, "other/vs1.spv");
  CHECK(!allowed(table, {.windowed_player=true, .shader_dump="other"}));
  CHECK(!allowed(table, {.draw="vulkan", .shader_dump="other"}));
  CHECK(allowed(table, {.draw="cpu", .shader_dump="other"}));
  fs::remove("other/vs1.spv");
  fs::create_hard_link(table, "other/ps2.SPV");
  CHECK(!allowed(table, {.draw="vulkan", .shader_dump="other"}));
  fs::remove("other/ps2.SPV");
  CHECK(allowed(table, {.windowed_player=true, .shader_dump="other"}));
  CHECK(allowed(table, {.cache="alias.txt"}));
  CHECK(!allowed(table, {.draw="both", .cache="alias.txt"}));
  CHECK(allowed(table, {.draw="cpu", .cache="alias.txt"}));
  fs::create_hard_link(table, "windows.txt");
  CHECK(allowed(table, {.draw="cpu"}));
  CHECK(!allowed(table, {.draw="cpu", .windows=true}));
  for (const char* report : {"times.txt", "screens.txt"}) {
    fs::create_hard_link(table, report);
    CHECK(!allowed(table, {.draw="cpu"}));
    CHECK(allowed(table, {}));
    CHECK(allowed(table, {.windowed_player=true}));
    fs::remove(report);
  }
  fs::create_hard_link(table, "pictures/1-tv.bmp");
  CHECK(!separate(table, "pictures/1-tv.bmp") && separate(table, "pictures/1-gamepad.bmp"));
  fs::create_hard_link(table, "other/.legacy-save-mode");
  CHECK(!allowed(table, {.policy_dir="other"}));
  CHECK(allowed(table, {.policy_dir="new-recordings"}));
  std::error_code error;
  fs::create_symlink(table, "linked.log", error);
  if (!error) CHECK(!allowed(table, {.log="linked.log"}));
  std::string original;
  std::ifstream input(table);
  CHECK(std::getline(input, original) && original == "synthetic reference");
  std::puts(error ? "PASS movement files (symlink unavailable)" : "PASS movement files (including symlink)");
  return 0;
} catch (const std::filesystem::filesystem_error& e) {
  std::fprintf(stderr, "filesystem error %d\n", e.code().value());
  return 1;
}
