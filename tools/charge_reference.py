#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""A reference for trireg nets: one with its drivers (P6 M5, step 1), and
capacitive networks of nets joined by switches (step 2), by alias (step 3)
and by inout connections (step 4).

Approved 2026-12-06: docs/notes/p6-charge-storage-proposal.md sections 2
to 4, UNSPECIFIED_BEHAVIOR.md O16, VALUE_SEMANTICS.md 5.7. It is written
from those texts, from VALUE_SEMANTICS.md 5.2 to 5.4 (ranges, drivers'
signals, resolution), O13 (delays declared on nets), the meaning of a
network in docs/notes/mos-switch-proposal.md section 3 (worlds, the
strongest contribution of each point of a root) and section 5 (a forced
wire bit), and IEEE 1800-2023 28.13 and 28.14 (Table 28-8), and shares no
code with the kernel or with valsem.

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


# --- Capacitive networks (step 2) -------------------------------------------

# Table 28-8 by strength 0 to 7: what a resistive device passes on.
REDUCED = (0, 1, 1, 2, 2, 3, 5, 5)


def carry(resistive, point):
    """One point through a switch: Table 28-8 through a resistive one
    (28.14); through another, unchanged but supply becomes strong (28.13)."""
    magnitude = REDUCED[abs(point)] if resistive else min(abs(point), 6)
    return magnitude if point >= 0 else -magnitude


def mos(kind, data, control):
    """The output of nmos, pmos, rnmos or rpmos (28.7, 28.13, 28.14): the
    data's range carried when the control turns it on, z when it turns it
    off, and either of the two when the control is x or z."""
    resistive = kind.startswith('r')
    passed = (carry(resistive, data[0]), carry(resistive, data[1]))
    on = '0' if kind.endswith('pmos') else '1'
    if control == on:
        return passed
    if control in 'xz':
        return (min(passed[0], 0), max(passed[1], 0))
    return Z


def conducts(kind, control):
    """'on', 'off' or 'x' for a bidirectional switch (28.8), or for 'alias',
    the bits an alias joins (10.11), which are always the same."""
    if kind in ('tran', 'rtran', 'alias'):
        return 'on'
    if control in 'xz':
        return 'x'
    return 'on' if control == ('0' if kind.endswith('0') else '1') else 'off'


def bufif1(data, enable, s0=6, s1=6):
    """A bufif1's output (28.6, Table 28-5), as ranges: its data's signal
    when enabled, z when not, and either of the two for an x or z enable."""
    value = 'x' if data in 'xz' else data
    on = signal(value, s0, s1)
    if enable == '1':
        return on
    if enable == '0':
        return Z
    return (min(on[0], 0), max(on[1], 0))


def through(kind, point):
    """One point across a join: unchanged across the bits an alias joins,
    which are one physical net (10.11); else through a switch (carry)."""
    return point if kind == 'alias' else carry(kind.startswith('r'), point)


def reach(count, joined, source, point, allowed):
    """The strongest contribution of one point at `source` at each node,
    through the joins that conduct, (a, b, kind); None where it does not
    reach. Nodes outside `allowed` neither take nor pass it."""
    best = [None] * count
    best[source] = point
    frontier = [source]
    while frontier:
        here = frontier.pop()
        for a, b, kind in joined:
            for x, y in ((a, b), (b, a)):
                if x != here or not allowed[y]:
                    continue
                passed = through(kind, best[here])
                if best[y] is None or abs(passed) > abs(best[y]):
                    best[y] = passed
                    frontier.append(y)
    return best


def outcome(choices):
    """VALUE_SEMANTICS.md 5.4 at one node: one set of points per origin; for
    each choice of one point from each set the strongest wins, equal ones on
    both sides give x over both; the hull of every outcome."""
    low, high = None, None
    for pick in itertools.product(*choices):
        strongest = max((abs(p) for p in pick), default=0)
        sides = {p for p in pick if abs(p) == strongest} or {0}
        lo, hi = (-strongest, strongest) if len(sides) == 2 else (next(iter(sides)),) * 2
        low = lo if low is None else min(low, lo)
        high = hi if high is None else max(high, hi)
    return Z if low is None else (low, high)


