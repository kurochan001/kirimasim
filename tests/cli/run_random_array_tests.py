#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Random arrays and structures and the constraints on their elements
(IEEE 1800-2023 18.4, 18.5.4, 18.5.7, 18.5.11).

The script crosses what holds the random values (arrays of any kind and number
of dimensions, structures, arrays of structures and of objects) with the
constraints that name them and the place where the constraint stands. The
design prints every value with its indices after each call, and the script
judges the constraints itself, whether every value that the rules leave to an
element comes, and that nothing else changed."""

import argparse
import itertools
import random
import re
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

CALLS = 60


class Shape:
    """What holds the values. `loops`: the headers of the foreach around an
    element, and `element` the element inside them; `whole` and `part`: the
    array for unique and the reductions, and its element from the iterators."""

    def __init__(self, declaration, loops, element, keys, types='', setup='', kind='u3', whole=None,
                 size=None, part='{}', order=True, spare=''):
        self.declaration, self.loops, self.element, self.keys = declaration, loops, element, keys
        self.types, self.setup, self.kind, self.whole, self.size = types, setup, kind, whole, size
        self.part, self.order, self.spare = part, order, spare

    @property
    def names(self):
        """The loop variables, in order."""
        return [n.strip() for loop in self.loops for n in loop[loop.rindex('[') + 1:-1].split(',')]

    def foreach(self, body, prefix='', suffix=''):
        """The body in the loops, whose variables have a suffix."""
        text = ''
        for loop in self.loops:
            text += f'foreach ({prefix}{self.renamed(loop, suffix)}) '
        return text + body

    def renamed(self, text, suffix):
        if not suffix:
            return text
        for name in self.names:
            text = text.replace(f'[{name}', f'[{name}{suffix}').replace(f', {name}', f', {name}{suffix}')
        return text

    def at(self, key):
        """The element at constant indices."""
        text = self.element
        for name, index in zip(self.names, key):
            text = text.replace(f'[{name}]', f'[{index}]')
        return text


KINDS = {'u1': ('bit', range(2)), 'u2': ('bit [1:0]', range(4)), 'u3': ('bit [2:0]', range(8)),
         's3': ('logic signed [2:0]', range(-4, 4)), 'e': ('color', (1, 4, 6))}
TYPES = 'typedef enum bit [2:0] {RED = 1, GREEN = 4, BLUE = 6} color;\n'
PART = 'typedef struct { rand {T} v; int fixed; } part;\n'
NEST = 'typedef struct { int fixed; rand struct { rand {T} v[1:0]; int other; } in; } nest;\n'
UNIT = 'class unit; rand {T} v; int fixed = 7; endclass\n'
FAN = 'class unit; rand {T} v[2]; int fixed = 7; endclass\n'
BAG = ('class unit; rand {T} v[]; int fixed = 7; constraint c_n { v.size() inside {[1:3]}; } '
       'endclass\n')
BOTH = list(itertools.product((0, 1), (0, 1)))

SHAPES = {
    'down': Shape('rand {T} a[3:1];', ['a[i]'], 'a[i]', [(3,), (2,), (1,)], whole='a'),
    'negative': Shape('rand {T} a[-1:1];', ['a[i]'], 'a[i]', [(-1,), (0,), (1,)], whole='a', kind='s3'),
    'two': Shape('rand {T} a[1:2][0:-1];', ['a[i, j]'], 'a[i][j]', list(itertools.product((1, 2), (0, -1))),
                 whole='a', part='{}'),
    'three': Shape('rand {T} a[2][1:0][3:3];', ['a[i, j, k]'], 'a[i][j][k]',
                   list(itertools.product((0, 1), (1, 0), (3,))), whole='a', kind='u3'),
    'nested': Shape('rand {T} a[2][2];', ['a[i]', 'a[i][j]'], 'a[i][j]', BOTH, whole='a', kind='s3'),
    'packed': Shape('rand bit [1:0][2:0] a[2];', ['a[i, j]'], 'a[i][j]',
                    list(itertools.product((0, 1), (1, 0)))),
    'enumerated': Shape('rand color a[2][2];', ['a[i, j]'], 'a[i][j]', BOTH, kind='e', whole='a'),
    'dynamic': Shape('rand {T} a[];', ['a[i]'], 'a[i]', None, setup='a = new[2];', whole='a',
                     size='a.size() inside {[1:3]};'),
    'queue': Shape('rand {T} a[$];', ['a[i]'], 'a[i]', None, whole='a', size='a.size() inside {[1:3]};',
                   kind='s3'),
    'colors': Shape('rand color a[$];', ['a[i]'], 'a[i]', None, whole='a',
                    size='a.size() inside {[1:3]};', kind='e'),
    'strings': Shape('rand {T} a[string];', ['a[i]'], 'a[i]', [('"b"',), ('"a"',), ('"zz"',)],
                     setup='a["b"] = 0; a["a"] = 1; a["zz"] = 2;', whole='a', order=False),
    'integers': Shape('rand {T} a[int];', ['a[i]'], 'a[i]', [(-5,), (3,), (40,)],
                      setup='a[3] = 0; a[-5] = 1; a[40] = 2;', whole='a', order=False),
    'bytes': Shape('rand color a[bit [2:0]];', ['a[i]'], 'a[i]', [(2,), (7,)],
                   setup='a[7] = GREEN; a[2] = RED;', whole='a', order=False, kind='e'),
    'structure': Shape('rand nest a;', ['a.in.v[i]'], 'a.in.v[i]', [(1,), (0,)], types=NEST,
                       whole='a.in.v', spare='a.fixed + a.in.other'),
    'structures': Shape('rand part a[2][1:2];', ['a[i, j]'], 'a[i][j].v',
                        list(itertools.product((0, 1), (1, 2))), types=PART, whole='a', part='{}.v',
                        spare='a[0][1].fixed + a[1][2].fixed'),
    'deep': Shape('rand nest a[2];', ['a[i]', 'a[i].in.v[j]'], 'a[i].in.v[j]',
                  list(itertools.product((0, 1), (1, 0))), types=NEST, spare='a[1].fixed'),
    'objects': Shape('rand unit a[1:2];', ['a[i]'], 'a[i].v', [(1,), (2,)], types=UNIT,
                     setup='foreach (a[i]) a[i] = new;', whole='a', part='{}.v', spare='a[1].fixed'),
    'matrix': Shape('rand unit a[2][2];', ['a[i, j]'], 'a[i][j].v', BOTH, types=UNIT,
                    setup='foreach (a[i, j]) a[i][j] = new;', whole='a', part='{}.v',
                    spare='a[1][1].fixed'),
    'handles': Shape('rand unit a[$];', ['a[i]'], 'a[i].v', [(0,), (1,)], types=UNIT,
                     setup='repeat (2) begin unit u = new; a.push_back(u); end', whole='a', part='{}.v',
                     spare='a[0].fixed'),
    'named': Shape('rand unit a[string];', ['a[i]'], 'a[i].v', [('"p"',), ('"q"',)], types=UNIT,
                   setup='a["q"] = new; a["p"] = new;', whole='a', part='{}.v', order=False,
                   spare='a["p"].fixed'),
    'fans': Shape('rand unit a[2];', ['a[i]', 'a[i].v[j]'], 'a[i].v[j]', BOTH, types=FAN,
                  setup='foreach (a[i]) a[i] = new;', spare='a[0].fixed'),
    'bags': Shape('rand unit a[2];', ['a[i]', 'a[i].v[j]'], 'a[i].v[j]', None, types=BAG,
                  setup='foreach (a[i]) a[i] = new;', spare='a[0].fixed'),
}


# --- The constraints -------------------------------------------------------------
# Each gives the text of a constraint, whether a call's values meet it, and the
# values that an element can have, by its key, or None where it is not computed.

def common_range(rng, legal):
    low, high = sorted(rng.sample(sorted(legal), 2))
    return low, high


def form_range(shape, rng, legal, prefix):
    low, high = common_range(rng, legal)
    text = shape.foreach(f'{prefix}{shape.element} inside {{[{low}:{high}]}};', prefix)
    return text, lambda v: all(low <= x <= high for x in v.values()), \
        lambda key: [x for x in legal if low <= x <= high]


def form_index(shape, rng, legal, prefix):
    """The value from the loop variables, one of which can be a string."""
    if shape.kind == 'e':
        return None
    name = shape.names[-1]
    if shape.keys and isinstance(shape.keys[0][-1], str):
        chosen = shape.keys[0][-1]
        text = shape.foreach(f'if ({name} == {chosen}) {prefix}{shape.element} == 1; '
                             f'else {prefix}{shape.element} == {name}.len();', prefix)
        rule = lambda key: 1 if key[-1] == chosen else len(key[-1]) - 2
        return text, lambda v: all(x == rule(k) for k, x in v.items()), lambda key: [rule(key)]
    total = ' + '.join(f'{k + 1} * {n}' for k, n in enumerate(shape.names))
    text = shape.foreach(f'{prefix}{shape.element} == (({total}) & 1);', prefix)
    rule = lambda key: sum((k + 1) * int(n) for k, n in enumerate(key)) & 1
    return text, lambda v: all(x == rule(k) for k, x in v.items()), lambda key: [rule(key)]


def form_neighbours(shape, rng, legal, prefix):
    """An element and the one before it in the last dimension."""
    if not shape.order or shape.kind == 'e':
        return None
    name = shape.names[-1]
    before = shape.element.replace(f'[{name}]', f'[{name} - 1]')
    lowest = f'{name} > {min(k[-1] for k in shape.keys)}' if shape.keys else f'{name} > 0'
    text = shape.foreach(f'if ({lowest}) {prefix}{shape.element} != {prefix}{before};', prefix)

    def judge(v):
        return all(x != v[k[:-1] + (k[-1] - 1,)] for k, x in v.items() if k[:-1] + (k[-1] - 1,) in v)
    return text, judge, None


def form_pairs(shape, rng, legal, prefix):
    """Two loops over the same elements."""
    if not shape.order or len(shape.names) != 1 or shape.element != 'a[i]':
        return None
    other = shape.renamed(shape.element, '2')
    text = shape.foreach(shape.foreach(f'if (i < i2) {prefix}{shape.element} <= {prefix}{other};', prefix, '2'),
                         prefix)
    return text, lambda v: all(v[k] <= v[j] for k in v for j in v if k < j), None


def form_element(shape, rng, legal, prefix):
    if not shape.keys:
        return None
    key = rng.choice(shape.keys)
    value = rng.choice(sorted(legal))
    text = f'{prefix}{shape.at(key)} == {value};'
    return text, lambda v: v[key] == value, lambda k: [value] if k == key else legal


def form_place(shape, rng, legal, prefix):
    """The index is a value of the state."""
    if not shape.keys:
        return None
    key = rng.choice(shape.keys)
    value = rng.choice(sorted(legal))
    string = isinstance(key[0], str)
    text = f'{prefix}{shape.at(("place" if string else "at - 1",) + key[1:])} != {value};'
    return text, lambda v: v[key] != value, lambda k: [x for x in legal if k != key or x != value], \
        (f'string place = {key[0]};' if string else f'int at = {key[0]} + 1;')


def form_dist(shape, rng, legal, prefix):
    if not shape.keys:
        return None
    key = rng.choice(shape.keys)
    one, two = rng.sample(sorted(legal), 2)
    text = f'{prefix}{shape.at(key)} dist {{{one} := 1, {two} :/ 2}};'
    return text, lambda v: v[key] in (one, two), lambda k: [one, two] if k == key else legal


def form_unique(shape, rng, legal, prefix):
    # Six elements have no six different colours.
    if shape.whole is None or shape.part != '{}' or prefix == 'o.' or \
            (shape.kind == 'e' and len(shape.keys or ()) > 3):
        return None
    return f'unique {{{prefix}{shape.whole}}};', lambda v: len(set(v.values())) == len(v), None


def form_inside(shape, rng, legal, prefix):
    """The values of the array as the list of an inside (11.4.13)."""
    if shape.whole is None or shape.part != '{}' or (prefix == 'o.' and not shape.order):
        return None
    among, other = rng.sample(sorted(legal), 2)
    text = f'{among} inside {{{prefix}{shape.whole}}}; !({other} inside {{{prefix}{shape.whole}, 9}});'
    return text, lambda v: among in v.values() and other not in v.values(), \
        lambda key: [x for x in legal if x != other]


def form_slice(shape, rng, legal, prefix):
    if shape.whole != 'a' or shape.part != '{}' or not shape.order or not shape.keys or \
            shape.kind == 'e' or prefix == 'o.':
        return None
    first = sorted({k[0] for k in shape.keys})[:2]
    ascending = shape.keys[0][0] < shape.keys[-1][0]
    low, high = first if ascending else reversed(first)
    text = rng.choice([f'[{low}:{high}]', f'[{first[0]}+:2]', f'[{first[1]}-:2]'])

    def judge(v):
        chosen = [x for k, x in v.items() if k[0] in first]
        return len(set(chosen)) == len(chosen)
    return f'unique {{{prefix}a{text}}};', judge, None


def form_sum(shape, rng, legal, prefix):
    if shape.whole is None:
        return None
    names = ['x', 'y', 'z'][:len(shape.names)]
    text = f"int'({shape.part.format(names[-1])})"
    for depth, name in reversed(list(enumerate(names))):
        text = f'{names[depth - 1] if depth else prefix + shape.whole}.sum({name}) with ({text})'
    # One element at least, and at least 1 for a colour. The size comes first
    # and can leave no sum of colours.
    if shape.kind == 'e' and not shape.keys:
        return None
    count = len(shape.keys or (0,))
    low = rng.randrange(1, 4) if shape.kind != 'e' else rng.choice([count, count + 3])
    high = low + (3 if shape.kind != 'e' else 5)
    return f'{text} inside {{{low}, {high}}};', lambda v: sum(v.values()) in (low, high), None


def form_index_sum(shape, rng, legal, prefix):
    """The index of an element in a reduction (7.12.4)."""
    if shape.whole is None or len(shape.names) != 1 or not shape.keys:
        return None
    key = rng.choice(shape.keys)
    value = rng.choice(sorted(legal))
    text = f"({prefix}{shape.whole}.sum(x) with (x.index == {key[0]} ? int'({shape.part.format('x')}) : 0)) == {value};"
    return text, lambda v: v[key] == value, lambda k: [value] if k == key else legal


def form_function(shape, rng, legal, prefix):
    """A function of the element and one of the loop variables (18.5.11)."""
    if shape.kind == 'e' or isinstance((shape.keys or [(0,)])[0][-1], str):
        return None
    name = shape.names[-1]
    text = shape.foreach(f'{prefix}{shape.element} != low({name});', prefix)
    return text, lambda v: all(x != (int(k[-1]) & 1) for k, x in v.items()), \
        lambda key: [x for x in legal if x != (int(key[-1]) & 1)], \
        'function int low(int n); return n & 1; endfunction'


def form_state(shape, rng, legal, prefix):
    """An array of the state with the same indices, which no loop goes over."""
    if not shape.keys or shape.element != 'a' + ''.join(f'[{n}]' for n in shape.names) or not shape.order:
        return None
    low = [min(k[d] for k in shape.keys) for d in range(len(shape.names))]
    high = [max(k[d] for k in shape.keys) for d in range(len(shape.names))]
    ranges = ''.join(f'[{l}:{h}]' for l, h in zip(low, high))
    on = {key: rng.random() < 0.5 for key in shape.keys}
    value = rng.choice(sorted(legal))
    text = shape.foreach(f'if (on{"".join(f"[{n}]" for n in shape.names)}) {prefix}{shape.element} == {value};',
                         prefix)
    setup = ' '.join(f'on{"".join(f"[{i}]" for i in key)} = 1;' for key, set_ in on.items() if set_)
    return text, lambda v: all(v[k] == value for k in v if on[k]), \
        lambda key: [value] if on[key] else legal, f'bit on{ranges};', setup


def form_soft(shape, rng, legal, prefix):
    if not shape.keys:
        return None
    key = rng.choice(shape.keys)
    one, two = rng.sample(sorted(legal), 2)
    text = shape.foreach(f'soft {prefix}{shape.element} == {one};', prefix) + f' {prefix}{shape.at(key)} == {two};'
    return text, lambda v: all(x == (two if k == key else one) for k, x in v.items()), \
        lambda k: [two if k == key else one]


def form_disabled(shape, rng, legal, prefix):
    if not shape.keys or shape.declaration.startswith('rand bit [1:0]') or prefix == 'o.':
        return None
    key = rng.choice(shape.keys)
    one = rng.choice(sorted(legal))
    text = shape.foreach(f'soft {prefix}{shape.element} == {one};', prefix) + f' disable soft {prefix}{shape.at(key)};'
    return text, lambda v: all(x == one for k, x in v.items() if k != key), \
        lambda k: legal if k == key else [one]


def form_order(shape, rng, legal, prefix):
    """The element first: it is as if there were no other variable (18.5.9)."""
    if not shape.keys or shape.declaration.startswith('rand bit [1:0]') or \
            isinstance(shape.keys[0][0], str):
        return None
    key = rng.choice(shape.keys)
    value = rng.choice(sorted(legal))
    text = f'solve {prefix}{shape.at(key)} before more; {prefix}{shape.at(key)} != {value} -> more == 0;'
    return text, lambda v: True, lambda k: legal, 'rand bit [15:0] more;'


FORMS = {name[5:]: made for name, made in globals().copy().items() if name.startswith('form_')}

# Where the constraint is, the prefix of the names in it, and the class of the
# object that is randomized with the way to the array.
PLACES = {
    'own': ('', 'holder', 'o'),
    'derived': ('', 'derived', 'o'),
    'around': ('h.', 'around', 'o.h'),
    'inline': ('', 'holder', 'o'),
    'handle': ('o.', 'holder', 'o'),
    'method': ('', 'holder', 'o'),
}


def program(shape_name, form_name, place, seed):
    shape, rng = SHAPES[shape_name], random.Random(f'{shape_name} {form_name} {place} {seed}')
    prefix, cls, way = PLACES[place]
    kind, legal = KINDS[shape.kind]
    if shape_name == 'packed':
        legal = range(8)
    made = FORMS[form_name](shape, rng, legal, prefix)
    # Through the caller's handle a loop needs an array that is not associative.
    if made is None or ('foreach' in made[0] and place == 'handle' and
                        shape_name in ('strings', 'integers', 'bytes', 'named')):
        return None
    text, judge, values, member, setup = (*made, '', '', '')[:5]
    if member and place in ('around', 'handle', 'inline') and form_name in ('order', 'function', 'place', 'state'):
        if place != 'inline':
            return None  # Its other names are of the object of the constraint.
    own = text if place == 'own' else ''
    lines = [TYPES + shape.types.replace('{T}', kind),
             'class holder;', f'  {shape.declaration.replace("{T}", kind)}', '  int rest = 9;', f'  {member}',
             f'  constraint c_size {{ {shape.size or ""} }}',
             f'  constraint c_own {{ {own} }}',
             f'  function new(); {shape.setup} {setup} endfunction',
             '  function void show();',
             '    ' + shape.foreach('$display("' + ' '.join(
                 '%s' if shape.keys and isinstance(shape.keys[0][k], str) else '%0d'
                 for k in range(len(shape.names))) + f' %0d", {", ".join(shape.names)}, {shape.element});'),
             f'    $display("rest %0d %0d", rest, {shape.spare or 0});',
             '  endfunction',
             '  function int call(); return randomize() with { ' + (text if place == 'method' else '') +
             ' }; endfunction',
             'endclass',
             f'class derived extends holder; constraint c_more {{ {text if place == "derived" else ""} }} endclass',
             f'class around; rand holder h = new; constraint c_around {{ {text if place == "around" else ""} }} '
             'endclass',
             'module top;', f'  {cls} o = new;', '  initial begin', f'    {way}.show();',
             f'    repeat ({CALLS}) begin',
             '      $display("call %0d", ' + ('o.call()' if place == 'method' else 'o.randomize()' + (
                 f' with {{ {text} }}' if place in ('inline', 'handle') else '')) + ');',
             f'      {way}.show();', '    end', '  end', 'endmodule']
    return '\n'.join(lines) + '\n', judge, values, legal, shape


def judged(lines, judge, values, legal, shape):
    """What is wrong in the output, or nothing."""
    calls, rest = [{}], []
    for line in lines:
        words = line.split()
        if words[0] == 'call':
            if words[1] != '1':
                return f'call {len(calls)} gives {words[1]}'
            calls.append({})
        elif words[0] == 'rest':
            rest.append(words[1:])
        else:
            key = tuple(int(w) if w.lstrip('-').isdigit() else f'"{w}"' for w in words[:-1])
            # Before the first call a value can be x.
            calls[-1][key] = int(words[-1]) if words[-1].lstrip('-').isdigit() else None
    if len(calls) != CALLS + 1 or len(rest) != CALLS + 1:
        return f'{len(calls) - 1} calls'
    if any(r != rest[0] for r in rest):
        return f'what is not random changed: {rest}'
    seen = {}
    for number, call in enumerate(calls[1:], 1):
        if shape.keys and set(call) != set(shape.keys):
            return f'call {number} has the elements {sorted(call)}'
        if not judge(call) or any(x not in legal for x in call.values()):
            return f'call {number} does not meet the constraint: {call}'
        for key, x in call.items():
            seen.setdefault(key, set()).add(x)
    for key, found in seen.items():
        # 60 calls miss one of 8 equal values 3 times in 10,000.
        wanted = set(values(key)) if values else set()
        if shape.keys and len(wanted) <= 4 and wanted - found:
            return f'element {key} never is {sorted(wanted - found)}'
        if shape.keys and values and len(found) < min(len(wanted), 5):
            return f'element {key} is only {sorted(found)}'
    return ''


# --- Other cases ----------------------------------------------------------------

# Designs made by hand, with what they print and the errors.
FIXED = []


def fixed(name, text, want, code=0):
    FIXED.append((name, text, want, code))


OUTSIDE = 'error: a constraint selects an element at index {} (18.5.7.1)'

fixed('randc elements', """
typedef enum bit [2:0] {A = 1, B = 3, C = 4, D = 6} letter;
typedef struct { randc bit [1:0] k; rand bit [1:0] v; int n; } part;
class holder;
  randc bit [1:0] a[3];
  randc bit [1:0] m[2][1:0];
  randc bit [1:0] q[$];
  randc bit [1:0] s[string];
  randc letter e[2];
  rand part x;
  rand part y[2];
  randc bit [1:0] d[];
  constraint c { q.size() == 2; d.size() == 3; foreach (a[i]) a[i] != 3; x.n == 0; }
