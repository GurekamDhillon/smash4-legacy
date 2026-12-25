# net

Rollback and connection code, copied unchanged from Melee Unlocked `port/runtime/mu_net`
at commit `a5a891ee5fc1b2bebd5f8a1a3ee81fe8e556c0d4`. License: GPL-2.0-or-later (see each file).

Not wired up yet. Task 10 gives it the new controller format and game id.

It does not compile on its own yet. Still needed from Melee Unlocked: `port/runtime/host/early_input_rules.h`,
and the ENet and Monocypher libraries in `port/third_party/`. `nat_discovery.cpp` includes `winsock2.h`, so
Linux, Mac and iOS need another version of that part.
