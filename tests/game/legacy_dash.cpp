// SPDX-License-Identifier: GPL-3.0-or-later
// clang++ -std=c++20 -Wall -Wextra -Werror -Iruntime/ppc -ffp-contract=off tests/game/legacy_dash.cpp -o dash
// python -B tests/rollback/parameter_test.py ./dash
// The runner supplies 23 synthetic entries using game/prepare.py.
#include "../../runtime/os/legacy_parameters.h"
#include "../../runtime/os/os.h"
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {
using os::legacy_dash::Rule;
using Bytes = std::vector<uint8_t>;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

// In extractor order, independent of production iteration order. These
// are internal kind IDs. A CSS position would swap several of the owners.
constexpr struct { const char* code; unsigned row; } roster[] = {
    {"Kp",15}, {"Ca",12}, {"Dk",4}, {"Dr",36}, {"Fc",21}, {"Fx",9},
    {"Gn",20}, {"Pr",35}, {"Kb",8}, {"Lk",5}, {"Lg",11}, {"Mr",3},
    {"Ms",18}, {"Mt",51}, {"Gw",19}, {"Ns",13}, {"Pe",14}, {"Pk",10},
    {"Fe",54}, {"Ss",6}, {"Sk",17}, {"Ys",7}, {"Zd",16}
};
static_assert(std::size(roster) == 23);

unsigned field(unsigned row, unsigned col) { return 13 + 1770 * row + 5 * col; }
void word(Bytes& bytes, unsigned pos, uint32_t value) {
    bytes.at(pos) = uint8_t(value >> 24);
    bytes.at(pos+1) = uint8_t(value >> 16);
    bytes.at(pos+2) = uint8_t(value >> 8);
    bytes.at(pos+3) = uint8_t(value);
}
Bytes stock() {
    Bytes b(115063);
    for (unsigned i = 13; i < b.size(); ++i) b[i] = uint8_t(i * 31);
    b[0] = b[1] = 0xff;
    b[8] = 0x20;
    word(b, 9, 65);
    for (unsigned i = 0; i < 65; ++i) {
        b[field(i, 0)] = 5;
        word(b, field(i, 0) + 1, i);
        b[field(i, 8)] = 7;
        word(b, field(i, 8) + 1, std::bit_cast<uint32_t>(91.25f));
        b[field(i, 12)] = 5;
        word(b, field(i, 12) + 1, 9); // signed integer frames, unlike prepared float words
        for (unsigned k = 28; k <= 32; ++k) {
            b[field(i, k)] = 7;
            word(b, field(i, k) + 1, std::bit_cast<uint32_t>(float(k)));
        }
    }
    return b;
}

void exercise(const Rule& rule, const Bytes& expected) {
    auto b = stock();
    CHECK(rule.apply(b) && b == expected);
    CHECK(rule.apply(b) && b == expected);
    CHECK(os::auto_landing::shorten(b));
    auto first = stock();
    CHECK(os::auto_landing::shorten(first) && first != stock());
    CHECK(rule.apply(first) && first == b);
}

void combined(const Rule& rule, Bytes expected) {
    os::Options cfg{};
    cfg.legacy_dash = "dash.txt";
    CHECK(!cfg.valid_landing());
    cfg.legacy_profile = true;
    CHECK(!cfg.valid_landing());
    cfg.game = "game";
    CHECK(cfg.valid_landing());
    cfg.partial_archives = "partial";
    CHECK(!cfg.valid_landing());
    cfg.partial_archives = nullptr;
    cfg.legacy_dash = "";
    CHECK(!cfg.valid_landing());

    const auto apply = [](Bytes& b) {
        return os::legacy_parameters::apply(b.data(), b.size(), b.size(), 0xbd18d9fdu,
            [](uint32_t,const uint8_t*,uint32_t) { return 0x9bb67f12u; });
    };
    os::legacy_dash::enabled = true;
    auto b = stock();
    CHECK(!apply(b) && b == stock()); // table not loaded
    os::legacy_dash::active = rule;
    CHECK(apply(b) && b == expected);
    os::auto_landing::enabled = true;
    CHECK(os::auto_landing::shorten(expected));
    b = stock();
    CHECK(apply(b) && b == expected);
    for (auto broken : {field(64,32),field(54,8)}) {
        b = stock();
        b[broken] ^= 1;
        auto before = b;
        CHECK(!apply(b) && b == before);
    }
    os::legacy_dash::active = {};
    os::legacy_dash::enabled = os::auto_landing::enabled = false;
}

void invalid_decode(const Rule& rule) {
    auto reject = [&](Bytes b) {
        const auto before = b;
        CHECK(!rule.apply(b) && b == before);
    };
    for (auto n : {0u, 13u, 115062u, 115064u}) {
        auto b = stock();
        b.resize(n);
        reject(b);
    }
    for (auto i : {0u, 8u, 12u, field(64, 0), field(64, 0)+4, field(64, 8), field(54, 8)}) {
        auto b = stock();
        b[i] ^= 1;
        reject(b);
    }
    for (uint32_t bits : {0u, 0xbf800000u, 0x7fc00001u, 0x7f800000u}) {
        auto b = stock();
        word(b, field(54, 8) + 1, bits);
        reject(b);
    }
}

void reference(Rule& rule, const std::string& src, const Bytes& expected) {
    auto reject = [&](const std::string& text) {
        std::istringstream input(text);
        CHECK(!rule.load(input));
        auto b = stock();
        CHECK(rule.apply(b) && b == expected);
    };
    reject("");
    reject(src.substr(0, src.find("end\n")));
    reject(src + "extra\n");
    reject(src + std::string(65536, ' '));
    for (const auto& owner : roster) {
        auto data = src;
        const auto start = data.find(std::string("fighter ") + owner.code + "\n");
        CHECK(start != std::string::npos);
        data.replace(start + 8, 2, "XX");
        reject(data);
    }
    auto duplicate = src;
    duplicate.replace(src.find("fighter Dr"), 10, "fighter Mr");
    reject(duplicate);
    const std::string key = "dash_initial_velocity ";
    const auto start = src.rfind(key);
    CHECK(start != std::string::npos);
    const auto pos = start + key.size();
    for (auto value : {"0", "2147483648", "2143289344", "2139095040", "4294967296", "-3229614080", "1.5"}) {
        auto data = src;
        data.replace(pos, data.find('\n', pos) - pos, value);
        reject(data);
    }
    // Reordering the first two tagged records cannot change the owner.
    const auto a = src.find("fighter "), b = src.find("fighter ", a + 1), c = src.find("fighter ", b + 1);
    CHECK(a < b && b < c && c < src.size());
    std::istringstream swapped(src.substr(0,a) + src.substr(b,c-b) + src.substr(a,b-a) + src.substr(c));
    Rule other;
    CHECK(other.load(swapped));
    exercise(other, expected);
}

void startup(const char* path, const std::string& src, const gameplay::Table& local, const Bytes& dash) {
    os::Options cfg{};
    CHECK(!cfg.legacy_jump_startup && cfg.valid_landing());
    cfg.game = "game";
    cfg.legacy_profile = cfg.legacy_jump_startup = true;
    CHECK(!cfg.valid_landing());
    cfg.legacy_auto_landing = true;
    CHECK(!cfg.valid_landing());
    cfg.legacy_dash = "";
    CHECK(!cfg.valid_landing());
    cfg.legacy_dash = path;
    CHECK(cfg.valid_landing());
    cfg.legacy_auto_landing = false;
    CHECK(cfg.valid_landing());
    cfg.probe_update_only = true;
    CHECK(!cfg.valid_landing());
    cfg.probe_update_only = cfg.legacy_profile = false;
    CHECK(!cfg.valid_landing());

    // The full byte comparison covers all 42 untouched kinds and every
    // other field, even when the two opt-in fields change on the same row.
    auto expected = dash;
    for (const auto& owner : roster) {
        const auto* p = local.find(owner.code);
        CHECK(p && p->jump_startup_time >= 1 && p->jump_startup_time <= 9);
        word(expected, field(owner.row, 12) + 1, uint32_t(p->jump_startup_time));
    }
    CHECK(expected != dash);
    Rule rule;
    CHECK(rule.load(path, true));
    exercise(rule, expected);
    combined(rule, expected);

    // Fe is the last mapped kind. A bad startup there must leave even the
    // earlier dash values intact. Dash-only must ignore the entire field.
    const auto jump = field(54, 12);
    Rule plain;
    CHECK(plain.load(path));
    for (auto bits : {0u, 10u, 0xffffffffu, std::bit_cast<uint32_t>(3.0f), 9u}) {
        auto bytes = stock(), only_dash = dash;
        for (auto* table : {&bytes, &only_dash}) {
            word(*table, jump + 1, bits);
            if (bits == 9) (*table)[jump] = 7; // wrong type with an otherwise valid value
        }
        const auto before = bytes;
        CHECK(!rule.apply(bytes) && bytes == before);
        CHECK(plain.apply(bytes) && bytes == only_dash);
    }

    const auto with_startup = [&](float value) {
        auto text = src;
        const std::string key = "jump_startup_time ";
        const auto owner = text.find("fighter Fe\n");
        const auto at = text.find(key, owner);
        CHECK(at != text.npos && at < text.find("fighter ", owner + 1));
        const auto pos = at + key.size();
        text.replace(pos, text.find('\n', pos) - pos, std::to_string(std::bit_cast<uint32_t>(value)));
        return std::istringstream(text);
    };
    for (float value : {0.f, 1.5f, 10.f, 9999.f}) {
        auto bad = with_startup(value);
        CHECK(!rule.load(bad, true));
        auto bytes = stock();
        CHECK(rule.apply(bytes) && bytes == expected); // last good table still active
    }
    for (unsigned frames : {1u, 9u}) {
        auto valid = with_startup(float(frames));
        CHECK(rule.load(valid, true));
        auto edge = expected;
        word(edge, jump + 1, frames);
        exercise(rule, edge);
    }
    // A subsequent plain load must clear any previous startup selection.
    auto ten = with_startup(10.f);
    CHECK(rule.load(ten));
    exercise(rule, dash);
}
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    std::ifstream input(argv[1]);
    std::string src{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    CHECK(input && !src.empty());
    gameplay::Table local;
    std::istringstream values(src);
    CHECK(local.load(values));
    auto original = stock(), expected = original;
    for (const auto& owner : roster) {
        const auto* row = local.find(owner.code);
        CHECK(row);
        word(expected, field(owner.row, 8) + 1, std::bit_cast<uint32_t>(row->dash_initial_velocity));
    }
    CHECK(!os::legacy_dash::enabled && !os::legacy_dash::active.apply(original) && original == stock());
    Rule rule;
    CHECK(!rule.load(nullptr) && !rule.load("") && !rule.apply(original) && original == stock());
    CHECK(rule.load(argv[1]));
    CHECK(!rule.load(nullptr) && !rule.load(""));
    exercise(rule, expected);
    invalid_decode(rule);
    combined(rule, expected);
    reference(rule, src, expected);
    startup(argv[1], src, local, expected);
    std::puts("PASS dash: 23 owners, 42 untouched rows, decode validation, import rollback and landing composition");
}
