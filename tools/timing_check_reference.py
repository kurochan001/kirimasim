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


def _before_window(timestamps, timechecks, limit, part, timestamp_is_data):
    """tc - L < ts < tc, against the latest timestamp before tc."""
    out = []
    if limit <= 0:
        return out
    for tc in timechecks:
        ts = _latest(timestamps, tc, strict=True)
        if ts is not None and tc - ts < limit:
            out.append((part, tc, ts, 'pair') if timestamp_is_data else (part, ts, tc, 'pair'))
    return out


def _after_window(timestamps, timechecks, limit, part):
    """ts <= tc < ts + L, against the latest timestamp not after tc."""
    out = []
    if limit <= 0:
        return out
    for tc in timechecks:
        ts = _latest(timestamps, tc, strict=False)
        if ts is not None and tc - ts < limit:
            out.append((part, ts, tc, 'pair'))
    return out


def violations(check, events, end_time):
    kind = check['kind']
    first, second = check.get('limits', (0, 0))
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
            return _before_window(d, r, first, '', True)
        if kind in ('hold', 'recovery'):
            return _after_window(r, d, first, '')
        # In each part of a combined check the timestamp condition enables
        # the event that comes first, the timecheck condition the other.
        stamp, check_ = check.get('timestamp_enable'), check.get('timecheck_enable')
        if kind in ('setuphold', 'recrem'):
            before = _before_window(times(datas, data_edges, data_enable, stamp),
                                    times(refs, ref_edges, ref_enable, check_),
                                    first if kind == 'setuphold' else second,
                                    'setup' if kind == 'setuphold' else 'removal', True)
            after = _after_window(times(refs, ref_edges, ref_enable, stamp),
                                  times(datas, data_edges, data_enable, check_),
                                  second if kind == 'setuphold' else first,
                                  'hold' if kind == 'setuphold' else 'recovery')
            return before + after
        out = []
        for tc in d:  # $skew: every data event (31.4.1)
            ts = _latest(r, tc, strict=False)
            if ts is not None and tc - ts > first:
                out.append(('', ts, tc, 'pair'))
        return out
    if kind == 'timeskew' and check.get('event_based') and check.get('remain_active'):
        return violations({**check, 'kind': 'skew'}, events, end_time)
    if kind in ('timeskew', 'fullskew'):
        return _skew_windows(check, ordered, end_time)
    if kind == 'period':
        out = []
        previous = None
        for t in times(refs, ref_edges, ref_enable):
            if previous is not None and first > 0 and t - previous < first:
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
                if check.get('threshold', 0) < w < first:
                    out.append(('', stamp, e[0], 'pair'))
                stamp = None
        return out
    if kind == 'nochange':
        return _nochange(check, ordered)
    raise ValueError(kind)


def _skew_windows(check, ordered, end_time):
    """The states of section 3.2: dormant, or a window opened by a timestamp event."""
    kind = check['kind']
    event_based = check.get('event_based', False)
    remain = check.get('remain_active', False)
    first, second = check.get('limits', (0, 0))
    out = []
    window = None  # (time, opened by data)

    def limit_of(by_data):
        return second if kind == 'fullskew' and by_data else first

    def expire(before_time):
        nonlocal window
        if event_based or window is None:
            return
        t0, by_data = window
        due = t0 + limit_of(by_data)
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
                if t - window[0] > first:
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
            limit = limit_of(window[1])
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
        due = window[0] + limit_of(window[1])
        if due <= end_time:
            expire(due + 1)
    return out


def _nochange(check, ordered):
    """Section 3.3: the window (leading - start, trailing + end)."""
    start, end = check.get('limits', (0, 0))
    leading_edges = check['ref_edges']
    trailing_edges = opposite(leading_edges)
    ref_enable, data_enable = check.get('ref_enable'), check.get('data_enable')
    data_edges = check.get('data_edges')
    out = []
    data_times = []
    open_since = None  # leading edge of the open level
    closing = None     # (leading, close time) after the trailing edge
    for e in ordered:
        t = e[0]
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
                closing = (open_since, t + end) if end > 0 else None
                open_since = None
            continue
        if not detected(data_edges, e) or not enabled(data_enable, e):
            continue
        data_times.append(t)
        leading = open_since if open_since is not None else (closing[0] if closing else None)
        if leading is None:
            continue
        after_start = t > leading - start
        inside = after_start and (open_since is not None or t < closing[1])
        if inside:
            out.append(('', leading, t, 'pair'))
    return out


def notifier_after(initial, count):
    """31.6 with O10: 0 and 1 toggle, x becomes 1, z stays z."""
    value = initial
    for _ in range(count):
        value = {'0': '1', '1': '0', 'x': '1', 'z': 'z'}[value]
    return value