endclass
module top;
  holder o = new;
  bit [3:0] seen[16];
  int bad = 0;
  initial begin
    o.s["x"] = 0; o.s["y"] = 0;
    // Three values for the elements of a, four for the others: 12 calls are
    // whole cycles of each.
    repeat (4) begin
      repeat (3) begin
        foreach (seen[i]) if (i < 3) seen[i] = 0;
        repeat (3) begin
          if (!o.randomize()) bad++;
          foreach (o.a[i]) seen[i][o.a[i]] = 1;
        end
        foreach (seen[i]) if (i < 3 && seen[i] != 7) bad++;
      end
      o.a.rand_mode(0);
      foreach (seen[i]) seen[i] = 0;
      repeat (3) if (!o.randomize()) bad++;
      repeat (4) begin
        if (!o.randomize()) bad++;
        seen[0][o.m[0][0]] = 1; seen[1][o.m[0][1]] = 1; seen[2][o.m[1][0]] = 1; seen[3][o.m[1][1]] = 1;
        seen[4][o.q[0]] = 1; seen[5][o.q[1]] = 1; seen[6][o.s["x"]] = 1; seen[7][o.s["y"]] = 1;
        seen[8][o.e[0] >> 1] = 1; seen[9][o.e[1] >> 1] = 1; seen[10][o.x.k] = 1; seen[11][o.y[0].k] = 1;
        seen[12][o.y[1].k] = 1; seen[13][o.d[0]] = 1; seen[14][o.d[1]] = 1; seen[15][o.d[2]] = 1;
      end
      foreach (seen[i]) if (seen[i] != 15) bad++;
      o.a.rand_mode(1);
    end
    $display("%0d wrong", bad);
  end
