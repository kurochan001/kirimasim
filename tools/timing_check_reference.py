#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""A plain reference for the timing checks of P6 M3.

docs/notes/p6-timing-checks-proposal.md sections 3 to 5, approved
2026-12-05 (UNSPECIFIED_BEHAVIOR.md O8 to O10), say what each check
reports. This module says it again from those tables alone and shares no
code with the kernel (src/kernel/timing_check.cpp): the stability checks
are written as "the latest timestamp event before or at each timecheck
event" over the whole list of events, not as a state machine, so that the
two are written differently.

A check is a dict:

  kind         'setup', 'hold', 'setuphold', 'removal', 'recovery', 'recrem',
               'skew', 'timeskew', 'fullskew', 'period', 'width', 'nochange'
  limits       (first, second): the limits in the order of the arguments;
               for 'nochange' the start and end offsets
  threshold    for 'width'
  event_based, remain_active   for 'timeskew' and 'fullskew'
  ref_edges, data_edges        a set of transitions ('01', '0x', '10',
               '1x', 'x0', 'x1'), or None for any change
  ref_enable, data_enable      the set of condition values ('0', '1', 'x',
               'z') that enable the event, or None without a condition
  timestamp_enable, timecheck_enable   for 'setuphold' and 'recrem': the
               same for the timestamp and timecheck conditions of 31.9.2,
               which enable the event that comes first in each part and the
               one that comes second

