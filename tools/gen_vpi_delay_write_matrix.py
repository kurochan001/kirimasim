#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The matrix of P6 M7 steps 3 and 4 (VPI_SPEC.md, "Module paths, timing
checks and their delays"; proposal section 4): vpi_put_delays on module paths
and timing checks.

- Read back: each of the five counts x both time types x with and without
  pulse limits, written at the start of simulation in two timescales, under
  the default limits, percentages (--pulse-reject, --pulse-error) and
  PATHPULSE$; then the delays alone written again, which keeps the limits.
- The run: a path of one bit and a full path of two sources (two rows),
  whose delays and limits are written three times during the run, under
  each kind of limit; then the input walks once through each of the twelve
  transitions. The published changes come from
  tools/module_path_reference.py, whose run() takes the writes; a
  transition already scheduled keeps its time. Each case must tell limits
  kept as ticks from percentages of the new delays.
- Errors: each form that fails, which changes nothing; a write at the end of
  compilation, in the read-only part of a time, and to a path with nothing
  to delay.
- Checks: each of the twelve, its limits written during the run so that a
  pair spans a write, and one written at the end of compilation; the
  violations come from tools/timing_check_reference.py, whose violations()
  takes the writes, and the generator checks that the writes change them.
  Then scaled reals and their rounding, each form that fails on a check,
  a negative start offset of $nochange, and, with
  --negative-timing-checks=on, writes to checks whose delayed signals O14
  solved, which the kernel solves again (P6 M6 step 2b), beside one on
  other signals.

