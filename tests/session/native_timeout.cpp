// SPDX-License-Identifier: GPL-3.0-or-later
// Link with the same s4_net target as checksum_order. Virtual time and
// in-memory links only, including the real handshake and rematch exchange.
#include "../../net/rollback_session.h"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <deque>

namespace {
using namespace mu_net;
#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #expr); std::exit(1); } } while (0)

struct Wire final : Link {
    struct Message { uint8_t channel; std::vector<uint8_t> bytes; };
    std::deque<Message> queue;
    Wire* opposite = nullptr;
    bool online = true;
    bool connected() const override { return online; }
    bool send(uint8_t channel, const uint8_t* data, size_t size, bool) override {
        opposite->queue.push_back({channel, {data, data + size}});
        return true;
    }
    void poll(uint64_t, const Receiver& consume) override {
        while (!queue.empty()) {
            const auto& msg = queue.front();
            consume(msg.channel, msg.bytes.data(), msg.bytes.size());
            queue.pop_front();
        }
    }
};

struct Pair {
    static constexpr uint64_t limit = 100000;
    uint64_t now = 1000;
    Wire wires[2];
    RollbackSession sessions[2];
    uint8_t neutral[kPadWireSize]{};
    InputTransport snapshot;

    explicit Pair(bool mismatch = false) { connect(mismatch); }
    void connect(bool mismatch = false, uint8_t match = 1) {
        SessionDescriptor d;
        d.build_id = std::string(kPadSchema) + "native-timeout";
        d.players[0].present = d.players[1].present = true;
        d.content_hash[0] = 1;
        d.match_id[0] = match;
        SessionOptions opts;
        opts.pump_thread = opts.time_sync = false;
        opts.max_games = 2;
        opts.early_inputs = true;
        opts.input_limit_us = limit;
        SessionCallbacks callbacks;
        callbacks.now_us = [&] { return now; };
        for (int i : {0,1}) {
            wires[i].opposite = &wires[1-i];
            Bytes32 seed{};
            CHECK(random_bytes(seed.data(), seed.size()));
            auto id = identity_from_seed(seed);
            sessions[i].set_identity(id);
            id.wipe();
            sessions[i].configure(callbacks,opts);
            if (mismatch && i == 1) d.content_hash[0] = 2;
            CHECK(sessions[i].start(d,i,wires[i]));
            CHECK(!sessions[i].counters().setup_matched);
        }
        pump();
        for (auto& s : sessions) {
            CHECK(s.state() == (mismatch ? SessionState::Failed : SessionState::Ready));
            CHECK(s.counters().setup_matched == !mismatch);
        }
    }
    void pump() {
        for (int i = 0; i < 12; ++i) for (auto& s : sessions) s.tick();
    }
    bool exchange(int slot, int frame, bool heartbeat = false) {
        return sessions[slot].driver_exchange(frame,heartbeat ? nullptr : neutral,0,0,snapshot);
    }
    bool finish(int slot, uint32_t check = 123) {
        return sessions[slot].driver_exchange(1,nullptr,1,check,snapshot);
    }
    void start_drain() {
        CHECK(exchange(1,1));
        CHECK(exchange(0,1));
        CHECK(finish(0));
        CHECK(snapshot.remote_latest() == 1 && !snapshot.peer_ack() && !snapshot.remote_checksum_frame());
    }
    void start_wait(int end) {
        CHECK(exchange(1,1));
        for (int f = 1; f <= end; ++f) {
            CHECK(exchange(0,f));
            sessions[1].tick(); // ACK each pad but withhold new commits.
        }
        CHECK(exchange(0,end,true));
        CHECK(snapshot.remote_latest() == 1 && snapshot.peer_ack() == end);
        CHECK(snapshot.stats().acks_received == unsigned(end));
    }
    void noise(int frame) {
        CHECK(sessions[1].send_early_pad(frame+1,neutral));
        CHECK(exchange(1,frame,true)); // duplicate commit
    }
    void expired(int end) {
        CHECK(!exchange(0,end,true));
        CHECK(sessions[0].state() == SessionState::Failed);
        CHECK(sessions[0].counters().peer_gone);
        CHECK(sessions[0].failure_text().find("committed inputs") != std::string::npos);
    }
    void agree(int frames) {
        for (int f = 2; f <= frames; ++f) CHECK(exchange(1,f));
        // Drain by polling, without another driver exchange clearing the old timer.
        pump();
        CHECK(sessions[0].counters().remote_frame == frames);
        std::array<uint8_t,kGameEndPayloadSize> payload{};
        payload[4] = uint8_t(frames);
        payload[8] = 1;
        payload[13] = 0xff;
        payload[14] = 1;
        for (auto& s : sessions) s.on_game_end(payload.data(),payload.size());
        pump();
        for (auto& s : sessions) CHECK(s.next_game() == NextGame::Agreed);
    }
    void rematch(int frames) {
        agree(frames);
        for (auto& s : sessions) {
            CHECK(s.next_game() == NextGame::Agreed && s.begin_next_game());
            CHECK(s.game_index() == 2 && !s.counters().waits && !s.counters().peer_gone);
        }
    }
    void restart() {
        for (auto& s : sessions) s.stop();
        // Fresh virtual connections, same two host session objects.
        for (auto& w : wires) {
            w.queue.clear();
            w.online = true;
        }
        connect(false,2);
        for (auto& s : sessions) {
            const auto c = s.counters();
            CHECK(s.game_index() == 1 && !c.peer_gone && !c.desync && !c.transcript_frames);
            CHECK(!c.remote_frame && !c.local_frame && s.next_game() == NextGame::None);
        }
        start_drain();
        CHECK(finish(1) && finish(0));
        agree(1);
        GameResult a{}, b{};
        CHECK(sessions[0].result(a) && sessions[1].result(b));
        CHECK(a.peer_agreement == 1 && b.peer_agreement == 1 && !a.disconnected && !b.disconnected);
        CHECK(a.transcript_frames == 1 && b.transcript_frames == 1 && a.transcript_digest == b.transcript_digest);
        CHECK(a.match_id[0] == 2 && a.match_id == b.match_id);
    }
};
} // namespace

