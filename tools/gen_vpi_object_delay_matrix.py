#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The matrix of the delays of objects in VPI (VPI_SPEC.md, "Delays"; IEEE
1800-2023 11.11, 28.16, 30.5.1, 37.3.4, 37.13, 38.10, 38.32): object x number of
delays x mtm_flag x pulsere_flag x time type x way to write min:typ:max x
--mintypmax, read; and the same objects written during a run, whose changes and
violations show the delays that the run takes.

What each layout gives is worked out here from three numbers for each delay as
written. tests/probes/vpi/object_delays.c is the application."""
import itertools
import random

MEMBERS = {'min': 0, 'typ': 1, 'max': 2}
REAL, TICKS = 1, 2  # vpiScaledRealTime, vpiSimTime
STEP = 10  # ticks of 10 ps in a step of `timescale 1ns/100ps
GATE, SWITCH, UDP = 21, 55, 65
WITH = '--vpi-delays'
# The design prints its violations itself, by a notifier.
BESIDES = ('kirima-timing-violation', ' timing violation')

NO_PULSES = 'only paths and input ports have pulse limits'
NO_NUMBER = 'this object has no such number of delays'
SOURCE = 'the delays of this object are those of the source'
NO_TABLE = ('this primitive has no delays that can be written: with --vpi-delays, one that can '
            'take delays has them')


def number(steps):
    """Steps of 100 ps as a number of nanoseconds."""
    return f'{steps / 10:g}'


class Spelling:
    """How a source writes the three values of a delay."""

    def __init__(self, name, rng):
        self.name, self.rng, self.names = name, rng, []

    def values(self, low=1, high=60, whole=False):
        three = [self.rng.randrange(low, high) for _ in range(3)]
        if whole:
            three = [10 * v for v in three]
        return three if self.name not in ('one', 'sum') else [three[0]] * 3

    def text(self, three, kind=None):
        a, b, c = map(number, three)
        if self.name == 'one':
            return a
        if self.name == 'name' and kind:
            name = f'{"s" if kind == "specparam" else "p"}{len(self.names)}'
            self.names.append((kind, name, f'{a}:{b}:{c}'))
            return name
        if self.name == 'sum':
            return f'({a}:{b}:{c}) * 1'
        return f'({a}:{b}:{c})' if self.name == 'parenthesis' else f'{a}:{b}:{c}'


class Delays:
    """An object: three values in steps for each transition, and for a path
    three for its reject and for its error limit."""

    def __init__(self, table, written, limits=None, unit=STEP):
        self.table, self.unit = table, unit
        self.all = spread(table, written)
        self.reject, self.error = limits or (None, None)

    def layout(self, count, mtm, pulse, kind, member):
        def number_of(value):
            return str(value * self.unit) if kind == TICKS else f'{value / 10:g}'

        counts, wrong, pulses = FORMS[self.table]
        if pulse and pulses:
            return pulses
        if count not in counts:
            return wrong
        made = []
        for t in range(count):
            groups = [self.all[t]]
            if pulse:
                groups += [self.reject[t], self.error[t]]
            for three in groups:
                made += three if mtm else [three[member]]
        if kind == TICKS and any(v < 0 for v in made):
            return 'a negative limit has no vpiSimTime value'
        return ' '.join(map(number_of, made))


CHECK_PULSES = 'a timing check has no pulse limits'
FORMS = {'gate': ((1, 2, 3), NO_NUMBER, NO_PULSES),
         'control': ((1,), NO_NUMBER, NO_PULSES),
         'one': ((1,), 'this timing check has one limit', CHECK_PULSES),
         'two': ((2,), 'this timing check has two limits', CHECK_PULSES),
         'path': ((1, 2, 3, 6, 12), 'a module path takes 1, 2, 3, 6 or 12 delays', None),
         'port': ((2, 3), 'an input port takes 2 or 3 delays', None),
         'inter': ((2, 3), 'a path between modules takes 2 or 3 delays', None),
         'none': ((), 'this object has no delays', 'this object has no delays')}


def spread(table, given):
    """The delay of each transition (28.16; Table 30-4 in the order 01, 10, 0z,
    z1, 1z, z0, 0x, x1, 1x, x0, xz, zx)."""
    if table in ('one', 'two', 'control', 'none'):
        return given
    if table == 'gate':
        rise, fall = given[0], given[1] if len(given) > 1 else given[0]
        return [rise, fall,
                given[2] if len(given) > 2 else [min(pair) for pair in zip(rise, fall)]]
    n = len(given)
    if n == 12:
        return given
    six = {1: [0] * 6, 2: [0, 1, 0, 0, 1, 1], 3: [0, 1, 2, 0, 2, 1], 6: range(6)}[n]
    r01, r10, r0z, rz1, r1z, rz0 = (given[i] for i in six)

    def least(*rows):
        return [min(v) for v in zip(*rows)]

    def most(*rows):
        return [max(v) for v in zip(*rows)]

    return [r01, r10, r0z, rz1, r1z, rz0, least(r01, r0z), most(r01, rz1), least(r10, r1z),
            most(r10, rz0), most(r1z, r0z), least(rz1, rz0)]


def layouts(name, kind, delays, member):
    lines = [f'{name}: type {kind}']
    for count, pulse, mtm, real in itertools.product((1, 2, 3, 4, 6, 12), (0, 1), (0, 1), (0, 1)):
        flags = ' mtm' * mtm + ' pulse' * pulse
        lines.append(f'  n={count}{flags} {"real" if real else "ticks"}: ' + delays.layout(
            count, mtm, pulse, REAL if real else TICKS, member))
    return lines


def shown(name, seed, member, option):
    """Every object of a design whose source writes its delays in one way."""
    rng = random.Random(seed)
    spelling = Spelling(name, rng)
    expected, asks, cell, top = [], [], [], []

    def delay(count, kind='localparam', whole=False):
        three = [spelling.values(whole=whole) for _ in range(count)]
        return three, ', '.join(spelling.text(t, kind) for t in three)

    def ask(text, kind, delays):
        asks.append(f'$layouts("{text}");')
        expected.extend(layouts(text, kind, delays, member))

    # Paths, of which the third has limits of its own.
    limits = [sorted(t) for t in ([rng.randrange(1, 9) for _ in range(3)] for _ in range(2))]
    limits[1] = [r + 2 for r in limits[1]]
    limits[1] = [max(pair) for pair in zip(*limits)]
    for k, count in enumerate((1, 2, 3, 6, 12)):
        three, text = delay(count, 'specparam')
        cell.append(f'(i{k} => o{k}) = ({text});')
        path = Delays('path', three)
        path.reject = path.error = path.all
        if k == 2:
            row = [':'.join(map(number, x)) for x in limits]
            cell.append(f'specparam PATHPULSE$i{k}$o{k} = ({row[0]}, {row[1]});')
            path.reject, path.error = [limits[0]] * 12, [limits[1]] * 12
        ask(f'path top.u {k}', 31, path)
    for k, (task, table, args) in enumerate((
            ('$setup', 'one', 'i1, posedge i0, {0}'), ('$setuphold', 'two', 'posedge i0, i1, {0}, {1}'),
            ('$width', 'one', 'posedge i0, {0}'), ('$recrem', 'two', 'posedge i0, posedge i1, {0}, {1}'),
            ('$nochange', 'two', 'posedge i0, i1, {0}, {1}'))):
        three = [spelling.values() for _ in range(1 if table == 'one' else 2)]
        texts = [spelling.text(t, 'specparam') for t in three]
        cell.append(f'{task}({args.format(*texts)});')
        ask(f'check top.u {k}', 61, Delays(table, three))
    # Primitives, nets, assignments and delay controls.
    gates = (('and', GATE, 1, '(n{0}, a, b)'), ('nand', GATE, 2, '(n{0}, a, b)'),
             ('bufif1', GATE, 3, '(n{0}, a, b)'), ('not', GATE, 2, '(n{0}, a)'),
             ('nmos', SWITCH, 3, '(n{0}, a, b)'), ('cmos', SWITCH, 2, '(n{0}, a, b, b)'),
             ('tranif1', SWITCH, 2, '(n{0}, m, b)'), ('comb', UDP, 2, '(n{0}, a, b)'),
             ('flop', UDP, 1, '(n{0}, a, b)'))
    for k, (kind, code, count, ports) in enumerate(gates):
        three, text = delay(count)
        top += [f'wire n{k};', f'{kind} #({text}) g{k}{ports.format(k)};']
        ask(f'gate top.g{k}', code, Delays('gate', three))
    # A gate without a delay, a switch and a source that take none.
    top += ['or free(n9, a, b);', 'wire n10, n11;', 'tran wire_(n10, m);', 'pullup up(n11);']
    ask('gate top.free', GATE, Delays('gate', [[0, 0, 0]]))
    ask('gate top.wire_', SWITCH, Delays('gate', [[0, 0, 0]]))
    ask('gate top.up', GATE, Delays('gate', [[0, 0, 0]]))
    three, text = delay(2)
    top.append(f'xor #({text}) row [1:0](nr, {{a, b}}, {{b, a}});')
    for i in (1, 0):
        ask(f'gate top.row[{i}]', GATE, Delays('gate', three))
    for k in range(3):
        three, text = delay(k + 1)
        top += [f'wire [1:0] #({text}) w{k};']
        ask(f'net top.w{k}', 36, Delays('gate', three))
    ask('net top.m', 36, Delays('gate', [[0, 0, 0]]))
    for k in range(3):
        three, text = delay(k + 1)
        top += [f'wire [1:0] v{k};', f'assign #({text}) v{k} = {{a, b}};']
        ask(f'assign top {k}', 8, Delays('gate', three))
    ask('assign top 2 1', 128, Delays('gate', three))
    three, text = delay(1)
    top.append(f'wire #({text}) shorthand = a;')
    ask('assign top 3', 8, Delays('gate', three))
    for k, statement in enumerate(('#({0}) a = 1;', 'b = #({0}) 1;', 'c <= #({0}) 1;', '#({0});')):
        three, text = delay(1)
        top.append('initial begin ' + statement.format(text) + ' end')
        ask(f'control top {k}', 11, Delays('control', three))
    # Rounded to the precision (3.14.1), and converted on the way (6.12.2, 6.20.2).
    for k, (text, three) in enumerate((
            ('1.26', (13, 13, 13)), ('1.26:2.34:3.15', (13, 23, 32)),
            ("shortint'((1:2:4))", (10, 20, 40)), ('whole', (20, 30, 40)), ('low', (10, 20, 30)),
            ('open', (13, 23, 36)))):
        top += [f'wire x{k};', f'assign #({text}) x{k} = a;', f'wire y{k};',
                f'buf #({text}) h{k}(y{k}, a);']
        ask(f'assign top {k + 4}', 8, Delays('gate', [list(three)]))
        ask(f'gate top.h{k}', GATE, Delays('gate', [list(three)]))
    # A parameter that an instance or a defparam gives another value (23.10).
    for k, (at, three) in enumerate((('default', (10, 20, 30)), ('instance', (15, 25, 35)),
                                     ('defparam', (70, 70, 70)))):
        top.append(f'given {"#(1.5:2.5:3.5, 1.5:2.5:3.5) " * (at == "instance")}{at}_(a);')
        whole = {'default': (20, 30, 40), 'instance': (20, 30, 40)}.get(at, (80, 80, 80))
        ask(f'assign top.{at}_ 0', 8, Delays('gate', [list(three)]))
        ask(f'assign top.{at}_ 1', 8, Delays('gate', [list(whole)]))
    top.append('defparam defparam_.any = 7, defparam_.whole = 8;')
    # Without a delay of its own; a variable, a module and an output port.
    ask('port top.u.i0', 44, zeros('port'))
    ask('port top.u.i2', 44, zeros('port'))
    ask('scope top', 32, Delays('none', []))
    ask('net top.a', 48, Delays('none', []))
    asks.append('$layouts("port top.u.o0");')
    expected += ['port top.u.o0: type 44'] + [
        f'  n={c}{" mtm" * m}{" pulse" * p} {t}: an output port has no delay of its own'
        for c, p, m, t in itertools.product((1, 2, 3, 4, 6, 12), (0, 1), (0, 1), ('ticks', 'real'))]
    # Only the delays of paths, checks, ports and primitives with a table change.
    for text, reason in (('net top.w1', SOURCE), ('assign top 1', SOURCE),
                         ('gate top.g0', 'done' if option else NO_TABLE),
                         ('gate top.g6', 'done' if option else NO_TABLE),
                         ('gate top.wire_', NO_TABLE), ('gate top.up', NO_TABLE)):
        asks.append(f'$set_delays("{text}", 2, 0, 0, {REAL}, "0.7 0.9");')
        expected.append(f'set {text} n=2: {reason}')
        now = {'net top.w1': None, 'gate top.g0': [7, 9, 7]}.get(text)
        if option and text == 'gate top.g0':
            asks.append(f'$delays("{text}", 3, 1, 0, {REAL});')
            expected.append(f'{text} n=3 mtm: ' + ' '.join(
                number(v) for v in now for _ in range(3)))
    names = [f'{kind} {n} = {t};' for kind, n, t in spelling.names]
    source = ['primitive comb(output y, input a, b);', 'table 0 ? : 0; 1 ? : 1; endtable',
              'endprimitive', 'primitive flop(output reg q, input c, d);',
              'table (01) 0 : ? : 0; (01) 1 : ? : 1; (1?) ? : ? : -; ? * : ? : -; endtable',
              'endprimitive', '`timescale 10ps/10ps', 'module fine; endmodule',
              '`timescale 1ns/100ps',
              'module given #(parameter any = 1:2:3, parameter int whole = 1.6:2.6:3.6)(input a);',
              '  wire x, y; assign #any x = a; assign #whole y = a;', 'endmodule',
              'module cell_(input i0, i1, i2, i3, i4, output o0, o1, o2, o3, o4);',
              *(f'  buf (o{k}, i{k});' for k in range(5)), '  specify',
              *('    ' + n for n in names if n.startswith('specparam')),
              *('    ' + line for line in cell), '  endspecify', 'endmodule', 'module top;',
              *('  ' + n for n in names if n.startswith('localparam')),
              '  localparam int whole = 1.5:2.5:3.5; localparam bit [1:0] low = 5:6:7;',
              '  localparam open = 1.3:2.3:3.6;', '  reg a = 0, b = 0, c; wire m, n9; wire [1:0] nr; wire [4:0] o;', '  fine f();',
              '  cell_ u(1\'b0, 1\'b0, m, 1\'b0, 1\'b0, o[0], o[1], o[2], o[3], o[4]);',
              *('  ' + line for line in top), '  initial begin #0;', *('    ' + a for a in asks),
              '    $finish(0); end', 'endmodule']
    return '\n'.join(source) + '\n', expected


def zeros(table):
    made = Delays(table, [[0, 0, 0]] * 2)
    made.reject = made.error = made.all
    return made


class Written:
    """A series of writes to an object, with the reads after each, and what a
    run with the chosen member does."""

    def __init__(self, table, counts, rng, member, pulses=False, low=1, high=30):
        self.table, self.counts, self.rng, self.member = table, counts, rng, member
        self.pulses, self.low, self.high = pulses, low, high

    def request(self, name, state):
        """One write: its lines in the design, what it says and the new state."""
        rng = self.rng
        count, mtm = rng.choice(self.counts), rng.randrange(2)
        pulse = rng.randrange(2) if self.pulses else 0
        kind = rng.choice((REAL, TICKS))

        def three(low=self.low, high=self.high):
            return [rng.randrange(low, high) for _ in range(3)] if mtm else \
                [rng.randrange(low, high)] * 3

        delays, rejects, errors = [], [], []
        for _ in range(count):
            delays.append(three())
            if pulse:
                rejects.append(three(0, 10))
                errors.append([r + e for r, e in zip(rejects[-1], three(0, 10))])
        texts = []
        for i in range(count):
            for group in [delays[i]] + ([rejects[i], errors[i]] if pulse else []):
                texts += group if mtm else group[:1]
        values = ' '.join(str(v * STEP) if kind == TICKS else number(v) for v in texts)
        flags = ' mtm' * mtm + ' pulse' * pulse
        new = Delays(self.table, delays)
        if pulse:
            new.reject, new.error = spread(self.table, rejects), spread(self.table, errors)
        else:
            new.reject, new.error = self.kept(state, new, mtm)
        return (f'$set_delays("{name}", {count}, {mtm}, {pulse}, {kind}, "{values}");',
                f'set {name} n={count}{flags}: done', new)

    def kept(self, state, new, mtm):
        """38.32: limits that a write does not give stay; the one in use stands
        for the three when the write gives one value."""
        if state.reject is None:
            return None, None
        if mtm:
            return state.reject, state.error
        return tuple([[t[self.member]] * 3 for t in limit] for limit in (state.reject, state.error))

    def read(self, name, state):
        rng = self.rng
        count, mtm = rng.choice(self.counts), rng.randrange(2)
        pulse = rng.randrange(2) if self.pulses else 0
        kind = rng.choice((REAL, TICKS))
        flags = ' mtm' * mtm + ' pulse' * pulse
        return (f'$delays("{name}", {count}, {mtm}, {pulse}, {kind});',
                f'{name} n={count}{flags}: ' + state.layout(count, mtm, pulse, kind, self.member))


SOURCES = '''`timescale 10ps/10ps
module fine; endmodule
`timescale 1ns/100ps
primitive comb(output y, input a, b); table 0 ? : 0; 1 ? : 1; endtable endprimitive
primitive flop(output reg q, input c, d);
  table (01) 0 : ? : 0; (01) 1 : ? : 1; (1?) ? : ? : -; ? * : ? : -; endtable
endprimitive
'''


def primitive(name, seed, member, given):
    """A primitive written while its input changes: 28.16 gives the delay of
    each change of its output."""
    rng = random.Random(seed)
    writer = Written('gate', (2, 3), rng, member)
    three = [[rng.randrange(1, 30) for _ in range(3)] for _ in range(given)]
    state = Delays('gate', three or [[0, 0, 0]])
    text = ', '.join(':'.join(map(number, t)) for t in three)
    ports = {'and': '(n, a, 1\'b1)', 'bufif1': '(n, a, e)', 'nmos': '(n, a, e)',
             'not': '(n, a)', 'comb': '(n, a, 1\'b0)', 'rnmos': '(n, a, e)'}[name]
    inverted, threes = name == 'not', 'e)' in ports
    lines, expected, now, value = [], [], 0, 'x'

    def drive(a, e):
        """The output at the rest of the design's input."""
        if threes and e == 0:
            return 'z'
        return str(1 - a if inverted else a)

    def settle(a, e):
        nonlocal value
        new = drive(a, e)
        if new != value and now:
            which = {'1': 0, '0': 1, 'z': 2}[new]
            delay = state.all[which][member]
            expected.append(f'{number(now + delay)} {new}')
        value = new

    a, e = 0, 1
    settle(a, e)
    now += 100
    for _ in range(14):
        if rng.randrange(2):
            line, said, state = writer.request('gate top.g', state)
            lines.append(line)
            expected.append(said)
        for _ in range(rng.randrange(3)):
            line, said = writer.read('gate top.g', state)
            lines.append(line)
            expected.append(said)
        if threes and rng.randrange(3) == 0:
            e ^= 1
        else:
            a ^= 1
        lines.append(f'a = {a}; e = {e};')
        settle(a, e)
        lines.append('#10;')
        now += 100
    delay = f' #({text})' if three else ''
    source = SOURCES + '\n'.join([
        'module top;', '  reg a = 0, e = 1; wire n;', '  fine f();', f'  {name}{delay} g{ports};',
        '  initial begin', '    #10;', '    fork forever @(n) $display("%0g %b", $realtime, n);',
        '    join_none #0;', *('    ' + x for x in lines), '    $finish(0);', '  end',
        'endmodule']) + '\n'
    return source, expected


