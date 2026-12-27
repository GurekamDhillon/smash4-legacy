#pragma once
#include <cstdint>
#include <vector>
void ref_memory_at(uint8_t* m);
void ref_start();
std::vector<uint32_t> ref_values();
void ref_level(const uint32_t* shape, uint32_t mip, uint64_t* out);
// Where a pixel or a 4x4 block lies, counted from the first byte of the first slice.
struct Texel { uint32_t mode, bits, pitch, height, slices, slice, x, y, swizzle; bool depth; };
uint32_t ref_texel(const Texel& t);
void ref_call(int which, uint8_t* p, const uint32_t* a, const float* f);
uint32_t ref_number(int which, uint8_t* p, uint32_t a);