int main() {
    for (int seat : {0,1}) for (bool silent : {false,true}) {
        Pair p;
        p.start_drain();
        CHECK(p.finish(1) && p.finish(0));
        p.agree(1);
        auto& local = p.sessions[seat];
        GameResult before{}, after{};
        CHECK(local.result(before) && before.peer_agreement == 1 && before.transcript_complete);
        // An exit between the final results poll and the click on Rematch.
        // Do not tick the local session first.
        if (silent) p.wires[seat].online = false;
        else p.sessions[1-seat].stop();
        CHECK(!local.begin_next_game());
        CHECK(local.game_index() == 1 && local.state() == SessionState::Ended);
        CHECK(local.counters().peer_gone && local.next_game() == NextGame::Over);
        CHECK(local.result(after) && !after.disconnected && after.peer_agreement == 1);
        CHECK(before.transcript_digest == after.transcript_digest && before.winner == after.winner);
        p.wires[seat].online = true;
        local.tick();
        CHECK(!local.begin_next_game() && local.game_index() == 1);
        p.restart();
    }
    {
        Pair p;
        p.start_drain();
        for (auto& w : p.wires) w.online = false;
        p.pump();
        for (auto& s : p.sessions) {
            GameResult result{};
            CHECK(s.counters().peer_gone && !s.begin_next_game());
            CHECK(!s.result(result) || (result.disconnected && !result.has_outcome));
        }
        p.restart();
    }
    constexpr int blocked = kRollbackHorizon + 2; // remote frame 1, local frame 9
    {
        Pair mismatch(true);
        Pair matched;
        matched.sessions[0].stop();
        matched.sessions[1].tick();
        CHECK(matched.sessions[1].state() == SessionState::Failed);
        CHECK(matched.sessions[1].counters().setup_matched);
    }
    {
        Pair p;
        CHECK(p.exchange(1,1));
        // Long host pauses alone cannot time out a still-playable prefix.
        for (int f = 1; f <= blocked; ++f) {
            p.now += 2 * Pair::limit;
            CHECK(p.exchange(0,f));
            CHECK(p.sessions[0].counters().waits == unsigned(f == blocked));
        }
        CHECK(!p.snapshot.peer_ack());
        p.now += Pair::limit;
        p.sessions[1].tick(); // all nine acknowledgements arrive at the deadline
        CHECK(p.exchange(0,blocked,true) && p.snapshot.peer_ack() == blocked);
        CHECK(p.snapshot.stats().acks_received == unsigned(blocked));
        ++p.now;
        p.expired(blocked);
    }
    for (int end : {2,blocked}) {
        Pair p;
        p.start_wait(end);
        p.now += Pair::limit;
        p.noise(1);
        CHECK(p.exchange(0,end,true)); // exactly at the deadline
        CHECK(p.snapshot.stats().samples_received && p.snapshot.remote_latest() == 1);
        ++p.now;
        p.noise(1);
        p.expired(end);
    }
    {
        Pair p;
        p.start_wait(blocked);
        p.now += Pair::limit - 1;
        CHECK(p.exchange(1,2));
        CHECK(p.exchange(0,blocked,true) && p.snapshot.remote_latest() == 2);
        p.now += Pair::limit;
        CHECK(p.exchange(0,blocked,true)); // progress bought a fresh interval
        ++p.now;
        p.expired(blocked);
    }
    {
        Pair p;
        p.start_wait(blocked);
        p.now += Pair::limit - 1;
        p.rematch(blocked);
        p.now += 2 * Pair::limit;
        p.start_wait(blocked);
        p.now += Pair::limit + 1;
        p.expired(blocked);
    }
    for (bool ack : {false,true}) {
        Pair p;
        p.start_drain();
        p.now += Pair::limit;
        if (ack) p.noise(1); // ACK with stale checksum cannot buy extra time.
        CHECK(p.finish(0) && p.snapshot.peer_ack() == int(ack));
        CHECK(!p.snapshot.remote_checksum_frame());
        ++p.now;
        CHECK(!p.finish(0));
        CHECK(p.sessions[0].state() == SessionState::Failed && p.sessions[0].counters().peer_gone);
        CHECK(p.sessions[0].failure_text().find("final input ACK and checksum") != std::string::npos);
    }
    {
        Pair p;
        p.start_drain();
        p.now += Pair::limit;
        CHECK(p.finish(1) && p.finish(0));
        CHECK(p.snapshot.peer_ack() == 1 && p.snapshot.remote_checksum_frame() == 1);
        p.now += Pair::limit + 1;
        CHECK(p.finish(0)); // A completed drain is stable.
    }
    {
        Pair p;
        p.start_drain();
        p.now += Pair::limit + 1;
        CHECK(!p.finish(1,456)); // Divergence is still sent to the other side.
        CHECK(!p.finish(0));
        CHECK(p.sessions[0].counters().desync && !p.sessions[0].counters().peer_gone);
    }
    {
        Pair p;
        p.start_drain();
        p.rematch(1);
        p.now += Pair::limit + 1;
        p.start_drain();
        CHECK(p.finish(1) && p.finish(0));
    }
    std::puts("PASS native timeout, ACK/sample/duplicate traffic, progress, final drain, desync, rematch and late exits");
}
