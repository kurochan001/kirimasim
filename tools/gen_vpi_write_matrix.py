#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The matrix of what VPI writes to nets (VPI_SPEC.md, "Parts of nets,
elements and strengths"; IEEE 1800-2023 10.6.2, 38.34, 38.35, 38.36.1): kind
of net and drivers x part of it x way to its handle x way of writing.

Each design has two nets with the same drivers. VPI forces and releases a part
of one, the statements force and release that of the other, and `arrange`
compares what the design prints of both. A deposit has no statement; the design
works out what it leaves. tests/probes/vpi/writes.c is the application."""
import random

DEPOSIT, INERTIAL, FORCE, RELEASE = 1, 2, 5, 6

STRUCT = '''typedef struct packed {logic [2:0] h; logic [1:0][1:0] m; logic l;} parts;
typedef struct {logic [7:0] a; parts p;} record;'''
# shape: the type, the unpacked dimensions, the width of an element, the
# elements, and the parts: how the source spells one, the name of its object
# with the indices after it, and its width.
SHAPES = {
    'scalar': ('logic', '', 1, [''], [('', '', (), 1)]),
    'vector': ('logic [7:0]', '', 8, [''],
               [('', '', (), 8), ('[3]', '', (3,), 1), ('[5:2]', None, (), 4),
                ('[2+:3]', None, (), 3), ('[6-:2]', None, (), 2)]),
    'rising': ('logic [0:7]', '', 8, [''],
               [('[3]', '[3]', (), 1), ('[2:5]', None, (), 4), ('[2+:3]', None, (), 3)]),
    'offset': ('logic [11:4]', '', 8, [''], [('[6]', '', (6,), 1), ('[9:5]', None, (), 5)]),
    'wide': ('logic [129:0]', '', 130, [''],
             [('', '', (), 130), ('[64]', '', (64,), 1), ('[70:60]', None, (), 11),
              ('[129:1]', None, (), 129)]),
    'array': ('logic [7:0]', '[0:2]', 8, ['[0]', '[1]', '[2]'],
              [('[1]', '', (1,), 8), ('[1][3]', '[1]', (3,), 1), ('[2][5:2]', None, (), 4)]),
    'arrays': ('logic [3:0]', '[1:0][2:3]', 4, ['[1][2]', '[1][3]', '[0][2]', '[0][3]'],
               [('[0][3]', '', (0, 3), 4), ('[1][2][1]', '[1][2]', (1,), 1),
                ('[1][3][2:1]', None, (), 2)]),
    'packed': ('logic [1:0][3:0]', '', 8, [''],
               [('[1]', '', (1,), 4), ('[1][2]', '', (1, 2), 1), ('[0][2:1]', None, (), 2)]),
    'struct': ('parts', '', 8, [''],
               [('', '', (), 8), ('.h', '.h', (), 3), ('.m', '.m', (), 4), ('.m[1]', '.m', (1,), 2),
                ('.m[1][0]', '.m[1]', (0,), 1), ('.l', '.l', (), 1)]),
    'structs': ('parts', '[1:0]', 8, ['[1]', '[0]'],
                [('[0]', '[0]', (), 8), ('[1].m[0]', '[1].m', (0,), 2)]),
    # Each member of an unpacked structure is a net (6.7.1).
    'record': ('record', '', 8, ['.a', '.p'],
               [('.a', '.a', (), 8), ('.a[3]', '.a', (3,), 1), ('.a[5:2]', None, (), 4),
                ('.p', '.p', (), 8), ('.p.m[1]', '.p.m', (1,), 2)]),
    'records': ('record', '[1:0]', 8, ['[1].a', '[1].p', '[0].a', '[0].p'],
                [('[1].p', '[1].p', (), 8), ('[0].a[2]', '[0].a', (2,), 1),
                 ('[1].a[6:1]', None, (), 6), ('[0].p.l', '[0].p.l', (), 1)])}
# With the drivers 'port', a write to n also shows on the port that drives it
# (SCHEDULER_SPEC.md 14.4). tests/cli/run_c_force_tests.py checks the warning.
BESIDES = ('kirimasim: warning: what C code writes to the net top.n also shows ',)
# The net, and the ways it is driven by x and y.
DRIVERS = {
    'one': ('wire', ['assign {n} = {x};']),
    'none': ('wire', []),
    'two': ('wire', ['assign {n} = {x};', 'assign {n} = {y};']),
    'weak': ('wire', ['assign (pull1, weak0) {n} = {x};']),
    'mixed': ('wire', ['assign (weak1, pull0) {n} = {x};', 'assign (pull1, weak0) {n} = {y};']),
    'wand': ('wand', ['assign {n} = {x};', 'assign {n} = {y};']),
    'wor': ('wor', ['assign {n} = {x};', 'assign {n} = {y};']),
    'tri0': ('tri0', ['assign {n} = {x};']),
    'tri1': ('tri1', ['assign {n} = {x};', 'assign {n} = {y};']),
    'trireg': ('trireg', ['assign {n} = {x};']),
    'uwire': ('uwire', ['assign {n} = {x};']),
    'delay': ('wire', ['assign #1 {n} = {x};']),
    'port': ('wire', ['through #({w}) {i}(.o({n}), .i({x}));'])}


def values(rng, width, states='01xz'):
    return ''.join(rng.choice(states) for _ in range(width))


class Design:
    def __init__(self, shape, drivers, seed):
        self.type, self.dims, self.width, self.elements, self.parts = SHAPES[shape]
        self.kind, self.drives = DRIVERS[drivers]
        self.drivers = drivers
        self.total = self.width * len(self.elements)
        self.rng = random.Random(seed)
        self.lines = []

    def text(self):
        """The nets n and s, with the same drivers, and w of the type of both."""
        out = ['`timescale 1ns/1ns', STRUCT,
               'module through #(int W = 1)(output wire [W-1:0] o, input wire [W-1:0] i);',
               'assign o = i;', 'endmodule', 'module top;',
               f'logic [{self.total - 1}:0] x, y;', 'int changed = 0, wanted = 0;']
        for net in 'ns':
            out.append(f'{self.kind} {self.type} {net} {self.dims};')
            for i, element in enumerate(self.elements):
                high = self.total - 1 - i * self.width
                part = f'[{high}:{high - self.width + 1}]'
                for k, drive in enumerate(self.drives):
                    out.append(drive.format(n=net + element, x='x' + part, y='y' + part,
                                            w=self.width, i=f'u{net}{i}_{k}'))
        every = ' or '.join(f'n{e}' for e in self.elements)
        same = every.replace('n', 's')
        out += [f'{self.type} w {self.dims};', f'always @({every}) ++changed;',
                f'always @({same}) ++wanted;', 'initial begin']
        return '\n'.join([*out, *self.lines, 'end', 'endmodule', ''])

    def all(self, name):
        return ', '.join(name + e for e in self.elements)

    def show(self, other='s'):
        form = '_'.join(['%b'] * len(self.elements))
        self.lines += [f'$display("vpi value {form}", {self.all("n")});',
                       f'$display("sv value {form}", {self.all(other)});']
        if other == 's':
            for e in self.elements:
                self.lines += [f'$strengths("vpi strength", n{e});',
                               f'$strengths("sv strength", s{e});']

    def drive(self, states='01xz'):
        self.lines += [f"x = {self.total}'b{values(self.rng, self.total, states)};",
                       f"y = {self.total}'b{values(self.rng, self.total, states)};"]

    def settle(self, delay=2):
        """After a change, that everybody has heard of it as often."""
        self.lines += [f'#{delay};', '$display("vpi changes %0d", changed);',
                       '$display("sv changes %0d", wanted);']

    def put(self, part, way, value, mode, delay=''):
        spelling, name, indices, _ = part
        found = {'argument': f'n{spelling}',
                 'name': f'"top.n{spelling}"',
                 'index': ', '.join([f'"top.n{name}"', *map(str, indices)])}[way]
        self.lines.append(f'$put({found}, "{value}", {mode}{delay});')


def ways(part):
    """The ways to the handle of a part: a part-select has only one."""
    return ['argument'] + ([] if part[1] is None else ['name'] + ['index'] * bool(part[2]))


def both(text):
    """A design whose two reports agree, and how many lines each has."""
    return text, [f'same {text.count(chr(34) + "sv ")}']


def forced(shape, drivers):
    d = Design(shape, drivers, f'{shape} {drivers}')
    d.drive()
    d.settle()
    for part in d.parts:
        spelling, width = part[0], part[3]
        for way in ways(part):
            for way_out in ('vpi', 'mixed'):
                value = values(d.rng, width)
                d.put(part, way, value, FORCE)
                d.lines.append(f"force s{spelling} = {width}'b{value};")
                d.show()
                d.drive()
                d.settle()
                d.show()
                value = values(d.rng, width, '01')
                if way_out == 'mixed':
                    # The statement and VPI take a force from each other.
                    d.lines.append(f"force n{spelling} = {width}'b{value};")
                else:
                    d.put(part, way, value, FORCE)
                d.lines.append(f"force s{spelling} = {width}'b{value};")
                d.settle()
                d.show()
                if way_out == 'mixed' and way == 'argument':
                    d.put(part, way, value, FORCE)
                    d.lines += [f'release n{spelling};', f'release s{spelling};']
                else:
                    d.put(part, way, '0', RELEASE)
                    d.lines += [f'release s{spelling};',
                                f'$display("sv released %b", s{spelling});']
                d.show()
                d.drive()
                d.settle()
                d.show()
    return d.text()


def shadowed(shape, drivers):
    """The same for a net that the statements do not force yet (a net at a
    port): s stays as its drivers have it, and w is what n has to be."""
    d = Design(shape, drivers, f'{shape} {drivers}')
    d.drive()
    d.settle()
    copy = [f'w{e} = s{e};' for e in d.elements]
    for part in d.parts:
        for way in ways(part):
            value = values(d.rng, part[3])
            d.put(part, way, value, FORCE)
            now = [*copy, f"w{part[0]} = {part[3]}'b{value};"]
            d.lines += now
            d.show('w')
            d.drive()
            d.lines += ['#2;', *now]
            d.show('w')
            d.put(part, way, '0', RELEASE)
            d.lines.append(f'$display("sv released %b", s{part[0]});')
            d.show()
    return d.text()


def deposited(shape, drivers):
    d = Design(shape, drivers, f'deposit {shape} {drivers}')
    d.drive('01')
    d.lines.append('#2;')
    copy = [f'w{e} = s{e};' for e in d.elements]
    # A change of one driver of the net, or of nothing but another net.
    for part in d.parts:
        spelling, width = part[0], part[3]
        at = next(i for i, e in enumerate(d.elements) if spelling.startswith(e))
        low = d.total - (at + 1) * d.width
        for way in ways(part):
            for delay in (DEPOSIT, INERTIAL):
                value = values(d.rng, width)
                d.put(part, way, value, delay, ', 1' if delay == INERTIAL else '')
                if delay == INERTIAL:
                    d.show()
                    d.lines.append('#1;')
                    d.lines.append('#0;')
                now = [*copy, f"w{spelling} = {width}'b{value};"]
                d.lines += now
                d.show('w')
                if len(d.elements) > 1:
                    # Another element of the array is another net.
                    other = (low + d.width) % d.total
                    d.lines += [f'x[{other}] = ~x[{other}];', '#2;', *now]
                    d.show('w')
                if d.drives:
                    d.lines += [f'x[{low}] = ~x[{low}];', '#2;']
                    d.show()
                else:
                    # Until the next: nothing else ends it.
                    d.put(part, 'argument', 'z' * width, DEPOSIT)
                    d.show()
    return d.text()


def layered():
    """A force and a deposit on the same bits: the force shows, takes the
    deposits under it away, and leaves the others (net-write contract 3)."""
    for drivers in ('one', 'two', 'weak'):
        d = Design('vector', drivers, f'layers {drivers}')
        d.drive('01')
        d.lines.append('#2;')
        whole, bits, _, _, _ = d.parts
        middle = d.parts[2]
        for first in ('deposit', 'force'):
            given, held = values(d.rng, 8, '01'), values(d.rng, 4, '01')
            order = [(whole, given, DEPOSIT), (middle, held, FORCE)]
            for part, value, mode in order if first == 'deposit' else reversed(order):
                d.put(part, 'argument', value, mode)
            want = ['w = s;', f"w = 8'b{given};", f"w[5:2] = 4'b{held};"]
            d.lines += want
            d.show('w')
            d.put(bits, 'argument', '0', DEPOSIT)   # Under the force.
            d.show('w')
            d.put(middle, 'argument', '0', RELEASE)
            d.lines += ['w[5:2] = s[5:2];', '$display("sv released %b", s[5:2]);']
            d.show('w')
            d.lines += ['x[7] = ~x[7];', '#2;']
            d.show()
        yield 'layers_' + drivers, *both(d.text())


def arrange(lines):
    """The two reports of a run, compared: how many of the pairs agree, and
    every one that does not. A run with one report only is given as it is."""
    kinds = {line.partition(' ')[0] for line in lines}
    pairs, watched = 'sv' in kinds, 'seen' in kinds
    lists, out = {'sv': [], 'vpi': [], 'seen': [], 'change': []}, []
    for line in lines:
        kind, _, rest = line.partition(' ')
        if kind in ('sv', 'vpi') and pairs or kind in ('seen', 'change') and watched:
            lists[kind].append(rest)
        else:
            out.append(line)
    if watched:
        # Two of one time step can come in either order.
        seen, told = sorted(lists['seen']), sorted(lists['change'])
        out.append(f'follows {len(seen)}' if seen == told else f'misses: {seen} is {told}')
    if pairs:
        said, found = lists['sv'], lists['vpi']
        if len(said) != len(found):
            out.append(f'{len(said)} from the design, {len(found)} from VPI')
        wrong = [f'{i}: {a} is {b}' for i, (a, b) in enumerate(zip(said, found)) if a != b]
        out += [*wrong[:8], f'same {len(said) - len(wrong)}']
    return out


LEVELS = ['Hi', 'Sm', 'Me', 'We', 'La', 'Pu', 'St', 'Su']


def strengths():
    """A strength given with a value (38.34): what the net has then, read as a
    strength and as a scalar, and what %v prints of it."""
    rows = [(vpi, low, high) for vpi in (0, 1, 2, 3, 4, 5) for low, high in
            [(0, 5), (5, 0), (3, 3), (6, 6), (1, 7), (7, 2), (4, 0)]]
    nets = {'held': ('wire n = d; wire m = d;', False),
            'network': ('wire n, m; assign n = d; assign n = e; assign m = d; assign m = e;', True),
            'undriven': ('wire n; wire m;', True),
            'pulled': ('tri0 n, m; assign n = d; assign m = d;', True),
            'bit': ('wire [3:0] v, u; assign v = {4{d}}; assign u = {4{d}};', False),
            'element': ('wire v[2], u[2]; assign v[1] = d; assign u[1] = d;', False)}
    for name, (body, printed) in nets.items():
        for mode in (DEPOSIT, FORCE):
            one = {'bit': 'v[2]', 'element': 'v[1]'}.get(name, 'n')
            lines, expected = [], []
            for logic, low, high in rows:
                # The value and its strengths have to agree.
                reach = {0: low > 0, 1: high > 0, 2: True, 3: low + high > 0, 4: high > 0,
                         5: low > 0}[logic]
                lines.append(f'$strength({one}, {logic}, {1 << low}, {1 << high}, {mode});')
                if not reach:
                    expected.append('error the value and the strengths of a vpiStrengthVal do not '
                                    'agree')
                    continue
                lo, hi = {0: (-low, -low), 1: (high, high), 2: (0, 0), 3: (-low, high),
                          4: (0, high), 5: (-low, 0)}[logic]
                value = 2 if lo == hi == 0 else 0 if hi < 0 else 1 if lo > 0 else 3
                scalar = value if value != 3 else 4 if lo == 0 else 5 if hi == 0 else 3
                code = lambda end, sign: 1 if end == 0 else 1 << abs(end) if end * sign > 0 else 0
                expected.append(f'n {value}:{code(lo, -1):02x}:{code(hi, 1):02x} scalar {scalar}')
                lines += [f'$strengths("n", {one});', f'$display("%b", {one});']
                expected.append('01zx'[value])
                if printed:
                    side = 'L' if hi == 0 else 'H' if lo == 0 else 'X'
                    if value == 3:
                        text = (LEVELS[max(-lo, hi)] + side if lo == 0 or hi == 0 or -lo == hi
                                else f'{-lo}{hi}X')
                    else:
                        text = 'HiZ' if value == 2 else LEVELS[abs(lo)] + '01'[value]
                    lines.append(f'$display("%v", {one});')
                    expected.append(text)
            if mode == FORCE:
                lines.append(f'$put({one}, "0", {RELEASE});')
                lines.append(f'$strengths("n", {one});')
            text = ('module top; logic d = 1, e = 1; ' + body + '\ninitial begin #1;\n' +
                    '\n'.join(lines) + '\nend endmodule\n')
            if mode == FORCE:
                after = {'undriven': '2:01:01 scalar 2'}.get(name, '1:00:40 scalar 1')
                expected += ['vpi released ' + ('z' if name == 'undriven' else '1'), 'n ' + after]
            yield (f'strength_{name}_{"force" if mode == FORCE else "deposit"}', text, expected)


def taken():
    """A force of VPI takes the net from a statement, whose operands no longer
    reach it, and a statement takes it back with a strength of its own
    (10.6.2, 38.34)."""
    drives = {'held': 'for (genvar i = 0; i < 3; ++i) assign n[i] = d[i];',
              'network': 'for (genvar i = 0; i < 3; ++i) begin assign n[i] = d[i]; '
                         'assign n[i] = d[i]; end'}
    for name, drive in drives.items():
        yield (f'taken_{name}', f'''module top; logic d[3] = '{{0, 0, 0}}, a = 1, b = 1; wire n[3];
{drive}
initial begin #1 force n[0] = a; force n[2] = b; #1 $put(n[2], "0", {FORCE}); #1 b = 0; #1 b = 1;
#1 $display("%b%b%b", n[0], n[1], n[2]); a = 0; #1 $display("%b%b%b", n[0], n[1], n[2]);
$put(n[2], "z", {RELEASE}); #1 $display("%b%b%b", n[0], n[1], n[2]);
$strength(n[2], 1, 1, 8, {FORCE}); $strengths("given", n[2]); #1 force n[2] = b;
#1 $strengths("stated", n[2]); $strength(n[2], 1, 1, 4, {FORCE}); $strengths("given", n[2]);
$put(n[2], "1", {FORCE}); $strengths("plain", n[2]); end endmodule
''', ['100', '000', 'vpi released 0', '000', 'given 1:00:08 scalar 1', 'stated 1:00:40 scalar 1',
      'given 1:00:04 scalar 1', 'plain 1:00:40 scalar 1'])


def members():
    """A member of a packed structure that is an argument is the object that
    its name finds (37.16, 37.17)."""
    inner = 'struct packed {logic [1:0][1:0] m; bit signed [2:0] n;}'
    fields = {'logic a': 'a', 'logic [3:0] b': 'b', 'logic signed [3:0] c': 'c',
              'enum logic [1:0] {A, B} d': 'd', f'{inner} e': 'e', 'bit f': 'f',
              'union packed {logic [3:0] x; struct packed {logic [2:0] y; logic z;} w;} g': 'g'}
    paths = [*fields.values(), 'e.m', 'e.n', 'g.x', 'g.w', 'g.w.y', 'g.w.z']
    declared = 'typedef struct packed {' + ' '.join(f'{f};' for f in fields) + '} whole;'
    places = {'variable': ('whole o;', 'o'), 'net': ('wire whole o;', 'o'),
              'element': ('whole o[2:1];', 'o[1]'), 'net_element': ('wire whole o[2];', 'o[1]'),
              'field': ('struct {whole p; int n;} o;', 'o.p'),
              'union': ('typedef union packed {whole p; logic [$bits(whole)-1:0] q;} both; '
                        'both o;', 'o.p')}
    for name, (body, path) in places.items():
        lines = [f'force {path} = \'1;' if 'net' in name else f'{path} = \'1;', '#1;',
                 *(f'$type({path}.{part}, "top.{path}.{part}");' for part in paths)]
        yield (f'member_{name}', '\n'.join(['module top;', declared, body, 'initial begin', *lines,
                                            'end', 'endmodule', '']), [f'same {len(paths)}'])


def scalars():
    """H and L in a scalar value (38.15, 38.34), and what a variable keeps."""
    yield ('scalar_weak', '''module top; logic d = 1, v = 1; wire n = d; wire [3:0] m = {4{d}};
initial begin #1 $scalar(n, 4, 1); $strengths("n", n); $scalar(n, 5, 5); $strengths("n", n);
$put(n, "0", 6); $scalar(m[1], 4, 1); $strengths("m", m); $scalar(v, 5, 1); $strengths("v", v);
$strength(v, 0, 32, 1, 1); $strengths("v", v); $scalar(v, 9, 1); end endmodule
''', ['n 3:01:40 scalar 4', 'n 3:40:01 scalar 5', 'vpi released 1',
      'm 1:00:40 1:00:40 3:01:40 1:00:40 scalar 1', 'v 3:40:40 scalar 3', 'v 0:40:00 scalar 0',
      'error invalid VPI scalar encoding'])


def followed():
    """Changes of a strength only, that a strength callback hears of and
    another does not (38.36.1)."""
    seen = {'strength': (10, [(2, '1:00:20'), (3, '1:00:08'), (4, '1:00:40'), (5, '0:20:00'),
                              (6, '0:40:00'), (7, '3:01:40'), (8, '1:00:40')]),
            'value': (1, [(5, '0'), (7, 'x'), (8, '1')])}
    for name, body in (('held', 'wire n; assign n = d;'),
                       ('network', 'wire n; assign n = d; assign n = e;')):
        for kind, (format, changes) in seen.items():
            text = f'''module top; logic d = 1, e = 1; {body}
initial begin #1 $watch(n, "n", {format});
#1 $strength(n, 1, 1, 32, 1); #1 $strength(n, 1, 1, 8, 5); #1 $put(n, "0", 6);
#1 $strength(n, 0, 32, 1, 1); #1 d = 0; e = 0; #1 $strength(n, 4, 1, 64, 1); #1 d = 1; e = 1;
end endmodule
'''
            expected = [f'change {t} n {what}' for t, what in changes]
            # The release tells of the change before it returns.
            expected.insert(sum(t <= 4 for t, _ in changes), 'vpi released 1')
            yield f'follow_{name}_{kind}', text, expected


def arrays():
    """A callback on a whole array hears of each element that changes, with the
    index on the right of the declaration (38.36.1)."""
    rows = {
        'vector': ('logic [7:0] m[0:3];', [(2, '8\'h55'), (0, '8\'haa'), (0, '8\'haa')], '%b'),
        'falling': ('logic [7:0] m[5:2];', [(5, '8\'h1x'), (3, '8\'h02')], '%b'),
        'offset': ('bit [3:0] m[-2:1];', [(-2, '4\'d3'), (1, '4\'d9')], '%b'),
        'int': ('int m[4];', [(1, '-3'), (3, '8')], '%b'),
        'enum': ('enum logic [1:0] {A, B, C} m[3];', [(1, 'B'), (2, 'C')], '%b'),
        'struct': (STRUCT + ' parts m[2];', [(1, '8\'h91'), (0, '8\'h08')], '%b'),
        'two': ('logic [7:0] m[1:0][3:5];', [('1][4', '8\'d7'), ('0][5', '8\'d8')], '%b'),
        'nets': ('logic [7:0] d[3]; wire [7:0] m[3]; assign m = d;',
                 [(1, '8\'d7'), (2, '8\'d8')], '%b'),
        'resolved': ('logic [7:0] d[3]; wire [7:0] m[3]; for (genvar i = 0; i < 3; ++i) begin '
                     'assign m[i] = d[i]; assign m[i] = d[i]; end',
                     [(1, '8\'d7'), (2, '8\'d8')], '%b')}
    for name, (body, writes, form) in rows.items():
        to = 'd' if name in ('nets', 'resolved') else 'm'
        lines, seen = [], []
        for t, (at, value) in enumerate(writes):
            right = str(at).split('[')[-1]
            seen.append(f'always @(m[{at}]) $display("seen %0d all[{right}] {form}", $time, '
                        f'm[{at}]);' if f'm[{at}])' not in ''.join(seen) else '')
            lines.append(f'#1 {to}[{at}] = {value};')
        text = '\n'.join(['module top;', body, 'initial begin #1 $watch("top.m", "all", 1);',
                          *lines, 'end', 'initial begin #1;', 'end',
                          *(s.replace('$display(', 'if ($time > 1) $display(') for s in seen),
                          'endmodule', ''])
        count = len({at for at, _ in writes})
        yield f'array_{name}', text, [f'follows {count}']
    # A subarray, and one element of an array.
    yield ('array_part', '''module top; logic [7:0] m[1:0][3:5];
initial begin #1 $watch("top.m[1]", "all", 1); $watch("top.m[0][4]", "one", 1);
#1 m[0][3] = 1; #1 m[1][5] = 2; #1 m[0][4] = 3; end endmodule
''', ['change 3 all[5] 00000010', 'change 4 one 00000011'])


def others():
    """Writes to arrays, strings, and to what takes none."""
    yield ('fill_nets', '''module top; logic [7:0] d[4] = '{1, 2, 3, 4}; wire [7:0] n[4], m[4];
assign n = d; for (genvar i = 0; i < 4; ++i) begin assign m[i] = d[i]; assign m[i] = d[i]; end
task show(); $display("%0d %0d %0d %0d / %0d %0d %0d %0d", n[0], n[1], n[2], n[3],
m[0], m[1], m[2], m[3]); endtask
initial begin #1 $fill("top.n", 1, 20, 30, 1); $fill(m, 1, 20, 30, 1); show();
d[0] = 5; #1 show(); d[1] = 6; #1 show(); $fill("top.n", 0, 9, 'h4001); show(); end endmodule
''', ['1 20 30 4 / 1 20 30 4', '5 20 30 4 / 5 20 30 4', '5 6 30 4 / 5 6 30 4',
      '9 9 9 9 / 5 6 30 4'])
    yield ('fill_quietly', '''module top; int m[3] = '{1, 2, 3}; real r[2]; int heard = 0;
wire [31:0] n[2]; int f[2] = '{5, 6};
always @(m[0] or m[1] or m[2] or f[1]) ++heard; int copy; always_comb copy = m[1];
initial begin #1 heard = 0; $fill(m, 0, 11, 12, 'h8001); $display("%0d %0d %0d", m[0], m[1], m[2]);
#1 $display("%0d %0d", heard, copy); m[1] = 12; #1 $display("%0d %0d", heard, copy); m[1] = 13;
#1 $display("%0d %0d", heard, copy);
$fill(n, 0, 1, 2, 'h8001); force f[1] = 9; #1 heard = 0; $fill(f, 0, 7, 8, 'h8001);
$display("%0d %0d", f[0], f[1]); release f[1]; #1 $display("%0d %0d %0d", f[0], f[1], heard);
end endmodule
''', ['11 12 3', '0 2', '0 2', '1 13', 'error vpiPropagateOff is for arrays of variables', '7 9',
      '7 9 0'])
    yield ('string', '''module top; string s = "a", m[2] = '{"b", "c"}; const string k = "k";
typedef struct {string name; int n;} record; record r = '{"d", 1};
class box; string t = "e"; const string c = "const"; endclass box o = new;
always @(s) $display("%0d s is %s", $time, s);
task automatic job(string x); $put(x, "inside", 1); $display("%s", x); endtask
initial begin #1 $put(s, "one", 1); $put("top.m", 1, "two", 1); $put("top.r.name", "three", 1);
$put("top.o.t", "four", 1); $display("%s %s %s %s", s, m[1], r.name, o.t); job("f");
$put(s, "", 1); #1 $display("<%s>", s); $put(s, "later", 2, 2); $put("top.m", 0, "too", 3, 3);
$put(m[1], "new", 3, 3); $display("%s", m[0]); #4 $display("%s %s %s", s, m[0], m[1]);
$put(s, "no", 5); $put("top.o.t", "no", 6); $display("%s %s", s, o.t); end endmodule
''', ['one two three four',
      'error this argument has only the value of a string: VPI writes the variable', 'f',
      '1 s is ', '<>', 'b', '4 s is later', 'later too new', 'error a string takes no force from VPI',
      'error a string takes no force from VPI', 'later four'])
    yield ('concatenation', '''module top; logic [3:0] a = 0, b = 1; wire [3:0] n = a, m = b;
wire [3:0] p = a, q = b; logic [7:0] v = 8'h52, w = 8'h52; wire [1:0] z[2]; wire [1:0] y[2];
assign z[0] = b[1:0]; assign y[0] = b[1:0];
task show(string at); $display("vpi value %b %b %b %b %b", n, m, v, z[0], z[1]);
$display("sv value %b %b %b %b %b", p, q, w, y[0], y[1]); endtask
initial begin #1 show("start"); $put({n[1], {m[3:2], z[0]}, v}, "1x01z10100101", 5);
force {p[1], {q[3:2], y[0]}, w} = 13'b1x01z10100101; show("now"); a = 9; b = 5; v = 3; w = 3;
#1 show("driven"); $put({n[1], {m[3:2], z[0]}, v}, "0", 6); release {p[1], {q[3:2], y[0]}, w};
$display("sv released %b", {p[1], {q[3:2], y[0]}, w}); show("released"); v = 4; w = 4;
#1 show("after"); end endmodule
''', ['same 6'])
    bad = [('$put({n, v[1]}, "01", 5);', 'a part of a variable takes no force'),
           ('$put({n, m} + 1, "00", 5);', 'VPI forces no operation but a concatenation'),
           ('$put({n, m}, "11", 1);', 'an expression takes no value from VPI'),
           ('$put({n, {2{m}}}, "001", 5);', 'VPI forces no operation but a concatenation'),
           ('$put({n, k}, "01", 5);', 'VPI forces only a net or a variable of the design'),
           ('$put(v[2], "1", 5);', 'a part of a variable takes no force'),
           ('$put(v[2:1], "1", 6);', 'a part of a variable takes no force'),
           ('$put(mem, "1", 1);', 'VPI memory write requires an element handle'),
           ('$put(t, "1", 1);', 'unsupported or failed VPI physical net write'),
           ('$strength(e, 1, 1, 64, 1);', 'vpiStrengthVal writes a scalar only'),
           ('$strength(one, 1, 1, 64, 1);', 'vpiStrengthVal writes a scalar only'),
           ('$strength(r, 1, 1, 64, 1);', 'vpiStrengthVal writes a scalar only'),
           ('$strength(n, 6, 1, 64, 1);',
            'the value and the strengths of a vpiStrengthVal do not agree'),
           ('$strength(n, 1, 1, 3, 1);',
            'the value and the strengths of a vpiStrengthVal do not agree'),
           ('$strength(n, 3, 0, 64, 1);',
            'the value and the strengths of a vpiStrengthVal do not agree'),
           ('$watch("top.mem", "x", 10);', 'strength value callback requires a scalar object'),
           ('$watch("top.words", "x", 1);', 'value callback target has no stable slot'),
           ('$driver(n);', 'missing VPI value or writable type'),
           ('$port(l);', 'VPI write to readonly or unsupported net target'),
           ('$late(n);', 'VPI write in the read-only region')]
    text = '\n'.join(['module leaf(input wire i); endmodule',
                      'module top; logic d = 1; wire n = d; wire m = d; wire l = d; leaf u(l);',
                      'logic [3:0] v = 0; wire mem[2]; string words[2];',
                      'wire t; wire [3:0] e; wire [0:0] one; tran (t, m); real r = 0;',
                      'localparam k = 1\'b1;', 'initial begin #1;', *(call for call, _ in bad),
                      '#1 $display("%b %b %b %b %b", n, m, l, v, t);', 'end', 'endmodule', ''])
    yield 'refused', text, ['error ' + why for _, why in bad] + ['1 1 1 0000 1']


def cases():
    for shape in SHAPES:
        for drivers in DRIVERS:
            # Every way of driving a vector and an array; two for the others.
            if shape not in ('scalar', 'vector', 'array') and drivers not in ('one', 'two'):
                continue
            make = shadowed if drivers == 'port' else forced
            yield f'force_{shape}_{drivers}', *both(make(shape, drivers))
            if drivers not in ('delay',):
                yield f'deposit_{shape}_{drivers}', *both(deposited(shape, drivers))
    yield from layered()
    yield from strengths()
    yield from taken()
    yield from members()
    yield from scalars()
    yield from followed()
    yield from arrays()
    yield from others()
