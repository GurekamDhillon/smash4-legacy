// The program's arguments as UTF-8. Windows gives main() names in an old code page; the .wua and folders want UTF-8.
// Include it after everything of the engine: Windows gives a meaning to many short names.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
static std::vector<std::string> arguments(int, char**) {
  int n = 0;
  std::vector<std::string> out;
  wchar_t** w = CommandLineToArgvW(GetCommandLineW(), &n);
  for (int i = 0; w && i < n; ++i) {
    std::string s((size_t)WideCharToMultiByte(CP_UTF8, 0, w[i], -1, nullptr, 0, nullptr, nullptr), 0);
    WideCharToMultiByte(CP_UTF8, 0, w[i], -1, s.data(), (int)s.size(), nullptr, nullptr);
    s.pop_back();
    out.push_back(s);
  }
  LocalFree(w);
  return out;
}
#else
static std::vector<std::string> arguments(int argc, char** argv) { return {argv, argv + argc}; }
#endif
