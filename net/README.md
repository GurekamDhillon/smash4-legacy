# net

The original rollback and connection code came from Melee Unlocked `port/runtime/mu_net`
at commit `a5a891ee5fc1b2bebd5f8a1a3ee81fe8e556c0d4`. See individual license headers.

The local driver fixture now exercises `input_transport.cpp` and `driver_peer.h` with two
simulations. The transport checks every packed pad before accepting the packet. The
provisional input buffer in `../host/early_input_rules.h` uses the same revision and
trust rules as the original with the new controller fields. See `../tests/rollback/`.

**Local test only.** The eight-byte S4 pad schema is incompatible with Melee Unlocked.
Before any external connection, the full session needs an agreed distinct game ID and
schema, the ENet and Monocypher dependencies, and end-to-end session tests.
`nat_discovery.cpp` uses Winsock and still needs platform work for Linux, Mac and iOS.