The expected lines come from the reference and from the rules of the
proposal written here: the values spread to the twelve transitions as a
declaration with that many values spreads them (table()), the limits given
spread the same way, and without them each transition keeps its limits as
ticks. It shares no code with kirimasim. tests/probes/vpi/delay_writes.c is
the library; tests/cli/run_vpi_delay_write_tests.py runs the cases."""

import argparse
import json
import math
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import module_path_reference as reference  # noqa: E402
import timing_check_reference as checks  # noqa: E402
import gen_timing_check_eval_matrix as evaluation  # noqa: E402

COUNTS = (1, 2, 3, 6, 12)
GLOBAL = -12  # the top's precision, 1ps
TIMESCALES = {'ns_10ps': (-9, -11), 'ps100_1ps': (-10, -12)}
TEXT = {-9: '1ns', -10: '100ps', -11: '10ps', -12: '1ps'}
COMBOS = [(count, kind, pulse) for count in COUNTS for kind in ('sim', 'scaled')
          for pulse in (0, 1)]


def steps_text(steps, scale):
    unit, precision = scale
    return f'{steps * 10.0 ** (precision - unit):.6g}'


def ticks(steps, scale):
    return steps * 10 ** (scale[1] - GLOBAL)


def table(values):
    return [reference.table(values)[t] for t in reference.ORDER]


def kept_limits(declared, pulse, scale, index):
    """The limits in ticks of each transition of a path declared with
    `declared` ticks (rise, fall), before any write."""
    delays = table(declared)
    if pulse == 'default':
        return [(d, d) for d in delays]
    if pulse == 'percent':
        return [(math.ceil(30 * d / 100), math.ceil(70 * d / 100)) for d in delays]
    if index == 0:
        return [(ticks(3, scale), ticks(11, scale))] * 12
    return [(ticks(5, scale), ticks(9, scale))] * 12


def value_text(value, kind, scale):
    """A value in ticks as a write gives it: ticks, or a real in the unit of
    the cell, which rounds back to those ticks."""
    if kind == 'sim':
        return str(value)
    return repr(value * 10.0 ** (GLOBAL - scale[0]))


def read_line(time, line, delays, limits):
    return f'read {time} {line}: ' + ' '.join(f'{d},{r},{e}'
                                              for d, (r, e) in zip(delays, limits))


def round_trip(name, scale, pulse):
    """Twenty paths, each written once at the start with its count, time type
    and limits, then with one delay alone at time 5."""
    n = len(COMBOS)
    inputs = ', '.join(f'a{i}' for i in range(n))
    outputs = ', '.join(f'q{i}' for i in range(n))
    head = ['`timescale 1ns/1ps', 'module top;', f'  reg {inputs};', f'  wire {outputs};',
            '  leaf u(.*);', 'endmodule']
    cell = [f'`timescale {TEXT[scale[0]]}/{TEXT[scale[1]]}',
            f'module leaf(input {inputs}, output {outputs});']
    cell += [f'  assign q{i} = a{i};' for i in range(n)]
    cell.append('  specify')
    if pulse == 'pathpulse':
        # The module's limits, and the limits of the first path.
        cell.append(f'    specparam PATHPULSE$ = ({steps_text(5, scale)}, {steps_text(9, scale)});')
        cell.append(f'    specparam PATHPULSE$a0$q0 = ({steps_text(3, scale)}, '
                    f'{steps_text(11, scale)});')
    lines = {}
    for i in range(n):
        cell.append(f'    (a{i} => q{i}) = ({steps_text(30 + i, scale)}, '
                    f'{steps_text(50 + i, scale)});')
        lines[i] = len(head) + len(cell)
    cell += ['  endspecify', 'endmodule']
    script, expected = [], []
    later_script, later = [], []
    for i, (count, kind, with_limits) in enumerate(COMBOS):
        line = lines[i]
        declared = [ticks(30 + i, scale), ticks(50 + i, scale)]
        delays = [ticks(7 * k + 11, scale) + i for k in range(count)]
        rejects = [d // 3 for d in delays]
        errors = [d // 2 for d in delays]
        given = []
        for k in range(count):
            given.append(delays[k])
            if with_limits:
                given += [rejects[k], errors[k]]
        script.append(f'write 0 {line} {kind} {with_limits} {count} ' +
                      ' '.join(value_text(v, kind, scale) for v in given))
        script.append(f'read 0 {line}')
        if with_limits:
            limits = list(zip(table(rejects), table(errors)))
        else:
            limits = kept_limits(declared, pulse, scale, i)
        expected.append(f'write 0 {line}: ok')
        expected.append(read_line(0, line, table(delays), limits))
        # The delays alone: the limits stay as they are.
        again = 1000 + i
        later_script.append(f'write 5 {line} sim 0 1 {again}')
        later_script.append(f'read 5 {line}')
        later.append(f'write 5 {line}: ok')
        later.append(read_line(5, line, [again] * 12, limits))
    head_options = ['--pulse-reject=30', '--pulse-error=70'] if pulse == 'percent' else []
    return (name, '\n'.join(head + cell) + '\n', script + later_script, expected + later,
            head_options)


# The run: a 1ns/1ns design, so that ticks and $time agree.
def pulses(start, widths, gap=40):
    """High then low pulses of each width, from `start`."""
    out, t = [], start
    for w in widths:
        out += [(t, 'a', '1'), (t + w, 'a', '0')]
        t += gap
    for w in widths:
        out += [(t, 'a', '0'), (t + w, 'a', '1')]
        t += gap
    out.append((t, 'a', '0'))
    return out, t + gap


# A walk of the input through each of the twelve transitions once, in the
# order 0z, z1, 1z, z0, 0x, x1, 1x, xz, zx, x0, 01, 10.
WALK = 'z1z0x1xzx010'


def walk(start, gap=40):
    return [(start + k * gap, 'a', v) for k, v in enumerate(WALK)], start + len(WALK) * gap


def through(v):
    """assign y = a: z passes as z."""
    return v['a']


def either(v):
    """assign y = a ^ b."""
    if v['a'] in 'xz' or v['b'] in 'xz':
        return 'x'
    return str(int(v['a']) ^ int(v['b']))


def run_lines(initial, changes, function, paths, writes, percent, label='y'):
    out = reference.run(initial, changes, function, paths, percent=percent, writes=writes)
    lines, now = [], 'x'
    for time, value in out:
        value = reference.logic(value)
        if value != now:
            lines.append(f'{label} {time} {value}')
        now = value
    return lines


def path_dict(source, delays, limits=None):
    path = {'source': source, 'edge': 'any', 'delays': reference.table(delays)}
    if limits is not None:
        path['pulse'] = limits
    return path


def as_transitions(limits):
    return dict(zip(reference.ORDER, limits))


def run_case(name, kind, pulse):
    """A cell with one path (buffer) or one full path of two sources (full),
    rise 6 and fall 10, written at 300 and at 700."""
    if kind == 'buffer':
        ports, function, sources = 'input a, output y', 'assign y = a;', ['a']
        decl, stimulus_sources = '(a => y) = (6, 10);', ['a']
    else:
        ports, function, sources = 'input a, b, output y', 'assign y = a ^ b;', ['a', 'b']
        decl, stimulus_sources = '(a, b *> y) = (6, 10);', ['a', 'b']
    specify = ''
    if pulse == 'pathpulse':
        specify = 'specparam PATHPULSE$ = (2, 5); '
    cell = ['`timescale 1ns/1ns', f'module leaf({ports});', f'  {function}',
            f'  specify {specify}{decl} endspecify', 'endmodule']
    widths = (1, 2, 3, 5, 7, 9, 11, 13, 15, 17)
    first, t = pulses(40, widths)
    second, t = pulses(t + 40, widths)
    third, t = pulses(t + 40, widths)
    fourth, t = pulses(t + 40, widths)
    steps, t = walk(t + 40)
    changes = first + second + third + fourth + steps
    if kind == 'full':
        # b flips between the windows, so that both rows give delays.
        changes += [(second[0][0] - 25, 'b', '1'), (third[0][0] - 25, 'b', '0'),
                    (fourth[0][0] - 25, 'b', '1')]
    end = t + 40
    w1, w2, w3 = second[0][0] - 10, third[0][0] - 10, fourth[0][0] - 10
    percent = (30, 70) if pulse == 'percent' else (100, 100)
    declared = [6, 10]
    if pulse == 'pathpulse':
        old = [(2, 5)] * 12
    else:
        old = [(math.ceil(percent[0] * d / 100), math.ceil(percent[1] * d / 100))
               for d in table(declared)]
    # At w1 the delays alone (rise 4, fall 16): the limits stay as ticks.
    # At w2 rise 6 and fall 4 with their limits (1, 2) and (1, 3). At w3
    # twelve delays alone, which keep the limits of w2. No delay equals a
    # pulse width, so that no change meets a deadline.
    new1, new2 = [4, 16], [6, 4]
    new3 = [8, 6, 10, 12, 14, 16, 4, 18, 20, 22, 24, 26]
    limits2 = list(zip(table([1, 1]), table([2, 3])))
    paths, writes, other = [], [], []
    for index, source in enumerate(sources):
        start_limits = None if pulse != 'pathpulse' else (2, 5)
        paths.append(path_dict(source, declared, start_limits))
        writes.append((w1, index, path_dict(source, new1, as_transitions(old))))
        writes.append((w2, index, path_dict(source, new2, as_transitions(limits2))))
        writes.append((w3, index, path_dict(source, new3, as_transitions(limits2))))
        # The other reading: a write of delays alone takes the limits again as
        # the percentages of the run (100% without --pulse-reject).
        other.append((w1, index, path_dict(source, new1)))
        other.append((w2, index, path_dict(source, new2, as_transitions(limits2))))
        other.append((w3, index, path_dict(source, new3)))
    initial = {s: '0' for s in sources}
    logic = through if kind == 'buffer' else either
    expected_run = run_lines(initial, changes, logic, paths, writes, percent)
    if expected_run == run_lines(initial, changes, logic, paths, other, percent):
        raise ValueError(f'{name}: the run does not tell kept limits from new percentages')
    line = len(top_lines(sources, changes, end)) + 4
    script = [f'write {w1} {line} sim 0 2 4 16', f'read {w1} {line}',
              f'write {w2} {line} scaled 1 2 6 1 2 4 1 3', f'read {w2} {line}',
              f'write {w3} {line} sim 0 12 ' + ' '.join(map(str, new3)), f'read {w3} {line}']
    read1 = read_line(w1, line, table(new1), old)
    read2 = read_line(w2, line, table(new2), limits2)
    read3 = read_line(w3, line, table(new3), limits2)
    expected = sorted_by_time(expected_run + [f'write {w1} {line}: ok', read1,
                                              f'write {w2} {line}: ok', read2,
                                              f'write {w3} {line}: ok', read3]) + ['done']
    options = ['--pulse-reject=30', '--pulse-error=70'] if pulse == 'percent' else []
    source = '\n'.join(top_lines(sources, changes, end) + cell) + '\n'
    return name, source, script, expected, options


def sorted_by_time(lines):
    """The lines in the order of the run: by time, a write and its read
    before the output changes of that time (none share one)."""
    def key(line):
        words = line.split()
        return int(words[1].rstrip(':'))
    return sorted(lines, key=key)


def top_lines(sources, changes, end):
    regs = ', '.join(f"{s} = 1'b0" for s in sources)
    body = ['`timescale 1ns/1ns', 'module top;', f'  reg {regs};', '  wire y;',
            f'  leaf u({", ".join(sources)}, y);',
            '  always @(y) $display("y %0t %b", $time, y);', '  initial begin']
    now = 0
    for time, target, value in sorted(changes, key=lambda c: c[0]):
        body.append(f"    #{time - now} {target} = 1'b{value};")
        now = time
    body += [f'    #{end - now} $display("done");', '  end', 'endmodule']
    return body


ERRORS = ['errors: no descriptor refused', 'errors: no array refused',
          'errors: instance refused', 'errors: term refused', 'errors: suppress refused',
          'errors: time type 7 refused', 'errors: mtm refused', 'errors: append refused',
          'errors: count 0 refused', 'errors: count 4 refused', 'errors: count 13 refused',
          'errors: error below reject refused', 'errors: negative refused',
          'errors: not a number refused', 'errors: infinite refused',
          'errors: past 2^64 ticks refused']


def errors_case():
    """The calls that fail: none changes the path's delays."""
    source = ['`timescale 1ns/1ns', 'module top;', '  reg a, ck, d;', '  wire y, w;',
              '  leaf u(a, ck, d, y, w);', 'endmodule',
              'module leaf(input a, ck, d, output y, w);', '  assign y = a;', '  specify',
              '    (a => y) = (6, 10);', '    (a => w) = 3;', '    $setup(d, posedge ck, 2);',
              '  endspecify', 'endmodule']
    script = ['compile 10', 'errors 10', 'write 0 11 sim 0 1 4',
              'readonly 0 10', 'readonly 7 10', 'read 7 10']
    old = table([6, 10])
    unchanged = read_line(0, 10, old, [(d, d) for d in old])
    # The read-only part of a time comes after its other callbacks.
    expected = ['compile 10: refused before the start', *ERRORS, unchanged,
                'write 0 11: refused',
                'readonly 0 10: refused in the read-only part',
                read_line(7, 10, old, [(d, d) for d in old]),
                'readonly 7 10: refused in the read-only part']
    return 'errors', '\n'.join(source) + '\n', script, expected, []


