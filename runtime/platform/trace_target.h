// SPDX-License-Identifier: GPL-3.0-or-later
// Compile-time identity of the trace producer. Never infer an Apple device
// from the architecture alone. No SDK headers are needed to check the label.
#pragma once
namespace platform_info {
constexpr const char* trace_target() {
#if defined(_WIN32) && defined(__x86_64__)
  return "windows x86-64";
#elif defined(__APPLE__) && defined(__clang__) && defined(__aarch64__)
# if __is_target_os(ios) && __is_target_environment(simulator)
  return "ios simulator arm64";
# elif __is_target_os(ios) && __is_target_environment(macabi)
  return "ios catalyst arm64";
# elif __is_target_os(ios)
  return "ios arm64";
# elif __is_target_os(macos)
  return "macos arm64";
# else
  return "other apple arm64";
# endif
#elif defined(__linux__) && defined(__aarch64__)
  return "linux arm64";
#elif defined(__linux__) && defined(__x86_64__)
  return "linux x86-64";
#else
  return "unsupported target";
#endif
}
} // namespace platform_info