def path(seed, member, given):
    """A module path written while its input changes."""
    rng = random.Random(seed)
    writer = Written('path', (1, 2, 3, 6, 12), rng, member, pulses=True, low=20, high=60)
    three = [[rng.randrange(20, 60) for _ in range(3)] for _ in range(given)]
    limits = [[rng.randrange(1, 9) for _ in range(3)]]
    limits.append([r + rng.randrange(5) for r in limits[0]])
    state = Delays('path', three)
    state.reject, state.error = [limits[0]] * 12, [limits[1]] * 12
    lines, expected, now = [], [], 100
    value = 0
    for _ in range(12):
        if rng.randrange(3):
            line, said, state = writer.request('path top.u 0', state)
            lines.append(line)
            expected.append(said)
        for _ in range(rng.randrange(3)):
            line, said = writer.read('path top.u 0', state)
            lines.append(line)
            expected.append(said)
        value ^= 1
        lines.append(f'a = {value}; #10;')
        expected.append(f'{number(now + state.all[1 - value][member])} {value}')
        now += 100
    text = ', '.join(':'.join(map(number, t)) for t in three)
    pulse = ', '.join(':'.join(map(number, t)) for t in limits)
    source = SOURCES + '\n'.join([
        'module leaf(input a, output y);', '  buf (y, a);', '  specify',
        f'    specparam PATHPULSE$ = ({pulse});', f'    (a => y) = ({text});', '  endspecify',
        'endmodule', 'module top;', '  reg a = 0; wire n;', '  fine f();', '  leaf u(a, n);',
        '  initial begin', '    #10;', '    fork forever @(n) $display("%0g %b", $realtime, n);',
        '    join_none #0;', *('    ' + x for x in lines), '    $finish(0);', '  end',
        'endmodule']) + '\n'
    return source, expected


