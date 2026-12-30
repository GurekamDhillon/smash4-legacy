// Builds and parses the input-channel messages, keeps both players' committed pads, and estimates ping and frame-clock offset.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "input_transport.h"
#include <algorithm>

namespace mu_net {
static_assert(kPadWireSize == host::pad_wire::size);

// ---------------------------------------------------------------- fault shim
uint32_t FaultLink::roll() {
  // xorshift32: small, and the same on every compiler, which is the point of a seeded test fault.
  rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5;
  return rng_;
}

bool FaultLink::send(uint8_t channel, const uint8_t* data, size_t size, bool reliable) {
  if (reliable) return inner_.send(channel, data, size, true);
  if (plan_.blackout) { ++dropped; return true; }
  // Held packets count sends, not time: the result does not depend on how fast the test runs.
  std::vector<Held> due;
  for (size_t i = 0; i < held_.size();) {
    if (--held_[i].sends_left == 0) { due.push_back(std::move(held_[i])); held_.erase(held_.begin() + i); }
    else ++i;
  }
  bool ok = true;
  const uint32_t r = roll() % 1000;
  if (r < plan_.drop_per_1000) {
    ++dropped;
  } else if (r < plan_.drop_per_1000 + plan_.reorder_per_1000 && held_.size() < 64) {
    Held h;
    h.sends_left = 1 + roll() % (plan_.max_hold ? plan_.max_hold : 1);
    h.channel = channel;
    h.bytes.assign(data, data + size);
    held_.push_back(std::move(h));
    ++reordered;
  } else {
    ok = inner_.send(channel, data, size, false);
    if (roll() % 1000 < plan_.duplicate_per_1000) { inner_.send(channel, data, size, false); ++duplicated; }
  }
  for (auto& h : due) inner_.send(h.channel, h.bytes.data(), h.bytes.size(), false);
  return ok;
}

// ---------------------------------------------------------------- transport
void InputTransport::reset(int32_t frame_us, int32_t base) {
  *this = InputTransport();
  frame_us_ = frame_us > 0 ? frame_us : 16683;
  base_ = base > 0 ? base : 0;
}

bool InputTransport::commit(int32_t frame, const uint8_t pad[kPadWireSize]) {
  // Final and in order: a frame is committed exactly once, so what the peer simulates can never
  // be changed after the fact by a later call for the same frame.
  if (frame != local_latest_ + 1 || frame >= kGameFrameSpan || !host::pad_wire::valid(pad)) return false;
  Slot& s = local_[index(frame)];
  s.frame = frame;
  std::memcpy(s.pad, pad, kPadWireSize);
  local_latest_ = frame;
  return true;
}

void InputTransport::set_checksum(int32_t frame, uint32_t checksum) {
  // Verbatim, every time: the pair that travels is the one the game gave with its newest pad.
  // Nothing here judges it (not even a zero), so the peer sees exactly what the game said.
  checksum_frame_ = frame;
  checksum_ = checksum;
}

void InputTransport::build_commit(uint64_t now_us, std::vector<uint8_t>& out) {
  out.clear();
  if (local_latest_ < 1) return;
  int32_t first = peer_ack_ + 1;
  // Everything acknowledged: the newest frame still goes out, alone. It carries the frame clock,
  // our acknowledgment and the checksum, and it is the heartbeat the peer's stall timer watches.
  if (first > local_latest_) first = local_latest_;
  if (local_latest_ - first + 1 > kMaxCommitHistory) first = local_latest_ - kMaxCommitHistory + 1;
  const int count = local_latest_ - first + 1;
  Writer w(out);
  w.u8(kMsgCommit);
  w.i32(base_ + local_latest_);
  w.u8((uint8_t)count);
  w.i32(checksum_frame_ > 0 ? base_ + checksum_frame_ : 0);   // 0 stays "none" in every game
  w.u32(checksum_);
  w.i32(base_ + remote_latest_);
  w.u32((uint32_t)now_us);
  static const uint8_t zero[kPadWireSize] = {};
  for (int32_t f = local_latest_; f >= first; --f) {
    const Slot& s = local_[index(f)];
    w.bytes(s.frame == f ? s.pad : zero, kPadWireSize);
  }
  clock_set_ = true;
  clock_frame_ = local_latest_;
  clock_us_ = now_us;
  ++stats_.commits_sent;
}

void InputTransport::build_ping(uint64_t now_us, std::vector<uint8_t>& out) {
  out.clear();
  Writer w(out);
  w.u8(kMsgPing);
  w.u32((uint32_t)now_us);
  probes_[next_probe_] = {now_us, true};
  next_probe_ = (next_probe_ + 1) % kProbeSlots;
}

// A sender may simulate up to the rollback horizon past our newest pad,
// commit at frame + delay, then send a SAMPLE for the next frame. Native
// peers use zero delay. Transport does not know the negotiated delay, so
// cover every supported value and enforce the same bound on transmission.
static constexpr int kSampleLead = kRollbackHorizon + kMaxInputDelay + 1;

void InputTransport::set_accept_samples(bool on) {
  if (on == accept_samples_) return;
  if (!on) resume_pending_ = true;
  else if (resume_pending_) {
    // An unseen datagram may have a NEWER revision than anything received.
    // At re-enable, even the fastest peer cannot have received a commit
    // beyond local_latest_. Retire every target it could already have sent.
    // Do not extend this boundary with each new commit or repeated enable.
    resume_after_ = local_latest_ + kSampleLead;
    resume_pending_ = false;
  }
  if (!on && !samples_.entries().empty()) {
    retired_target_ = std::max(retired_target_, samples_.entries().back().target);
    samples_.drop_through(retired_target_);  // preserve the spent revisions, last real pad and trust
  }
  accept_samples_ = on;
}

void InputTransport::build_sample(int32_t target, const uint8_t pad[kPadWireSize], std::vector<uint8_t>& out) {
  out.clear();
  if (target < 1 || target >= kGameFrameSpan || target > remote_latest_ + kSampleLead ||
      !host::pad_wire::valid(pad)) return;
  Writer w(out);
  w.u8(kMsgSample);
  w.u8(kSampleVersion);
  w.i32(base_ + target);
  w.u8(0);   // the sender's slot: one remote player today, so it is not needed to tell them apart
  w.bytes(pad, kPadWireSize);
  if (++sample_revision_ == 0) ++sample_revision_;  // zero denotes an unversioned sender
  w.u32(sample_revision_);
  static const uint8_t reserved[kSampleSize - 19] = {};
  w.bytes(reserved, sizeof reserved);
  ++stats_.samples_sent;
}

bool InputTransport::local_pad(int32_t frame, uint8_t out[kPadWireSize]) const {
  const Slot& s = local_[index(frame)];
  if (frame < 1 || s.frame != frame) { std::memset(out, 0, kPadWireSize); return false; }
  std::memcpy(out, s.pad, kPadWireSize);
  return true;
}

bool InputTransport::remote_pad(int32_t frame, uint8_t out[kPadWireSize]) const {
  const Slot& s = remote_[index(frame)];
  if (frame < 1 || s.frame != frame) { std::memset(out, 0, kPadWireSize); return false; }
  std::memcpy(out, s.pad, kPadWireSize);
  return true;
}

void InputTransport::measure_sample(int32_t target, const uint8_t* pad, uint64_t now_us, bool adjacent) {
  const auto* e = samples_.best(target, target - 1);
  if (!e) return;
  auto& lead = stats_.sample_lead;
  if (e->seen_us > now_us) { ++lead.clock_errors; return; }
  if (e->seen_us == now_us) { ++lead.same_poll; return; }
  ++lead.earlier;
  lead.max_us = std::max(lead.max_us, now_us - e->seen_us);

  // Strict witness, using one receiver clock. The prior target was
  // committed before both ordered revisions arrived, and neither revision
  // shared a poll with the other or with this target's commit. Never infer
  // a press from a reconnect or a release from a controller disconnect.
  if (!adjacent || target <= 1 || !e->ordered_pair || e->prior_us <= last_progress_us_) return;
  const Slot& previous = remote_[index(target - 1)];
  host::pad_wire::Values start, press, turn, end;
  if (previous.frame != target - 1 || !host::pad_wire::decode(previous.pad, start) ||
      !host::pad_wire::decode(e->prior, press) || !host::pad_wire::decode(e->pad, turn) ||
      !host::pad_wire::decode(pad, end) || !start.kind || start.kind != press.kind ||
      start.kind != turn.kind || start.kind != end.kind) return;
  const auto held = ~start.buttons & press.buttons & turn.buttons & ~end.buttons;
  const auto x = press.axes[0], y = turn.axes[0];
  if (!held || !((x <= -30 && y >= 30) || (x >= 30 && y <= -30))) return;
  if (++lead.gestures == 1) {
    lead.first_target = target;
    lead.press_us = now_us - e->prior_us;
    lead.turn_us = now_us - e->seen_us;
  }
}

bool InputTransport::on_commit(Reader& r, size_t size, uint64_t now_us, std::vector<uint8_t>& reply) {
  const int32_t wire_frame = r.i32();
  const int count = r.u8();
  const int32_t wire_checksum_frame = r.i32();
  const uint32_t checksum = r.u32();
  const int32_t wire_ack = r.i32();
  const uint32_t stamp = r.u32();
  // Every number is checked against what can be true before a byte of pad data is read: the
  // length must be exact, the history cannot reach before frame 1, and the peer cannot have
  // acknowledged a frame this side never sent.
  if (!r.ok || count < 1 || count > kMaxCommitHistory || size != kCommitHeader + (size_t)count * kPadWireSize ||
      wire_frame < count || wire_checksum_frame < 0 || wire_ack < 0) {
    ++stats_.malformed;
    return false;
  }
  // Numbered for another game of this session: a message still in flight from the game before, or
  // the first of the next game from a peer that got there first. Nothing of it is taken, not the
  // acknowledgment and not the checksum, and it is not answered; the peer sends its frames again.
  if (wire_frame <= base_ || wire_frame - base_ >= kGameFrameSpan || wire_ack < base_ || wire_ack - base_ >= kGameFrameSpan) {
    ++stats_.other_game;
    return true;
  }
  const int32_t frame = wire_frame - base_, ack = wire_ack - base_;
  const int32_t checksum_frame = wire_checksum_frame > base_ ? wire_checksum_frame - base_ : 0;
  if (frame < count || ack > local_latest_) {
    ++stats_.malformed;
    return false;
  }
  // Validate the entire history before accepting its ACK or any new frames.
  for (int i = 0; i < count; ++i) {
    if (!host::pad_wire::valid(r.data + kCommitHeader + i * kPadWireSize)) {
      ++stats_.malformed;
      return false;
    }
  }
  ++stats_.commits_received;
  if (ack > peer_ack_) peer_ack_ = ack;

  const int32_t oldest = frame - count + 1;
  const int32_t limit = floor_ + kMaxRemoteLead;
  bool fresh = false;
  if (oldest > remote_latest_ + 1) {
    // The history does not reach what we hold (the peer believes we have more than we do, which
    // only a stale acknowledgment in flight explains). Nothing is taken; our next message tells it.
    ++stats_.gaps;
  } else {
    const uint8_t* pads = r.data + kCommitHeader;
    for (int32_t f = oldest; f <= frame; ++f) {
      const uint8_t* pad = pads + (size_t)(frame - f) * kPadWireSize;   // newest first
      if (f <= remote_latest_) {
        const Slot& held = remote_[index(f)];
        if (held.frame == f && std::memcmp(held.pad, pad, kPadWireSize) != 0) ++stats_.conflicts;
        continue;   // the first commit of a frame stands
      }
      if (f > limit) { ++stats_.too_far_ahead; break; }
      Slot& s = remote_[index(f)];
      s.frame = f;
      std::memcpy(s.pad, pad, kPadWireSize);
      arrived_[f % kArrivalHistory] = now_us;
      if (!samples_.entries().empty()) measure_sample(f, s.pad, now_us, !fresh);
      samples_.confirm(f, s.pad);
      remote_latest_ = f;
      fresh = true;
    }
  }

  // At match end several COMMITs can repeat the final pad as confirmation catches up.
  // Order those heartbeats on the sender's 32-bit clock, including wrap, so a late
  // pre-confirmation packet cannot erase the final check. On a clock tie prefer the
  // higher confirmed frame. Neither heartbeat changes the first-arrival time below.
  const uint32_t elapsed = stamp - remote_commit_stamp_;
  const bool current_heartbeat = frame == newest_remote_seen_ &&
      (elapsed ? elapsed < 0x80000000u : checksum_frame >= remote_checksum_frame_);
  if ((frame > newest_remote_seen_ || current_heartbeat) && frame <= limit) {
    remote_commit_stamp_ = stamp;
    remote_checksum_frame_ = checksum_frame;
    remote_checksum_ = checksum;
  }
  if (frame > newest_remote_seen_ && frame <= limit) {
    newest_remote_seen_ = frame;
    // One sample per new frame, on its first arrival: when the peer sent frame F (now, less half
    // the round trip) against when this side sent its own latest frame. A late duplicate of an old
    // frame would only measure the network's delay, so it is not sampled.
    if (clock_set_) {
      int64_t offset = (int64_t)now_us - (int64_t)(ping_us_ / 2) - (int64_t)clock_us_ + (int64_t)frame_us_ * ((int64_t)clock_frame_ - frame);
      offset = std::max<int64_t>(-(1 << 30), std::min<int64_t>(1 << 30, offset));
      offsets_[offset_next_] = (int32_t)offset;
      offset_next_ = (offset_next_ + 1) % kTimeSyncSamples;
      if (offset_count_ < kTimeSyncSamples) ++offset_count_;
    }
  }
  if (fresh) {
    last_progress_us_ = now_us;
    Writer w(reply);
    w.u8(kMsgAck);
    w.i32(base_ + remote_latest_);
    w.u32(stamp);
    ++stats_.acks_sent;
  }
  return true;
}

bool InputTransport::on_message(const uint8_t* data, size_t size, uint64_t now_us, std::vector<uint8_t>& reply) {
  reply.clear();
  if (!data || size < 1 || size > kCommitHeader + (size_t)kMaxCommitHistory * kPadWireSize) { ++stats_.malformed; return false; }
  Reader r(data, size);
  const uint8_t type = r.u8();
  // A round trip over two seconds is not a measurement, it is a stale or invented stamp.
  auto take_round_trip = [&](uint32_t echoed) {
    const uint32_t rtt = (uint32_t)now_us - echoed;
    if (rtt > 2000000u || rtt > now_us) return;
    const uint64_t sent = now_us - rtt;
    // Ordering the local send times keeps delayed ACKs and pregame PONGs
    // from replacing a newer measurement. ACK progress remains independent.
    if (has_ping_ && sent <= last_rtt_sent_us_) return;
    last_rtt_sent_us_ = sent;
    ping_us_ = rtt;
    has_ping_ = true;
  };
  switch (type) {
    case kMsgCommit:
      return on_commit(r, size, now_us, reply);
    case kMsgAck: {
      const int32_t wire_ack = r.i32();
      const uint32_t echoed = r.u32();
      if (!r.done() || wire_ack < 0) break;
      if (wire_ack < base_ || wire_ack - base_ >= kGameFrameSpan) { ++stats_.other_game; return true; }   // as for a COMMIT
      const int32_t ack = wire_ack - base_;
      if (ack > local_latest_) break;
      if (ack > peer_ack_) peer_ack_ = ack;
      take_round_trip(echoed);
      ++stats_.acks_received;
      return true;
    }
    case kMsgPing: {
      const uint32_t stamp = r.u32();
      if (!r.done()) break;
      Writer w(reply);
      w.u8(kMsgPong);
      w.u32(stamp);
      return true;
    }
    case kMsgPong: {
      const uint32_t echoed = r.u32();
      if (!r.done()) break;
      // PONG has no game number. Never take it across a transport reset
      // or let a duplicate count twice. Check expiry on the full clock.
      for (auto& probe : probes_) {
        if (!probe.pending || uint32_t(probe.sent_us) != echoed || now_us < probe.sent_us) continue;
        probe.pending = false;
        if (now_us - probe.sent_us <= 2000000u) {
          take_round_trip(echoed);
          break;
        }
      }
      return true;
    }
    case kMsgSample: {
      // An early input. The length is checked so a build that sends them is held to the format.
      // Only a COMMIT can ever move the confirmed-input watermark: a sample is kept aside for
      // prediction, and only while this side takes them, for a frame not committed yet.
      if (size != kSampleSize) break;
      const uint8_t version = r.u8();
      const int32_t wire = r.i32();
      (void)r.u8();   // the sender's slot
      uint8_t pad[kPadWireSize];
      r.bytes(pad, kPadWireSize);
      const uint32_t revision = r.u32();   // 0 from a build before it: the reserved bytes
      if (!r.ok) break;
      if (version != kSampleVersion) { ++stats_.samples_ignored; return true; }
      if (!accept_samples_) {
        // Remember only the ordering boundary. A duplicate after re-enable
        // must not revive an input that arrived while the player opted out.
        if (wire > base_ && wire - base_ < kGameFrameSpan && wire - base_ > remote_latest_ &&
            wire - base_ <= floor_ + kMaxRemoteLead && host::pad_wire::valid(pad)) {
          retired_target_ = std::max(retired_target_, wire - base_);
          if (revision && (!retired_revision_ || int32_t(revision - retired_revision_) > 0))
            retired_revision_ = revision;
        }
        ++stats_.samples_ignored;
        return true;
      }
      if (wire <= base_ || wire - base_ >= kGameFrameSpan) { ++stats_.other_game; return true; }
      const int32_t frame = wire - base_;
      if (frame > floor_ + kMaxRemoteLead) { ++stats_.samples_ignored; return true; }
      if (!host::pad_wire::valid(pad)) break;
      if (revision ? retired_revision_ && int32_t(revision - retired_revision_) <= 0 : frame <= retired_target_) {
        ++stats_.samples_ignored;
        return true;
      }
      // A sender can revise its first eligible target back into the
      // post-toggle exclusion window. Use only the ordering information
      // to withdraw earlier guesses, even if they arrive out of order.
      if (frame <= remote_latest_ || frame <= resume_after_) {
        samples_.retire_revision(revision);
        ++stats_.samples_ignored;
        return true;
      }
      // Buffer::add reports success even when trust is exhausted. Preserve
      // retirement of late revisions above, but only count retained hints.
      if (samples_.ignored() || !samples_.add(frame, pad, revision, now_us)) {
        ++stats_.samples_ignored;
        return true;
      }
      ++stats_.samples_received;
      return true;
    }
    default:
      break;
  }
  ++stats_.malformed;
  return false;
}

int32_t InputTransport::time_offset_us() const {
  const int n = offset_count_;
  if (n <= 0) return 0;
  int32_t sorted[kTimeSyncSamples];
  std::copy(offsets_, offsets_ + n, sorted);
  std::sort(sorted, sorted + n);
  // The outer thirds are where a delayed packet or a hitch on either side lands.
  const int skip = n / 3, end = n - skip;
  int64_t sum = 0;
  for (int i = skip; i < end; ++i) sum += sorted[i];
  return (int32_t)(sum / (end - skip));
}

}  // namespace mu_net
