#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Matrix of the evaluation of timing checks (P6 M3).

Approved 2026-12-05: docs/notes/p6-timing-checks-proposal.md section 9,
UNSPECIFIED_BEHAVIOR.md O8 to O11 and CLI.md 2.2 (--timing-violations).
Each scenario is one module with one check and one instance driven by its
own stimulus; the scenarios of a family share one source, so that native
code is built once for them. The matrix is:

* check x order and distance of the two events against the limits, with
  events at the same time and zero limits;
* the order of commits within a time slot: in one process, after #0, and
  from another process;
* the condition's value (0, 1, x, z) with each form of 31.7, and the
  timestamp and timecheck conditions of 31.9.2;
* edge sets, with x and z transitions (31.5);
* the notifier's start value (0, 1, x, z, none) and the count of
  violations (31.6);
* the width of vector terminals and constant selects (31.8);
* the skew checks' flags and dormancy, and $nochange's offsets;
* the terminal's port: a net, a four-state variable and a two-state one
  (23.2.2.3), each with the stimulus of every family above;
* undeclared names in events and conditions, an error (6.10), and in
  delayed signals, which may be undeclared (31.9.4).

The expected violations and notifier values come from
tools/timing_check_reference.py, which reads the tables alone; never from
simulator output. Terminal changes at time 0 count (9.4.2): a terminal
with a known initial value changes from x at time 0. A two-state variable
starts from 0 instead (6.8), and takes 0 for x and z (6.3.1).
"""

import argparse
import itertools
import json
from pathlib import Path

import timing_check_reference as ref

END = 200  # every scenario prints its notifier then; the run ends there


def value_bits(value, width):
    """A value given as a string of bits, most significant first."""
    if len(value) == 1:
        value = value * width if value in 'xz' else value.rjust(width, '0')
    assert len(value) == width, (value, width)
    return value


class Scenario:
    def __init__(self, name, check, spec, ref_text, data_text, *, rw=1, dw=1, r0='0', d0='0',
                 c0='1', notifier='x', steps=(), selects=None):
        self.name, self.check, self.spec = name, check, spec
        self.ref_text, self.data_text = ref_text, data_text
        self.rw, self.dw = rw, dw
        self.init = {'r': value_bits(r0, rw), 'd': value_bits(d0, dw), 'c': c0}
        self.notifier = notifier  # None: the check has no notifier
        self.steps = list(steps)  # (time, signal, value, how): how is seq, zero or proc
        self.port = 'wire'  # what the ports r and d are: wire, logic or bit
        # The bits of r and d that the check names: (lsb, width) or whole.
        self.selects = selects or {'r': (0, rw), 'd': (0, dw)}

    def width(self, signal):
        return {'r': self.rw, 'd': self.dw, 'c': 1}[signal]

    def held(self, value):
        """What a port holds of a value: a two-state one no x or z."""
        return value.replace('x', '0').replace('z', '0') if self.port == 'bit' else value

    def events(self):
        """The events of the reference: changes of the named bits, in commit order."""
        current = dict(self.init)
        out = []
        settled = {}  # (time, signal) -> value at the end of the slot
        for time, signal, value, _ in self._commit_order():
            settled[(time, signal)] = value_bits(value, self.width(signal))
        cond_at = {}
        value = self.init['c']
        times = sorted({0} | {t for t, *_ in self.steps})
        for t in times:
            value = settled.get((t, 'c'), value)
            cond_at[t] = value
        # Time 0: x to the initial value of each terminal (9.4.2), or 0 to it.
        start = self.held('x')
        current = {signal: self.held(value) for signal, value in current.items()}
        for role, signal in (('ref', 'r'), ('data', 'd')):
            lsb, width = self.selects[signal]
            bits = current[signal][::-1][lsb:lsb + width]
            if any(b != start for b in bits):
                out.append((0, role, start, bits[0], True, cond_at[0]))
        for time, signal, value, _ in self._visible():
            new = self.held(value_bits(value, self.width(signal)))
            old = current[signal]
            current[signal] = new
            if signal == 'c':
                continue
            lsb, width = self.selects[signal]
            before = old[::-1][lsb:lsb + width]
            after = new[::-1][lsb:lsb + width]
            role = 'ref' if signal == 'r' else 'data'
            out.append((time, role, before[0], after[0], before != after, cond_at[time]))
        return out

    def _commit_order(self):
        order = {'seq': 0, 'zero': 1, 'proc': 2}
        return sorted(self.steps, key=lambda s: (s[0], order[s[3]]))

    def _visible(self):
        """The changes the checked module's port nets see: a variable written
        twice in one run of its process shows only its last value to the
        continuous assignment of the port; #0 lets the first one show."""
        steps = self._commit_order()
        out = []
        for i, step in enumerate(steps):
            later = steps[i + 1:]
            if any(s[0] == step[0] and s[1] == step[1] and s[3] == step[3] for s in later):
                continue
            out.append(step)
        return out

    def expected(self):
        found = ref.violations(self.check, self.events(), END)
        lines = [self.message(v) for v in found]
        notifier = (ref.notifier_after(self.notifier, len(found))
                    if self.notifier is not None else '-')
        return lines, notifier

    def message(self, violation):
        part, rt, dt, how = violation
        kind = self.check['kind']
        text = f'timing violation in top.u_{self.name}: ${kind}' + (f' {part}' if part else '')
        first, second = self.check.get('limits', (0, 0))
        if kind == 'width':
            text += f', reference {self.ref_text} at {rt} ns, opposite edge at {dt} ns'
            text += f', limit {first} ns'
            if self.check.get('threshold'):
                text += f', threshold {self.check["threshold"]} ns'
        elif kind == 'period':
            text += f', reference {self.ref_text} at {rt} ns, next edge at {dt} ns, limit {first} ns'
        elif kind == 'nochange':
            text += (f', reference {self.ref_text} at {rt} ns, data {self.data_text} at {dt} ns'
                     f', start {first} ns, end {second} ns')
        else:
            if how == 'expired':
                text += f', reference {self.ref_text} at {rt} ns, no data {self.data_text} by {dt} ns'
            elif how == 'expired-data':
                text += f', data {self.data_text} at {dt} ns, no reference {self.ref_text} by {rt} ns'
            else:
                text += f', reference {self.ref_text} at {rt} ns, data {self.data_text} at {dt} ns'
            limit = first
            if kind in ('setuphold',):
                limit = first if part == 'setup' else second
            elif kind == 'recrem':
                limit = second if part == 'removal' else first
            elif kind == 'fullskew' and how != 'pair':
                limit = second if how == 'expired-data' else first
            elif kind == 'fullskew':
                limit = second if rt > dt else first
            text += f', limit {limit} ns'
        return text + ' [kirima-timing-violation]'

    def module(self):
        port = 'input ' + ('' if self.port == 'wire' else 'var ') + self.port
        lines = [f'module m_{self.name}({port} [{self.rw - 1}:0] r, '
                 f'{port} [{self.dw - 1}:0] d, input wire c);']
        if self.notifier is not None:
            lines.append(f"  reg notifier = 1'b{self.notifier};")
        lines.append(f'  specify\n    {self.spec}\n  endspecify')
        lines.append('endmodule')
        return '\n'.join(lines) + '\n'

    def top(self):
        n = self.name
        decl = []
        for signal in 'rdc':
            width = self.width(signal)
            init = self.init[signal]
            decl.append(f"  reg [{width - 1}:0] {signal}_{n} = {width}'b{init};")
        decl.append(f'  m_{n} u_{n}(r_{n}, d_{n}, c_{n});')
        seq = [s for s in self._commit_order() if s[3] != 'proc']
        body, now = [], 0
        for time, signal, value, how in seq:
            width = self.width(signal)
            literal = f"{width}'b{value_bits(value, width)}"
            if time != now:
                body.append(f'#{time - now};')
                now = time
            body.append(('#0 ' if how == 'zero' else '') + f'{signal}_{n} = {literal};')
        if body:
            decl.append('  initial begin ' + ' '.join(body) + ' end')
        for time, signal, value, how in self._commit_order():
            if how == 'proc':
                width = self.width(signal)
                decl.append(f"  initial #{time} {signal}_{n} = {width}'b{value_bits(value, width)};")
        shown = f'u_{n}.notifier' if self.notifier is not None else '"-"'
        fmt = '%b' if self.notifier is not None else '%s'
        decl.append(f'  initial #{END} $display("{n} {fmt}", {shown});')
        return '\n'.join(decl) + '\n'