endmodule
""", ['0 wrong'])

fixed('modes of members', """
typedef struct { rand bit [15:0] v; bit [15:0] n; rand struct { rand bit [15:0] w[2]; int m; } in; } part;
class holder;
  rand part x;
  rand part y[2];
  rand bit [15:0] z;
endclass
module top;
  holder o = new;
  bit [15:0] was[8];
  // Which of the values a call changes; all are 16 bits, which rarely stay.
  function automatic void try_(string what);
    bit [7:0] changed = 0;
    was = '{o.x.v, o.x.in.w[0], o.x.in.w[1], o.y[0].v, o.y[0].in.w[1], o.y[1].v, o.z, o.x.n};
    repeat (3) begin
      if (!o.randomize()) $display("failed");
      changed |= {o.x.v != was[0], o.x.in.w[0] != was[1], o.x.in.w[1] != was[2], o.y[0].v != was[3],
                  o.y[0].in.w[1] != was[4], o.y[1].v != was[5], o.z != was[6], o.x.n != was[7]};
    end
    $display("%s %b modes %0d %0d", what, changed, o.x.v.rand_mode(), o.z.rand_mode());
  endfunction
  initial begin
    try_("all");
    o.x.v.rand_mode(0); try_("without x.v");
    o.x.v.rand_mode(1); o.x.in.rand_mode(0); try_("without x.in");
    o.x.rand_mode(0); try_("without x");
    o.y.rand_mode(0); try_("without y");
    o.x.rand_mode(1); try_("without y");
    o.rand_mode(0); try_("nothing");
    o.x.in.w.rand_mode(1); try_("x.in.w");
    o.rand_mode(1); try_("all");
    void'(o.randomize(null));
    was[0] = o.x.v; was[1] = o.z; was[2] = o.x.in.w[1];
    void'(o.randomize(x)); void'(o.randomize(x));
    $display("named %b", {o.x.v != was[0], o.x.in.w[1] != was[2], o.z != was[1]});
  end