def check(seed, member):
    """The limits of $setup written while data changes before the clock."""
    rng = random.Random(seed)
    writer = Written('one', (1,), rng, member, low=5, high=40)
    three = [[rng.randrange(5, 40) for _ in range(3)]]
    state = Delays('one', three)
    lines, expected, now = [], [], 100
    for _ in range(14):
        if rng.randrange(3):
            line, said, state = writer.request('check top.u 0', state)
            lines.append(line)
            expected.append(said)
        for _ in range(rng.randrange(3)):
            line, said = writer.read('check top.u 0', state)
            lines.append(line)
            expected.append(said)
        # The change comes a step inside the limit, or at it.
        limit = state.all[0][member]
        before = rng.choice((limit - 1, limit, limit + 1))
        lines.append(f'#{number(50 - before)} d = ~d; #{number(before)} c = 1; #1 c = 0; #4;')
        if before < limit:
            expected.append(f'violation at {number(now + 50)}')
        now += 100
    text = ':'.join(map(number, three[0]))
    source = SOURCES + '\n'.join([
        'module leaf(input c, d);', '  reg n = 0;', '  specify',
        f'    $setup(d, posedge c, {text}, n);', '  endspecify',
        '  always @(n) $display("violation at %0g", $realtime);', 'endmodule', 'module top;',
        '  reg c = 0, d = 0;', '  fine f();', '  leaf u(c, d);', '  initial begin', '    #10;',
        *('    ' + x for x in lines), '    $finish(0);', '  end', 'endmodule']) + '\n'
    return source, expected