def check(kind, limits=(0, 0), **more):
    return {'kind': kind, 'limits': limits, 'ref_edges': ref.POSEDGE, 'data_edges': None,
            'ref_enable': None, 'data_enable': None, **more}


CALL = {
    'setup': '$setup(d, posedge r, {0}, notifier);',
    'hold': '$hold(posedge r, d, {0}, notifier);',
    'setuphold': '$setuphold(posedge r, d, {0}, {1}, notifier);',
    'removal': '$removal(posedge r, d, {0}, notifier);',
    'recovery': '$recovery(posedge r, d, {0}, notifier);',
    'recrem': '$recrem(posedge r, d, {0}, {1}, notifier);',
    'skew': '$skew(posedge r, d, {0}, notifier);',
}
TWO_LIMITS = ('setuphold', 'recrem')


def stability():
    """Order and distance of the events against the limits (section 3.1)."""
    for kind, call in CALL.items():
        limit_sets = ([(4, 4), (4, 0), (0, 4), (0, 0), (2, 5)] if kind in TWO_LIMITS
                      else [(4, 0), (0, 0)])
        for limits in limit_sets:
            for delta in (-5, -4, -3, -1, 0, 1, 3, 4, 5):
                hows = ('seq', 'zero', 'proc') if delta == 0 else ('seq',)
                for how in hows:
                    tag = f'{kind}_{limits[0]}_{limits[1]}_{"m" if delta < 0 else "p"}{abs(delta)}_{how}'
                    steps = [(20, 'r', '1', 'seq'), (40, 'r', '0', 'seq')]
                    data = (20 + delta, 'd', '1', how)
                    # Data first in its process when both are at 20.
                    steps = [data] + steps if how == 'seq' else steps + [data]
                    yield Scenario(tag, check(kind, limits), call.format(*limits),
                                   'posedge r', 'd', steps=steps)
        # The latest timestamp counts; earlier ones in the window add nothing.
        steps = [(14, 'd', '1', 'seq'), (17, 'd', '0', 'seq'), (20, 'r', '1', 'seq'),
                 (22, 'd', '1', 'seq'), (24, 'r', '0', 'seq'), (26, 'r', '1', 'seq'),
                 (27, 'd', '0', 'seq'), (29, 'd', '1', 'seq')]
        limits = (4, 4) if kind in TWO_LIMITS else (4, 0)
        yield Scenario(f'{kind}_latest', check(kind, limits), call.format(*limits), 'posedge r',
                       'd', steps=steps)


