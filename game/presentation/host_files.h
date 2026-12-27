// SPDX-License-Identifier: GPL-3.0-or-later
// Settings, tag outfits and the outfit list on disk, for Menus. See docs/presentation/HOST.md.
#pragma once
#include "options.h"
#include "outfits.h"
#include <filesystem>
#include <fstream>
#include <map>

namespace presentation {
namespace files {
namespace fs = std::filesystem;
constexpr size_t LIMIT = 1 << 20;                   // more than any of these files has

// A tag can be any text, such as "a/b" or "con". Its bytes as digits are a name everywhere.
inline std::string safe(const std::string& name) {
    std::string out;
    for (unsigned char c : name) for (int digit : {c >> 4, c & 15}) out += "0123456789abcdef"[digit];
    return out + ".txt";
}
inline std::string read(const fs::path& path) {
    std::error_code error;
    if (!fs::is_regular_file(path, error)) return {};
    std::ifstream file(path, std::ios::binary);
    std::string text(LIMIT + 1, '\0');
    file.read(text.data(), std::streamsize(text.size()));
    text.resize(size_t(file.gcount()));
    return file.bad() || text.size() > LIMIT ? "" : text;
}
// All of it, or the old file stays: a full disk or a crash leaves no half of one behind.
inline bool write(const fs::path& path, const std::string& text) {
    std::error_code error;
    fs::create_directories(path.parent_path(), error);
    auto fresh = path;
    fresh += ".new";
    {
        std::ofstream file(fresh, std::ios::binary | std::ios::trunc);
        file.write(text.data(), std::streamsize(text.size()));
        file.close();
        if (!file) return fs::remove(fresh, error), false;
    }
    fs::rename(fresh, path, error);
    if (!error) return true;
    std::error_code ignored;
    fs::remove(fresh, ignored);
    return false;
}
inline std::vector<std::string> split(const std::string& line, char at) {
    std::vector<std::string> parts(1);
    for (char c : line) if (c == at) parts.emplace_back(); else parts.back() += c;
    return parts;
}
} // namespace files

// Both take the Legacy profile's folder. They make nothing in it until something is saved.
struct FileOptions final : OptionStore {
    files::fs::path folder;
    explicit FileOptions(const files::fs::path& profile) : folder(profile / "options") {}
    std::string load(const std::string& name) override { return files::read(folder / files::safe(name)); }
    bool save(const std::string& name, const std::string& text) override { return files::write(folder / files::safe(name), text); }
};

// The outfits that tools/presentation/recolor.py --all wrote, from the outfits.txt next to its review folder.
class FileCatalog final : public Catalog {
    files::fs::path list, folder;
    std::map<std::string, std::string> names;

    using Saved = std::map<std::string, std::string>;   // fighter, then outfit
    Saved tag_file(const std::string& tag) const {
        Saved all;
        std::istringstream in(files::read(folder / files::safe(tag)));
        std::string line;
        if (!std::getline(in, line) || line != "s4-tag-1") return {};
        while (std::getline(in, line)) {
            const auto parts = files::split(line, '\t');
            if (parts.size() != 2) return {};           // damaged. Start over instead of guessing
            all[parts[0]] = parts[1];
        }
        return all;
    }

public:
    bool failed = false;                                // the last save did not reach the disk
    FileCatalog(const files::fs::path& outfits, const files::fs::path& profile) : list(outfits), folder(profile / "tags") {}

    // Empty if the list is missing or damaged. A file that is not there gives an outfit that is passed over.
    std::vector<Fighter> fighters() override {
        std::vector<Fighter> all;
        names.clear();
        std::istringstream in(files::read(list));
        std::string line;
        if (!std::getline(in, line) || line != "s4-outfits-1") return {};
        const auto review = list.parent_path() / "review" / "fighters";
        while (std::getline(in, line)) {                // "Fx<tab>Fox<tab>c03"
            const auto parts = files::split(line, '\t');
            if (parts.size() != 3 || std::find(parts.begin(), parts.end(), "") != parts.end()) return {};
            if (all.empty() || all.back().id != parts[0]) all.push_back({parts[0], {}});
            names[parts[0]] = parts[1];
            const auto file = [&](const char* name) {
                std::error_code error;
                const auto path = review / parts[0] / parts[2] / name;
                return files::fs::is_regular_file(path, error) ? path.generic_string() : "";
            };
            all.back().outfits.push_back({parts[2], file("costume.zip"), file("portrait.zip"), file("stock.nut")});
        }
        return all;
    }
    // To show. The IDs stay what saves and sessions use.
    std::string name(const std::string& fighter) const {
        const auto at = names.find(fighter);
        return at == names.end() ? fighter : at->second;
    }
    std::string saved(const std::string& tag, const std::string& fighter) override {
        const auto all = tag_file(tag);
        const auto at = all.find(fighter);
        return at == all.end() ? "" : at->second;
    }
    void save(const std::string& tag, const std::string& fighter, const std::string& outfit) override {
        auto all = tag_file(tag);
        all[fighter] = outfit;
        std::string text = "s4-tag-1\n";
        for (const auto& [f, o] : all) text += f + "\t" + o + "\n";
        failed = !files::write(folder / files::safe(tag), text);
    }
};
} // namespace presentation
