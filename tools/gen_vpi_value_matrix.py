#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The matrix of P5.6 slice 2 (VPI_SPEC.md, "Values, delay modes and
scheduled events"): delay mode x object x sequence of delayed writes, then
scheduled events, time and strength values, strength value-change callbacks
and writes to the bits of a net.

The delayed writes are checked against a model written from IEEE 1800-2023
38.34 that shares no code with kirimasim: an inertial write removes every
pending write on its object, a transport write those due later than itself,
a pure transport write none, and the writes left happen at their times in
the order they were made. The strength readings are those Icarus Verilog
13.0 gave on the same nets (probe of 2026-12-05). tests/probes/vpi/values.c
is the library; tests/cli/run_vpi_value_tests.py runs the cases."""

import argparse
import json
from pathlib import Path

INERTIAL, TRANSPORT, PURE, NO_DELAY, FORCE, RELEASE, RETURN = 2, 3, 4, 1, 5, 6, 0x1000
MODES = {'inertial': INERTIAL, 'transport': TRANSPORT, 'pure_transport': PURE}
TICKS = 10
DRIVER_AT = 9
DRIVER = 0x55
# The object written: declarations, the name and index the probe looks up,
# what $strobe shows, and how a written value lands in what it shows.
TARGETS = {
    'variable': ('logic [7:0] x = 0;', 'top.x', -1, 'x', lambda shown, v: v & 255),
    'variable_bit': ('logic [7:0] x = 0;', 'top.x', 2, 'x',
                     lambda shown, v: (shown & ~4) | ((v & 1) << 2)),
    'int': ('int x = 0;', 'top.x', -1, 'x', lambda shown, v: v),
    'memory_word': ('logic [7:0] x [4];\n  initial for (int i = 0; i < 4; i++) x[i] = 0;', 'top.x', 1,
                    'x[1]', lambda shown, v: v & 255),
    'net': ('logic [7:0] a = 0;\n  wire [7:0] x;\n  assign x = a;', 'top.x', -1, 'x',
            lambda shown, v: v & 255),
    'net_bit': ('logic [7:0] a = 0;\n  wire [7:0] x;\n  assign x = a;', 'top.x', 2, 'x',
                lambda shown, v: (shown & ~4) | ((v & 1) << 2)),
}
# Calls: (time of the call, value, delay). Values of 1, 2, 3 keep apart on
# a bit as 1, 0, 1.
SEQUENCES = {
    'falling_delays': [(0, 1, 5), (0, 2, 3), (0, 3, 7)],
    'equal_due': [(0, 1, 4), (0, 2, 4), (1, 3, 2)],
    'later_calls': [(0, 1, 6), (2, 2, 1), (4, 3, 3)],
    'transport_keeps_earlier': [(0, 1, 2), (0, 2, 6), (1, 3, 3)],
}


def model(mode, calls, apply, net):
    """The value $strobe shows at the end of ticks 1..TICKS."""
    pending = []  # [due, order, value, alive]
    for order, (at, value, delay) in enumerate(calls):
        due = at + delay
        for p in pending:
            # Writes already done stay done; removal is of pending ones.
            if p[3] and p[0] > at and (mode == INERTIAL or (mode == TRANSPORT and p[0] > due)):
                p[3] = False
        pending.append([due, order, value, True])
    shown, out = 0, []
    for tick in range(1, TICKS + 1):
        for p in sorted(pending, key=lambda p: (p[0], p[1])):
            if p[3] and p[0] == tick:
                shown = apply(shown, p[2])
        if net and tick == DRIVER_AT:
            shown = DRIVER  # a driver change ends the deposits (38.34)
        out.append(f'{tick} {shown}')
    return out


def delay_cases():
    for target, (declaration, name, index, shown, apply) in TARGETS.items():
        for mode_name, mode in MODES.items():
            for sequence, calls in SEQUENCES.items():
                body, previous = [], 0
                for at in sorted({c[0] for c in calls}):
                    if at != previous:
                        body.append(f'    #{at - previous};')
                    previous = at
                    for c_at, value, delay in calls:
                        if c_at == at:
                            body.append(f'    $vv_put("{name}", {index}, {value}, {delay}, {mode}, 0);')
                net = target.startswith('net')
                driver = f'\n  initial #{DRIVER_AT} a = 8\'h{DRIVER:02x};' if net else ''
                source = (f'`timescale 1ns/1ns\nmodule top;\n  {declaration}{driver}\n'
                          f'  initial repeat ({TICKS}) #1 $strobe("%0t %0d", $time, {shown});\n'
                          '  initial begin\n' + '\n'.join(body) + '\n  end\nendmodule\n')
                yield (f'{target}_{mode_name}_{sequence}', source, model(mode, calls, apply, net))


def simple(name, declarations, statements, expected):
    lines = ['`timescale 1ns/1ns', 'module top;'] + [f'  {d}' for d in declarations]
    lines += ['  initial begin'] + [f'    {s}' for s in statements] + ['  end', 'endmodule']
    return (name, '\n'.join(lines) + '\n', expected)


def event_cases():
    x = ['logic [7:0] x = 0;', 'initial repeat (6) #1 $strobe("%0t %0d", $time, x);']
    shown = lambda *v: [f'{t} {v[t - 1]}' for t in range(1, 7)]
    yield simple('event_happens', x, [f'$vv_put("top.x", -1, 5, 2, {INERTIAL | RETURN}, 0);', '$vv_event(0, 0);',
                                      '#3 $vv_event(0, 0);'],
                 ['0 event0 handle type=53', '0 event0 op0 result=1 level=0', '1 0', '2 5',
                  '3 event0 op0 result=0 level=0', '3 5', '4 5', '5 5', '6 5'])
    yield simple('event_cancelled', x, [f'$vv_put("top.x", -1, 5, 2, {TRANSPORT | RETURN}, 0);', '$vv_event(0, 1);',
                                        '$vv_event(0, 0);'],
                 ['0 event0 handle type=53', '0 event0 op1 result=0 level=0', '0 event0 op0 result=0 level=3',
                  *shown(0, 0, 0, 0, 0, 0)])
    yield simple('event_removed_by_inertial', x,
                 [f'$vv_put("top.x", -1, 5, 4, {TRANSPORT | RETURN}, 0);', f'$vv_put("top.x", -1, 6, 2, {INERTIAL}, 0);',
                  '$vv_event(0, 0);', '$vv_event(0, 1);'],
                 ['0 event0 handle type=53', '0 event0 op0 result=0 level=0', '0 event0 op1 result=0 level=0',
                  *shown(0, 6, 6, 6, 6, 6)])
    yield simple('event_cancel_keeps_its_removals', x,
                 [f'$vv_put("top.x", -1, 5, 2, {TRANSPORT}, 0);', f'$vv_put("top.x", -1, 6, 4, {INERTIAL | RETURN}, 1);',
                  '$vv_event(1, 1);'],
                 ['0 event1 handle type=53', '0 event1 op1 result=0 level=0', *shown(0, 0, 0, 0, 0, 0)])
    yield simple('event_released', x, [f'$vv_put("top.x", -1, 5, 2, {PURE | RETURN}, 0);', '$vv_event(0, 2);',
                                       '$vv_event(0, 0);'],
                 ['0 event0 handle type=53', '0 event0 op2 result=1 level=0', '0 event0 op0 result=0 level=3',
                  *shown(0, 5, 5, 5, 5, 5)])
    # Transport removes only writes due later: one due at the same time stays.
    yield simple('event_transport_equal_due', x,
                 [f'$vv_put("top.x", -1, 5, 2, {TRANSPORT | RETURN}, 0);', f'$vv_put("top.x", -1, 6, 2, {TRANSPORT}, 0);',
                  '$vv_event(0, 0);'],
                 ['0 event0 handle type=53', '0 event0 op0 result=1 level=0', *shown(0, 6, 6, 6, 6, 6)])
    # Removal is of writes on the same object: not the parent of a bit,
    # another bit of it, or another variable. At 4 the whole x is written
    # first and its bit 1 after.
    yield simple('inertial_other_objects',
                 ['logic [7:0] x = 0, y = 0;', 'initial repeat (5) #1 $strobe("%0t %0d %0d", $time, x, y);'],
                 [f'$vv_put("top.x", -1, 4, 4, {TRANSPORT}, 0);', f'$vv_put("top.y", -1, 7, 4, {TRANSPORT}, 0);',
                  f'$vv_put("top.x", 1, 1, 4, {TRANSPORT}, 0);', f'$vv_put("top.x", 0, 1, 2, {INERTIAL}, 0);'],
                 ['1 0 0', '2 1 0', '3 1 0', '4 6 7', '5 6 7'])
    yield simple('event_no_delay', x, [f'$vv_put("top.x", -1, 7, 0, {NO_DELAY | RETURN}, 0);'],
                 ['0 event0 null type=0', *shown(7, 7, 7, 7, 7, 7)])
    yield simple('event_cancel_after_it_happened', x,
                 [f'$vv_put("top.x", -1, 5, 1, {TRANSPORT | RETURN}, 0);', '#2 $vv_event(0, 1);', '$vv_event(0, 0);'],
                 ['0 event0 handle type=53', '1 5', '2 event0 op1 result=0 level=0', '2 event0 op0 result=0 level=3',
                  '2 5', '3 5', '4 5', '5 5', '6 5'])
    yield simple('event_other_flag', x, [f'$vv_put("top.x", -1, 5, 2, {TRANSPORT | RETURN}, 0);', '$vv_event(0, 3);',
                                         '$vv_event(0, 0);'],
                 ['0 event0 handle type=53', '0 event0 op3 result=0 level=3', '0 event0 op0 result=1 level=0',
                  *shown(0, 5, 5, 5, 5, 5)])
    yield simple('event_cancel_on_object', x, ['$vv_cancel_object("top.x");'],
                 ['0 cancel-object level=3', *shown(0, 0, 0, 0, 0, 0)])
    yield simple('event_on_net', ['logic [7:0] a = 0;', 'wire [7:0] x;', 'assign x = a;',
                                  'initial repeat (6) #1 $strobe("%0t %0d", $time, x);'],
                 [f'#1 $vv_put("top.x", -1, 9, 2, {PURE | RETURN}, 0);', '$vv_event(0, 0);'],
                 ['1 event0 handle type=53', '1 event0 op0 result=1 level=0', *shown(0, 0, 9, 9, 9, 9)])


def format_cases():
    values = ["time t = 64'h1_0000_0007;", "logic [7:0] r = 8'b1x0z_0101;", 'int i = -2;',
              "logic [69:0] w = 0;", 'real f = 1.5;', "bit [3:0] b = 4'd9;"]
    yield simple('time_reads', values,
                 ['#1 $vv_get("top.t", 11);', '$vv_get("top.r", 11);', '$vv_get("top.i", 11);',
                  '$vv_get("top.w", 11);', '$vv_get("top.f", 11);', '$vv_get("top.b", 11);'],
                 ['1 get top.t type=2 high=1 low=7', '1 get top.r type=2 high=0 low=133',
                  '1 get top.i type=2 high=0 low=4294967294', '1 get top.w level=3', '1 get top.f level=3',
                  '1 get top.b type=2 high=0 low=9'])
    yield simple('time_writes', values,
                 ['#1 $vv_put_time("top.t", 1, 5, 2);', '$vv_get("top.t", 11);', '$vv_put_time("top.r", 1, 511, 2);',
                  '$vv_get("top.r", 6);', '$vv_put_time("top.t", 0, 3, 1);', '$vv_put_time("top.f", 0, 3, 2);',
                  '$vv_put_time("top.w", 0, 3, 2);', '$vv_get("top.t", 11);'],
                 ['1 put-time level=0', '1 get top.t type=2 high=1 low=5', '1 put-time level=0', '1 get top.r 255',
                  '1 put-time level=3', '1 put-time level=3', '1 put-time level=3',
                  '1 get top.t type=2 high=1 low=5'])
    for code in (14, 15, 16, 17, 18):
        yield simple(f'array_format_{code}', ['logic [7:0] x = 3;'], [f'#1 $vv_get("top.x", {code});'],
                     ['1 get top.x level=3'])
    # name: (declarations, Icarus 13.0's reading as "[logic s0 s1]" per bit)
    nets = {
        'strong0': (["wire n = 1'b0;"], '[0 40 0]'),
        'strong1': (["wire n = 1'b1;"], '[1 0 40]'),
        'highz': (['wire n;'], '[2 1 1]'),
        'weak0': (["wire (weak0, weak1) n = 1'b0;"], '[0 8 0]'),
        'pull1': (["wire (pull0, pull1) n = 1'b1;"], '[1 0 20]'),
        'strong_x': (['wire n;', "assign n = 1'b0;", "assign n = 1'b1;"], '[3 40 40]'),
        'supply1': (["wire (supply0, supply1) n = 1'b1;"], '[1 0 80]'),
        'strong_over_weak_x': (['wire n;', "assign (strong0, highz1) n = 1'b0;", "assign (weak0, weak1) n = 1'bx;"],
                               '[0 40 0]'),
        'weak0_to_pull1': (['wire n;', "assign (weak0, weak1) n = 1'b0;", "assign (highz0, pull1) n = 1'bx;"],
                           '[3 8 20]'),
        'strong_l': (['wire n;', "assign (strong0, highz1) n = 1'bx;"], '[3 40 1]'),
        'pull_h': (['wire n;', "assign (highz0, pull1) n = 1'bx;"], '[3 1 20]'),
        'weak_x': (['wire n;', "assign (weak0, weak1) n = 1'b0;", "assign (highz0, weak1) n = 1'bx;"], '[3 8 8]'),
        'net_vector': (['wire [1:0] n;', "assign (weak0, weak1) n = 2'b10;"], '[0 8 0] [1 0 8]'),
        'net_vector_x': (['wire [2:0] n;', "assign (pull0, pull1) n = 3'b1x0;"], '[0 20 0] [3 20 20] [1 0 20]'),
        'variable': (["logic n = 1'b1;"], '[1 0 40]'),
        'variable_vector': (["logic [1:0] n = 2'b1x;"], '[3 40 40] [1 0 40]'),
    }
    for name, (declarations, reading) in nets.items():
        yield simple(f'strength_{name}', declarations, ['#1 $vv_get("top.n", 10);'], [f'1 get top.n {reading}'])
    yield simple('strength_writes', ['wire n = 1\'b0;', "logic [1:0] v = 0;"],
                 ['#1 $vv_put_strength("top.n");', '$vv_put_strength("top.v");'],
                 ['1 put-strength level=3', '1 put-strength level=3'])


def watch_cases():
    """A strength callback hears a change of strength alone; a value callback
    does not (38.36.1)."""
    declarations = ['logic p = 0, en = 0, s = 0;', 'wire w;', 'assign (pull0, pull1) w = p;',
                    "assign (strong0, strong1) w = en ? s : 1'bz;"]
    steps = ['#1 begin p = 1; s = 1; end', '#1 en = 1;', '#1 s = 0;', '#1 en = 0;']
    yield simple('watch_strength', declarations, ['#1 $vv_watch("top.w", 10, 1);', *steps],
                 ['2 watch1 [1 0 20]', '3 watch1 [1 0 40]', '4 watch1 [0 40 0]', '5 watch1 [1 0 20]'])
    yield simple('watch_value', declarations, ['#1 $vv_watch("top.w", 6, 2);', *steps],
                 ['2 watch2 1', '4 watch2 0', '5 watch2 1'])
    yield simple('watch_strength_variable', ['logic v = 0;'],
                 ['#1 $vv_watch("top.v", 10, 3);', "#1 v = 1;", "#1 v = 1'bz;", "#1 v = 1'bz;"],
                 ['2 watch3 [1 0 40]', '3 watch3 [2 1 1]'])
    yield simple('watch_strength_vector', ['wire [1:0] w = 0;'], ['#1 $vv_watch("top.w", 10, 4);'],
                 ['1 watch4 level=3'])


def error_cases():
    """An error of the application's last call is not one of the value that a
    callback gets (38.2, 38.36.1.1): format x where that call was."""
    # The readings of 65 and of 3 in each format, but a scalar's of 1 and 0.
    formats = {'binary': (1, '1000001', '0000011'), 'octal': (2, '101', '003'), 'decimal': (3, '65', '3'),
               'hexadecimal': (4, '41', '03'), 'scalar': (5, '1', '0'), 'integer': (6, '65', '3'),
               'real': (7, '65', '3'), 'string': (8, 'A', '\x03'), 'vector': (9, '41/0', '3/0'),
               'strength': (10, '[1 0 40]', '[0 40 0]'), 'time': (11, '65', '3')}
    for name, (code, first, second) in formats.items():
        scalar = name in ('scalar', 'strength')
        declarations = ['logic x = 0;'] if scalar else ['logic [6:0] x = 0;']
        writes = ('x = 1;', 'x = 0;') if scalar else ('x = 65;', 'x = 3;')
        for where, tag, steps in (('no_call', 1, ('', '')), ('the_design', 1, ('$vv_error;', '$vv_error;')),
                                  ('the_callback', 9, ('', ''))):
            yield simple(f'error_in_{where}_{name}', declarations,
                         [f'#1 $vv_watch("top.x", {code}, {tag});', steps[0], f'#1 {writes[0]}', steps[1],
                          f'#1 {writes[1]}'], [f'2 watch{tag} {first}', f'3 watch{tag} {second}'])


def bit_cases():
    """Force and release of a bit of a net stay refused."""
    net = ['logic [3:0] a = 0;', 'wire [3:0] n;', 'assign n = a;', 'initial #2 $strobe("%0t %0d", $time, n);']
    for flag, name in ((FORCE, 'force'), (RELEASE, 'release')):
        yield simple(f'net_bit_{name}', net, [f'#1 $vv_put("top.n", 2, 1, 0, {flag}, 0);'],
                     ['1 put level=3', '2 0'])
    # The same bits as arguments are bit-selects (37.58): one of a net stays
    # read-only, and one of a variable is written.
    yield simple('net_bit_argument', net, ['#1 $vv_put_here(n[2], 1);'],
                 ['1 put-here type=106 level=3', '2 0'])
    yield simple('variable_bit_argument', ['logic [3:0] v = 0;', 'initial #2 $strobe("%0t %0d", $time, v);'],
                 ['#1 $vv_put_here(v[2], 1);'], ['1 put-here type=106 level=0', '2 4'])
    yield simple('net_bit_no_delay', net, [f'#1 $vv_put("top.n", 2, 1, 0, {NO_DELAY}, 0);', "#2 a = 4'b0001;"],
                 ['2 4'])


def cases():
    yield from delay_cases()
    yield from event_cases()
    yield from format_cases()
    yield from watch_cases()
    yield from error_cases()
    yield from bit_cases()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, help='write the cases here as JSON')
    args = parser.parse_args()
    rows = [dict(name=n, source=s, expected=e) for n, s, e in cases()]
    if args.output:
        args.output.write_text(json.dumps(rows, indent=1) + '\n')
    print(f'{len(rows)} cases')


if __name__ == '__main__':
    main()