class Written(evaluation.Scenario):
    """A scenario of the evaluation matrix whose limits VPI writes during the
    run: writes are (time, (first, second)), the first in ticks and the
    second as a scaled real (the unit is the tick here)."""

    def __init__(self, name, check, spec, ref_text, data_text, writes, **more):
        super().__init__(name, check, spec, ref_text, data_text, **more)
        self.writes = writes

    def count(self):
        return 2 if self.check['kind'] in ('setuphold', 'recrem', 'fullskew', 'nochange') else 1

    def violations(self, writes):
        """The messages with the limits each was compared with: those in force
        when the check evaluated the event that ends the pair, or for a
        window that a timer closed, those it opened with."""
        at = checks.limits_in_force(self.check, writes)
        out = []
        for v in checks.violations(self.check, self.events(), evaluation.END, writes):
            _, rt, dt, how = v
            when = min(rt, dt) if how.startswith('expired') else max(rt, dt)
            saved = self.check
            self.check = {**saved, 'limits': at(when)}
            out.append(self.message(v))
            self.check = saved
        return out


def check_run_scenarios():
    """Each of the twelve checks, its limits written during the run so that a
    pair spans a write: each is compared with the limits in force when the
    check evaluates the event that ends it."""
    c = evaluation.check
    pos = checks.POSEDGE

    def steps(*changes):
        return [(time, signal, value, 'seq') for time, signal, value in changes]

    before = steps((20, 'd', '1'), (23, 'r', '1'), (30, 'r', '0'), (60, 'd', '0'),
                   (67, 'r', '1'), (75, 'r', '0'), (95, 'd', '1'), (98, 'r', '1'),
                   (110, 'r', '0'))
    after = steps((20, 'r', '1'), (23, 'd', '1'), (30, 'r', '0'), (60, 'r', '1'),
                  (67, 'd', '0'), (75, 'r', '0'), (95, 'r', '1'), (98, 'd', '1'),
                  (110, 'r', '0'))
    one = [(50, (10, 0)), (97, (2, 0))]
    both = steps((20, 'd', '1'), (23, 'r', '1'), (25, 'd', '0'), (30, 'r', '0'),
                 (55, 'd', '1'), (60, 'r', '1'), (61, 'd', '0'), (70, 'r', '0'),
                 (90, 'd', '1'), (95, 'r', '1'), (99, 'd', '0'), (110, 'r', '0'))
    yield Written('setup', c('setup', (4, 0)), '$setup(d, posedge r, 4, notifier);',
                  'posedge r', 'd', one, steps=before)
    yield Written('removal', c('removal', (4, 0)), '$removal(posedge r, d, 4, notifier);',
                  'posedge r', 'd', one, steps=before)
    yield Written('hold', c('hold', (4, 0)), '$hold(posedge r, d, 4, notifier);',
                  'posedge r', 'd', one, steps=after)
    yield Written('recovery', c('recovery', (4, 0)), '$recovery(posedge r, d, 4, notifier);',
                  'posedge r', 'd', one, steps=after)
    yield Written('setuphold', c('setuphold', (4, 4)),
                  '$setuphold(posedge r, d, 4, 4, notifier);', 'posedge r', 'd',
                  [(50, (10, 2)), (80, (1, 6))], steps=both)
    yield Written('recrem', c('recrem', (4, 4)), '$recrem(posedge r, d, 4, 4, notifier);',
                  'posedge r', 'd', [(50, (2, 10)), (80, (6, 1))], steps=both)
    yield Written('skew', c('skew', (4, 0)), '$skew(posedge r, d, 4, notifier);',
                  'posedge r', 'd', [(50, (10, 0)), (97, (1, 0))],
                  steps=steps((20, 'r', '1'), (26, 'd', '1'), (40, 'r', '0'), (60, 'r', '1'),
                              (66, 'd', '0'), (80, 'r', '0'), (95, 'r', '1'), (99, 'd', '1'),
                              (110, 'r', '0')))
    # A window that a timer closes keeps the limit it opened with.
    yield Written('timeskew', c('timeskew', (5, 0)), '$timeskew(posedge r, d, 5, notifier);',
                  'posedge r', 'd', [(22, (15, 0)), (90, (3, 0))],
                  steps=steps((20, 'r', '1'), (40, 'r', '0'), (60, 'r', '1'), (70, 'd', '1'),
                              (80, 'r', '0'), (100, 'r', '1'), (102, 'd', '0'), (110, 'r', '0'),
                              (120, 'r', '1'), (140, 'r', '0')))
    yield Written('fullskew', c('fullskew', (5, 3), data_edges=pos),
                  '$fullskew(posedge r, posedge d, 5, 3, notifier);', 'posedge r', 'posedge d',
                  [(21, (2, 12))],
                  steps=steps((20, 'd', '1'), (30, 'd', '0'), (40, 'r', '1'), (41, 'd', '1'),
                              (50, 'r', '0'), (51, 'd', '0'), (60, 'd', '1'), (70, 'r', '1'),
                              (80, 'r', '0'), (81, 'd', '0'), (90, 'r', '1'), (100, 'r', '0')))
    yield Written('period', c('period', (10, 0)), '$period(posedge r, 10, notifier);',
                  'posedge r', '', [(30, (3, 0)), (42, (20, 0))],
                  steps=steps((20, 'r', '1'), (25, 'r', '0'), (28, 'r', '1'), (31, 'r', '0'),
                              (34, 'r', '1'), (36, 'r', '0'), (40, 'r', '1'), (45, 'r', '0'),
                              (55, 'r', '1'), (60, 'r', '0')))
    # The threshold of $width keeps its value: the pulse of 1 at 70 stays
    # below it.
    yield Written('width', c('width', (10, 0), threshold=1), '$width(posedge r, 10, 1, notifier);',
                  'posedge r', '', [(30, (3, 0)), (52, (20, 0))],
                  steps=steps((20, 'r', '1'), (25, 'r', '0'), (35, 'r', '1'), (40, 'r', '0'),
                              (50, 'r', '1'), (60, 'r', '0'), (70, 'r', '1'), (71, 'r', '0')))
    # The end of a window is the trailing edge plus the end offset in force at
    # the data event; a start offset may be written below 0.
    yield Written('nochange', c('nochange', (2, 3), ref_edges=frozenset(pos)),
                  '$nochange(posedge r, d, 2, 3, notifier);', 'posedge r', 'd',
                  [(26, (0, 10)), (52, (5, 0)), (70, (-2, 0))],
                  steps=steps((20, 'r', '1'), (21, 'd', '1'), (25, 'r', '0'), (30, 'd', '0'),
                              (50, 'd', '1'), (54, 'r', '1'), (60, 'r', '0'), (62, 'd', '0'),
                              (80, 'r', '1'), (81, 'd', '1'), (83, 'd', '0'), (90, 'r', '0')))


