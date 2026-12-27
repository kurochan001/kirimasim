#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Matrix of negative timing checks (P6 M4).

Approved 2026-12-06: docs/notes/p6-negative-limits-proposal.md sections 2
to 7, UNSPECIFIED_BEHAVIOR.md O7, O11 and O14, and CLI.md 2.2
(--negative-timing-checks). Every case runs with
--negative-timing-checks=on unless it says otherwise. Each family is one
cell and one instance of it per scenario, each driven by its own stimulus,
so that native code is built once for the family. The matrix is:

* limit pairs (negative setup, negative hold, both positive, zero, the
  narrowest window that reports, windows narrower than two units) x data
  events from 12 units before to 12 after the reference x $setuphold and
  $recrem x explicit and implicit delayed signals;
* the conditions of 31.7 and the timestamp and timecheck conditions of
  31.9.2 with values 0 and 1;
* checks joined through a shared reference;
* inconsistent limits, with a second, consistent set in the same instance;
* every other kind of check on delayed signals: adjusted limits, limits
  that a shift makes 0 or less, and the skew checks on the originals;
* separate cases: the delays of Figure 31-6, an output moved later than
  its path delay, transport delayed signals, vector terminals, the option
  off, --timing-checks=off, and a value that is neither on nor off;
* P6 M6 step 2b (O14's solve in the kernel): the windows, joined and
  others families with positive limits in the source for their $setuphold
  and $recrem with negative limits, and the family's limits written at
  time 0 by $sdf_annotate, which must run as the family does, each instance
  warning with its name and the time; and delayed signals whose delays an
  annotation changes in the middle of the run, and an annotation whose
  solve passes the largest time, which annotates nothing;
* outputs that wait for a longer delayed signal (31.9.1, #235): a path
  from a terminal whose delayed signal is later than the path delay
  changes the output at the time of the delayed signal, whether the
  function reads the terminal, its explicit delayed signal or a terminal
  with an implicit one; with path delays longer, shorter and on either
  side of the delay (rise and fall), parallel and full paths, the latter
  with a second source on no delay line, a vector source whose bits have
  different delays, and the option off;
* the terminal's port itself: a net in the families above, and a variable
  of four or of two states (23.2.2.3) in windows of both checks, with a
  condition, in joined checks and under each connection below (#274);
* the connection of a terminal's port (#234): a net, a net driven by a
  constant, a variable, a constant, a bit of a vector net, a bit of a
  vector variable, a net passed through a port of a parent, and a net
  that two instances share, each with $setuphold and $recrem and with the
  negative limit on the reference, on the data or on the reference with
  both terminals connected that way. A port that shares its connection's
  net (23.3.3) has the parent's storage as the terminal and the original
  of its delay line.

The expected delays, limits, warnings and violations come from
tools/timing_check_reference.py (a grid search and closed-form longest
paths for the delays, the M3 tables for the checks), never from simulator
output. For each check that adds constraints, the generator also checks
the equivalence of the proposal's section 4: the check reports a data
event exactly when it is inside the original window (-B, A) around the
reference.
"""

import argparse
import copy
import itertools
import json
from pathlib import Path

import timing_check_reference as ref

END = 200
ON = ['--negative-timing-checks=on']
DELTAS = range(-12, 13)
WARNING = '[kirima-negative-timing-limit]'


def number(value):
    return f'm{-value}' if value < 0 else str(value)


class Check:
    """One check of a cell: its call and its reference dict."""

    def __init__(self, kind, ref_signal, data_signal, limits, *, edge='posedge', extra='',
                 delayed=None, ref_enable=None, data_enable=None, stamp=None, check_=None,
                 own_ref=False, own_data=False, threshold=0):
        self.kind, self.limits = kind, limits
        self.ref_signal, self.data_signal = ref_signal, data_signal
        self.ref_text = f'{edge} {ref_signal}'
        self.data_text = data_signal
        reference = f'{edge} {ref_signal}' + (' &&& c' if own_ref else '')
        data = (data_signal or '') + (' &&& c' if own_data else '')
        values = ', '.join(str(x) for x in (limits[:1] if kind in ONE else limits))
        if kind == 'setup':
            args = f'{data}, {reference}, {values}'
        elif kind == 'width':  # $width(reference, limit, threshold, notifier)
            args = f'{reference}, {values}, {threshold}'
        elif kind == 'period':
            args = f'{reference}, {values}'
        else:
            args = f'{reference}, {data}, {values}'
        args += ', notifier'
        if stamp is not None or check_ is not None or delayed:
            args += f', {stamp or ""}, {check_ or ""}'
        if delayed:
            args += f', {delayed[0]}, {delayed[1]}'
        self.call = f'${kind}({args});{extra}'
        self.dict = {'kind': kind, 'limits': tuple(limits) if len(limits) == 2 else (limits[0], 0),
                     'ref': ref_signal, 'data': data_signal,
                     'ref_edges': ref.POSEDGE if edge == 'posedge' else ref.NEGEDGE,
                     'data_edges': None, 'ref_enable': {'1'} if own_ref else ref_enable,
                     'data_enable': {'1'} if own_data else data_enable,
                     'timestamp_enable': {'1'} if stamp else None,
                     'timecheck_enable': {'1'} if check_ else None, 'threshold': threshold}
        if kind == 'recrem':  # the limits in argument order: recovery, removal
            self.dict['limits'] = tuple(limits)


ONE = ('setup', 'hold', 'removal', 'recovery', 'skew', 'width', 'period')


class Family:
    """A cell with `checks` on the inputs `signals`, and one instance per
    scenario: (name, {signal: [(time, value)]}, condition value)."""

    def __init__(self, name, checks, signals, scenarios, *, delayed=(), probes=(), flags=ON,
                 timescale='1ns/1ns', port='wire'):
        self.port = port
        self.name, self.checks, self.signals = name, checks, signals
        self.scenarios, self.delayed, self.probes = scenarios, delayed, probes
        self.flags, self.timescale = flags, timescale
        # Ticks of the precision per ns: the reference works in ticks.
        self.scale = {'1ns': 1, '100ps': 10, '10ps': 100, '1ps': 1000}[timescale.split('/')[1]]

    def source(self):
        ports = ', '.join(f'input {self.port} {s}' for s in self.signals)
        lines = [f'`timescale {self.timescale}', f'module cell_{self.name}({ports}, input wire c);',
                 "  reg notifier = 1'bx;"]
        if self.delayed:
            lines.append('  wire ' + ', '.join(self.delayed) + ';')
        lines.append('  specify')
        self.positions = []
        for check in self.checks:
            line = '    ' + check.call
            self.positions.append((len(lines) + 1, line))
            lines.append(line)
        lines += ['  endspecify', 'endmodule', 'module top;']
        for name, stimulus, condition in self.scenarios:
            regs = ', '.join(f'{s}_{name} = 0' for s in self.signals)
            lines.append(f"  reg {regs}, c_{name} = 1'b{condition};")
            connections = ', '.join(f'{s}_{name}' for s in self.signals)
            lines.append(f'  cell_{self.name} u_{name}({connections}, c_{name});')
            for signal, changes in stimulus.items():
                for time, value in changes:
                    lines.append(f"  initial #{time} {signal}_{name} = 1'b{value};")
            lines.append(f'  initial #{END} $display("{name} %b", u_{name}.notifier);')
        for name, signal in self.probes:
            lines.append(f'  always @(u_{name}.{signal}) if ($realtime > 50) '
                         f'$display("{name} {signal} %b %0t", u_{name}.{signal}, $realtime);')
        lines.append('endmodule')
        return '\n'.join(lines) + '\n'

    def column(self, index, argument):
        """The line and column of argument `argument` (0-based) of check `index`."""
        line, text = self.positions[index]
        start = text.index('(') + 1
        depth, column = 0, start
        count = 0
        for i in range(start, len(text)):
            if count == argument and text[i] != ' ':
                column = i
                break
            if text[i] == ',' and depth == 0:
                count += 1
            depth += text[i] == '('
            depth -= text[i] == ')'
        return line, column + 1

    def expected(self):
        dicts = [{**c.dict, 'limits': tuple(x * self.scale for x in c.dict['limits'])}
                 for c in self.checks]
        delays, final, inconsistent = ref.negative_delays(dicts)
        warnings = {}  # one warning per position, the first (Lowerer::warning)
        file = f'neg_{self.name}.sv'
        for index, k in inconsistent:
            check = final[index]
            position = self.column(index, 2 + k)
            warnings.setdefault(position, (
                f'{file}:{position[0]}:{position[1]}: warning: negative limits of the timing '
                f'checks of this instance have no delays that meet them; '
                f'{limit_name(check["kind"], k)} of ${check["kind"]} used as 0 {WARNING}'))
        adjusted = [ref.on_delayed(c, delays) for c in final]
        for index, (_, _, _, clamped) in enumerate(adjusted):
            for k in clamped:
                position = self.column(index, 2 + k)
                warnings.setdefault(position, (
                    f'{file}:{position[0]}:{position[1]}: warning: the delayed signals make the '
                    f'{limit_name(final[index]["kind"], k)} of ${final[index]["kind"]} 0 or less; '
                    f'used as 0 {WARNING}'))
        lines, violations = [], []
        for name, stimulus, condition in self.scenarios:
            count = 0
            for check, row in zip(self.checks, final):
                events = self.events(stimulus, condition, row)
                if row['kind'] in ref.SKEWS:
                    found = ref.violations(row, events, END)
                    adj, dr, dd = row, 0, 0
                else:
                    found, adj, dr, dd = ref.delayed_violations(row, events, delays, END)
                self.equivalence(row, stimulus, found)
                count += len(found)
                assert not found or self.scale == 1, 'reports are written in ns'
                violations += [message(name, check, row, adj, v, dr, dd) for v in found]
            lines.append(f'{name} {ref.notifier_after("x", count)}')
        for name, signal in self.probes:
            lines += self.probe(name, signal, delays)
        return lines, violations, sorted(warnings.values()), delays

    def events(self, stimulus, condition, row):
        """The original events of a check after time 50 (the scenarios start
        at 100, so the changes at time 0 pair with nothing)."""
        out = []
        for role, signal in (('ref', row['ref']), ('data', row['data'])):
            if signal is None:
                continue
            value = '0'
            for time, new in sorted(stimulus.get(signal, [])):
                out.append((time * self.scale, role, value, new, value != new, condition))
                value = new
        return out

    def equivalence(self, row, stimulus, found):
        """Section 4: a check that adds constraints reports a data event
        exactly inside (-B, A) around the reference's rising edge."""
        if not ref.constraining(row) or ref.narrow(row):
            return
        b, a = ref.before_after(row)
        rises = [t for t, v in stimulus.get(row['ref'], []) if v == '1']
        datas = [t for t, _ in stimulus.get(row['data'], [])]
        if len(rises) != 1 or len(datas) != 1 or row['ref_enable'] or row['data_enable'] or \
                row['timestamp_enable'] or row['timecheck_enable']:
            return
        inside = -b < datas[0] - rises[0] < a
        assert bool(found) == inside, (row, stimulus, found)

    def probe(self, name, signal, delays):
        """The changes of an explicit delayed signal after time 50."""
        original = signal[1:]
        stimulus = dict((n, s) for n, s, _ in self.scenarios)[name]
        d = delays.get(original, 0)
        value, out = '0', []
        for time, new in sorted(stimulus.get(original, [])):
            if new != value:  # %0t of $realtime: in ticks of the precision
                out.append((time * self.scale + d, f'{name} {signal} {new} {time * self.scale + d}'))
            value = new
        return [text for _, text in sorted(out)]

    def case(self):
        source = self.source()  # sets the positions that expected() reads
        lines, violations, warnings, _ = self.expected()
        return {'name': 'neg_' + self.name, 'source': source, 'flags': list(self.flags),
                'expected_lines': lines, 'expected_violations': violations,
                'expected_warnings': warnings, 'scenarios': len(self.scenarios)}


def limit_name(kind, index):
    if kind == 'setuphold':
        return 'setup limit' if index == 0 else 'hold limit'
    if kind == 'recrem':
        return 'recovery limit' if index == 0 else 'removal limit'
    if kind == 'nochange':
        return 'start offset' if index == 0 else 'end offset'
    return 'limit'


def message(name, check, row, adjusted, violation, dr, dd):
    """A report in the original terms (proposal section 4)."""
    part, rt, dt, how = violation
    kind = row['kind']
    text = f'timing violation in top.u_{name}: ${kind}' + (f' {part}' if part else '')
    if kind == 'width':
        return (text + f', reference {check.ref_text} at {rt} ns, opposite edge at {dt} ns, '
                f'limit {adjusted["limits"][0]} ns [kirima-timing-violation]')
    if kind == 'period':
        return (text + f', reference {check.ref_text} at {rt} ns, next edge at {dt} ns, '
                f'limit {adjusted["limits"][0]} ns [kirima-timing-violation]')
    text += f', reference {check.ref_text} at {rt} ns, data {check.data_text} at {dt} ns'
    if kind == 'nochange':
        start, end = adjusted['limits']
        return (text + f', start {start - (dr - dd)} ns, end {end + (dr - dd)} ns '
                '[kirima-timing-violation]')
    assert how == 'pair', violation
    limit = ref.original_limit(row, adjusted, part, dr, dd)
    return text + f', limit {limit} ns [kirima-timing-violation]'


LIMITS = [(-4, 9), (9, -4), (3, 5), (0, 6), (6, 0), (-3, 5), (-3, 4), (-6, 3)]


def window_scenarios(signal='d'):
    return [(f'{"m" if d < 0 else "p"}{abs(d)}',
             {'r': [(100, '1'), (120, '0')], signal: [(100 + d, '1')]}, '1') for d in DELTAS]


def windows():
    for kind in ('setuphold', 'recrem'):
        for b, a in LIMITS:
            limits = (b, a) if kind == 'setuphold' else (a, b)
            for form in ('explicit', 'implicit'):
                delayed = ('dr', 'dd') if form == 'explicit' else None
                check = Check(kind, 'r', 'd', limits, delayed=delayed)
                probes = [('p0', 'dr'), ('p0', 'dd'), ('p5', 'dd')] if delayed else []
                yield Family(f'window_{kind}_{number(b)}_{number(a)}_{form}', [check], ['r', 'd'],
                             window_scenarios(), delayed=delayed or (), probes=probes)


def conditions():
    forms = {
        'ref': {'own_ref': True},
        'data': {'own_data': True},
        'stamp': {'stamp': 'c'},
        'check': {'check_': 'c'},
        'both': {'stamp': 'c', 'check_': 'c'},
    }
    for form, options in forms.items():
        scenarios = []
        for d in (0, 3, 4, 5, 6, 8, 9, 10):
            for value in '01':
                scenarios.append((f'p{d}_c{value}',
                                  {'r': [(100, '1'), (120, '0')], 'd': [(100 + d, '1')]}, value))
        check = Check('setuphold', 'r', 'd', (-4, 9), **options)
        yield Family(f'condition_{form}', [check], ['r', 'd'], scenarios)


def joined(name='joined', port='wire'):
    checks = [Check('setuphold', 'r', 'd', (-4, 8), delayed=('dr', 'dd')),
              Check('setuphold', 'r', 'd2', (8, -4), delayed=('dr', 'dd2')),
              Check('setuphold', 'r', 'd3', (-2, 5), delayed=('dr', 'dd3'))]
    scenarios = [(f'{"m" if d < 0 else "p"}{abs(d)}',
                  {'r': [(100, '1'), (120, '0')], 'd': [(100 + d, '1')],
                   'd2': [(100 + d, '1')], 'd3': [(100 + d, '1')]}, '1') for d in DELTAS]
    yield Family(name, checks, ['r', 'd', 'd2', 'd3'], scenarios, port=port,
                 delayed=('dr', 'dd', 'dd2', 'dd3'),
                 probes=[('p0', 'dr'), ('p0', 'dd'), ('p0', 'dd2'), ('p0', 'dd3')])


PORTS = {'logic': 'var logic', 'bit': 'var bit'}


def variables():
    """Ports that are variables: the model is that of a net, as the scenarios
    begin after every terminal has its first value."""
    for kind, port in PORTS.items():
        for check, limits in itertools.product(('setuphold', 'recrem'), ((-4, 9), (9, -4))):
            yield Family(f'{kind}_window_{check}_{number(limits[0])}',
                         [Check(check, 'r', 'd', limits, delayed=('dr', 'dd'))], ['r', 'd'],
                         window_scenarios(), delayed=('dr', 'dd'),
                         probes=[('p0', 'dr'), ('p0', 'dd'), ('p5', 'dd')], port=port)
        yield Family(f'{kind}_condition', [Check('setuphold', 'r', 'd', (-4, 9), stamp='c')],
                     ['r', 'd'], [(f'p{d}_c{value}', {'r': [(100, '1'), (120, '0')],
                                                       'd': [(100 + d, '1')]}, value)
                                  for d in (3, 5, 8, 10) for value in '01'], port=port)
        yield from joined(f'{kind}_joined', port)


def inconsistent():
    sets = {
        'tie': [(-4, 9), (9, -4)],
        'setup': [(-6, 9), (9, -4)],
        'hold': [(-4, 9), (9, -6)],
    }
    for name, pairs in sets.items():
        checks = [Check('setuphold', 'r', 'd', p) for p in pairs]
        checks.append(Check('setuphold', 'r2', 'd2', (-8, 12)))  # joined to no other
        scenarios = [(f'{"m" if d < 0 else "p"}{abs(d)}',
                      {'r': [(100, '1'), (120, '0')], 'd': [(100 + d, '1')],
                       'r2': [(100, '1'), (120, '0')], 'd2': [(100 + d, '1')]}, '1')
                     for d in DELTAS]
        yield Family(f'inconsistent_{name}', checks, ['r', 'd', 'r2', 'd2'], scenarios)


def others():
    checks = [Check('setuphold', 'r', 'd', (-4, 9)),
              Check('setup', 'r', 'd2', (3,)),
              Check('hold', 'r', 'd2', (3,)),
              Check('setuphold', 'r', 'd2', (2, 3)),
              Check('removal', 'r', 'd2', (3,)),
              Check('recovery', 'r', 'd2', (7,)),
              Check('width', 'r', None, (30,)),
              Check('period', 'r', None, (50,)),
              Check('nochange', 'r', 'd2', (1, 2)),
              Check('skew', 'r', 'd2', (3,))]
    scenarios = [(f'{"m" if d < 0 else "p"}{abs(d)}',
                  {'r': [(100, '1'), (120, '0'), (140, '1'), (160, '0')],
                   'd2': [(100 + d, '1')]}, '1') for d in DELTAS]
    yield Family('others', checks, ['r', 'd', 'd2'], scenarios)


FAMILIES = (windows, conditions, joined, variables, inconsistent, others)


def figure():
    """The delays of Figure 31-6 (31.9.1) at a precision of 10 ps."""
    checks = [Check('setuphold', 'CP', 'D', (-10, 20), delayed=('dCP', 'dD')),
              Check('setuphold', 'CP', 'TI', (20, -10), delayed=('dCP', 'dTI')),
              Check('setuphold', 'CP', 'TE', (-4, 8), delayed=('dCP', 'dTE'))]
    stimulus = {'CP': [(100, '1')], 'D': [(100, '1')], 'TI': [(100, '1')], 'TE': [(100, '1')]}
    family = Family('figure_31_6', checks, ['CP', 'D', 'TI', 'TE'], [('a', stimulus, '1')],
                    delayed=('dCP', 'dD', 'dTI', 'dTE'),
                    probes=[('a', s) for s in ('dCP', 'dD', 'dTI', 'dTE')],
                    timescale='1ns/10ps')
    case = family.case()
    # The values the standard gives: dCP 10.01, dD 0, dTI 20.02 and dTE
    # 2.02 ns, in units of 10 ps; no violation, so the notifier stays x.
    assert sorted(case['expected_lines']) == sorted(
        ['a x', 'a dCP 1 11001', 'a dD 1 10000', 'a dTI 1 12002', 'a dTE 1 10202']), \
        case['expected_lines']
    return case


def separate():
    yield figure()
    # 31.9.1: an output that the model computes from the delayed signals
    # changes later than its path delay; the functional arrival of M1
    # publishes it then. D changes 2 ns after CLK, before the window
    # (7, 10), so the flop latches the new value.
    later = ('`timescale 1ns/1ps\n'
             'module flop(input CLK, D, output Q);\n'
             '  wire dCLK, dD; reg q; reg n;\n'
             '  always @(posedge dCLK) q <= dD;\n'
             '  buf (Q, q);\n'
             '  specify\n'
             '    (CLK => Q) = 2;\n'
             '    $setuphold(posedge CLK, D, -7, 10, n, , , dCLK, dD);\n'
             '  endspecify\n'
             'endmodule\n'
             'module top; reg CLK = 0, D = 0; wire Q; flop f(CLK, D, Q);\n'
             '  initial begin #50 D = 1; #50 CLK = 1; #2 D = 0; #50 $finish; end\n'
             '  always @(Q) if ($realtime > 10) $display("Q %b at %0t", Q, $realtime);\n'
             'endmodule\n')
    yield {'name': 'neg_output_later', 'source': later, 'flags': ON,
           'expected_stdout': 'Q 0 at 107001\n', 'expected_violations': [],
           'expected_warnings': []}
    yield {'name': 'neg_output_later_off', 'source': later, 'flags': [],
           'expected_stdout': 'Q 1 at 102000\n',
           'expected_violations': [
               'timing violation in top.f: $setuphold hold, reference posedge CLK at 100 ns, '
               'data D at 102 ns, limit 10 ns [kirima-timing-violation]'],
           'expected_warnings': [
               'neg_output_later_off.sv:8:32: warning: negative limit of $setuphold used as 0; '
               '--negative-timing-checks=on uses it ' + WARNING]}
    # Transport (O14): a pulse narrower than the delay passes, delayed.
    transport = ('`timescale 1ns/1ns\n'
                 'module m(input r, d);\n'
                 '  wire dr, dd; reg n;\n'
                 '  specify $setuphold(posedge r, d, -4, 9, n, , , dr, dd); endspecify\n'
                 'endmodule\n'
                 'module top; reg r = 0, d = 0; m u(r, d);\n'
                 '  initial begin #100 r = 1; #2 r = 0; #1 r = 1; #1 r = 0; end\n'
                 '  always @(u.dr) if ($time > 50) $display("dr %b %0t", u.dr, $time);\n'
                 'endmodule\n')
    yield {'name': 'neg_transport', 'source': transport, 'flags': ON,
           'expected_stdout': 'dr 1 105\ndr 0 107\ndr 1 108\ndr 0 109\n',
           'expected_violations': [], 'expected_warnings': []}
    # Vector terminals: each bit has its delay; a check's limit is the
    # smallest among its pairs of bits, and its data delay the smallest
    # of its bits (O14). V[1:0] has 1 and V[3] 0, so V has 0 and 1:
    # setup 2 + 6 - 1 = 7 and hold 1 - 6 + 0 = -5, which becomes 0.
    vector = ('`timescale 1ns/1ns\n'
              'module m(input CP, input [3:0] V);\n'
              '  wire [3:0] dV; reg n;\n'
              '  specify\n'
              '    $setuphold(posedge CP, V[1:0], -3, 6, n, , , , dV[1:0]);\n'
              '    $setuphold(posedge CP, V[3], -5, 8, n);\n'
              '    $setuphold(posedge CP, V, 2, 1, n);\n'
              '  endspecify\n'
              'endmodule\n'
              'module top; reg CP = 0; reg [3:0] V = 0; m u(CP, V);\n'
              "  initial begin #100 CP = 1; #4 V[1:0] = 2'b11; #3 V[3] = 1; #10 CP = 0; end\n"
              '  always @(u.dV) if ($time > 50) $display("dV %b %0t", u.dV, $time);\n'
              'endmodule\n')
    # CP rises at 100 (delayed 106). V[1:0] at 104 is inside (3, 6): in
    # delayed time 105, before 106, so the setup part reports it with the
    # limit as written. V[3] at 107 is inside (5, 8): the hold part, at
    # 107 after 106, with the limit as written. The vector check (2, 1) on
    # V sees V[1:0] at 105 (setup, 106 - 105 < 7, data time 105 - 0) and
    # V[3] at 107 (hold, limit 0 after the shift: no report).
    yield {'name': 'neg_vector', 'source': vector, 'flags': ON,
           'expected_stdout': 'dV zz11 105\n',
           'expected_violations': [
               'timing violation in top.u: ' + text + ' [kirima-timing-violation]' for text in (
                   '$setuphold setup, reference posedge CP at 100 ns, data V[1:0] at 104 ns, '
                   'limit -3 ns',
                   '$setuphold hold, reference posedge CP at 100 ns, data V[3] at 107 ns, '
                   'limit 8 ns',
                   '$setuphold setup, reference posedge CP at 100 ns, data V at 105 ns, '
                   'limit 1 ns')],
           'expected_warnings': [
               'neg_vector.sv:7:34: warning: the delayed signals make the hold limit of '
               '$setuphold 0 or less; used as 0 ' + WARNING]}
    # With the checks off the delayed signals are copies, whatever the
    # option says (31.9.4): no delays, no warnings, no reports.
    off = transport.replace('$time > 50', '$time > 50 && $time < 103')
    yield {'name': 'neg_checks_off', 'source': off,
           'flags': ['--timing-checks=off', '--negative-timing-checks=on'],
           'expected_stdout': 'dr 1 100\ndr 0 102\n', 'expected_violations': [],
           'expected_warnings': []}
    yield {'name': 'neg_bad_value', 'source': transport, 'flags': ['--negative-timing-checks=yes'],
           'expected_exit': 2,
           'stderr_lines': ['kirimasim: error: --negative-timing-checks=yes needs on or off']}


# Positive limits that the source of an annotated family writes in place of
# a $setuphold's or $recrem's negative ones: they make no delays.
PLACEHOLDERS = {'setuphold': (3, 5), 'recrem': (5, 3)}


def annotatable(check):
    return check.kind in PLACEHOLDERS and min(check.limits) < 0


def placeholder(check):
    if not annotatable(check):
        return check
    made = copy.copy(check)
    old = ', '.join(str(x) for x in check.limits) + ', notifier'
    new = ', '.join(str(x) for x in PLACEHOLDERS[check.kind]) + ', notifier'
    assert made.call.count(old) == 1, made.call
    made.call = made.call.replace(old, new)
    made.limits = PLACEHOLDERS[check.kind]
    return made


def sdf_items(checks, every=False):
    """A TIMINGCHECK item for each $setuphold and $recrem with negative
    limits, or with `every` for each of them, with its limits (Table 32-2:
    SETUPHOLD names the data event first, RECREM the reference; both take
    the limits in the order of the task's arguments)."""
    items = []
    for check in checks:
        if check.kind not in PLACEHOLDERS or not (every or annotatable(check)):
            continue
        reference, data = f'({check.ref_text})', check.data_signal
        ports = f'{data} {reference}' if check.kind == 'setuphold' else f'{reference} {data}'
        values = ' '.join(f'({x})' for x in check.limits)
        items.append(f'   ({check.kind.upper()} {ports} {values})')
    return items


def sdf_file(celltype, items):
    return ('(DELAYFILE\n (SDFVERSION "3.0")\n (CELL\n  (CELLTYPE "' + celltype + '")\n'
            '  (INSTANCE *)\n  (TIMINGCHECK\n' + '\n'.join(items) + '\n  )\n )\n)\n')


def annotate_at(source, time):
    """The top of a family's source with $sdf_annotate("t.sdf") at `time`."""
    assert source.endswith('endmodule\n')
    call = '$sdf_annotate("t.sdf");' if time == 0 else f'#{time} $sdf_annotate("t.sdf");'
    return source[:-len('endmodule\n')] + f'  initial {call}\nendmodule\n'


def annotated(family):
    """P6 M6 step 2b: `family` with the limits of PLACEHOLDERS in its source
    and its own limits annotated at time 0. The kernel solves O14 again for
    each instance, so the run is the family's; each instance warns of each
    limit it uses as 0, at the limit's position in the source, with its
    name and the time (UNSPECIFIED_BEHAVIOR O14), and the warnings are not
    joined across instances as those of the start of the run are."""
    shown = Family('sdf_' + family.name, [placeholder(c) for c in family.checks],
                   family.signals, family.scenarios, delayed=family.delayed,
                   probes=family.probes, flags=family.flags, timescale=family.timescale)
    source = annotate_at(shown.source(), 0)
    family.source()  # sets the positions that expected() reads
    lines, violations, _, _ = family.expected()
    dicts = [{**c.dict, 'limits': tuple(x * family.scale for x in c.dict['limits'])}
             for c in family.checks]
    delays, final, inconsistent = ref.negative_delays(dicts)
    found = [(index, k, False) for index, k in inconsistent]
    for index, check in enumerate(final):
        found += [(index, k, True) for k in ref.on_delayed(check, delays)[3]]
    file = f'neg_{shown.name}.sv'
    warnings = []
    for name, _, _ in family.scenarios:
        for index, k, shifted in found:
            line, column = shown.column(index, 2 + k)
            what = limit_name(final[index]['kind'], k)
            task = '$' + final[index]['kind']
            text = (f'the delayed signals make the {what} of {task} 0 or less; used as 0'
                    if shifted else
                    'negative limits of the timing checks of this instance have no delays '
                    f'that meet them; {what} of {task} used as 0')
            warnings.append(f'{file}:{line}:{column}: warning: {text} {WARNING} '
                            f'[top.u_{name} @ 0ns]')
    return {'name': 'neg_' + shown.name, 'source': source, 'flags': list(family.flags),
            'files': {'t.sdf': sdf_file(f'cell_{shown.name}', sdf_items(family.checks))},
            'expected_lines': lines, 'expected_violations': violations,
            'expected_warnings': sorted(warnings), 'scenarios': len(family.scenarios)}


def annotated_families():
    """The families whose checks with negative limits an SDF item each can
    name: one item names every check with its ports (Table 32-2), so the
    inconsistent families, whose two checks share theirs, are left out."""
    for family in windows():
        # The explicit delayed signals, whose probes show the delays.
        if family.delayed and any(annotatable(c) for c in family.checks):
            yield family
    yield from joined()
    yield from others()


def changed_delays():
    """P6 M6 step 2b: an annotation at 500 changes the delay of r from 0 to
    5, or from 5 to 0. A change of r after it is delayed by the new delay;
    the changes already scheduled keep their times (SCHEDULER_SPEC P6 M6),
    and a delayed signal whose delay leaves 0 starts from its original's
    value. The probes show dr after 50."""
    stimulus = {'r': [(100, '1'), (120, '0'), (496, '1'), (498, '0'), (600, '1'), (620, '0')]}
    for port, (name, written, annotated_limits, expected) in itertools.product((None, *PORTS), (
            # 0 to 5: before the write, dr follows r, also r's pulse from 496
            # to 498; after it, r's changes show 5 later.
            ('rise', (3, 5), (-4, 9), ['a dr 1 100', 'a dr 0 120', 'a dr 1 496', 'a dr 0 498',
                                        'a dr 1 605', 'a dr 0 625']),
            # 5 to 0: the pulse scheduled before the write shows at 501 and
            # 503; after it, r's changes show at once.
            ('fall', (-4, 9), (3, 5), ['a dr 1 105', 'a dr 0 125', 'a dr 1 501', 'a dr 0 503',
                                       'a dr 1 600', 'a dr 0 620']))):
        name += f'_{port}' if port else ''
        check = Check('setuphold', 'r', 'd', written, delayed=('dr', 'dd'))
        family = Family('sdf_changed_' + name, [check], ['r', 'd'], [('a', stimulus, '1')],
                        delayed=('dr', 'dd'), probes=[('a', 'dr')], port=PORTS.get(port, 'wire'))
        source = annotate_at(family.source(), 500)
        target = Check('setuphold', 'r', 'd', annotated_limits)
        yield {'name': 'neg_' + family.name, 'source': source, 'flags': list(ON),
               'files': {'t.sdf': sdf_file(f'cell_{family.name}', sdf_items([target], every=True))},
               'expected_lines': ['a x'] + expected, 'expected_violations': [],
               'expected_warnings': []}


def unsolvable():
    """P6 M6 step 2b: an annotation whose solve passes the largest time. The
    RECREM item gives d(r) = 2001, which moves the setup limit of the SETUP
    item past it, so neither is annotated: the warning is at the file's
    last item for the instance, and the checks keep the limits of the
    source, under which d at 50 and r at 100 violate nothing. A second file
    at 150 writes the RECREM item alone, which the limits of the source
    then allow. The contrast annotates a setup limit of 60 ns, which they
    violate. With the same limits in the source, the solve at the start of
    the run fails: a run-time error at the check."""
    source = ('`timescale 1ns/1ns\nmodule cn(input r, d); reg n;\n  specify\n'
              '    $recrem(posedge r, d, 3, 5, n);\n    $setup(d, posedge r, 1);\n'
              '  endspecify\nendmodule\nmodule top; reg r = 0, d = 0; cn u(r, d);\n'
              '  initial begin\n    $sdf_annotate("t.sdf");\n    #50 d = 1;\n    #50 r = 1;\n'
              '    #10 $display("done");\n    #40 $sdf_annotate("t2.sdf");\n  end\nendmodule\n')
    items = ['   (RECREM (posedge r) d (2010) (-2000))']
    for name, setup, violations, stderr in (
            ('neg_sdf_unsolvable', '9223372036854774784', [],
             ["t.sdf:8:4: warning: top.u: timing-check limit past the largest time after its "
              "delays; the instance's timing checks are not annotated [top @ 0ns]"]),
            ('neg_sdf_solvable', '60',
             ['timing violation in top.u: $setup, reference posedge r at 100 ns, data d at '
              '50 ns, limit 60 ns [kirima-timing-violation]'], [])):
        files = {'t.sdf': sdf_file('cn', items + [f'   (SETUP d (posedge r) ({setup}))']),
                 't2.sdf': sdf_file('cn', items)}
        yield {'name': name, 'source': source, 'flags': list(ON), 'files': files,
               'expected_stdout': 'done\n', 'expected_violations': violations,
               'expected_warnings': [], 'stderr_lines': stderr,
               'stderr_absent': [r't2\.sdf']}
    at_start = ('`timescale 1ns/1ns\nmodule cn(input r, d); reg n;\n  specify\n'
                '    $recrem(posedge r, d, 2010, -2000, n);\n'
                "    $setup(d, posedge r, 64'd9223372036854774784);\n"
                '  endspecify\nendmodule\nmodule top; reg r = 0, d = 0; cn u(r, d);\n'
                '  initial begin #50 d = 1; #50 r = 1; #10 $display("done"); end\nendmodule\n')
    yield {'name': 'neg_past_largest_at_start', 'source': at_start, 'flags': list(ON),
           'expected_exit': 2, 'expected_stdout': '',
           'stderr_lines': ['neg_past_largest_at_start.sv:5: error: unsupported: timing-check '
                            'limit past the largest time after its delays [top.u @ 0ns]']}


CONNECTIONS = ('net', 'const_net', 'variable', 'constant', 'net_bit', 'variable_bit',
               'parent', 'shared')
ROLES = ('reference', 'data', 'both')


def connections():
    """#234: each kind of connection of a terminal's port, one design per
    kind with a cell per check and role. The negative limit is the one the
    reference solver delays the role's terminal for; the other terminal is
    connected to a variable. r rises at 10 and d at 30; the delayed signals
    are shown at 11, 14, 31 and 34, away from every change."""
    # Limits that delay the reference, or the data, by the solver.
    limits = {}
    for kind in ('setuphold', 'recrem'):
        for pair in ((-2, 6), (6, -2)):
            delays = ref.negative_delays([Check(kind, 'r', 'd', pair).dict])[0]
            (which,) = delays
            limits[kind, which] = (pair, delays[which])
    for connection, kind_of_port in [*((c, None) for c in CONNECTIONS),
                                     *itertools.product(CONNECTIONS, PORTS)]:
        port = PORTS.get(kind_of_port, 'wire')
        cells, instances, lines = [], [], []
        # The sources the stimulus writes, and the wires of the top.
        declarations = ['  bit r_r, d_r;']
        if connection in ('net', 'parent', 'shared'):
            declarations.append('  wire r = r_r, d = d_r;')
        if connection == 'const_net':
            declarations.append("  wire r = 1'b0, d = 1'b0;")
        if connection == 'net_bit':
            declarations.append("  wire [1:0] r_v = {1'b0, r_r}, d_v = {1'b0, d_r};")
        if connection == 'variable_bit':
            declarations.append('  bit [1:0] r_b, d_b;')
        spelled = {'net': '{s}', 'const_net': '{s}', 'variable': '{s}_r',
                   'constant': "1'b0", 'net_bit': '{s}_v[0]', 'variable_bit': '{s}_b[0]',
                   'parent': '{s}', 'shared': '{s}'}[connection]
        moves = connection not in ('const_net', 'constant')
        for kind in ('setuphold', 'recrem'):
            for role in ROLES:
                pair, delay = limits[kind, 'r' if role in ('reference', 'both') else 'd']
                cell = f'c_{kind}_{role}'
                cells.append(f'module {cell}(input {port} r, d);\n  wire dr, dd;\n  specify\n'
                             f'    ${kind}(posedge r, posedge d, {pair[0]}, {pair[1]}, , , , '
                             f'dr, dd);\n  endspecify\nendmodule\n')
                ports = []
                for s in ('r', 'd'):
                    mine = role == 'both' or (role == 'reference') == (s == 'r')
                    ports.append(spelled.format(s=s) if mine else f'{s}_r')
                names = [f'i_{kind}_{role}']
                if connection == 'parent':
                    cells.append(f'module p_{kind}_{role}(input wire r, d);\n'
                                 f'  {cell} u(r, d);\nendmodule\n')
                    instances.append(f'  p_{kind}_{role} {names[0]}({", ".join(ports)});')
                    names = [names[0] + '.u']
                else:
                    instances.append(f'  {cell} {names[0]}({", ".join(ports)});')
                if connection == 'shared':
                    names.append(f'j_{kind}_{role}')
                    instances.append(f'  {cell} {names[1]}({", ".join(ports)});')
                for name in names:
                    toggles = {}
                    for s in ('r', 'd'):
                        mine = role == 'both' or (role == 'reference') == (s == 'r')
                        toggles[s] = moves or not mine
                    lines.append((name, toggles, 'r' if role in ('reference', 'both') else 'd',
                                  delay))
        shows = ''.join(f'    $display("%0t {name} %b %b", $time, {name}.dr, {name}.dd);\n'
                        for name, *_ in lines)
        writes = {'r': ['r_r = 1;'], 'd': ['d_r = 1;']}
        if connection == 'variable_bit':
            writes = {'r': ['r_r = 1;', 'r_b[0] = 1;'], 'd': ['d_r = 1;', 'd_b[0] = 1;']}
        source = ('`timescale 1ns/1ns\n' + ''.join(cells) + 'module top;\n' +
                  '\n'.join(declarations) + '\n' + '\n'.join(instances) + '\n' +
                  '  task show;\n' + shows + '  endtask\n' +
                  f'  initial begin #10 {" ".join(writes["r"])} #20 {" ".join(writes["d"])} end\n'
                  '  initial begin #11 show; #3 show; #17 show; #3 show; end\nendmodule\n')
        expected = []
        for at in (11, 14, 31, 34):
            for name, toggles, delayed, delay in lines:
                bits = []
                for s, rise in (('r', 10), ('d', 30)):
                    shift = delay if s == delayed else 0
                    bits.append('1' if toggles[s] and at >= rise + shift else '0')
                expected.append(f'{at} {name} {bits[0]} {bits[1]}')
        name = f'neg_connection_{connection}' + (f'_to_{kind_of_port}' if kind_of_port else '')
        yield {'name': name, 'source': source, 'flags': list(ON),
               'expected_stdout': '\n'.join(expected) + '\n', 'expected_violations': [],
               'expected_warnings': []}


def path_waits():
    """31.9.1 (#235): an output changes no earlier than the delayed signal
    of a path's source. For each case, three cells whose paths from CLK
    take 6, (6, 9) and 8 ns, against the delay of CLK that the reference
    gives for $setuphold(posedge CLK, D, -7, 13) at 100 ps: 7.1 ns."""
    limits = (-7, 13)
    scale = 10
    delays, _, _ = ref.negative_delays([{'kind': 'setuphold', 'ref': 'CLK', 'data': 'D',
                                         'limits': (limits[0] * scale, limits[1] * scale)}])
    paths = {'a': (6, 6), 'b': (6, 9), 'c': (8, 8)}
    # CLK and EN start at 0; CLK rises at 20 and falls at 50; EN rises at
    # 80 (full paths only).
    stimulus = '#20 clk = 1; #30 clk = 0; #30 en = 1; #30 $finish;'
    # function: what Q reads; explicit: the check names dCLK and dD.
    functions = {'undelayed': ('CLK', True), 'delayed': ('dCLK', True),
                 'implicit': ('CLK', False)}
    for (function, (reads, explicit)), connection, on in [
            *[(f, c, True) for f in functions.items() for c in ('parallel', 'full')],
            (('undelayed', functions['undelayed']), 'parallel', False)]:
        line = delays.get('CLK', 0) if on else 0
        name = f'neg_path_waits_{function}_{connection}' + ('' if on else '_off')
        lines = ['`timescale 1ns/100ps']
        expected, warnings = [], []
        for cell, (rise, fall) in paths.items():
            delay = str(rise) if rise == fall else f'({rise}, {fall})'
            path = '(CLK => Q)' if connection == 'parallel' else '(CLK, EN *> Q)'
            value = reads if connection == 'parallel' else f'{reads} ^ EN'
            check = f'$setuphold(posedge CLK, D, {limits[0]}, {limits[1]}' + (
                ', , , , dCLK, dD);' if explicit else ');')
            lines += [f'module cell_{cell}(input wire CLK, D, EN, output wire Q);',
                      '  wire dCLK, dD;' if explicit else '  wire unused;',
                      f'  assign Q = {value};', '  specify', f'    {path} = {delay};',
                      f'    {check}']
            if not on:
                column = lines[-1].index(str(limits[0])) + 1
                warnings.append(f'{name}.sv:{len(lines)}:{column}: warning: negative limit of '
                                '$setuphold used as 0; --negative-timing-checks=on uses it '
                                + WARNING)
            lines += ['  endspecify', 'endmodule']
            # In ticks of 100 ps: a change of CLK moves Q after the longer
            # of the path delay and CLK's delay; one of EN after the path
            # delay, as EN has no delay line.
            # At 0, Q leaves x through the path of the smallest delay, as
            # every source starts then (30.5, O15), and no earlier than a
            # delayed signal it reads.
            first = max(fall * scale, line)
            if connection == 'full':
                first = min(first, fall * scale)
            if reads == 'dCLK':
                first = max(first, line)
            expected += [f'{cell} 0 {first}', f'{cell} 1 {200 + max(rise * scale, line)}',
                         f'{cell} 0 {500 + max(fall * scale, line)}']
            if connection == 'full':
                expected.append(f'{cell} 1 {800 + rise * scale}')
        lines += ['module top;', '  reg clk = 0, d = 0, en = 0;', '  wire qa, qb, qc;']
        lines += [f'  cell_{c} {c}(clk, d, en, q{c});' for c in paths]
        lines += [f'  always @(q{c}) $display("{c} %b %0t", q{c}, $realtime);' for c in paths]
        lines += [f'  initial begin {stimulus} end', 'endmodule']
        yield {'name': name, 'source': '\n'.join(lines) + '\n', 'flags': list(ON) if on else [],
               'expected_lines': expected, 'expected_violations': [],
               'expected_warnings': warnings}
    # A vector source whose bits have different delays: each bit of the
    # parallel path waits for its own.
    bits = [('C[0]', -7), ('C[1]', -9)]
    delays, _, _ = ref.negative_delays([{'kind': 'setuphold', 'ref': bit, 'data': 'D',
                                         'limits': (setup * scale, limits[1] * scale)}
                                        for bit, setup in bits])
    lines = ['`timescale 1ns/100ps',
             'module vector_cell(input wire [1:0] C, input wire D, output wire [1:0] Q);',
             '  assign Q = C;', '  specify', '    (C => Q) = 6;']
    lines += [f'    $setuphold(posedge {bit}, D, {setup}, {limits[1]});' for bit, setup in bits]
    lines += ['  endspecify', 'endmodule', 'module top;', "  reg [1:0] c = 0; reg d = 0;",
              '  wire [1:0] q;', '  vector_cell u(c, d, q);']
    lines += [f'  always @(q[{b}]) $display("{b} %b %0t", q[{b}], $realtime);' for b in (0, 1)]
    lines += ["  initial begin #20 c = 2'b11; #30 c = 2'b00; #30 $finish; end", 'endmodule']
    expected = []
    for b, (bit, _) in enumerate(bits):
        line = delays.get(bit, 0)
        expected += [f'{b} 0 {max(60, line)}', f'{b} 1 {200 + max(60, line)}',
                     f'{b} 0 {500 + max(60, line)}']
    yield {'name': 'neg_path_waits_vector', 'source': '\n'.join(lines) + '\n', 'flags': list(ON),
           'expected_lines': expected, 'expected_violations': [], 'expected_warnings': []}


def cases():
    for make in FAMILIES:
        for family in make():
            yield family.case()
    yield from separate()
    for family in annotated_families():
        yield annotated(family)
    yield from changed_delays()
    yield from unsolvable()
    yield from connections()
    yield from path_waits()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    manifest = list(cases())
    for case in manifest:
        (args.output / (case['name'] + '.sv')).write_text(case['source'])
        for name, text in case.get('files', {}).items():
            (args.output / (case['name'] + '.' + name)).write_text(text)
    (args.output / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    print(f'negative timing checks: exported {len(manifest)} cases, '
          f'{sum(c.get("scenarios", 1) for c in manifest)} scenarios')


if __name__ == '__main__':
    main()
