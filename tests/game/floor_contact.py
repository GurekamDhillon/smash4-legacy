# SPDX-License-Identifier: GPL-3.0-or-later
"""Offline validation of a stationary, level landing. No title data or addresses."""
from dataclasses import dataclass
from math import isfinite
if __package__:
    from .jump_recovery import Tick
else:
    from jump_recovery import Tick


@dataclass(frozen=True)
class Sample(Tick):
    x: float
    vx: float
    vy: float


def validate(window, *, owner, frame, action, origin, incoming):
    """Validate post-step observations one tick before, on and after contact.

    The caller must provide independently bound owners, ordered status commits
    and the expected position and speed. A level return is not a grounded bit.
    """
    if len(window) != 3 or action not in (22, 23, 24) or frame < 1:
        raise ValueError("invalid contact fixture")
    x, y = origin
    if not all(map(isfinite, (x, y, incoming))) or incoming >= 0:
        raise ValueError("invalid reference")
    for i, sample in enumerate(window):
        if (sample.owner, sample.frame) != (owner, frame + i - 1):
            raise ValueError("owner or tick mismatch")
        if not all(map(isfinite, (sample.x, sample.height, sample.vx, sample.vy))):
            raise ValueError("nonfinite motion")
        if sample.x != x or sample.vx != 0:
            raise ValueError("horizontal motion on stationary branch")
    before, now, after = window
    if before.height <= y or before.vy != incoming:
        raise ValueError("unexpected approach")
    if now.status != action or now.writes != (action,) or after.status != action or after.writes:
        raise ValueError("missing or contradictory landing action")
    if now.height != y or after.height != y or now.vy != 0 or after.vy != 0:
        raise ValueError("landing position or velocity mismatch")
