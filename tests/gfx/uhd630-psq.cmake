# SPDX-License-Identifier: GPL-3.0-or-later
# Initial cache for a fresh, isolated Windows x64 Clang/Ninja build.
# See uhd630-handoff.md. Never apply to the stock build directory.
set(CMAKE_BUILD_TYPE Release CACHE STRING "Optimized timing build")
set(S4_BOOT_BUILD OFF CACHE BOOL "Optimize generated units")
set(S4_LEGACY_CPU OFF CACHE BOOL "Target x86-64-v3")
set(S4_LOCAL_HOT_UNITS OFF CACHE BOOL "Keep control compiler flags")
set(S4_LOCAL_PSQ_ZERO ON CACHE BOOL "Use the eight profiled paired-transfer units")