FORMS = {
    'plain': ('c', {'1'}),
    'not': ('~c', {'0'}),
    'case_eq1': ("c === 1'b1", {'1'}),
    'case_ne1': ("c !== 1'b1", {'0'}),
    'eq1': ("c == 1'b1", {'1', 'x', 'z'}),
    'ne1': ("c != 1'b1", {'0', 'x', 'z'}),
    'case_eq0': ("c === 1'b0", {'0'}),
    'case_ne0': ("c !== 1'b0", {'1'}),
    'eq0': ("c == 1'b0", {'0', 'x', 'z'}),
    'ne0': ("c != 1'b0", {'1', 'x', 'z'}),
    'eq1_left': ("1'b1 == c", {'1', 'x', 'z'}),
}


def conditions():
    """Each form of 31.7 with each value of the condition (O9)."""
    steps = [(18, 'd', '1', 'seq'), (20, 'r', '1', 'seq'), (21, 'd', '0', 'seq'),
             (40, 'r', '0', 'seq')]
    for form, (text, enable) in FORMS.items():
        for value in '01xz':
            for place in ('ref', 'data'):
                if place == 'ref':
                    spec = f'$setuphold(posedge r &&& ({text}), d, 4, 4, notifier);'
                    chk = check('setuphold', (4, 4), ref_enable=enable)
                else:
                    spec = f'$setuphold(posedge r, d &&& ({text}), 4, 4, notifier);'
                    chk = check('setuphold', (4, 4), data_enable=enable)
                yield Scenario(f'cond_{form}_{value}_{place}', chk, spec, 'posedge r', 'd',
                               c0=value, steps=steps)
    # The timestamp and timecheck conditions of 31.9.2: in each part, the
    # first condition enables the event that comes first and the second the
    # other one; with an event's own condition, both enable.
    split = {
        'stamp': ('c', None, {'1'}, None),
        'check': ('', 'c', None, {'1'}),
        'both': ('c', 'c', {'1'}, {'1'}),
        'split': ('c', '~c', {'1'}, {'0'}),
        'split_eq': ("c === 1'b0", "c == 1'b1", {'0'}, {'1', 'x', 'z'}),
    }
    orders = {  # setup and hold, or removal and recovery, each broken once
        'before': [(18, 'd', '1', 'seq'), (20, 'r', '1', 'seq'), (40, 'r', '0', 'seq')],
        'after': [(20, 'r', '1', 'seq'), (22, 'd', '1', 'seq'), (40, 'r', '0', 'seq')],
        'same': [(20, 'r', '1', 'seq'), (20, 'd', '1', 'proc'), (40, 'r', '0', 'seq')],
    }
    # The condition changes between the two events: the first event reads
    # the start value, the second the other one.
    flip = {'0': '1', '1': '0', 'x': '1', 'z': '0'}
    for kind in TWO_LIMITS:
        for form, (stamp, check_, stamp_enable, check_enable) in split.items():
            for value in '01xz':
                changes = dict(orders)
                changes['before_flip'] = orders['before'] + [(19, 'c', flip[value], 'seq')]
                changes['after_flip'] = orders['after'] + [(21, 'c', flip[value], 'seq')]
                for order, steps in changes.items():
                    for own in ('', 'ref'):
                        call = CALL[kind].format(4, 4)[:-2]
                        if own:
                            call = call.replace('posedge r,', 'posedge r &&& c,')
                        spec = f'{call}, {stamp}, {check_ or ""});'
                        chk = check(kind, (4, 4), timestamp_enable=stamp_enable,
                                    timecheck_enable=check_enable,
                                    ref_enable={'1'} if own else None)
                        name = f'cond_{kind}_{form}_{value}_{order}' + (f'_{own}' if own else '')
                        yield Scenario(name, chk, spec, 'posedge r', 'd', c0=value, steps=steps)
    # The condition is read in the time slot of the event, settled (O8):
    # a change of the condition at the same time counts.
    steps = [(18, 'd', '1', 'seq'), (20, 'r', '1', 'seq'), (20, 'c', '0', 'zero'),
             (21, 'd', '0', 'seq'), (21, 'c', '1', 'proc'), (40, 'r', '0', 'seq')]
    yield Scenario('cond_settled', check('setuphold', (4, 4), ref_enable={'1'}, data_enable={'1'}),
                   '$setuphold(posedge r &&& c, d &&& c, 4, 4, notifier);', 'posedge r', 'd',
                   steps=steps)


