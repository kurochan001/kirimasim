#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The matrix of the elements of dynamic arrays, queues and associative arrays
in VPI (VPI_SPEC.md, "Elements of containers"; IEEE 1800-2023 37.17, 37.19,
37.22, 38.34, 38.36): container x type of the element x place of the variable x
way to its handle, for reading, writing and callbacks.

The design prints what it has itself ("sv"), the application what VPI gives
("vpi"), and `arrange` compares the two reports. What callbacks hear of is
worked out here, by the same operations on lists of Python.
tests/probes/vpi/containers.c is the application."""
import itertools
import random
import re

NOW, INERTIAL, TRANSPORT, FORCE = 1, 2, 3, 5
CHANGE, SIZE = 1, 605  # cbValueChange, cbSizeChange

TYPES = '''typedef enum logic [1:0] {RED, GREEN, BLUE} color;
typedef struct packed {logic [2:0] h; bit signed [1:0][1:0] m; logic l;} parts;
typedef struct {int a; logic [3:0] b; string s; bit [2:0] f [1:2];} record;
typedef struct {real r; int n;} measure;
typedef struct {parts p; struct {byte c; color d;} in; logic [70:0] w;} deep;
typedef struct {int n; int l[$]; string t[string];} holder;
typedef struct {int n; struct {byte c; string s;} r[$]; bit [3:0] w[string];} nest;
typedef union tagged {logic [4:0] a; void v; struct {byte c; shortint d;} s;} choice;
'''


def bits(rng, width, states='01xz'):
    return ''.join(rng.choice(states) for _ in range(width))


def vector(width, states='01xz'):
    return lambda rng: (f"{width}'b{bits(rng, width, states)}", None)


def words(rng):
    return '"' + ''.join(rng.choice('abc xyz') for _ in range(rng.randrange(6))) + '"', None


def real(rng):
    return f'{rng.randrange(-4000, 4000) / 8}', None


def packed(rng):
    return f"8'b{bits(rng, 8)}", None


def record(rng):
    v = [vector(32, '01')(rng), vector(4)(rng), words(rng)]
    row = [vector(3, '01')(rng)[0] for _ in range(2)]
    return (f"'{{a: {v[0][0]}, b: {v[1][0]}, s: {v[2][0]}, f: '{{{', '.join(row)}}}}}", None)


def measure(rng):
    return f"'{{r: {real(rng)[0]}, n: {rng.randrange(99)}}}", None


def deep(rng):
    return (f"'{{p: 8'b{bits(rng, 8)}, in: '{{c: 8'b{bits(rng, 8, '01')}, d: "
            f"{rng.choice(['RED', 'GREEN', 'BLUE'])}}}, w: 71'b{bits(rng, 71)}}}", None)


def holder(rng):
    keys = rng.sample(['a', 'b c', 'd]"'], rng.randrange(1, 3))
    held = [vector(32, '01')(rng)[0] for _ in range(rng.randrange(1, 3))]
    return (f"'{{n: {vector(32, '01')(rng)[0]}, l: '{{{', '.join(held)}}}, t: '{{"
            + ', '.join(f'{quoted(k)}: {words(rng)[0]}' for k in keys) + '}}',
            ['.n', *(f'.l[{i}]' for i in range(len(held))),
             *(f'.t[{quoted(k)}]' for k in sorted(keys))])


def nest(rng):
    rows = [(vector(8, '01')(rng)[0], words(rng)[0]) for _ in range(rng.randrange(1, 3))]
    return (f"'{{n: {vector(32, '01')(rng)[0]}, r: '{{"
            + ', '.join(f"'{{{c}, {s}}}" for c, s in rows) + f"}}, w: '{{\"k\": 4'd5}}}}",
            ['.n', *(f'.r[{i}]{part}' for i in range(len(rows)) for part in ('.c', '.s')),
             '.w["k"]'])


def choice(rng):
    # The design reads only the member that the tag names (11.9).
    return rng.choice([(f"tagged a 5'b{bits(rng, 5)}", ['.a']),
                       (f"tagged s '{{8'd{rng.randrange(128)}, 16'd{rng.randrange(999)}}}",
                        ['.s.c', '.s.d'])])


def row(rng):
    return "'{" + ', '.join(vector(5)(rng)[0] for _ in range(3)) + '}', None


def table(rng):
    pair = lambda: "'{" + ', '.join(vector(5)(rng)[0] for _ in range(2)) + '}'
    return f"'{{{pair()}, {pair()}, {pair()}}}", None


# element: its type, the dimension after those of the container, a value, and
# the parts that hold one, with what each holds: bits of four states or, after
# a minus, of two, an enumeration, a real or a string.
ELEMENTS = {
    'bit': ('bit', '', vector(1, '01'), {'': -1}),
    'vector': ('logic [6:0]', '', vector(7), {'': 7}),
    'signed': ('logic signed [2:9]', '', vector(8), {'': 8}),
    'int': ('int', '', vector(32, '01'), {'': -32}),
    'wide': ('logic [129:0]', '', vector(130), {'': 130}),
    'enum': ('color', '', lambda rng: (rng.choice(['RED', 'GREEN', 'BLUE']), None),
             {'': 'color'}),
    'real': ('real', '', real, {'': 'real'}),
    'shortreal': ('shortreal', '', real, {'': 'real'}),
    'string': ('string', '', words, {'': 'string'}),
    'packed': ('parts', '', packed, {'': 8, '.h': 3, '.m': -4, '.l': 1}),
    'matrix': ('logic [1:0][3:0]', '', packed, {'': 8}),
    'row': ('logic [4:0]', '[2:0]', row, {f'[{i}]': 5 for i in (2, 1, 0)}),
    'table': ('logic [4:0]', '[2:0][1:2]', table,
              {f'[{i}][{j}]': 5 for i in (2, 1, 0) for j in (1, 2)}),
    'record': ('record', '', record,
               {'.a': -32, '.b': 4, '.s': 'string', '.f[1]': -3, '.f[2]': -3}),
    'measure': ('measure', '', measure, {'.r': 'real', '.n': -32}),
    'deep': ('deep', '', deep, {'.p': 8, '.p.h': 3, '.p.m': -4, '.p.l': 1, '.in.c': -8,
                                '.in.d': 'color', '.w': 71}),
    'holder': ('holder', '', holder, {'.n': -32, '.l': -32, '.t': 'string'}),
    'nest': ('nest', '', nest, {'.n': -32, '.r[0].c': -8, '.r[1].c': -8, '.r[0].s': 'string',
                                '.r[1].s': 'string', '.w': -4}),
    'choice': ('choice', '', choice, {'.a': 5, '.s.c': -8, '.s.d': -16})}


def form(kind):
    return {'real': '%.3f', 'string': '%s'}.get(kind, '%b')


def written(kind, rng):
    """A value for a part: as $put has it, and as the source has it."""
    if kind == 'real':
        value = real(rng)[0]
        return quoted(value), value
    if kind == 'string':
        return (words(rng)[0],) * 2
    if kind == 'color':
        value = bits(rng, 2, '01')
        return f'"{value}"', f"color'(2'b{value})"
    value = bits(rng, abs(kind))
    return f'"{value}"', f"{abs(kind)}'b{value}"


def places(rng):
    return [str(i) for i in range(rng.randrange(1, 4))]


def quoted(text):
    """The string literal of a text, as a name in VPI has it too."""
    return '"' + text.replace('\\', '\\\\').replace('"', '\\"') + '"'


def some(keys):
    """Entries of an associative array, by indices that are listed in its order."""
    return lambda rng: sorted(rng.sample(keys, 2), key=keys.index)


# container: its dimension, and the indices of the elements that a value has.
CONTAINERS = {
    'queue': ('[$]', places), 'bounded': ('[$:7]', places), 'dynamic': ('[]', places),
    'int': ('[int]', some(['-2147483648', '-5', '0', '7', '2147483647'])),
    'byte': ('[byte unsigned]', some(['0', '9', '200', '255'])),
    'small': ('[logic signed [4:0]]', some(['-16', '-3', '2', '15'])),
    'big': ('[bit [70:0]]', some([f"71'h{k:x}" for k in (0, 0x1f, 1 << 64, (1 << 70) + 5)])),
    'string': ('[string]', some([quoted(k) for k in ('', 'a b', 'k"]', 'top.x[1]', 'z\\')]))}
# Two and three in each other.
NESTED = [('queue', 'queue'), ('dynamic', 'string'), ('string', 'bounded'), ('int', 'small'),
          ('queue', 'dynamic', 'byte')]


class Value:
    """A value for a variable of some containers: as the source has it, and
    the parts that hold something, with what each holds."""
    def __init__(self, levels, element, rng):
        self.parts = []
        self.text = self.make(levels, element, rng, '')

    def make(self, levels, element, rng, at):
        if not levels:
            literal, own = ELEMENTS[element][2](rng)
            kinds = ELEMENTS[element][3]
            for part in own or kinds:
                self.parts.append((at + part, kinds.get(part) or kinds[part.split('[')[0]]))
            return literal
        keys = CONTAINERS[levels[0]][1](rng)
        keyed = CONTAINERS[levels[0]][0] not in ('[$]', '[$:7]', '[]')
        items = [(k, self.make(levels[1:], element, rng, f'{at}[{k}]')) for k in keys]
        return "'{" + ', '.join(f'{k}: {v}' if keyed else v for k, v in items) + '}'


def declare(name, levels, element):
    kind, after, _, _ = ELEMENTS[element]
    return f'{kind} {name}{"".join(CONTAINERS[c][0] for c in levels)}{after};'


def report(name, parts, said='sv', called=None):
    """The design prints each part of a variable."""
    return [f'$display({quoted(f"{said} {called or name}{part}")}, " {form(kind)}", {name}{part});'
            for part, kind in parts]


def combinations():
    for container, element in itertools.product(CONTAINERS, ELEMENTS):
        yield (container,), element
    for levels, element in itertools.product(NESTED, ('vector', 'string', 'record')):
        yield levels, element


def read():
    """Every element and member, as an iteration, the names and the indices
    find them, and as arguments."""
    for levels, element in combinations():
        rng = random.Random(f'{levels} {element}')
        first, second = Value(levels, element, rng), Value(levels, element, rng)
        # What the other members of a tagged union hold is not for the design.
        walks = element != 'choice'
        # An application's task takes no shortreal argument.
        arguments = [line for part, kind in second.parts if element != 'shortreal' for line in
                     (f'$is(v{part}, {quoted("top.v" + part)});',
                      f'$display({quoted("sv top.v" + part)}, " {form(kind)} 1 1", v{part});')]
        yield (f'read_{"_".join(levels)}_{element}', '\n'.join([
            TYPES, 'module top;', declare('v', levels, element), 'initial begin', '$walk(v);',
            f'v = {first.text};',
            *(['#1 $walk(v);', *report('v', first.parts, called='top.v')] * walks),
            f'v = {second.text};',
            *(['$walk("top.v");', *report('v', second.parts, called='top.v')] * walks),
            *arguments, 'end', 'endmodule', '']),
            [f'same {(len(first.parts) + len(second.parts)) * walks + len(arguments) // 2}'])


def ways(part):
    """The ways to the handle of a part. An index that is no PLI_INT32 has
    only its name."""
    found = ['argument', 'name']
    indices = re.findall(r'\[(-?\d+)\]', part)
    if ''.join(f'[{i}]' for i in indices) == part:
        found.append('index')
    return found


def put(way, name, called, part, value, mode, delay=''):
    at = {'argument': name + part, 'name': quoted(called + part),
          'index': ', '.join([quoted(called), *re.findall(r'\[(-?\d+)\]', part)])}[way]
    return f'$put({at}, {value}, {mode}{delay});'


# place: what declares v and s, and the names of both for the source and v's
# for VPI.
PLACES = {
    'module': ('module top;\n{v}\n{s}', '{0}', 'top.v'),
    'package': ('package p;\n{types}{v}\n{s}\nendpackage\nmodule top; import p::*;', 'p::{0}',
                'p::v'),
    'object': ('class box;\n{v}\n{s}\nendclass\nmodule top; box o = new;', 'o.{0}', 'top.o.v'),
    'static': ('class box;\nstatic {v}\nstatic {s}\nendclass\nmodule top;', 'box::{0}',
               '$unit::box::v'),
    'member': ('module top; struct {{\n{v}\n{s}\n}} r;', 'r.{0}', 'top.r.v'),
    'element': ('module top; struct {{\n{v}\n{s}\n}} r[2];', 'r[1].{0}', 'top.r[1].v'),
    'array': ('module top;\n{v}\n{s}', '{0}[1]', 'top.v[1]')}


def write():
    """Every part, by each way to it, at once and later, as a statement
    writes that of another variable."""
    rows = [('module', levels, element) for levels, element in combinations()]
    rows += [(place, levels, element) for place in PLACES if place != 'module'
             for levels in (('queue',), ('dynamic',), ('string',), ('queue', 'queue'))
             for element in ('vector', 'string', 'packed', 'record')
             # Properties that are unpacked structures are no objects yet.
             if element != 'record' or place not in ('object', 'static')]
    rows += [(place, ('queue',), 'nest') for place in ('member', 'element', 'array')]
    for place, levels, element in rows:
        rng = random.Random(f'write {place} {levels} {element}')
        head, name, called = PLACES[place]
        v, s = name.format('v'), name.format('s')
        value = Value(levels, element, rng)
        lines = [f'{v} = {value.text};', f'{s} = {value.text};']
        pairs = 0
        for part, kind in value.parts:
            # An application's task takes no shortreal argument.
            for way in ways(part)[element == 'shortreal':]:
                for mode, delay in ((NOW, 0), (INERTIAL, 1), (TRANSPORT, 1)):
                    # Nothing delays a write to a property of an object.
                    if delay and (place == 'object' or way == 'index'):
                        continue
                    given, literal = written(kind, rng)
                    lines.append(put(way, v, called, part, given, mode, f', {delay}' * delay))
                    if delay:
                        one = [(part, kind)]
                        lines += [*report(v, one, 'vpi', 'v'), *report(s, one, 'sv', 'v'), '#1 #0;']
                        pairs += 1
                    lines.append(f'{s}{part} = {literal};')
                    lines.append('show;')
                    pairs += len(value.parts)
        yield (f'write_{place}_{"_".join(levels)}_{element}', '\n'.join([
            TYPES * (place != 'package') + head.format(
                types=TYPES, v=declare('v' + '[2]' * (place == 'array'), levels, element),
                s=declare('s' + '[2]' * (place == 'array'), levels, element)),
            'task show;', *report(v, value.parts, 'vpi', 'v'), *report(s, value.parts, 'sv', 'v'),
            'endtask', 'initial begin', *lines, 'end', 'endmodule', '']), [f'same {pairs}'])


def two(string):
    """What a part of two states makes of four."""
    return string.replace('x', '0').replace('z', '0')


class Leaf:
    """An element that callbacks watch: a value of each part, by the name of
    the part, and how the source spells a value for the whole or a part."""
    PARTS = {'vector': {'': 7}, 'packed': {'': 8, '.h': 3, '.m': -4, '.l': 1},
             'record': {'.a': -32, '.b': 4, '.f[1]': -3, '.f[2]': -3}}
    AT = {'.h': (0, 3), '.m': (3, 7), '.l': (7, 8)}  # Bits of the packed structure.

    def __init__(self, element, held):
        self.element, self.held = element, held

    @classmethod
    def fresh(cls, element):
        """An element that nothing was written to."""
        parts = cls.PARTS[element]
        if element != 'record':
            return cls(element, {'': 'x' * parts['']})
        return cls(element, {p: ('0' if width < 0 else 'x') * abs(width)
                             for p, width in parts.items()})

    @classmethod
    def drawn(cls, element, rng):
        if element != 'record':
            return cls(element, {'': bits(rng, cls.PARTS[element][''])})
        return cls(element, {p: bits(rng, abs(width), '01' if width < 0 else '01xz')
                             for p, width in cls.PARTS[element].items()})

    def spelled(self):
        if self.element != 'record':
            return f"{len(self.held[''])}'b{self.held['']}"
        a, b, first, second = (f"{len(v)}'b{v}" for v in self.held.values())
        return f"'{{a: {a}, b: {b}, s: \"s\", f: '{{{first}, {second}}}}}"

    def get(self, part):
        if part in self.held:
            return self.held[part]
        low, high = self.AT[part]
        value = self.held[''][low:high]
        return two(value) if part == '.m' else value

    def set(self, part, value):
        if self.PARTS[self.element][part] < 0:
            value = two(value)
        if part in self.held:
            self.held[part] = value
        else:
            low, high = self.AT[part]
            whole = self.held['']
            self.held[''] = whole[:low] + value + whole[high:]


def copied(value):
    if isinstance(value, Leaf):
        return Leaf(value.element, dict(value.held))
    if isinstance(value, list):
        return [copied(v) for v in value]
    return {k: copied(v) for k, v in value.items()}


class Watched:
    """A variable of some containers, what the callbacks on it were told last,
    and the statements that change it."""
    KEYS = {'string': ['"a"', '"b c"', '"d"'], 'int': ['-5', '0', '9']}

    def __init__(self, levels, element, rng, name, called):
        self.levels, self.element, self.rng = levels, element, rng
        self.name, self.called = name, called
        self.value = self.drawn(0, 3)
        self.told, self.lines, self.now = {}, [], 0

    def drawn(self, level, count=None):
        if level == len(self.levels):
            return Leaf.drawn(self.element, self.rng)
        count = self.rng.randrange(1, 4) if count is None else count
        inner = [self.drawn(level + 1, count if count == 3 else None) for _ in range(count)]
        keys = self.KEYS.get(self.levels[level])
        if keys is None:
            return inner
        return dict(zip(sorted(self.rng.sample(keys, count), key=keys.index), inner))

    def blank(self, level):
        """What an element is before anything is written to it."""
        if level == len(self.levels):
            return Leaf.fresh(self.element)
        return {} if self.levels[level] in self.KEYS else []

    def spelled(self, value):
        if isinstance(value, Leaf):
            return value.spelled()
        items = [f'{k}: {self.spelled(v)}' for k, v in value.items()] if isinstance(value, dict) \
            else [self.spelled(v) for v in value]
        return "'{" + ', '.join(items) + '}'

    def at(self, path):
        """What is at some indices now, or None."""
        found = self.value
        for index in path:
            if isinstance(found, dict):
                found = found.get(index)
            else:
                found = found[index] if index < len(found) else None
            if found is None:
                return None
        return found

    def paths(self, level):
        """The indices of all that is at a level now."""
        found = [()]
        for _ in range(level):
            found = [(*p, k) for p in found for held in [self.at(p)]
                     for k in (held if isinstance(held, dict) else range(len(held)))]
        return found

    def seen(self, path, part):
        """What a callback compares: a value, a size, or None if it is gone."""
        held = self.at(path)
        if held is None:
            return None
        return len(held) if part is None else held.get(part)

    def watch(self, path, part, way):
        spelled = ''.join(f'[{i}]' for i in path) + (part or '')
        label = 'v' + spelled.replace('"', "'")
        self.told[label] = (path, part, self.seen(path, part))
        at = f'{self.name}{spelled}' if way else quoted(self.called + spelled)
        return f'$watch({at}, "{label}", {SIZE if part is None else CHANGE});'

    def tell(self):
        for label, (path, part, last) in self.told.items():
            value = self.seen(path, part)
            if value is None or value == last:
                continue
            self.told[label] = (path, part, value)
            self.lines.append(f'{"size" if part is None else "change"} {self.now} {label} {value}')

    def change(self):
        """A statement that changes the variable, and the same change here."""
        rng = self.rng
        level = rng.randrange(len(self.levels))
        path = rng.choice(self.paths(level) or [()])
        level = len(path)
        held = self.at(path)
        there = self.name + ''.join(f'[{i}]' for i in path)
        kind = self.levels[level]
        ways = ['one'] * 6 + ['part'] * 4 + ['vpi', 'vpi', 'all', 'none']
        if kind in self.KEYS:
            ways += ['add', 'add', 'erase', 'erase']
        elif kind == 'dynamic':
            ways += ['new', 'grow', 'grow', 'reverse']
        else:
            ways += ['push_back', 'push_back', 'push_front', 'pop_front', 'pop_back', 'insert',
                     'erase', 'reverse']
        if self.element == 'record':
            # What containers of structures have no such methods for yet.
            inner = level + 1 < len(self.levels)
            ways = [way for way in ways if way != 'reverse' and
                    not (inner and way in ('push_back', 'push_front', 'insert'))]
        way = rng.choice(ways)
        keys = list(held) if isinstance(held, dict) else list(range(len(held)))
        if way in ('one', 'part', 'vpi', 'erase', 'pop_front', 'pop_back', 'reverse') \
                and not keys:
            way = 'all'
        if way in ('push_back', 'push_front', 'insert') and len(held) > 4:
            way = 'pop_front'
        if way in ('part', 'vpi') and level + 1 < len(self.levels):
            way = 'one'
        fresh = self.drawn(level + 1)
        text = self.spelled(fresh)
        if way == 'one':
            key = rng.choice(keys)
            held[key] = fresh
            return f'{there}[{key}] = {text};'
        if way in ('part', 'vpi'):
            key, part = rng.choice(keys), rng.choice(list(Leaf.PARTS[self.element]))
            width = abs(Leaf.PARTS[self.element][part])
            value = bits(rng, width)
            held[key].set(part, value)
            at = f'{there}[{key}]{part}'
            if way == 'vpi':
                return f'$put({at}, "{value}", {NOW});'
            return f"{at} = {width}'b{value};"
        if way in ('all', 'none'):
            fresh = self.drawn(level) if way == 'all' else type(held)()
            self.replace(path, fresh)
            return f'{there} = {self.spelled(fresh)};' if way == 'all' else f'{there}.delete();'
        if way == 'add':
            key = rng.choice(self.KEYS[kind])
            made = [self.blank(level + 1)] if key not in held and self.element == 'record' else []
            # A new entry has the defaults of all members before the first is
            # written (7.8.7).
            for value in (*made, fresh):
                self.replace(path, {k: value if k == key else self.at(path)[k]
                                    for k in self.KEYS[kind] if k == key or k in self.at(path)})
                if made:
                    self.tell()
            return f'{there}[{key}] = {text};'
        if way == 'erase':
            key = rng.choice(keys)
            del held[key]
            return f'{there}.delete({key});'
        if way in ('new', 'grow'):
            size = rng.randrange(1, 5)
            old = held[:size] if way == 'grow' else []
            self.replace(path, old + [self.blank(level + 1) for _ in range(size - len(old))])
            return f'{there} = new[{size}]{f"({there})" * (way == "grow")};'
        if way == 'reverse':
            held.reverse()
            return f'{there}.reverse();'
        if way == 'insert':
            key = rng.randrange(len(held) + 1)
            held.insert(key, fresh)
            return f'{there}.insert({key}, {text});'
        if way.startswith('push'):
            held.insert(len(held) if way == 'push_back' else 0, fresh)
            return f'{there}.{way}({text});'
        held.pop(0 if way == 'pop_front' else -1)
        return f'void\'({there}.{way}());'

    def replace(self, path, value):
        if path:
            self.at(path[:-1])[path[-1]] = value
        else:
            self.value = value


def watch():
    """Callbacks on elements, on parts of them and on the sizes, by arguments
    and by names, through every way to change a container."""
    rows = [('module', (kind,), element) for kind in ('queue', 'dynamic', 'string', 'int')
            for element in Leaf.PARTS]
    rows += [('module', levels, element) for element in ('vector', 'record') for levels in (
        ('queue', 'queue'), ('dynamic', 'string'), ('string', 'queue'), ('queue', 'dynamic'))]
    rows += [(place, levels, 'vector') for place in ('package', 'object', 'static', 'member')
             for levels in (('queue',), ('int',), ('queue', 'dynamic'))]
    rows += [(place, levels, 'record') for place in ('member', 'element')
             for levels in (('queue',), ('string', 'queue'))]
    for (place, levels, element), seed in itertools.product(rows, range(3)):
        rng = random.Random(f'watch {place} {levels} {element} {seed}')
        head, name, called = PLACES[place]
        v = Watched(levels, element, rng, name.format('v'), called)
        parts = Leaf.PARTS[element]
        lines = [f'{v.name} = {v.spelled(v.value)};']
        every = [(p, None) for level in range(len(levels)) for p in v.paths(level)]
        every += [(p, part) for p in v.paths(len(levels)) for part in parts]
        if len(every) > 24:
            every = every[:4] + rng.sample(every[4:], 20)
        lines += [v.watch(path, part, rng.randrange(2)) for path, part in every]
        for v.now in range(1, 41):
            lines.append('#1 ' + v.change())
            v.tell()
        yield (f'watch_{place}_{"_".join(levels)}_{element}_{seed}', '\n'.join([
            TYPES * (place != 'package') + head.format(types=TYPES, v=declare('v', levels, element),
                                                       s=declare('s', levels, element)),
            'initial begin', *lines, '#1;', 'end', 'endmodule', '']), arrange(v.lines))


def others():
    """What the products above leave out."""
    yield ('facts', TYPES + '''module top; int q[$] = '{7, 8, 9}, n[$][], w[string], i = 1;
logic [4:0] f[][2:0], b[3:0], g[$][2:0][1:2];
record r[$]; class box; int l[$] = '{4, 5}; endclass box o = new, c[$];
initial begin n = '{'{1, 2}, '{3}}; w["k"] = 5; f = new[2]; r = '{'{1, 2, "s", '{3, 4}}};
c.push_back(o); $facts(q); $facts(q[1]); $facts(q[i]); $facts(q[$]); $facts("top.q", 2);
$facts(n); $facts(n[0]); $facts(n[0][1]); $facts("top.n", 1, 0); $facts(w); $facts(w["k"]);
$facts(f); $facts(f[1]); $facts(f[1][2]); $facts("top.f", 0, 1); $facts(r[0]); $facts(r[0].f);
$facts("top.r[0].f", 2); $facts(o.l); $facts(o.l[1]); $facts(c[0].l[0]); $facts(b[2]);
g.push_back('{default: 5}); $facts(g); $facts(g[0]); $facts(g[0][2]); $facts(g[0][2][1]);
$facts("top.g", 0, 1, 2); end endmodule
''',
      ['top.q vpiRegArray size 3 constant 1 ranges 0:2 indices in nothing',
       'top.q[1] vpiVarSelect size 32 constant 0 ranges 31:0 indices 1 in top.q',
       'top.q[1] vpiVarSelect size 32 constant 0 ranges 31:0 indices 1 in top.q',
       'top.q[2] vpiVarSelect size 32 constant 0 ranges 31:0 indices 2 in top.q',
       'top.q[2] vpiIntVar size 32 constant 0 ranges 31:0 indices 2 in top.q',
       'top.n vpiRegArray size 2 constant 1 ranges 0:1 empty indices in nothing',
       'top.n[0] vpiVarSelect size 2 constant 0 ranges 0:1 indices 0 in top.n',
       'top.n[0][1] vpiVarSelect size 32 constant 0 ranges 31:0 indices 1 0 in top.n',
       'top.n[1][0] vpiIntVar size 32 constant 0 ranges 31:0 indices 0 1 in top.n',
       'top.w vpiRegArray size 1 constant 1 ranges empty indices in nothing',
       'top.w["k"] vpiVarSelect size 32 constant 0 ranges 31:0 indices "k" in top.w',
       'top.f vpiRegArray size 2 constant 1 ranges 0:1 2:0 indices in nothing',
       'top.f[1] vpiVarSelect size 3 constant 0 ranges 2:0 indices 1 in top.f',
       'top.f[1][2] vpiVarSelect size 5 constant 0 ranges 4:0 indices 2 1 in top.f',
       'top.f[0][1] vpiReg size 5 constant 0 ranges 4:0 indices 1 0 in top.f',
       'top.r[0] vpiVarSelect size 4 constant 0 ranges indices 0 in top.r',
       'top.r[0].f vpiRegArray size 2 constant 0 ranges 1:2 indices in top.r[0]',
       'top.r[0].f[2] vpiBitVar size 3 constant 0 ranges 2:0 indices 2 in top.r[0].f',
       'o.l vpiRegArray size 2 constant 0 ranges 0:1 indices in top.o',
       'o.l[1] vpiVarSelect size 32 constant 0 ranges 31:0 indices 1 in o.l',
       'c[0].l[0] vpiVarSelect size 32 constant 0 ranges 31:0 indices 0 in c[0].l',
       'top.b[2] vpiVarSelect size 5 constant 1 ranges 4:0 indices 2 in top.b',
       'top.g vpiRegArray size 1 constant 1 ranges 0:0 2:0 1:2 indices in nothing',
       'top.g[0] vpiVarSelect size 6 constant 0 ranges 2:0 1:2 indices 0 in top.g',
       'top.g[0][2] vpiVarSelect size 2 constant 0 ranges 1:2 indices 2 0 in top.g',
       'top.g[0][2][1] vpiVarSelect size 5 constant 0 ranges 4:0 indices 1 2 0 in top.g',
       'top.g[0][1][2] vpiReg size 5 constant 0 ranges 4:0 indices 2 1 0 in top.g'])
    # An index that is a select has indices of its own. `$` is the last index of
    # the queue that it selects from (7.10.1).
    row = 'vpiVarSelect size %d constant 0 ranges %s:0 indices %s in top.n'
    yield ('nested', '''module top; int n[$][$] = '{'{1, 2, 3}, '{4, 5}}, p[$] = '{1, 1, 0}, k = 2;
initial begin $facts(n[p[$]][$]); $facts(n[n[1][$] - 5][p[k]]); $facts(n[1][p[0]]); end endmodule
''',
      ['top.n[0][2] ' + row % (32, 31, '2 0 ( 2 )'), 'top.n[0][0] ' + row % (32, 31, '0 ( 2 ) 0'),
       'top.n[1][1] ' + row % (32, 31, '1 ( 0 ) 1')])
    asked = [('q[$]', 'q', '%b', '[%0d]', 'q.size() - 1'),
             ('q[$-1]', 'q', '%b', '[%0d]', 'q.size() - 2'),
             ('s[$]', 's', '%s', '[%0d]', 's.size() - 1'),
             ('n[$][$]', 'n', '%b', '[1][%0d]', 'n[1].size() - 1'),
             ('n[p[$]][$]', 'n', '%b', '[0][%0d]', 'n[0].size() - 1'),
             ('n[0][$ - k]', 'n', '%b', '[0][%0d]', 'n[0].size() - 1 - k')]
    yield ('last', '\n'.join([
        '''module top; int q[$] = '{7, 8, 9}, k = 1; string s[$] = '{"a", "bb"};
int n[$][$] = '{'{1, 2, 3}, '{4, 5}}, p[$] = '{1, 1, 0};''', 'initial begin repeat (2) begin',
        *(line for part, name, form, index, last in asked for line in (
            f'$is({part}, $sformatf("top.{name}{index}", {last}));',
            f'$display("sv top.{name}{index} {form} 1 1", {last}, {part});')),
        '''$put(q[$], "101", 1); $put(n[$][$-1], "110", 1); $display("%0d %p", q[$], n[1]);
void'(q.pop_front()); s.push_back("ccc"); n[1].push_back(9); k = 0; end end endmodule
''']), ["5 '{6, 5}", "5 '{6, 6, 9}", 'same 12'])
    def facts(name, size):
        return (f'{name} vpiRegArray size {size} constant 0 ranges '
                + (f'0:{size - 1}' if size else 'empty') + ' indices in nothing')

    # Containers that only a call has, or the object of a method.
    yield ('activation', '''module top; int z[$] = '{4, 5}; int n[string][$];
class box; int l[$] = '{1, 2}; int m[string]; function void own(); m["k"] = 3; $facts(l);
$walk(this.l, m); $display("sv l[0] %b", l[0]); $display("sv l[1] %b", l[1]);
$display("sv m[\\"k\\"] %b", m["k"]); $is(l[1], "l"); $display("sv l[1] %b 0 0", l[1]);
$put(l[0], "1", 1); endfunction endclass box o = new;
task automatic run(int k, ref int r[$], input string s[]); int q[$] = '{7, 8, 9};
$facts(q); $facts(r); $facts(s); $walk(q, r, s);
foreach (q[i]) $display("sv top.run.q[%0d] %b", i, q[i]);
foreach (r[i]) $display("sv top.run.r[%0d] %b", i, r[i]);
foreach (s[i]) $display("sv top.run.s[%0d] %s", i, s[i]); if (k > 0) run(k - 1, q, s); #1; endtask
initial begin o.own(); run(1, z, '{"a", "bc"}); run(0, o.l, '{}); n["a"] = '{1, 2}; $facts(n["a"]);
$walk(n["a"]); foreach (n["a"][i]) $display("sv top.n[\\"a\\"][%0d] %b", i, n["a"][i]);
end endmodule
''',
      [facts('l', 2), 'error VPI write to readonly or unsupported net target',
       *(facts('top.run.' + name, size) for sizes in ((3, 2, 2), (3, 3, 2), (3, 2, 0))
         for name, size in zip('qrs', sizes)),
       'top.n["a"] vpiVarSelect size 2 constant 0 ranges 0:1 indices "a" in top.n', 'same 26'])
    # Properties, by a way that begins at a static variable, or not.
    yield ('property', '''module top; class box; int n = 1, l[$] = '{1, 2}, f[2] = '{1, 2};
string s = "s"; box next; endclass box o = new, c[$], m[string];
function automatic void run(box p); string t = "t"; $put(p.n, "111", 1); $put(p.l[0], "111", 1);
$put(p.s, "p", 1); $put(t, "p", 1); $display("%0d %p %s %s", p.n, p.l, p.s, t); endfunction
initial begin o.next = new; c.push_back(o); m["a"] = o; $put(o.n, "11", 1); $put(o.l[0], "11", 1);
$put(o.s, "no", 1); $put("top.o.l[1]", "100", 1); $put(o.f[1], "110", 1);
$display("%0d %p %s %p", o.n, o.l, o.s, o.f); $put(o.next.n, "100", 1); $put(c[0].n, "101", 1);
$put(m["a"].s, "m", 1); $display("%0d %0d %s", o.next.n, o.n, o.s); run(o); end endmodule
''',
      ["3 '{3, 4} no '{1, 6}", '4 5 m',
       *['error VPI write to readonly or unsupported net target'] * 2,
       *['error this argument has only the value of a string: VPI writes the variable'] * 2,
       "5 '{3, 4} m t"])
    # The variables of a frame, which are not constant for the call. A reference
    # is what it refers to.
    yield ('frame', '''module top; string g = "g"; int z[$] = '{4, 5}; class box; int l[$] = '{1, 2}; endclass
box o = new; task automatic run(ref int r[$], input int d[], const ref int k[$],
const ref string u); int q[$] = '{7, 8, 9}, m[int] = '{3: 1}; string s[$] = '{"a", "b"}; int n[][$] = '{'{1}, '{2, 3}};
$facts("frame q"); $facts("frame r"); $facts("frame n", 1); $facts("frame m", 3);
$put("frame q", 1, "101", 1); $put("frame d", 0, "110", 1); $put("frame m", 3, "111", 1);
$put("frame n", 1, 1, "1", 1); $put("frame s", 0, "new", 1); $put("frame r", 1, "11", 1);
$put("frame k", 0, "11", 1); $put("frame u", "no", 1); $put("frame q", 0, "1", 2, 1); $watch("frame q", 0, "q", 1);
#2 $display("%p %p %p %p %p %p", q, d, m, n, s, r); endtask
initial begin run(z, '{1, 2}, z, g); run(o.l, '{1}, z, g);
$display("%p %p %s", z, o.l, g); end endmodule
''',
      [line for r, d in (("'{4, 3}", "'{6, 2}"), ("'{1, 2}", "'{6}")) for line in (
          'q vpiRegArray size 3 constant 0 ranges 0:2 indices in nothing',
          'r vpiRegArray size 2 constant 0 ranges 0:1 indices in nothing',
          'n[1] vpiRegArray size 2 constant 0 ranges 0:1 indices 1 in n',
          'm[3] vpiIntVar size 32 constant 0 ranges 31:0 indices 3 in m',
          # The queue of an object, which is behind the second reference.
          *['error VPI write to readonly or unsupported net target'] * (r == "'{1, 2}"),
          # Through `const ref`.
          *['error VPI write to readonly or unsupported net target'] * 2,
          'error vpi_put_value cannot delay a write to an automatic variable',
          'error vpi_register_cb cannot monitor an automatic variable',
          "'{7, 5, 9} %s '{3:7} '{'{1}, '{2, 1}} '{\"new\", \"b\"} %s" % (d, r))]
      + ["'{4, 3} '{1, 2} g"])
    # The element of a container that an argument was is no longer known after
    # the call; that of a variable is.
    yield ('after', '''module top; int z[$] = '{4, 5}; int o[string][$];
task automatic run(ref int r[$]); $keep(r); $kept; endtask
initial begin $keep(z); $kept; run(z); $kept; o["a"] = z; $keep(o["a"]); o.delete("a"); $kept;
o["a"] = '{8}; $kept; end endmodule
''',
      ['kept 4', *['error expired VPI argument binding'] * 2,
       'error VPI dynamic array element unavailable', 'kept 8'])
    yield ('gone', '''module top; int q[$] = '{7, 8, 9}, w[string], d[] = '{1, 2};
initial begin w["a"] = 1; $put(q[2], "1", 2, 2); $put(w["a"], "10", 2, 2); $put(d[1], "11", 2, 2);
$put("top.q", 0, "100", 2, 2); #1 q = '{5, 6}; w.delete(); d = new[2];
#2 $display("%p %p %p", q, w, d);
$walk("top.q[5]", "top.w[\\"zz\\"]", "top.w[3]", "top.d[-1]", "top.q[x]"); end endmodule
''',
      ["'{4, 6} '{} '{0, 3}", 'no object top.q[5]', 'no object top.w["zz"]', 'no object top.w[3]',
       'no object top.d[-1]', 'no object top.q[x]'])
    yield ('clocking', '''module top; logic k = 0; logic [3:0] v = 4'h5, u = 0;
clocking cb @(posedge k); input v; output u; endclocking
initial begin #1 k = 1; #1 $put(cb.v, "1111", 1); $put("top.cb.v", "1111", 1);
$put("top.cb.v", "1111", 5); $put("top.cb.v", "1111", 2, 1); $put("top.cb.u", "1111", 1);
#2 $display("%b %b %b", v, u, cb.v); end endmodule
''',
      ['error VPI write to readonly or unsupported net target',
       'error VPI write to readonly or unsupported net target',
       'error VPI forces only a net or a variable of the design',
       'error unsupported delayed VPI target or phase',
       'error VPI write to readonly or unsupported net target', '0101 0000 0101'])
    yield ('refused', TYPES + '''module top; int q[$] = '{7, 8, 9}; string s[$] = '{"a"};
record r[$] = '{'{1, 2, "s", '{3, 4}}}; int k = 0; int e[$]; logic z = 1'bz; class box; endclass box c[$];
function int next(); return k++; endfunction
initial begin c.push_back(null); $put(q, "1", 1); $put(r[0], "1", 1); $put(q[0], "1", 5);
$put(c[0], "1", 1); $put(q[next()], "1", 1); $put(q[7], "1", 1); $put(q[z], "1", 1); $watch(s[0], "s", 1);
$watch(r[0], "r", 1); $watch(q, "q", 1); $watch(q[0], "q0", 605); $watch(q[next()], "n", 1);
$display("%p %0d", q, k); end endmodule
''',
      ['error missing VPI value or writable type', 'error missing VPI value or writable type',
       'error an element of a dynamic array, a queue or an associative array takes no force',
       'error missing VPI value or writable type',
       *['error VPI write to readonly or unsupported net target'] * 3,
       'error a value callback needs an element that is a number or a class variable',
       'error a value callback needs an element that is a number or a class variable',
       'error value callback target has no stable slot',
       'error VPI size callback requires a dynamic container or string',
       'error value callback target has no stable slot', "'{7, 8, 9} 0"])


def arrange(lines):
    """The two reports of a run, compared: how many of the pairs agree, and
    every one that does not."""
    said = [line[3:] for line in lines if line.startswith('sv ')]
    found = [line[4:] for line in lines if line.startswith('vpi ')]
    out = [line for line in lines if not line.startswith(('sv ', 'vpi '))]
    if not said and not found:
        # Nothing orders the callbacks of one change (38.36.1).
        return sorted(out, key=lambda line: (int((line.split() + ['', '0'])[1]), line)
                      ) if all(line.startswith(('change ', 'size ')) for line in out) else out
    if len(said) != len(found):
        out.append(f'{len(said)} from the design, {len(found)} from VPI')
    wrong = [f'{i}: {a} is {b}' for i, (a, b) in enumerate(zip(said, found)) if a != b]
    return out + [*wrong[:8], f'same {len(said) - len(wrong)}']


def cases():
    yield from read()
    yield from write()
    yield from watch()
    yield from others()


if __name__ == '__main__':
    for case in cases():
        print(case[0])
