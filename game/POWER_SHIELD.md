# Legacy common power shield timing

This is an optional Legacy adapter decision. Vanilla and special guards keep their
existing paths. A true flag denotes eligibility only. Never award a reflect
without resolving projectile type, shield geometry, health and collision.

The GALE01 revision 02 common structure was read with
`tools/melee_stats.py` from the first structure of PlCo.dat. These are the
field offsets from the local Melee Unlocked reference under
`sourceport/extern/melee/src/melee/ft`.

* `types.h` and `fighter.c` use 0.25 at +0x18. Call `next_trigger_age` only on
  an input timer update with resolved, finite analog samples. The first
  threshold crossing has age zero. Reset the timer to 254 on successful entry.
* In `kinds/ftCommon/ftCo_Guard.c`, ftCo_80091A4C and ftCo_80091AD8 require
  a new digital L or R press with age below the +0x2A0 integer 2.
  ftCo_80093694 additionally checks the GuardOn counter. A missed window
  returns to the normal input decision. It does not guarantee a block.
* ftCo_8009388C and ftCo_80093A50 initialize separate counters at +0x2A4
  (1) and +0x2B4 (3). ftCo_80093BC0 and GuardReflect_Anim decrement before
  testing for a negative value. Age zero is entry. Reflection remains
  enabled at ages 0 and 1. The guard flag remains enabled through age 3.
  +0x2B8 is a different timer used by ftCo_80094138.
* ftCo_8009370C configures a separate reflector. `ftcoll.c` tests the
  guard flag before adding shield damage on fighter contact. The two
  windows overlap. Do not infer a projectile outcome from the guard flag.

Only query `power_window` during the admitted common GuardReflect action.
Snapshot the resolved input history, trigger age, action and callback
counter per player. Advance once per relevant callback, respecting freezes
and transitions. The helper neither changes guest state nor installs a hook.
The tests cover adjacent ticks and corrected inputs. Actual owner capture,
input and animation callback order, Yoshi, projectile outcomes, shield damage
and velocity still need separate integration and reference validation.