def port(seed, member, sources, width):
    """An input port, or a bit of one, on a net of one or two sources: 37.13
    gives the delay of what goes through it, from any source."""
    rng = random.Random(seed)
    writer = Written('port', (2, 3), rng, member, pulses=True, low=10, high=60)
    name = 'port top.u.a' if width == 1 else f'port top.u.a {width - 1}'
    state = zeros('port')
    lines, expected, now, value = [], [], 100, 0
    fresh = True
    for _ in range(12):
        if rng.randrange(3):
            line, said, new = writer.request(name, state)
            # Limits that nobody has given are the delays themselves.
            if fresh and ' pulse:' not in said:
                new.reject = new.error = new.all
            else:
                fresh = False
            state = new
            lines.append(line)
            expected.append(said)
        for _ in range(rng.randrange(3)):
            line, said = writer.read(name, state)
            lines.append(line)
            expected.append(said)
        value ^= 1
        lines.append(f'x = {{{width}{{1\'b{value}}}}}; #10;')
        expected.append(f'{number(now + state.all[1 - value][member])} {value}')
        now += 100
    at = f'[{width - 1}]' if width > 1 else ''
    size = f'[{width - 1}:0] ' if width > 1 else ''
    source = SOURCES + '\n'.join([
        f'module from({size and "output " + size or "output "}y, input {size}a, input e);',
        "  assign y = e ? a : 'z;", 'endmodule', f'module leaf(input {size}a);', '  initial begin',
        '    #10;', f'    forever @(a{at}) $display("%0g %b", $realtime, a{at});', '  end',
        'endmodule', 'module top;', f'  reg {size}x = 0; wire {size}n;', '  fine f();',
        *(f'  from d{k}(n, x, 1\'b{int(k == 0)});' for k in range(sources)), '  leaf u(n);',
        '  initial begin', '    #10;', *('    ' + x for x in lines), '    $finish(0);', '  end',
        'endmodule']) + '\n'
    return source, expected