EDGE_SPECS = {
    'posedge': ('posedge', ref.POSEDGE),
    'negedge': ('negedge', ref.NEGEDGE),
    'edge': ('edge', ref.ALL_EDGES),
    'e01': ('edge [01]', {'01'}),
    'e10': ('edge [10]', {'10'}),
    'e0x_x1': ('edge [0x, x1]', {'0x', 'x1'}),
    'e1z': ('edge [1z]', {'1x'}),
    'ex0': ('edge [x0]', {'x0'}),
    'ez1_01': ('edge [z1, 01]', {'x1', '01'}),
}
WAVE = [(20, '1'), (24, '0'), (28, 'x'), (32, '1'), (36, 'z'), (40, '0'), (44, 'z'), (48, 'x'),
        (52, '0'), (56, '1')]


def edges():
    """Edge sets with x and z transitions on the reference (31.5)."""
    for name, (keyword, edge_set) in EDGE_SPECS.items():
        text = keyword.replace('edge [', 'edge [') + ' r'
        steps = [(t, 'r', v, 'seq') for t, v in WAVE]
        yield Scenario(f'edge_period_{name}',
                       check('period', (10, 0), ref_edges=frozenset(edge_set)),
                       f'$period({keyword} r, 10, notifier);', text, '', steps=steps)
        steps = [(t, 'r', v, 'seq') for t, v in WAVE] + [(t + 1, 'd', str(i % 2), 'seq')
                                                       for i, (t, _) in enumerate(WAVE)]
        yield Scenario(f'edge_hold_{name}', check('hold', (2, 0), ref_edges=frozenset(edge_set)),
                       f'$hold({keyword} r, d, 2, notifier);', text, 'd', steps=steps)
        # The data event's edges too: $setup(edge d, ...).
        dsteps = [(t, 'd', v, 'seq') for t, v in WAVE] + [(t + 1, 'r', str((i + 1) % 2), 'seq')
                                                        for i, (t, _) in enumerate(WAVE)]
        yield Scenario(f'edge_setup_data_{name}',
                       check('setup', (2, 0), data_edges=frozenset(edge_set)),
                       f'$setup({keyword} d, posedge r, 2, notifier);', 'posedge r',
                       f'{keyword} d', steps=dsteps)
    # $width needs an edge whose opposite edge is apart from it (31.4.4).
    for name in ('posedge', 'negedge', 'e01', 'e10', 'e0x_x1', 'ex0'):
        keyword, edge_set = EDGE_SPECS[name]
        steps = [(t, 'r', v, 'seq') for t, v in WAVE]
        yield Scenario(f'edge_width_{name}', check('width', (6, 0), ref_edges=frozenset(edge_set)),
                       f'$width({keyword} r, 6, 0, notifier);', f'{keyword} r', '', steps=steps)


def notifiers():
    """The notifier's start value and the count of violations (31.6, O10)."""
    patterns = {
        0: [(20, 'r', '1', 'seq'), (40, 'r', '0', 'seq')],
        1: [(18, 'd', '1', 'seq'), (20, 'r', '1', 'seq'), (40, 'r', '0', 'seq')],
        2: [(18, 'd', '1', 'seq'), (20, 'r', '1', 'seq'), (21, 'd', '0', 'seq'),
            (40, 'r', '0', 'seq')],
        3: [(18, 'd', '1', 'seq'), (20, 'r', '1', 'seq'), (21, 'd', '0', 'seq'),
            (40, 'r', '0', 'seq'), (58, 'd', '1', 'seq'), (60, 'r', '1', 'seq')],
    }
    for start in ('0', '1', 'x', 'z', None):
        for count, steps in patterns.items():
            spec = ('$setuphold(posedge r, d, 4, 4, notifier);' if start is not None
                    else '$setuphold(posedge r, d, 4, 4);')
            yield Scenario(f'notifier_{start or "none"}_{count}', check('setuphold', (4, 4)), spec,
                           'posedge r', 'd', notifier=start, steps=steps)


def vectors():
    """Vector terminals: one event per change, the edge on the LSB (31.8, 9.4.2)."""
    for width in (4, 65):
        top = '1' + '0' * (width - 1)
        steps = [(20, 'r', '0' * (width - 1) + '1', 'seq'),       # LSB 0 -> 1: posedge
                 (22, 'd', '1' + '0' * (width - 1), 'seq'),       # MSB of d: a change
                 (30, 'r', '1' * width, 'seq'),                   # other bits only: no edge
                 (31, 'd', '0' * width, 'seq'),
                 (40, 'r', top, 'seq'),                           # LSB 1 -> 0 with others
                 (50, 'r', '0' * (width - 1) + 'x', 'seq'),       # LSB 0 -> x: posedge
                 (51, 'd', '0' * (width - 2) + '11', 'seq')]
        yield Scenario(f'vector_hold_{width}', check('hold', (4, 0)),
                       '$hold(posedge r, d, 4, notifier);', 'posedge r', 'd', rw=width, dw=width,
                       steps=steps)
        yield Scenario(f'vector_skew_any_{width}', check('skew', (3, 0), ref_edges=None),
                       '$skew(r, d, 3, notifier);', 'r', 'd', rw=width, dw=width, steps=steps)
    # Constant selects: a bit and a part of a vector.
    steps = [(18, 'd', '0100', 'seq'), (19, 'd', '0110', 'seq'), (20, 'r', '0010', 'seq'),
             (30, 'r', '0011', 'seq'), (31, 'd', '0010', 'seq'), (40, 'r', '0000', 'seq'),
             (50, 'r', '0010', 'seq'), (52, 'd', '1010', 'seq')]
    yield Scenario('select_bit', check('setuphold', (4, 4)),
                   '$setuphold(posedge r[1], d[2], 4, 4, notifier);', 'posedge r[1]', 'd[2]',
                   rw=4, dw=4, steps=steps, selects={'r': (1, 1), 'd': (2, 1)})
    yield Scenario('select_part', check('setuphold', (4, 4)),
                   '$setuphold(posedge r[2:1], d[3:2], 4, 4, notifier);', 'posedge r[2:1]',
                   'd[3:2]', rw=4, dw=4, steps=steps, selects={'r': (1, 2), 'd': (2, 2)})


