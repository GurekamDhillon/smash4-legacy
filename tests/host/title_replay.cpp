// SPDX-License-Identifier: GPL-3.0-or-later
// Four processes share one isolated profile. No title or live controls.
#include "../../host/title_replay.h"
#include <cassert>
#include <cstring>

namespace content {
static std::string data((1u << 20) + 3, 'x'); // cross a full fingerprint chunk
static bool fail_read = false;
int count() { return 2; }
uint64_t title() { return 123; }
const Node& node(int i) {
    static Node tree[] = {{"",true,1,1,0,0},{"fixture",false,0,0,0,data.size()}};
    return tree[i];
}
bool read(int i, uint64_t pos, void* to, uint32_t bytes) {
    if (fail_read || i != 1 || pos + bytes > data.size()) return false;
    std::memcpy(to, data.data()+pos, bytes);
    return true;
}
} // namespace content

namespace {
using namespace host::title_replay;
constexpr uint64_t length = 211;
constexpr Request save{"replays", nullptr}, watch{nullptr, "replays/replay-000001"};
constexpr Request previous{"replays",nullptr,"previous","must-not-exist"};
constexpr Request recover{"replays",nullptr,nullptr,"recovered"};
constexpr Request restored{nullptr,"recovered/replay-000001"};
constexpr driver::Hashes end{5,6,7,8};
constexpr uint64_t pictures = 197;
const Start start{"fixture-v3", "c++20", "fixture", {1,2,3,4},
                  std::array<unsigned,2>{0,10}, std::array<bool,2>{true,false}};

// The first process changes each seat through the actual option page. Every
// subsequent process must reconstruct the replay's settings from disk.
Start profile(bool edit = false) {
    presentation::FileOptions files("legacy-profile");
    presentation::OptionsMenu menu;
    assert(menu.open(files,{"Left/Tag","Right Tag"}));
    if (edit) {
        presentation::MenuPads input;
        driver::Pads held{{{os::PadKind::GamePad},{os::PadKind::Pro}}};
        auto press = [&](uint32_t left, uint32_t right) {
            held.player[0].buttons = left;
            held.player[1].buttons = right;
            menu.tick(input.read(held));
            held.player[0].buttons = held.player[1].buttons = 0;
            menu.tick(input.read(held));
        };
        menu.tick(input.read(held));
        press(os::PAD_R,os::PAD_R);
        press(os::PAD_RIGHT,os::PAD_DOWN);
        press(0,os::PAD_LEFT);
        press(os::PAD_B,0);
        assert(!menu.save_failed());
    }
    Start result = start;
    for (int p = 0; p < driver::PLAYERS; ++p) {
        (*result.windows)[p] = unsigned(menu.value(p,"buffer").value());
        (*result.manual)[p] = menu.value(p,"manual_landing").value() != 0;
    }
    assert(result.windows == start.windows && result.manual == start.manual);
    return result;
}

os::Options options() {
    os::Options o;
    o.game = "memory";
    o.legacy_profile = true;
    return o;
}

void requests() {
    auto o = options();
    assert(save.valid(o, true, false, length));
    assert(watch.valid(o, false, false, length));
    assert(!save.valid(o, false, false, length));
    assert(!watch.valid(o, true, false, length));
    assert(!watch.valid(o, false, true, length));
    assert(!watch.valid(o, false, false, 0));
    assert(!save.valid(o, true, false, file::most_frames + 1));
    assert(!(Request{"a","b"}.valid(o,true,false,length)));
    assert(!(Request{"",nullptr}.valid(o,true,false,length)));
    assert(!(Request{"a",nullptr,"yes"}.valid(o,true,false,length)));
    assert(!(Request{nullptr,"b","auto"}.valid(o,false,false,length)));
    assert(!(Request{nullptr,"b",nullptr,"c"}.valid(o,false,false,length)));
    assert(!(Request{nullptr,nullptr,"previous"}.valid(o,true,false,length)));
    assert(!(Request{"a",nullptr,nullptr,"a"}.valid(o,true,false,length)));
    assert(!(Request{"a",nullptr,nullptr,""}.valid(o,true,false,length)));
    o.legacy_profile = false;
    assert(!save.valid(o, true, false, length) && !watch.valid(o, false, false, length));
    o = options(); o.probe_update_only = true;
    assert(!save.valid(o, true, false, length));
    o = options(); o.partial_archives = "probe";
    assert(!watch.valid(o, false, false, length));
    o = options(); o.game = nullptr;
    assert(!save.valid(o, true, false, length));
}

void check_pads(const driver::Pads& pads, uint64_t frame) {
    const auto& a = pads.player[0];
    const auto& b = pads.player[1];
    assert(a.kind == os::PadKind::GamePad && a.buttons == (frame < 21 ? os::PAD_A : 0u));
    assert(a.left_x == (frame < 21 ? -.87f : 0.f));
    assert(b.kind == os::PadKind::GameCube && b.buttons == (frame < 97 ? 0u : os::PAD_ZR));
    assert(b.right_y == (frame < 97 ? 0.f : .91f));
    assert(b.left_trigger == (frame < 97 ? 0.f : .76f));
}

void run(const Request& request, bool correct_end = true, bool automatic = true, bool recovered = false) {
    Run replay;
    std::string problem;
    driver::Script script;
    if (request.record) assert(script.read("input.txt",problem));
    assert(replay.start(request,options(),profile(),length,script.id,problem));
    assert(script.id != 0);
    if (request.record) {
        assert(replay.save_mode().automatic == automatic);
        assert(replay.save_mode().persisted == (!automatic && !request.mode));
        if (automatic) std::ofstream("source-id.txt") << script.id;
    }
    else {
        uint64_t expected = 0;
        assert(!fs::exists("input.txt"));
        assert(std::ifstream("source-id.txt") >> expected);
        assert(script.id == expected);
    }
    assert(!replay.finish(end,pictures));
    assert(!replay.next(1,script));
    for (uint64_t f = 0; f < length; ++f) {
        auto pair = replay.next(f,script);
        assert(pair);
        check_pads(*pair,f);
        assert(!replay.next(f,script));
        if ((f + 1) % 15 == 0) {
            for (uint64_t i = f - 6; i <= f; ++i) check_pads(replay.at(i),i);
        }
    }
    assert(!replay.next(length,script));
    auto state = end;
    if (!correct_end) ++state.heard;
    assert(replay.finish(state,pictures) == correct_end);
    assert(replay.retried() == recovered);
    assert(!replay.finish(state,pictures));
    assert(!replay.start(request,options(),start,length,script.id,problem));
}

void reject(const Start& boot = start, const os::Options& o = options(), uint64_t n = length,
            const Request& request = watch) {
    Run replay;
    std::string problem;
    uint64_t id = 0;
    assert(!replay.start(request,o,boot,n,id,problem));
    assert(id == 0 && !problem.empty());
    assert(!replay.next(0, driver::Script{}));
}

void incompatible() {
    reject(start,options(),length-1);
    auto boot = start; boot.revision = "other";
    reject(boot);
    boot = start; boot.build += " other flags";
    reject(boot);
    boot = start; ++boot.hashes.memory;
    reject(boot);
    boot = start; boot.windows.reset();
    reject(boot);
    boot = start; (*boot.manual)[1] = true;
    reject(boot);
    auto o = options(); ++o.start_time;
    reject(start,o);
    o = options(); o.legacy_auto_landing = true;
    reject(start,o);
    o = options(); o.legacy_dash = "missing-parameters";
    reject(start,o);
    content::data.back() = 'z';
    reject();
    content::data.back() = 'x';
    content::fail_read = true;
    reject();
    content::fail_read = false;
    modes::ReplayDirectory dir("replays");
    assert(dir.names().size() == 2);
    auto bytes = dir.read("replay-000001");
    assert(bytes);
    bytes->back() ^= 1;
    modes::ReplayDirectory damaged("damaged");
    assert(damaged.write("replay-000003",*bytes));
    reject(start,options(),length,{nullptr,"damaged/replay-000003"});
}

void unavailable() {
    Run blocked;
    std::ofstream("blocked") << "original";
    driver::Script script;
    std::string problem;
    assert(script.read("input.txt",problem));
    assert(blocked.start({"blocked",nullptr},options(),start,2,script.id,problem));
    assert(blocked.next(0,script) && blocked.next(1,script));
    assert(!blocked.finish(end,pictures));
    std::string result;
    assert(std::ifstream("blocked") >> result && result == "original");
    // A full name space is not a failed disk write and cannot opt into
    // fallback. Corrupt settings likewise fail without redirection.
    modes::ReplayDirectory full("full");
    assert(full.write("replay-999999999999999999","used"));
    Run overflow;
    assert(overflow.start({"full",nullptr,nullptr,"must-not-exist"},options(),start,1,script.id,problem));
    assert(overflow.next(0,script));
    assert(!overflow.finish(end,pictures) && !overflow.retried());
    std::ofstream("full/.legacy-save-mode") << "invalid";
    reject(start,options(),1,{"full",nullptr,nullptr,"must-not-exist"});
    assert(!fs::exists("must-not-exist"));
}

// The presentation layer must also be able to load the recovered file,
// save it with X when autosave is off and select it with A for playback.
void menu_previous() {
    modes::ReplayDirectory recovered("recovered"), out("chosen");
    const auto bytes = recovered.read("replay-000001");
    assert(bytes);
    auto game = file::read(*bytes);
    assert(game);
    presentation::Replays menu;
    assert(menu.open(out,start.revision,false));
    assert(menu.finished(*game) == presentation::Kept::Memory && out.names().empty());
    presentation::MenuPads input;
    driver::Pads held{{{os::PadKind::GamePad},{os::PadKind::Pro}}};
    auto tap = [&](uint32_t button) {
        held.player[1].buttons = button;
        const auto result = menu.tick(input.read(held));
        held.player[1].buttons = 0;
        menu.tick(input.read(held));
        return result;
    };
    menu.tick(input.read(held));
    assert(tap(os::PAD_X) == presentation::Event::Preview);
    assert(tap(os::PAD_X) == presentation::Event::None);
    assert(out.names().size() == 1 && out.read("replay-000001") == bytes);
    assert(tap(os::PAD_A) == presentation::Event::Confirm);
    assert(menu.pick() && file::write(*menu.pick()) == *bytes);
}
} // namespace

int main(int argc, char** argv) {
    assert(argc == 2);
    requests();
    const std::string phase(argv[1]);
    if (phase == "record") {
        assert(!std::filesystem::exists("replays"));
        profile(true);
        unavailable();
        run(save);
    } else if (phase == "previous") {
        run(previous,true,false);
    } else if (phase == "recover") {
        run(recover,true,false,true);
    } else {
        assert(phase == "play");
        menu_previous();
        run(restored);
        run(watch);
        run(watch,false);
        incompatible();
    }
}
