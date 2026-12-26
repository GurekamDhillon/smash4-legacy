// SPDX-License-Identifier: GPL-3.0-or-later
// Scalar storage operations, with an adapter for callers still using the Espresso ABI.
#pragma once
#include "ppc.h"

namespace sourceport {
enum class Op {
    read_float, write_float, add_float, sub_float, mul_float,
    read_word, write_word, increment, decrement, add, subtract, multiply, divide
};

struct Key {
    uint32_t raw;
    constexpr uint32_t bank() const { return raw >> 24 & 15; }
    constexpr uint32_t index() const { return raw & 0xffffff; }
    constexpr uint32_t offset() const { return index() * 4; }
};

constexpr uint32_t word(Op op, uint32_t value, uint32_t operand) {
    switch (op) {
    case Op::increment: return value + 1;
    case Op::decrement: return value - 1;
    case Op::add:       return value + operand;
    case Op::subtract:  return value - operand;
    case Op::multiply:  return value * operand;
    case Op::divide:
        if (!operand) return value;
        // Espresso returns -1 on INT_MIN / -1. C++ leaves this overflow undefined.
        if (value == 0x80000000u && operand == 0xffffffffu) return 0xffffffffu;
        return uint32_t(int32_t(value) / int32_t(operand));
    default: return value;
    }
}

inline double real(ppc::Context& cpu, Op op, double value, double operand) {
    // Keep the asymmetric precision of single multiply and guest subnormal handling.
    if (op == Op::add_float) return ppc::fs(cpu, ppc::add(value, operand));
    if (op == Op::sub_float) return ppc::fs(cpu, ppc::sub(value, operand));
    return ppc::fs(cpu, ppc::mul(value, ppc::f25(operand)));
}

template<Op op> void slot(ppc::Context& cpu, uint8_t* memory) {
    constexpr bool fp = op <= Op::mul_float;
    constexpr bool binary = op >= Op::add;
    constexpr bool unary = op == Op::increment || op == Op::decrement;
    auto& r = cpu.r;
    const Key key{r[binary || op == Op::write_word ? 5 : 4]};
    const uint32_t operand = r[4];
    const auto load = [&](uint32_t address) { return ppc::ld32(cpu, memory, address); };
    const auto directory = load(r[3] + 8);
    const auto bank = load(directory + 4 * key.bank());

    // Reproduce observable scratch state as well as return values. A zero divisor
    // exits before reading a data pointer, with an unscaled index in r10.
    if constexpr (binary) {
        r[0] = directory;
        r[9] = key.bank();
        r[12] = bank;
        if constexpr (op == Op::divide) {
            ppc::cr_set_s(cpu, 0, int32_t(operand), 0);
            if (!operand) {
                r[10] = key.index();
                return;
            }
        }
    }
    const auto base = load(bank + (fp ? 4 : 12));
    const auto address = base + key.offset();
    const auto store = [&](uint32_t value) { ppc::st32(cpu, memory, address, value); };
    if constexpr (op == Op::read_word || op == Op::read_float) {
        r[0] = base;
        r[10] = 4 * key.bank();
        r[11] = key.bank();
        r[12] = key.offset();
        if constexpr (fp) cpu.f[1].ps1 = cpu.f[1].ps0 = ppc::from_single(load(address));
        else r[3] = load(address);
    } else if constexpr (op == Op::write_word || op == Op::write_float) {
        r[10] = bank;
        r[11] = key.bank();
        r[12] = key.offset();
        if constexpr (fp) {
            r[0] = base;
            store(ppc::to_single(cpu.f[1].ps0));
        } else {
            r[0] = directory;
            r[9] = base;
            store(operand);
        }
    } else if constexpr (fp) {
        r[0] = directory;
        r[10] = key.offset();
        r[11] = bank;
        r[12] = base;
        const auto result = real(cpu, op, ppc::from_single(load(address)), cpu.f[1].ps0);
        cpu.f[0].ps1 = cpu.f[0].ps0 = result;
        store(ppc::to_single(result));
    } else {
        const auto result = word(op, load(address), operand);
        if constexpr (unary) {
            r[0] = key.offset();
            r[10] = base;
            r[12] = result;
        } else {
            r[10] = key.offset();
            r[11] = base;
            r[op == Op::add ? 9 : 0] = result;
        }
        store(result);
    }
}
} // namespace sourceport