def check_run_case():
    """The checks of check_run_scenarios in one design; a write of the second
    limit set is a scaled real. A $setup written at the end of compilation
    takes its new limit from the start."""
    scenarios = list(check_run_scenarios())
    compiled = Written('compiled', evaluation.check('setup', (1, 0)),
                       '$setup(d, posedge r, 1, notifier);', 'posedge r', 'd', [(-1, (5, 0))],
                       steps=[(20, 'd', '1', 'seq'), (24, 'r', '1', 'seq'),
                              (30, 'r', '0', 'seq')])
    scenarios.append(compiled)
    text = '`timescale 1ns/1ns\n'
    lines = {}
    for s in scenarios:
        module = s.module()
        lines[s.name] = text.count('\n') + 1 + module.split('\n').index('    ' + s.spec)
        text += module
    text += 'module top;\n' + ''.join(s.top() for s in scenarios) + 'endmodule\n'
    script, stdout, violations = [], [], []
    timed = []  # (time, order, command, line printed)
    for s in scenarios:
        line, n = lines[s.name], s.count()
        start = tuple(s.check['limits'][:n])
        if s is compiled:
            script.append(f'compile {line}')
            stdout.append(f'compile {line}: ok')
            start = (5,)
        else:
            for k, (time, limits) in enumerate(s.writes):
                kind = 'sim' if k % 2 == 0 else 'scaled'
                values = ' '.join(str(v) for v in limits[:n])
                if kind == 'sim' and any(v < 0 for v in limits[:n]):
                    kind = 'scaled'  # ticks have no sign
                timed.append((time, len(timed), f'write {time} {line} {kind} 0 {n} {values}',
                              f'write {time} {line}: ok'))
        timed.append((0, len(timed), f'tread 0 {line} {n}',
                      f'tread 0 {line}: ' + ' '.join(str(v) for v in start)))
        final = s.writes[-1][1][:n] if s.writes else start
        timed.append((150, len(timed), f'tread 150 {line} {n}',
                      f'tread 150 {line}: ' + ' '.join(str(v) for v in final)))
        found = s.violations(s.writes)
        if found == s.violations([]) and s is not compiled:
            raise ValueError(f'{s.name}: the writes change no violation')
        violations += found
    timed.sort(key=lambda w: (w[0], w[1]))
    script += [w[2] for w in timed]
    stdout += [w[3] for w in timed]
    for s in scenarios:
        found = s.violations(s.writes)
        stdout.append(f'{s.name} ' + checks.notifier_after(s.notifier, len(found)))
    return 'check_run', text, script, stdout, [], violations


