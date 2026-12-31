"""Review one actor's post-step landing trace from the US v304 observer.

Start at the contact tick. Supply every subsequent tick through the first
rise, or the complete control interval. Keep status writes in commit order.
This measures the observed response. It cannot infer when an input was
accepted or when the fighter became actionable.
SPDX-License-Identifier: GPL-3.0-or-later
"""
from dataclasses import dataclass
from math import isfinite


@dataclass(frozen=True)
class Tick:
    owner: int
    frame: int
    height: float
    status: int
    writes: tuple[int, ...]


@dataclass(frozen=True)
class Recovery:
    startup: int      # elapsed ticks from contact to squat
    rise: int         # elapsed ticks from contact to upward movement
    aerial: bool      # an aerial jump also committed on the takeoff tick


def measure(rows, landing, duration, *, control=False):
    """Check a stationary, level-ground jump with no other action or hit."""
    if landing not in (22, 23, 24) or type(duration) is not int or duration <= 0 or not rows:
        raise ValueError("invalid landing experiment")
    contact = rows[0]
    if contact.status != landing or contact.writes != (landing,):
        raise ValueError("missing contact")
    start = None
    previous = landing
    for offset, row in enumerate(rows):
        if row.owner != contact.owner or row.frame != contact.frame + offset:
            raise ValueError("owner changed or tick missing")
        if not isfinite(row.height) or row.status != (row.writes[-1] if row.writes else previous):
            raise ValueError("invalid height or unexplained state")
        if not offset:
            continue
        if row.height == contact.height:
            if start is None:
                if row.writes == (10,) and not control:
                    start = offset
                elif row.writes and (previous != landing or row.writes != (0,)):
                    raise ValueError("unexpected action before squat")
            elif row.status != 10 or row.writes:
                raise ValueError("interrupted or repeated squat")
            previous = row.status
            continue
        if control or row.height < contact.height or start is None or offset - start != duration:
            raise ValueError("unexpected displacement or startup duration")
        # A frame-end status alone misses the ground jump on a buffered
        # double jump. Require its commit before either aerial status.
        if row.writes not in ((11,), (11, 12), (11, 13)):
            raise ValueError("missing or reordered takeoff")
        return Recovery(start, offset, len(row.writes) == 2)
    if not control or previous != 0 or len(rows) <= duration + 1:
        raise ValueError("incomplete recovery interval")
    return None
