#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The type operator as an operand (IEEE 1800-2023 6.23, 6.22.1).

Equality, inequality and their case forms take two type operators, and so do
a case statement and its items; the result is known once the design is
elaborated. The script compares pairs of types in every place where an
expression stands, on the VM and with native execution, and prints the same
answer that the matching rules of 6.22.1 give."""

import argparse
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

DECLARATIONS = '''
  typedef bit node_t;
  typedef node_t again_t;
  typedef bit [7:0] octet_t;
  typedef byte unsigned ubyte_t;
  typedef struct { int a; } first_t;
  typedef struct { int a; } second_t;
  typedef enum { RED, GREEN } color_t;
  typedef int queue_t[$];
  class one #(type T = int); T held; endclass
  class two; endclass
  first_t x1, x2;
  second_t y1;
  struct { int a; } s1, s2;
  struct { int a; } s3;
  logic [3:0] nibble;
  logic [0:3] turned;
  reg [3:0] as_reg;
  int fixed[3:0], other[0:3], same_fixed[3:0];
'''
# Two types and whether they match.
PAIRS = [
    ('int', 'int', True), ('int', 'integer', False), ('bit', 'logic', False),
    ('logic', 'reg', True), ('node_t', 'bit', True), ('again_t', 'node_t', True),
    ('int', 'bit signed [31:0]', True), ('int', 'bit [31:0]', False),
    ('ubyte_t', 'octet_t', True), ('byte', 'octet_t', False),
    ('first_t', 'second_t', False), ('x1', 'x2', True), ('x1', 'y1', False),
    ('x1', 'first_t', True), ('s1', 's2', True), ('s1', 's3', False),
    ('color_t', 'int', False), ('color_t', 'color_t', True),
    ('nibble', 'as_reg', True), ('nibble', 'turned', False),
    ('fixed', 'same_fixed', True), ('fixed', 'other', False),
    ('queue_t', 'queue_t', True), ('one#(int)', 'one#()', True),
    ('one#(int)', 'one#(bit)', False), ('one#(int)', 'two', False),
    ('real', 'realtime', True), ('real', 'shortreal', False), ('string', 'string', True),
    ('nibble + 5\'d1', 'logic [4:0]', True),
]
# Statements that print the answer of A == B as one digit; `{n}` numbers them.
PLACES = {
    'argument': '$display("%0d", type(A) == type(B));',
    'case equality': '$display("%0d", type(A) === type(B));',
    'inequality': '$display("%0d", !(type(A) != type(B)));',
    'case inequality': '$display("%0d", !(type(A) !== type(B)));',
    'condition': '$display("%0d", (type(A) !== type(B)) ? 0 : 1);',
    'if': 'if (type(A) == type(B)) $display("1"); else $display("0");',
    'case': 'case (type(A)) type(event): $display("2"); type(B): $display("1"); '
            'default: $display("0"); endcase',
    'unique case': 'unique case (type(A)) type(B): $display("1"); default: $display("0"); endcase',
    'item list': 'case (type(A)) type(event), type(B): $display("1"); default: $display("0"); '
                 'endcase',
    'operand': '$display("%0d", (type(A) == type(B)) + 0 && 1);',
    'local': 'begin automatic bit yes = type(A) == type(B); $display("%0d", yes); end',
    'loop': 'begin automatic int n = 0; while (type(A) == type(B) && n < 1) n++; '
            '$display("%0d", n); end',
    'argument of a function': '$display("%0d", keep(type(A) == type(B)));',
    'variable': '$display("%0d", v{n});',
    'net': '#1 $display("%0d", w{n});',
    'combinational': '#1 $display("%0d", c{n});',
    'parameter': '$display("%0d", P{n});',
}
ITEMS = {
    'variable': '  bit v{n} = type(A) == type(B);\n',
    'net': '  wire w{n} = type(A) == type(B) ? 1\'b1 : 1\'b0;\n',
    'combinational': '  bit c{n};\n  always_comb c{n} = type(A) == type(B);\n',
    'parameter': '  localparam bit P{n} = type(A) == type(B);\n',
}
# Designs of their own: a type that a class, a function or a module is given.
ALONE = {
    'type parameters': ('''module kind #(type T = int, string N = "");
  initial begin
    case (type(T))
      type(int): $display("%s int", N);
      type(string): $display("%s string", N);
      type(real), type(shortreal): $display("%s real", N);
      default: $display("%s other", N);
    endcase
  end
endmodule
module top;
  class box #(type T = bit);
    static function string name();
      if (type(T) == type(int)) return "int";
      case (type(T))
        type(string): return "string";
        type(int): return "never";
        default: return "other";
      endcase
    endfunction
    function bit same(); return type(this) == type(box#(int)); endfunction
  endclass
  kind #(int, "a") a();
  kind #(.T(string), .N("b")) b();
  kind #(shortreal, "c") c();
  kind #(logic [2:0], "d") d();
  box #(int) i = new;
  box #(string) s = new;
  initial begin
    #1 $display("%s %s %s", box#(int)::name(), box#(string)::name(), box#()::name());
    $display("%0d %0d", i.same(), s.same());
  end
endmodule
''', ['a int', 'b string', 'c real', 'd other', 'int string other', '1 0']),
    'operands are not evaluated': ('''module top;
  int calls;
  function int count(); calls++; return 1; endfunction
  initial begin
    if (type(count()) == type(int)) $display("int");
    case (type(count())) type(int): $display("int again"); endcase
    $display("%0d", calls);
  end
endmodule
''', ['int', 'int again', '0']),
    'constraint and assertion': ('''module top #(type T = int);
  bit clk;
  class c;
    rand bit [3:0] x;
    constraint k { if (type(T) == type(int)) x == 4'd9; else x == 4'd1; }
  endclass
  c o = new;
  always @(posedge clk) assert (type(T) == type(int)) $display("held"); else $display("not");
  initial begin
    void'(o.randomize());
    $display("%0d", o.x);
    #1 clk = 1;
    #1 $finish;
  end
endmodule
''', ['9', 'held']),
}


def source(place, pairs):
    items, statements = '', ''
    for n, (a, b, _) in enumerate(pairs):
        put = lambda t: t.replace('{n}', str(n)).replace('type(A)', f'type({a})') \
            .replace('type(B)', f'type({b})')
        items += put(ITEMS.get(place, ''))
        statements += '    ' + put(PLACES[place]) + '\n'
    return ('module top;\n' + DECLARATIONS +
            '  function automatic bit keep(bit given); return given; endfunction\n' + items +
            '  initial begin\n' + statements + '  end\nendmodule\n')


def run(args, text, expected, what):
    covered = ['--tier=auto', '--code-coverage=line,branch,expression', '--coverage=c.json']
    for options in (['--tier=vm'], ['--tier=auto'], covered):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'top.sv'
            path.write_text(text)
            done = subprocess.run([args.kirimasim.resolve(), *options, path], capture_output=True,
                                  text=True, timeout=120, cwd=folder)
        printed = done.stdout.splitlines()
        if done.returncode or printed != expected:
            bad = [k for k, (x, y) in enumerate(zip(printed, expected)) if x != y]
            return (f'{what}, {" ".join(options)}: exit {done.returncode}, lines {bad[:6]} differ, '
                    f'{printed[:12]}; {done.stderr[-400:]}')
    return None


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', type=Path, required=True)
    parser.add_argument('--jobs', type=int, default=4)
    args = parser.parse_args()
    # type(b) == type(a) is the same question.
    pairs = PAIRS + [(b, a, same) for a, b, same in PAIRS]
    expected = [str(int(same)) for _, _, same in pairs]
    cases = [(source(place, pairs), expected, place) for place in PLACES]
    cases += [(text, lines, name) for name, (text, lines) in ALONE.items()]
    with ThreadPoolExecutor(args.jobs) as pool:
        failures = [f for f in pool.map(lambda case: run(args, *case), cases) if f]
    for failure in failures:
        print(failure, file=sys.stderr)
    print(f'type operands: {len(cases) - len(failures)}/{len(cases)} designs, '
          f'{len(pairs)} pairs of types in each place')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