def check_scaled_case():
    """Scaled reals in a cell of 1ns/100ps under a precision of 1ps: a limit
    rounds to ticks as a path's delay does, and reads back in the cell's
    unit."""
    source = ['`timescale 1ns/1ps', 'module top;', '  reg r, d;', '  leaf u(r, d);', 'endmodule',
              '`timescale 1ns/100ps', 'module leaf(input r, d);', '  specify',
              '    $setup(d, posedge r, 1.5);', '    $nochange(posedge r, d, 0.5, 1.5);',
              '  endspecify', 'endmodule']
    # The times of the script are ticks of 1ps.
    script = ['tread 0 9 1', 'tread 0 10 2',
              'write 1000 9 scaled 0 1 2.5', 'tread 1000 9 1',
              'write 2000 9 sim 0 1 3000', 'tread 2000 9 1',
              'write 3000 9 scaled 0 1 2.0004', 'tread 3000 9 1',
              'write 4000 10 scaled 0 2 -0.25 0.0016', 'tread 4000 10 2']
    expected = ['tread 0 9: 1.5', 'tread 0 10: 0.5 1.5',
                'write 1000 9: ok', 'tread 1000 9: 2.5',
                'write 2000 9: ok', 'tread 2000 9: 3',
                'write 3000 9: ok', 'tread 3000 9: 2',
                'write 4000 10: ok', 'tread 4000 10: -0.25 0.002']
    return 'check_scaled', '\n'.join(source) + '\n', script, expected, []


