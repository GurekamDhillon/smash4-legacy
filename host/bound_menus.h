// SPDX-License-Identifier: GPL-3.0-or-later
// One local Legacy menu owner. Catalog, filtered sources and menus refer
// to each other, so keep their addresses stable through every launch.
#pragma once
#include "installed_menu.h"
#include "menu_load.h"
#include <memory>

namespace host::menu {
class BoundMenus {
    using Go = presentation::Go;
    presentation::FileCatalog catalog;
    std::shared_ptr<presentation::StageCatalog> stages;
    std::shared_ptr<presentation::ReplayStore> replays;
    std::shared_ptr<presentation::OptionStore> options;
    std::optional<InstalledMenu> installed;
    Bindings ids;
    presentation::Menus current;
    Go pending = Go::Stay;
    driver::Pads committed{};

    Go remember(Go event, const driver::Pads& raw) {
        if (event == Go::Game || event == Go::Practice) {
            pending = event;
            committed = raw;
        }
        return event;
    }
    template<class Launch>
    CheckedLaunch<Launch> finish(CheckedLaunch<Launch> result) {
        // The file loader already cancels bad files. Also unwind a refused
        // mode, descriptor or numeric binding while this start is pending.
        if (!result.ready && current.playing() == pending) current.cancel_launch(committed);
        pending = Go::Stay;
        committed = {};
        return result;
    }

public:
    BoundMenus(const std::filesystem::path& outfits, const std::filesystem::path& profile,
               std::shared_ptr<presentation::StageCatalog> stage_source,
               std::shared_ptr<presentation::ReplayStore> replay_store,
               std::shared_ptr<presentation::OptionStore> settings = {})
        : catalog(outfits, profile), stages(std::move(stage_source)), replays(std::move(replay_store)),
          options(settings ? std::move(settings) : std::make_shared<presentation::FileOptions>(profile)) {}
    BoundMenus(const BoundMenus&) = delete;
    BoundMenus& operator=(const BoundMenus&) = delete;

    void close() {
        current = {};
        pending = Go::Stay;
        committed = {};
        ids = {};
        installed.reset();
    }
    // Call again on a new mount, catalog or rights snapshot. Only the
    // numeric maps of mappings are inputs. No caller-supplied outfit pair.
    bool open(const presentation::SessionSetup& setup, Bindings mappings, Dependencies dependencies,
              const content::AddonIndex& mounted, const std::set<uint16_t>& authorized = {}) {
        close();
        if (setup.profile != presentation::Profile::Legacy || !stages || !replays) return false;
        presentation::Sources source{catalog, *stages, *options, *replays};
        installed.emplace(source, std::move(dependencies), mounted, authorized);
        if (!current.open(installed->sources(), setup)) {
            close();
            return false;
        }
        ids.fighters = std::move(mappings.fighters);
        ids.stages = std::move(mappings.stages);
        ids.outfits = presentation::OutfitBinding(catalog.installed());
        return true;
    }

    const presentation::Menus& menus() const & { return current; }
    const presentation::Menus& menus() const && = delete;
    Go frame(const driver::Pads& raw) { return remember(current.frame(raw), raw); }
    Go ended(presentation::Outcome outcome, const driver::Pads& raw, presentation::Recording recording = {}) {
        if (pending != Go::Stay) return Go::Stay;
        return remember(current.ended(outcome, raw, std::move(recording)), raw);
    }
    Go cancel_launch() {
        if (pending == Go::Stay) return Go::Stay;
        pending = Go::Stay;
        return current.cancel_launch(std::exchange(committed, driver::Pads{}));
    }
    CheckedLaunch<VersusLaunch> load_versus(const mu_net::SessionDescriptor& base) {
        if (pending != Go::Game) return {};
        return finish(host::menu::load_versus(current, pending, committed, ids, base, catalog));
    }
    CheckedLaunch<PracticeLaunch> load_practice(presentation::PracticeMode mode) {
        if (pending != Go::Practice) return {};
        return finish(host::menu::load_practice(current, pending, committed, ids, mode, catalog));
    }
};
} // namespace host::menu
