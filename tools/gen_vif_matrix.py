#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Virtual interface matrix (P5.4 slice 1; IEEE 1800-2023 25.9, 9.4.2).

Where the handle lives (module variable, class property, a class's type
parameter, queue element, associative array element, argument) x access (read, write, function call,
NBA, NBA with an intra-assignment delay, task call, event control, named
event wait, trigger) x modport (none, one) x instances (one; two; the handle
changed while the access is pending). The rules are those of SIR_SPEC 3.2.3
and the P5.4 clocking and virtual interface proposal: an access uses the
instance the handle holds when the statement or call starts, and an event
control on an expression through a handle is evaluated again when the
handle changes (9.4.2). The generator computes each expected output from
those rules; no other simulator's output is used.

Instance a's clock rises at 5, 15, ...; instance b's at 3, 9, 15, ...
"""
import argparse
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / 'tests/suite/hier'
PLACES = ('module', 'class', 'parameter', 'queue', 'assoc', 'argument')
ACCESSES = ('read', 'write', 'function', 'nba', 'nba_delay', 'task', 'event_control',
            'named_event', 'trigger')
# Accesses that stay pending, where changing the handle can matter.
PENDING = ('nba', 'nba_delay', 'task', 'event_control', 'named_event')
INSTANCES = ('one', 'two', 'switch')
MODPORTS = ('none', 'tb')

INTERFACE = '''interface bus(input logic clk);
  logic [7:0] x;
  event ev;
  modport tb(input clk, output x, ref ev, import get, import pulse);
  function automatic logic [7:0] get();
    return x;
  endfunction
  task automatic pulse(input int n);
    repeat (n) @(posedge clk);
  endtask
endinterface
'''


def access(kind, h, switch, two):
    """The statements of one access through handle expression h, with the
    statement `switch` that points the handle at instance a (empty if
    none), and the lines they print."""
    both = '$display("%0d %0d", a.x, b.x);' if two else '$display("%0d", b.x);'
    after = (lambda bx: [f'3 {bx}'] if two else [f'{bx}'])
    if kind == 'read':
        return f'$display("read %0d", {h}.x);', ['read 9']
    if kind == 'write':
        return f'{h}.x = 8\'d42;\n    {both}', after(42)
    if kind == 'function':
        return f'$display("get %0d", {h}.get());', ['get 9']
    if kind == 'nba':
        return f'{h}.x <= 8\'d42;\n    {switch}\n    #1 {both}', after(42)
    if kind == 'nba_delay':
        return (f'{h}.x <= #2 8\'d42;\n    {switch}\n    #1 {both}\n    #2 {both}',
                after(9) + after(42))
    if kind == 'task':
        # The call stays in b, whose second rising edge is at 9.
        return (f'fork #1 {switch} join_none\n    {h}.pulse(2);\n'
                f'    $display("task %0t", $time);', ['task 9'])
    if kind == 'event_control':
        # Changed to a at 1 (both clocks low then): b's edge at 3 no longer
        # counts, and a's at 5 does (9.4.2).
        at = 5 if switch != ';' else 3
        return (f'fork #1 {switch} join_none\n    @(posedge {h}.clk);\n'
                f'    $display("edge %0t", $time);', [f'edge {at}'])
    if kind == 'named_event':
        # The wait is on b's event, chosen when it starts.
        trigger_a = '\n    #1 ->a.ev;' if two else ''
        return (f'fork begin @({h}.ev); $display("event %0t", $time); end join_none\n'
                f'    #1 {switch}\n    #1 ->b.ev;{trigger_a}\n    #1;', ['event 2'])
    if kind == 'trigger':
        return (f'fork begin @(b.ev); $display("trigger %0t", $time); end join_none\n'
                f'    #1 ->{h}.ev;\n    #1;', ['trigger 1'])
    raise ValueError(kind)


def design(place, kind, modport, instances):
    two = instances in ('two', 'switch')
    t = 'virtual bus' + ('.tb' if modport == 'tb' else '')
    decls, setup, h = '', '', ''
    if place == 'module':
        decls, setup, h = f'  {t} H;\n', 'H = b;', 'H'
    elif place == 'class':
        decls, setup, h = '  Holder o = new;\n', 'o.h = b;', 'o.h'
    elif place == 'parameter':
        decls, setup, h = f'  Box #({t}) bx = new;\n', 'bx.v = b;', 'bx.v'
    elif place == 'queue':
        decls, setup, h = f'  {t} q[$];\n', 'q.push_back(b);', 'q[0]'
    elif place == 'assoc':
        decls, setup, h = f'  {t} m[string];\n', 'm["k"] = b;', 'm["k"]'
    elif place == 'argument':
        decls, setup, h = '', '', 'h'
    # A null statement when nothing changes, so that the delays before it
    # stay where they are.
    switch = f'{h} = a;' if instances == 'switch' else ';'
    body, lines = access(kind, h, switch, two)
    instance_a = '  bus a(ca);\n' if two else ''
    init_a = 'a.x = 3; ' if two else ''
    classes = (f'class Holder; {t} h; endclass\n'
               'class Box #(type T = int); T v; endclass\n')
    if place == 'argument':
        task = (f'  task automatic run({t} h);\n    {body}\n  endtask\n')
        run = 'run(b);'
    else:
        task = ''
        run = f'{setup}\n    {body}'
    text = f'''{INTERFACE}{classes}module top;
  logic ca = 0, cb = 0;
  always #5 ca = ~ca;
  always #3 cb = ~cb;
{instance_a}  bus b(cb);
{decls}{task}  initial begin
    {init_a}b.x = 9;
    {run}
    $finish;
  end
endmodule
'''
    return text, lines


def cells():
    for place in PLACES:
        for kind in ACCESSES:
            for modport in MODPORTS:
                for instances in INSTANCES:
                    if instances == 'switch' and kind not in PENDING:
                        continue
                    name = f'vif_{place}_{kind}_{modport}_{instances}'
                    text, lines = design(place, kind, modport, instances)
                    yield name, text, lines


def source(name, text):
    return f'''/*
:name: {name}
:description: An access through a virtual interface uses the instance the handle holds when it starts
:tags: hier interface virtual-interface
:type: simulation
:lrm: 1800-2023 25.9 9.4.2
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_vif_matrix.py@1
:top_module: top
:expected_stdout: @{name}.expected
:timeout: 15
*/
// Generated by tools/gen_vif_matrix.py; edit the generator.
`timescale 1ns/1ns
{text}'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    failed = False
    count = 0
    wanted = set()
    for name, text, lines in cells():
        count += 1
        for path, content in ((OUT / f'{name}.sv', source(name, text)),
                              (OUT / f'{name}.expected', '\n'.join(lines) + '\n')):
            wanted.add(path.name)
            if args.check:
                if not path.exists() or path.read_text() != content:
                    print(f'out of date: {path.relative_to(ROOT)}')
                    failed = True
            else:
                path.write_text(content)
    for stale in sorted(OUT.glob('vif_*')):
        if stale.name not in wanted:
            print(f'not generated: {stale.relative_to(ROOT)}')
            failed = True
    print(f'virtual interface matrix: {count} designs')
    return int(failed)


if __name__ == '__main__':
    raise SystemExit(main())
