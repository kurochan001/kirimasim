#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The matrix of the objects of classes (VPI_SPEC.md, "Objects of classes";
IEEE 1800-2023 37.33, 37.61, 38.36.1): the kind of a member x the class that
declares it x the place of the variable that refers to the object, what makes
an object x where, and what ends one x who still refers to it.
tests/probes/vpi/class_objects.c prints what an application sees."""

# Each safe point collects, so that a run tells of an object as soon as the
# design has lost it.
OPTIONS = ('--collect=every-safe-point',)

# name: (declaration, the relations that give it, what describes it). One that
# has "{}" in its description has a full name.
KINDS = {
    'int': ('int {} = 5;', 'variables', 'IntVar 5'),
    'logic': ('logic [7:0] {};', 'variables', 'Reg xxxxxxxx'),
    'scalar': ('logic {} = 1\'bz;', 'variables', 'Reg z'),
    'bit': ('bit signed [3:0] {} = -3;', 'variables', 'BitVar 1101'),
    'wide': ('logic [69:0] {} = 70\'h3f_ffff_ffff_ffff_fff0;', 'variables',
             'Reg ' + '1' * 66 + '0000'),
    'real': ('real {} = 1.5;', 'variables', 'RealVar 1.5'),
    'string': ('string {} = "ab";', 'variables', 'StringVar ab'),
    'enum': ('state_t {} = BUSY;', 'variables', 'EnumVar 10'),
    'struct': ('pair_t {} = 4\'b10x1;', 'variables', 'StructVar 10x1'),
    'object': ('Other {} = new;', 'variables', 'ClassVar #3'),
    'null': ('Other {};', 'variables', 'ClassVar null'),
    'array': ('int {}[2] = \'{4, 5};', 'variables', 'RegArray [2] 4 5'),
    'matrix': ('bit [1:0] {}[2][1:0] = \'{\'{0, 1}, \'{2, 3}};', 'variables',
               'RegArray [4] 00 01 10 11'),
    'dynamic': ('int {}[] = \'{1, 2, 3};', 'variables', 'RegArray [3] 1 2 3'),
    'queue': ('int {}[$] = \'{6, 7};', 'variables', 'RegArray [2] 6 7'),
    'objects': ('Other {}[2];', 'variables', 'RegArray [2] null null'),
    'event': ('event {};', 'events', 'NamedEvent event'),
    'events': ('event {}[2];', 'arrays', 'NamedEventArray [2] event event'),
    'interface': ('virtual bus {} = top.b0;', 'variables interfaces',
                  'VirtualInterfaceVar top.b0'),
    'interfaces': ('virtual bus {}[1:0] = \'{top.b1, top.b0};', 'variables interfaces',
                   'RegArray [2] top.b1 top.b0'),
    'static': ('static int {} = 9;', 'variables', 'IntVar 9 {}'),
    'static_event': ('static event {};', 'events', 'NamedEvent event {}'),
    'const': ('const int {} = 7;', 'variables', 'IntVar 7 const'),
    'local': ('local int {} = 8;', 'variables', 'IntVar 8 local'),
    'protected': ('protected int {} = 8;', 'variables', 'IntVar 8 protected'),
    'rand': ('rand bit [3:0] {} = 1;', 'variables', 'BitVar 0001 rand'),
    'randc': ('randc bit [1:0] {} = 2;', 'variables', 'BitVar 10 randc'),
}
# The place of a variable: what declares it, what gives it the object, its
# name for an application and in the design, or None where only a frame has it.
PLACES = {
    'module': ('Base v;', 'v = o;', 'top.v', 'v'),
    'derived': ('Derived v;', 'void\'($cast(v, o));', 'top.v', 'v'),
    'element': ('Base v[2];', 'v[1] = o;', 'top.v[1]', 'v[1]'),
    'member': ('struct { int n; Base v; } s;', 's.v = o;', 'top.s.v', 's.v'),
    'package': ('', 'pkg::v = o;', 'pkg::v', 'pkg::v'),
    'interface': ('', 'b0.v = o;', 'top.b0.v', 'b0.v'),
    'property': ('Holder h = new;', 'h.v = o;', 'top.h.v', 'h.v'),
    'deep': ('Holder h = new;', 'h.next = new; h.next.v = o;', 'top.h.next.v', 'h.next.v'),
    'elements': ('Holder h = new;', 'h.w[1] = o;', 'top.h.w[1]', 'h.w[1]'),
    'static': ('', 'Holder::s = o;', 'top.Holder::s', 'Holder::s'),
    'block': ('', 'begin : named static Base v; v = o; {} end', 'top.named.v', 'v'),
}
COMMON = '''package pkg;
class Root;
int id = 3;
endclass
Root v;
endpackage
interface bus;
pkg::Root v;
logic [3:0] d = 4'b0110;
function int f(); return 1; endfunction
endinterface
module top;
import pkg::Root;
bus b0();
bus b1();
typedef enum bit [1:0] {IDLE = 1, BUSY} state_t;
typedef struct packed { logic [1:0] a, b; } pair_t;
class Other;
int id = 3;
endclass
'''


def design(classes, items, body):
    return '\n'.join([COMMON + '\n'.join(classes), 'Base o;', *items, 'initial', 'begin', *body,
                      'end', 'endmodule', ''])


def described(name, text, owner):
    return f'  {name} ' + text.replace('{}', f'top.{owner}::{name}')


def classes_of(base, derived):
    """The classes of a design: the class of the variable in a package or an
    interface knows nothing of the member."""
    return ['class Base extends Root;', *base, 'function new(int n); id = n; endfunction',
            'endclass', 'class Derived extends Base;', *derived,
            'function new(int n); super.new(n); endfunction', 'endclass',
            'class Holder;', 'Holder next;', 'Base v, w[2];', 'static Base s;', 'endclass']


def members():
    for kind, (declaration, relations, text) in KINDS.items():
        for where in ('own', 'inherited', 'derived', 'both'):
            base = [declaration.replace('{}', 'm', 1)] if where != 'derived' else []
            derived = [declaration.replace('{}', 'm', 1)] if where in ('derived', 'both') else []
            made = 'Base' if where == 'own' else 'Derived'
            seen = [described('m', text, name) for name, own in (('Base', base),
                                                                 ('Derived', derived)) if own]
            items = {'variables': ['  id IntVar 4']}
            for relation in relations.split():
                shown = seen
                if kind == 'interfaces' and relation == 'interfaces':
                    # Each element (37.33, detail 7).
                    shown = [f'  m[{i}] VirtualInterfaceVar top.b{i} element' for _ in seen
                             for i in (1, 0)]
                items[relation] = items.get(relation, []) + shown
            shown = [f'object {made}#4']
            for relation in ('variables', 'events', 'arrays', 'interfaces'):
                if relation in items:
                    shown += [f' {relation}:', *items[relation]]
            for relation in ('methods', 'scopes'):
                shown += [f' {relation}:', f'  new Function of {made}']
            for place, (item, give, path, name) in PLACES.items():
                if place == 'derived' and made == 'Base':
                    continue
                # The declared class of the variable says what a name behind it is.
                declared = ('Root' if place in ('package', 'interface') else
                            'Derived' if place == 'derived' else 'Base')
                lines = [path + ' ' + shown[0], *shown[1:]]
                if declared == 'Root' or (declared == 'Base' and not base):
                    lines.append(f'{path}.m absent')
                else:
                    owner = declared if where == 'both' else 'Derived' if where == 'derived' \
                        else 'Base'
                    lines.append(f'{path}.m ' + described('m', text, owner)[2:])
                lines.append(f'{path}.id id IntVar 4')
                ask = f'$members("{path}", {name}); $field("{path}.m"); $field("{path}.id");'
                body = [f'begin automatic {made} x = new(4); o = x; end',
                        give.replace('{}', ask) if '{}' in give else give + ' ' + ask]
                yield (f'{kind}_{where}_{place}', design(classes_of(base, derived), [item], body),
                       lines)


def overriding():
    """A method and a constraint of a derived class with the name of one of its
    base are what its objects have (8.20, 18.5.2), and what a class is a
    specialization of gives the values of its parameters."""
    base = ['rand bit [3:0] a, b;', 'constraint c { a < 4; }', 'constraint d { b < 4; }',
            'virtual function int f(); return 1; endfunction', 'task t(); endtask',
            'static function int g(); return 1; endfunction']
    derived = ['constraint c { a > 4; }', 'virtual function int f(); return 2; endfunction',
               'task u(); endtask']
    for made in ('Base', 'Derived'):
        for off in ('', 'o.a.rand_mode(0);', 'o.c.constraint_mode(0);', 'o.rand_mode(0);',
                    'o.constraint_mode(0);'):
            quiet = {'a': 'a.' in off or off == 'o.rand_mode(0);', 'b': off == 'o.rand_mode(0);',
                     'c': 'constraint' in off, 'd': off == 'o.constraint_mode(0);'}
            constraints = ['c', 'd'] if made == 'Base' else ['d', 'c']
            routines = ['f Function of Base', 't Task of Base', 'g Function of Base',
                        'new Function of Base']
            if made == 'Derived':
                routines = ['t Task of Base', 'g Function of Base', 'f Function of Derived',
                            'u Task of Derived', 'new Function of Derived']
            lines = [f'top.o object {made}#4', ' variables:', '  id IntVar 4',
                     *(f'  {name} BitVar 0000 rand' + ('-off' if quiet[name] else '')
                       for name in 'ab'), ' methods:', *('  ' + r for r in routines),
                     ' constraints:',
                     *(f'  {name}' + (' off' if quiet[name] else '') for name in constraints),
                     ' scopes:', *('  ' + r for r in routines)]
            name = (off.replace('o.', '').split('(')[0].replace('.', '_') or 'on')
            yield (f'overriding_{made}_{name}',
                   design(classes_of(base, derived), [f'{made} x;'],
                          ['x = new(4); o = x;', off, '$members("top.o", o);']), lines)
    # A static constraint is off in every object of its class and of the derived
    # ones, through whichever it was turned off (18.5.10).
    for made in ('Base', 'Derived'):
        for off in ('', 'o.c.constraint_mode(0);', 'p.c.constraint_mode(0);',
                    'p.constraint_mode(0);'):
            lines = [f'top.o object {made}#4', ' variables:', '  id IntVar 4', '  a BitVar 0000 rand',
                     ' methods:', f'  new Function of {made}', ' constraints:',
                     *(f'  {name}' + (' off' if off and name == 'c' else '')
                       for name in (('c', 'd') if made == 'Base' else ('d', 'c'))),
                     ' scopes:', f'  new Function of {made}']
            name = off.split('(')[0].replace('.', '_') or 'on'
            yield (f'static_{made}_{name}',
                   design(classes_of(['rand bit [3:0] a;', 'static constraint c { a < 4; }',
                                      'constraint d { a < 9; }'],
                                     ['static constraint c { a > 4; }']),
                          [f'{made} x;', 'Base p = new(5);'],
                          ['x = new(4); o = x;', off, '$members("top.o", o);']), lines)
    items = ['class Sized #(int N = 2, type T = int) extends Root;', 'localparam M = N + 1;',
             'T v = T\'(N);', 'static T s = T\'(N);', 'endclass', 'Sized#(5, byte) five = new;',
             'Sized two = new;']
    for path, size, kind, value in (('five', 5, 'ByteVar', '00000101'), ('two', 2, 'IntVar', '2')):
        yield (f'parameters_{path}',
               design(classes_of([], []), items, [f'$field("top.{path}.v"); $field("top.{path}.id");']),
               [f'top.{path}.v v {kind} {value}', f'top.{path}.id id IntVar 3'])
    # No object, no member: also of what every object of the class shares.
    shared = ['static int s = 5;', 'function int f(); return 1; endfunction',
              'constraint c { id > 0; }']
    for member in ('id', 's', 'f', 'c', 'none'):
        yield (f'nothing_{member}',
               design(classes_of(shared, []), [], [f'$field("top.o.{member}");']),
               [f'top.o.{member} absent'])


def writing():
    """What an application writes, the design reads, and the other way round."""
    for kind, value, printed in (
            ('int', '1' * 32, '-1'), ('logic', '1010x0z1', '1010x0z1'), ('scalar', 'x', 'x'),
            ('bit', '0110', '6'), ('wide', '1' + '0' * 69, '1' + '0' * 69), ('real', '2.25', '2.25'),
            ('enum', '01', 'IDLE'), ('struct', '01z0', '01z0'), ('static', '101', '5'),
            ('local', '110', None), ('rand', '1001', '9')):
        declaration, _, text = KINDS[kind]
        form = {'real': '%g', 'enum': '%p', 'logic': '%b', 'scalar': '%b', 'wide': '%b',
                'struct': '%b'}.get(kind, '%0d')
        shown = {'int': '-1', 'static': '5', 'local': '6'}.get(
            kind, value.rjust(8, '0') if kind == 'logic' else value)
        suffix = text.split(' ', 2)[2:] if kind != 'wide' else []
        after = f'm {text.split()[0]} {shown}' + ''.join(' ' + s for s in suffix)
        after = after.replace('{}', 'top.Base::m')
        body = ['o = new(4);', f'$set("top.o.m", "{value}"); $field("top.o.m");']
        lines = ['top.o.m ' + after]
        if printed is not None:
            body.append(f'$display("{form}", o.m);')
            lines.append(printed)
        yield (f'write_{kind}', design(classes_of([declaration.replace('{}', 'm', 1)], []), [], body),
               lines)
    parts = [('arr[1]', '101', 'int arr[2];', 'arr[1]', '5'), ('v[2]', '1', 'logic [3:0] v = 0;', 'v', '4'),
             ('p.b', '11', 'pair_t p = 0;', 'p', '3')]
    for path, value, declaration, name, printed in parts:
        yield (f'write_part_{name[0]}', design(classes_of([declaration], []), [],
                                               ['o = new(4);', f'$set("top.o.{path}", "{value}");',
                                                f'$display("%0d", o.{name});']), [printed])


def changing():
    """38.36.1: a callback on the value of a member hears of each change until
    the object goes."""
    rows = (('int', 'o.m = 6; #1 o.m = 6; #1 o.m = 7;', ['6', '7']),
            ('logic', "o.m = 8'h0f; #1 o.m[7] = 1'bx;", ['00001111', 'x0001111']),
            ('bit', 'o.m++;', ['1110']), ('real', 'o.m = 2.5; o.m = 2.5;', ['2.5']),
            ('object', 'o.m = null; #1 o.m = null; o.m = new; o.m.id = 5;', ['null', '#3']),
            ('rand', 'void\'(o.randomize() with { m == 9; });', ['1001']),
            ('static', 'Base::m = 4;', ['4']), ('enum', 'o.m = IDLE;', ['01']),
            ('struct', "o.m.b = 0;", ['1000']),
            # An event has no value: each trigger is told (15.5.1).
            ('event', '-> o.m; #1 -> o.m;', ['event', 'event']))
    for kind, change, values in rows:
        declaration = KINDS[kind][0].replace('{}', 'm', 1)
        for how in ('here', 'other', 'gone'):
            body = ['o = new(4);', '$watch("top.o.m");']
            # Another object of the class has its own members.
            if how == 'other':
                body += ['x = o;', 'o = new(5);']
                expected = [] if kind != 'static' else ['top.o.m: ' + v for v in values]
            else:
                expected = ['top.o.m: ' + v for v in values]
            body.append(change)
            if how == 'gone':
                body += ['#1 o = null;', '#1 o = new(6);', '#1;', change]
                if kind == 'static':
                    continue
            yield (f'change_{kind}_{how}', design(classes_of([declaration], []), ['Base x;'], body),
                   expected)
    for kind in ('string', 'array', 'dynamic', 'interface'):
        yield (f'change_{kind}_refused',
               design(classes_of([KINDS[kind][0].replace('{}', 'm', 1)], []), [],
                      ['o = new(4);', '$watch("top.o.m");']), ['top.o.m refused'])


def lives():
    """What makes an object, and what ends it. $hear("top.o") hears of the
    objects of Base, not of those of Derived (38.36.1)."""
    made = lambda *ids: [f'made Base#{n}' for n in ids]
    lost = lambda *ids: [f'reclaimed Base#{n}' for n in ids]
    make = {
        'new': ('o = new(4);', made(4)),
        'twice': ('o = new(4); o = new(5);', made(4, 5) + lost(4)),
        'copy': ('x = new(4); o = new x;', made(4, 4) + lost(4)),
        'derived': ('begin automatic Derived d = new(4); o = d; end', []),
        'function': ('o = make(4);', made(4)),
        'inner': ('begin automatic Outer u = new; o = u.b; end', made(7)),
        'array': ('foreach (a[i]) a[i] = new(i); o = a[1];', made(0, 1) + lost(0)),
        'fork': ('fork begin #1 o = new(4); end begin #2 o = new(5); end join',
                 made(4, 5) + lost(4)),
        'loop': ('repeat (3) o = new(4);', made(4, 4, 4) + lost(4, 4)),
        'queue': ('begin automatic Base q[$]; x = new(4); q.push_back(x); '
                  'o = q.pop_front(); end',
                  made(4)),
        'typed': ('o = Derived::new(4);', []),
    }
    items = ['Base x;', 'Base a[2];', 'class Outer;', 'Base b = new(7);', 'endclass',
             'function automatic Base make(int n);', 'make = new(n);', 'endfunction']
    for name, (statement, lines) in make.items():
        yield (f'made_by_{name}',
               design(classes_of([], []), items,
                      ['$hear("top.o");', statement, 'x = o; a[0] = o; a[1] = o;',
                       '#1 $display("end");']), [*lines, 'end'])
    end = {
        'null': 'o = null;',
        'another': 'o = new(5);',
        'scope': 'hold;',
        'cycle': 'o.peer = o; o = null;',
        'pair': 'o.peer = new(5); o = null;',
        'holder': 'hold_in_another;',
        'kept': 'x = o; o = null;',
        'finish': '$finish(0);',
    }
    for name, statement in end.items():
        lines = [] if name == 'kept' else ['reclaimed Base#4', 'own reclaimed Base#4',
                                           'own gone Base#4']
        if name == 'pair':
            lines.append('reclaimed Base#5')
        for hold in (False, True):
            left = 'object property bit constraint iterator' if name == 'kept' else ''
            body = ['o = new(4);', '$hear("top.o");', '$mourn("top.o");',
                    *(['$retain("top.o");'] if hold else []), '#1;', statement, '#1;',
                    *(['$left;'] if hold else []), '#1 $display("end");']
            shown = [*(made(5) if name in ('another', 'pair') else []), *lines,
                     *([('left: ' + left).rstrip()] if hold else []), 'end']
            yield (f'ended_by_{name}' + ('_held' if hold else ''),
                   design(classes_of(['Base peer;', 'rand bit a;', 'constraint c { a; }'], []),
                          ['Base x;', 'task automatic hold();', 'automatic Base b = o;',
                           'o = null;', '#1;', 'endtask', 'task automatic hold_in_another();',
                           'automatic Holder h = new;', 'h.v = o;', 'o = null;', '#1;', 'endtask'],
                          body), [] if name == 'finish' else shown)


def unheard():
    """Handles end also when no callback asks for the end of the object."""
    for name, statement, left in (('null', 'o = null;', ''), ('another', 'o = new(5);', ''),
                                  ('kept', 'x = o; o = null;',
                                   ' object property bit constraint iterator')):
        yield (f'unheard_{name}',
               design(classes_of(['rand bit a;', 'constraint c { a; }'], []), ['Base x;'],
                      ['o = new(4);', '$retain("top.o");', '#1;', statement, '#1 $left;']),
               ['left:' + left])


def prefixes():
    """37.61: what is before the name in the source."""
    items = ['Holder h = new;', 'virtual bus vi;', 'pair_t p;', 'logic clk, q;', 'logic [3:0] w;',
             'clocking cb @(posedge clk); input q, w; endclocking', 'int i = 1;']
    base = ['logic [7:0] f;', 'int a[2];', 'pair_t s;', 'static int n;', 'event e;',
            'function int g(); return 1; endfunction']
    rows = [('o.f', 'o ClassVar'), ('o.f[2]', 'o ClassVar'), ('o.f[5:2]', 'o ClassVar'),
            ('o.f[2+:3]', 'o ClassVar'), ('o.a[1]', 'o ClassVar'), ('o.a[i]', 'o ClassVar'),
            ('o.s.a', 'o ClassVar'), ('o.s.a[1]', 'o ClassVar'), ('h.v.f', 'h.v ClassVar'),
            ('h.next.v.id', 'h.next.v ClassVar'), ('vi.d', 'vi VirtualInterfaceVar'),
            ('vi.d[2]', 'vi VirtualInterfaceVar'), ('vi.f()', 'vi VirtualInterfaceVar'),
            ('o.g()', 'o method of ClassVar'), ('cb.q', 'cb ClockingBlock'),
            ('cb.w[1]', 'cb ClockingBlock'), ('cb.w[2:1]', 'cb ClockingBlock'), ('p.a', None),
            ('n', None), ('q', None), ('b0.d[2]', None), ('b0.d[2:1]', None)]
    for i, (text, prefix) in enumerate(rows):
        yield (f'prefix_{i}',
               design(classes_of(base, []), items,
                      ['o = new(4); h.v = o; h.next = new; h.next.v = o; vi = b0;',
                       f'$given({"o.n" if text == "n" else text});']),
               [f'{text} behind ' + (f'{prefix} actual' if prefix else 'nothing')])
        # Using a null virtual interface ends the run (25.9).
        if prefix and not text.startswith(('cb.', 'vi.d')):
            yield (f'prefix_{i}_null',
                   design(classes_of(base, []), items, ['h.next = new;', f'$given({text});']),
                   [f'{text} behind {prefix} none'])


def compared():
    """Two objects of a class are not one, nor is what they have."""
    for name, change, shown in (('two', 'x = new(4);', ''),
                                ('one', 'x = o;', ' object property constraint')):
        yield (f'compared_{name}',
               design(classes_of(['rand bit a;', 'constraint c { a; }'], []), ['Base x;'],
                      ['o = new(4);', change, '$apart("top.o", "top.x");']), ['same:' + shown])
    for name, right, shown in (('element', 'o.q', 'same'), ('queue', 'o.r', 'different'),
                               ('element_of_two', 'x.q', 'different')):
        yield (f'compared_{name}',
               design(classes_of(['int q[$] = \'{1};', 'int r[$] = \'{1};'], []), ['Base x;'],
                      ['o = new(4);', 'x = new(4);', f'$elements("top.o.q", "top.{right}");']),
               [shown])


def refused():
    yield ('refused', design(classes_of(['event e;', 'const int k = 1;'], []), [],
                             ['o = new(4);', '$refuse("top.o");', '#2 $display("%0d", o.id);']),
           ['12 refused', '4'])


def cases():
    for make in (members, overriding, writing, changing, lives, unheard, prefixes, compared, refused):
        yield from make()
