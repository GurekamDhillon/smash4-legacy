// SPDX-License-Identifier: GPL-3.0-or-later
// Use the real CLI parser with no host, title, controller or network calls.
#define S4_DIRECT_ARGS_ONLY
#define S4_DIRECT_SESSION
#include "../../launcher/direct.cpp"
#include <cstdlib>
#include <string>
#include <vector>

namespace {
using Args = std::vector<std::string>;
unsigned checks = 0;

// Check the parsed fields as well as acceptance. An ignored flag is a failure.
void check(const Args& base, const Args& extra, bool expected, int delay = 0) {
    Args command = base;
    command.insert(command.end(), extra.begin(), extra.end());
    std::vector<char*> argv;
    bool overlap = false, loopback = false, pilot = false;
    for (auto& word : command) {
        argv.push_back(word.data());
        overlap |= word == "--overlap-input";
        loopback |= word == "--loopback";
        pilot |= word == "--legacy-landing-pilot";
    }
    argv.push_back(nullptr);
    Options opts{};
    const bool ok = parse_args(int(command.size()), argv.data(), opts);
    const int slot = base[3] == "1";
    const char* address = loopback ? "127.0.0.1" : (slot ? "192.0.2.1" : "192.0.2.2");
    bool fields = opts.simulation.overlap_input == overlap && opts.loopback == loopback &&
                  opts.slot == slot && opts.port == 50100 + slot &&
                  opts.peer.address == address && opts.peer.port == 50101 - slot;
#ifdef S4_DIRECT_TITLE
    fields = fields && opts.simulation.delay_ms == delay && opts.simulation.legacy_landing_pilot == pilot;
    if (ok && pilot) {
        SessionDescriptor d{};
        d.profile = opts.profile;
        const auto& sim = opts.simulation;
        fields &= d.profile == GameplayProfile::Legacy && sim.accepts_title(d);
        for (auto* p : {&d.action_buffer[0], &d.action_buffer[1], &d.cancel_switches, &d.manual_l_cancel}) {
            *p = 1;
            fields &= !sim.accepts_title(d);
            *p = 0;
        }
        d.profile = GameplayProfile::Vanilla;
        fields &= !sim.accepts_title(d);
    }
#else
    if (pilot && ok) fields = false;
#endif
    if (ok != expected || (ok && !fields)) {
        std::fprintf(stderr, "Expected %s with overlap=%d delay=%d:", expected ? "accept" : "reject", int(overlap), delay);
        for (auto& word : command) std::fprintf(stderr, " %s", word.c_str());
        std::fputc('\n', stderr);
        std::exit(1);
    }
    ++checks;
}
}

