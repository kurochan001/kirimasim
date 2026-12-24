#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The matrix of classes of VPI (VPI_SPEC.md, "Classes and constraints"):
what a class declares x where the class is declared.

A class is a list of declarations. Its source and what an application must
find in its definition and in each specialization come from the same list
(IEEE 1800-2023 37.31, 37.32, 37.34, 37.38). tests/probes/vpi/classes.c asks
for them."""

# The relations in the order in which the application asks them.
ORDER = ['parameter', 'typedef', 'property', 'event', 'events', 'method', 'constraint', 'scope',
         'virtual interface', 'class']


class Class:
    """One class: its source, and what each relation finds in it."""

    def __init__(self, name, ports='', extends='', virtual=False):
        self.name, self.virtual, self.derived = name, virtual, []
        self.head = f'{"virtual " if virtual else ""}class {name} {ports}{extends};'
        self.before, self.tail, self.base, self.items = '', [], None, []
        self.source, self.specializations = [], [('', '', {})]

    def add(self, relation, name, source='', definition='', special=None, scope=False):
        """`special` differs from the definition in a specialization; it may
        be a function of the values of the parameters."""
        self.items.append((relation, name, definition,
                           definition if special is None else special))
        if scope:
            self.items.append(('scope', name, '', ''))
        if source:
            self.source.append(source)

    def text(self):
        return '\n'.join([self.head, *self.source, 'endclass', *self.tail])

    def view(self, special, values=None):
        out = []
        for relation in ORDER:
            for found, name, definition, given in self.items:
                if found != relation or (given if special else definition) is None:
                    continue
                more = definition if not special else given(values) if callable(given) else given
                out.append(f'  {relation} {name}{" " + more if more else ""}')
        return out

    def lines(self, path, scope):
        extends = f' extends {self.base[0]} ({self.base[1]})' if self.base else ''
        out = [f'{path}{self.name} virtual {int(self.virtual)} in {scope} with '
               f'{sum(item[0] == "constraint" for item in self.items)} constraints{extends} derived' +
               ''.join(' ' + d for d in self.derived), *self.view(False)]
        for given, base, values in self.specializations:
            out.append(f' {self.name}{given}{" extends " + base if base else ""}')
            out += self.view(True, values)
        return out


def prop(kind, rand=1, vis=1, const=0, static=0, more='', value=None):
    base = f'vpi{kind} rand {rand} vis {vis} const {const} static {static}'
    if kind != 'IntVar':
        return dict(definition=base + more)
    return dict(definition=f'{base} value unknown',
                special=f'{base} value {value if static else "unknown"}')


def properties(add):
    c = Class('box')
    c.add('property', 'plain', 'int plain = 3;', **prop('IntVar'))
    c.add('property', 'r', 'rand int r;', **prop('IntVar', rand=2))
    c.add('property', 'rc', 'randc bit [1:0] rc;', **prop('BitVar', rand=3))
    c.add('property', 'own', 'local logic [3:0] own;', **prop('Reg', vis=3))
    c.add('property', 'kin', 'protected string kin;', **prop('StringVar', vis=2))
    c.add('property', 'fixed', 'const int fixed = 8;', **prop('IntVar', const=1))
    c.add('property', 'one', 'static int one = 41;', **prop('IntVar', static=1, value=41))
    c.add('property', 'self', 'box self;', **prop('ClassVar', more=' of box'))
    c.add('property', 'list', 'int list [3];', **prop('RegArray'))
    c.add('property', 'wait_for', 'int wait_for [$];', **prop('RegArray'))
    c.add('event', 'e', 'event e;', **prop('NamedEvent'))
    c.add('events', 'es', 'event es [2];', **prop('NamedEventArray'))
    add(c)


def methods(add):
    c = Class('box', virtual=True)

    def method(name, source, kind='Function', vis=1, virtual=0, outside=0, ports=''):
        c.add('method', name, source,
              f'vpi{kind} vis {vis} virtual {virtual} outside {outside} ({ports})', scope=True)

    method('new', 'function new(int a); endfunction', ports='vpiInput a;')
    method('f', 'function int f(input int a, output int b); b = a; return a; endfunction',
           ports='vpiInput a;vpiOutput b;')
    method('t', 'task t(ref int a); endtask', 'Task', ports='vpiRef a;')
    method('v', 'virtual function void v(); endfunction', virtual=1)
    method('s', 'static function void s(); endfunction')
    method('own', 'local function void own(); endfunction', vis=3)
    method('kin', 'protected task kin(); endtask', 'Task', vis=2)
    method('out', 'extern function int out(inout int x);', outside=1, ports='vpiInout x;')
    method('later', 'extern virtual task later();', 'Task', virtual=1, outside=1)
    method('must', 'pure virtual function void must();', virtual=1)
    c.tail += ['function int box::out(inout int x); return x; endfunction',
               'task box::later(); endtask']
    add(c)


def written(text):
    """The source of constraints whose sets have no `;` after the last item,
    which a set of a distribution must not have."""
    out, depth, last = '', [], ''
    for at, letter in enumerate(text):
        if letter == '{':
            depth.append(text[:at].endswith('dist '))
        elif letter == '}':
            weights = depth.pop()
            if not weights and last not in '{}':
                out += ';'
            elif not weights and last == '}' and closed:
                out += ';'
            closed = weights
        elif letter == ';' and last == '}' and not closed:
            last = letter
            continue  # Nothing follows the closing brace of a set.
        out += letter
        if letter != ' ':
            last = letter
    return out + (';' if out and (last != '}' or closed) else '')


def constraints(add):
    c = Class('box', virtual=True)
    for name, width in (('a', ''), ('b', ''), ('c', '')):
        c.add('property', name, f'rand int {name};', **prop('IntVar', rand=2))
    c.add('property', 'arr', 'rand int arr [3];', **prop('RegArray', rand=2))
    c.add('property', 'grid', 'rand int grid [2][3];', **prop('RegArray', rand=2))
    rows = [('plain', 'a < 10; b > a'), ('gentle', 'soft a == 1; b != 2'),
            ('order', 'solve a before b, c; solve b before c'),
            ('drop', 'disable soft a'),
            ('weights', 'a dist {1 := 2, [2:3] :/ 4, default :/ 5}; '
                        'soft b dist {7 := 1}'),
            ('implied', 'a == 1 -> {b > 2; c < 3}'),
            ('chosen', 'if (a == 1) {b > 2} else {b < 3; c == 4}; if (b == 1) {c == 5}'),
            ('nested', 'if (a == 1) {if (b == 1) {c > 1} else {c > 2}} else '
                       '{a == 2 -> {b == 3}}'),
            ('each', 'foreach (arr[i]) {arr[i] > 0; arr[i] < 9}'),
            ('skipped', 'foreach (grid[, j]) {grid[1][j] < 9}'),
            ('empty', '')]

    for name, text in rows:
        c.add('constraint', name, f'constraint {name} {{ {written(text)} }}',
              f'static 0 virtual 0 outside 0 {{{text}}}')
    # 18.5.3: a value without a weight has := 1.
    c.add('constraint', 'bare', 'constraint bare { a dist {4, 5 := 2}; }',
          'static 0 virtual 0 outside 0 {a dist {4 := 1, 5 := 2}}')
    c.add('constraint', 'fixed', 'static constraint fixed { a > 0; }',
          'static 1 virtual 0 outside 0 {a > 0}')
    c.add('constraint', 'must', 'pure constraint must;', 'static 0 virtual 1 outside 0 {}')
    c.add('constraint', 'out', 'extern constraint out;', 'static 0 virtual 0 outside 1 {c != 0}')
    c.add('constraint', 'last', 'constraint last { c != 9; }',
          'static 0 virtual 0 outside 0 {c != 9}')
    c.tail.append('constraint box::out { c != 0; }')
    add(c)


def parameters(add):
    """The specializations are the default one, one by position, one by name
    and one through a typedef."""
    c = Class('box', '#(int W = 4, type T = int, int K = 1)')
    c.add('parameter', 'W', '', 'local 0 = unknown', lambda v: f'local 0 = {v["W"]}')
    c.add('parameter', 'T', '', 'local 0')
    c.add('parameter', 'K', '', 'local 0 = unknown', lambda v: f'local 0 = {v["K"]}')
    c.add('parameter', 'D', 'localparam int D = W * 2;', 'local 1 = unknown',
          lambda v: f'local 1 = {2 * v["W"]}')
    c.add('parameter', 'E', 'parameter int E = 6;', 'local 1 = unknown', 'local 1 = 6')
    c.add('property', 'one', 'static int one = W + 1;', **prop('IntVar', static=1))
    relation, name, definition, _ = c.items[-1]
    c.items[-1] = (relation, name, definition,
                   lambda v: definition.replace('unknown', str(v['W'] + 1)))
    kinds = {'int': 'vpiIntTypespec', 'byte': 'vpiByteTypespec', 'string': 'vpiStringTypespec'}
    c.specializations = [(f' #(W={w}, T={kinds[t]}, K={k})', '', {'W': w, 'K': k})
                         for w, t, k in ((4, 'int', 1), (7, 'byte', 3), (8, 'string', 1),
                                         (9, 'int', 1))]
    user = Class('user', '#(int N = 3)')
    user.add('parameter', 'N', '', 'local 0 = unknown', 'local 0 = 3')
    user.add('typedef', 'short_t', 'typedef box#(8, string) short_t;',
             'box #(W=8, T=vpiStringTypespec, K=1)')
    for name, source, written, made in (
            ('usual', 'box usual;', 'W=4, T=vpiIntTypespec, K=1',
             'W=4, T=vpiIntTypespec, K=1'),
            ('placed', 'box#(N + 4, byte, N) placed;', 'W=N + 4, T=vpiByteTypespec, K=N',
             'W=7, T=vpiByteTypespec, K=3'),
            ('named', 'box#(.W(N * 3)) named;', 'W=N * 3, T=vpiIntTypespec, K=1',
             'W=9, T=vpiIntTypespec, K=1'),
            ('called', 'short_t called;', 'W=8, T=vpiStringTypespec, K=1',
             'W=8, T=vpiStringTypespec, K=1')):
        user.add('property', name, source, prop('ClassVar', more=f' of box #({written})')['definition'],
                 prop('ClassVar', more=f' of box #({made})')['definition'])
    user.specializations = [(' #(N=3)', '', {})]
    add(c)
    add(user, 'user first;')


def inheritance(add):
    base = Class('base', '#(int W = 2)')
    base.add('parameter', 'W', '', 'local 0 = unknown', lambda v: f'local 0 = {v["W"]}')
    base.add('property', 'a', 'int a;', **prop('IntVar'))
    base.add('method', 'new', 'function new(int s, int u = 1); a = s; endfunction',
             'vpiFunction vis 1 virtual 0 outside 0 (vpiInput s;vpiInput u;)', scope=True)
    base.derived = ['chained', 'clause', 'passed']
    base.specializations = [(' #(W=2)', '', {'W': 2}), (' #(W=6)', '', {'W': 6})]
    chained = Class('chained', extends=' extends base')
    chained.base = ('base #(W=2)', 'v, 5')
    chained.add('method', 'new', 'function new(int v); super.new(v, 5); endfunction',
                'vpiFunction vis 1 virtual 0 outside 0 (vpiInput v;)', scope=True)
    chained.add('constraint', 'low', 'constraint low { a > 0; }',
                'static 0 virtual 0 outside 0 {a > 0}')
    chained.derived = ['third']
    chained.specializations = [('', 'base #(W=2)', {})]
    clause = Class('clause', extends=' extends base#(6)(9, 8)')
    clause.base = ('base #(W=6)', '9, 8')
    clause.specializations = [('', 'base #(W=6)', {})]
    passed = Class('passed', '#(int N = 3)', ' extends base#(N * 2)(N)')
    passed.base = ('base #(W=N * 2)', 'N, 1')
    passed.add('parameter', 'N', '', 'local 0 = unknown', 'local 0 = 3')
    passed.specializations = [(' #(N=3)', 'base #(W=6)', {})]
    third = Class('third', extends=' extends chained')
    third.base = ('chained', '4')
    third.add('method', 'new', 'function new(); super.new(4); endfunction',
              'vpiFunction vis 1 virtual 0 outside 0 ()', scope=True)
    third.specializations = [('', 'chained', {})]
    for c in (base, chained, clause, passed):
        add(c)
    add(third, 'passed used;')


def nested(add):
    c = Class('box')
    inner = Class('inner')
    inner.add('property', 'x', 'int x;', **prop('IntVar'))
    c.add('typedef', 'alias_t', '', 'inner')
    c.add('property', 'i', '', **prop('ClassVar', more=' of inner'))
    c.items.append(('scope', 'inner', '', None))
    # 37.32 gives a specialization no classes of its own.
    c.items.append(('class', 'inner', '', None))
    c.source.append(inner.text() + '\ntypedef inner alias_t; alias_t i;')
    add(c)
    add(inner, source=False, within='box')


def shared(add):
    """A class in one with parameters has one definition, and as many
    specializations as that one."""
    c = Class('box', '#(int N = 2)')
    c.add('parameter', 'N', '', 'local 0 = unknown', lambda v: f'local 0 = {v["N"]}')
    inner = Class('inner')
    inner.add('property', 'x', 'logic [N-1:0] x;', **prop('Reg'))
    inner.add('method', 'f', 'function void f(); endfunction',
              'vpiFunction vis 1 virtual 0 outside 0 ()', scope=True)
    c.items.append(('scope', 'inner', '', None))
    c.items.append(('class', 'inner', '', None))
    c.source.append(inner.text())
    c.specializations = [(' #(N=2)', '', {'N': 2}), (' #(N=5)', '', {'N': 5})]
    inner.specializations *= 2
    add(c, 'box two; box#(5) five;')
    add(inner, source=False, within='box')


def interfaces(add):
    """37.32, detail 11: a specialization gives each element of its arrays of
    virtual interfaces; the definition gives none (37.12, detail 7)."""
    c = Class('box')
    c.before = 'interface bus; logic d; endinterface'
    c.add('property', 'one', 'virtual bus one;', **prop('VirtualInterfaceVar'))
    c.add('property', 'fixed', 'static virtual bus fixed;', **prop('VirtualInterfaceVar', static=1))
    c.add('property', 'two', 'virtual bus two [1:0];', **prop('RegArray'))
    for name in ('one', 'fixed', 'two[1]', 'two[0]'):
        c.items.append(('virtual interface', name, None, 'of bus'))
    add(c)


def builtin(add):
    c = Class('box')
    for name, source in (('mailbox', 'mailbox m;'), ('semaphore', 'semaphore s;'),
                         ('process', 'process p;')):
        c.add('property', source.split()[1][:-1], source,
              **prop('ClassVar', more=f' of vpi{name.capitalize()}Class'))
    add(c)


CONTENTS = [properties, methods, constraints, parameters, inheritance, nested, shared, interfaces, builtin]
# where: the text before and after the classes, the path to a class and the
# name of its scope.
PLACES = {'module': ('', '', 'top.', 'top'),
          'interface': ('interface held;', 'endinterface', 'top.u.', 'top.u'),
          'program': ('program held;', 'endprogram', 'top.u.', 'top.u'),
          'package': ('package pack;', 'endpackage', 'pack::', 'pack::'),
          'unit': ('', '', '$unit::', '$unit::'),
          'generate': ('if (1) begin : g', 'end', 'top.g.', 'top.g'),
          'class': ('class outer;', 'endclass', 'top.outer::', 'top.outer')}


def cases():
    for content in CONTENTS:
        for place, (head, tail, path, scope) in PLACES.items():
            classes, extra, later = [], [], []

            def add(c, use='', source=True, within=''):
                classes.append((c, within))
                extra.append(use)
                if source:
                    later.extend(c.tail)
                    c.tail = []

            content(add)
            text = []
            for (c, within), use in zip(classes, extra):
                if not within:
                    text.append(c.text())
                if use and place != 'class':
                    text.append(use)
            if place == 'class' and any(extra):
                text += [use for use in extra if use]
            # 8.24: a body is in the scope of the class that has it.
            outside = [line.replace('box::', 'outer::box::') if place == 'class' else line
                       for line in later]
            if place == 'class' and outside:
                continue  # A class in a class has no bodies outside (8.24).
            body = '\n'.join([head, *text, *([] if place == 'class' else outside), tail])
            wide = place in ('interface', 'program', 'package', 'unit')
            names = [f'{path}{within + "::" if within else ""}{c.name}' for c, within in classes]
            probe = f'initial #1 $classes({", ".join(chr(34) + n + chr(34) for n in names)});'
            unit = 'held u();' if place in ('interface', 'program') else ''
            if place == 'package':
                unit = 'import pack::*;'
            before = [c.before for c, _ in classes if c.before]
            design = '\n'.join(before + ([body] if wide else []) + ['module top;', unit] +
                               ([] if wide else [body]) + [probe, 'endmodule', ''])
            lines = []
            for c, within in classes:
                lines += c.lines(f'{path}{within + "::" if within else ""}',
                                 f'{path}{within}' if within else scope)
            yield f'{content.__name__}_in_{place}', design, lines
