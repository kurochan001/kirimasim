#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""A plain reference for module paths (P6 M1).

Written from IEEE 1800-2023 clause 30 (Tables 30-2 and 30-3, 30.4.3, 30.5.3,
30.6), 9.4.2, the scalar contract (docs/notes/specify-p1-proposal.md) and the
approved M1 proposal (docs/notes/p6-module-paths-proposal.md), as
UNSPECIFIED_BEHAVIOR.md O6 and O12 read them. It shares no code with the
kernel: it takes every timed change at once and walks the list in time order,
where the kernel keeps state between events.

The model of one destination bit:
- each source has timed changes; a path records the time of its source's
  latest change, and whether that change matched the path's edge. A path
  from a vector source (a list of bit names, the rightmost first) counts a
  change of any of its bits, and an edge-sensitive one only the changes of
  its rightmost bit (30.4.3, 30.5.3);
- the functional value is a function of the sources; it arrives when they
  change (no distributed delay);
- when the functional value changes, the eligible paths whose source changed
  most recently give the delay, the smallest for the transition from the
  published value; with no eligible path, the change publishes at once;
- a change back to the published value cancels a pending one; a change to
  the pending value keeps its deadline; any other replaces it.

Values are '0', '1', 'x', 'z', and 'L' and 'H' for the ranges of 7.3.1 that
a three-state driver gives with an unknown control: their logic value is x.
A change that keeps the logic value takes no delay (O12: the delay is
selected from the logic transition).
"""

ORDER = ('01', '10', '0z', 'z1', '1z', 'z0', '0x', 'x1', '1x', 'x0', 'xz', 'zx')

# 9.4.2: the transitions that are a posedge and a negedge.
POSEDGE = {'01', '0x', '0z', 'x1', 'z1'}
NEGEDGE = {'10', '1x', '1z', 'x0', 'z0'}


def table(delays):
    """The twelve transition delays of a path from its 1, 2, 3, 6 or 12 values."""
    if len(delays) == 12:
        return dict(zip(ORDER, delays))
    if len(delays) == 1:
        known = dict.fromkeys(ORDER[:6], delays[0])
    elif len(delays) == 2:
        # Table 30-2: a transition takes the rise delay when it goes up from
        # its start, and the fall delay when it goes down.
        rise, fall = delays
        known = {'01': rise, '10': fall, '0z': rise, 'z1': rise, '1z': fall, 'z0': fall}
    elif len(delays) == 3:
        rise, fall, off = delays
        known = {'01': rise, '10': fall, '0z': off, 'z1': rise, '1z': off, 'z0': fall}
    elif len(delays) == 6:
        known = dict(zip(ORDER, delays))
    else:
        raise ValueError(f'{len(delays)} delays')
    # Table 30-3: into x as soon as possible, out of x as late as possible.
    known['0x'] = min(known['0z'], known['01'])
    known['1x'] = min(known['1z'], known['10'])
    known['zx'] = min(known['z1'], known['z0'])
    known['x0'] = max(known['z0'], known['10'])
    known['x1'] = max(known['z1'], known['01'])
    known['xz'] = max(known['1z'], known['0z'])
    return known


def net_table(delays):
    """The twelve transition delays of a net's delay or a gate's (28.16,
    Table 28-9) from its 1, 2 or 3 values: to 1 the rise delay, to 0 the fall
    delay, to z the turn-off delay (with two values, the smaller of the two),
    and to x the smallest. A net delay (O13) uses it with run() and one path
    from every source, so that the delay counts from the change that makes
    the resolved value."""
    if len(delays) == 1:
        rise = fall = off = delays[0]
    elif len(delays) == 2:
        rise, fall = delays
        off = min(rise, fall)
    elif len(delays) == 3:
        rise, fall, off = delays
    else:
        raise ValueError(f'{len(delays)} delays')
    to = {'1': rise, '0': fall, 'z': off, 'x': min(rise, fall, off)}
    return {change: to[change[1]] for change in ORDER}


def logic(value):
    """The four-state value of a published value."""
    return 'x' if value in 'LH' else value


def matches(edge, change):
    """Whether a change of the source makes a path with this edge eligible."""
    if edge == 'any':
        return True
    if edge == 'posedge':
        return change in POSEDGE
    if edge == 'negedge':
        return change in NEGEDGE
    if edge == 'edge':
        return change in POSEDGE or change in NEGEDGE
    raise ValueError(edge)


def run(initial, changes, function, paths, start='x'):
    """The published changes of one destination bit, as (time, value) pairs.

    initial: the sources' values at time 0, a dict of name to '0', '1', 'x'
    or 'z'. changes: (time, name, value); the changes at one time are one
    event that changes those sources together, as one assignment to a
    vector does, and no time meets a deadline. function: the functional value from a dict of source
    values. paths: dicts with 'source' (a name, or a list of bit names from
    the rightmost), 'edge' and 'delays' (a table()).
    start: the destination before its first publication (contract 2).
    """
    values = dict(initial)
    # Contract 3: the path clocks start at epoch zero. A path with no edge
    # identifier observes every change, so it counts as eligible then; an
    # edge-sensitive one has seen no edge.
    clocks = [(0, p['edge'] == 'any') for p in paths]
    published = start
    pending = None  # (value, deadline)
    out = []

    def settle(until):
        nonlocal published, pending
        if pending is not None and pending[1] <= until:
            published = pending[0]
            out.append((pending[1], published))
            pending = None

    def drive(now, value):
        nonlocal pending
        if pending is not None and pending[0] == value:
            return
        if pending is None and published == value:
            return
        if published == value:
            pending = None
            return
        change = logic(published) + logic(value)
        best = None
        for (when, eligible), path in zip(clocks, paths):
            if not eligible:
                continue
            delay = 0 if change[0] == change[1] else path['delays'][change]
            if best is None or when > best[0] or (when == best[0] and delay < best[1]):
                best = (when, delay)
        deadline = now if best is None else max(now, best[0] + best[1])
        pending = (value, deadline)

    functional = function(values)
    drive(0, functional)
    settle(0)
    events = {}
    for time, name, value in sorted(changes):
        events.setdefault(time, []).append((name, value))
    for time, event in sorted(events.items()):
        settle(time - 1)
        if pending is not None and pending[1] == time:
            raise ValueError(f'a change at {time} meets a deadline')
        for name, value in event:
            before = values[name]
            if before == value:
                continue
            values[name] = value
            for i, path in enumerate(paths):
                bits = path['source'] if isinstance(path['source'], list) else [path['source']]
                if name in (bits if path['edge'] == 'any' else bits[:1]):
                    clocks[i] = (time, matches(path['edge'], before + value))
        now = function(values)
        if now != functional:
            functional = now
            drive(time, now)
            settle(time)
    settle(float('inf'))
    return out
