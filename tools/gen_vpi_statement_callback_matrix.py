#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The matrix of the callbacks on statements (VPI_SPEC.md, "Callbacks on
statements"; IEEE 1800-2023 38.36.1): kind of statement x container x object of
the callback, and what a callback does.

A design is a tree of statements. Its source and what the application must be
told come from the same tree: each kind says here, from Table 38-6, when a
callback on it is called, and this file runs the tree by itself.
tests/probes/vpi/statement_callbacks.c prints what an application is told."""
import re


class Jump(Exception):
    """A statement that ends more than itself: break, continue or return."""


class Run:
    """The state of a run: the variables, and the lines that callbacks print.
    A statement runs as a generator. It yields a number to wait for so long, a
    function to wait until that is true, or a list of threads to start."""

    def __init__(self, told=None):
        self.time, self.v, self.lines = 0, {'n': 0, 'm': 0, 'k': 0, 'clk': 0}, []
        self.told, self.then = told or (lambda statement: True), lambda statement: None
        self.ready, self.later, self.waiting = [], [], []

    def start(self, *threads):
        self.ready += threads

    def go(self, end):
        """Runs the threads until none can go on, or until the time `end`."""
        while True:
            while self.ready:
                thread = self.ready.pop(0)
                try:
                    what = next(thread)
                except StopIteration:
                    what = None
                if isinstance(what, int):
                    self.later.append((self.time + what, thread))
                elif isinstance(what, list):
                    self.ready = [thread, *self.ready, *what]
                elif what:
                    self.waiting.append((what, thread))
                self.ready += [t for test, t in self.waiting if test()]
                self.waiting = [(test, t) for test, t in self.waiting if t not in self.ready]
            if not self.later or min(t for t, _ in self.later) >= end:
                return
            self.time = min(t for t, _ in self.later)
            self.ready = [t for at, t in self.later if at == self.time]
            self.later = [(at, t) for at, t in self.later if at != self.time]

    def value(self, expression):
        return eval(expression.replace('&&', ' and '), {}, self.v)

    def drop(self, time):
        """Ends the thread that waits until a time."""
        self.later = [(at, t) for at, t in self.later if at != time]
        return ()

    def meet(self, statement, kind=None):
        if self.told(statement):
            self.lines.append(f'@{self.time} vpi{kind or statement.kind}:{statement.line} '
                              f'n={self.v["n"]}')
            self.then(statement)


class Statement:
    """Its kind, its source around the statements in it, and how it runs."""

    def __init__(self, kind, source, run=None, *inner):
        self.kind, self.source, self.inner = kind, source, inner
        self.run, self.line = run or (lambda r, s: ()), 0

    def text(self, lines):
        """Writes the source, a line for each {} of an inner statement."""
        parts = self.source.split('{}')
        lines[-1] += parts[0]
        self.line = len(lines)
        for one, part in zip(self.inner, parts[1:]):
            lines.append('')
            one.text(lines)
            lines.append(part)

    def go(self, r):
        if self.kind is not None:
            r.meet(self)
        yield from self.run(r, self.inner)


def every(r, inner):
    for one in inner:
        yield from one.go(r)


def block(*inner, name=None, before=''):
    return Statement('NamedBegin' if name else 'Begin',
                     'begin' + (f' : {name}' if name else '') + before + '{}' * len(inner) + 'end',
                     every, *inner)


def setting(kind, source, *changes):
    """A statement that changes variables."""

    def run(r, _):
        for name, expression in changes:
            r.v[name] = r.value(expression)
        yield from ()
    return Statement(kind, source, run)


def assign(expression='n + 1', name='n'):
    return setting('Assignment', f'{name} = {expression};', (name, expression))


def null():
    return Statement('NullStmt', ';')


def when(condition, yes, no=None):
    def run(r, inner):
        if r.value(condition):
            yield from inner[0].go(r)
        elif no:
            yield from inner[1].go(r)
    return Statement('IfElse' if no else 'If', f'if ({condition}) {{}}' + ('else {}' if no else ''),
                     run, *[yes, no][:2 if no else 1])


def check(condition, yes, no):
    def run(r, inner):
        yield from inner[0 if r.value(condition) else 1].go(r)
    return Statement('ImmediateAssert', f'assert ({condition}) {{}}else {{}}', run, yes, no)


def case(expression, *items):
    def run(r, inner):
        chosen = r.value(expression)
        for (label, _), one in zip(items, inner):
            if label == 'default' or int(label) == chosen:
                yield from one.go(r)
                return
    return Statement('Case', f'case ({expression}) ' + ''.join(f'{x}: {{}}' for x, _ in items) +
                     'endcase', run, *[one for _, one in items])


def body(r, one):
    """An iteration, and whether another can follow."""
    try:
        yield from one.go(r)
    except Jump as jump:
        if jump.args[0] == 'return':
            raise
        return jump.args[0] == 'continue'
    return True


class Loop(Statement):
    """A loop is met before each evaluation of its condition, or at its start
    and before each later iteration."""

    def go(self, r):
        yield from self.run(r, self.inner)


def loop_while(condition, one):
    s = Loop('While', f'while ({condition}) {{}}', None, one)

    def run(r, inner):
        while True:
            r.meet(s)
            if not r.value(condition) or not (yield from body(r, inner[0])):
                return
    s.run = run
    return s


def do_while(condition, one):
    s = Loop('DoWhile', f'do {{}}while ({condition});', None, one)

    def run(r, inner):
        r.meet(s)
        while (yield from body(r, inner[0])):
            r.meet(s)
            if not r.value(condition):
                return
    s.run = run
    return s


def repeat(count, one):
    s = Loop('Repeat', f'repeat ({count}) {{}}', None, one)

    def run(r, inner):
        r.meet(s)
        for i in range(max(r.value(count), 0)):
            if i:
                r.meet(s)
            if not (yield from body(r, inner[0])):
                return
    s.run = run
    return s


def forever(one):
    s = Loop('Forever', 'forever {}', None, one)

    def run(r, inner):
        while True:
            r.meet(s)
            if not (yield from body(r, inner[0])):
                return
    s.run = run
    return s


def loop_for(first, condition, step, one, declared=False):
    """`first` and `step` are lists of (name, value)."""
    starts = ', '.join(('int ' if declared and i == 0 else '') + f'{a} = {b}'
                       for i, (a, b) in enumerate(first))
    s = Loop('For', f'for ({starts}; {condition}; {", ".join(f"{a} = {b}" for a, b in step)}) {{}}',
             None, one)

    def run(r, inner):
        r.meet(s)
        for name, value in first:
            r.meet(s, 'Assignment')
            r.v[name] = r.value(value)
        while r.value(condition) and (yield from body(r, inner[0])):
            r.meet(s)
            for name, value in step:
                r.meet(s, 'Assignment')
                r.v[name] = r.value(value)
    s.run = run
    return s


def foreach(count, one):
    def run(r, inner):
        for i in range(count):
            r.v['i'] = i
            if not (yield from body(r, inner[0])):
                return
    return Statement('ForeachStmt', 'foreach (array[i]) {}', run, one)


def delay(ticks, one=None):
    def run(r, inner):
        yield ticks
        yield from every(r, inner)
    return Statement('DelayControl', f'#{ticks} {{}}', run, one or null())


def until(source, kind, test, one=None):
    """A wait for something: `test` makes its condition when the wait begins."""
    def run(r, inner):
        yield test(r)
        yield from every(r, inner)
    return Statement(kind, source + ' {}', run, one or null())


def wait(condition, one=None):
    return until(f'wait ({condition})', 'Wait', lambda r: lambda: r.value(condition), one)


def happens(name, edge=lambda old, new: old != new):
    """An event of a variable: a change, or one of its edges."""
    def test(r):
        last = [r.v[name]]

        def now():
            old, last[0] = last[0], r.v[name]
            return edge(old, last[0])
        return now
    return test


def rises(old, new):
    return new and not old


def change(name, one=None, edge=''):
    """The event control of a variable."""
    return until(f'@({edge}{name})', 'EventControl', happens(name, rises) if edge else
                 happens(name), one)


def fork(join, *branches, name=None):
    def run(r, inner):
        left = list(inner)

        def branch(one):
            yield from one.go(r)
            left.remove(one)
        yield [branch(one) for one in inner]
        if join != 'join_none':
            most = len(inner) - 1 if join == 'join_any' else 0
            yield lambda: len(left) <= most
    return Statement('NamedFork' if name else 'Fork', 'fork' + (f' : {name}' if name else '') +
                     '{}' * len(branches) + join, run, *branches)


def jump(word, kind):
    def run(r, _):
        raise Jump(word)
        yield
    return Statement(kind, word + ';', run)


def call(kind, source, *changes):
    return setting(kind, source, *changes)


KINDS = {
    'begin': block(block(assign(), assign()), assign()),
    'named_begin': block(block(assign(), assign(), name='b'), assign()),
    'local_variable': block(block(assign('n + 5'), before=' automatic int x = n;'), assign()),
    'fork': block(fork('join', delay(1, assign()), delay(2, assign())), assign()),
    'fork_any': block(fork('join_any', delay(1, assign()), delay(2, assign())), assign()),
    'fork_none': block(fork('join_none', delay(1, assign()), delay(2, assign())), assign()),
    'named_fork': block(fork('join', delay(1, assign()), delay(2, assign()), name='f'), assign()),
    'fork_blocks': block(fork('join', block(assign(), delay(1), assign()),
                              block(delay(2), assign())), assign()),
    'wait_fork': block(fork('join_none', delay(3, assign())),
                       Statement('WaitFork', 'wait fork;',
                                 lambda r, _: iter([lambda: r.time >= 3])), assign()),
    'disable_fork': block(fork('join_none', delay(3, assign())), delay(1), Statement(
        'DisableFork', 'disable fork;', lambda r, _: r.drop(3)), assign()),
    'concatenation': block(setting('Assignment', '{n, m} = {n + 1, m + 1};', ('n', 'n + 1'),
                                   ('m', 'm + 1')), assign('n + m'), assign()),
    'if': block(when('n == 0', assign()), when('n == 0', assign()), assign()),
    'if_else': block(when('n == 0', assign(), assign('n + 2')),
                     when('n == 0', assign(), assign('n + 2'))),
    'if_chain': block(assign('2'), when('n == 0', assign(), when('n == 1', assign('n + 3'),
                                                                when('n == 2', assign('n + 5'))))),
    'case': block(case('n', ('0', assign()), ('default', assign('n + 7'))),
                  case('n', ('0', assign()), ('default', assign('n + 7')))),
    'case_no_match': block(case('n', ('4', assign())), assign()),
    'while': block(loop_while('n < 3', assign()), assign()),
    'while_never': block(loop_while('n < 0', assign()), assign()),
    'while_waits': block(loop_while('n < 3', block(delay(1), assign())), assign()),
    'do_while': block(do_while('n < 3', assign()), assign()),
    'do_while_once': block(do_while('n < 0', assign()), assign()),
    'repeat': block(repeat('3', assign()), assign()),
    'repeat_never': block(repeat('n', assign()), assign()),
    'repeat_waits': block(repeat('3', block(delay(1), assign())), assign()),
    'repeat_nested': block(repeat('2', repeat('2', assign()))),
    'for': block(loop_for([('k', '0')], 'k < 3', [('k', 'k + 1')], assign('n + k')), assign()),
    'for_never': block(loop_for([('k', '5')], 'k < 3', [('k', 'k + 1')], assign('n + k'))),
    'for_two': block(loop_for([('k', '0'), ('m', '9')], 'k < m',
                              [('k', 'k + 1'), ('m', 'm - 3')], assign('n + k'))),
    'for_declares': block(loop_for([('k', 'n + 1')], 'k < 3', [('k', 'k + 1')], assign('n + k'),
                                   declared=True), assign()),
    'forever': block(forever(block(delay(1), when('n == 2', jump('break', 'Break')), assign())),
                     assign()),
    'foreach': block(foreach(3, assign('n + i')), assign()),
    'break': block(loop_while('n < 9', block(when('n == 2', jump('break', 'Break')), assign()))),
    'continue': block(loop_while('n < 5', block(assign(), when('n == 2',
                                                              jump('continue', 'Continue')),
                                                assign('n + 2')))),
    'continue_for': block(loop_for([('k', '0')], 'k < 3', [('k', 'k + 1')], block(
        when('k == 1', jump('continue', 'Continue')), assign()))),
    'continue_repeat': block(repeat('3', block(assign(), when('n == 2',
                                                             jump('continue', 'Continue')),
                                               assign('n + 4')))),
    'continue_do': block(do_while('n < 5', block(assign(), when('n == 2',
                                                               jump('continue', 'Continue')),
                                                 assign('n + 2')))),
    'assertion': block(check('n == 0', assign(), assign('n + 2')),
                       check('n == 0', assign(), assign('n + 2'))),
    'delay': block(delay(2, assign()), delay(3), assign()),
    'delay_of_delay': block(delay(2, delay(3, assign()))),
    'event_control': block(change('clk', assign()), change('clk', edge='posedge '), assign()),
    'wait': block(wait('n == 0', assign()), wait('clk == 1', assign()), assign()),
    'null': block(null(), when('n == 0', null()), assign()),
    'assignments': block(assign(), setting('Assignment', 'n += 3;', ('n', 'n + 3')),
                         setting('Assignment', 'n++;', ('n', 'n + 1')),
                         setting('Assignment', '--n;', ('n', 'n - 1')),
                         setting('Assignment', 'm <= n;'), assign()),
    'delayed_assignment': block(Statement('Assignment', 'n = #2 n + 4;', lambda r, _: iter(
        [2, lambda: r.v.update(n=4) or True])), assign()),
    'assign': block(setting('AssignStmt', 'assign n = 5;', ('n', '5')),
                    setting('Deassign', 'deassign n;'), assign()),
    'force': block(setting('Force', 'force n = 5;', ('n', '5')),
                   setting('Release', 'release n;'), assign()),
    'event_trigger': block(setting('EventStmt', '-> e;'), setting('EventStmt', '->> e;'), assign()),
    'system_call': block(setting('SysTaskCall', '$write("");'), assign()),
    # A call that waits begins once.
    'blocking_method': block(
        fork('join_none', delay(2, setting('MethodTaskCall', 'mb.put(7);', ('m', '7')))),
        Statement('MethodTaskCall', 'mb.get(n);', lambda r, _: iter(
            [lambda: r.v['m'] == 7 and (r.v.update(n=7) or True)])), assign(),
        before=' automatic mailbox #(int) mb = new;'),
}


END = 42


def design(place, *parts, before=()):
    """The source, one statement a line. A part is a line, or the text around a
    tree. What is before the module names its variables in full, but for a
    package, which gets them as arguments."""
    lines = ['`timescale 1ns/1ns']

    def write(part):
        if isinstance(part, str):
            lines.append(part)
            return
        around, tree = part
        start, end = around.split('{}')
        lines.append(start)
        # A process that waits at its event control has that on its line.
        control = getattr(tree, 'control', None)
        if control:
            control.line = len(lines)
        tree.text(lines)
        lines.append(end)
    for part in before:
        write(part)
    if not any('package' in line for line in lines):
        lines = [re.sub(r'\b([nmk]|clk)\b', r'top.\1', line) for line in lines]
    for part in ('module top;', f'parameter string PLACE = "{place}";',
                 'int n, m, k; int array[3]; bit clk; event e;', 'helper helps();', *parts,
                 'endmodule', 'module helper;', 'initial repeat (8) #5 top.clk = !top.clk;',
                 f'initial #{END} $finish(0);', 'endmodule'):
        write(part)
    return '\n'.join(lines) + '\n'


def helper(r):
    for _ in range(8):
        yield 5
        r.v['clk'] = 1 - r.v['clk']


def lines_of(*threads, told=None, then=None):
    """What is told of the threads: of the statements that `told` holds."""
    r = Run(told)
    if then:
        r.then = lambda statement: then(r, statement)
    r.start(helper(r), *[t(r) for t in threads])
    r.go(END)
    return r.lines


def kinds():
    """Every kind of statement, for a callback on each of them, on what holds
    them all, and on the outer statement alone."""
    for name, tree in KINDS.items():
        for way, place in (('each', 'top:each'), ('instance', 'top:sim'),
                           ('process', 'top/process:sim'), ('one', 'top/first:sim')):
            source = design(place, ('initial {}', tree))
            yield (f'{name}_{way}', source,
                   lines_of(tree.go, told=None if way != 'one' else lambda s: s is tree))


def usual(first='n + 1'):
    """A body of several statements, for wherever it can be."""
    return block(assign(first), when('n > 1', assign('n + 10')), assign('n * 2 % 1000'))


def always(tree, test=None, control=True, first=False):
    """A procedure that runs its body for ever: after each time that something
    happens, at an event control that is a statement or by itself."""
    line = Statement('EventControl', '') if control and test else None
    tree.control = line

    def run(r):
        if first:
            yield from tree.go(r)
        while True:
            if line:
                r.meet(line)
            if test:
                yield test(r)
            yield from tree.go(r)
    return run


def procedures():
    """The same statements in each kind of procedure."""
    slow = block(delay(10), assign(), when('n > 1', assign('n + 10')))
    waits = block(assign(), delay(3), assign('n + 2'))
    for name, words, tree, run in (
            ('always', 'always {}', slow, lambda x: always(x)),
            ('always_posedge', 'always @(posedge clk) {}', usual(),
             lambda x: always(x, happens('clk', rises))),
            ('always_edges', 'always @(posedge clk or negedge clk) {}', usual(),
             lambda x: always(x, happens('clk'))),
            ('always_change', 'always @(clk) {}', usual(), lambda x: always(x, happens('clk'))),
            ('always_guarded', 'always @(clk iff clk) {}', usual(),
             lambda x: always(x, happens('clk', rises))),
            ('always_waits', 'always @(posedge clk) {}', waits,
             lambda x: always(x, happens('clk', rises))),
            ('always_implicit', 'always @* {}', usual('clk + 1'),
             lambda x: always(x, happens('clk'))),
            ('always_ff', 'always_ff @(posedge clk) {}', usual(),
             lambda x: always(x, happens('clk', rises))),
            ('always_comb', 'always_comb {}', usual('clk + 1'),
             lambda x: always(x, happens('clk'), control=False, first=True)),
            ('always_latch', 'always_latch {}', usual('clk + 1'),
             lambda x: always(x, happens('clk'), control=False, first=True))):
        for way, place in (('each', 'top:each'), ('instance', 'top:sim'),
                           ('process', 'top/process:sim'), ('one', 'top/first:sim')):
            thread = run(tree)
            source = design(place, (words, tree))
            outer = tree.control or tree
            yield (f'in_{name}_{way}', source,
                   lines_of(thread, told=None if way != 'one' else lambda s: s is outer))
    tree = usual()
    source = design('top:sim', ('final {}', tree))
    yield 'in_final', source, lines_of(lambda r: at_end(r, tree))


def at_end(r, tree):
    yield END - 1
    r.time = END
    yield from tree.go(r)


# A routine: its text around the body, its call, the statement that this is,
# the object that has its statements, and what stands before the module.
ROUTINES = {
    'function': ('function void f(); {} endfunction', 'f();', 'FuncCall', 'top.f'),
    'automatic_function': ('function automatic void f(); {} endfunction', 'f();', 'FuncCall',
                           'top.f'),
    'void_cast': ('function int f(); {} endfunction', "void'(f());", 'FuncCall', 'top.f'),
    'function_in_expression': ('function int f(); {} endfunction', 'm = f();', 'Assignment',
                               'top.f'),
    'task': ('task t(); {} endtask', 't();', 'TaskCall', 'top.t'),
    'automatic_task': ('task automatic t(); {} endtask', 't();', 'TaskCall', 'top.t'),
    'method': ('class C; function void f(); {} endfunction endclass C c = new;', 'c.f();',
               'MethodFuncCall', None),
    'task_method': ('class C; task t(); {} endtask endclass C c = new;', 'c.t();',
                    'MethodTaskCall', None),
    'static_method': ('class C; static function void f(); {} endfunction endclass', 'C::f();',
                      'FuncCall', None),
    'inherited_method': ('class B; virtual function void f(); {} endfunction endclass '
                         'class C extends B; endclass C c = new;', 'c.f();', 'MethodFuncCall',
                         None),
    'extern_method': ('class C; extern function void f(); endclass '
                      'function void C::f(); {} endfunction C c = new;', 'c.f();',
                      'MethodFuncCall', None),
    'generic_method': ('class C #(int W = 3); function void f(); {} endfunction endclass '
                       'C #(5) c = new;', 'c.f();', 'MethodFuncCall', None),
    'constructor': ('class C; function new(); {} endfunction endclass C c;', 'c = new;',
                    'Assignment', None),
}


def routines():
    """The same statements in each kind of routine, called twice."""
    for name, (text, call, kind, path) in ROUTINES.items():
        yield from routine(name, text, call, kind, path, usual())
    # 37.12, detail 5: several statements are in a begin that is not written.
    for name in ('function', 'automatic_task', 'method', 'generic_method'):
        tree = usual()
        tree.source = '{}' * len(tree.inner)
        yield from routine(name + '_of_several', *ROUTINES[name], tree)


def routine(name, text, call, kind, path, tree):
    calls = [Statement(kind, call, every, tree) for _ in range(2)]
    for one in calls:
        one.source = call.replace('{', '{{')
    body = block(calls[0], delay(1), calls[1])
    ways = [('instance', 'top:sim', None), ('process', 'top/process:sim', body)]
    if path:
        ways += [('each', 'top:each', None), ('routine', path + ':sim', tree)]
    for way, place, only in ways:
        source = design(place, (text, tree), ('initial {}', body))
        inside = [body, *calls, body.inner[1], body.inner[1].inner[0]]
        told = {'process': lambda s: s in inside, 'routine': lambda s: s not in inside}
        yield f'in_{name}_{way}', source, lines_of(body.go, told=told.get(way))


def family(tree):
    """A statement and those in it."""
    return [tree] + [x for one in tree.inner for x in family(one)]


def scopes():
    """A callback on a scope is on what it holds, and not on what is in the
    instances below it (38.36.1.3)."""
    one, two = usual(), usual()
    call = Statement('FuncCall', 'p::f(n);', every, one)
    static = Statement('FuncCall', 'p::C::f(n);', every, one)
    child = '{0} child; initial {{}} end{0}'
    # What is before the module, in the module and runs, and for each object
    # the statements that a callback on it is on.
    both = block(*(Statement('MethodFuncCall', f'{x}.f();', every, one) for x in 'cd'))
    for name, before, inside, threads, holders in (
            ('specializations', [], [('class C #(int W = 1); function void f(); {} endfunction '
                                      'endclass C #(2) c = new; C #(3) d = new;', one),
                                     ('initial {}', both)], [both],
             {'top': family(both), 'top.C': family(one)}),
            ('generate', [], [('if (1) begin : g initial {} end', one)], [one],
             {'top': family(one), 'top.g': family(one)}),
            ('loop', [], [('for (genvar j = 0; j < 1; j++) begin : g initial {} end', one)], [one],
             {'top': family(one), 'top.g[0]': family(one)}),
            ('unnamed_generate', [], [('if (1) initial {}', one)], [one], {'top': family(one)}),
            ('two_blocks', [], [('if (1) begin : g initial {} end', one),
                                ('if (1) begin : h initial {} end', two)], [one, two],
             {'top': family(one) + family(two), 'top.g': family(one), 'top.h': family(two)}),
            ('instance', [(child.format('module'), one)], ['child u();'], [one],
             {'top': [], 'top.u': family(one)}),
            ('interface', [(child.format('interface'), one)], ['child u();'], [one],
             {'top': [], 'top.u': family(one)}),
            ('program', [(child.format('program'), one)], ['child u();'], [one],
             {'top': [], 'top.u': family(one)}),
            ('two_instances', [(child.format('module'), one)], ['child u();', 'child v();'],
             [one, two], {'top.u': family(one), 'top.v': family(two)}),
            ('package', [('package p; function automatic void f(ref int n); {} endfunction '
                          'endpackage', one)], [('initial {}', call)], [call],
             {'top': [call], 'p::': family(one), 'p::f': family(one)}),
            ('package_class', [('package p; class C; static function void f(ref int n); {} endfunction '
                                'endclass endpackage', one)], [('initial {}', static)], [static],
             {'top': [static], 'p::': family(one), 'p::C': family(one)})):
        for path, on in holders.items():
            source = design(path + ':sim', *inside, before=before)
            for a, b in zip(family(one), family(two)):
                if name == 'two_instances':
                    b.line = a.line
            yield (f'below_{name}_{re.sub("[^a-z0-9]+", "_", path.lower()).strip("_")}', source,
                   lines_of(*[t.go for t in threads], told=lambda s, on=on: s in on))


def deferred(form, condition, yes, no=None):
    """A deferred assertion: its action executes when the time ends."""
    def run(r, inner):
        chosen = inner[:1] if r.value(condition) else inner[1:]

        def act():
            yield 0
            yield from every(r, chosen)
        yield [act()]
    word = form.split()[0]
    return Statement('Immediate' + word.title(), f'{form} ({condition}) {{}}' +
                     ('else {}' if no else ''), run, *[yes, no][:2 if no else 1])


def quiet():
    return Statement('SysTaskCall', '$write("");')


def expect(value, yes, no):
    def run(r, inner):
        yield happens('clk', rises)(r)
        yield from inner[0 if value else 1].go(r)
    return Statement('ExpectStmt', f'expect (@(posedge clk) n {">=" if value else "<"} 0) {{}}else {{}}', run, yes, no)


def actions():
    """The statements in the actions of assertions (16.3, 16.4, 16.14.1, 16.17)."""
    for name, tree in {
            'deferred_pass': deferred('assert #0', 'n == 0', quiet(), quiet()),
            'deferred_fail': deferred('assert #0', 'n == 1', quiet(), quiet()),
            'deferred_assume': deferred('assume #0', 'n == 1', quiet(), quiet()),
            'deferred_cover': deferred('cover #0', 'n == 0', quiet()),
            'final_pass': deferred('assert final', 'n == 0', quiet(), quiet()),
            'final_fail': deferred('assert final', 'n == 1', quiet(), quiet()),
            'expect_pass': expect(1, usual(), assign()),
            'expect_fail': expect(0, assign(), usual())}.items():
        tree = block(tree, assign('n + 5'), delay(20))
        source = design('top:sim', ('initial {}', tree))
        yield f'action_{name}', source, lines_of(tree.go)
        source = design('top:each', ('initial {}', tree))
        yield f'action_{name}_each', source, lines_of(tree.go)
    # A concurrent assertion is no statement of a procedure here; its action is.
    for name, form in {'assert_pass': 'assert property (@(posedge clk) 1) {}',
                       'assert_fail': 'assert property (@(posedge clk) k < 0) else {}',
                       'assume_fail': 'assume property (@(posedge clk) k < 0) else {}',
                       'cover': 'cover property (@(posedge clk) 1) {}',
                       'cover_sequence': 'cover sequence (@(posedge clk) 1) {}'}.items():
        tree = usual()

        def run(r, tree=tree):
            while True:
                yield happens('clk', rises)(r)
                yield from tree.go(r)
        yield f'action_{name}', design('top:sim', (form, tree)), lines_of(run)
        yield (f'action_{name}_child', design('top.u:sim', 'child u();', before=(
            (f'module child; {form} endmodule', tree),)), lines_of(run))


# What a callback does, and what the application is told then.
def behaviours():
    tree = block(assign(), loop_while('n < 4', assign()), assign('n * 2'))
    first, loop, last = tree.inner
    for way in ('sim', 'real', 'no time'):
        yield ('time_' + way.replace(' ', '_'), design('top:' + way, ('initial {}', tree)),
               lines_of(tree.go))
    # Two with the same data are two callbacks.
    yield ('placed_twice', design('top/first:sim;top/first:sim', ('initial {}', tree)),
           [x for x in lines_of(tree.go, told=lambda s: s is tree) for _ in range(2)])
    # One of them is taken away, and the other stays on the same statements.
    away = Statement('SysTaskCall', '$remove;')
    twice = loop_while('n < 3', block(assign(), when('n == 1', away), assign('n + 0')))
    source = design('top:sim;top:sim', ('initial {}', twice))
    lines = lines_of(twice.go)
    until_away = next(k for k, line in enumerate(lines) if 'vpiSysTaskCall' in line) + 1
    yield ('placed_twice_and_removed_once', source,
           [x for k, x in enumerate(lines) for _ in range(2 if k < until_away else 1)])
    yield ('instance_and_statement', design('top:sim;top/first:sim', ('initial {}', tree)),
           [x for x in lines_of(tree.go) for _ in range(2 if 'vpiBegin' in x else 1)])
    # A callback that takes itself away, or that places another on the
    # statement: the new one waits for the next execution.
    small = loop_while('n < 3', assign())
    source = design('top/first:once', ('initial {}', small))
    yield 'removes_itself', source, lines_of(small.go, told=lambda s: s is small)[:1]
    lines = lines_of(small.go, told=lambda s: s is small)
    yield ('places_another', design('top/first:twice', ('initial {}', small)),
           lines[:1] + [x for line in lines[1:] for x in (line, line.replace(' ', ' +', 1))])

    # A write is there when the statement executes.
    def add(r, _):
        r.v['n'] += 100
    yield ('writes', design('top:write', ('initial {}', tree)), lines_of(tree.go, then=add))
    # Nothing executes after the end that a callback asks for.
    yield ('finishes', design('top:finish', ('initial {}', tree)), lines_of(tree.go)[:1])
    yield 'on_a_variable', design('top.n:sim', ('initial {}', tree)), ['refused']


def running():
    """Callbacks that are placed and removed while the design runs."""
    for where in ('straight', 'loop', 'function'):
        for path in ('top:each', 'top:sim'):
            if path == 'top:each' and where != 'straight':
                continue
            on = [False]

            def switch(state, on=on):
                def run(r, _):
                    on[0] = state
                    return ()
                return run
            place = Statement(None, f'$place("{path}");', switch(True))
            remove = Statement(None, '$remove;', switch(False))
            inner = block(assign(), place, assign(), assign('n + 2'))
            if where == 'straight':
                tree = block(inner, remove, assign()) if path == 'top:sim' else block(inner)
                items = []
            elif where == 'loop':
                tree = block(repeat('3', block(assign(), when('n == 4', place), assign(),
                                               when('n == 8', remove), assign())))
                items = []
            else:
                tree = block(assign(), Statement('FuncCall', 'f();', every, inner), assign())
                items = [('function void f(); {} endfunction', inner)]
            # $place and $remove are statements like the others.
            place.kind = remove.kind = 'SysTaskCall'
            source = design('', *items, ('initial {}', tree))
            yield (f'placed_in_a_{where}_{path[4:]}', source,
                   lines_of(tree.go, told=lambda s, on=on: on[0]))


def placed(items, place, before=()):
    """A design of plain lines whose registrations, by `place`, name some of
    those lines, and the number of each line."""
    at = {}
    for number, line in enumerate(design('', *items, before=before).splitlines(), 1):
        at.setdefault(line, number)
    return design(place(at), *items, before=before), at


# A left-hand side: its declarations, its text, a value and what that reads as,
# what it reads as when it is let go, and objects that it is on and is not on.
VARIABLES = {
    'vector': ('logic [3:0] v = 3; logic x;', 'v', "4'b10x1", '10x1', '10x1', ['top.v'], ['top.x']),
    'scalar': ('logic v = 0; logic x;', 'v', "1'bz", 'z', 'z', ['top.v'], ['top.x']),
    'two_state': ('byte v; byte x;', 'v', '5', '00000101', '00000101', ['top.v'], ['top.x']),
    'read_as_real': ('byte v; byte x;', 'v', '-5', '-5', '-5', ['top.v'], ['top.x']),
    'element': ('logic [3:0] v[3];', 'v[1]', "4'b0110", '0110', '0110', ['top.v[1]'], ['top.v[0]']),
    'joined': ('logic [3:0] v; logic s; logic x;', '{v, s}', "5'b10x10", '10x10', '10x10',
               ['top.v', 'top.s'], ['top.x']),
    'of_child': ('child u();', 'u.v', "2'b10", '10', '10', ['top.u.v'], ['top.u.w']),
}
NETS = {
    'net': ("wire [3:0] v = 4'b0011; wire x;", 'v', "4'b1x01", '1x01', '0011', ['top.v'], ['top.x']),
    'net_undriven': ('wire [1:0] v; wire x;', 'v', "2'b10", '10', 'zz', ['top.v'], ['top.x']),
    'net_bit': ("wire [3:0] v = 4'b0011;", 'v[2]', "1'b1", '1', '0', ['top.v', 'top.v[2]'],
                ['top.v[1]']),
    'net_part': ("wire [3:0] v = 4'b0011;", 'v[2:1]', "2'b10", '10', '01',
                 ['top.v', 'top.v[2]', 'top.v[1]'], ['top.v[0]', 'top.v[3]']),
    'net_joined': ("wire [1:0] v = 2'b01; wire s = 1; wire x;", '{v, s}', "3'b10x", '10x', '011',
                   ['top.v', 'top.s'], ['top.x']),
    'net_of_child': ('child u();', 'u.w', "2'b10", '10', '01', ['top.u.w'], ['top.u.v']),
}
CHILDREN = ("module child; logic [1:0] v = 0; wire [1:0] w = 2'b01; endmodule",)


def results():
    """After an assign, deassign, force or release: the statement, and the value
    that its left-hand side has then."""
    for level, undo, names in (('assign', 'deassign', VARIABLES), ('force', 'release', VARIABLES),
                               ('force', 'release', NETS)):
        for name, (declarations, left, value, held, free, on, off) in names.items():
            first, last = f'{level} {left} = {value};', f'{undo} {left};'
            items = [declarations, 'initial begin', '#1;', first, '#1;', last, '#1;', 'end']
            real = 'real ' if name == 'read_as_real' else ''
            kinds_of = ('AssignStmt', 'Deassign') if level == 'assign' else ('Force', 'Release')
            objects = {'statement': '', 'any': '*', 'other_statement': '@'}
            objects.update({f'on_{i}': one for i, one in enumerate(on)})
            objects.update({f'off_{i}': one for i, one in enumerate(off)})
            for way, one in objects.items():
                def place(at, one=one):
                    names = [f'@{at[first]}', f'@{at[last]}']
                    names = names if one == '' else names[::-1] if one == '@' else [one, one]
                    return f'{names[0]}:{real}{level};{names[1]}:{real}{undo}'
                source, at = placed(items, place, CHILDREN)
                lines = [f'@1 vpi{kinds_of[0]}:{at[first]} = {held}',
                         f'@2 vpi{kinds_of[1]}:{at[last]} = {free}']
                if way.startswith('off'):
                    lines = []
                elif way == 'other_statement' or way == 'any' and level == 'assign':
                    lines = ['refused', 'refused']
                yield f'after_{level}_{name}_{way}', source, lines
    # 38.36.1: not on a bit-select of a variable. An array has no value.
    for name, one in {'variable_bit': 'top.v[1]', 'array': 'top.a'}.items():
        items = ['logic [3:0] v, a[2];', 'initial force v = 1;']
        yield f'after_force_{name}', design(f'{one}:force', *items), ['refused']
    # The same statement in each place.
    first, last = "force v = 4'b1x01;", 'release v;'
    body = ['#1;', first, '#1;', last]
    for name, (before, items, calls) in {
            'task': ((), ['task t();', *body, 'endtask'], 't();'),
            'automatic_task': ((), ['task automatic t();', *body, 'endtask'], 't();'),
            'method': ((), ['class C;', 'task t();', *body, 'endtask', 'endclass', 'C c = new;'],
                       'c.t();'),
            'fork': ((), [], ['fork', *body, 'join']), 'block': ((), [], ['begin : b', *body, 'end']),
            'local': ((), [], ['begin', 'automatic int x = 1;', *body, 'end']),
            'generate': ((), ['if (1) begin : g', 'initial begin', *body, 'end', 'end'], ''),
            'child': ((('module lower;', 'initial begin', *(x.replace('v', 'top.v') for x in body),
                        'end', 'endmodule')), ['lower l();'], '')}.items():
        if name == 'fork':  # Its branches start together.
            calls = ['fork', 'begin', *body, 'end', 'join']
        items = ["wire [3:0] v = 4'b0011;", *items, 'initial begin',
                 *([calls] if isinstance(calls, str) else calls), 'end']
        source, at = placed(items, lambda at: 'top.v:force;top.v:release', before)
        at = {line.replace('top.v', 'v'): number for line, number in at.items()}
        yield (f'after_force_in_{name}', source, [f'@1 vpiForce:{at[first]} = 1x01',
                                                  f'@2 vpiRelease:{at[last]} = 0011'])


def events():
    """After an event statement. It has no value (38.36.1)."""
    items = ['event f;', 'initial begin', '#1 n = 3;', '-> e;', '->> f;', '->> #3 e;', 'n = 4;', 'end']
    for name, line, n in (('blocking', '-> e;', 3), ('nonblocking', '->> f;', 3),
                          ('delayed', '->> #3 e;', 3)):
        source, at = placed(items, lambda at, line=line: f'@{at[line]}:event')
        yield f'after_event_{name}', source, [f'@1 vpiEventStmt:{at[line]} n={n}']


# Designs with a disable: their lines, and for each object of a callback, by
# its name or its line, when it is told.
DISABLES = {
    'by_another': (['initial', 'begin : b', '#5', '$write("");', 'end',
                    'initial #2 disable b;', 'initial #1 $write("", "");'],
                   {'top.b': [2], '$write("");': [2], 'initial #1 $write("", "");': []}),
    'by_itself': (['initial', 'begin : b', '#2;', 'if (n == 0)', 'disable b;', '$write("");', 'end'],
                  {'top.b': [2], '$write("");': [2]}),
    'by_itself_and_another': (['initial', 'begin : b', '#2;', 'if (n == 0)', 'disable b;',
                               '$write("");', 'end', 'initial #4 disable b;'],
                              {'top.b': [2], '$write("");': [2]}),
    'by_a_child': (['initial', 'begin : b', 'fork', '#2 disable b;', 'join', '$write("");', 'end'],
                   {'top.b': [2], '$write("");': [2]}),
    'by_a_task_in_it': (['task t;', '#2 disable b;', 'endtask', 'initial', 'begin : b', 't();',
                         '$write("");', 'end'], {'top.b': [2], '$write("");': [2], 'top.t': []}),
    'after_its_end': (['initial', 'begin : b', '#1;', '$write("");', 'end',
                       'initial #2 disable b;'], {'top.b': [], '$write("");': []}),
    'of_a_fork': (['initial begin', 'fork : f', '#5', '$write("");', 'join_none', '#2;',
                   'disable f;', 'end'], {'top.f': [2], '$write("");': [2]}),
    'of_a_task': (['task t;', '#5', '$write("");', 'endtask', 'initial t();', 'initial #2 disable t;'],
                  {'top.t': [2], '$write("");': [2]}),
    'of_calls': (['task automatic t;', '#5', '$write("");', 'endtask', 'initial t();',
                  'initial #1 t();', 'initial #2 disable t;'], {'top.t': [2], '$write("");': [2]}),
    'of_the_outer': (['initial', 'begin : b', 'begin : c', '#5', '$write("");', 'end', 'end',
                      'initial #2 disable b;'],
                     {'top.b': [2], 'top.b.c': [], '$write("");': [2]}),
    'of_the_inner': (['initial', 'begin : b', 'begin : c', '#5', '$write("");', 'end', '#1',
                      '$write("", "");', 'end', 'initial #2 disable b.c;'],
                     {'top.b': [], 'top.b.c': [2], '$write("");': [2], '$write("", "");': []}),
    'in_a_loop': (['initial repeat (3)', 'begin : b', '#1;', 'disable b;', '$write("");', 'end'],
                  {'top.b': [1, 2, 3], '$write("");': [1, 2, 3]}),
    'of_a_generate': (['if (1) begin : g', 'initial', 'begin : b', '#5', '$write("");', 'end', 'end',
                       'initial #2 disable g.b;'], {'top.g.b': [2], '$write("");': [2]}),
    'of_processes': (['initial begin', 'fork', '#5', '$write("");', 'join_none', '#2;',
                      'disable fork;', 'end'], {'$write("");': []}),
}


def disables():
    """After a disable, for the block or task and for a system call in it."""
    for name, (items, objects) in DISABLES.items():
        for one, times in objects.items():
            word = 'call' if '$' in one else one.replace('top.', '').replace('.', '_')
            source, at = placed(items, lambda at, one=one:
                                f'{f"@{at[one]}" if "$" in one else one}:disable')
            word += '_outside' if '"", ""' in one else ''
            last = one.split('.')[-1]
            kind = 'SysTaskCall' if '$' in one else 'NamedFork' if last == 'f' else \
                'Task' if last == 't' else 'NamedBegin'
            line = at[one if '$' in one else next(x for x in at if x.endswith(f': {last}') or
                                                  re.fullmatch(f'task .*{last};', x))]
            yield (f'after_disable_{name}_{word}', source,
                   [f'@{time} vpi{kind}:{line} n=0' for time in times])
    for name, one in {'variable': 'top.n', 'nothing': '*', 'module': 'top'}.items():
        yield f'after_disable_{name}', design(f'{one}:disable', 'initial n = 1;'), ['refused']


def cases():
    for make in (kinds, procedures, routines, scopes, actions, behaviours, running, results,
                 events, disables):
        yield from make()
