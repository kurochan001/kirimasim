#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""A reference for one trireg net and its drivers (P6 M5, step 1).

Approved 2026-12-06: docs/notes/p6-charge-storage-proposal.md sections 2
and 4, UNSPECIFIED_BEHAVIOR.md O16, VALUE_SEMANTICS.md 5.7. It is written
from those texts and from VALUE_SEMANTICS.md 5.2 to 5.4 (ranges, drivers'
signals, resolution) and O13 (delays declared on nets), and shares no code
with the kernel or with valsem.

A signal is a range (lo, hi) on the line from -7 to +7 of
VALUE_SEMANTICS.md 5.2; (0, 0) is z.
"""

import itertools

Z = (0, 0)
SIZES = {'small': 1, 'medium': 2, 'large': 4}
NAMES = ('Hi', 'Sm', 'Me', 'We', 'La', 'Pu', 'St', 'Su')


def signal(value, s0=6, s1=6):
    """The range a driver gives for '0', '1', 'x', 'z', 'L' or 'H' at its
    strengths (VALUE_SEMANTICS.md 5.3)."""
    return {'0': (-s0, -s0), '1': (s1, s1), 'x': (-s0, s1), 'z': Z,
            'L': (-s0, 0), 'H': (0, s1)}[value]


def resolve(ranges):
    """The range of a wire from its drivers' ranges (VALUE_SEMANTICS.md 5.4):
    for every choice of one point from each driver the strongest point
    wins, and points of equal strength on both sides give x over both; the
    result is the narrowest range that holds every outcome. No driver, or
    only z, gives z."""
    choices = [range(lo, hi + 1) for lo, hi in ranges if (lo, hi) != Z]
    if not choices:
        return Z
    low, high = 7, -7
    for pick in itertools.product(*choices):
        strongest = max(abs(p) for p in pick)
        sides = {p for p in pick if abs(p) == strongest}
        lo, hi = (-strongest, strongest) if len(sides) == 2 else (sides.pop(),) * 2
        low, high = min(low, lo), max(high, hi)
    return (low, high)


def may_be_z(r):
    """L, H or z: a range that reaches 0 from one side only, or is 0."""
    lo, hi = r
    return lo <= 0 <= hi and (lo == 0 or hi == 0)


def logic(r):
    """The 4-state value of a range (VALUE_SEMANTICS.md 5.2), L and H as x."""
    lo, hi = r
    if r == Z:
        return 'z'
    if hi < 0:
        return '0'
    if lo > 0:
        return '1'
    return 'x'


def charge(stored, size):
    """A stored value at its size (O16)."""
    return {'0': (-size, -size), '1': (size, size), 'x': (-size, size), 'z': Z}[stored]


def with_charge(physical, held):
    """O16: the drivers' range where it cannot be z; the charge where it is
    z; where it is L or H, the hull of its driven end and the charge."""
    if physical == Z:
        return held
    if not may_be_z(physical) or held == Z:
        return physical
    lo, hi = physical
    driven = (lo, -1) if hi == 0 else (1, hi)
    return (min(driven[0], held[0]), max(driven[1], held[1]))


def show(r):
    """%v of a range (21.2.1.4, VALUE_SEMANTICS.md 5.2)."""
    lo, hi = r
    zero = -lo if lo < 0 else 0
    one = hi if hi > 0 else 0
    if r == Z:
        return 'HiZ'
    if lo == hi:
        return NAMES[max(zero, one)] + ('1' if one else '0')
    if lo > 0 or hi < 0:
        weak, strong = sorted((abs(lo), abs(hi)))
        return f'{strong}{weak}' + ('1' if one else '0')
    if zero == 0 or one == 0:
        return NAMES[max(zero, one)] + ('H' if one else 'L')
    if zero == one:
        return NAMES[zero] + 'X'
    return f'{zero}{one}X'


class Trireg:
    """One bit of a trireg (O16): its drivers' resolved range is given at
    each change, with its charge size, its decay time and the rise and
    fall delays declared on it (O13), all in ticks.

    Changes are given in time order. At one time the drivers' change comes
    first, then a decay or a delay of 0 that it starts; the caller keeps a
    decay or a delayed update from falling due at a time when the drivers
    change, where the order of the two is not set.
    """

    def __init__(self, size, decay=None, delays=None, initial=(-6, 6)):
        self.size = size
        self.decay = decay
        self.delays = delays  # (rise, fall) or None
        self.stored = 'x'
        self.was_driven = False
        self.deadline = None  # when the decay falls due
        self.forced = None
        self.physical = Z
        # Before the drivers first act, written bits are x at the drivers'
        # strength (VALUE_SEMANTICS.md 5.3).
        self.value = initial  # the trireg node
        self.shown = initial  # the net, after its declared delay
        self.first = initial
        self.pending = None  # (time, value) of the declared delay
        self.changes = []  # (time, the net's range)

    def _transition(self, before, after):
        """O13 with the trireg's two delays (28.16.2): to 1 the rise delay,
        to 0 the fall delay, to x and z the smaller; a change of strength
        alone takes none."""
        a, b = logic(before), logic(after)
        if a == b:
            return 0
        rise, fall = self.delays
        return {'1': rise, '0': fall}.get(b, min(rise, fall))

    def _publish(self, now, value, decayed):
        """O13: one pending update, as a continuous assignment's delay
        (10.3.3); a decay publishes its x with no delay (O16)."""
        if self.pending is not None and self.pending[1] == value:
            return
        if self.pending is None and self.shown == value:
            return
        if self.shown == value:
            self.pending = None
            return
        delay = 0 if decayed else self._transition(self.shown, value)
        self.pending = (now + delay, value)

    def _resolve(self, now, decayed=False):
        if self.forced is not None and self.delays is None:
            # The force is on the trireg node: it is a driver (O16).
            value, driven = self.forced, True
        else:
            value = with_charge(self.physical, charge(self.stored, self.size))
            driven = self.physical != Z
        self.stored = logic(value)
        if driven:
            # 28.16.2.1 b): a driver turned on ends the decay.
            self.deadline = None
        elif (self.was_driven and self.deadline is None and self.decay is not None
              and self.stored in '01'):
            # 28.16.2.1: it starts when the drivers turn off.
            self.deadline = now + self.decay
        self.was_driven = driven
        self.value = value
        if self.delays is None:
            if self.forced is None:
                self.changes.append((now, value))
        else:
            self._publish(now, value, decayed)

    def advance(self, until):
        """Everything that falls due before `until`, in time order."""
        while True:
            due = [t for t in (self.deadline, self.pending and self.pending[0])
                   if t is not None and t < until]
            if not due:
                return
            now = min(due)
            if self.pending is not None and self.pending[0] == now:
                when, value = self.pending
                self.pending = None
                self.shown = value
                if self.forced is None:
                    self.changes.append((when, value))
                continue
            # 28.16.2.1 a): the held 0 or 1 becomes x.
            self.deadline = None
            self.stored = 'x'
            self._resolve(now, decayed=True)

    def drive(self, now, physical):
        """The drivers' resolved range at `now`."""
        self.advance(now)
        self.physical = physical
        self._resolve(now)
        self.advance(now + 1)

    def force(self, now, value):
        """force on the net. With no declared delay the trireg node is
        forced; with one the net after the delay is (O13)."""
        self.advance(now)
        self.forced = value
        self.changes.append((now, value))
        if self.delays is None:
            self._resolve(now)
        self.advance(now + 1)

    def release(self, now):
        self.advance(now)
        self.forced = None
        if self.delays is None:
            self._resolve(now)
        self.changes.append((now, self.value if self.delays is None else self.shown))
        self.advance(now + 1)


class Wire:
    """A net with no charge: its drivers' range with its own pulls (5.3)."""

    def __init__(self, pulls, initial=(-6, 6)):
        self.pulls = pulls
        self.first = initial
        self.changes = []

    def drive(self, now, physical):
        self.changes.append((now, resolve([physical, *self.pulls])))

    def advance(self, until):
        pass
