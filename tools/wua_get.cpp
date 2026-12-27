// Copies one file out of a .wua, for example the game's program. Nothing else is unpacked. The output gets its name when it
// is whole: a damaged archive leaves nothing behind, and an older output as it was.
//     wua_get game.wua code/cross_f.rpx output
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../runtime/files/content.h"
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif

static int run(const std::string& archive, const std::string& name, const char* output) {
  std::string problem;
  if (!content::open(archive.c_str(), problem)) { std::fprintf(stderr, "%s\n", problem.c_str()); return 1; }
  int at = 0;
  for (size_t from = 0; from <= name.size() && at >= 0;) {
    const size_t to = std::min(name.find('/', from), name.size());
    at = content::find(at, name.substr(from, to - from));
    from = to + 1;
  }
  if (at < 0 || content::node(at).dir) { std::fprintf(stderr, "%s is not in the .wua\n", name.c_str()); return 1; }
  const std::string unfinished = std::string(output) + ".part";
  std::error_code wrong;
  std::ofstream out(unfinished, std::ios::binary);
  std::vector<char> part(1 << 20);
  for (uint64_t pos = 0, size = content::node(at).size; pos < size && out;) {
    const uint32_t n = (uint32_t)std::min<uint64_t>(size - pos, part.size());
    if (!content::read(at, pos, part.data(), n)) { std::fputs("the .wua is damaged\n", stderr); out.close(); std::filesystem::remove(unfinished, wrong); return 1; }
    out.write(part.data(), n); pos += n;
  }
  out.close();
  if (out) std::filesystem::rename(unfinished, output, wrong);
  if (!out || wrong) { std::fprintf(stderr, "cannot write %s\n", output); std::filesystem::remove(unfinished, wrong); return 1; }
  return 0;
}
int main(int argc, char** argv) {
  if (argc != 4) { std::fputs("wua_get game.wua code/cross_f.rpx output\n", stderr); return 2; }
  std::string archive = argv[1];
#ifdef _WIN32
  int n = 0;
  if (wchar_t** w = CommandLineToArgvW(GetCommandLineW(), &n)) {     // names with accents
    archive.assign((size_t)WideCharToMultiByte(CP_UTF8, 0, w[1], -1, nullptr, 0, nullptr, nullptr), 0);
    WideCharToMultiByte(CP_UTF8, 0, w[1], -1, archive.data(), (int)archive.size(), nullptr, nullptr);
    archive.pop_back();
    LocalFree(w);
  }
#endif
  return run(archive, argv[2], argv[3]);
}
