#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Functions in constraints (IEEE 1800-2023 18.5.11).

The random variables that are arguments of a function are chosen before the
other variables of the constraint, set by set, and without a look at the
constraints of the later sets, which can leave no solution. The script makes
constraints at random (what is called, what the arguments are, where the
constraint stands), computes the frequency of every outcome itself from this
rule, the failure included, and compares many calls with it."""

import argparse
import itertools
import random
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from fractions import Fraction
from pathlib import Path

NAMES = ('x', 'y', 'z')
VALUES = range(4)

# What is called: where it is declared, its text (of a function with the name
# f), the form of the call, and its value.
FUNCTIONS = {
    'method': ('class', 'function int f(int a); return a + n; endfunction', 'f({})', lambda a: a + 1),
    'static': ('class', 'static function int f(int a); return 3 - a; endfunction', 'f({})',
               lambda a: 3 - a),
    'virtual': ('class', 'virtual function int f(int a); return a * 5; endfunction', 'f({})',
                lambda a: a ^ 1),
    'local': ('class', 'local function bit [1:0] f(bit [2:0] a); bit [2:0] t; t = a * 3; '
              'return t; endfunction', 'f({})', lambda a: a * 3 & 3),
    'loop': ('class', 'function int f(int a); f = 0; for (int i = 0; i < a; i++) f += i; '
             'endfunction', 'f({})', lambda a: a * (a - 1) // 2),
    'nested': ('class', 'function int f(int a, int b = 2); return a / b; endfunction',
               'f(.a(f({}, 1) + 1))', lambda a: (a + 1) // 2),
    'module': ('module', 'function automatic int f(int a); return m - a; endfunction', 'f({})',
               lambda a: 4 - a),
    'package': ('package', 'function automatic int f(int a); return a < 2 ? a : f(a - 2); '
                'endfunction', 'p::f({})', lambda a: a % 2),
    'object': ('object', 'function int f(int a); return a * k; endfunction', 'o.f({})',
               lambda a: a * 2),
    'reference': ('module', 'function automatic int f(const ref bit [1:0] a); return a + 1; '
                  'endfunction', 'f({})', lambda a: a + 1),
}
ARGUMENTS = {
    'plain': ('{0}', lambda v, w: v),
    'sum': ('{0} + 1', lambda v, w: v + 1),
    'two': ('{0} + {1}', lambda v, w: v + w),
    'condition': ('{1} == 1 ? {0} : 2', lambda v, w: v if w == 1 else 2),
    'state': ('int\'({0}) + $countones(n)', lambda v, w: v + 1),
}
# Of the value of a call c, another variable r and a third b: the text, whether
# it holds, and what it reads apart from the arguments.
RELATIONS = {
    'equal': ('{r} == {c}', lambda c, r, b: r == c, 'r'),
    'less': ('{r} < {c}', lambda c, r, b: r < c, 'r'),
    'range': ('{r} inside {{0, [1:{c}]}}', lambda c, r, b: r == 0 or 1 <= r <= c, 'r'),
    'implied': ('{b} == 1 -> {r} != {c}', lambda c, r, b: b != 1 or r != c, 'rb'),
    'branches': ('if ({r} > 1) {b} <= {c}; else {b} != {c}',
                 lambda c, r, b: b <= c if r > 1 else b != c, 'rb'),
    'alone': ('{c} != 2', lambda c, r, b: c != 2, ''),
}
PLACES = ('class', 'derived', 'handle', 'inline', 'variables')


class Item:
    def __init__(self, text, arguments, others, holds, soft=False):
        self.text, self.holds, self.soft = text, holds, soft
        self.arguments = set(arguments)
        self.others = set(others) - self.arguments


def heights(items):
    """The set of each variable, counted from the last, or None for a circle."""
    before = {(a, o) for i in items for a in i.arguments for o in i.others}
    alone = {a for i in items for a in i.arguments}
    height = dict.fromkeys(NAMES, 0)
    for _ in range(len(NAMES) + 1):
        old = dict(height)
        for name in alone:
            height[name] = max([1] + [height[o] + 1 for a, o in before if a == name])
        if old == height:
            return height
    return None


def outcomes(items):
    """The probability of each outcome: the values, or None for a failure."""
    height = heights(items)
    if height is None:
        return None
    result = {(): Fraction(1)}
    for level in range(max(height.values()), -1, -1):
        names = [n for n in NAMES if height[n] == level]
        own = [i for i in items if level == min([height[a] - 1 for a in i.arguments] +
                                                [height[o] for o in i.others])]
        after = {}
        for before, share in result.items():
            if before is None:
                after[None] = after.get(None, 0) + share
                continue
            every = [dict(before, **dict(zip(names, values)))
                     for values in itertools.product(VALUES, repeat=len(names))]
            every = [v for v in every if all(i.holds(v) for i in own if not i.soft)]
            for item in reversed([i for i in own if i.soft]):
                every = [v for v in every if item.holds(v)] or every
            for values in every:
                key = tuple(sorted(values.items()))
                after[key] = after.get(key, 0) + share / len(every)
            if not every:
                after[None] = after.get(None, 0) + share
        result = after
    return result


def constraints(rng, place, first):
    """A few items, the first with the function `first`."""
    allowed = [f for f, (home, *_) in FUNCTIONS.items() if place != 'variables' or home != 'class']
    items, used = [], []
    prefix = 'h.' if place == 'handle' else ''
    for k in range(rng.choice([1, 2, 2, 3])):
        function = first if k == 0 else rng.choice(allowed)
        if function not in allowed:
            function = 'module'
        relation = rng.choice(list(RELATIONS))
        argument = 'plain' if function == 'reference' else rng.choice(list(ARGUMENTS))
        # Mostly in the order of the names, so that few choices are circular.
        a, r, b = rng.sample(NAMES, 3) if rng.random() < 0.25 else ('x', *rng.sample(NAMES[1:], 2))
        if k and rng.random() < 0.5:
            a, r, b = 'y', 'z', rng.choice(['x', 'z'])
        w = rng.choice([a, b]) if argument in ('two', 'condition') else a
        call, value = FUNCTIONS[function][2:]
        text, given = ARGUMENTS[argument]
        form, holds, reads = RELATIONS[relation]
        item = form.format(c=call.replace('f(', f'f{k}(').format(
            text.format(prefix + a, prefix + w)), r=prefix + r, b=prefix + b)
        soft = rng.random() < 0.2 and not item.startswith('if') and '->' not in item

        def check(v, value=value, given=given, holds=holds, a=a, w=w, r=r, b=b, reads=reads):
            # The variables have no sign, and so the comparisons.
            return holds(value(given(v[a], v[w])) & 0xffffffff, v[r] if 'r' in reads else None,
                         v[b] if 'b' in reads else None)

        items.append(Item(('soft ' if soft else '') + item + ';', {a, w},
                          [{'r': r, 'b': b}[n] for n in reads], check, soft))
        used.append((function, k))
    if rng.random() < 0.5:
        a, b = rng.sample(NAMES, 2)
        items.append(Item(f"2'({prefix}{a} + {prefix}{b}) != 3;", (), (a, b),
                          lambda v: (v[a] + v[b]) % 4 != 3))
    return items, used


def design(place, items, used, calls):
    homes = {'class': [], 'module': [], 'package': [], 'object': []}
    over = []
    for function, k in used:
        home, text, call, _ = FUNCTIONS[function]
        homes[home].append(text.replace(' f(', f' f{k}(').replace(': f(', f': f{k}(')
                           .replace('f = 0', f'f{k} = 0').replace(' f +=', f' f{k} +='))
        if function == 'virtual':
            over.append(f'function int f{k}(int a); return a ^ 1; endfunction')
    block = '\n      '.join(i.text for i in items)
    variables = 'rand bit [1:0] x, y, z;'
    state = 'int n = 1;'
    helper = '\n    '.join(['int k = 2;'] + homes['object'])
    methods = '\n    '.join(homes['class'])
    head = f'''package p;
  {chr(10).join(homes['package'])}
endpackage
module top;
  int m = 4;
  {chr(10).join(homes['module'])}
  class helper;
    {helper}
  endclass
'''
    show = 'if (!{0}) $display("failed"); else $display("%0d %0d %0d", {1}x, {1}y, {1}z);'
    loop = f'  initial repeat ({calls}) begin {{}} end\nendmodule\n'
    derived = f'  class last extends c; {" ".join(over)} endclass\n  last t = new;\n'
    if place == 'variables':
        return head + f'''  int n = 1; bit [1:0] x, y, z; helper o = new;
''' + loop.format(show.format(f'std::randomize(x, y, z) with {{\n      {block}\n    }}', ''))
    if place == 'handle':
        return head + f'''  class inner; {variables} endclass
  class c; rand inner h = new; helper o = new; {state}
    {methods}
    constraint k {{
      {block}
    }}
  endclass
''' + derived + loop.format(show.format('t.randomize()', 't.h.'))
    if place == 'derived':
        return head + f'''  class base; {variables} helper o = new; {state} endclass
  class c extends base;
    {methods}
    constraint k {{
      {block}
    }}
  endclass
''' + derived + loop.format(show.format('t.randomize()', 't.'))
    if place == 'inline':
        # In a method, whose object is the one randomized.
        return head + f'''  class c; {variables} helper o = new; {state}
    {methods}
    function int go();
      return randomize() with {{
      {block}
      }};
    endfunction
  endclass
''' + derived + loop.format(show.format('t.go()', 't.'))
    return head + f'''  class c; {variables} helper o = new; {state}
    {methods}
    constraint k {{
      {block}
    }}
  endclass
''' + derived + loop.format(show.format('t.randomize()', 't.'))


def frequencies(name, text, wanted, calls):
    def check(lines):
        counts = {}
        for line in lines:
            key = None if line == 'failed' else tuple(zip(NAMES, map(int, line.split())))
            counts[key] = counts.get(key, 0) + 1
        for key in set(counts) | set(wanted):
            share = float(wanted.get(key, 0))
            mean, got = calls * share, counts.get(key, 0)
            # Six standard deviations, and what small means need on top.
            if share == 0 and got or abs(got - mean) > 6 * (mean * (1 - share)) ** 0.5 + 4:
                return f'{key} came {got} times, not about {mean:.0f}'
        return None
    return name, text, check


def generated(place, function, seed):
    rng = random.Random(f'{place} {function} {seed}')
    calls = 3000
    items, used = constraints(rng, place, function)
    wanted = outcomes(items)
    text = design(place, items, used, calls)
    name = f'{place} {function} {seed}'
    if wanted is None:
        return name, text, 'circular ordering of the variables that functions in constraints read'
    return frequencies(name, text, wanted, calls)


def exact(name, body, lines, *errors):
    """What a design prints, and the errors it reports as it goes on."""
    return name, body, (lines, errors)


HELPERS = '''package pk;
  function automatic int plus(int a); return a + 100; endfunction
  class cfg;
    static int lim = 6;
    static function int cap(int v); return v > lim ? lim : v; endfunction
  endclass
endpackage
interface class shape; pure virtual function int area(int w); endclass
class square implements shape; virtual function int area(int w); return w * w; endfunction endclass
class more #(int N = 3); static function int up(int a); return a + N; endfunction endclass
class times; int k = 2; function int f(int a); return a * k; endfunction endclass
'''


def fixed():
    yield exact('nested calls, scopes and tables of the state', HELPERS + '''module top;
  typedef enum bit [1:0] {A, B, C} e_t;
  typedef struct packed { bit [1:0] hi, lo; } s_t;
  class c;
    rand e_t e; rand s_t s; rand int r[12]; shape sh; int n = 7;
    int tab[4] = '{3, 1, 4, 1}; string names[$] = '{"a", "bb", "ccc"};
    function new(); square q = new; sh = q; endfunction
    static function int sq(int a); return a * a; endfunction
    function int dbl(int a); return a * 2 + n; endfunction
    function int ofe(e_t x); return x == B ? 10 : 20; endfunction
    function int ofs(s_t x); return x.hi - x.lo; endfunction
    function int len(int i); return names[i % 3].len(); endfunction
    function real half(int i); return i * 1.5; endfunction
    function s_t swap(s_t v); return {v.lo, v.hi}; endfunction
    constraint k {
      r[0] == ofe(e); r[1] == ofs(s); r[2] == sh.area(s.hi); r[3] == more#(5)::up(s.lo);
      r[4] == tab[len(s.hi)]; r[5] == int'(half(s.lo)); r[6] == swap(s).hi; r[7] == sq(dbl(s.hi) + 1) - s.hi;
      r[8] == pk::plus(s.lo); r[9] == (half(s.hi) < 2.0 ? 1 : 0); r[10] == $countones(dbl(s.lo));
      r[11] == {dbl(1), 2'(dbl(s.lo))}; }
  endclass
  c o = new; int bad;
  initial begin
    repeat (60) begin
      if (!o.randomize()) bad++;
      if (o.r[0] != (o.e == B ? 10 : 20) || o.r[1] != int'(o.s.hi) - int'(o.s.lo)) bad++;
      if (o.r[2] != int'(o.s.hi) * o.s.hi || o.r[3] != o.s.lo + 5) bad++;
      if (o.r[4] != o.tab[o.s.hi % 3 + 1] || o.r[5] != int'(o.s.lo * 1.5)) bad++;
      if (o.r[6] != o.s.lo || o.r[7] != (2 * o.s.hi + 8) ** 2 - o.s.hi) bad++;
      if (o.r[8] != o.s.lo + 100 || o.r[9] != (o.s.hi < 2)) bad++;
      if (o.r[10] != $countones(2 * o.s.lo + 7) || o.r[11] != 36 + (2 * o.s.lo + 7) % 4) bad++;
    end
    $display("%0d", bad);
  end
endmodule
''', ['0'])
    yield exact('elements, reductions, sizes and loops', HELPERS + '''module top;
  import pk::*;
  class c;
    rand bit [3:0] a[4], m, q[$]; rand bit [7:0] t, u, w; int g[3] = '{2, 4, 6};
    rand bit [1:0] b[3];
    function int dbl(int v); return 2 * v; endfunction
    function int at(int i); return g[i]; endfunction
    constraint c1 { foreach (a[i]) a[i] == cfg::cap(m) + at(i % 3) % 3; }
    constraint c2 { t == a.sum() with (dbl(item) + 0); }
    constraint c3 { u == a.sum() with (int'(item) * dbl(item.index)); }
    constraint c4 { q.size() == dbl(2) - 1; q[0] inside {[1:5]};
                    foreach (q[i]) i > 0 -> q[i] == dbl(q[i - 1]) % 11; }
    constraint c5 { w == dbl(q.size()) + dbl(q[1]) + dbl(a.sum() with (int'(item))) % 16; }
    constraint c6 { b.sum() with (int'(item) * at(item.index)) == 10; }
  endclass
  c o = new; int bad;
  initial begin
    repeat (40) begin
      if (!o.randomize()) bad++;
      foreach (o.a[i]) if (o.a[i] != cfg::cap(o.m) + o.g[i % 3] % 3) bad++;
      if (o.t != 2 * (0 + o.a[0] + o.a[1] + o.a[2] + o.a[3])) bad++;
      if (o.u != 2 * (0 + o.a[1] + 2 * o.a[2] + 3 * o.a[3])) bad++;
      foreach (o.q[i]) if (i > 0 && o.q[i] != (2 * o.q[i-1]) % 11) bad++;
      if (2 * o.b[0] + 4 * o.b[1] + 6 * o.b[2] != 10) bad++;
      if (o.q.size() != 3 || o.w != 6 + 2 * o.q[1] + o.t % 16) bad++;
    end
    $display("%0d", bad);
  end
endmodule
''', ['0'])
    yield exact('sizes that arguments decide, and a cyclic argument', '''module top;
  class c;
    rand bit [3:0] n; rand int a[], b[]; randc bit [1:0] r;
    function int dbl(int v); return 2 * v; endfunction
    constraint c0 { n inside {[1:6]}; }
    constraint c1 { a.size() == dbl(n); foreach (a[i]) a[i] == dbl(i) + n; }
    constraint c2 { b.size() == dbl(r) + 1; }
  endclass
  c o = new; int bad; bit [3:0] seen;
  initial begin
    repeat (20) begin
      seen = 0;
      repeat (4) begin
        if (!o.randomize()) bad++;
        if (o.a.size() != 2 * o.n || o.b.size() != 2 * o.r + 1) bad++;
        foreach (o.a[i]) if (o.a[i] != 2 * i + o.n) bad++;
        seen[o.r] = 1;
      end
      if (seen != 15) bad++;
    end
    $display("%0d", bad);
  end
endmodule
''', ['0'])
    yield exact('an array of random handles', '''module top;
  class node;
    rand bit [2:0] v; int off = 1;
    function int g(int a); return a + off; endfunction
  endclass
  class c;
    rand node kids[2], one; rand int x, y;
    function new(); foreach (kids[i]) begin kids[i] = new; kids[i].off = i + 1; end
      one = new; endfunction
    constraint k { x == kids[1].g(y); y == kids[0].g(one.v); one.v == one.g(3); }
  endclass
  c o = new; int bad;
  initial begin
    repeat (20) if (!o.randomize() || o.one.v != 4 || o.y != 5 || o.x != 7) bad++;
    $display("%0d", bad);
  end
endmodule
''', ['0'])
    # 18.4.2: a result that changes keeps the permutation, a value of the
    # state that changes starts a new one.
    for width, count in ((2, 4), (10, 1024)):
        yield exact(f'a permutation of {width} bits goes on as results change', f'''module top;
  class c;
    rand bit [1:0] y, x; randc bit [{width - 1}:0] r;
    function int id(int v); return v; endfunction
    constraint k {{ r == 0 -> x == 0; x <= id(y); }}
  endclass
  c o = new; int bad; bit seen[int];
  initial begin
    repeat (3) begin
      seen.delete();
      repeat ({count}) begin if (!o.randomize()) bad++; seen[o.r] = 1; end
      if (seen.size() != {count}) bad++;
    end
    $display("%0d", bad);
  end
endmodule
''', ['0'])
    yield exact('a value of a wide permutation that a result refused comes later', '''module top;
  class c;
    rand bit [1:0] y; randc bit [9:0] r;
    function int id(int v); return v; endfunction
    constraint k { r < 256 * (id(y) + 1); }
  endclass
  c o = new; int bad, high;
  initial begin
    repeat (300) begin
      if (!o.randomize() || o.r >= 256 * (o.y + 1)) bad++;
      if (o.r >= 768) high++;
    end
    $display("%0d %0d", bad, high > 0);
  end
endmodule
''', ['0 1'])
    yield exact('what another result refused is still in the permutation', '''module top;
  class c;
    rand bit y; randc bit [9:0] r; int limit = 4;
    function int below(bit v); return limit; endfunction
    constraint k { r < below(y); }
  endclass
  c o = new; int bad, again; bit seen[1024];
  initial begin
    repeat (8) if (!o.randomize() || o.r >= 4) bad++;
    o.limit = 1024;
    repeat (1000) begin
      if (!o.randomize()) bad++;
      if (seen[o.r] || o.r < 4) again++;
      seen[o.r] = 1;
    end
    $display("%0d %0d", bad, again);
  end
endmodule
''', ['0 0'])
    yield exact('so it is where only the solver judges the values', '''module top;
  class c;
    rand bit y; randc bit [8:0] r; rand bit [31:0] z; bit odd;
    function bit parity(bit v); return odd; endfunction
    constraint k { r[0] == parity(y); z == r * 32'd77777 + 32'd5; }
  endclass
  c o = new; int bad, again; bit seen[512];
  initial begin
    repeat (40) if (!o.randomize() || o.r[0]) bad++;
    o.odd = 1;
    repeat (256) begin
      if (!o.randomize() || !o.r[0] || o.z != o.r * 32'd77777 + 32'd5) bad++;
      if (seen[o.r]) again++;
      seen[o.r] = 1;
    end
    $display("%0d %0d", bad, again);
  end
endmodule
''', ['0 0'])
    yield exact('a permutation starts anew when no value is left', '''module top;
  class c;
    rand bit [2:0] y; randc bit [2:0] r;
    function int id(int v); return v; endfunction
    constraint k { r < id(y); y inside {2, 3}; }
  endclass
  c o = new; int bad;
  initial begin
    repeat (200) begin
      if (!o.randomize() || o.r >= o.y || o.y > 3) bad++;
    end
    $display("%0d", bad);
  end
endmodule
''', ['0'])
    yield exact('locals and the receiver of the caller', HELPERS + '''module top;
  class c;
    rand bit [3:0] x, y; int n = 1;
    function int f(int a); return a + n; endfunction
    function int go(int k); int l = 2;
      go = randomize() with { x == f(y) + l; y < k; };
    endfunction
  endclass
  class user; int n = 5; c o = new;
    function int f(int a); return a + n; endfunction
    function int go(); return o.randomize() with { x == this.f(y); y == local::f(1); }; endfunction
    function int own(); int v; int w = 3;
      if (!std::randomize(v) with { v == f(w) * 2; }) return -1;
      return v;
    endfunction
  endclass
  function automatic int two(int a, int b); return 2 * a + b; endfunction
  task automatic work(input int n, output int got);
    int arr[] = '{1, 2, 3}; int z;
    fork begin #1; if (!std::randomize(z) with { z == pk::cfg::cap(n) + arr[n]; }) z = -1; got = z; end join
  endtask
  c o = new; user u = new; int a, b, extra = 3;
  initial begin
    automatic int here = 4;
    $display("%0d %0d", o.randomize() with { y < 4; x == f(y) + here; }, o.x == o.y + 5);
    $display("%0d %0d", o.go(5), o.x == o.y + 3);
    $display("%0d %0d %0d", u.go(), u.o.x, u.o.y);
    $display("%0d", u.own());
    $display("%0d", std::randomize(a, b) with { a inside {[1:9]}; b == two(a, here) + extra; });
    $display("%0d", b == 2 * a + 7);
    $display("%0d %0d", o.randomize() with { x == two(3, here); }, o.x);
    work(2, a); $display("%0d", a);
  end
endmodule
''', ['1 1', '1 1', '1 7 6', '16', '1', '1', '1 10', '5'])
    yield exact('const ref, soft, modes and named variables', '''module top;
  class c;
    rand bit [7:0] y, x; rand bit [3:0] l; rand int t;
    function automatic int ten(const ref bit [3:0] a); return 10 * a; endfunction
    function automatic bit [15:0] both(bit [15:0] v); return v; endfunction
    constraint c1 { t == ten(l); }
    constraint c2 { {x, y} == both({4'd1, l, 4'd2, l}); }
    constraint c3 { soft l == 3; }
  endclass
  c o = new;
  initial begin
    $display("%0d %0d %0d %h %h", o.randomize(), o.l, o.t, o.x, o.y);
    $display("%0d %0d %0d", o.randomize() with { l == 9; }, o.l, o.t);
    o.l.rand_mode(0); o.l = 5;
    $display("%0d %0d %0d", o.randomize(), o.l, o.t);
    o.t = 0; $display("%0d %0d", o.randomize(t), o.t);
    o.c1.constraint_mode(0); o.t.rand_mode(0); o.t = 1; $display("%0d %0d", o.randomize(), o.t);
    $display("%0d", o.randomize(null));
  end
endmodule
''', ['1 3 30 13 23', '1 9 90', '1 5 50', '1 50', '1 1', '1'])
    yield exact('an argument that is read beside the call too', '''module top;
  class c;
    rand bit [3:0] x, y; rand int s;
    function int f(int v); return v * v; endfunction
    constraint k { s == f(x) - x + y; y > x; x < 9; }
  endclass
  c o = new; int bad;
  initial begin
    repeat (20) if (!o.randomize() || o.s != o.x * int'(o.x) - o.x + o.y || o.y <= o.x) bad++;
    $display("%0d", bad);
  end
endmodule
''', ['0'])
    # What the function reads itself has its value from before.
    yield exact('a random variable that is no argument', '''module top;
  class c;
    rand bit [7:0] x, y; int calls;
    function void pre_randomize(); calls = 40; endfunction
    function int old(); return x + calls; endfunction
    constraint k { y == old(); x inside {[1:9]}; }
  endclass
  c o = new; int was, bad;
  initial begin
    repeat (20) begin was = o.x; if (!o.randomize() || o.y != was + 40) bad++; end
    $display("%0d", bad);
  end
endmodule
''', ['0'])
    # 18.5.9's example beside a function, and with its variable as an argument.
    for name, call, other in (('in the set of others', 'z == f(w); w == 0;', lambda y: 3),
                              ('with an argument', 'z == f(y);', lambda y: 3 - y)):
        half, eighth = Fraction(1, 2), Fraction(1, 8)
        wanted = {(1, 0, other(0)): half, **{(0, y, other(y)): eighth for y in VALUES}}
        yield frequencies(f'solve before {name}', f'''module top;
  class c;
    rand bit [1:0] x, y, z, w;
    function int f(int v); return 3 - v; endfunction
    constraint k {{ x < 2; x == 1 -> y == 0; solve x before y; {call} }}
  endclass
  c o = new;
  initial repeat (3000) begin
    if (!o.randomize()) $display("failed"); else $display("%0d %0d %0d", o.x, o.y, o.z);
  end
endmodule
''', {tuple(zip(NAMES, k)): share for k, share in wanted.items()}, 3000)
    invalid = 'a constraint reads through a null class handle or an invalid index'
    yield exact('handles and indices on the way', HELPERS + '''module top;
  class c;
    rand bit [1:0] y; rand bit [3:0] x, z, w, v; times t[3], none;
    constraint c1 { y < 2; x == t[y].f(y) + 1; }
    constraint c2 { (y > 1) -> z == t[y].f(3); (y <= 1) -> z == 7; }
    constraint c3 { if (none != null) z == none.f(1); }
    constraint c4 { none == null || none.f(y) == z; }
    constraint c5 { y == 2 || t[y].f(y) < 9; (y < 2 && t[y].f(y) < 9) || y >= 2; }
    constraint c6 { w == (y < 2 ? t[y].f(1) : 5); }
    constraint c7 { v == same(none == null || none.k == 3) + same(none == null ? 1 : none.k); }
    function int same(int a); return a; endfunction
  endclass
  c o = new; int bad, a, b;
  initial begin
    foreach (o.t[i]) if (i < 2) begin o.t[i] = new; o.t[i].k = i + 2; end
    repeat (30) if (!o.randomize() || o.x != o.y * (o.y + 2) + 1 || o.z != 7) bad++;
    if (o.w != o.y + 2 || o.v != 2) bad++;
    $display("%0d", bad);
    o.c1.constraint_mode(0);
    $display("%0d", o.randomize() with { y == 2; });
    $display("%0d", o.randomize() with { y != 2; y != 3; });
    $display("%0d", o.randomize() with { y == 3; });
    o.c2.constraint_mode(0);
    $display("%0d", o.randomize() with { z == none.f(2); });
    $display("%0d", o.randomize() with { z == t[1].f(3); });
    $display("%0d", o.z);
    o.c2.constraint_mode(0);
    $display("%0d", o.randomize() with { y == 2; });
    $display("%0d", o.w);
    $display("%0d", std::randomize(a, b) with { a < 2; b == o.t[a].f(1); });
    $display("%0d", b == a + 2);
    $display("%0d", std::randomize(a, b) with { a == 2; b == o.t[a].f(1); });
  end
endmodule
''', ['0', '0', '1', '0', '0', '1', '9', '1', '5', '1', '1', '0'],
                invalid, invalid, invalid, invalid)
    circle = '''module top;
  class c;
    rand int x, y;
    function int f(int v); return v; endfunction
    constraint c1 { x <= f(y); }
    constraint c2 { y <= f(x); }
    constraint c3 { solve x before y; }
  endclass
  c o = new;
  initial begin
    o.c2.constraint_mode(0); o.c3.constraint_mode(0);
    $display("%0d", o.randomize());
    o.c2.constraint_mode(1); o.x.rand_mode(0);
    $display("%0d", o.randomize());
    o.x.rand_mode(1); {}
    $display("%0d", o.randomize());
  end
endmodule
'''
    message = 'circular ordering of the variables that functions in constraints read, in randomize()'
    yield 'two functions in a circle', circle.replace('{}', ''), message
    yield 'a function against solve before', circle.replace(
        '{}', 'o.c2.constraint_mode(0); o.c3.constraint_mode(1);'), message
    yield 'a circle of std::randomize', '''module top;
  int x, y;
  function automatic int f(int v); return v; endfunction
  initial $display("%0d", std::randomize(x, y) with { x <= f(y); y <= f(x); });
endmodule
''', message.replace('randomize()', 'std::randomize()')
    unknown = '''module top;
  class c;
    rand bit [3:0] x, y; logic [3:0] s = 'x;
    function logic [3:0] f(bit [3:0] v); return s & v; endfunction
    constraint k { x == f({}); y > 0; }
  endclass
  c o = new;
  initial $display("%0d", o.randomize());
endmodule
'''
    for argument in ('y', '4'):
        yield (f'x bits for the argument {argument}', unknown.replace('{}', argument),
               'a function in a constraint returned a value with x or z bits (18.3) '
               '[kirima-constraint-unknown]')
    yield 'an error inside the function', '''module top;
  class c;
    rand int x, y; c h;
    function int f(int v); return h.x + v; endfunction
    constraint k { x == f(y); }
  endclass
  c o = new;
  initial $display("%0d", o.randomize());
endmodule
''', ':4: error: null class handle access'
    # A variable of the caller that is an array or a structure is passed by its values.
    yield exact('arrays and structures of the caller', '''module top;
  typedef struct { int a; bit [3:0] b[2]; } pair;
  typedef enum { A, B, C } kind;
  class unit; int w = 3; endclass
  class holder; rand bit [3:0] x; rand bit [1:0] i; rand bit [3:0] y; endclass
  function automatic int total(int v[3]); return v[0] + 10 * v[1] - v[2]; endfunction
  function automatic int both(pair p); return p.a + p.b[0] * 2 + p.b[1]; endfunction
  function automatic int one(int v); return v + 1; endfunction
  function automatic int grid2(byte g[2][1:0]); return g[0][1] * 8 + g[0][0] * 4 + g[1][1] * 2 + g[1][0]; endfunction
  function automatic int text(string s[2]); return s[0].len() * 4 + s[1].len(); endfunction
  function automatic int through(unit u[2]); return u[0].w + 2 * u[1].w; endfunction
  function automatic void go(holder o, int arg[3], pair parg);
    int f[3] = '{5, 1, 2}; pair p = '{4, '{3, 1}}; int table_[4] = '{9, 7, 4, 2}; byte g[2][1:0] = '{'{1, 0}, '{1, 1}};
    string s[2] = '{"ab", "c"}; unit u[2]; real r[2] = '{1.5, 2.5}; int ok, n; pair ps[2] = '{'{1, '{1, 1}}, '{2, '{3, 4}}};
    u[0] = new; u[1] = new; u[1].w = 5;
    ok = o.randomize() with { x == total(f); }; $display("%0d %0d", ok, o.x);
    ok = o.randomize() with { x == both(p); }; $display("%0d %0d", ok, o.x);
    ok = o.randomize() with { x == one(f[1]) + one(p.b[0]); }; $display("%0d %0d", ok, o.x);
    ok = o.randomize() with { x == one(table_[i]); y == total(f) - one(f[0]); i inside {[1:2]}; }; $display("%0d %0d %0d", ok, o.x == table_[o.i] + 1, o.y);
    ok = o.randomize() with { x == grid2(g); }; $display("%0d %0d", ok, o.x);
    ok = o.randomize() with { x == text(s); }; $display("%0d %0d", ok, o.x);
    ok = o.randomize() with { x == through(u); }; $display("%0d %0d", ok, o.x);
    ok = o.randomize() with { x == total(arg) - both(parg); }; $display("%0d %0d", ok, o.x);
    ok = o.randomize() with { x == int'(r[0] + r[1]); }; $display("%0d %0d", ok, o.x);
    ok = o.randomize() with { x == both(ps[1]); }; $display("%0d %0d", ok, o.x);
    ok = std::randomize(n) with { n == total(f) + both(p); }; $display("%0d %0d", ok, n);
    foreach (f[k]) begin ok = o.randomize() with { x == one(f[k]); }; $display("%0d %0d", ok, o.x); end
  endfunction
  holder o = new;
  initial begin go(o, '{1, 2, 3}, '{2, '{1, 1}}); go(o, '{1, 2, 3}, '{2, '{1, 1}}); end
endmodule
''', 2 * ['1 13', '1 11', '1 6', '1 1 7', '1 11', '1 9', '1 13', '1 13', '1 4', '1 12', '1 24',
             '1 6', '1 2', '1 3'])
    illegal = '''module top;
  int count;
  class c;
    rand int x, y;
    {}
    constraint k { x == f(y); }
  endclass
  c o = new;
  initial $display("%0d", o.randomize());
endmodule
'''
    for what, function, error in (
            ('an output argument', 'function int f(output int v); return 1; endfunction', 'error:'),
            ('a ref argument', 'function automatic int f(ref int v); return v; endfunction', 'error:'),
            ('a mode', 'function int f(int v); x.rand_mode(0); return v; endfunction', 'error:'),
            ('a write outside', 'function int f(int v); count++; return v; endfunction', 'error:')):
        yield f'illegal: {what}', illegal.replace('{}', function), error


def cases(seeds):
    yield from fixed()
    for place in PLACES:
        for function in FUNCTIONS:
            for seed in range(seeds):
                yield generated(place, function, seed)


def judge(check, done):
    """What is wrong with a run, or None."""
    if isinstance(check, str):
        return (None if done.returncode == 2 and check in done.stderr else
                f'exit {done.returncode}, {done.stderr[-300:]}')
    if done.returncode != 0:
        return done.stderr[-400:]
    if not isinstance(check, tuple):
        return check(done.stdout.splitlines())
    lines, errors = check
    if done.stdout.splitlines() != lines:
        return f'printed {done.stdout.splitlines()}, not {lines}'
    found = [line for line in done.stderr.splitlines() if ' error: ' in line]
    if len(found) != len(errors) or any(e not in f for e, f in zip(errors, found)):
        return f'reported {found}'
    return None


def run(args, case):
    name, text, check = case
    with tempfile.TemporaryDirectory() as folder:
        path, saved = Path(folder) / 'top.sv', Path(folder) / 'top.sir'
        path.write_text(text)
        for tier in ('vm', 'auto', 'saved'):
            command = [args.kirimasim, f'--tier={tier}', path]
            if tier == 'saved':
                dumped = subprocess.run([args.kirimasim, '--dump-sir=1', path], capture_output=True,
                                        text=True, timeout=300)
                if dumped.returncode != 0:
                    continue  # Rejected at compile time, as the runs before found.
                saved.write_text(dumped.stdout)
                command = [args.kirimasim, f'--load-sir={saved}']
            done = subprocess.run(command, capture_output=True, text=True, timeout=300)
            problem = judge(check, done)
            if problem:
                return f'{name} ({tier}): {problem}'
    return None


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--kirimasim', required=True)
    parser.add_argument('--seeds', type=int, default=3)
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--only', default='', help='the cases whose name has this text')
    parser.add_argument('--show', action='store_true', help='print the designs and stop')
    args = parser.parse_args()
    chosen = [c for c in cases(args.seeds) if args.only in c[0]]
    if args.show:
        for case in chosen:
            print(f'// {case[0]}\n{case[1]}')
        return 0
    with ThreadPoolExecutor(args.jobs) as pool:
        failures = [f for f in pool.map(lambda c: run(args, c), chosen) if f]
    for failure in failures:
        print(failure)
    print(f'{len(chosen)} cases, {len(failures)} failed')
    return int(bool(failures) or not chosen)


if __name__ == '__main__':
    sys.exit(main())