TCHK_ERRORS = ['count', 'pulse', 'mtm', 'suppress', 'negative', 'not a number', 'infinite',
               'past 2^63 ticks']


def check_errors_case():
    """The calls on checks that fail, which change nothing; a negative start
    offset of $nochange, which does not; and a write in the read-only part."""
    source = ['`timescale 1ns/1ns', 'module top;', '  reg r, d;', '  leaf u(r, d);', 'endmodule',
              'module leaf(input r, d);', '  specify', '    $setup(d, posedge r, 3);',
              '    $nochange(posedge r, d, 1, 2);', '    $setuphold(posedge r, d, 2, 3);',
              '  endspecify', 'endmodule']
    script = ['terrors 8 1', 'terrors 9 2', 'terrors 10 2',
              'write 0 9 scaled 0 2 -3 4', 'tread 0 9 2',
              'write 0 10 scaled 0 2 -1 4', 'tread 0 10 2', 'readonly 7 8', 'tread 7 8 1']
    expected = []
    for line, limits in ((8, '3'), (9, '1 2'), (10, '2 3')):
        expected += [f'terrors: {form} refused' for form in TCHK_ERRORS]
        expected.append(f'tread 0 {line}: {limits}')
    expected += ['write 0 9: ok', 'tread 0 9: -3 4', 'write 0 10: refused', 'tread 0 10: 2 3',
                 'tread 7 8: 3', 'readonly 7 8: refused in the read-only part']
    return 'check_errors', '\n'.join(source) + '\n', script, expected, []


