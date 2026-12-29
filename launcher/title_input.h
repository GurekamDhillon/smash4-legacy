// SPDX-License-Identifier: GPL-3.0-or-later
// Offline title validation before opening a peer. Never send files or paths.
#pragma once
#include "../runtime/files/content.h"
#include "monocypher.h"
#include "monocypher-ed25519.h"
#include <algorithm>
#include <array>
#include <fstream>
#include <vector>

namespace launcher::title {
using Hash = std::array<uint8_t, 64>;
using Identity = std::array<uint8_t, 32>;

inline bool image(const char* path, Hash& sha) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (!input || input.tellg() <= 0 || input.tellg() > (1ll << 30)) return false;
    input.seekg(0);
    std::array<uint8_t, 32768> bytes;
    crypto_sha512_ctx hash;
    crypto_sha512_init(&hash);
    while (input.read(reinterpret_cast<char*>(bytes.data()), bytes.size()) || input.gcount())
        crypto_sha512_update(&hash, bytes.data(), size_t(input.gcount()));
    if (!input.eof() || input.bad()) return false;
    crypto_sha512_final(&hash, sha.data());
    return true;
}

inline bool present(int file) {
    return file >= 0 && !content::node(file).dir && content::node(file).size;
}

// Bind every mounted file, independent of archive compression or node order.
// Length-prefix names and contents. Avoid following host links or opening
// private files outside the existing read-only mount.
inline bool fingerprint(const Hash& image_id, Hash& update_id, Identity& result) {
    using namespace content;
    if (content::title() != 0x0005000010144f00ull) return false;
    const int root = find(0, "content");
    const int rpx = find(find(0,"code"),"cross_f.rpx");
    const int patch = find(root,"patch");
    const int music = find(find(root,"sound"),"bgm");
    for (int id : {rpx, find(root,"dt00"), find(root,"dt01"), find(root,"ls"),
                   find(root,"resource"), find(patch,"resource"), find(patch,"patchlist"),
                   find(find(root,"movie"),"crs-f_mov_01_OP_EN.mp4"),
                   find(music,"snd_bgm_CRS01_Menu.nus3bank"),
                   find(music,"snd_bgm_Z57_J_Youso01.nus3bank")})
        if (!present(id)) return false;
    const int data = find(patch, "data");
    if (data < 0 || !node(data).dir || !node(data).count) return false;

    std::vector<uint8_t> bytes(256 * 1024);
    crypto_sha512_ctx update;
    crypto_sha512_init(&update);
    crypto_blake2b_ctx digest;
    crypto_blake2b_init(&digest, result.size());
    crypto_blake2b_update(&digest, image_id.data(), image_id.size());
    auto number = [&](uint64_t n) {
        uint8_t encoded[8];
        for (auto& b : encoded) { b = uint8_t(n); n >>= 8; }
        crypto_blake2b_update(&digest, encoded, sizeof encoded);
    };
    // Child lists are sorted by the content loader. Walk from the root
    // instead of assuming node storage order is the same across mounts.
    std::vector<int> todo{0};
    bool read_update = false;
    int visited = 0;
    while (!todo.empty()) {
        const int id = todo.back();
        todo.pop_back();
        if (id < 0 || id >= count() || ++visited > count()) return false;
        const auto& item = node(id);
        const auto& name = item.name;
        number(name.size());
        crypto_blake2b_update(&digest, reinterpret_cast<const uint8_t*>(name.data()), name.size());
        number(item.dir ? 1 : 0);
        if (item.dir) {
            if (uint64_t(item.first) + item.count > uint64_t(count())) return false;
            number(item.count);
            for (auto n = item.count; n; --n) todo.push_back(int(item.first + n - 1));
            continue;
        }
        number(item.size);
        for (uint64_t pos = 0; pos < item.size; ) {
            const auto size = uint32_t(std::min<uint64_t>(bytes.size(), item.size - pos));
            if (!content::read(id, pos, bytes.data(), size)) return false;
            if (id == rpx) {
                crypto_sha512_update(&update, bytes.data(), size);
                read_update = true;
            }
            crypto_blake2b_update(&digest, bytes.data(), size);
            pos += size;
        }
    }
    if (!read_update || visited != count()) return false;
    crypto_sha512_final(&update, update_id.data());
    crypto_blake2b_final(&digest, result.data());
    return true;
}
} // namespace launcher::title
