#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The matrix of P6 M7 step 3 (VPI_SPEC.md, "Module paths, timing checks and
their delays"; proposal section 4): vpi_put_delays on module paths.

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
  compilation, in the read-only part of a time, to a path with nothing to
  delay, and to a timing check (step 4).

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
    script = ['compile 10', 'errors 10', 'write 0 11 sim 0 1 4', 'check 12',
              'readonly 0 10', 'readonly 7 10', 'read 7 10']
    old = table([6, 10])
    unchanged = read_line(0, 10, old, [(d, d) for d in old])
    # The read-only part of a time comes after its other callbacks.
    expected = ['compile 10: refused before the start', *ERRORS, unchanged,
                'write 0 11: refused', 'check 12: refused',
                'readonly 0 10: refused in the read-only part',
                read_line(7, 10, old, [(d, d) for d in old]),
                'readonly 7 10: refused in the read-only part']
    return 'errors', '\n'.join(source) + '\n', script, expected, []


def cases():
    """(name, source, script, expected lines, options)."""
    for name, scale in TIMESCALES.items():
        for pulse in ('default', 'percent', 'pathpulse'):
            yield round_trip(f'round_trip_{name}_{pulse}', scale, pulse)
    for kind in ('buffer', 'full'):
        for pulse in ('default', 'percent', 'pathpulse'):
            yield run_case(f'run_{kind}_{pulse}', kind, pulse)
    yield errors_case()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', type=Path)
    args = parser.parse_args()
    rows = [{'name': n, 'source': s, 'script': c, 'expected': e, 'options': o}
            for n, s, c, e, o in cases()]
    if args.out:
        args.out.mkdir(parents=True, exist_ok=True)
        for row in rows:
            (args.out / (row['name'] + '.sv')).write_text(row['source'])
            (args.out / (row['name'] + '.writes')).write_text('\n'.join(row['script']) + '\n')
            (args.out / (row['name'] + '.expected')).write_text('\n'.join(row['expected']) + '\n')
    else:
        print(json.dumps(rows, indent=1))


if __name__ == '__main__':
    main()
