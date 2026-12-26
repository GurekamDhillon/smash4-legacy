// SPDX-License-Identifier: GPL-3.0-or-later
// Synthetic providers, only in-memory consumers. No OS device calls.
#include "../../launcher/session_input.h"
#include "../../launcher/session_output.h"
#include <cstdio>
#include <cstdlib>

namespace {
using namespace launcher::io;
void require(bool ok, int line) {
    if (!ok) {
        std::fprintf(stderr, "Session I/O contract failed at line %d\n", line);
        std::exit(1);
    }
}
#define CHECK(condition) require((condition), __LINE__)

void controllers() {
    for (int slot : {0, 1}) {
        SyntheticInput input(slot);
        Sampler sampler(input);
        os::Pad pad;
        CHECK(!sampler.poll(1, Phase::Commit, pad));
        CHECK(!sampler.poll(0, Phase::Revised, pad));
        for (int n = 0; n < 60; ++n) {
            if (n > 0) {
                CHECK(sampler.poll(n, Phase::Early, pad));
                CHECK(!sampler.poll(n, Phase::Early, pad));
                CHECK(sampler.poll(n, Phase::Revised, pad));
                CHECK(!sampler.poll(n, Phase::Revised, pad));
            }
            CHECK(sampler.poll(n, Phase::Commit, pad));
            CHECK(!sampler.poll(n, Phase::Commit, pad));
            CHECK(pad.kind == (slot ? os::PadKind::Pro : os::PadKind::GameCube));
            if (n == 3 + slot) CHECK(pad.buttons == os::PAD_A);
        }
        CHECK(sampler.commits == 60 && sampler.early == 59 && sampler.revisions == 59);
        CHECK(sampler.revised_changes == (slot ? 11 : 15));
        CHECK(sampler.final_changes == (slot ? 3 : 4));
    }
    std::array<os::Pad, 2> script{};
    script[0].left_x = 1.1f;
    ScriptInput source(script);
    Sampler sampler(source);
    os::Pad pad;
    CHECK(!sampler.poll(0, Phase::Commit, pad));
    CHECK(sampler.commits == 0);
    script[0].left_x = 0.366f;
    CHECK(sampler.poll(0, Phase::Commit, pad) && pad.left_x == 0.37f);
    CHECK(sampler.poll(1, Phase::Commit, pad) && pad.left_x == 0.0f);
    CHECK(!sampler.poll(2, Phase::Commit, pad));
}

using Buffer = OrderedOutput<8>;
struct Observe : Presenter {
    uint32_t seen = 0;
    bool present(const ConfirmedFrame& frame) override {
        ++seen;
        return uint32_t(frame.number) == seen && frame.commands[2] == seen && frame.audio.size() == 10 &&
               frame.audio.back().samples[0] == int16_t(seen);
    }
};
bool draw(Buffer& queue, int n, uint32_t value) {
    uint32_t list[] = {gfx::head(gfx::ALPHA_TEST, 2), 14, value, gfx::head(gfx::SWAP, 0)};
    return queue.draw(n, list, 3) && queue.draw(n, list + 3, 1);
}
void audio(Buffer& queue, int n) {
    std::array<int16_t, 2 * sound::PAIRS> pcm{};
    pcm[0] = int16_t(n);
    for (int i = 0; i < 5; ++i) {
        CHECK(queue.audio(sound::TV, pcm.data()));
        CHECK(queue.audio(sound::GAMEPAD, pcm.data()));
    }
}
void presentation() {
    Observe sink;
    Buffer queue;
    queue.begin_tick();
    CHECK(draw(queue, 1, 99));
    queue.begin_tick();
    CHECK(draw(queue, 1, 1));
    for (int n = 2; n <= 8; ++n) CHECK(draw(queue, n, 99));
    CHECK(!sink.seen);
    queue.begin_tick();
    for (int n = 2; n <= 8; ++n) CHECK(draw(queue, n, n));
    CHECK(queue.replaced == 8 && !sink.seen);
    for (int n = 1; n <= 33; ++n) {
        if (n > 8) {
            queue.begin_tick();
            CHECK(draw(queue, n, n));
        }
        audio(queue, n);
        CHECK(queue.publish(n, n, sink));
    }
    CHECK(!queue.publish(33, 33, sink));
    CHECK(sink.seen == 33 && !queue.ok());
    for (int fault = 0; fault < 8; ++fault) {
        Buffer bad;
        Observe observer;
        CHECK(draw(bad, 1, fault == 7 ? 42 : 1));
        if (fault != 3) audio(bad, 1);
        switch (fault) {
            case 0: CHECK(!bad.publish(2, 2, observer)); break;
            case 1: CHECK(!bad.publish(1, 0, observer)); break;
            case 2: CHECK(!draw(bad, 9, 1)); break;
            case 3: CHECK(!bad.publish(1, 1, observer)); break;
            case 4: CHECK(!draw(bad, 1, 1)); break;
            case 5: CHECK(!bad.audio(sound::TV, nullptr)); break;
            case 6: {
                bad.begin_tick();
                const uint32_t words[] = {gfx::head(gfx::TEXTURE, 2), 0, 0, gfx::head(gfx::SWAP, 0)};
                CHECK(bad.draw(1, words, 4));
                CHECK(!bad.publish(1, 1, observer));
                break;
            }
            case 7: CHECK(!bad.publish(1, 1, observer)); break;
        }
        CHECK(!bad.ok() && !bad.publish(1, 1, observer));
        CHECK(observer.seen == unsigned(fault == 7));
    }
}
} // namespace
int main() {
    controllers();
    presentation();
    std::puts("PASS controller polling, prediction replacement, ordered output and refusal cases");
}