int main() {
    for (const char* seat : {"0", "1"}) {
        const bool second = *seat == '1';
        Args base{"direct", "--session", "--slot", seat, "--port", second ? "50101" : "50100", "--frames", "16",
                  "--image", "fixture.bin", "--games", "1", "--profile", "vanilla"};
#ifdef S4_DIRECT_TITLE
        base.insert(base.end(), {"--game", "fixture"});
#endif
        Args remote = base, local = base;
        remote.insert(remote.end(), {"--direct", "--peer", second ? "192.0.2.1:50100" : "192.0.2.2:50101"});
        local.insert(local.end(), {"--loopback", "--peer", second ? "127.0.0.1:50100" : "127.0.0.1:50101"});
        Args script = remote;
        script.insert(script.end(), {"--script", "input.txt"});
#if defined(S4_TITLE_CPU) || defined(S4_TITLE_OUTPUT_TEST)
        constexpr bool direct = false;
#else
        constexpr bool direct = true;
#endif
#if defined(_WIN32) && !defined(S4_TITLE_CPU) && !defined(S4_TITLE_OUTPUT_TEST)
        constexpr bool local_xinput = true;
#else
        constexpr bool local_xinput = false;
#endif
        check(script, {}, direct);
        check(script, {"--legacy-landing-pilot"}, false);
        check(script, {"--overlap-input", "--stress"}, false);
        check(script, {"--overlap-input", "--overlap-input"}, false);
        check(script, {"--overlap-input", "--loopback"}, false);
        check(remote, {"--overlap-input"}, false);
        check(remote, {"--xinput-port", "1", "--overlap-input"}, false);
        check(remote, {"--synthetic-pads", "--overlap-input"}, false);
        check(local, {"--xinput-port", "1", "--overlap-input"}, local_xinput);
#ifdef S4_DIRECT_TITLE
        check(script, {"--overlap-input"}, direct);
        check(script, {"--full-ticks"}, direct);
        check(script, {"--full-ticks", "--overlap-input"}, false);
        check(script, {"--overlap-input", "--gesture-probe"}, false);
        for (int ms : {0, 40, 80, 120}) {
            const auto value = std::to_string(ms);
            check(script, {"--delay-ms", value}, direct, ms);
            check(script, {"--full-ticks", "--delay-ms", value}, direct, ms);
            check(script, {"--delay-ms", value, "--overlap-input"}, direct, ms);
            check(script, {"--stress", "--delay-ms", value}, false);
            check(script, {"--overlap-input", "--gesture-probe", "--delay-ms", value}, false);
            check(remote, {"--xinput-port", "1", "--delay-ms", value}, false);
            check(remote, {"--synthetic-pads", "--delay-ms", value}, false);
        }
        for (const char* bad : {"-40", "00", "040", "41", "160", "65536", "80ms"})
            check(script, {"--delay-ms", bad}, false);
        check(script, {"--delay-ms", "0", "--delay-ms", "40"}, false);
        check(script, {"--delay-ms", "120", "--overlap-input", "--full-ticks"}, false);
        for (const char* addr : {"127.0.0.1:50102", "224.0.0.1:50102", "192.0.2.1:0"})
            check(base, {"--direct", "--peer", addr, "--script", "input.txt", "--delay-ms", "40"}, false);
        check(local, {"--synthetic-pads", "--overlap-input"}, false);
        local.insert(local.end(), {"--script", "input.txt", "--overlap-input"});
        check(local, {}, true);
        check(local, {"--gesture-probe"}, true);
        check(local, {"--stress"}, true);
        check(local, {"--delay-ms", "0"}, true);
        check(local, {"--delay-ms", "40"}, true, 40);
        check(local, {"--delay-ms", "40", "--stress"}, false);
        check(local, {"--full-ticks"}, false);
        check(local, {"--gesture-probe", "--stress"}, false);
        for (auto& word : script) if (word == "vanilla") word = "legacy";
        check(script, {"--overlap-input"}, false);
        check(script, {"--delay-ms", "80"}, false);
        check(script, {"--legacy-landing-pilot"}, direct);
        check(script, {"--legacy-landing-pilot", "--legacy-landing-pilot"}, false);
        check(script, {"--legacy-landing-pilot", "--gesture-probe", "--overlap-input"}, false);
        check(script, {"--legacy-landing-pilot", "--stress"}, false);
        check(script, {"--legacy-landing-pilot", "--synthetic-pads"}, false);
        check(script, {"--legacy-landing-pilot", "--xinput-port", "1"}, false);
        for (const char* value : {"0", "40", "80", "120"}) {
            check(script, {"--legacy-landing-pilot", "--delay-ms", value, "--full-ticks"}, direct, std::atoi(value));
            check(script, {"--legacy-landing-pilot", "--delay-ms", value, "--overlap-input"}, direct, std::atoi(value));
        }
        for (auto& word : local) if (word == "vanilla") word = "legacy";
        check(local, {"--legacy-landing-pilot"}, false);
#else
        check(script, {"--delay-ms", "40"}, false);
        check(script, {"--overlap-input"}, false);
        check(local, {"--script", "input.txt", "--overlap-input"}, false);
        check(local, {"--synthetic-pads", "--overlap-input"}, true);
#endif
    }
    std::printf("PASS %u offline CLI checks\n", checks);
}
