// The little that Cemu's files need to compile on their own, for the comparison only. SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>
using uint8 = uint8_t; using uint16 = uint16_t; using uint32 = uint32_t; using uint64 = uint64_t; using sint8 = int8_t; using sint16 = int16_t; using sint32 = int32_t; using sint64 = int64_t; using MPTR = uint32;
#define MPTR_NULL 0
#define BOOST_OS_LINUX 1
#define DWORD uint32
#define _LITTLE_ENDIAN_ 1
inline uint16 _swapEndianU16(uint16 v) { return __builtin_bswap16(v); }
inline uint32 _swapEndianU32(uint32 v) { return __builtin_bswap32(v); }
inline uint64 _swapEndianU64(uint64 v) { return __builtin_bswap64(v); }
inline sint32 _swapEndianS32(sint32 v) { return (sint32)__builtin_bswap32((uint32)v); }
template <typename T> constexpr bool HAS_FLAG(T a, T b) { return ((std::underlying_type_t<T>)a & (std::underlying_type_t<T>)b) == (std::underlying_type_t<T>)b; }
template <typename T, typename U> constexpr bool HAS_FLAG(T a, U b) requires std::is_integral_v<T> { return ((uint32)a & (uint32)b) == (uint32)b; }
#define cemu_assert_debug(...) ((void)0)
#define cemu_assert_suspicious(...) ((void)0)
#define cemu_assert_unimplemented(...) ((void)0)
#define cemu_assert_error(...) std::abort()
#define cemu_assert(x) ((void)0)
#define cemuLog_log(...) ((void)0)
#define cemuLog_logDebug(...) ((void)0)
#define cemuLog_logOnce(...) ((void)0)
#define cemuLog_logDebugOnce(...) ((void)0)
#define debug_printf(...) ((void)0)
#define cafeExportRegister(...) ((void)0)
#include "Common/enumFlags.h"
#include "Common/betype.h"
template <typename T> struct MEMPTR { uint32be v; uint32 GetMPTR() const { return v; } T* GetPtr() const { return nullptr; } };
class COSModule {};
struct PPCInterpreter_t { uint32 gpr[32]; };
inline uint8* ref_memory;
#define ppcDefineParamStructPtr(name, type, n) type* name = (type*)(ref_memory + hCPU->gpr[3 + n])
#define osLib_returnFromFunction(...) ((void)0)
inline void* memory_getPointerFromVirtualOffset(uint32 a) { return ref_memory + a; }
inline uint32 memory_virtualToPhysical(uint32 a) { return a; }
struct { bool drcBufferUsesSRGB; } inline LatteGPUState;
constexpr uint32 MEMORY_TILINGAPERTURE_AREA_ADDR = 0xE8000000;
namespace Espresso { constexpr int CORE_COUNT = 3; }
#define DEFINE_ENUM_FLAG_OPERATORS(T) \
  inline constexpr T operator&(T a, T b) { return T((std::underlying_type_t<T>)a & (std::underlying_type_t<T>)b); } \
  inline constexpr T operator|(T a, T b) { return T((std::underlying_type_t<T>)a | (std::underlying_type_t<T>)b); } \
  inline constexpr T& operator|=(T& a, T b) { return a = a | b; }
