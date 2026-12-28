#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The matrix of structures, unions and packed arrays of VPI (VPI_SPEC.md,
"Structures, unions and packed arrays"): forms of a type x places of an object
that has it, each read, written and watched part by part.

What an application must find is computed from the parts of the type (IEEE
1800-2023 37.16 to 37.18, 37.22, 37.26). tests/probes/vpi/aggregates.c asks a
design."""
from collections import namedtuple
from pathlib import Path
import struct
import sys
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parent))
from gen_vpi_type_matrix import (  # noqa: E402
    BIT, DYNAMIC, EITHER, INT, LOGIC, NIBBLE, PAIR, QUEUE, RECORD, STATE, array, bits, fields,
    plain, ranges, typedef, wired)

WIDTHS = {'Real': 64, 'ShortReal': 32, 'Int': 32, 'Integer': 32, 'ShortInt': 16, 'LongInt': 64, 'Byte': 8, 'Time': 64,
          'Logic': 1, 'Bit': 1}
MIXED = typedef('mixed_t', fields(
    'struct', ('s', STATE), ('p', bits(PAIR, 1, 0)), ('b', plain('byte')),
    ('m', bits(bits(BIT, 2, 0), 0, 1)), ('f', LOGIC), ('e', EITHER), packed=1))
DEEP = typedef('deep_t', fields(
    'struct', ('in', array(fields('struct', ('c', plain('shortint')), ('p', PAIR)), (1, 0))),
    ('s', plain('string')), ('q', array(array(STATE, (0, 1)), (2, 1))), ('t', plain('time'))))
# What a net of a built-in kind can hold besides a packed type (6.7.1).
LINES = typedef('lines_t', fields('struct', ('c', NIBBLE), ('p', PAIR), ('m', array(EITHER, (1, 2))),
                                  ('v', LOGIC)))
# Unions that are not packed: every member begins at the lowest bit, and what a
# structure or an array in one is made of follows from there (SIR_SPEC.md 4.5).
VIEWS = typedef('views_t', fields(
    'union', ('all', bits(LOGIC, 79, 0)), ('n', INT), ('r', plain('real')),
    ('s', fields('struct', ('a', plain('byte')), ('p', PAIR), ('m', array(NIBBLE, (1, 2))),
                 ('f', plain('shortreal')), ('e', STATE))),
    ('g', array(array(EITHER, (0, 1)), (2, 0)))))
NUMBERS = typedef('numbers_t', fields(
    'union', ('i', plain('longint')), ('b', array(plain('byte'), (0, 7))),
    ('u', fields('union', ('lo', plain('shortint')), ('up', array(BIT, (3, 0)))))))
FORMS = {
    'pair': PAIR,
    'unnamed': fields('struct', ('a', LOGIC), ('b', bits(LOGIC, 4, 1)), packed=1),
    'pairs': typedef('pairs_t', bits(PAIR, 1, 0)),
    'grid': bits(typedef('row_t', bits(PAIR, 2, 0)), 0, 1),
    'cube': bits(bits(PAIR, 0, 1), -1, 0),
    'states': bits(STATE, 1, 0),
    'either': EITHER,
    'eithers': bits(EITHER, 3, 2),
    'mixed': MIXED,
    'soft': typedef('soft_t', fields('union', ('all', bits(LOGIC, 7, 0)), ('low', NIBBLE),
                                     packed=1, soft=1)),
    'tagged': typedef('tag_t', fields('union', ('i', INT), ('p', PAIR), packed=1, tagged=1)),
    'lines': LINES,
    'bundle': array(LINES, (0, 1)),
    'record': RECORD,
    'deep': DEEP,
    'small': fields('struct', ('one', fields('struct', ('only', bits(LOGIC, 0, 3))))),
    'cells': array(PAIR, (2, 1)),
    'table': array(array(bits(EITHER, 0, 1), (1, 0)), (0, 1)),
    'dynamic': array(MIXED, DYNAMIC),
    'queue': array(bits(PAIR, 1, 0), QUEUE),
    'lists': fields('struct', ('d', array(INT, DYNAMIC)), ('q', array(PAIR, QUEUE)),
                    ('n', STATE)),
    'views': VIEWS,
    'numbers': NUMBERS,
    'overlays': array(VIEWS, (0, 1)),
    'holder': typedef('holder_t', fields('struct', ('v', VIEWS), ('n', array(NUMBERS, (1, 0))))),
    'held': array(NUMBERS, DYNAMIC),
}
COUNT = 2  # The elements that a container gets.


def width(t):
    if t.kind == 'Enum':
        return width(t.lines[0][1])
    if t.kind == 'Struct':
        return sum(width(m) for _, m in t.members)
    if t.kind == 'Union':
        tag = (len(t.members) - 1).bit_length() if ' tagged 1' in t.flags else 0
        return max(width(m) for _, m in t.members) + tag
    if t.packed or t.unpacked:
        return (abs(t.range[0] - t.range[1]) + 1) * width(t.element)
    return WIDTHS[t.kind]


def four(t):
    """Whether a value of the type can hold X."""
    if t.kind in ('Struct', 'Union'):
        return any(four(m) for _, m in t.members)
    if t.kind == 'Enum':
        return four(t.lines[0][1])
    return four(t.element) if t.packed else t.kind in ('Logic', 'Integer', 'Time')


def separate(t):
    """A structure or a union without a value of its own."""
    return t.kind in ('Struct', 'Union') and ' packed 0' in t.flags


def overlay(t):
    return t.kind == 'Union' and separate(t)


def container(t):
    return t.unpacked and t.range is None


def indices(r):
    step = 1 if r[0] <= r[1] else -1
    return range(r[0], r[1] + step, step)


class Part:
    """An object of VPI: `root` is the part that has the storage, `low` where
    this one is in it."""

    def __init__(self, t, path, leaf, above=None, role='', root=None, low=0, default=None):
        self.default = default
        self.t, self.path, self.leaf, self.role = t, path, leaf, role
        self.above, self.low, self.parts = above, low, []
        self.kind = t.kind
        # Dimensions of an unpacked array, or a structure whose members are
        # objects that have storage of their own.
        self.whole = t.unpacked or separate(t)
        self.root = root or (None if self.whole and not overlay(t) else self)
        # A part of a union that is not packed.
        self.inside = above is not None and (above.inside or overlay(above.t))
        if self.root is self:
            seed = zlib.crc32(path.split('.', 1)[-1].encode())
            if t.kind in ('Real', 'ShortReal'):
                self.value = seed % 1000 / 8 + 1
            elif t.kind == 'String':
                self.value = f's{seed % 100}'
            else:
                self.value = (seed * 0x9E3779B97F4A7C15 >> 7 | 1) & (1 << width(t)) - 1
        if t.unpacked or t.kind == 'PackedArray':
            size = 0 if t.unpacked and not self.root else width(t.element)
            bounds = t.range or (0, COUNT - 1)
            high = low + size * (len(indices(bounds)) - 1)
            for n, i in enumerate(indices(bounds)):
                self.add(t.element, f'[{i}]', 'word' if t.unpacked else 'element',
                         low + size * n if t.unpacked else high - size * n)
        elif t.kind in ('Struct', 'Union'):
            at = low + (0 if self.whole or t.kind == 'Union' else width(t))
            for (name, m), (label, _) in zip(t.members, t.lines):
                if not self.whole and t.kind == 'Struct':
                    at -= width(m)
                self.add(m, '.' + name, 'member', at, label.partition(' = ')[2])
                if self.whole and t.kind == 'Struct' and self.root:
                    at += width(m)

    def add(self, t, suffix, role, low, default=''):
        leaf = suffix[1:] if role == 'member' else self.leaf + suffix
        self.parts.append(Part(t, self.path + suffix, leaf, self, role, self.root, low, default))

    def each(self):
        yield self
        for part in self.parts:
            yield from part.each()

    def leaves(self):
        return [p for p in self.each() if not p.parts]

    def bits(self):
        return (1 << width(self.t)) - 1 << self.low

    def shown(self, unset):
        if unset:
            # Before anything is assigned (6.8); a two-state member of a
            # four-state whole is converted (7.2.1).
            if self.kind == 'String':
                return ''
            if self.kind in ('Real', 'ShortReal'):
                return '0'
            digits = (width(self.t) + 3) // 4
            return 'x' * digits if four(self.t) else f'{int(self.default or 0):0{digits}x}'
        if self.kind == 'String':
            return self.value
        n = width(self.t)
        if self.kind in ('Real', 'ShortReal'):
            if self.root is not self:
                held = (self.root.value >> self.low & (1 << n) - 1).to_bytes(n // 8, 'little')
                return f'{struct.unpack("<d" if n == 64 else "<f", held)[0]:g}'
            return f'{self.value:g}'
        return f'{self.root.value >> self.low & (1 << n) - 1:0{(n + 3) // 4}x}'

    def invert(self):
        if self.kind in ('Real', 'ShortReal'):
            if self.root is self:
                self.value = -self.value
            else:  # The sign is the highest bit.
                self.root.value ^= 1 << self.low + width(self.t) - 1
        elif self.kind != 'String':
            self.root.value ^= self.bits()

    def parent(self):
        """37.16, detail 31, and 37.17, detail 26: a member is in its
        structure, an element in the largest array around it."""
        above = self.above
        while self.role in ('word', 'element') and above.role == self.role:
            above = above.above
        return above

    def describe(self, net, unset=False, depth=0):
        t = self.t
        name = {'Array': 'Array'}.get(t.kind, t.kind)
        kind = {('Logic', True): 'vpiNet', ('Logic', False): 'vpiReg',
                ('Array', False): 'vpiRegArray', ('Array', True): 'vpiNetArray',
                ('Integer', False): 'vpiIntegerVar'}.get(
                    (name, net), f'vpi{name}{"Net" if net else "Var"}')
        line = f'{"  " * depth}{self.leaf}: {kind} of {t.name or "-"}'
        bounds = ranges(t) if t.packed or t.unpacked else []
        if container(t):
            line += f' size {0 if unset else COUNT}'
        elif t.unpacked:
            size = 1
            for r in bounds:
                size *= len(indices(r))
            line += f' size {size}'
        elif t.kind == 'String':
            line += ' scalar 0 vector 0'
        elif self.whole:
            line += f' size {len(t.members)} scalar 0 vector 0'
        else:
            basis = t.lines[0][1] if t.kind == 'Enum' else t
            scalar = basis.kind in ('Logic', 'Bit') and not basis.packed
            real = t.kind in ('Real', 'ShortReal')
            vector = not scalar and not real
            size = width(t)
            line += f' size {size} scalar {int(scalar)} vector {int(vector)}'
            if t.kind not in ('Struct', 'Union', 'PackedArray') and not scalar and not real:
                bounds = ranges(basis) if basis.packed else [(width(t) - 1, 0)]
        if t.kind in ('Struct', 'Union'):
            line += f' packed {int(not self.whole)}' + ' tagged' * (' tagged 1' in t.flags) + \
                ' soft' * (' soft 1' in t.flags)
        if t.kind == 'PackedArray':
            line += ' packed 1'
        line += {'member': ' member', 'element': ' element'}.get(self.role, '')
        if self.above:
            line += f' in {self.parent().leaf}'
        if container(t):
            bounds = [None if unset else (0, COUNT - 1)]
        if bounds:
            line += ' ' + ''.join('[{}:{}]'.format(*b) if b else '[]' for b in bounds)
        if not self.whole:
            line += f' = {self.shown(unset)}'
        lines = [line]
        for part in [] if container(t) and unset else self.parts:
            lines += part.describe(net, unset, depth + 1)
        return lines

    def assign(self, target):
        """Statements that give each root its value."""
        for part in self.each():
            name = target + part.path[len(self.path):]
            if container(part.t):
                yield f'{name} = new[{COUNT}];' if part.t.array == DYNAMIC else \
                    f"repeat ({COUNT}) {name}.push_back('0);"
            if part.root is not part:
                continue
            if part.kind == 'String':
                yield f'{name} = "{part.value}";'
            elif part.kind in ('Real', 'ShortReal'):
                yield f'{name} = {part.value};'
            else:
                n = width(part.t)
                value = f"{n}'h{part.value:x}"
                if overlay(part.t):
                    # Through the first member, which has all the bits.
                    yield f'{name}.{part.t.members[0][0]} = {value};'
                    continue
                yield f'{name} = ' + (f"{part.t.name}'({value})" if part.t.name else value) + ';'


def packed(t):
    return not t.unpacked and ' packed 0' not in getattr(t, 'flags', '')


def anything(t):
    return True


def named(t):
    """The port and what connects to it must have one type."""
    return packed(t) or t.name


def passed(t):
    return packed(t) or overlay(t)


def fixed(t):
    """What a net of a nettype can hold (6.6.7)."""
    if container(t) or t.kind == 'String':
        return False
    return all(map(fixed, [t.element] if t.unpacked else [m for _, m in t.members]))


def netted(t):
    """What a net of a built-in kind can hold (6.7.1)."""
    if t.kind == 'Array' or separate(t):
        return fixed(t) and all(map(netted, [t.element] if t.unpacked else
                                    [m for _, m in t.members]))
    return wired(t)


# (the source around the object, its path, how the design names it, whether a
# type can be there, net). {d} declares x with the type; {t} is its text.
Place = namedtuple('Place', 'source path target fits net', defaults=(False,))
PLACES = {
    'variable': Place('{d};', 'top.x', 'x', anything),
    'generated': Place('if (1) begin : g {d}; end', 'top.g.x', 'g.x', anything),
    'block': Place('initial begin : b static {d}; end', 'top.b.x', 'b.x', anything),
    'child': Place('child u();', 'top.u.x', 'u.x', anything),
    'port': Place('{t} v; child u(v);', 'top.u.x', 'u.x', named),
    'element': Place('{t} x [2:1];', 'top.x', 'x', lambda t: not t.unpacked),
    'field': Place('struct {{ int head; {d}; bit tail; }} x;', 'top.x', 'x', anything),
    'net': Place('{v}; wire {d}; assign x = v;', 'top.x', 'v',
                 lambda t: netted(t) and (t.unpacked or named(t)), True),
    'input': Place('{v}; child u(v);', 'top.u.x', 'v',
                   lambda t: netted(t) and (t.unpacked or named(t)), True),
    # Two nets that a port makes one, and each is found in its own scope.
    'before': Place('{v}; wire {d}; assign x = v; child u(x);', 'top.x', 'v',
                    lambda t: netted(t) and (t.unpacked or named(t)), True),
    'behind': Place('{v}; wire {w}; assign w = v; child u(w);', 'top.u.x', 'v',
                    lambda t: netted(t) and (t.unpacked or named(t)), True),
    'nettype': Place('nettype {t} net_t; {v}; net_t x; assign x = v;', 'top.x', 'v',
                     lambda t: fixed(t) and not t.unpacked and named(t), True),
    'object': Place('{d};', 'top.x', 'x', anything),
    'argument': Place('', 'x', 'x', passed),
}


def cases():
    for form, t in FORMS.items():
        for place, row in PLACES.items():
            if row.fits(t):
                yield f'{form}_{place}', *case(t, place, row)


def case(t, place, row):
    typedefs = list(dict.fromkeys(t.typedefs))
    words = t.base + (t.dims and ' ' + t.dims)
    declared = t.declare('x')
    if place == 'element':
        t = array(t, (2, 1))
    elif place == 'field':
        t = fields('struct', ('head', INT), ('x', t), ('tail', BIT))
    tree = Part(t, row.path, 'x')
    head = list(typedefs)
    if place in ('child', 'port', 'input', 'before', 'behind'):
        ports = {'child': '', 'port': f'output var {declared}',
                 'before': f'input {t.declare("y")}'}.get(place, f'input {declared}')
        inside = f'{declared};' if place == 'child' else ''
        head.append(f'module child({ports}); {inside} endmodule')
    body = [row.source.format(d=declared, t=words, v=t.declare('v'), w=t.declare('w'))]
    asked = 'x' if place in ('argument', 'object') else f'"{row.path}"'
    steps = [*tree.assign(row.target)]
    expected = []

    def ask(task, unset=False):
        steps.append(f'{task}({asked});')
        if task == '$walk':
            expected.extend(tree.describe(row.net, unset))

    if place in ('variable', 'element', 'field'):
        steps.clear()
        ask('$walk', True)
        # A member is in its structure, not in the scope (37.26).
        steps.append('$variables;')
        expected.append('variables: x')
        steps += tree.assign(row.target)
    steps.append('#1;') if place != 'argument' else None
    ask('$walk')
    if place == 'argument':
        # The parts of an argument are those of the variable of this call.
        ask('$invert')
        inverted(tree)
        ask('$walk')
        source = [*head, 'module top;', f'task automatic f({declared});', *steps, 'endtask',
                  f'{words} v; initial f(v);', 'endmodule', '']
        return '\n'.join(source), expected
    if any(container(p.t) for p in tree.each()):
        # Elements of a container take no value and no callback yet.
        source = [*head, 'module top;', *body, 'initial begin', *steps, 'end', 'endmodule', '']
        return '\n'.join(source), expected
    if not row.net:
        ask('$invert')
        inverted(tree)
        steps.append('#1;')
        ask('$walk')
    # Who hears that the last part changes: those with a bit of it.
    ask('$watch')
    last = tree.leaves()[-1]
    last.invert()
    steps += [*Part.assign(last.root, row.target + last.root.path[len(row.path):]), '#1 $counts;']
    heard = [p.path for p in tree.each()
             if not p.whole and p.root is last.root and (p is last or p.bits() & last.bits())]
    expected.append('changed:' + ''.join(f' {p}' for p in heard))
    source = [*head, 'module top;', *body, 'initial begin', *steps, 'end', 'endmodule', '']
    return '\n'.join(source), expected


def inverted(part):
    if not part.parts:
        part.invert()
    for one in part.parts[:1] if part.kind == 'Union' else part.parts:
        inverted(one)


if __name__ == '__main__':
    for name, design, answer in cases():
        print(f'// {name}\n{design}' + ''.join(f'//   {line}\n' for line in answer))
