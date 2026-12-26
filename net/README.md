# net

The original rollback and connection code came from Melee Unlocked `port/runtime/mu_net`
at commit `a5a891ee5fc1b2bebd5f8a1a3ee81fe8e556c0d4`. See individual license headers.

The local driver fixture now exercises `input_transport.cpp` and `driver_peer.h` with two
simulations. The transport checks every packed pad before accepting the packet. The
provisional input buffer in `../host/early_input_rules.h` uses the same revision and
trust rules as the original with the new controller fields. See `../tests/rollback/`.

**Local test only.** The native driver uses `driver_match.h`, protocol 0x5304,
descriptor tag S4SD and build prefix `s4-pad1/`. It never sends an old game command
to interpret the new pads. The host supplies exactly one pad or a heartbeat per tick.
The matcher precludes hidden setup delay, caps prediction at seven and releases
audio only after confirmation. The separate native session test in
`tests/session/` links installed ENet and Monocypher libraries and exercises actual
sessions. The provisional identifiers still need agreement before a public connection.
Descriptor format 4 includes the gameplay profile. The negotiated profile
survives a rematch. Peers reject different profiles before the first input,
even when all other settings match. Unknown profiles are invalid.

**Vanilla** uses the stock guest with the same raw controller transport,
prediction, rollback, confirmation and audio handling. Both action buffers,
the cancel switches and the manual L-cancel mask must be zero. It bypasses
the Legacy controls entirely, including automatic landing-lag reduction.

**Legacy** is the default. It includes a 0–10 press window for each player, five
optional cancel switches and the `manual_l_cancel` byte, all initially zero.
The low two bits select manual timing for players one and two respectively.
Zero gives both players automatic timing. Reserved bits are rejected.
Both peers agree on these settings before play and retain them on rematch.
They never change tick delivery.
The action hook may run again during correction. Modify only checkpointed
state there and defer irreversible effects until the confirmation callback.
An optional hitlag callback supplies one flag per fighter before each input
tick, including replayed ticks. Use the restored simulation to supply it.
The caller raises eligible landing events and reads the corrected fighter
tint as described in [the L-cancel notes](../game/L-CANCEL.md).
Earlier test binaries require a rebuild on both sides.
`nat_discovery.cpp` uses Winsock and still needs platform work for Linux, Mac and iOS.