APART = ('the bits of this port, or its sources, have different delays; a path between two bits '
         'of ports has its own')


def together():
    """The port and the paths between modules that end at it (37.13, 37.37)."""
    asks = [('$set_delays("inter top.d.y top.u.a", 2, 1, 0, 1, "1 2 3 4 5 6");',
             'set inter top.d.y top.u.a n=2 mtm: done'),
            ('$delays("inter top.d.y top.u.a", 2, 1, 0, 1);', 'inter top.d.y top.u.a n=2 mtm: 1 2 3 4 5 6'),
            ('$delays("inter top.e.y top.u.a", 2, 1, 0, 1);', 'inter top.e.y top.u.a n=2 mtm: 0 0 0 0 0 0'),
            ('$delays("port top.u.a", 2, 0, 0, 1);', 'port top.u.a n=2: ' + APART),
            ('$set_delays("port top.u.a", 3, 1, 0, 1, "1 2 3 4 5 6 7 8 9");',
             'set port top.u.a n=3 mtm: done'),
            ('$delays("inter top.d.y top.u.a", 3, 1, 0, 1);', 'inter top.d.y top.u.a n=3 mtm: 1 2 3 4 5 6 7 8 9'),
            ('$delays("inter top.e.y top.u.a", 3, 1, 0, 1);', 'inter top.e.y top.u.a n=3 mtm: 1 2 3 4 5 6 7 8 9'),
            ('$set_delays("inter top.e.y top.u.a", 2, 0, 0, 1, "2 5");',
             'set inter top.e.y top.u.a n=2: done'),
            # The two have the same delays now, but not the same three.
            ('$delays("port top.u.a", 2, 0, 0, 1);', 'port top.u.a n=2: ' + APART),
            ('$set_delays("inter top.d.y top.u.a", 2, 0, 0, 1, "2 5");',
             'set inter top.d.y top.u.a n=2: done'),
            ('$delays("port top.u.a", 2, 1, 0, 1);', 'port top.u.a n=2 mtm: 2 2 2 5 5 5')]
    # The bits of one port.
    asks += [('$set_delays("port top.w.a 1", 2, 0, 0, 1, "3 4");',
              'set port top.w.a 1 n=2: done'),
             ('$delays("port top.w.a 0", 2, 0, 0, 1);', 'port top.w.a 0 n=2: 0 0'),
             ('$delays("port top.w.a", 2, 0, 0, 1);', 'port top.w.a n=2: ' + APART),
             ('$set_delays("port top.w.a", 2, 0, 0, 1, "5 6");', 'set port top.w.a n=2: done'),
             ('$delays("port top.w.a 1", 2, 0, 0, 1);', 'port top.w.a 1 n=2: 5 6')]
    source = SOURCES + '\n'.join([
        'module from(output y, input a);', "  assign y = a ? 1'b1 : 1'bz;", 'endmodule',
        'module leaf(input a);', 'endmodule', 'module wide(inout [1:0] a);', 'endmodule',
        'module top;', '  reg x = 0; wire n; wire [1:0] m;', '  from d(n, x), e(n, !x);',
        '  from f(m[0], x), g(m[1], x);', '  wide w(m);', '  leaf u(n);', '  initial begin', '    #1;',
        *('    ' + a for a, _ in asks), '    $finish(0);', '  end', 'endmodule']) + '\n'
    return source, [said for _, said in asks]


