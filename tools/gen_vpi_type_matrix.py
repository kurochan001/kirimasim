#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The matrix of types of VPI (VPI_SPEC.md, "Types"): forms of a type x
places of an object that has it, and parameters x ways to give them values.

A form is built from its parts, and what an application must find is computed
from the parts (IEEE 1800-2023 37.25, 37.26, 37.28). tests/probes/vpi/types.c
asks a design."""
from collections import namedtuple


class Type:
    """`base` with packed dimensions, a name of an object, and `after`."""

    def __init__(self, kind, base, dims='', after='', **parts):
        self.kind, self.base, self.dims, self.after = kind, base, dims, after
        self.name = self.alias = self.element = self.index = self.range = None
        self.packed = self.unpacked = False
        self.members = []
        self.lines, self.typedefs = [], []
        for name, value in parts.items():
            setattr(self, name, value)

    def declare(self, name):
        return f'{self.base}{self.dims and " " + self.dims} {name}{self.after}'


VPI = {'int': 'Int', 'shortint': 'ShortInt', 'longint': 'LongInt', 'byte': 'Byte',
       'integer': 'Integer', 'time': 'Time', 'real': 'Real', 'shortreal': 'ShortReal',
       'string': 'String', 'logic': 'Logic', 'bit': 'Bit', 'reg': 'Logic', 'event': 'Event',
       'chandle': 'Chandle'}


def plain(word):
    return Type(VPI[word], word, integral=word not in ('real', 'shortreal', 'string', 'event',
                                                       'chandle'))


def typedef(name, inner):
    made = Type(inner.kind, name)
    for part in ('element', 'index', 'range', 'packed', 'unpacked', 'lines', 'integral', 'array',
                 'flags', 'members'):
        if hasattr(inner, part):
            setattr(made, part, getattr(inner, part))
    made.name = name
    # What the typedef describes itself has no name to be an alias of.
    made.alias = inner if inner.name or inner.base in VPI and not inner.packed and \
        not inner.unpacked else None
    made.typedefs = [*inner.typedefs, f'typedef {inner.declare(name)};']
    return made


def bits(inner, left, right):
    """A packed dimension to the left of the others."""
    kind = inner.kind if inner.kind in ('Logic', 'Bit') else 'PackedArray'
    return Type(kind, inner.base, f'[{left}:{right}]{inner.dims}', packed=True, element=inner,
                range=(left, right), typedefs=inner.typedefs, integral=True)


STATIC, DYNAMIC, QUEUE, ASSOCIATIVE = 'Static', 'Dynamic', 'Queue', 'Assoc'


def array(inner, dimension, index=None):
    """An unpacked dimension to the left of the others."""
    if isinstance(dimension, tuple):
        text, sort, bounds = f'[{dimension[0]}:{dimension[1]}]', STATIC, dimension
    else:
        text, sort, bounds = {DYNAMIC: '[]', QUEUE: '[$]',
                              ASSOCIATIVE: f'[{index and index.base}]'}[dimension], dimension, None
    return Type('Array', inner.base, inner.dims, ' ' + text + inner.after.lstrip(), unpacked=True,
                element=inner, range=bounds, array=sort, index=index,
                typedefs=[*inner.typedefs, *(index.typedefs if index else [])], integral=False)


def enum(base, **values):
    listed = ', '.join(f'{name} = {value}' for name, value in values.items())
    made = Type('Enum', f'enum {base.base}{base.dims and " " + base.dims} {{{listed}}}',
                typedefs=base.typedefs, integral=True)
    made.lines = [('base ', base), *(f'{name} = {value}' for name, value in values.items())]
    return made


def fields(word, *members, packed=0, tagged=0, soft=0):
    """members: (name, type) or (name, type, default)."""
    flags = 'tagged ' * tagged + 'soft ' * soft + 'packed ' * (packed and not soft)
    body = ' '.join(t.declare(name) + ''.join(f' = {v}' for v in value) + ';'
                    for name, t, *value in members)
    made = Type('Struct' if word == 'struct' else 'Union', f'{word} {flags}{{{body}}}',
                typedefs=[d for _, t, *_ in members for d in t.typedefs], integral=bool(packed))
    made.flags = f' packed {packed} tagged {tagged} soft {soft}'
    made.members = [(name, t) for name, t, *_ in members]
    made.lines = [(f'member {name}{"".join(f" = {v}" for v in value)} ', t)
                  for name, t, *value in members]
    return made


def ranges(t):
    """The dimensions of an array, those of its typedefs included."""
    found = []
    side = 'packed' if t.packed else 'unpacked'
    while t is not None and getattr(t, side):
        found.append(t.range)
        t = t.element
    return found


def bounds(r, size=True):
    if r is None:
        return '[]/0' if size else '[]'
    return f'[{r[0]}:{r[1]}]' + (f'/{abs(r[0] - r[1]) + 1}' if size else '')


def describe(t, label, depth=0):
    line = '  ' * depth + label
    if t is None:
        return [line + 'none']
    line += f'vpi{t.kind}Typespec {t.name or "-"}'
    if t.alias is not None:
        line += f' of vpi{t.alias.kind}Typespec {t.alias.name or "-"}'
    vector = t.kind in ('Logic', 'Bit', 'PackedArray')
    if vector:
        line += f' vector {int(t.packed)}'
    if vector or t.kind == 'Array':
        found = ranges(t)
        if found:
            line += ' ranges ' + ''.join(map(bounds, found))
        line += ' outer ' + bounds(found[0] if found else None, False)
    if t.kind == 'Array':
        line += f' vpi{t.array}Array'
    line += getattr(t, 'flags', '')
    lines = [line]
    if t.packed or t.unpacked:
        lines += describe(t.element, 'element ', depth + 1)
    if t.kind == 'Array' and t.array == ASSOCIATIVE:
        lines += describe(t.index, 'index ', depth + 1)
    for part in t.lines:
        if isinstance(part, str):
            lines.append('  ' * (depth + 1) + part)
        else:
            lines += describe(part[1], part[0], depth + 1)
    return lines


LOGIC, BIT, INT = plain('logic'), plain('bit'), plain('int')
NIBBLE = typedef('nib_t', bits(LOGIC, 3, 0))
STATE = typedef('state_t', enum(bits(LOGIC, 1, 0), IDLE=0, RUN=2))
PAIR = typedef('pair_t', fields('struct', ('hi', NIBBLE), ('lo', bits(BIT, 0, 2)), packed=1))
EITHER = typedef('either_t', fields('union', ('all', bits(LOGIC, 6, 0)), ('two', PAIR), packed=1))
RECORD = typedef('record_t', fields('struct', ('n', INT, 5), ('p', PAIR),
                                    ('m', array(NIBBLE, (0, 1))),
                                    ('in', fields('struct', ('r', plain('real'))))))
FORMS = {
    **{word: plain(word) for word in VPI if word != 'chandle'},
    'vector': bits(LOGIC, 7, 0),
    'one': bits(BIT, 0, 0),
    'ascending': bits(BIT, 2, 5),
    'dimensions': bits(bits(LOGIC, 3, 0), 1, 2),
    'named': NIBBLE,
    'again': typedef('again_t', NIBBLE),
    'other': typedef('other_t', plain('time')),
    'array_of_named': bits(bits(NIBBLE, 2, 1), 0, 3),
    'enumeration': STATE,
    'unnamed_enum': enum(plain('byte'), A=1, B=3),
    'states': bits(STATE, 1, 0),
    'pair': PAIR,
    'pairs': typedef('pairs_t', bits(PAIR, 1, 0)),
    'grid': bits(typedef('row_t', bits(PAIR, 2, 0)), 0, 1),
    'either': EITHER,
    'eithers': bits(EITHER, 3, 2),
    'record': RECORD,
    'unnamed_struct': fields('struct', ('a', INT), ('b', plain('string'))),
    'tagged': typedef('tag_t', fields('union', ('i', INT), ('p', PAIR), packed=1, tagged=1)),
    'words': array(bits(LOGIC, 7, 0), (0, 3)),
    'matrix': array(array(INT, (2, 1)), (0, 1)),
    'names': array(typedef('line_t', array(NIBBLE, (0, 2))), (4, 1)),
    'records': array(RECORD, (1, 2)),
    'dynamic': array(INT, DYNAMIC),
    'queue': array(NIBBLE, QUEUE),
    'table': array(bits(LOGIC, 7, 0), ASSOCIATIVE, plain('string')),
    'keyed': array(INT, ASSOCIATIVE, NIBBLE),
    'rows': array(array(INT, DYNAMIC), (0, 1)),
    'events': array(plain('event'), (1, 0)),
}

# (the source, what to ask, whether a type can be there). {d} declares x with
# the type, {t} is its text and {e} an element's.
Place = namedtuple('Place', 'source asked fits')
def whole(t):
    """An unpacked structure as a whole is not one object of VPI yet."""
    while t.unpacked:
        t = t.element
    return t.integral or t.kind != 'Struct'


def value(t):
    return not t.unpacked


def shared(t):
    """An enumeration without a name is another type in each declaration."""
    return t.integral and not t.base.startswith('enum')


def wired(t):
    return shared(t) and t.kind in ('Logic', 'PackedArray', 'Struct', 'Union', 'Time') and \
        t.base != 'reg'


def constant(t):
    return shared(t) or t.kind in ('Real', 'ShortReal', 'String')


def stored(t):
    return value(t) and whole(t)


PLACES = {
    'variable': Place('{d};', 'x', whole),
    'generated': Place('if (1) begin : g {d}; end', 'g.x', whole),
    'net': Place('wire {d};', 'x', wired),
    'port': Place('{d}; child u(x);', 'port u.x', shared),
    'argument': Place('task automatic f(input {d}); endtask', 'io f.x', value),
    'inout': Place('task automatic f(inout {d}); endtask', 'io f.x', value),
    'result': Place('function automatic {t} f(); endfunction', 'result f', value),
    'parameter': Place('parameter {d} = {z};', 'x', constant),
    'element': Place('{t} x [0:1];', 'x[1]', stored),
}


def cases():
    for form, t in FORMS.items():
        for place, row in PLACES.items():
            if not row.fits(t):
                continue
            typedefs = list(dict.fromkeys(t.typedefs))
            head = '' if place != 'port' else \
                f'module child(input var {t.declare("x")}); endmodule\n'
            zero = '""' if t.kind == 'String' else f"{t.base}'(0)" if t.name else '0'
            words = t.base + (t.dims and ' ' + t.dims)
            body = row.source.format(d=t.declare('x'), t=words, z=zero)
            source = '\n'.join([*(typedefs if head else ()), head + 'module top;',
                                *(typedefs if not head else ()), body,
                                f'initial #1 begin $typeof("{row.asked}"); $typedefs; end',
                                'endmodule', ''])
            expected = describe(t, row.asked + ': ')
            expected.append('typedefs:' + ''.join(f' {named(d)}' for d in typedefs) * (not head))
            yield f'{form}_{place}', source, expected
    yield from parameters()


def named(declaration):
    """The name that a typedef declares."""
    text = declaration.rstrip(';')
    while text.endswith(']'):
        text = text[:text.rindex('[')].rstrip()
    return text.split()[-1].split('}')[-1]


def parameters():
    """A module whose parameters are given values in each way."""
    ports = ('parameter int W = 4, parameter bit [3:0] B = 4\'d5, parameter U = 2 + 3, '
             'parameter type T = logic [3:0], localparam L = 9')
    child = f'module child #({ports}); localparam int M = W + 1; T x; endmodule\n'
    ways = {
        'defaults': ('child u();', {}, None, {}),
        'names': ('child #(.W(9), .T(byte)) u();', {'W': '9', 'T': 'Byte'}, 1, {}),
        'order': ('child #(9, 7) u();', {'W': '9', 'B': '7'}, 0, {}),
        'empty': ('child #(.W(), .U(8)) u();', {'U': '8'}, 1, {}),
        'defparam': ('child u(); defparam u.W = 33;', {}, None, {'W': '33'}),
        'both': ('child #(.B(1)) u(); defparam u.W = 6;', {'B': '1'}, 1, {'W': '6'}),
    }
    for name, (text, given, by_name, later) in ways.items():
        values = {'W': 4, 'B': 5, 'U': 5, 'L': 9}
        # A parameter without a type has that of its value, here a signed
        # vector of 32 bits (6.20.2), and no range of its own.
        for source in (given, later):
            values.update({k: int(v) for k, v in source.items() if k != 'T'})
        lines = []
        for one, kind, bound, default in (('W', 'Int', '[]', '4'), ('B', 'Bit', '[3:0]', "4'd5"),
                                          ('U', 'Logic', '[]', '2 + 3')):
            lines.append(f'u.{one} vpiParameter local 0 type vpi{kind}Typespec value '
                         f'{values[one]} bounds {bound} default {default}')
        lines.append(f'u.T vpiTypeParameter local 0 type vpi{given.get("T", "Logic")}Typespec '
                     'default vpiLogicTypespec')
        lines.append('u.L vpiParameter local 1 type vpiLogicTypespec value 9 bounds [] default 9')
        lines.append(f'u.M vpiParameter local 1 type vpiIntTypespec value {values["W"] + 1} '
                     'bounds [] default W + 1')
        for one, value in given.items():
            shown = f'vpi{value}Typespec' if one == 'T' else value
            lines.append(f'u assigns {one} by name {by_name} value {shown}')
        for one, value in later.items():
            lines.append(f'defparam {one} value {value}')
        yield f'parameters_{name}', child + f'module top;\n{text}\ninitial #1 $params("u");\n' \
            'endmodule\n', lines


if __name__ == '__main__':
    for case, design, answer in cases():
        print(f'// {case}\n{design}' + ''.join(f'//   {line}\n' for line in answer))