def skews():
    """$timeskew and $fullskew: flags, dormancy and the end-of-slot timer (3.2)."""
    patterns = {
        'within': [(20, 'r', '1', 'seq'), (23, 'd', '1', 'seq'), (40, 'r', '0', 'seq')],
        'at_limit': [(20, 'r', '1', 'seq'), (25, 'd', '1', 'seq'), (40, 'r', '0', 'seq')],
        'late': [(20, 'r', '1', 'seq'), (27, 'd', '1', 'seq'), (29, 'd', '0', 'seq'),
                 (40, 'r', '0', 'seq')],
        'none': [(20, 'r', '1', 'seq'), (40, 'r', '0', 'seq')],
        'restart': [(20, 'r', '1', 'seq'), (22, 'r', '0', 'seq'), (23, 'r', '1', 'seq'),
                    (27, 'd', '1', 'seq'), (60, 'r', '0', 'seq')],
        'data_first': [(20, 'd', '1', 'seq'), (23, 'r', '1', 'seq'), (40, 'd', '0', 'seq'),
                       (47, 'r', '0', 'seq'), (48, 'r', '1', 'seq')],
        'same_time': [(20, 'r', '1', 'seq'), (20, 'd', '1', 'zero'), (40, 'r', '0', 'seq')],
        'open_at_end': [(20, 'r', '1', 'seq'), (23, 'd', '1', 'seq'), (40, 'r', '0', 'seq'),
                        (END - 2, 'r', '1', 'seq')],
        # The condition goes false between the two events: dormant unless remain_active.
        'disabled': [(20, 'r', '1', 'seq'), (21, 'c', '0', 'seq'), (22, 'r', '0', 'seq'),
                     (23, 'r', '1', 'seq'), (24, 'c', '1', 'seq'), (28, 'd', '1', 'seq'),
                     (60, 'r', '0', 'seq')],
    }
    for kind in ('timeskew', 'fullskew'):
        for eb in (0, 1):
            for ra in (0, 1):
                for name, steps in patterns.items():
                    if kind == 'timeskew':
                        spec = f'$timeskew(posedge r &&& c, d, 5, notifier, {eb}, {ra});'
                        chk = check('timeskew', (5, 0), event_based=bool(eb),
                                    remain_active=bool(ra), ref_enable={'1'})
                        data_text = 'd'
                    else:
                        spec = f'$fullskew(posedge r &&& c, posedge d, 5, 3, notifier, {eb}, {ra});'
                        chk = check('fullskew', (5, 3), event_based=bool(eb),
                                    remain_active=bool(ra), ref_enable={'1'},
                                    data_edges=ref.POSEDGE)
                        data_text = 'posedge d'
                    yield Scenario(f'{kind}_{eb}{ra}_{name}', chk, spec, 'posedge r', data_text,
                                   steps=steps)


def nochanges():
    """$nochange's window and offsets (3.3)."""
    steps = [(14, 'd', '1', 'seq'), (16, 'd', '0', 'seq'), (18, 'd', '1', 'seq'),
             (20, 'r', '1', 'seq'), (20, 'd', '0', 'zero'), (24, 'd', '1', 'seq'),
             (26, 'r', '1', 'seq'), (30, 'r', '0', 'seq'), (31, 'd', '0', 'seq'),
             (33, 'd', '1', 'seq'), (40, 'r', '1', 'seq'), (41, 'd', '0', 'seq'),
             (44, 'r', '0', 'seq'), (44, 'd', '1', 'zero')]
    for start, end in ((0, 0), (3, 0), (0, 2), (3, 4), (-2, 0), (-5, 3)):
        for edge, edge_set, text in (('posedge', ref.POSEDGE, 'posedge r'),
                                     ('negedge', ref.NEGEDGE, 'negedge r')):
            tag = f'nochange_{edge}_{"m" if start < 0 else ""}{abs(start)}_{end}'
            yield Scenario(tag, check('nochange', (start, end), ref_edges=frozenset(edge_set)),
                           f'$nochange({edge} r, d, {start}, {end}, notifier);', text, 'd',
                           r0='0' if edge == 'posedge' else '1', steps=steps)