An event is (time, role, before, after, changed, condition): role 'ref' or
'data'; before and after the least significant bit ('0', '1', 'x' or 'z');
changed whether any bit of the terminal changed; condition the settled
value of the condition in that time slot. The scenarios give every
condition of a check the same signal, so that one value serves them all. Events are in the order
of commit. `violations` returns (part, reference time, data time, kind of
report) tuples, where part is '' or the part of a combined check and the
kind is 'pair', or 'expired' for a skew window that closed without its
timecheck event (then 'expired-data' when data opened it).
"""

import itertools

ALL_EDGES = frozenset({'01', '0x', '10', '1x', 'x0', 'x1'})
POSEDGE = frozenset({'01', '0x', 'x1'})
NEGEDGE = frozenset({'10', '1x', 'x0'})


def transition(before, after):
    """The transition of 31.5 between two bit values, z read as x; None if none."""
    a = 'x' if before == 'z' else before
    b = 'x' if after == 'z' else after
    return None if a == b else a + b


def opposite(edges):
    return frozenset(e[::-1] for e in edges)


def detected(edges, event, extra=frozenset()):
    """Whether an event matches an edge set (any change for None)."""
    _, _, before, after, changed, _ = event
    if not changed:
        return False
    if edges is None:
        return True
    return transition(before, after) in (edges | extra)


def enabled(enable, event):
    return enable is None or event[5] in enable


def _ordered(events):
    """The events of each time slot, reference events first (O8)."""
    return sorted(events, key=lambda e: (e[0], 0 if e[1] == 'ref' else 1))


def _latest(times, limit_time, strict):
    """The latest time before (strict) or not after limit_time."""
    found = [t for t in times if (t < limit_time if strict else t <= limit_time)]
    return max(found) if found else None


def _limit_at(limit, t):
    """A limit, or the limit in force at t (P6 M7: a function of time)."""
    return limit(t) if callable(limit) else limit


def _before_window(timestamps, timechecks, limit, part, timestamp_is_data):
    """tc - L < ts < tc, against the latest timestamp before tc."""
    out = []
    for tc in timechecks:
        bound = _limit_at(limit, tc)
        if bound <= 0:
            continue
        ts = _latest(timestamps, tc, strict=True)
        if ts is not None and tc - ts < bound:
            out.append((part, tc, ts, 'pair') if timestamp_is_data else (part, ts, tc, 'pair'))
    return out


def _after_window(timestamps, timechecks, limit, part):
    """ts <= tc < ts + L, against the latest timestamp not after tc."""
    out = []
    for tc in timechecks:
        bound = _limit_at(limit, tc)
        if bound <= 0:
            continue
        ts = _latest(timestamps, tc, strict=False)
        if ts is not None and tc - ts < bound:
            out.append((part, ts, tc, 'pair'))
    return out


def limits_in_force(check, writes):
    """The limits at each time: those of the check, then of each write
    (time, (first, second)) of vpi_put_delays from its time on (P6 M7)."""
    ordered = sorted(writes, key=lambda w: w[0])

    def at(t):
        limits = tuple(check.get('limits', (0, 0)))
        for time, written in ordered:
            if time <= t:
                limits = tuple(written)
        return limits
    return at


def violations(check, events, end_time, writes=()):
    """writes: (time, (first, second)) of vpi_put_delays (P6 M7, VPI_SPEC.md,
    "Module paths, timing checks and their delays"). An event is compared
    with the limits in force when it is evaluated, also when the other
    event of the pair came before the write; a skew window that a timer
    closes keeps the time and the limit it opened with. No event may share
    a write's time."""
    times_of_events = {e[0] for e in events}
    assert not any(w[0] in times_of_events for w in writes), 'a write meets an event'
    at = limits_in_force(check, writes)
    kind = check['kind']
    ref_edges, data_edges = check.get('ref_edges'), check.get('data_edges')
    ref_enable, data_enable = check.get('ref_enable'), check.get('data_enable')
    ordered = _ordered(events)
    refs = [e for e in ordered if e[1] == 'ref']
    datas = [e for e in ordered if e[1] == 'data']

    def times(selected, edges, enable, extra=None):
        return [e[0] for e in selected
                if detected(edges, e) and enabled(enable, e) and enabled(extra, e)]

    if kind in ('setup', 'hold', 'setuphold', 'removal', 'recovery', 'recrem', 'skew'):
        r = times(refs, ref_edges, ref_enable)
        d = times(datas, data_edges, data_enable)
        if kind in ('setup', 'removal'):
            return _before_window(d, r, lambda t: at(t)[0], '', True)
        if kind in ('hold', 'recovery'):
            return _after_window(r, d, lambda t: at(t)[0], '')
        # In each part of a combined check the timestamp condition enables
        # the event that comes first, the timecheck condition the other.
        stamp, check_ = check.get('timestamp_enable'), check.get('timecheck_enable')
        if kind in ('setuphold', 'recrem'):
            sh = kind == 'setuphold'
            before = _before_window(times(datas, data_edges, data_enable, stamp),
                                    times(refs, ref_edges, ref_enable, check_),
                                    lambda t: at(t)[0 if sh else 1],
                                    'setup' if sh else 'removal', True)
            after = _after_window(times(refs, ref_edges, ref_enable, stamp),
                                  times(datas, data_edges, data_enable, check_),
                                  lambda t: at(t)[1 if sh else 0],
                                  'hold' if sh else 'recovery')
            return before + after
        out = []
        for tc in d:  # $skew: every data event (31.4.1)
            ts = _latest(r, tc, strict=False)
            if ts is not None and tc - ts > at(tc)[0]:
                out.append(('', ts, tc, 'pair'))
        return out
    if kind == 'timeskew' and check.get('event_based') and check.get('remain_active'):
        return violations({**check, 'kind': 'skew'}, events, end_time, writes)
    if kind in ('timeskew', 'fullskew'):
        return _skew_windows(check, ordered, end_time, at)
    if kind == 'period':
        out = []
        previous = None
        for t in times(refs, ref_edges, ref_enable):
            if previous is not None and at(t)[0] > 0 and t - previous < at(t)[0]:
                out.append(('', previous, t, 'pair'))
            previous = t
        return out
    if kind == 'width':
        out = []
        stamp = None
        for e in refs:
            if not enabled(ref_enable, e):
                continue
            if detected(ref_edges, e):
                stamp = e[0]  # a new matching edge replaces the timestamp
            elif detected(opposite(ref_edges), e) and stamp is not None:
                w = e[0] - stamp
                if check.get('threshold', 0) < w < at(e[0])[0]:
                    out.append(('', stamp, e[0], 'pair'))
                stamp = None
        return out
    if kind == 'nochange':
        return _nochange(check, ordered, at)
    raise ValueError(kind)