def terms():
    """Each term of a path and a check has its own expression (37.39, 37.40)."""
    paths = [('(a, b, c[2], c[1:0] *> y, w[1], z) = 1;', ['in a', 'in b', 'in c[2]', 'in c[1:0]',
                                                         'out y', 'out w[1]', 'out z']),
             ('(b, c *> w[0]) = 2;', ['in b', 'in c', 'out w[0]']),
             ('(posedge a => (z +: b)) = 3;', ['in a', 'data b', 'out z'])]
    checks = [('$setup(c[3], posedge a, 1);', ['reference a', 'data c[3]']),
              ('$hold(posedge b, c[1:0], 1);', ['reference b', 'data c[1:0]'])]
    asks, expected = [], []
    for kind, rows in (('path', paths), ('check', checks)):
        for k, (_, found) in enumerate(rows):
            asks.append(f'$terms("{kind} top.u {k}");')
            expected += [f'{kind} top.u {k}', *('  ' + f.replace(' ', ': ', 1) for f in found)]
    source = '\n'.join([
        '`timescale 1ns/100ps',
        'module cell_(input a, b, input [3:0] c, output y, z, output [1:0] w);',
        '  assign y = a, z = b; assign w = c[1:0];', '  specify',
        *('    ' + text for text, _ in paths + checks), '  endspecify', 'endmodule', 'module top;',
        "  wire y, z; wire [1:0] w; cell_ u(1'b0, 1'b0, 4'b0, y, z, w);", '  initial begin',
        *('    ' + a for a in asks), '    $finish(0);', '  end', 'endmodule']) + '\n'
    return source, expected