def singles():
    """$period and $width with limits, thresholds and same-time edges (3.4)."""
    clock = [(20, '1'), (25, '0'), (28, '1'), (30, '0'), (38, '1'), (39, '0'), (50, '1'),
             (52, '0'), (60, '0')]
    # A pulse within one time slot: 1 -> 0, then 0 -> 1 after #0.
    steps = [(t, 'r', v, 'seq') for t, v in clock] + [(52, 'r', '1', 'zero')]
    for limit in (0, 4, 10):
        yield Scenario(f'period_{limit}', check('period', (limit, 0)),
                       f'$period(posedge r, {limit}, notifier);', 'posedge r', '', steps=steps)
        for threshold in (0, 1, 3):
            yield Scenario(f'width_{limit}_{threshold}',
                           check('width', (limit, 0), threshold=threshold),
                           f'$width(posedge r, {limit}, {threshold}, notifier);', 'posedge r', '',
                           steps=steps)
    yield Scenario('width_negedge', check('width', (4, 0), ref_edges=ref.NEGEDGE),
                   '$width(negedge r, 4, 0, notifier);', 'negedge r', '', steps=steps)


def cell(body, ports='input wire clk, d', notifier='reg notifier;'):
    return ('`timescale 1ns/1ns\n'
            f'module checked({ports});\n  {notifier}\n'
            f'  specify\n    {body}\n  endspecify\nendmodule\n')


SETUPHOLD = cell('$setuphold(posedge clk, d, 4, 4, notifier);') + (
    'module top; reg clk = 0, d = 0; checked u(clk, d);\n'
    '  initial begin #20 d = 1; #1 clk = 1; #1 d = 0; #1 clk = 0;\n'
    '    #30 $display("notifier %b", u.notifier); end\nendmodule\n')
SETUPHOLD_LINES = [
    'checked.sv:5:5: {level}: timing violation in top.u: $setuphold setup, reference posedge clk '
    'at 21 ns, data d at 20 ns, limit 4 ns [kirima-timing-violation]',
    'checked.sv:5:5: {level}: timing violation in top.u: $setuphold hold, reference posedge clk '
    'at 21 ns, data d at 22 ns, limit 4 ns [kirima-timing-violation]',
]

UDP = """primitive udp_dff(q, d, clk, notifier);
  output q; reg q;
  input d, clk, notifier;
  table
    0 r ? : ? : 0;
    1 r ? : ? : 1;
    ? f ? : ? : -;
    * ? ? : ? : -;
    ? ? * : ? : x;
  endtable
endprimitive
module dff_cell(output Q, input D, input CLK);
  reg notifier;
  wire dD, dCLK;
  udp_dff g(Q, dD, dCLK, notifier);
  specify
    $setuphold(posedge CLK, D, 2, 2, notifier, , , dCLK, dD);
  endspecify
endmodule
"""


def flip_flop():
    """A UDP flip-flop that reads its notifier: a violation leaves its output
    at x whatever the order of the stimulus in the time slot (section 2)."""
    stimuli = {
        'clean': ('#5 d = 1; #5 clk = 1;', None, '1'),
        'setup': ('#9 d = 1; #1 clk = 1;', None, 'x'),
        'hold': ('#5 d = 1; #5 clk = 1; #1 d = 0;', None, 'x'),
        'same_d_first': ('#10 d = 1; clk = 1;', None, 'x'),
        'same_clk_first': ('#10 clk = 1; d = 1;', None, 'x'),
        'same_zero': ('#10 clk = 1; #0 d = 1;', None, 'x'),
        'same_process': ('#10 clk = 1;', '#10 d = 1;', 'x'),
        'clean_again': ('#5 d = 1; #5 clk = 1; #10 clk = 0; #5 d = 0; #5 clk = 1;', None, '0'),
    }
    body = []
    lines = []
    for name, (main, other, q) in stimuli.items():
        body.append(f'  reg clk_{name} = 0, d_{name} = 0; wire q_{name};\n'
                    f'  dff_cell c_{name}(q_{name}, d_{name}, clk_{name});\n'
                    f'  initial begin {main.replace("clk", "clk_" + name).replace(" d ", " d_" + name + " ")} end\n')
        if other:
            body.append(f'  initial begin {other.replace(" d ", " d_" + name + " ")} end\n')
        body.append(f'  initial #60 $display("{name} %b", q_{name});\n')
        lines.append(f'{name} {q}')
    return '`timescale 1ns/1ns\n' + UDP + 'module top;\n' + ''.join(body) + 'endmodule\n', lines


