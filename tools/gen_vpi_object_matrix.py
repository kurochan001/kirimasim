#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The matrix of P5.6 slice 3 (VPI_SPEC.md, "Objects and iteration"):
declaration x container for the types of objects, and relation x parent
for the iteration table, ranges, bits and elements.

The expected lines come from a model of the declarations written from IEEE
1800-2023 37.17, 36.12.1 and Annex M here, sharing no code with kirimasim:
each declaration knows its type, size, ranges and elements, and each
relation picks children by type. tests/probes/vpi/objects.c is the library;
tests/cli/run_vpi_object_tests.py runs the cases."""

import argparse
import json
import math
from dataclasses import dataclass, field
from pathlib import Path

# Annex K and M numbers.
LOGIC, BIT, BYTE, SHORTINT, INT, LONGINT, INTEGER, TIME = 48, 620, 614, 611, 612, 610, 25, 63
STRUCT = 618
VAR_SELECT = 68
REAL, ENUM, NET, NET_ARRAY, ARRAY_VAR = 47, 617, 36, 114, 116
NET_BIT, VAR_BIT, MODULE, GEN_SCOPE, NAMED_BEGIN, PARAMETER = 37, 49, 32, 134, 33, 41
R_NET, R_NET_ARRAY, R_REG, R_REG_ARRAY, R_MEMORY, R_VARIABLES = 36, 114, 48, 116, 29, 100
R_INTERNAL_SCOPE, R_BIT, R_RANGE, R_MEMORY_WORD, R_MODULE, R_INSTANCE = 92, 90, 115, 30, 32, 745
R_GEN_SCOPE, R_NAMED_BEGIN, R_PARAMETER = 134, 33, 41
NAMED_FORK, TASK, FUNCTION = 35, 59, 20
VARIABLE_TYPES = (LOGIC, BIT, BYTE, SHORTINT, INT, LONGINT, INTEGER, TIME, REAL, ENUM)
FAILS = 3  # vpiError, the level of a refused call
INT_VAL, REAL_VAL, SCALAR_VAL, VECTOR_VAL, TIME_VAL = 6, 7, 5, 9, 11


@dataclass
class Decl:
    """One declaration: its text, its type, its packed range (None for a
    scalar or a real) and its unpacked ranges with the type of an element."""
    name: str
    text: str
    kind: int
    packed: tuple | None = None
    unpacked: list = field(default_factory=list)
    element: int = 0
    net: bool = False

    @property
    def width(self):
        if self.kind == REAL:
            return 64
        return abs(self.packed[0] - self.packed[1]) + 1 if self.packed else 1


def declarations():
    return [
        Decl('l1', 'logic l1;', LOGIC),
        Decl('l4', 'logic [3:0] l4;', LOGIC, (3, 0)),
        Decl('b1', 'bit b1;', BIT),
        Decl('b8', 'bit [0:7] b8;', BIT, (0, 7)),
        Decl('y', 'byte y;', BYTE, (7, 0)),
        Decl('s', 'shortint s;', SHORTINT, (15, 0)),
        Decl('i', 'int i;', INT, (31, 0)),
        Decl('ll', 'longint ll;', LONGINT, (63, 0)),
        Decl('n', 'integer n;', INTEGER, (31, 0)),
        Decl('t', 'time t;', TIME, (63, 0)),
        Decl('r', 'real r;', REAL),
        Decl('rt', 'realtime rt;', REAL),
        Decl('e', 'enum {E0, E1} e;', ENUM, (31, 0)),
        Decl('f', 'enum logic [1:0] {F0, F1} f;', ENUM, (1, 0)),
        Decl('ps', 'struct packed {logic [3:0] a; logic b;} ps;', STRUCT, (4, 0)),
        Decl('bp', 'bit [1:0][2:0] bp;', BIT, (5, 0)),
        Decl('bs', 'struct packed {bit a; bit [2:0] b;} bs;', STRUCT, (3, 0)),
        Decl('mem', 'logic [7:0] mem [0:3];', ARRAY_VAR, (7, 0), [(0, 3)], LOGIC),
        Decl('ia', 'int ia [2];', ARRAY_VAR, (31, 0), [(0, 1)], INT),
        Decl('ba', 'bit [3:0] ba [1:2][0:1];', ARRAY_VAR, (3, 0), [(1, 2), (0, 1)], BIT),
        Decl('lm', 'logic [1:0] lm [1:0][0:2];', ARRAY_VAR, (1, 0), [(1, 0), (0, 2)], LOGIC),
        Decl('dm', 'logic [3:0] dm [3:1];', ARRAY_VAR, (3, 0), [(3, 1)], LOGIC),
        Decl('w1', 'wire w1;', NET, net=True),
        Decl('w4', 'wire [3:0] w4;', NET, (3, 0), net=True),
        Decl('wa', 'wire [7:0] wa [0:1];', NET_ARRAY, (7, 0), [(0, 1)], NET, net=True),
    ]


def describe(full, decl):
    size = math.prod(abs(l - r) + 1 for l, r in decl.unpacked) if decl.unpacked else decl.width
    return f'{decl.kind} {full} size={size}'


def element_line(full, decl, index):
    if len(decl.unpacked) > 1:
        (left, right), *_ = decl.unpacked[1:]
        return f'{decl.kind} {full}[{index}] size={abs(left - right) + 1}'
    return f'{decl.element} {full}[{index}] size={decl.width}'


def walk(left, right):
    step = 1 if left <= right else -1
    return list(range(left, right + step, step))


def gives(relation, decl):
    """The scope relations of the table: which declarations they give."""
    is_array = bool(decl.unpacked)
    if relation == R_NET:
        return decl.net and not is_array
    if relation == R_NET_ARRAY:
        return decl.net and is_array
    if relation == R_REG_ARRAY:
        return not decl.net and is_array
    if relation == R_MEMORY:
        return not decl.net and len(decl.unpacked) == 1 and decl.element == LOGIC
    if relation == R_VARIABLES:
        return not decl.net
    return not is_array and decl.kind == relation


def scope_source(decls):
    return '\n'.join(f'  {d.text}' for d in decls) + '\n  assign w1 = 0;\n'


def design(body):
    child = 'module child;\n' + scope_source(declarations()) + 'endmodule\n'
    return ('module top;\n' + scope_source(declarations()) + '  parameter P = 3;\n'
            '  child c();\n  if (1) begin : g\n' + scope_source(declarations()).replace('\n  ', '\n    ')
            + '  end\n  task tk; logic v; v = 0; endtask\n  function int fn(); return 0; endfunction\n'
            '  task none; endtask\n  task unused; logic u; endtask\n'
            '  initial fork : fk tk(); void\'(fn()); none(); join\n'
            '  initial begin : blk\n' + body + '  end\nendmodule\n' + child)


def iteration_cases():
    decls = declarations()
    scopes = {'top': 'top', 'child': 'top.c', 'generate': 'top.g'}
    relations = [R_NET, R_NET_ARRAY, R_REG, R_REG_ARRAY, R_MEMORY, R_VARIABLES, *VARIABLE_TYPES[1:]]
    for label, scope in scopes.items():
        calls, expected = [], []
        for relation in relations:
            calls.append(f'$vo_iter("{scope}", {relation}, 0);')
            items = sorted(describe(f'{scope}.{d.name}', d) for d in decls if gives(relation, d))
            expected += [f'iter {scope} {relation} level=0', *(f'  {line}' for line in items)]
        body = ''.join(f'    {c}\n' for c in calls)
        yield f'scope_relations_{label}', design(body), expected
    # Scopes, parameters and the top level.
    body = ''.join(f'    $vo_iter({p}, {r}, 0);\n' for p, r in (
        ('"top"', R_INTERNAL_SCOPE), ('"top"', R_MODULE), ('"top"', R_GEN_SCOPE),
        ('"top"', R_NAMED_BEGIN), ('"top"', NAMED_FORK), ('"top"', TASK), ('"top"', FUNCTION),
        ('"top"', 34),
        ('"top"', R_PARAMETER), ('""', R_MODULE), ('""', R_INSTANCE),
        ('""', R_NET), ('"top.l4"', R_NET), ('"top.c"', R_INTERNAL_SCOPE)))
    def listed(scope, relation, *items, level=0):
        return [f'iter {scope} {relation} level={level}', *(f'  {i}' for i in sorted(items))]
    yield 'scopes', design(body), [
        *listed('top', R_INTERNAL_SCOPE, f'{GEN_SCOPE} top.g', f'{NAMED_BEGIN} top.blk',
                f'{MODULE} top.c', f'{NAMED_FORK} top.fk', f'{TASK} top.tk', f'{FUNCTION} top.fn',
                f'{TASK} top.none', f'{TASK} top.unused'),
        *listed('top', R_MODULE, f'{MODULE} top.c'),
        *listed('top', R_GEN_SCOPE, f'{GEN_SCOPE} top.g'),
        *listed('top', R_NAMED_BEGIN, f'{NAMED_BEGIN} top.blk'),
        *listed('top', NAMED_FORK, f'{NAMED_FORK} top.fk'),
        *listed('top', TASK, f'{TASK} top.tk', f'{TASK} top.none', f'{TASK} top.unused'),
        *listed('top', FUNCTION, f'{FUNCTION} top.fn'),
        *listed('top', 34),  # vpiNamedEvent is a valid relation with no matches here
        *listed('top', R_PARAMETER, f'{PARAMETER} top.P size=32'),
        *listed('-', R_MODULE, f'{MODULE} top'),
        # The compilation unit is an instance too (3.12.1, 37.10).
        *listed('-', R_INSTANCE, f'{MODULE} top', '600 $unit:: size=0'),
        *listed('-', R_NET, level=FAILS), *listed('top.l4', R_NET, level=FAILS),
        *listed('top.c', R_INTERNAL_SCOPE)]


def object_cases():
    decls = declarations()
    for label, scope in (('top', 'top'), ('generate', 'top.g'), ('child', 'top.c')):
        body, expected = '', []
        for d in decls:
            full = f'{scope}.{d.name}'
            body += f'    $vo_type("{full}");\n'
            expected.append(f'type {describe(full, d)}')
        yield f'types_{label}', design(body), expected


def structure_cases():
    """Ranges, bits and elements of top's declarations."""
    decls = {d.name: d for d in declarations()}
    body, expected = '', []
    for name in ('l1', 'l4', 'b8', 'i', 'r', 'mem', 'ba', 'lm', 'dm', 'wa', 'w4'):
        d = decls[name]
        body += f'    $vo_iter("top.{name}", {R_RANGE}, 1);\n'
        ranges = d.unpacked or ([d.packed] if d.packed else [])
        expected.append(f'iter top.{name} {R_RANGE} level=0')
        expected += [f'  range {l}:{r} size={abs(l - r) + 1}' for l, r in ranges]
    for name in ('l1', 'l4', 'b8', 'w4', 'i'):
        d = decls[name]
        body += f'    $vo_iter("top.{name}", {R_BIT}, 1);\n'
        expected.append(f'iter top.{name} {R_BIT} level=0')
        # 37.17, note 12: a predefined integer is not a vector for vpiBit.
        if d.packed and (d.net or d.kind in (LOGIC, BIT)):
            kind = NET_BIT if d.net else VAR_BIT
            expected += [f'  {kind} top.{name}[{i}] size=1' for i in walk(*d.packed)]
    for name, relation in (('mem', R_MEMORY_WORD), ('mem', R_REG), ('ia', R_REG), ('dm', R_MEMORY_WORD),
                           ('ia', R_MEMORY_WORD), ('wa', R_NET), ('wa', R_MEMORY_WORD)):
        d = decls[name]
        body += f'    $vo_iter("top.{name}", {relation}, 1);\n'
        expected.append(f'iter top.{name} {relation} level=0')
        expected += [f'  {element_line(f"top.{name}", d, i)}' for i in walk(*d.unpacked[0])]
    for name, relation in (('ba', R_MEMORY_WORD), ('wa', R_REG), ('mem', R_NET), ('r', R_BIT),
                           ('top', R_RANGE), ('top', R_BIT), ('l4', R_MEMORY_WORD)):
        target = 'top' if name == 'top' else f'top.{name}'
        body += f'    $vo_iter("{target}", {relation}, 1);\n'
        expected.append(f'iter {target} {relation} level={FAILS}')
    for name, index in (('mem', 1), ('ia', 0), ('wa', 1), ('ba', 2), ('ba', 1), ('dm', 2), ('lm', 0)):
        d = decls[name]
        body += f'    $vo_index("top.{name}", {index});\n'
        expected.append(f'index {element_line(f"top.{name}", d, index)}')
    yield 'structure', design(body), expected


