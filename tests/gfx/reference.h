#pragma once
#include <cstdint>
#include <vector>
void ref_memory_at(uint8_t* m);
void ref_start();
std::vector<uint32_t> ref_values();
void ref_level(const uint32_t* shape, uint32_t mip, uint64_t* out);
void ref_call(int which, uint8_t* p, const uint32_t* a, const float* f);
uint32_t ref_number(int which, uint8_t* p, uint32_t a);