def hull(a, b):
    return (min(a[0], b[0]), max(a[1], b[1]))


class Network:
    """Nets joined by bidirectional switches, with drivers and MOS switches
    whose inputs may be nets of the network (O16, proposal section 3).

    Nodes are wires or trireg bits. Each change of a register is one change:
    the devices are evaluated, each component of nets whose origins or
    switches changed is resolved once with the stored values from before,
    and then the devices that read the new values, and so on until nothing
    changes. Resolving a component, in each world of its uncertain switches:
    the drivers' range at each node; then the charge of each trireg node
    whose range may be z, routed only among such nodes; the value is the
    drivers' range with that charge (with_charge). The result is the hull
    over the worlds; each trireg stores its value's four states, and its
    decay starts when its drivers turn off in every world.
    """

    def __init__(self):
        self.kinds, self.sizes, self.decays = [], [], []
        self.switches = []  # (a, b, kind, control register or None)
        self.devices = []  # (node, function of registers and values)
        self.changes = []  # per node: (time, range)
        self.forced = {}  # wire node -> the value forced on it

    def node(self, kind, size=None, decay=None):
        self.kinds.append(kind)
        self.sizes.append(size)
        self.decays.append(decay)
        self.changes.append([])
        return len(self.kinds) - 1

    def switch(self, a, b, kind, control=None):
        self.switches.append((a, b, kind, control))

    def device(self, node, function):
        self.devices.append((node, function))

    def _component(self, node):
        seen, frontier = {node}, [node]
        while frontier:
            here = frontier.pop()
            for a, b, _, _ in self.switches:
                for x, y in ((a, b), (b, a)):
                    if x == here and y not in seen:
                        seen.add(y)
                        frontier.append(y)
        return sorted(seen)

    def _roots(self):
        """The devices' signals, then one force root for each node. A forced
        wire bit has no other root: its devices are left out, and the force
        is a root at strong (MOS/port contract 5)."""
        devices = [(node, Z if node in self.forced else function(self.regs, self.values))
                   for node, function in self.devices]
        return devices + [(node, signal(self.forced[node]) if node in self.forced else Z)
                          for node in range(len(self.kinds))]

    def _states(self):
        return [conducts(kind, None if control is None else self.regs[control])
                for _, _, kind, control in self.switches]

    def _solve(self, nodes, roots, states):
        count = len(self.kinds)
        inside = set(nodes)
        everywhere = [True] * count
        uncertain = [i for i, s in enumerate(states)
                     if s == 'x' and self.switches[i][0] in inside]
        value = {n: None for n in nodes}
        physical = {n: Z for n in nodes}
        for world in itertools.product((False, True), repeat=len(uncertain)):
            on = {i for i, s in enumerate(states) if s == 'on'} | {
                i for i, w in zip(uncertain, world) if w}
            joined = [(a, b, kind) for i, (a, b, kind, _) in
                      enumerate(self.switches) if i in on and a in inside]
            choices = {n: [] for n in nodes}
            for node, (lo, hi) in roots:
                if node not in inside or (lo, hi) == Z:
                    continue
                arrivals = {n: set() for n in nodes}
                for point in range(lo, hi + 1):
                    best = reach(count, joined, node, point, everywhere)
                    for n in nodes:
                        arrivals[n].add(best[n] or 0)
                for n in nodes:
                    choices[n].append(arrivals[n])
            drivers = {n: outcome(choices[n]) for n in nodes}
            open_ = [n in inside and may_be_z(drivers[n]) for n in range(count)]
            held = {n: [] for n in nodes}
            for n in nodes:
                if self.kinds[n] != 'trireg' or not open_[n] or self.stored[n] == 'z':
                    continue
                lo, hi = charge(self.stored[n], self.sizes[n])
                arrivals = {m: set() for m in nodes}
                for point in range(lo, hi + 1):
                    best = reach(count, joined, n, point, open_)
                    for m in nodes:
                        arrivals[m].add(best[m] or 0)
                for m in nodes:
                    held[m].append(arrivals[m])
            for n in nodes:
                here = with_charge(drivers[n], outcome(held[n]))
                value[n] = here if value[n] is None else hull(value[n], here)
                physical[n] = hull(physical[n], drivers[n])
        # The forced bit's own value is its force, whatever arrives there.
        for n in nodes:
            if n in self.forced:
                value[n] = signal(self.forced[n])
        return value, physical

    def _resolve(self, now, nodes, roots, states):
        value, physical = self._solve(nodes, roots, states)
        for n in nodes:
            if self.kinds[n] == 'trireg':
                self.stored[n] = logic(value[n])
                driven = physical[n] != Z
                if driven:
                    self.deadline[n] = None
                elif (self.was_driven[n] and self.deadline[n] is None
                      and self.decays[n] is not None and self.stored[n] in '01'):
                    self.deadline[n] = now + self.decays[n]
                self.was_driven[n] = driven
            if value[n] != self.values[n]:
                self.values[n] = value[n]
                self.changes[n].append((now, value[n]))

    def _settle(self, now, dirty):
        """Resolve the components of the dirty nodes once, then follow the
        devices until nothing changes."""
        roots, states = self._roots(), self._states()
        while True:
            done = set()
            for n in sorted(dirty):
                if n in done:
                    continue
                component = self._component(n)
                done.update(component)
                self._resolve(now, component, roots, states)
            new_roots, new_states = self._roots(), self._states()
            dirty = {node for (node, r), (_, old) in zip(new_roots, roots) if r != old}
            for i, (a, _, _, _) in enumerate(self.switches):
                if new_states[i] != states[i]:
                    dirty.add(a)
            roots, states = new_roots, new_states
            if not dirty:
                self.roots, self.states = roots, states
                return

    def start(self, regs):
        """Time 0: every net starts as x (its size for a trireg) and stores
        x; every component is resolved."""
        self.regs = dict(regs)
        self.values = [(-s, s) if k == 'trireg' else (-6, 6)
                       for k, s in zip(self.kinds, self.sizes)]
        self.first = list(self.values)
        self.stored = ['x' if k == 'trireg' else None for k in self.kinds]
        self.was_driven = [False] * len(self.kinds)
        self.deadline = [None] * len(self.kinds)
        self._settle(0, set(range(len(self.kinds))))

    def advance(self, until):
        """The decays that fall due before `until` (28.16.2.1 a)."""
        while True:
            due = [(d, n) for n, d in enumerate(self.deadline) if d is not None and d < until]
            if not due:
                return
            now, n = min(due)
            self.deadline[n] = None
            self.stored[n] = 'x'
            self._settle(now, {n})

    def set(self, now, reg, value):
        """A register changes at `now`."""
        self.advance(now)
        self.regs[reg] = value
        roots, states = self._roots(), self._states()
        dirty = {node for (node, r), (_, old) in zip(roots, self.roots) if r != old}
        dirty |= {self.switches[i][0] for i in range(len(states)) if states[i] != self.states[i]}
        if dirty:
            self._settle(now, dirty)

    def force(self, now, node, value):
        """force on a wire bit at `now`; a later force replaces it."""
        assert self.kinds[node] == 'wire'
        self.advance(now)
        self.forced[node] = value
        self._settle(now, {node})

    def release(self, now, node):
        """release of a wire bit: its drivers resolve it again."""
        self.advance(now)
        del self.forced[node]
        self._settle(now, {node})

    def view(self, node):
        """An object sample_lines in the generators can read."""
        network = self

        class View:
            first = network.first[node]
            changes = network.changes[node]

            def advance(self, until):
                network.advance(until)
        return View()