def separate():
    """The reports and options (section 6), limits (section 7), the forms
    reported as unsupported, and the flip-flop of section 9."""
    for level, flags, code in (('warning', [], 0), ('error', ['--timing-violations=fail'], 1)):
        yield {'name': f'report_{level}', 'file': 'checked.sv', 'source': SETUPHOLD,
               'flags': flags, 'expected_exit': code, 'expected_stdout': 'notifier 0\n',
               'stderr_lines': [line.format(level=level) for line in SETUPHOLD_LINES] +
               [f'kirimasim: {level}: 2 timing violations']}
    yield {'name': 'report_off_fail', 'source': SETUPHOLD,
           'flags': ['--timing-checks=off', '--timing-violations=fail'], 'expected_exit': 0,
           'expected_stdout': 'notifier x\n', 'expected_violations': []}
    yield {'name': 'report_stats', 'source': SETUPHOLD, 'flags': ['--stats=json'],
           'expected_exit': 0, 'stats': {'timing.violations': 2}}
    yield {'name': 'report_result', 'source': SETUPHOLD, 'flags': ['--result=result.json'],
           'expected_exit': 0, 'result': {'timing_violations': 2}}
    yield {'name': 'report_result_without_checks',
           'source': 'module top; initial $display("ok"); endmodule\n',
           'flags': ['--result=result.json'], 'expected_exit': 0, 'result': {'timing_violations': None}}
    single = cell('$setup(d, posedge clk, 4, notifier);') + (
        'module top; reg clk = 0, d = 0; checked u(clk, d);\n'
        '  initial begin #20 d = 1; #1 clk = 1; end\nendmodule\n')
    yield {'name': 'report_single', 'source': single, 'flags': [], 'expected_exit': 0,
           'stderr_lines': ['kirimasim: warning: 1 timing violation']}
    yield {'name': 'option_bad_value', 'source': SETUPHOLD, 'flags': ['--timing-violations=error'],
           'expected_exit': 2, 'stderr_patterns': [r'--timing-violations=error needs warn or fail']}
    # Negative limits (section 7, O11).
    negative = cell('$setuphold(posedge clk, d, -3, 4, notifier);') + (
        'module top; reg clk = 0, d = 0; checked u(clk, d);\n'
        '  initial begin #20 d = 1; #1 clk = 1; #1 d = 0; #1 clk = 0;\n'
        '    #30 $display("notifier %b", u.notifier); end\nendmodule\n')
    yield {'name': 'negative_setuphold', 'source': negative, 'flags': [], 'expected_exit': 0,
           'expected_stdout': 'notifier 1\n',
           'stderr_patterns': [r':5:32: warning: negative limit of \$setuphold used as 0; '
                               r'--negative-timing-checks=on uses it \[kirima-negative-timing-limit\]'],
           'expected_violations': [
               'timing violation in top.u: $setuphold hold, reference posedge clk at 21 ns, '
               'data d at 22 ns, limit 4 ns [kirima-timing-violation]']}
    negative_setup = cell('$setup(d, posedge clk, -3, notifier);') + (
        'module top; reg clk = 0, d = 0; checked u(clk, d);\n'
        '  initial begin #20 d = 1; #1 clk = 1; end\nendmodule\n')
    # A negative limit that Table 31-1 forbids is an error (CLI.md 2.1); with
    # -Wno-error=negative-timing-limit it is used as 0, so the check never
    # reports (O11).
    yield {'name': 'negative_setup', 'source': negative_setup,
           'flags': ['-Wno-error=negative-timing-limit'], 'expected_exit': 0,
           'expected_violations': [], 'stderr_absent': [r'kirima-negative-timing-limit']}
    yield {'name': 'negative_setup_error', 'source': negative_setup, 'flags': [],
           'expected_exit': 2,
           'stderr_patterns': [r":5:\d+: error: timing check limit value '-3' should not be "
                               r"negative \[-Wnegative-timing-limit\]"]}
    # A cell with a module path and a check on the same input (the strength
    # network starts before the run, the checks are bound before it).
    path = ('`timescale 1ns/1ns\n'
            'module checked(input wire a, clk, output wire q);\n  reg notifier;\n  assign q = a;\n'
            '  specify\n    (a => q) = 3;\n    $setup(a, posedge clk, 4, notifier);\n'
            '  endspecify\nendmodule\n'
            'module top; reg a = 0, clk = 0; wire q; checked u(a, clk, q);\n'
            '  initial begin #20 a = 1; #1 clk = 1; #1 $display("%0t q %b", $time, q);\n'
            '    #5 $display("%0t q %b notifier %b", $time, q, u.notifier); end\nendmodule\n')
    yield {'name': 'path_and_check', 'source': path, 'flags': [], 'expected_exit': 0,
           'expected_stdout': '22 q 0\n27 q 1 notifier 1\n',
           'expected_violations': [
               'timing violation in top.u: $setup, reference posedge clk at 21 ns, data a at '
               '20 ns, limit 4 ns [kirima-timing-violation]']}
    # A window still open at $finish reports nothing (section 3.2).
    finish = cell('$timeskew(posedge clk, d, 5, notifier);') + (
        'module top; reg clk = 0, d = 0; checked u(clk, d);\n'
        '  initial begin #20 clk = 1; #3 $finish; end\nendmodule\n')
    yield {'name': 'skew_open_at_finish', 'source': finish, 'flags': [], 'expected_exit': 0,
           'expected_violations': []}
    unsupported = {
        'width_edge': ('$width(edge clk, 5, 0, notifier);', '$width whose edge overlaps its opposite edge'),
        'width_all': ('$width(edge [01, 10] clk, 5, 0, notifier);',
                      '$width whose edge overlaps its opposite edge'),
        'nochange_end': ('$nochange(posedge clk, d, 0, -2, notifier);', 'negative $nochange end offset'),
        'flag_x': ("$timeskew(posedge clk, d, 5, notifier, 1'bx);",
                   'flag of $timeskew that is not a known constant'),
    }
    for name, (body, message) in unsupported.items():
        source = cell(body) + 'module top; reg clk = 0, d = 0; checked u(clk, d); endmodule\n'
        yield {'name': 'unsupported_' + name, 'source': source, 'flags': [], 'expected_exit': 2,
               'diagnostic': message}
    wide = cell('$setup(d, posedge clk, 4, n2);', notifier='reg [1:0] n2;') + (
        'module top; reg clk = 0, d = 0; checked u(clk, d); endmodule\n')
    yield {'name': 'unsupported_wide_notifier', 'source': wide, 'flags': [], 'expected_exit': 2,
           'diagnostic': 'notifier wider than one bit'}
    # An undeclared name in an event or a condition is an error, as 6.10
    # declares no implicit net there; a delayed signal may be undeclared
    # (31.9.4), and with the checks off nothing is read.
    undeclared = {
        'reference': ('$setup(d, posedge clkk, 4, notifier);', 'clkk', 'an event'),
        'data': ('$hold(posedge clk, dd, 4, notifier);', 'dd', 'an event'),
        'condition': ('$setup(d, posedge clk &&& enabled, 4, notifier);', 'enabled', 'a condition'),
        'comparison': ("$setup(d &&& (en === 1'b1), posedge clk, 4, notifier);", 'en',
                       'a condition'),
        'timestamp': ('$setuphold(posedge clk, d, 4, 4, notifier, stamp_ok, );', 'stamp_ok',
                      'a condition'),
        'timecheck': ('$recrem(posedge clk, d, 4, 4, notifier, , check_ok);', 'check_ok',
                      'a condition'),
    }
    for name, (body, missing, role) in undeclared.items():
        source = cell(body) + 'module top; reg clk = 0, d = 0; checked u(clk, d); endmodule\n'
        yield {'name': 'undeclared_' + name, 'source': source, 'flags': [], 'expected_exit': 2,
               'error': (5, 5 + body.index(missing),
                         f"undeclared name '{missing}' in {role} of a timing check, where no "
                         'implicit net is declared (IEEE 1800-2023 6.10)')}
        if name == 'condition':
            yield {'name': 'undeclared_condition_off', 'source': source,
                   'flags': ['--timing-checks=off'], 'expected_exit': 0, 'expected_stdout': ''}
    # A net that 6.10 declares implicitly, at a gate's terminal, may be read
    # by a condition: the gf180 cells do that.
    gate = ('`timescale 1ns/1ns\nmodule checked(input wire clk, d, rn);\n  reg notifier;\n'
            '  and g(enable_rn, rn, d);\n  specify\n'
            "    $setup(d, posedge clk &&& (enable_rn === 1'b1), 4, notifier);\n"
            '  endspecify\nendmodule\n'
            'module top; reg clk = 0, d = 0, rn = 1; checked u(clk, d, rn);\n'
            '  initial begin #18 d = 1; #2 clk = 1; #5 $display("notifier %b", u.notifier); end\n'
            'endmodule\n')
    yield {'name': 'implicit_from_gate', 'source': gate, 'flags': [], 'expected_exit': 0,
           'expected_stdout': 'notifier 1\n',
           'expected_violations': [
               'timing violation in top.u: $setup, reference posedge clk at 20 ns, data d at '
               '18 ns, limit 4 ns [kirima-timing-violation]']}
    delayed = cell('$setuphold(posedge clk, d, 4, 4, notifier, , , dclk, dd);') + (
        'module top; reg clk = 0, d = 0; checked u(clk, d);\n'
        '  initial begin #18 d = 1; #2 clk = 1; #5 $display("dd %b notifier %b", u.dd, u.notifier);'
        ' end\nendmodule\n')
    yield {'name': 'undeclared_delayed', 'source': delayed, 'flags': [], 'expected_exit': 0,
           'expected_stdout': 'dd 1 notifier 1\n',
           'expected_violations': [
               'timing violation in top.u: $setuphold setup, reference posedge clk at 20 ns, '
               'data d at 18 ns, limit 4 ns [kirima-timing-violation]']}
    source, lines = flip_flop()
    yield {'name': 'udp_flip_flop', 'source': source, 'flags': [], 'expected_exit': 0,
           'expected_lines': lines}