FORM = {'appended': 'append_flag has no meaning in kirimasim (VPI_SPEC.md)',
        'suppressed': 'vpiSuppressTime: a delay has no value to suppress',
        'no such time type': 'unsupported VPI delay time type',
        'negative': 'a delay is a finite number not below 0',
        'not a number': 'a delay is a finite number not below 0',
        'too large': 'a delay of 2^64 ticks or more has no time', 'no delay': None,
        'no descriptor': 'VPI delays need a delay descriptor with its array',
        'no array': 'VPI delays need a delay descriptor with its array'}


def refused():
    """The requests that no object takes, which change nothing."""
    objects = {'gate top.g': (NO_NUMBER, 'n=2: 1 2'),
               'path top.u 0': (FORMS['path'][1], 'n=2: 3 4'),
               'port top.u.a': (FORMS['port'][1], 'n=2: 0 0'),
               'check top.u 0': (FORMS['two'][1], 'n=2: 5 6')}
    asks, expected = [], []
    for name, (count, values) in objects.items():
        asks += [f'$refused("{name}");', f'$delays("{name}", 2, 0, 0, {REAL});']
        reasons = dict(FORM, **{'no delay': count})
        if name.startswith('check'):
            reasons['negative'] = (
                "a timing check's limit is not below 0, but the start offset of $nochange and, "
                'with negative timing checks, the limits of $setuphold and $recrem')
            reasons['not a number'] = 'a limit is a finite number'
            reasons['too large'] = 'a limit of 2^63 ticks or more has no time'
        expected += [name, *(f'  {k}: {v}' for k, v in reasons.items()), f'{name} {values}']
    asks.append(f'$set_delays("gate top.g", 1, 0, 0, {REAL}, "3");')
    expected.append('set gate top.g n=1: a primitive takes 2 or 3 delays')
    asks.append(f'$set_delays("path top.u 0", 1, 0, 1, {REAL}, "3 2 1");')
    expected.append('set path top.u 0 n=1 pulse: an error limit is below its reject limit')
    asks.append(f'$set_delays("path top.u 0", 1, 1, 1, {REAL}, "3 3 3 1 1 1 1 1 0");')
    expected.append('set path top.u 0 n=1 mtm pulse: an error limit is below its reject limit')
    source = SOURCES + '\n'.join([
        'module leaf(input a, b, output y);', '  buf (y, a);', '  specify', '    (a => y) = (3, 4);',
        '    $setuphold(posedge a, b, 5, 6);', '  endspecify', 'endmodule', 'module top;',
        '  wire a, b, y, n;', '  assign a = 0;', '  assign b = 0;', '  leaf u(a, b, y);',
        '  and #(1, 2) g(n, a, b);', '  initial begin', '    #1;', *('    ' + a for a in asks),
        '    $finish(0);', '  end', 'endmodule']) + '\n'
    return source, expected


def early():
    """The end of compilation: the run has no delays but those of checks yet, and
    the source gives those of the others that nothing changes."""
    later = 'are given from the start of simulation'
    path, port_, inter = ("a module path's delays " + later, "a port's delays " + later,
                          "a path's delays " + later)
    first = [('gate top.g', '1 2', "a primitive's delays are written from the start of simulation"),
             ('path top.u 0', path, path), ('check top.u 0', '5 6', 'done'),
             ('port top.u.a', port_, port_), ('assign top 0', '3 4', SOURCE),
             ('inter top.d.y top.u.a', inter, inter)]
    asks, expected = [], []
    for name, read, written in first:
        expected += [f'early {name}: {read}', f'early set {name}: {written}']
    for name, value in (('gate top.g', '1 2'), ('path top.u 0', '3 4'), ('check top.u 0', '7 8'),
                        ('port top.u.a', '0 0'), ('assign top 0', '3 4'),
                        ('inter top.d.y top.u.a', '0 0')):
        asks.append(f'$delays("{name}", 2, 0, 0, {REAL});')
        expected.append(f'{name} n=2: {value}')
    source = SOURCES + '\n'.join([
        'module from(output y);', '  assign y = 0;', 'endmodule',
        'module leaf(input a, b, output y);', '  buf (y, a);', '  specify', '    (a => y) = (3, 4);',
        '    $setuphold(posedge a, b, 5, 6);', '  endspecify', 'endmodule', 'module top;',
        '  reg early, b; wire a, y, n, m;', '  assign #(3, 4) m = b;', '  from d(a);',
        '  leaf u(a, b, y);', '  and #(1, 2) g(n, a, b);', '  initial begin', '    #1;',
        *('    ' + a for a in asks), '    $finish(0);', '  end', 'endmodule']) + '\n'
    return source, expected