endmodule
""", ['all 11111110 modes 1 1', 'without x.v 01111110 modes 0 1', 'without x.in 10011110 modes 1 1',
      'without x 00011110 modes 0 1', 'without y 00000010 modes 0 1', 'without y 11100010 modes 1 1',
      'nothing 00000000 modes 0 0', 'x.in.w 01100000 modes 0 0', 'all 11111110 modes 1 1', 'named 110'])

fixed('hooks and priorities', """
int order[$];
class unit;
  rand bit [3:0] v;
  int id;
  constraint c { soft v == id; }
  function new(int n); id = n; endfunction
  function void pre_randomize(); order.push_back(id); endfunction
  function void post_randomize(); order.push_back(-id); endfunction
endclass
class holder;
  rand unit a[1:2][1:0];
  rand unit n[string];
  rand bit [3:0] all, some;
  constraint c { foreach (a[i, j]) a[i][j].v == all; foreach (n[i]) n[i].v == some; }
endclass
module top;
  holder o = new;
  initial begin
    foreach (o.a[i, j]) o.a[i][j] = new(2 * i + j);
    o.n["b"] = new(9); o.n["a"] = new(8); o.n["none"] = null; o.n.delete("none");
    $display("%0d all %0d some %0d", o.randomize(), o.all, o.some);
    $display("%p", order);
  end