def check_solved_case():
    """With --negative-timing-checks=on, a write to a $setuphold or $recrem,
    or to a check that reads a delayed signal, solves O14 again for the
    instance (P6 M6 step 2b), as one to a check on other signals is taken:
    each reads back as written."""
    source = ['`timescale 1ns/1ns', 'module top;', '  reg clk, d, e, f;', '  leaf u(clk, d, e, f);',
              'endmodule', 'module leaf(input clk, d, e, f);', '  reg n;', '  wire dclk, dd;',
              '  specify', '    $setuphold(posedge clk, d, -2, 5, n, , , dclk, dd);',
              '    $setup(d, posedge clk, 3, n);', '    $setup(e, posedge f, 3, n);',
              '    $recrem(posedge f, e, 1, 2, n);', '  endspecify', 'endmodule']
    script = ['write 0 10 sim 0 2 1 1', 'write 0 11 sim 0 1 1', 'write 0 12 sim 0 1 4',
              'write 0 13 sim 0 2 3 4', 'tread 0 10 2', 'tread 0 11 1', 'tread 0 12 1',
              'tread 0 13 2']
    expected = ['write 0 10: ok', 'write 0 11: ok', 'write 0 12: ok', 'write 0 13: ok',
                'tread 0 10: 1 1', 'tread 0 11: 1', 'tread 0 12: 4', 'tread 0 13: 3 4']
    return ('check_solved', '\n'.join(source) + '\n', script, expected,
            ['--negative-timing-checks=on'])


