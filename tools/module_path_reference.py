#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""A plain reference for module paths (P6 M1) and their pulse control (P6 M2).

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
- the destination keeps its scheduled transitions in time order, and a new
  value forms a pulse with the last of them (P6 M2, docs/notes/
  p6-pulse-control-proposal.md section 4, UNSPECIFIED_BEHAVIOR.md O15): a
  pulse narrower than the reject limit, or a negative one without
  showcancelled, removes the last transition and the value is tried again
  against the one before; one narrower than the error limit is filtered to
  x, on-event or on-detect; a shown negative pulse is x until the latest
  removed transition. Under the default limits (100% of the delay) at most
  one transition is pending, and a change back to the published value
  cancels it, a change to the pending value keeps its deadline, and any
  other replaces it (the scalar contract, section 4).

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


# The strength ranges of the values, from the strongest 0 (-1) through z (0)
# to the strongest 1 (1), all from drivers of one strength.
RANGE = {'0': (-1, -1), '1': (1, 1), 'z': (0, 0), 'x': (-1, 1), 'L': (-1, 0), 'H': (0, 1)}


def span(values):
    """The x that hides these values: the range from the lowest to the highest
    of their strengths (O15)."""
    lo = min(RANGE[v][0] for v in values)
    hi = max(RANGE[v][1] for v in values)
    return {v: k for k, v in RANGE.items()}[(lo, hi)]


def below(width, limit, delay):
    """Whether a pulse of this width is narrower than a limit: ('percent', P)
    of the delay, compared without rounding, or ('ticks', n)."""
    kind, value = limit
    return 100 * width < value * delay if kind == 'percent' else width < value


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


def run(initial, changes, function, paths, start='x', percent=(100, 100), on_detect=False,
        show_cancelled=False, outcomes=None, writes=()):
    """The published changes of one destination bit, as (time, value) pairs.

    initial: the sources' values at time 0, a dict of name to '0', '1', 'x'
    or 'z'. changes: (time, name, value); the changes at one time are one
    event that changes those sources together, as one assignment to a
    vector does, and no time meets a deadline. function: the functional value from a dict of source
    values. paths: dicts with 'source' (a name, or a list of bit names from
    the rightmost), 'edge' and 'delays' (a table()), and
    optionally 'pulse', the (reject, error) limits of a PATHPULSE$ in ticks,
    or a dict of each transition's (reject, error) in ticks (P6 M7).
    start: the destination before its first publication (contract 2).
    percent: the limits of the paths without 'pulse', as percentages of the
    delay (--pulse-reject, --pulse-error). on_detect, show_cancelled: the
    output's style and showcancelled setting. outcomes: a list that receives
    (time, outcome) for each pulse: 'rejected', 'cancelled', 'filtered' or
    'shown'. writes: (time, index, path) of vpi_put_delays (P6 M7, proposal
    section 4): from that time, before the changes at it, path replaces
    paths[index]; transitions already scheduled keep their times.
    """
    paths = list(paths)
    writes = sorted(writes, key=lambda w: w[0])
    values = dict(initial)
    # Contract 3: the path clocks start at epoch zero. A path with no edge
    # identifier observes every change, so it counts as eligible then; an
    # edge-sensitive one has seen no edge.
    clocks = [(0, p['edge'] == 'any') for p in paths]
    published = start
    pending = []  # [deadline, value], in time order
    out = []
    noted = outcomes if outcomes is not None else []

    def settle(until):
        nonlocal published
        while pending and pending[0][0] <= until:
            deadline, published = pending.pop(0)
            out.append((deadline, published))

    def select(now, before, value):
        """The deadline of the transition and the path that gives its delay:
        the latest source event, then the smallest delay, the first path on a
        tie (30.5, O15)."""
        change = logic(before) + logic(value)
        best = None
        for (when, eligible), path in zip(clocks, paths):
            if not eligible:
                continue
            delay = 0 if change[0] == change[1] else path['delays'][change]
            if best is None or when > best[0] or (when == best[0] and delay < best[1]):
                best = (when, delay, path)
        if best is None:
            return now, None, 0
        return max(now, best[0] + best[1]), best[2], best[1]

    def drive(now, value):
        nonlocal pending
        while True:
            last_time, last = pending[-1] if pending else (None, published)
            if value == last:
                return
            deadline, path, delay = select(now, last, value)
            if not pending:
                pending.append([deadline, value])
                return
            if logic(value) == logic(last):
                # A change of strength alone is not an edge of a pulse.
                pending.pop()
                noted.append((now, 'rejected'))
                continue
            width = deadline - last_time
            if width <= 0:
                if not show_cancelled:
                    pending.pop()
                    noted.append((now, 'cancelled'))
                    continue
                later = [p for p in pending if p[0] >= deadline]
                end = max(p[0] for p in later)
                if on_detect:
                    hidden = [published] + [p[1] for p in pending]
                    keep, begin = [], now
                else:
                    keep = [p for p in pending if p[0] < deadline]
                    hidden = [keep[-1][1] if keep else published] + [p[1] for p in later]
                    begin = deadline
                if begin == end:
                    # An x of zero length is not published.
                    pending.pop()
                    noted.append((now, 'cancelled'))
                    continue
                pending = keep + [[begin, span(hidden)], [end, value]]
                noted.append((now, 'shown'))
                return
            if path is not None and isinstance(path.get('pulse'), dict):
                limits = path['pulse'][logic(last) + logic(value)]
                reject, error = ('ticks', limits[0]), ('ticks', limits[1])
            elif path is not None and 'pulse' in path:
                reject, error = ('ticks', path['pulse'][0]), ('ticks', path['pulse'][1])
            else:
                reject, error = ('percent', percent[0]), ('percent', percent[1])
            if below(width, reject, delay):
                pending.pop()
                noted.append((now, 'rejected'))
                continue
            if below(width, error, delay):
                if on_detect:
                    hidden = [published] + [p[1] for p in pending]
                    pending = [[now, span(hidden)], [deadline, value]]
                else:
                    before = pending[-2][1] if len(pending) > 1 else published
                    pending[-1][1] = span([before, last])
                    pending.append([deadline, value])
                noted.append((now, 'filtered'))
                return
            pending.append([deadline, value])
            return

    functional = function(values)
    drive(0, functional)
    settle(0)
    events = {}
    for time, name, value in sorted(changes):
        events.setdefault(time, []).append((name, value))
    for time, event in sorted(events.items()):
        settle(time - 1)
        while writes and writes[0][0] <= time:
            _, index, path = writes.pop(0)
            paths[index] = path
        if any(p[0] == time for p in pending):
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
