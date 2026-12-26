# net

The original rollback and connection code came from Melee Unlocked `port/runtime/mu_net`
at commit `a5a891ee5fc1b2bebd5f8a1a3ee81fe8e556c0d4`. See individual license headers.

The local driver fixture now exercises `input_transport.cpp` and `driver_peer.h` with two
simulations. The transport checks every packed pad before accepting the packet. The
provisional input buffer in `../host/early_input_rules.h` uses the same revision and
trust rules as the original with the new controller fields. See `../tests/rollback/`.

**Local test only.** The native driver uses `driver_match.h`, protocol 0x5301,
descriptor tag S4SD and build prefix `s4-pad1/`. It never sends an old game command
to interpret the new pads. The host supplies exactly one pad or a heartbeat per tick.
The matcher precludes hidden setup delay, caps prediction at seven and releases
audio only after confirmation. The separate Windows session test in
`tests/session/` links installed ENet and Monocypher libraries and exercises actual
sessions. The provisional identifiers still need agreement before a public connection.
`nat_discovery.cpp` uses Winsock and still needs platform work for Linux, Mac and iOS.
