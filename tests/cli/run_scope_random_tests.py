#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""std::randomize of arrays, structures and handles (IEEE 1800-2023 18.12).

18.12 gives the function the rules of the randomize method, so the arrays, the
structures and the constraints are those of run_random_array_tests.py, with
its rules for what a call may give. Here they are variables of a scope: of a
module, of a task, of a class whose method randomizes them, and of a package.
The cases made by hand are about what only such a call has: which names are
random, the arguments of other kinds beside them, and the generator that
gives the values."""

import argparse
import itertools
import random
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import run_random_array_tests as arrays

CALLS = arrays.CALLS
SCOPES = ('module', 'task', 'method', 'package')


def program(shape_name, form_name, scope, seed):
    shape = arrays.SHAPES[shape_name]
    rng = random.Random(f'{shape_name} {form_name} {scope} {seed}')
    kind, legal = arrays.KINDS[shape.kind]
    if shape_name == 'packed':
        legal = range(8)
    made = arrays.FORMS[form_name](shape, rng, legal, '')
    if made is None:
        return None
    text, judge, values, member, setup = (*made, '', '', '')[:5]
    function = member if member.startswith('function') else ''
    if not function and member.startswith('rand '):
        member = member[len('rand '):]
    more = ', more' if 'more;' in member else ''
    variables = [f'{shape.declaration.replace("{T}", kind).removeprefix("rand ")}', 'int rest = 9;',
                 '' if function else member]
    show = [shape.foreach('$display("' + ' '.join(
        '%s' if shape.keys and isinstance(shape.keys[0][k], str) else '%0d'
        for k in range(len(shape.names))) + f' %0d", {", ".join(shape.names)}, {shape.element});'),
        f'$display("rest %0d %0d", rest, {shape.spare or 0});']
    call = (f'$display("call %0d", std::randomize(a{more}) with {{ {shape.size or ""} {text} }});')
    body = [f'{shape.setup} {setup}', *show, f'repeat ({CALLS}) begin', f'  {call}', *('  ' + s for s in show),
            'end']
    inside = '\n'.join('    ' + s for s in body)
    declared = '\n'.join('  ' + v for v in variables)
    types = arrays.TYPES + shape.types.replace('{T}', kind) + function.replace('function int', 'function automatic int')
    if scope == 'module':
        rest = f'module automatic top;\n{declared}\n  initial begin\n{inside}\n  end\nendmodule\n'
    elif scope == 'task':
        rest = f'module top;\n  task automatic run();\n{declared}\n{inside}\n  endtask\n  initial run();\nendmodule\n'
    elif scope == 'method':
        rest = f'class holder;\n{declared}\n  task run();\n{inside}\n  endtask\nendclass\n' \
               'module top;\n  holder o = new;\n  initial o.run();\nendmodule\n'
    else:
        types, rest = '', f'package variables;\n{types}{declared}\nendpackage\n' \
            f'module automatic top;\n  import variables::*;\n  initial begin\n{inside}\n  end\nendmodule\n'
    return types + '\n' + rest, judge, values, legal, shape


# --- Other cases ----------------------------------------------------------------

FIXED = []


def fixed(name, text, want, code=0):
    FIXED.append((name, text, want, code))


fixed('kinds of arguments', """
module top;
  typedef enum bit [2:0] {RED = 1, GREEN = 3, BLUE = 6} color;
  typedef struct { rand int n; rand byte q[$]; int kept; rand color c; } item;
  int row[3], ok, wrong, cap = 7, x;
  bit [7:0] named[string];
  byte dynamic[], bytes[$];
  color c;
  logic [99:0] wide, both[2];
  item r;
  bit signed [3:0] little;
  initial begin
    repeat (20) begin
      ok = std::randomize(row, x, c, wide, little) with {
        foreach (row[i]) row[i] == x + i + cap; x inside {[0:9]}; wide > 100'h1_0000_0000_0000_0000;
        little < 0; };
      if (!ok || row[2] != x + 9 || !(x inside {[0:9]}) || !(c inside {RED, GREEN, BLUE})
          || wide <= 100'h1_0000_0000_0000_0000 || little >= 0) wrong++;
    end
    dynamic = new[2];
    ok = std::randomize(dynamic, bytes);
    if (!ok || dynamic.size() != 2 || bytes.size() != 0) wrong++;
    ok = std::randomize(dynamic, bytes) with {
      dynamic.size() == 3; bytes.size() == 2; foreach (dynamic[i]) dynamic[i] == i - 1;
      foreach (bytes[i]) bytes[i] == i + 7; };
    $display("%0d %p %p", ok, dynamic, bytes);
    named["a"] = 1; named["b"] = 2;
    ok = std::randomize(named) with { named["a"] < named["b"]; named["b"] == 9; };
    if (!ok || named.num() != 2 || named["a"] >= 9) wrong++;
    r.kept = 42;
    ok = std::randomize(r, both) with { r.n == r.kept + 1; r.q.size() == 3; both[0] == both[1] + 1; };
    $display("%0d %0d %0d %0d %b", ok, r.n, r.kept, r.q.size(), r.c inside {RED, GREEN, BLUE});
    if (both[0] != both[1] + 1) wrong++;
    // A contradiction leaves every variable as it is.
    row = '{1, 2, 3}; bytes = '{4}; x = 5;
    ok = std::randomize(row, bytes, x) with { bytes.size() == 2; row[0] > x; x > row[0]; };
    $display("%0d %p %p %0d", ok, row, bytes, x);
    $display("%0d wrong", wrong);
  end
endmodule
""", ["1 '{-1, 0, 1} '{7, 8}", '1 43 42 3 1', "0 '{1, 2, 3} '{4} 5", '0 wrong'])

fixed('names', """
package shared;
  int x;
endpackage
class item;
  rand bit [3:0] v;
  constraint c { v inside {[3:5]}; }
endclass
class holder;
  int list[3], limit = 20;
  item it = new;
  function int go(int limit);
    int x[2];
    return std::randomize(list, x, shared::x, it) with {
      foreach (list[i]) this.list[i] == limit + i; x[0] == 4; shared::x == this.limit; x[1] == it.v;
      list[2] == limit + 2; };
  endfunction
endclass
module top;
  holder o = new;
  int list[2], limit = 5, ok;
  initial begin
    ok = o.go(3);
    $display("%0d %p %0d %b", ok, o.list, shared::x, o.it.v inside {[3:5]});
    // Of two variables of one name, only the one that is an argument is random.
    o.list = '{7, 7, 7};
    ok = std::randomize(list) with { list[0] == o.list[1]; list[1] == limit; };
    $display("%0d %p %p", ok, list, o.list);
    begin : inner
      int limit[1];
      ok = std::randomize(limit) with { limit[0] == top.limit; };
      $display("%0d %p %0d", ok, limit, top.limit);
    end
  end
endmodule
""", ["1 '{3, 4, 5} 20 1", "1 '{7, 5} '{7, 7, 7}", "1 '{5} 5"])

fixed('hooks of a handle', """
class unit;
  rand bit [3:0] v;
  bit [3:0] seen;
  constraint c { v > 2; }
  function void pre_randomize(); $display("before"); endfunction
  function void post_randomize(); $display("after %b", top.row[1] == v); endfunction
endclass
module top;
  unit u = new, none;
  int row[2], ok;
  initial begin
    ok = std::randomize(u, row) with { row[1] == u.v; u.v < 4; };
    $display("%0d %0d", ok, u.v);
    ok = std::randomize(u, row) with { row[1] == u.v; u.v < 2; };
    $display("%0d %0d", ok, u.v);
    ok = std::randomize(none, row) with { row[0] == 6; };
    $display("%0d %0d %b", ok, row[0], none == null);
    ok = std::randomize(u);
    $display("%0d", ok);
  end
endmodule
""", ['before', 'after 1', '1 3', 'before', '0 3', '1 6 1', 'before', 'after 0', '1'])

fixed('a variable named twice', """
module top;
  int a, row[2], ok, wrong;
  initial begin
    repeat (20) begin
      ok = std::randomize(a, a) with { a == 3; };
      if (!ok || a != 3) wrong++;
      ok = std::randomize(row, a, row) with { row[0] == 4; row[1] == a; };
      if (!ok || row[0] != 4 || row[1] != a) wrong++;
    end
    $display("%0d wrong", wrong);
  end
endmodule
""", ['0 wrong'])

# The generator of the process gives the values (18.14), whatever other
# processes draw.
fixed('the generator of the process', """
module top;
  bit [31:0] first[2][4], again[2][4], row[4];
  bit [31:0] one, two;
  task automatic draw(output bit [31:0] to[2][4], output bit [31:0] last);
    process::self().srandom(17);
    foreach (to[i]) begin
      void'(std::randomize(row));
      to[i] = row;
    end
    last = $urandom;
  endtask
  initial begin
    draw(first, one);
    fork repeat (5) void'(std::randomize(row)); join
    draw(again, two);
    $display("%b %b %b %b", first == again, one == two, first[0] != first[1], first[0][0] != first[0][1]);
  end
endmodule
""", ['1 1 1 1'])

fixed('places of a call', """
module top;
  int row[2], n, ok;
  function automatic int sum(); return std::randomize(row) with { row.sum() == 9; row[0] inside {[0:9]}; }; endfunction
  bit go;
  int seen[2];
  always @(posedge go) begin
    if (std::randomize(seen) with { seen[0] == 1; seen[1] == n; }) $display("always %p", seen);
  end
  generate
    for (genvar g = 0; g < 2; g++) begin : each
      int own[2];
      initial #(g + 1) if (std::randomize(own) with { own[0] == g; own[1] == own[0] + 1; }) $display("%0d %p", g, own);
    end
  endgenerate
  initial begin
    ok = sum() && std::randomize(n) with { n == 5; };
    $display("%0d %0d %0d", ok, row[0] + row[1], n);
    assert (std::randomize(row) with { row[0] == 1; row[1] == 2; }) $display("%p", row);
    if (!std::randomize(row) with { row[0] != row[0]; }) $display("none");
    fork
      begin automatic int own[1]; void'(std::randomize(own) with { own[0] == 8; }); $display("%p", own); end
    join
    go = 1;
    #5 $finish(0);
  end
endmodule
""", ['1 9 5', "'{1, 2}", 'none', "'{8}", "always '{1, 5}", "0 '{0, 1}", "1 '{1, 2}"])

REFUSED = """
module top;
  {declared}
  initial void'(std::randomize({name}));
endmodule
"""
for declared, name in (('real r[2];', 'r'), ('struct { randc bit [1:0] c; } s;', 's'),
                       ('int a[2]; int q[$][$];', 'a, q')):
    fixed(f'refused {declared}', REFUSED.format(declared=declared, name=name),
          ['error: unsupported: std::randomize of a variable of this kind (not implemented yet)'], 2)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--kirimasim', required=True)
    parser.add_argument('--seeds', type=int, default=1)
    parser.add_argument('--first-seed', type=int, default=0)
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--only', default='', help='the cases whose name has this text')
    parser.add_argument('--show', action='store_true', help='print the designs and stop')
    args = parser.parse_args()
    args.kirimasim = str(Path(args.kirimasim).resolve())
    cases = []
    for number, (shape, form) in enumerate(itertools.product(arrays.SHAPES, arrays.FORMS)):
        for seed in range(args.first_seed, args.first_seed + args.seeds):
            scope = SCOPES[(number + number // len(arrays.FORMS) + seed) % len(SCOPES)]
            made = program(shape, form, scope, seed)
            if made:
                cases.append((f'{shape} {form} {scope} {seed}', made))
    cases = [c for c in cases if args.only in c[0]]
    chosen = [c for c in FIXED if args.only in c[0]]
    if args.show:
        for name, text, *_ in [(c[0], c[1][0]) for c in cases] + chosen:
            print(f'// {name}\n{text}')
        return 0
    with ThreadPoolExecutor(args.jobs) as pool:
        failures = [f for f in pool.map(lambda c: arrays.generated(args, c), cases) if f]
        failures += [f for f in pool.map(lambda c: arrays.by_hand(args, c), chosen) if f]
    for failure in failures:
        print(failure)
    print(f'{len(cases) + len(chosen)} cases, {len(failures)} failed')
    return int(bool(failures) or not cases + chosen)


if __name__ == '__main__':
    sys.exit(main())
