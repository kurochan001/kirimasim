#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The type of the operands of constraints (IEEE 1800-2023 18.3, 11.6, 11.8).

A constraint is an ordinary expression. An operand takes the type of the
expression around it and is extended by the sign of that type, not by its own
(11.8.2). Each form below is a constraint over a signed and an unsigned random
variable, over state values and over constants. For every pair of values the
design asks for them and the form: `randomize` succeeds exactly where the form
is true. The script computes that from the rules of 11.6 and 11.8, and the
design prints the same expression evaluated outside a constraint, too."""

import argparse
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

S, U = (3, True), (5, False)
VARIABLES = {'s': S, 'u': U, 't': (5, True), 'ps': S, 'pu': (4, False)}
STATE = {'t': 5, 'ps': -3, 'pu': 13}
COMPARE = {'==': lambda a, b: a == b, '!=': lambda a, b: a != b, '<': lambda a, b: a < b,
           '<=': lambda a, b: a <= b, '>': lambda a, b: a > b, '>=': lambda a, b: a >= b}
BINARY = {'+': lambda a, b: a + b, '-': lambda a, b: a - b, '*': lambda a, b: a * b,
          '&': lambda a, b: a & b, '|': lambda a, b: a | b, '^': lambda a, b: a ^ b}


def number(bits, width, signed):
    bits &= (1 << width) - 1
    return bits - (1 << width) if signed and bits >> (width - 1) else bits


def lit(width, value, signed=False):
    return ('lit', width, signed, value)


def type_of(e):
    """The self-determined type (11.6.1, 11.8.1)."""
    kind = e[0]
    if kind == 'var':
        return VARIABLES[e[1]]
    if kind == 'lit':
        return e[1], e[2]
    if kind == 'bin' or kind == 'cond':
        (a, x), (b, y) = type_of(e[2]), type_of(e[3])
        return max(a, b), x and y
    if kind in ('neg', 'not'):
        return type_of(e[1])
    if kind == 'shift':
        return type_of(e[2])
    if kind == 'signed':
        return type_of(e[1])[0], True
    if kind == 'concat':
        return type_of(e[1])[0], False
    return 1, False


def value(e, env, width, signed):
    """The value of an operand in an expression of this type (11.8.2)."""
    kind = e[0]
    if kind == 'bin':
        return number(BINARY[e[1]](value(e[2], env, width, signed),
                                   value(e[3], env, width, signed)), width, signed)
    if kind == 'cond':
        return value(e[2] if truth(e[1], env) else e[3], env, width, signed)
    if kind == 'neg':
        return number(-value(e[1], env, width, signed), width, signed)
    if kind == 'not':
        return number(~value(e[1], env, width, signed), width, signed)
    if kind == 'shift':
        amount = number(value(e[3], env, *type_of(e[3])), type_of(e[3])[0], False)
        x = value(e[2], env, width, signed)
        if e[1] == '<<':
            return number(x << amount, width, signed)
        if e[1] == '>>':
            x = number(x, width, False)
        return number(x >> amount, width, signed)
    own, sign = type_of(e)
    if kind == 'var':
        x = env[e[1]]
    elif kind == 'lit':
        x = number(e[3], own, sign)
    elif kind in ('signed', 'concat'):
        x = value(e[1], env, *type_of(e[1]))
    else:
        x = int(truth(e, env))
    # The operand takes the sign of the expression before it is extended.
    return number(number(x, own, signed), width, signed)


def bounds(item):
    return item[1:] if item[0] == 'range' else (item, item)


def truth(e, env):
    if e[0] == 'cmp':
        (a, x), (b, y) = type_of(e[2]), type_of(e[3])
        common = max(a, b), x and y
        return COMPARE[e[1]](value(e[2], env, *common), value(e[3], env, *common))
    if e[0] == 'inside':
        ends = [end for item in e[2] for end in bounds(item)]
        types = [type_of(x) for x in (e[1], *ends)]
        common = max(w for w, _ in types), all(s for _, s in types)
        x = value(e[1], env, *common)
        return any(value(low, env, *common) <= x <= value(high, env, *common)
                   for low, high in map(bounds, e[2]))
    return value(e, env, *type_of(e)) != 0


def text(e):
    kind = e[0]
    if kind == 'var':
        return e[1]
    if kind == 'lit':
        sign = '-' if e[3] < 0 else ''
        return f"{sign}{e[1]}'{'s' if e[2] else ''}d{abs(e[3])}"
    if kind in ('bin', 'cmp', 'shift'):
        return f'({text(e[2])} {e[1]} {text(e[3])})'
    if kind == 'cond':
        return f'({text(e[1])} ? {text(e[2])} : {text(e[3])})'
    if kind == 'neg':
        return f'(-{text(e[1])})'
    if kind == 'not':
        return f'(~{text(e[1])})'
    if kind == 'signed':
        return f"signed'({text(e[1])})"
    if kind == 'concat':
        return f'{{{text(e[1])}}}'
    items = ', '.join(f'[{text(i[1])}:{text(i[2])}]' if i[0] == 'range' else text(i) for i in e[2])
    return f'({text(e[1])} inside {{{items}}})'


def forms():
    s, u, t, ps, pu = (('var', name) for name in ('s', 'u', 't', 'ps', 'pu'))
    six = lit(6, 6)
    for op in COMPARE:
        yield ('cmp', op, s, six)
        yield ('cmp', op, s, u)
        yield ('cmp', op, s, t)
        yield ('cmp', op, u, ps)
    for op in BINARY:
        yield ('cmp', '==', ('bin', op, s, u), lit(5, 14))
        yield ('cmp', '>', ('bin', op, s, u), lit(7, 90))
        yield ('cmp', '<', ('bin', op, s, t), lit(6, 0, True))
        yield ('cmp', '<', ('signed', ('bin', op, s, u)), lit(6, 0, True))
        yield ('cmp', '>=', ('bin', op, s, pu), ('bin', op, ps, u))
    for wrap in ('neg', 'not'):
        yield ('cmp', '==', (wrap, s), lit(6, 58))
        yield ('cmp', '<', (wrap, s), u)
        yield ('cmp', '<', (wrap, s), t)
    for op in ('<<', '>>', '>>>'):
        yield ('cmp', '==', ('shift', op, s, lit(2, 1)), lit(6, 6))
        yield ('cmp', '>', ('shift', op, s, lit(2, 1)), u)
        yield ('cmp', '<', ('shift', op, s, lit(2, 1)), t)
        yield ('cmp', '>', ('shift', op, u, s), lit(5, 3))
    yield ('cmp', '==', ('cond', ('cmp', '>', u, lit(5, 9)), s, u), lit(6, 6))
    yield ('cmp', '<', ('cond', ('cmp', '>', u, lit(5, 9)), s, t), lit(6, 0, True))
    yield ('cmp', '==', ('concat', s), lit(6, 6))
    yield ('cmp', '==', ('signed', ('concat', s)), lit(6, -2, True))
    yield ('inside', s, [six])
    yield ('inside', s, [lit(6, 62), ('range', lit(6, 4), lit(6, 5))])
    yield ('inside', s, [('range', lit(6, -3, True), lit(6, 1, True))])
    yield ('inside', s, [('range', lit(6, 1, True), lit(6, 5))])
    yield ('inside', s, [u, lit(2, 3)])
    yield ('inside', u, [s, ps])
    yield ('inside', ('bin', '+', s, u), [('range', lit(5, 3), lit(5, 17))])
    yield ('inside', t, [s, ('range', ps, ('bin', '-', s, lit(3, 1, True)))])
    yield ('bin', '+', s, u)


US = (0, 3, 6, 10, 13, 22, 29, 31)
DECLARED = "bit signed [4:0] t = 5'sd5;\n  bit signed [2:0] ps = -3'sd3;\n  bit [3:0] pu = 4'd13;"
VALUES = "bit signed [2:0] vs;\n  bit [4:0] vu;"


def design(container, form):
    written = text(form)
    ask = f's == vs; u == vu; {written};'
    if container == 'block':
        head = (f'class box;\n  rand bit signed [2:0] s;\n  rand bit [4:0] u;\n  {DECLARED}\n  {VALUES}\n'
                f'  constraint form {{ {ask} }}\nendclass\nmodule top;\n  box o = new;\n')
        call, o = 'o.vs = vs; o.vu = vu; ok = o.randomize();', 'o.'
    elif container == 'inline':
        head = (f'class box;\n  rand bit signed [2:0] s;\n  rand bit [4:0] u;\n  {DECLARED}\nendclass\n'
                'module top;\n  box o = new;\n')
        call, o = f'ok = o.randomize() with {{ s == local::vs; u == local::vu; {written}; }};', 'o.'
    else:
        head = f'module top;\n  bit signed [2:0] s;\n  bit [4:0] u;\n  {DECLARED}\n'
        call, o = f'ok = std::randomize(s, u) with {{ {ask} }};', ''
    outside = f'  function automatic bit plain(bit signed [2:0] s, bit [4:0] u);\n'
    outside += ''.join(f'    {d}\n' for d in DECLARED.replace('bit signed [4:0] t', 'automatic bit signed [4:0] t')
                       .replace('bit signed [2:0] ps', 'automatic bit signed [2:0] ps')
                       .replace('bit [3:0] pu', 'automatic bit [3:0] pu').split('\n  '))
    outside += f'    return ({written}) ? 1 : 0;\n  endfunction\n'
    us = ', '.join(map(str, US))
    return (head + f'  {VALUES}\n  int ok, us[{len(US)}] = \'{{{us}}};\n' + outside +
            '  initial begin\n    for (int i = -4; i < 4; ++i) foreach (us[k]) begin\n'
            f'      vs = i; vu = us[k];\n      {call}\n'
            f'      if (ok != 0 && ({o}s != vs || {o}u != vu)) $display("wrong values");\n'
            '      $write("%0d%0d ", ok != 0, plain(vs, vu));\n    end\n    $display("");\n  end\nendmodule\n')


def expected(form):
    line = ''
    for s in range(-4, 4):
        for u in US:
            held = int(truth(form, dict(STATE, s=s, u=u)))
            line += f'{held}{held} '
    return line + '\n'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', type=Path, required=True)
    parser.add_argument('--jobs', type=int, default=4)
    args = parser.parse_args()
    rows = [(container, form) for container in ('block', 'inline', 'std') for form in forms()]
    with tempfile.TemporaryDirectory(prefix='constraint sign ') as tmp:

        def run(item):
            number_, (container, form) = item
            path = Path(tmp) / f'{number_}.sv'
            path.write_text(design(container, form))
            ran = subprocess.run([str(args.kirimasim.resolve()), '--top=top', str(path)],
                                 capture_output=True, text=True, timeout=120)
            if ran.returncode == 0 and ran.stdout == expected(form):
                return None
            return (f'{container}: {text(form)}\n  exit {ran.returncode}\n  expected {expected(form)}'
                    f'  got      {ran.stdout}  {ran.stderr[-300:]}')

        with ThreadPoolExecutor(args.jobs) as pool:
            failed = [r for r in pool.map(run, enumerate(rows)) if r]
    for failure in failed:
        print(failure)
    print(f'constraint sign: {len(rows)} designs, {len(rows) * 8 * len(US)} calls, {len(failed)} failed')
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