FAMILIES = {
    'stability': stability,
    'conditions': conditions,
    'edges': edges,
    'notifiers': notifiers,
    'vectors': vectors,
    'skews': skews,
    'nochanges': nochanges,
    'singles': singles,
}


def cases():
    for port, (family, make) in itertools.product(('wire', 'logic', 'bit'), FAMILIES.items()):
        scenarios = list(make())
        for s in scenarios:
            s.port = port
        assert len({s.name for s in scenarios}) == len(scenarios)
        source = '`timescale 1ns/1ns\n' + ''.join(s.module() for s in scenarios)
        source += 'module top;\n' + ''.join(s.top() for s in scenarios) + 'endmodule\n'
        violations, lines = [], []
        for s in scenarios:
            found, notifier = s.expected()
            violations += found
            lines.append(f'{s.name} {notifier}')
        name = 'eval_' + family + ('' if port == 'wire' else '_' + port)
        yield {'name': name, 'source': source, 'flags': [],
               'expected_lines': lines, 'expected_violations': violations,
               'scenarios': len(scenarios)}
    yield from separate()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    manifest = list(cases())
    for case in manifest:
        (args.output / (case['name'] + '.sv')).write_text(case['source'])
    (args.output / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    print(f'timing-check evaluation: exported {len(manifest)} cases, '
          f'{sum(c.get("scenarios", 1) for c in manifest)} scenarios')


if __name__ == '__main__':
    main()
