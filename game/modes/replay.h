// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "stage_restore.h"
#include "../presentation/replays.h"
#include <filesystem>
#include <fstream>

namespace modes {
namespace fs = std::filesystem;

// Construct with the dedicated Legacy replay directory. No I/O on construction.
// A hard link publishes the closed file only if the final name is still free.
// On filesystems without that operation fail closed and keep the in-memory retry.
class ReplayDirectory final : public presentation::ReplayStore {
    fs::path dir;
    static bool valid(const std::string& name) {
        return name.starts_with("replay-") && name.size() > 7 && name.size() <= 25 &&
               name.find_first_not_of("0123456789", 7) == std::string::npos;
    }
    static constexpr size_t limit = 64 + 2 * presentation::replay_file::most_text +
        presentation::replay_file::most_frames * driver::PLAYERS * host::pad_wire::size;
public:
    explicit ReplayDirectory(fs::path path) : dir(std::move(path)) {}
    std::vector<std::string> names() override {
        std::vector<std::string> files;
        std::error_code ec;
        for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
            const auto name = it->path().filename().u8string();
            std::string id(name.begin(), name.end());
            // A file can disappear while the folder is being listed. Its
            // metadata error must not terminate enumeration of later games.
            std::error_code metadata;
            if (valid(id) && fs::is_regular_file(it->symlink_status(metadata))) files.push_back(id);
        }
        return files;
    }
    std::optional<std::string> read(const std::string& name) override {
        if (!valid(name)) return {};
        std::error_code ec;
        const auto path = dir / name;
        if (!fs::is_regular_file(fs::symlink_status(path, ec))) return {};
        const auto bytes = fs::file_size(path, ec);
        if (ec || bytes > limit) return {};
        std::ifstream in(path, std::ios::binary);
        std::string data(size_t(bytes), '\0');
        if (!in.read(data.data(), std::streamsize(bytes)) || in.peek() != EOF || in.bad()) return {};
        return data;
    }
    bool write(const std::string& name, const std::string& data) override {
        if (!valid(name) || data.empty() || data.size() > limit) return false;
        std::error_code ec;
        fs::create_directories(dir, ec);
        if (ec) return false;
        for (int i = 0; i < 64; ++i) {
            const auto slot = dir / (".writing-" + std::to_string(i));
            if (!fs::create_directory(slot, ec)) {
                // A stale slot may be a file rather than a directory. Never
                // touch its contents or let it block all other writers.
                if (ec && ec != std::errc::file_exists) return false;
                continue;
            }
            const auto tmp = slot / "data";
            std::ofstream out(tmp, std::ios::binary);
            out.write(data.data(), std::streamsize(data.size()));
            out.close();
            if (out) fs::create_hard_link(tmp, dir / name, ec);
            const bool saved = out && !ec;
            fs::remove(tmp, ec);
            fs::remove(slot, ec);
            return saved;
        }
        return false;
    }
};

// Build settings from the validated StageRun and the host's canonical match
// bytes (fighters, content, save identity and start state). Never serialize
// platform-dependent object layout or controller device IDs.
inline std::string replay_settings(const StageRun& stage, const std::string& match) {
    const auto& cp = stage.checkpoint();
    const auto& s = cp.session;
    if (s.profile != presentation::Profile::Legacy || s.build.empty() || s.rules.empty() ||
        cp.history.empty() || match.empty()) return {};
    constexpr size_t limit = presentation::replay_file::most_text;
    if (match.size() > limit || s.build.size() > limit || s.rules.size() > limit) return {};
    std::string bytes = "s4-stage-replay-2";
    auto number = [&](uint64_t n) { presentation::replay_file::number(bytes, n, 8); };
    auto text = [&](const auto& str) { number(str.size()); bytes += str; };
    number(cp.version); number(uint64_t(s.profile)); text(s.build); text(s.rules);
    // Equal stage IDs can hide changed geometry or eligibility. The
    // canonical catalog is order independent and can exceed the settings
    // limit, so include a change detector alongside the host content ID.
    number(cp.catalog.size());
    number(presentation::replay_file::sum(cp.catalog, cp.catalog.size()));
    number(s.seed); number(uint64_t(s.alternates)); text(match);
    number(cp.draws); number(cp.history.size());
    for (const auto& d : cp.history) {
        text(d.stage); text(d.variant); text(d.result.stage); text(d.result.variant);
        if (bytes.size() > limit) return {};
    }
    return bytes;
}

// One object per live match. Feed only DriverMatch's confirmed observer,
// never the speculative prepare hook. Discard the object on abort or desync.
class ConfirmedReplay {
    presentation::Recording recording;
    bool ready = false;
public:
    ConfirmedReplay(const StageRun& stage, const std::string& match) {
        recording.settings = replay_settings(stage, match);
        ready = !recording.settings.empty();
        if (ready) recording.build = stage.checkpoint().session.build;
    }
    bool confirm(int n, const driver::Pads& pads, uint64_t end) {
        if (!ready || recording.pads.size() == presentation::replay_file::most_frames ||
            n != int(recording.pads.size()) + 1) return ready = false;
        // The observer must receive the same quantized inputs that the
        // driver stepped. Reject a lossy capture before it can be saved.
        for (const auto& p : pads.player) {
            host::pad_wire::Bytes bytes;
            os::Pad replayed;
            if (!host::pad_wire::pack(p, bytes) || !host::pad_wire::unpack(bytes, replayed) ||
                p.left_x != replayed.left_x || p.left_y != replayed.left_y ||
                p.right_x != replayed.right_x || p.right_y != replayed.right_y ||
                p.left_trigger != replayed.left_trigger || p.right_trigger != replayed.right_trigger)
                return ready = false;
        }
        recording.pads.push_back(pads);
        recording.end = end;
        return true;
    }
    std::optional<presentation::Recording> finish(int final_frame) {
        if (!std::exchange(ready, false) || final_frame < 1 || final_frame != int(recording.pads.size())) return {};
        return std::move(recording);
    }
};
} // namespace modes