endmodule
""", ['1 all 4 some 9', "'{3, 2, 5, 4, 8, 9, -3, -2, -5, -4, -8, -9}"])

fixed('a null element', """
class unit; rand bit [3:0] v; endclass
class holder;
  rand unit a[2][2];
  rand unit n[int];
  rand bit [3:0] b;
endclass
module top;
  holder o = new;
  initial begin
    o.a[0][1] = new; o.n[4] = new; o.n[7] = null;
    $display("%0d", o.randomize() with { a[0][1].v == 5; n[4].v == 6; });
    $display("%0d %0d %0d", o.a[0][1].v, o.n[4].v, o.a[1][1] == null);
    $display("%0d", o.randomize() with { a[1][1].v == 5; });
    $display("%0d", o.randomize() with { n[7].v == 5; });
    $display("%0d", o.randomize() with { n[7] != null -> n[7].v == 5; });
  end
endmodule
""", ['1', '5 6 1', '0', '0', '1', 'error: a constraint reads through a rand handle that is null',
      'error: a constraint reads through a rand handle that is null'])

fixed('indices outside', """
class unit; rand bit [3:0] v; endclass
class holder;
  rand bit [3:0] a[2][2:1];
  rand bit [3:0] n[string];
  rand unit u[2];
  rand bit [3:0] b;
  int at = 1;
