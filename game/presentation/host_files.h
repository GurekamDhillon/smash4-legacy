// SPDX-License-Identifier: GPL-3.0-or-later
// Settings, tag outfits and the outfit list on disk, for Menus. See docs/presentation/HOST.md.
#pragma once
#include "options.h"
#include "outfits.h"
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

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
// Own a staging directory before opening any stream. Never truncate or remove
// a pre-existing file, link or another writer's staging area.
inline bool write(const fs::path& path, const std::string& text) {
    std::error_code error;
    fs::create_directories(path.parent_path(), error);
    if (error) return false;
    auto fresh = path;
    fresh += ".new";
    if (!fs::create_directory(fresh, error)) return false;
    const auto staged = fresh / "data";
    std::ofstream file(staged, std::ios::binary);
    file.write(text.data(), std::streamsize(text.size()));
    file.close();
    if (file) fs::rename(staged, path, error);
    std::error_code ignored;
    if (!file || error) fs::remove(staged, ignored);
    fs::remove(fresh, ignored);
    return file && !error;
}
inline bool component(const std::string& id) {
    return !id.empty() && id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") == std::string::npos;
}
inline std::vector<std::string> split(const std::string& line, char at) {
    std::vector<std::string> parts(1);
    for (char c : line) if (c == at) parts.emplace_back(); else parts.back() += c;
    return parts;
}
} // namespace files

// Names to show by ID, such as the stages.txt of tools/presentation/tables.py. Empty if it is missing or damaged. An
// ID without a name is shown as it is.
inline std::map<std::string, std::string> read_names(const files::fs::path& path) {
    std::map<std::string, std::string> names;
    std::istringstream in(files::read(path));
    std::string line;
    if (!std::getline(in, line) || line != "s4-names-1") return {};
    while (std::getline(in, line)) {
        const auto parts = files::split(line, '\t');
        if (parts.size() != 2 || parts[0].empty() || parts[1].empty() || !names.emplace(parts[0], parts[1]).second) return {};
    }
    return names;
}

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
    std::map<std::string, Saved> waiting;               // by tag, what the disk did not take yet
    Saved tag_file(const std::string& tag) const {
        Saved all;
        std::istringstream in(files::read(folder / files::safe(tag)));
        std::string line;
        if (!std::getline(in, line) || line != "s4-tag-1") return {};
        while (std::getline(in, line)) {
            const auto parts = files::split(line, '\t');
            if (parts.size() != 2 || !files::component(parts[0]) || !files::component(parts[1]) ||
                !all.emplace(parts[0], parts[1]).second) return {};
        }
        return all;
    }

public:
    bool failed = false;                                // a save did not reach the disk. It is kept, see retry()
    FileCatalog(const files::fs::path& outfits, const files::fs::path& profile) : list(outfits), folder(profile / "tags") {}

    // Empty if the list is missing or damaged. A file that is not there gives an outfit that is passed over.
    std::vector<Fighter> fighters() override {
        std::vector<Fighter> all;
        names.clear();
        std::istringstream in(files::read(list));
        std::string line;
        if (!std::getline(in, line) || line != "s4-outfits-1") return {};
        std::error_code ec;
        const auto parent = files::fs::canonical(list.parent_path() / ".", ec);
        if (ec) return {};
        const auto review = parent / "review" / "fighters";
        std::map<std::string, std::string> parsed;
        while (std::getline(in, line)) {                // "Fx<tab>Fox<tab>c03"
            const auto parts = files::split(line, '\t');
            if (parts.size() != 3 || !files::component(parts[0]) || parts[1].empty() || !files::component(parts[2])) return {};
            if (all.empty() || all.back().id != parts[0]) all.push_back({parts[0], {}});
            parsed[parts[0]] = parts[1];
            const auto file = [&](const char* name) {
                std::error_code error;
                const auto path = review / parts[0] / parts[2] / name;
                if (!files::fs::is_regular_file(path, error) || files::fs::canonical(path, error) != path) return std::string{};
                return path.generic_string();
            };
            all.back().outfits.push_back({parts[2], file("costume.zip"), file("portrait.zip"), file("stock.nut")});
        }
        names = std::move(parsed);
        return all;
    }
    // To show. The IDs stay what saves and sessions use.
    std::string name(const std::string& fighter) const {
        const auto at = names.find(fighter);
        return at == names.end() ? fighter : at->second;
    }
    std::string saved(const std::string& tag, const std::string& fighter) override {
        const auto all = waiting.contains(tag) && waiting[tag].contains(fighter) ? waiting[tag] : tag_file(tag);
        const auto at = all.find(fighter);
        return at == all.end() ? "" : at->second;
    }
    void save(const std::string& tag, const std::string& fighter, const std::string& outfit) override {
        if (!files::component(fighter) || !files::component(outfit)) { failed = true; return; }
        waiting[tag][fighter] = outfit;
        retry();
    }
    // Tries again what did not reach the disk. True if nothing is left. Every later save does the same, so a host
    // only calls it when the storage is back, or before it ends. Until then the outfits hold for this session.
    bool retry() {
        for (auto at = waiting.begin(); at != waiting.end();) {
            auto all = tag_file(at->first);
            for (const auto& [f, o] : at->second) all[f] = o;
            std::string text = "s4-tag-1\n";
            for (const auto& [f, o] : all) text += f + "\t" + o + "\n";
            at = files::write(folder / files::safe(at->first), text) ? waiting.erase(at) : std::next(at);
        }
        return !(failed = !waiting.empty());
    }
};
} // namespace presentation