def _skew_windows(check, ordered, end_time, at):
    """The states of section 3.2: dormant, or a window opened by a timestamp
    event. A window that a timer closes keeps the limit it opened with."""
    kind = check['kind']
    event_based = check.get('event_based', False)
    remain = check.get('remain_active', False)
    out = []
    window = None  # (time, opened by data)

    def limit_of(by_data, t):
        first, second = at(t)
        return second if kind == 'fullskew' and by_data else first

    def expire(before_time):
        nonlocal window
        if event_based or window is None:
            return
        t0, by_data = window
        due = t0 + limit_of(by_data, t0)
        if due < before_time:  # the end of the time slot ts + L
            out.append(('', due, t0, 'expired-data') if by_data else ('', t0, due, 'expired'))
            window = None

    for e in ordered:
        expire(e[0])
        is_data = e[1] == 'data'
        edges = check.get('data_edges') if is_data else check.get('ref_edges')
        enable = check.get('data_enable') if is_data else check.get('ref_enable')
        if not detected(edges, e):
            continue
        on = enabled(enable, e)
        t = e[0]
        if kind == 'timeskew':
            if not is_data:
                if not on:
                    if not remain:
                        window = None
                    continue
                window = (t, False)
                continue
            if not on or window is None:
                continue
            if event_based:
                if t - window[0] > at(t)[0]:
                    out.append(('', window[0], t, 'pair'))
                    window = None
                continue
            window = None
            continue
        # $fullskew: either signal opens a window when none is open.
        if not on:
            if window is not None and window[1] == is_data and not remain:
                window = None
            continue
        if window is not None and window[1] != is_data:
            limit = limit_of(window[1], t)
            if event_based and t - window[0] > limit:
                if window[1]:
                    out.append(('', t, window[0], 'pair'))
                else:
                    out.append(('', window[0], t, 'pair'))
                window = (t, is_data)
                continue
            window = None
            continue
        window = (t, is_data)
    # A window that the run outlives expires; one still open at its end
    # reports nothing.
    if window is not None and not event_based:
        due = window[0] + limit_of(window[1], window[0])
        if due <= end_time:
            expire(due + 1)
    return out


def _nochange(check, ordered, at):
    """Section 3.3: the window (leading - start, trailing + end), with the
    offsets in force when an edge or a data event is evaluated."""
    leading_edges = check['ref_edges']
    trailing_edges = opposite(leading_edges)
    ref_enable, data_enable = check.get('ref_enable'), check.get('data_enable')
    data_edges = check.get('data_edges')
    out = []
    data_times = []
    open_since = None  # leading edge of the open level
    closing = None     # (leading, trailing edge) after the trailing edge
    for e in ordered:
        t = e[0]
        start, end = at(t)
        if e[1] == 'ref':
            if not enabled(ref_enable, e):
                continue
            if detected(leading_edges, e):
                if open_since is not None:
                    continue  # a leading edge while open changes nothing
                open_since, closing = t, None
                earlier = [x for x in data_times if x < t]
                if start > 0 and earlier and t - max(earlier) < start:
                    out.append(('', t, max(earlier), 'pair'))
            elif detected(trailing_edges, e) and open_since is not None:
                closing = (open_since, t)
                open_since = None
            continue
        if not detected(data_edges, e) or not enabled(data_enable, e):
            continue
        data_times.append(t)
        leading = open_since if open_since is not None else (closing[0] if closing else None)
        if leading is None:
            continue
        after_start = t > leading - start
        inside = after_start and (open_since is not None or t < closing[1] + end)
        if inside:
            out.append(('', leading, t, 'pair'))
    return out