endclass
module top;
  holder o = new;
  initial begin
    o.n["x"] = 3; foreach (o.u[i]) o.u[i] = new;
    $display("%0d", o.randomize() with { a[at][at] == 5; a[1][2] == 7; });
    $display("%p", o.a[1]);
    $display("%0d", o.randomize() with { a[at][at - 1] == 5; });
    $display("%0d", o.randomize() with { a[at + 1][at] == 5; });
    $display("%0d", o.randomize() with { n["y"] == 5; });
    $display("%0d", o.randomize() with { u[at + 1].v == 5; });
    $display("%0d", o.randomize() with { at < 1 -> u[at + 1].v == 5; });
  end
endmodule
""", ['1', "'{7, 5}", '0', '0', '0', '0', '1', OUTSIDE.format('[1][0], outside its array'),
      OUTSIDE.format('[2][1], outside its array'),
      'error: a constraint selects an element of an associative array by a key that it does not '
      'have (18.5.7.1)', OUTSIDE.format('2, outside its array')])

fixed('names through handles', """
class leaf; rand bit [2:0] v; bit [2:0] n = 2; endclass
class node; rand leaf one = new; rand leaf many[2][2]; rand node next; rand bit [2:0] w; int bag[$];
  function new(); foreach (many[i, j]) many[i][j] = new; endfunction
endclass
module top;
  function automatic int total(int of[$]); return of.sum(); endfunction
  node o = new, p, q = new;
  initial begin
    o.next = new;
    p = o;
    repeat (3) begin
      $display("%0d %0d", o.randomize() with { o.one.v == 5; }, o.one.v);
      $display("%0d %0d", o.randomize() with { p.many[1][0].v == p.one.n + 1; }, o.many[1][0].v);
      $display("%0d %0d", o.randomize() with { foreach (p.many[i, j]) p.many[i][j].v == 2 * i + j; },
               o.many[1][1].v);
      $display("%0d %0d", o.randomize() with { o.next.one.v == 6; o.next.w == o.w; o.w == 1; }, o.next.one.v);
      $display("%0d %0d", o.next.randomize() with { o.next.one.v == 4; o.one.v == 0 || o.next.w == 3; },
               o.next.one.v);
    end
    o.bag = '{1, 2}; q.bag = '{3, 4};
    $display("%0d %0d", o.randomize() with { o.w == total(o.bag); }, o.w);
    $display("%0d %0d", o.randomize() with { o.w == total(q.bag); o.bag.size() == 2; }, o.w);
    $display("%0d %0d", o.randomize() with { foreach (q.bag[i]) o.w > q.bag[i]; o.w < 6; }, o.w);
    // Of another object: values of the state.
    q.one.v = 5;
    $display("%0d %0d", o.randomize() with { q.one.v == 5; o.w == q.one.v; }, o.w);
    $display("%0d", o.randomize() with { q.one.v == 4; });
    q.bag = '{3, 4, 5};
    $display("%0d %0d", o.randomize() with { o.bag.size() == 2; o.w == q.bag.size(); }, o.w);
  end
endmodule
""", 3 * ['1 5', '1 3', '1 3', '1 6', '1 4'] + ['1 3', '1 7', '1 5', '1 5', '0', '1 3'])

# The size of an array of handles is known before a constraint reads the size of
# what an element holds (18.4): the element that is removed is null.
fixed('a size through an element that a size removes', """
class leaf; rand bit [1:0] q[$]; endclass
class holder;
  rand leaf l[$];
  constraint c { l.size() == 2; foreach (l[i]) l[i].q.size() == i + 2; }
  function new();
    leaf u;
    repeat (2) begin u = new; l.push_back(u); end
    l.push_back(null);
  endfunction
endclass
module top;
  holder o = new;
  initial begin
    $display("%0d", o.randomize());
    $display("%0d %0d %0d", o.l.size(), o.l[0].q.size(), o.l[1].q.size());
  end
endmodule
""", ['1', '2 2 3'])

fixed('every arrangement', """
class holder;
  rand bit [1:0] a[2][2];
  rand bit [1:0] n[string];
  constraint c { unique {a}; unique {n}; a[0][0] < a[1][1]; }
endclass
module top;
  holder o = new;
  int seen[int], of[int];
  initial begin
    o.n["p"] = 0; o.n["q"] = 0; o.n["r"] = 0;
    repeat (600) begin
      if (!o.randomize()) $display("failed");
      seen[{o.a[0][0], o.a[0][1], o.a[1][0], o.a[1][1]}]++;
      of[{o.n["p"], o.n["q"], o.n["r"]}]++;
    end
    // 12 of the 24 orders of 4 values, about 50 times each; 24 choices of 3 of
    // 4 values, about 25 times each.
    $display("%0d %0d", seen.size(), of.size());
    foreach (seen[i]) if (seen[i] < 20 || seen[i] > 90) $display("%0d: %0d", i, seen[i]);
    foreach (of[i]) if (of[i] < 5 || of[i] > 55) $display("%0d: %0d", i, of[i]);
  end
