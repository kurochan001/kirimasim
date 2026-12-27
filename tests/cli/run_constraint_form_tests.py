#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Forms of constraints (IEEE 1800-2023 18.5): array reductions (18.5.7.2),
`disable soft` (18.5.13.2), `default` and tolerance ranges in `dist` (18.5.3,
11.4.13), static blocks (18.5.10), sizes in `solve before` (18.5.9) and
prototypes without a block (18.5.1).

Where the values are few, the script lists every solution itself and compares
the set of values that many calls give, and their frequencies, with it."""

import argparse
import itertools
import random
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

KINDS = ('fixed', 'down', 'dynamic', 'queue')
METHODS = {
    'sum': lambda a, b: a + b,
    'product': lambda a, b: a * b,
    'and': lambda a, b: a & b,
    'or': lambda a, b: a | b,
    'xor': lambda a, b: a ^ b,
}
IDENTITY = {'sum': 0, 'product': 1, 'and': -1, 'or': 0, 'xor': 0}


def fold(method, values, width, signed):
    result = IDENTITY[method]
    for value in values:
        result = METHODS[method](result, value)
    result &= (1 << width) - 1
    return result - (1 << width) if signed and result >> (width - 1) else result


def declaration(kind, element, name, size):
    return {
        'fixed': f'rand {element} {name}[{size}];',
        'down': f'rand {element} {name}[{size}:1];',
        'dynamic': f'rand {element} {name}[];',
        'queue': f'rand {element} {name}[$];',
    }[kind]


# How an element goes into the reduction: the clause, its type (None for the
# element's own) and its value from the element and the index.
CLAUSES = {
    'plain': ('()', None, lambda v, i: v),
    'wide': ("() with (int'(item))", (32, True), lambda v, i: v),
    'named': ("(x) with (x == 1)", (1, False), lambda v, i: int(v == 1)),
    'index': ("() with (item * item.index)", (32, True), lambda v, i: v * i),
    'state': ("() with (int'(item) + weights[item.index])", (32, True), lambda v, i: v + 3 - i),
    'other': ("() with (int'(item) ^ int'(o))", (32, True), None),
}


def reduction(kind, method, clause, seed):
    """Every solution of `method` compared with a bound over a few elements."""
    rng = random.Random(f'{kind} {method} {clause} {seed}')
    size, width, signed = rng.choice([1, 2, 3]), 2, rng.random() < 0.5
    first = 1 if kind == 'down' else 0
    element = f'bit {"signed " if signed else ""}[{width - 1}:0]'
    text, given, value = CLAUSES[clause]
    result = given or (width, signed)
    domain = range(-2, 2) if signed else range(4)
    others = range(4) if clause == 'other' else [0]
    relation, holds = rng.choice([('==', lambda a, b: a == b), ('!=', lambda a, b: a != b),
                                  ('<=', lambda a, b: a <= b), ('>', lambda a, b: a > b)])

    def reduced(values, other):
        items = [value(v, i + first) if value else v ^ other for i, v in enumerate(values)]
        return fold(method, items, *result)

    # The down-counting array prints its elements from the highest index.
    every = [(values, o) for values in itertools.product(domain, repeat=size) for o in others]
    bound = rng.choice([reduced(*one) for one in every])
    wanted = {(*(reversed(values) if kind == 'down' else values), o)
              for values, o in every if holds(reduced(values, o), bound)}
    sized = f'constraint cs {{ a.size() == {size}; }}' if kind in ('dynamic', 'queue') else ''
    body = f'''module top;
  class c;
    {declaration(kind, element, 'a', size)}
    rand bit [1:0] o;
    int weights[4] = '{{3, 2, 1, 0}};
    {sized}
    constraint cr {{ a.{method}{text} {relation} {bound}; {'' if clause == 'other' else 'o == 0;'} }}
  endclass
  c x = new;
  initial repeat ({40 * max(len(wanted), 1)}) begin
    if (x.randomize() == 0) $display("failed");
    else begin foreach (x.a[i]) $write("%0d ", x.a[i]); $display("%0d", x.o); end
  end
endmodule
'''
    def check(lines):
        if not wanted:
            return None if set(lines) == {'failed'} else 'randomize() met no solution'
        got = {tuple(map(int, line.split())) if line != 'failed' else line for line in lines}
        return None if got == wanted else (f'gave {sorted(map(str, got - wanted))[:4]} too, '
                                           f'never {sorted(map(str, wanted - got))[:4]}')
    return f'{kind} {method} {clause} {seed}', body, check


def weights(name, declared, constraint, wanted, calls=4000, prefix=''):
    """The frequency of each value of x against its weight (18.5.3)."""
    total = sum(wanted.values())
    body = f'''module top;
  class c;
    {prefix}
    {declared}
    constraint k {{ {constraint} }}
  endclass
  c o = new;
  initial repeat ({calls}) begin void'(o.randomize()); $display("%0d", o.x); end
endmodule
'''

    def check(lines):
        counts = {}
        for line in lines:
            counts[int(line)] = counts.get(int(line), 0) + 1
        for value in set(counts) | set(wanted):
            share = wanted.get(value, 0) / total
            mean, got = calls * share, counts.get(value, 0)
            # Six standard deviations: one false failure in many millions.
            if abs(got - mean) > 6 * (calls * share * (1 - share)) ** 0.5 + 1e-9:
                return f'{value} came {got} times, not about {mean:.0f}'
        return None
    return name, body, check


def exact(name, body, lines):
    return name, body, lambda got: None if got == lines else f'printed {got}, not {lines}'


def in_class(items, calls, prefix=''):
    return f'''module top;
  {prefix}
  class c;
{items}
  endclass
  c o = new;
  initial begin
{calls}
  end
endmodule
'''


RETRY = 'bad = 0; repeat (200) if (o.randomize() == 0 || !({0})) bad++; $display("%0d", bad);'


def soft_cases():
    def holds(name, items, *conditions, setup=''):
        body = in_class(items, '    automatic int bad;\n' + '\n'.join(
            '    ' + RETRY.format(c) for c in conditions), setup)
        return exact(name, body, ['0'] * len(conditions))

    def values(name, items, wanted, call='o.randomize()', shown='o.x', setup='', count=400):
        body = in_class(items, f'    repeat ({count}) begin if ({call} == 0) $display("failed"); '
                               f'else $display("%0d", {shown}); end', setup)
        return name, body, lambda got: (None if {int(v) for v in got if v != 'failed'} == wanted and
                                        'failed' not in got
                                        else f'gave {sorted(set(got))}, not {sorted(wanted)}')

    x = '    rand bit [2:0] x, y;\n'
    all_values = set(range(8))
    yield values('a lower soft item is discarded', x + '''    constraint a { soft x == 3; }
    constraint b { disable soft x; }
    constraint k { soft x inside {1, 2}; }''', {1, 2})
    yield values('nothing is left', x + '''    constraint a { soft x == 3; }
    constraint b { disable soft x; }''', all_values)
    yield values('a higher soft item stays', x + '''    constraint b { disable soft x; }
    constraint a { soft x == 3; }''', {3})
    yield values('another variable stays', x + '''    constraint a { soft x == 3; soft y == 2; }
    constraint b { disable soft y; }''', {3})
    yield values('an item that names both goes', x + '''    constraint a { soft x + y == 3; }
    constraint b { disable soft y; }''', all_values)
    # A condition around a soft item is not part of it.
    yield values('the condition of an implication', x + '''    constraint a { (y < 8) -> soft x == 3; }
    constraint b { disable soft y; }''', {3})
    yield values('the condition of an if', x + '''    constraint a { if (y < 8) soft x == 3; }
    constraint b { disable soft y; }''', {3})
    yield values('an implication inside the item', x + '''    constraint a { soft ((y < 8) -> x == 3); }
    constraint b { disable soft y; }''', all_values)
    yield values('a condition of the state that holds', x + '''    bit on = 1;
    constraint a { soft x == 3; }
    constraint b { if (on) disable soft x; }''', all_values)
    yield values('a condition of the state that does not hold', x + '''    bit on = 0;
    constraint a { soft x == 3; }
    constraint b { if (on) disable soft x; else soft y == 1; }''', {3})
    def derived(name, base, items, wanted):
        made = values(name, items, wanted, setup=f'class base; rand bit [2:0] x; {base} endclass')
        return made[0], made[1].replace('class c;', 'class c extends base;'), made[2]

    yield derived('a derived class disables', 'constraint a { soft x == 3; }',
                  '    constraint b { disable soft x; }', all_values)
    yield derived('a base class does not', 'constraint b { disable soft x; }',
                  '    constraint a { soft x == 3; }', {3})
    yield values('an inline block', x + '    constraint a { soft x == 3; }', all_values,
                 call='o.randomize() with { disable soft x; }')
    yield values('an inline block and its own soft item', x + '    constraint a { soft x == 3; }',
                 {5}, call='o.randomize() with { disable soft x; soft x == 5; }')
    yield values('a block that is off', x + '''    constraint a { soft x == 3; }
    constraint b { disable soft x; }
    function new; b.constraint_mode(0); endfunction''', {3})
    yield values('an element', '''    rand bit [1:0] a[2];
    constraint k { foreach (a[i]) soft a[i] == 2; }
    constraint b { disable soft a[1]; }''', {8, 9, 10, 11}, shown='4 * o.a[0] + o.a[1]')
    yield values('each element', '''    rand bit [1:0] a[2];
    constraint k { foreach (a[i]) soft a[i] == 2; }
    constraint b { foreach (a[i]) if (i == 0) disable soft a[i]; }''', {2, 6, 10, 14},
                 shown='4 * o.a[0] + o.a[1]')
    yield values('an element of a reduction', '''    rand bit [1:0] a[2];
    constraint k { soft a.sum() with (int'(item)) == 0; }
    constraint b { disable soft a[1]; }''', set(range(16)), shown='4 * o.a[0] + o.a[1]')
    yield values('the size of an array', '''    rand bit a[];
    constraint k { a.size() inside {[1:3]}; soft a.size() == 2; }
    constraint b { disable soft a.size(); }''', {1, 2, 3}, shown='o.a.size()')
    yield values('the size, and an item that also reads an element', '''    rand bit [1:0] q[$];
    constraint k { q.size() == 1; soft (q.size() == 1 && q[0] == 2); }
    constraint b { disable soft q.size(); }''', {0, 1, 2, 3}, shown='o.q[0]')
    yield values('through a handle', '''    rand inner h = new;
    constraint b { disable soft h.x; }''', all_values, shown='o.h.x',
                 setup='class inner; rand bit [2:0] x; constraint a { soft x == 3; } endclass')
    yield values('the same name of another object', '''    rand inner h = new, g = new;
    constraint b { disable soft h.x; }''', {3}, shown='o.g.x',
                 setup='class inner; rand bit [2:0] x; constraint a { soft x == 3; } endclass')
    yield weights('the weights of a soft dist', 'rand bit [3:0] x;',
                  'soft x == 5; disable soft x; soft x dist {5 := 1, 8 := 3};', {5: 1, 8: 3})
    yield ('std::randomize', '''module top;
  bit [2:0] x, y;
  initial begin
    repeat (400) begin
      void'(std::randomize(x, y) with { soft x == 3; soft y == 4; disable soft x; });
      $display("%0d", y * 8 + x);
    end
  end
endmodule
''', lambda got: None if {int(v) for v in got} == set(range(32, 40)) else f'{sorted(set(got))}')
    yield exact('std::randomize, an item after it', '''module top;
  bit [2:0] x;
  initial begin
    automatic int bad = 0;
    repeat (100)
      if (!std::randomize(x) with { soft x == 3; disable soft x; soft x == 5; } || x != 5) bad++;
    $display("%0d", bad);
  end
endmodule
''', ['0'])


def cases(seeds):
    for kind in KINDS:
        for method in METHODS:
            for clause in CLAUSES:
                for seed in range(seeds):
                    yield reduction(kind, method, clause, seed)
    yield exact('a reduction of no elements', in_class('''    rand byte a[], b[$];
    rand bit signed [2:0] s, p, n, o, x;
    constraint k { a.size() == 0; b.size() == 0; s == a.sum(); p == b.product(); n == a.and();
                   o == b.or(); x == a.xor(); }''',
                                                       '    $display("%0d", o.randomize());\n'
                                                       '    $display("%0d %0d %0d %0d %0d", o.s, o.p, '
                                                       'o.n, o.o, o.x);'), ['1', '0 1 -1 0 0'])
    yield exact('the size is chosen before a reduction', in_class('''    rand bit [3:0] a[];
    constraint k { a.size() inside {[2:4]}; a.sum() with (int'(item)) == 9; }''',
                                                                  '    automatic int bad;\n    ' +
                                                                  RETRY.format(
                                                                      "o.a.sum() with (int'(item)) == 9")),
                ['0'])
    yield exact('a reduction inside another and in a foreach', in_class('''    rand bit [1:0] a[2], b[2];
    rand bit [3:0] t[2];
    constraint k { a.sum(x) with (b.sum(y) with (int'(x) * int'(y))) == 6;
                   foreach (t[i]) t[i] == b.sum() with (int'(item) * (item.index + i)); }''',
                                                                        '    automatic int bad;\n    ' +
                                                                        RETRY.format('''
      (o.a[0] + 0 + o.a[1]) * (0 + o.b[0] + o.b[1]) == 6 &&
      o.t[0] == 0 + o.b[1] && o.t[1] == 0 + o.b[0] + 2 * o.b[1]''')), ['0'])
    yield exact('an array of the state, a condition and an inline block', in_class(
        '''    rand bit [3:0] x; rand bit [1:0] a[3];
    int w[$] = '{1, 2, 3};
    constraint k { x == w.sum(); if (x > 2) a.sum() with (int'(item)) == 4; }''',
        '    automatic int bad;\n    ' +
        RETRY.format("o.x == 6 && o.a.sum() with (int'(item)) == 4") +
        '\n    $display("%0d", o.randomize() with { o.a.sum() with (int\'(item)) == 5; });'
        '\n    $display("%0d", o.randomize() with { a.sum() with (int\'(item)) > 3; a[0] == 0; });'
        '\n    $display("%0d", o.a[1] + 0 + o.a[2]);'), ['0', '0', '1', '4'])
    yield from soft_cases()
    x4 = 'rand bit [3:0] x;'
    yield weights('default has the values that are left', x4, 'x dist {0 := 1, 1 := 1, default :/ 2};',
                  {0: 7, 1: 7, **{v: 1 for v in range(2, 16)}})
    yield weights('default first, and an overlap of the others', x4,
                  'x dist {default :/ 6, [0:7] :/ 8, [4:9] := 1};',
                  {**{v: 1 for v in range(4)}, **{v: 2 for v in range(4, 8)}, 8: 1, 9: 1,
                   **{v: 1 for v in range(10, 16)}})
    yield weights('default of weight zero', x4, 'x dist {[2:3] :/ 1, default :/ 0};', {2: 1, 3: 1})
    yield weights('a named value of weight zero', 'rand bit [1:0] x;', 'x dist {1 := 0, default :/ 5};',
                  {0: 1, 2: 1, 3: 1})
    yield weights('default alone', 'rand bit [1:0] x;', 'x dist {default :/ 1};',
                  {v: 1 for v in range(4)})
    yield weights('default of a signed type', 'rand bit signed [2:0] x;',
                  'x dist {[-1:1] :/ 5, default :/ 5};',
                  {**{v: 5 for v in (-1, 0, 1)}, **{v: 3 for v in (-4, -3, -2, 2, 3)}})
    yield weights('default and another constraint', x4, 'x < 6; x dist {[0:3] :/ 1, default :/ 1};',
                  {**{v: 1 for v in range(4)}, 4: 2, 5: 2})
    yield weights('a range that the state gives', x4, 'x dist {[lo:hi] :/ 1, default :/ 1};',
                  {**{v: 5 for v in range(3, 6)}, **{v: 15 / 13 for v in range(16) if v not in (3, 4, 5)}},
                  prefix='bit [3:0] lo = 3, hi = 5;')
    yield weights('tolerances', x4, 'x dist {[5 +/- 1] := 1, [10 +%- 20] :/ 3};',
                  {4: 1, 5: 1, 6: 1, 8: .6, 9: .6, 10: .6, 11: .6, 12: .6})
    yield weights('a tolerance in inside', 'rand bit signed [5:0] x;', 'x inside {[-20 +%- 10], [3 +/- -1]};',
                  {v: 1 for v in (-22, -21, -20, -19, -18, 2, 3, 4)})
    yield exact('default with more bits than are listed', in_class(
        '''    rand int x, y; rand bit [31:0] z;
    constraint k { x dist {[-5:5] := 0, default :/ 1}; y dist {0 :/ 1, default :/ 0};
                   z dist {[1:32'hffff_fffe] :/ 0, default :/ 1}; x + y > 0; }''',
        '    automatic int bad;\n    ' +
        RETRY.format("o.x > 5 && o.y == 0 && o.z inside {0, 32'hffff_ffff}")), ['0'])
    yield exact('a static block', '''module top;
  class c;
    rand bit [3:0] v, w;
    static constraint s { v == 5; }
    constraint d { w == 6; }
    function void off(); s.constraint_mode(0); endfunction
  endclass
  class e extends c; static constraint s { v == 9; } endclass
  c a = new, b = new; e x = new;
  function automatic int fives(c o);
    repeat (100) begin void'(o.randomize()); fives += (o.v == 5) + 1000 * (o.w == 6); end
  endfunction
  initial begin
    $display("%0d %0d", a.s.constraint_mode(), fives(a) == 100100);
    a.s.constraint_mode(0); a.d.constraint_mode(0);
    $display("%0d %0d %0d", b.s.constraint_mode(), b.d.constraint_mode(), x.s.constraint_mode());
    $display("%0d %0d", fives(b) < 100100, fives(b) >= 100000);
    b.s.constraint_mode(1);
    $display("%0d %0d", a.s.constraint_mode(), fives(b) == 100100);
    void'(x.randomize()); $display("%0d", x.v);
    b.off(); $display("%0d", a.s.constraint_mode());
    a.constraint_mode(1); $display("%0d %0d", b.s.constraint_mode(), fives(a) == 100100);
    b.constraint_mode(0); $display("%0d %0d", a.s.constraint_mode(), a.d.constraint_mode());
  end
endmodule
''', ['1 1', '0 1 0', '1 1', '1 1', '9', '0', '1 1', '0 1'])
    yield exact('sizes in solve before', '''module top;
  class inner; rand bit v[]; constraint z { v.size() inside {[1:3]}; } endclass
  class c;
    rand bit q[$]; rand bit [3:0] x, y; rand inner h = new;
    constraint k { q.size() inside {[2:4]}; q.size() == 4 -> x == 12; q.size() != 4 -> x == 0;
                   x > 10; y == x; h.v.size() == 2; }
    constraint o { solve q.size() before x; solve this.q.size, h.v.size before y; }
  endclass
  class d; rand bit a[]; rand bit [1:0] n; constraint k { a.size() < 4; a.size() == n; solve n before a.size(); }
  endclass
  c o = new; d p = new;
  initial begin
    $display("%0d %0d %0d %0d", o.randomize(), o.q.size(), o.x, o.h.v.size());
    $display("%0d", o.randomize() with { solve y before x; });
    $display("%0d %0d", p.randomize(), p.a.size() == p.n);
  end
endmodule
''', ['1 4 12 2', '1', '1 1'])
    yield exact('a size that no constraint is left for', '''module top;
  class base;
    rand bit a[], q[$]; rand bit [1:0] n, x;
    constraint s { soft a.size() == 6; soft q.size() == 3; }
    constraint e { foreach (a[i]) a[i] == (i == 1); }
  endclass
  class none extends base; constraint d { disable soft a.size(); disable soft q.size; } endclass
  class later extends none; constraint t { soft a.size() == 4; } endclass
  class ordered; rand bit a[], b[]; rand bit [1:0] x;
    constraint o { solve a.size() before x; solve x before b.size; b.size() < 4; b.size() == x; } endclass
  base b = new; none m = new; later l = new; ordered o = new;
  function automatic void show(base o);
    o.a = '{0, 0}; o.q = '{0, 0, 0, 0, 0};
    void'(o.randomize());
    $display("%0d %0d %0d", o.a.size(), o.q.size(), o.a[1]);
  endfunction
  initial begin
    show(b); show(m); show(l);
    b.a = '{0, 0, 0}; b.n = 1;
    void'(b.randomize() with { disable soft a.size(); });
    $display("%0d", b.a.size());
    b.a = '{0, 0, 0};
    void'(b.randomize() with { disable soft a.size(); foreach (a[i]) soft a.size() + a[i] == 0; });
    $display("%0d", b.a.size());
    o.a = '{1, 0, 1, 0, 1}; void'(o.randomize());
    $display("%0d %0d", o.a.size(), o.b.size() == o.x);
  end
endmodule
''', ['6 3 1', '2 5 1', '4 5 1', '3', '3', '5 1'])
    # The size of a is 0 or 1, and that of b 0 to 4, but only 0 with a's 0.
    for first, second, wanted in (('a', 'b', {0: 5, 5: 1, 6: 1, 7: 1, 8: 1, 9: 1}),
                                  ('b', 'a', {0: 1, 5: 1, 6: 2, 7: 2, 8: 2, 9: 2})):
        name, body, check = weights(
            f'the size of {first} before that of {second}', 'rand bit b[], a[];',
            'a.size() < 2; b.size() < 5; a.size() == 0 -> b.size() == 0; '
            f'}} constraint o {{ solve {first}.size() before {second}.size();', wanted)
        yield name, body.replace('o.x', '5 * o.a.size() + o.b.size()'), check
    yield exact('a prototype without a block', '''module top;
  class c; rand bit [7:0] x; constraint fixed { x == 10; } constraint open; endclass
  class e extends c; constraint fixed; endclass
  constraint e::fixed { x == 20; }
  c o = new; e d = new;
  initial begin
    $display("%0d %0d", o.randomize(), o.x);
    o = d; $display("%0d %0d %0d", o.randomize(), o.x, o.open.constraint_mode());
  end
endmodule
''', ['1 10', '1 20 1'])


ERRORS = {
    'a circle through a size': ('''module top;
  class c; rand byte q[$]; rand int x;
    constraint k { solve q.size() before x; solve x before q.size(); } endclass
  c o = new;
  initial void'(o.randomize());
endmodule
''', 'circular solve-before ordering'),
    'a size that only the constraints of elements read': ('''module top;
  class c; rand bit a[2], q[$]; constraint k { foreach (a[i]) q.size() > i; } endclass
  c o = new;
  initial void'(o.randomize());
endmodule
''', 'randomize() may choose a size above 65536 for the array q'),
    'an array in solve before': ('''module top;
  class c; rand int x, a[4];
    constraint k { solve x before a; } endclass
  c o = new;
endmodule
''', "3:35: error: a solve before list names integral and real variables, and this one has type "
         "'int$[0:3]'"),
    'a dist inside another expression': ('''module top;
  class c; rand int x, y;
    constraint k { y == 0 -> !(x dist {0 := 1}); } endclass
  c o = new;
endmodule
''', '3:32: error: a dist is a whole constraint expression'),
    'a condition that a random variable decides': ('''module top;
  class c; rand bit [1:0] x, y;
    constraint k { soft x == 1; if (y == 0) disable soft x; } endclass
  c o = new;
  initial void'(o.randomize());
endmodule
''', 'disable soft under a condition that a random variable decides'),
}


def run(args, case):
    name, text, check = case
    for tier in ('vm', 'auto'):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'top.sv'
            path.write_text(text)
            done = subprocess.run([args.kirimasim, f'--tier={tier}', path], capture_output=True,
                                  text=True, timeout=300)
        if isinstance(check, str):
            if done.returncode == 2 and check in done.stderr:
                continue
            return f'{name}: exit {done.returncode}, {done.stderr[-300:]}'
        if done.returncode == 2 and args.no_solver and 'kirima-randomize-no-solver' in done.stderr:
            args.left_out.append(name)
            return None
        problem = check(done.stdout.splitlines()) if done.returncode == 0 else done.stderr[-400:]
        if problem:
            return f'{name}, {tier}: {problem}'
    return None


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', type=Path, required=True)
    parser.add_argument('--seeds', type=int, default=1)
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--no-solver', action='store_true',
                        help='a build without the constraint solver: leave out what needs it')
    parser.add_argument('--print', metavar='NAME')
    args = parser.parse_args()
    args.left_out = []
    every = list(cases(args.seeds)) + [(name, *case) for name, case in ERRORS.items()]
    if args.print:
        print(next(text for name, text, _ in every if name == args.print))
        return 0
    with ThreadPoolExecutor(args.jobs) as pool:
        failures = [f for f in pool.map(lambda case: run(args, case), every) if f]
    for failure in failures:
        print(failure, file=sys.stderr)
    left = f', left out for the solver they need: {"; ".join(args.left_out)}' if args.left_out else ''
    print(f'constraint forms: {len(every) - len(failures)}/{len(every)} designs{left}')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
