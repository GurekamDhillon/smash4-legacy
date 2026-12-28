# Legacy platform drop reference

Use only after the fighter resolver reaches the normal Squat or Guard interrupt slot. The current supporting line, action, entry flag, held shoulder input and active vertical tilt timer are supplied by the resolver for each replayed tick. Do not infer this window from crouch pose or shield graphics. A competing action must omit the window. Keep it through a pause in the same action. The adapter saves the countdown per fighter.

The local Melee NTSC 1.02 disc, PlCo.dat first structure +0x464 through +0x470, contains 0.66, 6, -0.5 and 2 as big-endian floats. These describe downward magnitude, exclusive tilt age, initial vertical velocity and Squat delay. Source anchors in the supplied Melee tree follow.

* ftCommon/ftCo_Pass.c, ftCo_80099F1C and ftCo_80099F9C require a passable supporting line, stick Y at or below -0.66 and tilt age below six. Exclude the alternate ftCo_800C5240 path.
* ftCommon/ftCo_Squat.c, ftCo_Squat_IASA arms after the preceding interrupt checks. The next two eligible Squat updates decrement the counter and only the last rechecks platform support. A failed last check leaves the latch spent.
* ftCommon/ftCo_Guard.c calls ftCo_8009A080 after competing checks. The stock branch in ftCo_Pass.c needs held L/R and passes immediately. No MU_NATIVE extension.
* ftCo_8009A228 and mp/mpcoll.c mpUpdateFloorSkip require the recipient to transition airborne, clamp drift, apply the returned vertical velocity, enter Pass, skip just the current supporting line and set the tilt timer. No global collision disable.

The synthetic two-seat test covers the adapter request and rollback. Actual game callbacks, line identities and collision outcomes still require live verification.