def notifier_after(initial, count):
    """31.6 with O10: 0 and 1 toggle, x becomes 1, z stays z."""
    value = initial
    for _ in range(count):
        value = {'0': '1', '1': '0', 'x': '1', 'z': 'z'}[value]
    return value


# Negative timing checks (P6 M4): docs/notes/p6-negative-limits-proposal.md
# sections 3 to 6, approved 2026-12-06 (UNSPECIFIED_BEHAVIOR.md O14). A
# check of the functions below also names its signals: 'ref' and 'data', a
# signal name or a list of the names of the bits of a vector terminal. The
# delays are found by a search over a bounded grid, not by the longest
# paths that src/front/lower_timing_check.cpp computes.

SKEWS = ('skew', 'timeskew', 'fullskew')
# The index of the limit for data before the reference (B) and of the one
# for data after it (A), or None (31.9.1; O9).
ROLES = {'setup': (0, None), 'removal': (0, None), 'hold': (None, 0), 'recovery': (None, 0),
         'setuphold': (0, 1), 'nochange': (0, 1), 'recrem': (1, 0)}


def bits_of(signal):
    return list(signal) if isinstance(signal, (list, tuple)) else [signal]


def before_after(check):
    """B and A of $setuphold or $recrem."""
    b, a = ROLES[check['kind']]
    return check['limits'][b], check['limits'][a]


def constraining(check):
    """A $setuphold or $recrem with a negative limit (31.9.1)."""
    return check['kind'] in ('setuphold', 'recrem') and min(check['limits']) < 0


def narrow(check):
    """A window narrower than two units: it adds no constraint and never reports."""
    return constraining(check) and sum(before_after(check)) < 2


def _meets(check, d):
    b, a = before_after(check)
    return all(d[r] - d[x] >= 1 - b and d[x] - d[r] >= 1 - a
               for r in bits_of(check['ref']) for x in bits_of(check['data']))


def _tuples(total, count, bound):
    """Every tuple of `count` values in 0..bound whose sum is `total`."""
    if count == 0:
        if total == 0:
            yield ()
        return
    for first in range(min(total, bound) + 1):
        for rest in _tuples(total - first, count - 1, bound):
            yield (first,) + rest


def _search(checks, signals, bound):
    """The solution in 0..bound for each signal with the smallest sum, or
    None, found by trying the tuples in the order of their sums. A least
    solution is least in every signal, so it is the one of smallest sum;
    none within the bound means none at all, as the least solution is
    within the sum of the constraints' positive weights."""
    for total in range(bound * len(signals) + 1):
        for values in _tuples(total, len(signals), bound):
            d = dict(zip(signals, values))
            if all(_meets(c, d) for c in checks):
                return d
    return None


def _closed_form(checks, signals):
    """The least solution from the longest paths between every pair of
    signals (Floyd-Warshall): d(v) is the larger of 0 and the longest path
    into v; a positive cycle means none."""
    low = float('-inf')
    weight = {(u, v): (0 if u == v else low) for u in signals for v in signals}
    for c in checks:
        b, a = before_after(c)
        for r in bits_of(c['ref']):
            for x in bits_of(c['data']):
                weight[x, r] = max(weight[x, r], 1 - b)  # d(r) >= d(x) + 1 - B
                weight[r, x] = max(weight[r, x], 1 - a)  # d(x) >= d(r) + 1 - A
    for k in signals:
        for u in signals:
            for v in signals:
                if weight[u, k] + weight[k, v] > weight[u, v]:
                    weight[u, v] = weight[u, k] + weight[k, v]
    if any(weight[v, v] > 0 for v in signals):
        return None
    return {v: max(0, max(weight[u, v] for u in signals)) for v in signals}


def _least(checks, signals):
    """The least delays of joined checks, or None. Small groups are also
    searched over the grid, and the two methods must agree."""
    found = _closed_form(checks, signals)
    bound = sum(max(0, 1 - x) for c in checks for x in before_after(c))
    if len(signals) <= 3 and bound <= 40:
        assert _search(checks, signals, bound) == found, (checks, found)
    return found