def check_solved_run_case():
    """P6 M6 step 2b: negative limits written to a $setuphold before its
    events are solved again, and the check runs on the delayed signals as
    it does with the same limits in the source (the M4 matrix): r at 100 is
    delayed by 5, so d at 107 is under the hold 9 - 5, reported in the
    original terms. Under the limits of the source, 3 and 5, it is not."""
    source = ['`timescale 1ns/1ns', 'module top;', "  reg r = 1'b0, d = 1'b0;", '  leaf u(r, d);',
              '  initial begin', "    #100 r = 1'b1;", "    #7 d = 1'b1;", "    #13 r = 1'b0;",
              '  end', 'endmodule', 'module leaf(input r, d);', '  reg n;', '  specify',
              '    $setuphold(posedge r, d, 3, 5, n);', '  endspecify', 'endmodule']
    line = source.index('    $setuphold(posedge r, d, 3, 5, n);') + 1
    script = [f'write 0 {line} scaled 0 2 -4 9', f'tread 0 {line} 2']
    expected = [f'write 0 {line}: ok', f'tread 0 {line}: -4 9']
    violations = ['timing violation in top.u: $setuphold hold, reference posedge r at 100 ns, '
                  'data d at 107 ns, limit 9 ns [kirima-timing-violation]']
    return ('check_solved_run', '\n'.join(source) + '\n', script, expected,
            ['--negative-timing-checks=on'], violations)


def cases():
    """(name, source, script, expected lines, options[, violations])."""
    for name, scale in TIMESCALES.items():
        for pulse in ('default', 'percent', 'pathpulse'):
            yield round_trip(f'round_trip_{name}_{pulse}', scale, pulse)
    for kind in ('buffer', 'full'):
        for pulse in ('default', 'percent', 'pathpulse'):
            yield run_case(f'run_{kind}_{pulse}', kind, pulse)
    yield errors_case()
    yield check_run_case()
    yield check_scaled_case()
    yield check_errors_case()
    yield check_solved_case()
    yield check_solved_run_case()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', type=Path)
    args = parser.parse_args()
    rows = [{'name': row[0], 'source': row[1], 'script': row[2], 'expected': row[3],
             'options': row[4], 'violations': row[5] if len(row) > 5 else []}
            for row in cases()]
    if args.out:
        args.out.mkdir(parents=True, exist_ok=True)
        for row in rows:
            (args.out / (row['name'] + '.sv')).write_text(row['source'])
            (args.out / (row['name'] + '.writes')).write_text('\n'.join(row['script']) + '\n')
            (args.out / (row['name'] + '.expected')).write_text('\n'.join(row['expected']) + '\n')
            if row['violations']:
                (args.out / (row['name'] + '.violations')).write_text(
                    '\n'.join(row['violations']) + '\n')
    else:
        print(json.dumps(rows, indent=1))


if __name__ == '__main__':
    main()
