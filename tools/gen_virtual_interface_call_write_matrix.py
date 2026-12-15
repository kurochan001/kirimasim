#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Writes through the subroutines of an interface called through a virtual
interface (IEEE 1800-2023 25.9, 25.7; #149).

A task or function of an interface called through a virtual interface is
the subroutine of the instance the handle holds when the call starts, so
what it writes is that instance's variable, and what a later call reads
is that variable too: there is no storage of the handle's own.

Where the handle lives (module variable, class property, a class's type
parameter, queue element, associative array element, argument) x the call
(a task that writes, a void function that writes, a function that reads
after a write through the handle and a direct one, a task that writes
after waiting on the instance's clock) x modport (none, one) x instances
(one; two; the handle changed while the waiting task is pending). The
subroutines have the default static lifetime of an interface's, as the
issue's design has. The generator computes each expected output from the
rule above; no other simulator's output is used.

Instance a's clock rises at 5, 15, ...; instance b's at 3, 9, 15, ...
"""
import argparse
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / 'tests/suite/hier'
PREFIX = 'virtual_interface_call_write_'
PLACES = ('module', 'class', 'parameter', 'queue', 'assoc', 'argument')
CALLS = ('task', 'function', 'read_back', 'waiting_task')
MODPORTS = ('none', 'tb')
INSTANCES = ('one', 'two', 'switch')

INTERFACE = '''interface bus(input logic clk);
  logic [7:0] x;
  modport tb(input clk, output x, import put, import set, import get, import put_late);
  task put(input logic [7:0] v);
    x = v;
  endtask
  function void set(input logic [7:0] v);
    x = v;
  endfunction
  function logic [7:0] get();
    return x;
  endfunction
  task put_late(input logic [7:0] v);
    @(posedge clk);
    x = v;
  endtask
endinterface
'''


def call(kind, h, switch, two):
    """The statements of one call through handle expression h, with the
    statement `switch` that points the handle at instance a (a null
    statement if none), and the lines they print."""
    both = '$display("%0d %0d", a.x, b.x);' if two else '$display("%0d", b.x);'
    after = (lambda bx: [f'3 {bx}'] if two else [f'{bx}'])
    if kind == 'task':
        return f"{h}.put(8'd42);\n    {both}", after(42)
    if kind == 'function':
        return f"{h}.set(8'd42);\n    {both}", after(42)
    if kind == 'read_back':
        # The write through the handle and the direct one reach the same
        # variable, so the read sees the later.
        return (f"{h}.set(8'd17);\n    b.put(8'd42);\n"
                f'    $display("get %0d", {h}.get());\n    {both}',
                ['get 42'] + after(42))
    if kind == 'waiting_task':
        # The call stays in b, whose clock rises at 3, after the handle
        # changes at 1.
        return (f"fork #1 {switch} join_none\n    {h}.put_late(8'd42);\n"
                f'    $display("at %0t", $time);\n    {both}',
                ['at 3'] + after(42))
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
    switch = f'{h} = a;' if instances == 'switch' else ';'
    body, lines = call(kind, h, switch, two)
    instance_a = '  bus a(ca);\n' if two else ''
    init_a = 'a.x = 3; ' if two else ''
    classes = (f'class Holder; {t} h; endclass\n'
               'class Box #(type T = int); T v; endclass\n')
    if place == 'argument':
        task = f'  task automatic run({t} h);\n    {body}\n  endtask\n'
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
        for kind in CALLS:
            for modport in MODPORTS:
                for instances in INSTANCES:
                    if instances == 'switch' and kind != 'waiting_task':
                        continue
                    name = f'{PREFIX}{place}_{kind}_{modport}_{instances}'
                    text, lines = design(place, kind, modport, instances)
                    yield name, text, lines


def source(name, text):
    return f'''/*
:name: {name}
:description: A subroutine of an interface called through a virtual interface writes the instance the handle holds
:tags: hier interface virtual-interface
:type: simulation
:lrm: 1800-2023 25.9 25.7
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:issue: 149
:generator: gen_virtual_interface_call_write_matrix.py@1
:top_module: top
:expected_stdout: @{name}.expected
:timeout: 15
*/
// Generated by tools/gen_virtual_interface_call_write_matrix.py; edit the generator.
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
    for stale in sorted(OUT.glob(PREFIX + '*')):
        if stale.name not in wanted:
            print(f'not generated: {stale.relative_to(ROOT)}')
            failed = True
    print(f'virtual interface call writes: {count} designs')
    return int(failed)


if __name__ == '__main__':
    raise SystemExit(main())