endmodule
""", ['12 24'])

fixed('mixed selects and loops', """
module top;
  typedef struct { rand bit [2:0] v; } part;
  class unit; rand bit [2:0] v; endclass
  class holder;
    rand bit [3:0][1:0] a[2]; rand bit [0:3][2:0] up[2];
    rand bit [2:0] s[string], q[$], x, y;
    rand part p[2];
    rand unit o[2];
    bit [2:0] st[2][2], sd[$][$];
    int k = 1;
    function new();
      s["low"] = 0; s["high"] = 1; foreach (o[i]) o[i] = new;
      foreach (st[i, j]) st[i][j] = 2 * i + j;
      sd = '{'{1, 2, 3}, '{4}};
    endfunction
  endclass
  holder o = new;
  int ok;
  initial begin
    ok = o.randomize() with { a[k][k + 1] == 2; a[0][k][1] == 1; a[1][2][k - 1] == 0; };
    $display("%0d %0d %0d", ok, o.a[1][2], o.a[0][1][1]);
    ok = o.randomize() with { a[k][k +: 2] == 5; a[k - 1][3 -: 2] == 9; foreach (a[i, j, b]) if (j == 0) a[i][j][b] == b; };
    $display("%0d %0d %0d %0d %0d", ok, o.a[1][2:1], o.a[0][3:2], o.a[0][0], o.a[1][0]);
    ok = o.randomize() with { foreach (a[, j]) a[0][j] == j; };
    $display("%0d %0d", ok, o.a[0]);
    ok = o.randomize() with { foreach (a[i]) foreach (a[i][j]) a[i][j] == (i ^ j); };
    $display("%0d %0d %0d", ok, o.a[0], o.a[1]);
    ok = o.randomize() with { foreach (a[i]) foreach (a[i][j]) a[i][j] == i + j; };
    $display("%0d %0d", ok, o.a[1]);
    ok = o.randomize() with { s["low"] < s["high"]; s.sum(e) with (int'(e)) == 9; s.size() == 2; s.exists("low"); };
    $display("%0d %0d %0d", ok, 5'(o.s["low"]) + o.s["high"], o.s["low"] < o.s["high"]);
    ok = o.randomize() with { foreach (p[i]) p[i].v == o[i].v; o[0].v == 3; unique {p[0].v, p[1].v}; };
    $display("%0d %0d %0d", ok, o.p[0].v, o.p[1].v != 3);
    ok = o.randomize() with { foreach (st[i, j]) (i == 1 && j == 1) -> x == st[i][j]; y == st[1].sum(); };
    $display("%0d %0d %0d", ok, o.x, o.y);
    ok = o.randomize() with { foreach (sd[i, j]) x >= sd[i][j]; y == sd[0].sum() + sd[k].size(); };
    $display("%0d %0d %0d", ok, o.x >= 4, o.y);
    ok = o.randomize() with { q.size() == 4; unique {q[1:3]}; foreach (q[i]) q[i] inside {[0:2]}; };
    $display("%0d %0d %0d", ok, o.q[1] + o.q[2] + o.q[3], o.q[1] * o.q[2] * o.q[3]);
    ok = o.randomize() with { up[k][k +: 2] == 6'o35; up[0][k + 2 -: 2] == 6'o17; up[k][k + 2] == 6; };
    $display("%0d %0d %0d", ok, o.up[0][2:3], o.up[1][1:3]);
    ok = o.randomize() with { q.size() == 5; unique {q[k +: 2]}; unique {q[k + 2 -: 2]}; q[3] == q[k];
                              q[0] == q[2]; };
    $display("%0d %0d", ok, o.q[1] != o.q[2]);
    ok = o.randomize() with { up[k][k + 2 +: 2] == 1; };
    $display("%0d %0d", ok, o.k);
    ok = o.randomize() with { a[k][k - 2] == 1; };
    $display("%0d %0d", ok, o.k);
    ok = o.randomize() with { a[k][k + 2 +: 2] == 1; };
    $display("%0d %0d", ok, o.k);
  end
endmodule
""", ['1 2 1', '1 5 9 2 2', '1 228', '1 228 177', '0 177', '1 9 1', '1 3 1', '1 3 5', '1 1 7',
      '1 3 0', '1 15 238', '1 1', '0 1', '0 1', '0 1']
      + 3 * ['error: a constraint reads through a null class handle or an invalid index'])

fixed('reductions and trees', """
module top;
  class part; rand bit [2:0] v; bit [2:0] w = 2; endclass
  class state;
    part list[$], some[2];
    bit [2:0] a[2][3], q[$][$];
  endclass
  class tree;
    rand bit [3:0] x;
    rand tree kids[$];
    rand int unsigned total;
    bit [3:0] y = 3;
    constraint c { foreach (kids[i]) kids[i].x > x; total == kids.sum(k) with (int'(k.x)); }
  endclass
  class holder;
    rand int s;
    rand bit [2:0] p[2][3], e[3];
    rand bit [5:0] z;
    state g = new;
    constraint c {
      s == g.list.sum(x) with (int'(x.w));
      foreach (p[i, j]) p[i][j] == g.a[i][j] + (g.some[i].w == 2);
      z == g.q[1].size() + g.q[0].sum();
      foreach (g.q[i, j]) p[i][j] == g.q[i][j] + 1;
      foreach (e[i]) (i < g.q.size()) -> e[i] == g.q[i][1] + g.q[i].size();
    }
    function new();
      part u;
      repeat (4) begin u = new; g.list.push_back(u); end
      foreach (g.some[i]) g.some[i] = new;
      foreach (g.a[i, j]) g.a[i][j] = i + j;
      g.q = '{'{0, 1, 2}, '{1, 2}};
    endfunction
  endclass
  holder o = new;
  tree r = new, u;
  int ok;
  initial begin
    ok = o.randomize();
    $display("%0d %0d %p %0d %0d %0d", ok, o.s, o.p, o.z, o.e[0], o.e[1]);
    repeat (3) begin u = new; r.kids.push_back(u); end
    repeat (3) begin
      ok = r.randomize();
      $display("%0d %0d %0d", ok, r.kids[0].x > r.x && r.kids[1].x > r.x && r.kids[2].x > r.x,
               r.total == int'(r.kids[0].x) + r.kids[1].x + r.kids[2].x);
    end
    ok = r.randomize() with { foreach (r.kids[i]) r.kids[i].x == 9 + i; r.kids[1].total == 0;
                              r.kids[0].y == 3; r.kids.size() == 3; };
    $display("%0d %0d %0d", ok, r.x < 9, r.total);
    u = r.kids[1];
    ok = r.randomize() with { r.kids[1].x == u.y + 8; };
    $display("%0d %0d", ok, r.kids[1].x);
    ok = u.randomize() with { r.kids[1].x == 7; };
    $display("%0d %0d", ok, r.kids[1].x);
  end
endmodule
""", ["1 8 '{'{1, 2, 3}, '{2, 3, 4}} 5 4 4"] + 3 * ['1 1 1'] + ['1 1 30', '1 11', '1 7'])

fixed('locals of the caller', """
class holder; rand bit [3:0] x; endclass
module top;
  function automatic int total(int of[$]); return of.sum(); endfunction
  function automatic void go(holder o);
    int q[$] = '{1, 2, 4}, d[] = new[2], ok;
    ok = o.randomize() with { x == total(q); }; $display("%0d %0d", ok, o.x);
    ok = o.randomize() with { x == q.size() + d.size(); }; $display("%0d %0d", ok, o.x);
    ok = o.randomize() with { foreach (q[i]) x > q[i]; x < 6; }; $display("%0d %0d", ok, o.x);
  endfunction
  holder o = new;
  initial go(o);
endmodule
""", ['1 7', '1 5', '1 5'])

# What the standard does not allow, or gives no meaning.
REFUSED = """
typedef struct {{ rand bit [3:0] v; int n; }} part;
typedef struct {{ int n; }} plain;
class holder;
  rand part x, y[2]; rand plain z; rand bit [3:0] i; int l[2][$];
endclass
module top;
  holder o = new;
  initial {statement}
endmodule
"""
for name, statement, message in (
        ('the mode of a structure', '$display(o.x.rand_mode());',
         "'rand_mode' can only query the state of a singular variable; select an individual "
         'element or member'),
        ('the mode of a member that is not random', 'o.x.n.rand_mode(0);',
         "invalid member access for type 'int'"),
        ('the mode of a structure without random members', 'o.z.rand_mode(0);',
         'rand_mode() of a structure or a member that has no random variable '
         '(IEEE 1800-2023 18.8)'),
        ('a list at a random position', "void'(o.randomize() with { x.v inside {l[i]}; });",
         'a constraint selects an element at a random position')):
    fixed(name, REFUSED.format(statement=statement), ['error: ' + message], 2)


def run(args, folder, *arguments):
    return subprocess.run([args.kirimasim, *arguments], cwd=folder, capture_output=True, text=True,
                          check=False, timeout=240)


def generated(args, case):
    name, (text, judge, values, legal, shape) = case
    with tempfile.TemporaryDirectory() as folder:
        folder = Path(folder)
        (folder / 't.sv').write_text(text, encoding='utf-8')
        outputs = []
        for tier in ('vm', 'native'):
            done = run(args, folder, f'--tier={tier}', 't.sv')
            wrong = f'exit code {done.returncode}: {done.stderr[:700]}' if done.returncode else \
                judged(done.stdout.splitlines(), judge, values, legal, shape)
            if wrong:
                return f'{name} --tier={tier}: {wrong}\n{text}'
            outputs.append(done.stdout)
        saved = run(args, folder, '--dump-sir=1', 't.sv')
        (folder / 't.sir').write_text(saved.stdout, encoding='utf-8')
        done = run(args, folder, '--load-sir=t.sir')
        if len({*outputs, done.stdout}) != 1:
            return f'{name}: the tiers or the saved SIR differ\n{text}'
    return ''


def by_hand(args, case):
    name, text, want, code = case
    with tempfile.TemporaryDirectory() as folder:
        folder = Path(folder)
        (folder / 't.sv').write_text(text, encoding='utf-8')
        for tier in ('vm', 'native'):
            done = run(args, folder, f'--tier={tier}', 't.sv')
            got = done.stdout.splitlines()
            # Each error without its place in the design and its option.
            got += [re.split(r' \[(?:kirima-|top\b)', line[line.index('error:'):])[0]
                    for line in done.stderr.splitlines() if 'error:' in line]
            if got != want or done.returncode != code:
                return f'{name} --tier={tier}: exit code {done.returncode}, {got}, not {want}\n{text}'
    return ''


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
    places = list(PLACES)
    for number, (shape, form) in enumerate(itertools.product(SHAPES, FORMS)):
        for seed in range(args.first_seed, args.first_seed + args.seeds):
            # Every shape meets every form, in two places of the six for a seed.
            for place in (places[(number + 2 * seed) % 6], places[(number + 2 * seed + 3) % 6]):
                made = program(shape, form, place, seed)
                if made:
                    cases.append((f'{shape} {form} {place} {seed}', made))
    cases = [c for c in cases if args.only in c[0]]
    chosen = [c for c in FIXED if args.only in c[0]]
    if args.show:
        for case in cases:
            print(f'// {case[0]}\n{case[1][0]}')
        return 0
    with ThreadPoolExecutor(args.jobs) as pool:
        failures = [f for f in pool.map(lambda c: generated(args, c), cases) if f]
        failures += [f for f in pool.map(lambda c: by_hand(args, c), chosen) if f]
    for failure in failures:
        print(failure)
    print(f'{len(cases) + len(chosen)} cases, {len(failures)} failed')
    return int(bool(failures) or not cases + chosen)


if __name__ == '__main__':
    sys.exit(main())