def annotated():
    """32.9: what $sdf_annotate writes is one value, for each of the three, and
    a value that an application gave is no longer the one of the object."""
    sdf = '\n'.join([
        '(DELAYFILE (SDFVERSION "4.0") (DESIGN "top") (TIMESCALE 1ns)',
        '(CELL (CELLTYPE "leaf") (INSTANCE u)',
        '(DELAY (ABSOLUTE (IOPATH a y (1:2:3) (4:5:6)) (PORT a (2:3:4))))',
        '(TIMINGCHECK (SETUPHOLD b (posedge a) (3:4:5) (6:7:8))))',
        '(CELL (CELLTYPE "and") (INSTANCE g) (DELAY (ABSOLUTE (DEVICE (5:6:7) (7:8:9))))))']) + '\n'
    names = ('gate top.g', 'path top.u 0', 'check top.u 0', 'port top.u.a')
    first = ('1 2 3 4 5 6', '3 4 5 4 5 6', '5 6 7 6 7 8', '0 0 0 0 0 0')
    then = ('6 6 6 8 8 8', '2 2 2 5 5 5', '4 4 4 7 7 7', '3 3 3 3 3 3')
    asks, expected = [], []

    def read(values):
        for name, value in zip(names, values):
            asks.append(f'$delays("{name}", 2, 1, 0, {REAL});')
            expected.append(f'{name} n=2 mtm: {value}')

    read(first)
    asks.append('$sdf_annotate("t.sdf");')
    read(then)
    for name in names:
        asks.append(f'$set_delays("{name}", 2, 1, 0, {REAL}, "7 8 9 8 9 10");')
        expected.append(f'set {name} n=2 mtm: done')
    read(['7 8 9 8 9 10'] * 4)
    asks.append('$sdf_annotate("t.sdf");')
    read(then)
    source = SOURCES + '\n'.join([
        'module leaf(input a, b, output y);', '  buf (y, a);', '  specify',
        '    (a => y) = (3:4:5, 4:5:6);', '    $setuphold(posedge a, b, 5:6:7, 6:7:8);',
        '  endspecify', 'endmodule', 'module from(output y);', '  assign y = 0;', 'endmodule',
        'module top;', '  reg b; wire a, y, n;', '  from d(a);', '  leaf u(a, b, y);',
        '  and #(1:2:3, 4:5:6) g(n, a, b);', '  initial begin', '    #1;',
        *('    ' + a for a in asks), '    $finish(0);', '  end', 'endmodule']) + '\n'
    return {'design.sv': source, 't.sdf': sdf}, expected


def cases():
    seeds = itertools.count(1)
    for name in ('one', 'plain', 'parenthesis', 'name', 'sum'):
        for choice, member in MEMBERS.items():
            for option in (0, 1):
                source, expected = shown(name, next(seeds), member, option)
                yield (f'shown_{name}_{choice}{"_with" * option}', source, expected,
                       (f'--mintypmax={choice}', '--timing-checks=on', *[WITH] * option))
    for choice, member in MEMBERS.items():
        run = (f'--mintypmax={choice}', WITH)
        for name in ('and', 'not', 'bufif1', 'nmos', 'rnmos', 'comb'):
            for given in (0, 1, 2, 3):
                if given == 3 and name not in ('bufif1', 'nmos', 'rnmos'):
                    continue
                yield (f'{name}_{given}_{choice}', *primitive(name, next(seeds), member, given), run)
        for given in (1, 2, 3, 6, 12):
            yield (f'path_{given}_{choice}', *path(next(seeds), member, given), run[:1])
        for k in range(4):
            yield (f'check_{k}_{choice}', *check(next(seeds), member), run[:1])
        for sources, width in itertools.product((1, 2), (1, 3)):
            yield (f'port_{sources}_{width}_{choice}', *port(next(seeds), member, sources, width), run)
    yield ('together', *together(), (WITH,))
    yield ('terms', *terms(), ('--timing-checks=on',))
    yield ('refused', *refused(), (WITH,))
    yield ('early', *early(), (WITH,))
    yield ('annotated', *annotated())
