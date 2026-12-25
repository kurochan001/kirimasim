#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""References to class handles wherever a handle is held (IEEE 1800-2023 13.5.2).

A `ref` argument of a class type is the variable of its actual argument: a
static or automatic variable, a member of a structure, a property, or an
element of an array, a queue, a dynamic array or an associative array. The
script puts the handle in each of these places and uses the argument in each
way, on the VM and with native execution, also with a collection at every safe
point, so that a reference which does not keep its object is seen."""

import argparse
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

COMMON = '''package defs;
  class item;
    int id;
    function new(int i); id = i; endfunction
    virtual function string name(); return $sformatf("item %0d", id); endfunction
  endclass
  class special extends item;
    function new(int i); super.new(i); endfunction
    virtual function string name(); return $sformatf("special %0d", id); endfunction
  endclass
  typedef struct { int n; item h; string s; } pair_t;
  typedef item items_t[$];
  class holder;
    item h, fixed[2:1];
    item q[$], m[string];
    pair_t p, ps[2];
    static item shared;
    task run(input int way); endtask
  endclass

  function automatic void show(string what, item r);
    $display("%s %s", what, r == null ? "null" : r.name());
  endfunction
  function automatic void read(ref item r); show("read", r); endfunction
  function automatic void look(const ref item r); show("look", r); endfunction
  function automatic void make(ref item r, input int id); r = new(id); endfunction
  function automatic void derive(ref item r, input int id);
    special s = new(id);
    r = s;
  endfunction
  function automatic void drop(ref item r); r = null; endfunction
  function automatic void pass(ref item r); make(r, r.id + 1); look(r); r.id += 10; endfunction
  function automatic void swap(ref item a, ref item b);
    item t = a;
    a = b;
    b = t;
  endfunction
  task automatic late(ref item r, input int id);
    #2 show("late", r);
    r = new(id);
    #2 show("later", r);
  endtask
  task automatic until_set(ref item r);
    wait (r != null);
    $display("set at %0t to %0d", $time, r.id);
    @(r);
    $display("changed at %0t to %0d", $time, r.id);
  endtask
endpackage
'''

# Declarations at the module, statements before the way, and the place's name.
PLACES = {
    'static variable': ('  item x;\n', '', 'x'),
    'fixed array': ('  item x[3:0][2];\n', '', 'x[2][1]'),
    'fixed array, run-time index': ('  item x[3:0];\n  int i = 1;\n', '', 'x[i + 1]'),
    'structure member': ('  pair_t x;\n', '', 'x.h'),
    'structure in an array': ('  pair_t x[2];\n', '', 'x[1].h'),
    'automatic variable': ('', 'automatic item x;', 'x'),
    'automatic structure': ('', 'automatic pair_t x[2];', 'x[0].h'),
    'package variable': ('', '', 'pkg::x'),
    'property': ('  holder o;\n', 'o = new;', 'o.h'),
    'property array': ('  holder o;\n', 'o = new;', 'o.fixed[2]'),
    'property structure': ('  holder o;\n', 'o = new;', 'o.p.h'),
    'property array of structures': ('  holder o;\n', 'o = new;', 'o.ps[1].h'),
    'static property': ('', '', 'holder::shared'),
    'queue': ('  item x[$];\n', "x = '{null, null, null};", 'x[1]'),
    'last of a queue': ('  item x[$];\n', "x = '{null, null};", 'x[$]'),
    'dynamic array': ('  item x[];\n', 'x = new[3];', 'x[2]'),
    'associative array': ('  item x[string];\n', '', 'x["k"]'),
    'associative array of structure keys':
        ('  typedef struct { int a; string b; } key_t;\n  item x[key_t];\n', '', "x['{1, \"b\"}]"),
    'queue of structures': ('  pair_t x[$];\n', "x = '{'{1, null, \"a\"}, '{2, null, \"b\"}};",
                            'x[1].h'),
    'associative array of structures': ('  pair_t x[int];\n', "x[4] = '{1, null, \"a\"};", 'x[4].h'),
    'queue in an associative array': ('  items_t x[int];\n', "x[3] = '{null, null};", 'x[3][1]'),
    'property queue': ('  holder o;\n', "o = new; o.q = '{null, null};", 'o.q[0]'),
    'property associative array': ('  holder o;\n', 'o = new;', 'o.m["z"]'),
}
# The places that stay when the task or a fork with a delay runs on.
# Statements with @ for the place, and what they print.
WAYS = {
    'read and write': ('''
      drop(@); read(@); make(@, 3); read(@); look(@); show("here", @);
      drop(@); show("here", @);''',
        ['read null', 'read item 3', 'look item 3', 'here item 3', 'here null']),
    'derived object': ('''
      derive(@, 4); read(@); look(@); @ = new(5); read(@);''',
        ['read special 4', 'look special 4', 'read item 5']),
    'reference passed on': ('''
      @ = new(6); pass(@); show("here", @);''', ['look item 7', 'here item 17']),
    'two references': ('''
      other = new(1); @ = new(2); swap(@, other); show("place", @); show("other", other);
      swap(@, @); show("place", @);''', ['place item 1', 'other item 2', 'place item 1']),
    'across time': ('''
      @ = new(1);
      fork
        late(@, 8);
        begin #1 @ = new(7); #2 show("between", @); end
      join
      show("here", @);''',
        ['late item 7', 'between item 8', 'later item 8', 'here item 8']),
    'waits': ('''
      @ = null;
      fork
        until_set(@);
        begin #3 @ = new(1); #1 @.id = 5; #1 @ = new(2); end
      join''', ['set at 3 to 1', 'changed at 5 to 2']),
}
# What a reference to an element does when the array changes, on its own.
ALONE = {
    'an element that moves and leaves': ('''module t;
  import defs::*;
  item q[$];
  initial begin
    q = '{null, null};
    q[1] = new(1);
    fork
      late(q[1], 9);
      begin
        #1 q.push_front(null);
        #2 show("moved", q[2]);
        q.delete(2);
      end
    join
    $display("%0d", q.size());
  end
endmodule
''', ['late item 1', 'moved item 9', 'later item 9', '2'], ''),
    'no element': ('''module t;
  import defs::*;
  item q[$], d[], m[int];
  int bad = 'x;
  logic [3:0] unknown = 'x;
  initial begin
    d = new[1];
    read(d[4]); make(d[4], 1); $display("%0d", d.size());
    read(m[unknown]); make(m[unknown], 1); $display("%0d", m.num());
    read(m[1]); $display("%0d %0d", m.num(), m[1] == null);
    make(m[2], 7); foreach (m[k]) show("entry", m[k]);
  end
endmodule
''', ['read null', '1', 'read null', '0', 'read null', '1 1', 'entry null', 'entry item 7'], ''),
    'through a base view': ('''module t;
  import defs::*;
  special d[2];
  function automatic void only(const ref item r); show("only", r); endfunction
  initial begin d[1] = new(3); only(d[1]); end
endmodule
''', None, 'error'),
}


def design(place, way):
    declarations, before, name = PLACES[place]
    package = 'package pkg;\n  import defs::*;\n  item x;\nendpackage\n' if '::x' in name else ''
    # @(r) in the package keeps its own sign; here @ stands for the place only.
    text = WAYS[way][0].replace('@', name)
    return f'''{COMMON}{package}module top;
  import defs::*;
{declarations}  item other;
  initial begin
    {before}
    begin{text}
    end
  end
endmodule
'''


def run(args, source, options):
    with tempfile.TemporaryDirectory() as folder:
        path = Path(folder) / 'top.sv'
        path.write_text(source)
        return subprocess.run([args.kirimasim, *options, path], capture_output=True, text=True,
                              timeout=60)


def check(args, place, way):
    expected = WAYS[way][1]
    for options in (['--tier=vm'], ['--tier=auto'], ['--tier=vm', '--collect=every-safe-point']):
        done = run(args, design(place, way), options)
        if done.returncode or done.stdout.splitlines() != expected:
            if args.keep:
                folder = Path(args.keep)
                folder.mkdir(parents=True, exist_ok=True)
                (folder / f'{place}_{way}.sv'.replace(' ', '_')).write_text(design(place, way))
            return (f'{place}, {way}, {" ".join(options)}: exit {done.returncode}, '
                    f'{done.stdout.splitlines()}, expected {expected}; {done.stderr[-300:]}')
    return None


def check_alone(args, name):
    source, expected, message = ALONE[name]
    for options in (['--tier=vm'], ['--tier=auto'], ['--tier=vm', '--collect=every-safe-point']):
        done = run(args, COMMON + source, options)
        if expected is None:
            good = done.returncode == 2 and message in done.stderr and not done.stdout
        else:
            good = done.returncode == 0 and done.stdout.splitlines() == expected
        if not good:
            return (f'{name}, {" ".join(options)}: exit {done.returncode}, '
                    f'{done.stdout.splitlines()}, expected {expected}; {done.stderr[-300:]}')
    return None


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', type=Path, required=True)
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--keep', metavar='FOLDER', help='where to write the designs that fail')
    parser.add_argument('--print', metavar=('PLACE', 'WAY'), nargs=2)
    args = parser.parse_args()
    if args.print:
        print(design(*args.print))
        return 0
    cases = [(place, way) for place in PLACES for way in WAYS]
    with ThreadPoolExecutor(args.jobs) as pool:
        failures = [f for f in pool.map(lambda case: check(args, *case), cases) if f]
        failures += [f for f in pool.map(lambda name: check_alone(args, name), ALONE) if f]
    for failure in failures:
        print(failure, file=sys.stderr)
    total = len(cases) + len(ALONE)
    print(f'class references: {total - len(failures)}/{total} designs')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