def argument_cases():
    """An argument has the type of its declaration. An element of an array of
    variables is a var select (37.17, detail 7), and one of nets is a net."""
    decls = {d.name: d for d in declarations()}
    body, expected = '', []
    for name in ('l1', 'l4', 'b8', 'y', 's', 'i', 'll', 'n', 't', 'r', 'e', 'f', 'ps', 'bp', 'bs',
                 'w1', 'w4'):
        d = decls[name]
        body += f'    $vo_arg({name});\n'
        expected.append(f'arg {d.kind} size={d.width}')
    for text, name in (('mem[1]', 'mem'), ('ia[1]', 'ia'), ('ba[2][1]', 'ba'), ('wa[0]', 'wa')):
        d = decls[name]
        body += f'    $vo_arg({text});\n'
        expected.append(f'arg {d.element if d.net else VAR_SELECT} size={d.width}')
    yield 'arguments', design(body), expected


def format_cases():
    formats = {'l1': SCALAR_VAL, 'l4': VECTOR_VAL, 'b8': VECTOR_VAL, 'y': VECTOR_VAL,
               'i': INT_VAL, 'n': INT_VAL, 't': TIME_VAL, 'r': REAL_VAL, 'e': VECTOR_VAL, 'f': VECTOR_VAL,
               'w1': SCALAR_VAL, 'w4': VECTOR_VAL}
    body = ''.join(f'    $vo_format("top.{name}");\n' for name in formats)
    yield 'object_formats', design(body), [f'format top.{n} {f}' for n, f in formats.items()]


def cases():
    yield from iteration_cases()
    yield from object_cases()
    yield from structure_cases()
    yield from argument_cases()
    yield from format_cases()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, help='write the cases here as JSON')
    args = parser.parse_args()
    rows = [dict(name=n, source=s, expected=e) for n, s, e in cases()]
    if args.output:
        args.output.write_text(json.dumps(rows, indent=1) + '\n')
    print(f'{len(rows)} cases')


if __name__ == '__main__':
    main()
