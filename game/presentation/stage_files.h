// SPDX-License-Identifier: GPL-3.0-or-later
// Reads what tools/presentation/stages.py exports, for a StageCatalog. See docs/presentation/DUMP.md.
#pragma once
#include "stages.h"
#include <filesystem>
#include <fstream>
#include <optional>

namespace presentation {
// The geometry in one folder of private/review/stages/<stage>/<look>. Nothing if a file or line is not as exported.
inline std::optional<Geometry> read_geometry(const std::filesystem::path& folder) {
    Geometry geometry;
    for (const char* name : {"collision.txt", "camera.txt", "blast.txt"}) {
        std::ifstream file(folder / name, std::ios::binary);
        std::string line;
        if (!std::getline(file, line) || line != "s4-geometry-1") return {};
        while (std::getline(file, line)) {
            Field field;                            // "c35c0000 blast 0 0 left"
            const auto space = line.find(' ', 9);
            if (line.size() < 9 || line[8] != ' ' || space == std::string::npos || space + 1 == line.size()) return {};
            for (int i = 0; i < 8; ++i) {
                const auto digit = std::string_view("0123456789abcdef").find(line[i]);
                if (digit == std::string_view::npos) return {};
                field.bits = field.bits << 4 | uint32_t(digit);
            }
            field.name = line.substr(space + 1);
            const auto part = std::find_if(std::begin(geometry_parts), std::end(geometry_parts), [&](const auto& p) {
                return line.compare(9, space - 9, p.first) == 0;
            });
            if (part == std::end(geometry_parts)) return {};
            (geometry.*part->second).push_back(std::move(field));
        }
        if (file.bad()) return {};
    }
    return geometry;
}
} // namespace presentation
