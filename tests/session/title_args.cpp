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
void check(const Args& base, const Args& extra, bool expected) {
    Args command = base;
    command.insert(command.end(), extra.begin(), extra.end());
    std::vector<char*> argv;
    bool overlap = false;
    for (auto& word : command) {
        argv.push_back(word.data());
        overlap |= word == "--overlap-input";
    }
    argv.push_back(nullptr);
    Options opts{};
    const bool ok = parse_args(int(command.size()), argv.data(), opts);
    if (ok != expected || (ok && opts.simulation.overlap_input != overlap)) {
        std::fprintf(stderr, "Expected %s with overlap=%d:", expected ? "accept" : "reject", int(overlap));
        for (auto& word : command) std::fprintf(stderr, " %s", word.c_str());
        std::fputc('\n', stderr);
        std::exit(1);
    }
    ++checks;
}
}

int main() {
    for (const char* seat : {"0", "1"}) {
        Args base{"direct", "--session", "--slot", seat, "--port", "50100", "--frames", "16",
                  "--image", "fixture.bin", "--games", "1", "--profile", "vanilla"};
#ifdef S4_DIRECT_TITLE
        base.insert(base.end(), {"--game", "fixture"});
#endif
        Args remote = base, local = base;
        remote.insert(remote.end(), {"--direct", "--peer", "192.0.2.1:50101"});
        local.insert(local.end(), {"--loopback", "--peer", "127.0.0.1:50101"});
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
        check(script, {"--overlap-input", "--delay-ms", "0"}, false);
        check(script, {"--delay-ms", "40", "--overlap-input"}, false);
        check(local, {"--synthetic-pads", "--overlap-input"}, false);
        local.insert(local.end(), {"--script", "input.txt", "--overlap-input"});
        check(local, {}, true);
        check(local, {"--gesture-probe"}, true);
        check(local, {"--stress"}, true);
        check(local, {"--delay-ms", "0"}, true);
        check(local, {"--delay-ms", "40"}, true);
        check(local, {"--full-ticks"}, false);
        check(local, {"--gesture-probe", "--stress"}, false);
        for (auto& word : script) if (word == "vanilla") word = "legacy";
        check(script, {"--overlap-input"}, false);
#else
        check(script, {"--overlap-input"}, false);
        check(local, {"--script", "input.txt", "--overlap-input"}, false);
        check(local, {"--synthetic-pads", "--overlap-input"}, true);
#endif
    }
    std::printf("PASS %u offline CLI checks\n", checks);
}
