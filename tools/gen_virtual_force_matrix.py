#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the tests of assign, force and their ends through a virtual
interface (IEEE 1800-2023 10.6, 25.9).

  tools/gen_virtual_force_matrix.py           # writes the files
  tools/gen_virtual_force_matrix.py --check   # exit 1 if a file differs

The components of a virtual interface can be used in procedural statements, so
its variables and nets can be held as those of a named instance are. The axes:
the container of the statements (a file each), how the handle is written, and
what is held. Every statement goes to the instance that the handle holds when
it executes; the other instance keeps its values. The rules for the expected
values: a held variable follows the right side and ignores other writes, keeps
its value when the hold ends, and takes the next write (10.6.1, 10.6.2). A net
returns to what drives it.
"""

import argparse
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / 'tests/suite/hier'

# How the handle is written, with the package or in the container.
HANDLES = {
    'package': 'hold::v',
    'element': 'hold::list[1]',
    'variable_index': 'hold::q[hold::one]',
    'associative': 'hold::map["a"]',
    'property': 'hold::o.v',
    'nested': 'hold::o.next.v',
    'modport': 'hold::m',
    'local': 'l',
}
# The rows: a statement, and what a and b show after it.
# {h} is the handle; show gives data, mem[1], s.x, the net, s.a[1] and t[1].x of both instances.
START = dict(data=1, mem=2, x=3, net=5, row=4, deep=6)


def steps(h):
    """(statements, changes of instance a) in order."""
    return [
        ('hold::src = 8\'hbe;', {}),
        (f'force {h}.data = hold::src;', {'data': 0xbe}),
        ("hold::src = 8'h77;", {'data': 0x77}),
        (f'{h}.data = 9;', {}),
        (f'release {h}.data;', {}),
        (f'{h}.data = 4;', {'data': 4}),
        (f'assign {h}.data = hold::src + 1;', {'data': 0x78}),
        (f'{h}.data = 9;', {}),
        (f'force {h}.data = 5;', {'data': 5}),
        (f'release {h}.data;', {'data': 0x78}),
        (f'deassign {h}.data;', {}),
        (f'{h}.data = 6;', {'data': 6}),
        (f'force {h}.mem[1] = hold::src;', {'mem': 0x77}),
        (f'{h}.mem[1] = 9;', {}),
        (f'release {h}.mem[1];', {}),
        (f'force {h}.s.x = 8;', {'x': 8}),
        (f'release {h}.s.x;', {}),
        (f'force {h}.s.a[1] = hold::src;', {'row': 0x77}),
        (f'{h}.s.a[1] = 9;', {}),
        (f'release {h}.s.a[1];', {}),
        (f'{h}.s.a[1] = 9;', {'row': 9}),
        (f'force {h}.t[1].x = 7;', {'deep': 7}),
        (f'release {h}.t[1].x;', {}),
        (f"force {h}.net = 4'ha;", {'net': 0xa}),
        (f'release {h}.net;', {'net': 5}),
        (f'force {h}.net[1] = 1;', {'net': 7}),
        (f'release {h}.net[1];', {'net': 5}),
        (f"force {{{h}.data, {h}.s.x}} = 16'h1234;", {'data': 0x12, 'x': 0x34}),
        (f'release {{{h}.data, {h}.s.x}};', {}),
        # The hold is of the instance, not of the handle.
        (f'force {h}.data = 1;', {'data': 1}),
        ('hold::swap();', {}),
        (f'release {h}.data; {h}.data = 2;', {'other': 2}),
        ('hold::swap();', {}),
        (f'{h}.data = 9;', {}),
        (f'release {h}.data;', {}),
    ]


# The container: declarations of the package or the unit, and the item of top.
CONTAINERS = {
    'initial': ('', 'initial begin : body\n    virtual bus l;\n    #1;\n{body}\n  end'),
    'always': ('', 'always begin : body\n    automatic virtual bus l;\n    #1;\n{body}\n    wait (0);\n  end'),
    'task': ('', 'task automatic run();\n    virtual bus l;\n    #1;\n{body}\n  endtask\n  initial run();'),
    'argument': ('', 'task automatic run(virtual bus l);\n    #1;\n{body}\n  endtask\n  initial begin\n'
                     '    #0 run(a);\n  end'),
    'fork': ('', 'initial fork\n    begin\n      automatic virtual bus l;\n      #1;\n{body}\n    end\n'
                 '    #1;\n  join'),
    'generate': ('', 'if (1) begin : g\n    initial begin : body\n      virtual bus l;\n      #1;\n{body}\n'
                     '    end\n  end'),
    'method': ('class runner;\n  virtual bus l;\n  task run();\n    #1;\n{body}\n  endtask\nendclass\n',
               'initial begin\n    automatic runner r = new;\n    r.run();\n  end'),
    'static_method': ('class runner;\n  static virtual bus l;\n  static task run();\n    #1;\n{body}\n'
                      '  endtask\nendclass\n', 'initial runner::run();'),
    'program': ('program runner;\n  virtual bus l;\n  initial begin\n    #1;\n{body}\n  end\nendprogram\n',
                'runner r();'),
}


def lines_of(handle, count):
    a, b = dict(START), {k: v + 0x10 if k != 'net' else 5 for k, v in START.items()}
    out = []

    def shown(name, v):
        values = ' '.join(f"{v[k]:{'x' if k == 'net' else '02x'}}"
                          for k in ('data', 'mem', 'x', 'net', 'row', 'deep'))
        return f'{name} {values}'
    for n, (_, changes) in enumerate(steps('')):
        for key, value in changes.items():
            if key == 'other':
                b['data'] = value
            else:
                a[key] = value
        out.append(f'{handle} {n}: {shown("a", a)}, {shown("b", b)}')
    return out


def files():
    for name, (declared, item) in CONTAINERS.items():
        body, expected = [], []
        for handle, text in HANDLES.items():
            body.append(f'    hold::start("{handle}");')
            if 'virtual bus l' in declared + item:
                body.append('    l = hold::v;')
            for statement, _ in steps(text):
                if handle == 'local':
                    statement = statement.replace(
                        'hold::swap();', 'l = l == hold::v ? hold::w : hold::v;')
                body.append(f'    {statement} hold::show();')
            expected += lines_of(handle, len(steps(text)))
        test = f'virtual_force_{name}'
        inner = '\n'.join(body)
        text = f'''/*
:name: {test}
:description: assign, force, deassign and release of what a virtual interface leads to
:tags: interface force
:type: simulation
:lrm: 1800-2023 10.6.1 10.6.2 25.9
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:issue: 408
:generator: gen_virtual_force_matrix.py@1
:top_module: top
:expected_stdout: @{test}.expected
*/
// Generated by tools/gen_virtual_force_matrix.py; edit the generator.
`timescale 1ns/1ns
interface bus;
  logic [7:0] data;
  logic [7:0] mem[2];
  struct {{ logic [7:0] x; int y; logic [7:0] a[2]; }} s, t[2];
  wire [3:0] net;
  assign net = 5;
  modport view(ref data, ref mem, ref s, ref t, inout net);
endinterface
package hold;
  class holder;
    virtual bus v;
    holder next;
  endclass
  virtual bus a, b;  // These two keep their instances.
  virtual bus v, w, list[2], q[$], map[string];
  virtual bus.view m;
  holder o = new;
  int one = 1, n;
  string name;
  logic [7:0] src;
  function automatic void set(virtual bus x);
    list[1] = x;
    q = '{{null, x}};
    map["a"] = x;
    o.v = x;
    o.next = new;
    o.next.v = x;
    m = x;
  endfunction
  // The handles go to the other instance, and back.
  function automatic void swap();
    virtual bus x = v;
    v = w;
    w = x;
    set(v);
  endfunction
  function automatic void start(string text);
    name = text;
    n = 0;
    set(v);
    v.data = {START['data']}; v.mem[1] = {START['mem']}; v.s.x = {START['x']};
    v.s.a[1] = {START['row']}; v.t[1].x = {START['deep']};
    w.data = {START['data'] + 16}; w.mem[1] = {START['mem'] + 16}; w.s.x = {START['x'] + 16};
    w.s.a[1] = {START['row'] + 16}; w.t[1].x = {START['deep'] + 16};
  endfunction
  task automatic show();
    #1 $display("%s %0d: a %h %h %h %h %h %h, b %h %h %h %h %h %h", name, n++, a.data, a.mem[1], a.s.x,
                a.net, a.s.a[1], a.t[1].x, b.data, b.mem[1], b.s.x, b.net, b.s.a[1], b.t[1].x);
  endtask
endpackage
{declared.replace('{body}', inner)}module top;
  bus a();
  bus b();
  initial begin
    hold::a = a;
    hold::b = b;
    hold::v = a;
    hold::w = b;
  end
  {item.replace('{body}', inner)}
  initial #{len(expected) + 5} $finish(0);
endmodule
'''
        yield test + '.sv', text
        yield test + '.expected', '\n'.join(expected) + '\n'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    made = dict(files())
    wrong = [n for n, text in made.items()
             if not (OUT / n).exists() or (OUT / n).read_text() != text]
    if args.check:
        for name in wrong:
            print(f'out of date: tests/suite/hier/{name}')
        return 1 if wrong else 0
    for name in wrong:
        (OUT / name).write_text(made[name])
    print(f'virtual force matrix: {len(made) // 2} tests')
    return 0


if __name__ == '__main__':
    sys.exit(main())