def negative_delays(checks):
    """(delays, checks, warnings) after section 3 and the inconsistency
    procedure of section 5: delays maps each signal with a delay; checks
    are copies with the limits that the procedure set to 0; warnings are
    (index of the check, index of the limit) in the order given."""
    checks = [dict(c) for c in checks]
    skipped = [narrow(c) for c in checks]
    warnings = []
    while True:
        active = [i for i, c in enumerate(checks) if constraining(c) and not skipped[i]]
        # The joined checks: those that share signals, directly or not.
        groups = []
        for i in active:
            signals = set(bits_of(checks[i]['ref'])) | set(bits_of(checks[i]['data']))
            joined = [g for g in groups if g[1] & signals]
            members, names = {i}, set(signals)
            for g in joined:
                groups.remove(g)
                members |= g[0]
                names |= g[1]
            groups.append((members, names))
        delays, again = {}, False
        for members, names in groups:
            group = [checks[i] for i in sorted(members)]
            found = _least(group, sorted(names))
            if found is not None:
                delays.update({s: v for s, v in found.items() if v})
                continue
            # The most negative limit, the first in source order on a tie.
            _, i, k = min((checks[i]['limits'][k], i, k) for i in sorted(members)
                          for k in (0, 1) if checks[i]['limits'][k] < 0)
            limits = list(checks[i]['limits'])
            limits[k] = 0
            checks[i]['limits'] = tuple(limits)
            warnings.append((i, k))
            again = True
        if not again:
            return delays, checks, warnings


def on_delayed(check, delays):
    """Section 4: (the check on the delayed signals, the reference's and
    the data's delay as reports use them, the indices of the limits that a
    shift made 0 or less). A narrow window never reports: its limits are 0."""
    kind = check['kind']
    if narrow(check):
        return {**check, 'limits': (0, 0)}, 0, 0, []
    if kind in SKEWS:
        return check, 0, 0, []
    refs = bits_of(check['ref'])
    datas = bits_of(check['data']) if kind not in ('width', 'period') else refs
    dr = min(delays.get(s, 0) for s in refs)
    dd = min(delays.get(s, 0) for s in datas)
    limits, clamped = list(check['limits']), []
    for role, index in enumerate(ROLES.get(kind, (None, None))):
        if index is None:
            continue
        values = []
        for r in refs:
            for x in datas:
                shift = delays.get(r, 0) - delays.get(x, 0)
                values.append((limits[index] + (shift if role == 0 else -shift), shift))
        low = min(v for v, _ in values)
        if low <= 0 and any(s != 0 and v <= 0 for v, s in values):
            limits[index] = 0
            clamped.append(index)
        else:
            limits[index] = low
    return {**check, 'limits': tuple(limits)}, dr, dd, clamped


def original_limit(check, adjusted, part, dr, dd):
    """The limit that a report names, in the original terms (section 4)."""
    kind = check['kind']
    first, second = adjusted['limits']
    if kind == 'setuphold':
        before, value = part == 'setup', first if part == 'setup' else second
    elif kind == 'recrem':
        before, value = part == 'removal', second if part == 'removal' else first
    else:
        before, value = kind in ('setup', 'removal'), first
        if kind not in ('setup', 'removal', 'hold', 'recovery'):
            return value
    return value - (dr - dd) if before else value + (dr - dd)


def delayed_violations(check, events, delays, end_time):
    """The violations of a check whose signals are delayed: each event moves
    by its signal's delay, the check runs with its adjusted limits, and the
    report gives the original times (section 4). Returns (violations, the
    check on the delayed signals, dr, dd)."""
    adjusted, dr, dd, _ = on_delayed(check, delays)
    moved = [(e[0] + (dr if e[1] == 'ref' else dd),) + tuple(e[1:]) for e in events]
    found = violations(adjusted, moved, end_time)
    return [(part, rt - dr, dt - dd, how) for part, rt, dt, how in found], adjusted, dr, dd
