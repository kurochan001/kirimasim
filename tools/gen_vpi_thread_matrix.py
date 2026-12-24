#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The matrix of the threads of a run and their frames (VPI_SPEC.md, "Threads
and frames"; IEEE 1800-2023 37.43, 37.44, 38.36.1): what activates a scope x
what a thread waits at x what an application asks for or hears.

A design is a tree of statements. Its source and what the application must see
come from the same tree, which this file runs by itself with its own threads,
frames and variables. tests/probes/vpi/threads.c prints what an application
sees."""


class Jump(Exception):
    """A statement that ends more than itself: what ends with it, and the
    value that a function gives."""

    def __init__(self, to, value=None):
        super().__init__()
        self.to, self.value = to, value


class Frame:
    def __init__(self, thread, scope, origin):
        self.thread, self.scope, self.origin = thread, scope, origin
        self.vars, self.at, self.own = {}, [], []
        self.begun = self.ended = False


class Thread:
    def __init__(self, parent, body, around=()):
        self.parent, self.body, self.around = parent, body, list(around)
        self.frames, self.own, self.children = [], [], []
        self.ended = self.entered = False
        self.steps, self.throw, self.first = None, None, body

    @property
    def scopes(self):
        return self.around + self.frames


class Run:
    """The state of a run. A thread is a generator that yields a number to wait
    for so long, or a function to wait until that is true."""

    def __init__(self, way):
        self.time, self.v, self.lines = 0, {'n': 0}, []
        self.threads, self.ready, self.later, self.waiting = [], [], [], []
        self.numbers, self.active = {}, None
        self.hearing, self.watching = way in ('started', 'loaded'), 0

    def number(self, one):
        known = self.numbers.setdefault(type(one), [])
        if one not in known:
            known.append(one)
        return f'{type(one).__name__[0]}{known.index(one) + 1}'

    def about(self, one):
        origin = one.first if isinstance(one, Thread) else one.origin
        words = f'{self.number(one)}'
        if isinstance(one, Frame):
            words += f' of {self.number(one.thread)}'
        words += f' from {place(origin)}'
        return words + (f' {values(one)}' if isinstance(one, Frame) else '')

    def tell(self, what, one):
        if self.hearing and what != 'gone':
            self.lines.append(f'@{self.time} {what} {self.about(one)}')
        for heard in one.own:
            if heard == what:
                self.lines.append(f'@{self.time} own {what} {self.about(one)}')

    def create(self, thread):
        self.threads.append(thread)
        if thread.parent:
            thread.parent.children.append(thread)
        thread.steps = thread.body.go(self, thread)
        self.tell('start', thread)

    def push(self, thread, scope, origin):
        frame = Frame(thread, scope, origin)
        thread.frames.append(frame)
        return frame

    def begin(self, frame):
        frame.begun = True
        self.tell('begin', frame)

    def leave(self, frame):
        """Ends a frame, and those that it activated."""
        while frame in frame.thread.frames:
            last = frame.thread.frames[-1]
            self.tell('end', last)
            self.tell('gone', last)
            last.ended = True
            frame.thread.frames.pop()

    def finish(self, thread):
        if thread.ended:
            return
        if thread.frames:
            self.leave(thread.frames[0])
        self.tell('end', thread)
        self.tell('gone', thread)
        thread.ended = True
        self.threads.remove(thread)

    def kill(self, threads):
        for one in list(threads):
            if not one.ended:
                self.finish(one)
                self.drop(one)
            self.kill(one.children)

    def drop(self, thread):
        self.ready = [t for t in self.ready if t is not thread]
        self.later = [(at, t) for at, t in self.later if t is not thread]
        self.waiting = [(test, t) for test, t in self.waiting if t is not thread]

    def step(self, thread):
        self.active = thread
        if thread.entered:
            self.tell('enter', thread)
        thread.entered = True
        try:
            thrown, thread.throw = thread.throw, None
            what = thread.steps.throw(thrown) if thrown else next(thread.steps)
        except (StopIteration, Jump):
            what = None
            self.finish(thread)
        self.active = None
        if isinstance(what, int):
            self.later.append((self.time + what, thread))
        elif what:
            self.waiting.append((what, thread))
        self.wake()

    def wake(self):
        self.ready += [t for test, t in self.waiting if test()]
        self.waiting = [(test, t) for test, t in self.waiting if t not in self.ready]

    def go(self, end):
        while True:
            while self.ready:
                self.step(self.ready.pop(0))
            if not self.later or min(t for t, _ in self.later) >= end:
                return
            self.time = min(t for t, _ in self.later)
            self.ready = [t for at, t in self.later if at == self.time]
            self.later = [(at, t) for at, t in self.later if at != self.time]

    def find(self, thread, name):
        for frame in reversed(thread.scopes):
            if name in frame.vars:
                return frame.vars
        return self.v

    def give(self, thread, name, value):
        """An assignment, which an application may hear of."""
        held = self.find(thread, name)
        old, held[name] = held[name], value
        if name == 'n' and old != value:
            for _ in range(self.watching):
                self.show()

    def value(self, thread, expression):
        names = dict(self.v)
        for frame in thread.scopes:
            names.update(frame.vars)
        return eval(str(expression), {}, names)

    def show(self):
        self.lines.append(f'@{self.time}')
        for thread in self.threads:
            words = f' {self.number(thread)}{"*" if thread is self.active else ""} of '
            above = thread.parent if thread.parent and not thread.parent.ended else None
            words += (self.number(above) if above else 'none') + f' from {place(thread.first)}'
            for frame in thread.frames:
                words += (f' {self.number(frame)} from {place(frame.origin)} at '
                          f'{place(frame.at[-1] if frame.at else None)} {values(frame)}')
            self.lines.append(words)


def place(statement):
    return 'nothing' if statement is None else 'Module' if statement == 'Module' else \
        f'{statement.kind}:{statement.line}'


def values(frame):
    shown = {} if isinstance(frame.vars, Hidden) else frame.vars
    return '{' + ' '.join(f'{name}={value}' for name, value in shown.items()) + '}'


class S:
    """A statement: its type, its text, and how it runs."""

    def __init__(self, kind, text, run=None):
        self.kind, self.source, self.line = kind, text, 0
        if run:
            self.run = run

    def run(self, r, t):
        return iter(())

    def emit(self, lines):
        lines.append(self.source)
        self.line = len(lines)

    def go(self, r, t):
        at = t.frames[-1].at if t.frames else []
        depth = len(at)
        at.append(self)
        try:
            yield from self.run(r, t)
        finally:
            del at[depth:]


def show():
    def run(r, t):
        r.show()
        yield from ()
    return S('SysTaskCall', '$show;', run)


def task(name, run=None):
    def act(r, t):
        if run:
            run(r, t)
        yield from ()
    return S('SysTaskCall', f'{name};', act)


def hear_all():
    def run(r, t):
        r.hearing = not r.hearing
    return task('$all', run)


def watch():
    def run(r, t):
        r.watching += 1
    return task('$watch', run)


def hear_own():
    def run(r, t):
        t.own += ['gone', 'end', 'enter']
        if t.frames:
            t.frames[-1].own += ['end', 'gone']
    return task('$own', run)


def put(name, expression):
    def run(r, t):
        r.give(t, name, r.value(t, expression))
        yield from ()
    return S('Assignment', f'{name} = {expression};', run)


class Delay(S):
    def __init__(self, ticks, inner=None):
        super().__init__('DelayControl', f'#{ticks}' + ('' if inner else ';'))
        self.ticks, self.inner = ticks, inner

    def emit(self, lines):
        super().emit(lines)
        if self.inner:
            self.inner.emit(lines)

    def run(self, r, t):
        yield self.ticks
        if self.inner:
            yield from self.inner.go(r, t)


def wait(name, value):
    """Until a variable of the module has a value."""
    def run(r, t):
        if r.v[name] != value:
            yield lambda: r.v[name] == value
    return S('Wait', f'wait ({name} == {value});', run)


def event_control(name):
    def run(r, t):
        old = r.v[name]
        yield lambda: r.v[name] != old
    return S('EventControl', f'@({name});', run)


class Block(S):
    """begin ... end, a scope in a run if it has a name or declarations."""

    def __init__(self, *inner, name=None, vars=()):
        super().__init__('NamedBegin' if name else 'Begin',
                         'begin' + (f' : {name}' if name else ''))
        self.inner, self.name, self.vars = inner, name, vars

    def emit(self, lines):
        super().emit(lines)
        for name, value in self.vars:
            lines.append(f'automatic int {name} = {value};')
            if isinstance(value, Call):
                value.line = len(lines)
        for one in self.inner:
            one.emit(lines)
        lines.append('end')

    def body(self, r, t, frame):
        for one in self.inner:
            yield from one.go(r, t)

    def declare(self, r, t, frame):
        for name, _ in self.vars:
            frame.vars[name] = 0
        frame.at.append(self)
        for name, value in self.vars:
            if isinstance(value, Call):
                frame.vars[name] = yield from value.run(r, t)
            else:
                frame.vars[name] = r.value(t, value)
        frame.at.pop()

    def run(self, r, t):
        if not self.name and not self.vars:
            yield from self.body(r, t, None)
            return
        frame = r.push(t, self, self)
        try:
            yield from self.declare(r, t, frame)
            r.begin(frame)
            yield from self.body(r, t, frame)
        except Jump as jump:
            r.leave(frame)
            if jump.to is not frame:
                raise
            return
        r.leave(frame)


class Fork(Block):
    def __init__(self, join, *inner, name=None, vars=()):
        super().__init__(*inner, name=name, vars=vars)
        self.kind = 'NamedFork' if name else 'Fork'
        self.source, self.join = 'fork' + (f' : {name}' if name else ''), join

    def emit(self, lines):
        super().emit(lines)
        lines[-1] = self.join

    def body(self, r, t, frame):
        made = [Thread(t, one, t.scopes) for one in self.inner]
        for one in made:
            one.group = frame
            r.create(one)
        r.ready += made
        if self.join != 'join_none':
            enough = all if self.join == 'join' else any
            yield lambda: enough(one.ended for one in made)


class If(S):
    def __init__(self, condition, yes, no=None):
        super().__init__('IfElse' if no else 'If', f'if ({condition})')
        self.condition, self.yes, self.no = condition, yes, no

    def emit(self, lines):
        super().emit(lines)
        self.yes.emit(lines)
        if self.no:
            lines.append('else')
            self.no.emit(lines)

    def run(self, r, t):
        taken = self.yes if r.value(t, self.condition) else self.no
        if taken:
            yield from taken.go(r, t)


class Loop(S):
    """A loop, with a scope in a run if it declares its variable."""

    def __init__(self, form, name, count, inner):
        kind, text = {'for': ('For', f'for (int {name} = 0; {name} < {count}; {name}++)'),
                      'foreach': ('ForeachStmt', f'foreach (three[{name}])'),
                      'repeat': ('Repeat', f'repeat ({count})')}[form]
        super().__init__(kind, text)
        self.form, self.name, self.count, self.inner = form, name, count, inner

    def emit(self, lines):
        super().emit(lines)
        self.inner.emit(lines)

    def run(self, r, t):
        frame = None
        if self.form != 'repeat':
            frame = r.push(t, self, self)
            frame.vars[self.name] = 0
            r.begin(frame)
        try:
            for i in range(self.count):
                if frame:
                    frame.vars[self.name] = i
                try:
                    yield from self.inner.go(r, t)
                except Jump as jump:
                    if jump.to != 'continue':
                        raise
            if frame:
                frame.vars[self.name] = self.count
        except Jump as jump:
            if frame:
                r.leave(frame)
            if jump.to != 'break':
                raise
            return
        if frame:
            r.leave(frame)


class While(S):
    """A loop that calls functions between two executions of its body."""

    def __init__(self, form, test, inner, first=None, step=None):
        kind, text = {'while': ('While', f'while ({test} < 2)'), 'do': ('DoWhile', 'do'),
                      'for': ('For', f'for (int i = {first}; {test} < 2; i = {step})')}[form]
        super().__init__(kind, text)
        # What a for declares and what it does between is an assignment (37.74).
        self.form, self.test, self.inner = form, test, inner
        self.first, self.step = first and Taking('i', first), step and Taking('i', step)

    def emit(self, lines):
        super().emit(lines)
        self.inner.emit(lines)
        if self.form == 'do':
            lines.append(f'while ({self.test} < 2);')
        self.test.line = len(lines) if self.form == 'do' else self.line
        for one in filter(None, (self.first, self.step)):
            one.line = one.call.line = self.line

    def run(self, r, t):
        frame = None
        if self.form == 'for':
            frame = r.push(t, self, self)
            frame.vars['i'] = 0
            frame.at.append(self)
            yield from self.first.go(r, t)
            r.begin(frame)
        while True:
            if self.form != 'do' and (yield from self.test.run(r, t)) >= 2:
                break
            yield from self.inner.go(r, t)
            if self.form == 'do' and (yield from self.test.run(r, t)) >= 2:
                break
            if self.step:
                yield from self.step.go(r, t)
        if frame:
            r.leave(frame)


def jump(word, value=None):
    """A jump statement. The value of a function that returns so is not that
    of the variable with its name."""
    def run(r, t):
        raise Jump(word, value and r.value(t, value))
        yield
    return S({'break': 'Break', 'continue': 'Continue', 'return': 'ReturnStmt'}[word],
             f'{word} {value};' if value else f'{word};', run)


class Routine:
    """A task or a function: its head, its arguments and variables, and its
    body. The frames of a static one have no variables."""

    def __init__(self, head, name, args, vars, *inner, automatic=True):
        self.head, self.name, self.args, self.vars = head, name, args, vars
        self.inner, self.automatic = inner, automatic
        self.word = 'task' if 'task' in head else 'function'

    def emit(self, lines):
        arguments = ', '.join(f'input int {name}' for name in self.args)
        lines.append(f'{self.head} {self.name}({arguments});' if self.name != 'new'
                     else f'function new({arguments});')
        for name, value in self.vars:
            lines.append(f'int {name}' + ('' if value is None else f' = {value}') + ';')
        for one in self.inner:
            one.emit(lines)
        lines.append(f'end{self.word}')

    def run(self, r, t, given, origin):
        frame = r.push(t, self, origin)
        if ' int' in self.head:
            frame.vars[self.name] = 0
        frame.vars.update(given)
        for name, _ in self.vars:
            frame.vars[name] = 0
        for name, value in self.vars:
            frame.vars[name] = 0 if value is None else r.value(t, value)
        kept = frame.vars
        if not self.automatic:
            frame.vars = Hidden(kept)
        r.begin(frame)
        try:
            for one in self.inner:
                yield from one.go(r, t)
        except Jump as jump:
            r.leave(frame)
            if jump.to != 'return' and jump.to is not frame:
                raise
            if jump.value is not None:
                return jump.value
        r.leave(frame)
        return kept.get(self.name)


class Hidden(dict):
    """The variables of a static routine, which its frames do not have."""


class Call(S):
    def __init__(self, kind, routine, *given, through='', text=None):
        self.text = text or f'{through}{routine.name}({", ".join(map(str, given))})'
        super().__init__(kind, self.text + ';')
        self.routine, self.given = routine, given

    def __str__(self):
        return self.text

    def run(self, r, t):
        given = [(name, r.value(t, one)) for name, one in zip(self.routine.args, self.given)]
        return (yield from self.routine.run(r, t, given, self))


class Taking(S):
    """An assignment whose right-hand side is a call. The call is on its line."""

    def __init__(self, name, call):
        super().__init__('Assignment', f'{name} = {call};')
        self.name, self.call = name, call

    def emit(self, lines):
        super().emit(lines)
        self.call.line = self.line

    def run(self, r, t):
        value = yield from self.call.run(r, t)
        r.give(t, self.name, value)


def disable(name):
    """Ends the activations of a block or a routine, or the children."""
    def run(r, t):
        if name == 'fork':
            r.kill(t.children)
            return
        def of(frame):
            return getattr(frame.scope, 'name', None) == name
        for thread in list(r.threads):
            if thread is t or thread.ended:
                continue
            frame = next((f for f in thread.frames if of(f)), None)
            if frame is None:
                continue
            r.leave(frame)
            r.kill([c for c in thread.children if frame in c.around])
            r.drop(thread)
            thread.throw = Jump(frame)
            r.ready.append(thread)
        frame = next((f for f in t.frames if of(f)), None)
        if frame:
            r.leave(frame)
            r.kill([c for c in t.children if frame in c.around])
            raise Jump(frame)
        yield from ()
    return S('DisableFork' if name == 'fork' else 'Disable', f'disable {name};', run)


def wait_fork():
    def run(r, t):
        yield lambda: all(one.ended for one in t.children)
    return S('WaitFork', 'wait fork;', run)


class Process(S):
    """An initial or always procedure and its frame."""

    def __init__(self, word, body, control=None):
        super().__init__(word, word)
        self.body, self.control = body, control

    def emit(self, lines):
        lines.append(self.source + (f' @({self.control})' if self.control else ''))
        self.line = len(lines)
        self.body.emit(lines)

    def go(self, r, t):
        frame = r.push(t, self, 'Module')
        if self.control:
            frame.at.append(t.first)
            r.begin(frame)
            while True:
                old = r.v[self.control]
                yield lambda: r.v[self.control] != old
                yield from self.body.go(r, t)
        r.begin(frame)
        yield from self.body.go(r, t)


END = 30


def design(way, *items, before=()):
    """The source, one statement a line, and what an application sees. The
    items of the module are lines, routines and procedures."""
    lines = ['`timescale 1ns/1ns']
    processes = []

    def emit(item):
        if isinstance(item, str):
            lines.append(item)
            return
        if isinstance(item, Process):
            processes.append(item)
        item.emit(lines)
    for item in before:
        emit(item)
    for item in ('module top;', f'parameter string WAY = "{way}";', 'int n;', 'int three[3];',
                 *items, 'endmodule'):
        emit(item)
    r = Run(way)
    threads = []
    for one in processes:
        made = Thread(None, one)
        made.first = one.body
        if one.control:
            made.first = S('EventControl', '')
            made.first.line = one.line
        threads.append(made)
    for one in threads:
        r.create(one)
    # A procedure that waits at its event control does so from the start on.
    for one in threads:
        if one.body.control:
            r.step(one)
    r.ready = sorted((t for t in threads if not t.body.control),
                     key=lambda t: t.body.kind != 'always')
    r.go(END)
    return '\n'.join(lines) + '\n', r.lines


def scopes(make, waits):
    """What activates a scope around statements: its name, the declarations,
    and the body of a procedure. A function cannot wait."""
    inner = make()
    v = (('a', 3), ('b', 'a + n + 1'))
    then = lambda: put('n', 'n + 1')
    yield 'procedure', [], Block(*inner, then())
    yield 'one_statement', [], inner[0] if len(inner) == 1 else Delay(1, inner[-1])
    yield 'named', [], Block(Block(*inner, name='named'), then())
    yield 'variables', [], Block(Block(*inner, vars=v), then())
    yield 'nested', [], Block(Block(then(), Block(*inner, put('b', 'b + a'), vars=(('b', 7),)),
                                    name='outer', vars=(('a', 1),)))
    yield 'plain_in_named', [], Block(Block(Block(If('n == 0', Block(*inner))), name='named'))
    yield 'for', [], Block(Loop('for', 'i', 2, Block(*inner)), then())
    yield 'for_one_statement', [], Block(Loop('for', 'i', 2, inner[-1]), then())
    yield 'for_variables', [], Block(Loop('for', 'i', 2, Block(*inner, vars=(('a', 'i + 5'),))))
    yield 'repeat', [], Block(Loop('repeat', '', 2, Block(*inner, vars=(('a', 2),))), then())
    for join in ('join', 'join_any', 'join_none'):
        yield join, [], Block(Fork(join, Block(*inner), Block(*make(), vars=(('a', 4),))), then(),
                              show())
    yield 'join_in_named', [], Block(Block(Fork('join', *inner), then(), name='named'), then())
    yield 'fork_variables', [], Block(Fork('join_none', Block(*inner), put('a', 'a + 1'),
                                           name='f', vars=(('a', 4),)), then(), wait_fork(), show())
    yield 'forks_in_forks', [], Block(Fork('join_none', Block(
        Fork('join_none', Block(*inner, vars=(('b', 'a'),))), then(), vars=(('a', 6),))), Delay(1),
        show())
    task = Routine('task automatic', 't', ['a'], [('b', 'a + 1')], *inner, then())
    yield 'task', [task], Block(Call('TaskCall', task, 2), Call('TaskCall', task, 'n + 5'))
    yield 'task_in_variables', [task], Block(Block(Call('TaskCall', task, 'a'), vars=v))
    static = Routine('task', 't', ['a'], [], *inner, then(), automatic=False)
    yield 'static_task', [static], Block(Call('TaskCall', static, 2), then())
    low = Routine('task automatic', 'low', ['a'], [], *inner)
    high = Routine('task automatic', 'high', ['a', 'b'], [('c', 'a * b')],
                   Block(Call('TaskCall', low, 'c'), vars=(('d', 'c + 1'),)), then())
    yield 'task_in_task', [low, high], Block(Call('TaskCall', high, 2, 3))
    again = Routine('task automatic', 'again', ['a'], [])
    again.inner = (If('a > 0', Call('TaskCall', again, 'a - 1'), Block(*inner)), then())
    yield 'recursion', [again], Block(Call('TaskCall', again, 2))
    yield 'tasks_at_once', [task], Block(Fork('join', Call('TaskCall', task, 1),
                                              Call('TaskCall', task, 2)))
    for name, head, through in (('method', 'task', 'c.'), ('static_method', 'static task', 'C::'),
                                ('virtual_method', 'virtual task', 'c.')):
        method = Routine(head, 'm', ['a'], [('b', 'a + 1')], *inner)
        # A static method is called for no object.
        kind = 'TaskCall' if through == 'C::' else 'MethodTaskCall'
        yield name, ['class C;', method, 'endclass', 'C c = new;'], \
            Block(Call(kind, method, 4, through=through), then())
    if waits:
        return
    void = Routine('function automatic void', 'f', ['a'], [('b', 'a + 1')], *inner)
    yield 'void_function', [void], Block(Call('FuncCall', void, 3), then())
    number = Routine('function automatic int', 'f', ['a'], [('b', 'a + 1')], *inner,
                     put('f', 'a * b'))
    yield 'function', [number], Block(Taking('n', Call('FuncCall', number, 3)), then())
    yield 'function_in_variables', [number], Block(Block(
        Block(*make()), vars=(('x', Call('FuncCall', number, 2)), ('y', 'x + 1'))))
    static = Routine('function int', 'f', ['a'], [], *inner, put('f', 'a + 1'), automatic=False)
    yield 'static_function', [static], Block(Taking('n', Call('FuncCall', static, 3)), then())
    method = Routine('function int', 'm', ['a'], [('b', 'a + 1')], *inner, put('m', 'a * b'))
    yield 'function_method', ['class C;', method, 'endclass', 'C c = new;'], \
        Block(Taking('n', Call('MethodFuncCall', method, 4, through='c.')))
    yield 'foreach', [], Block(Loop('foreach', 'i', 3, Block(*inner)), then())


WAITS = {'now': lambda: [show()], 'delay': lambda: [Delay(2), show()],
         'delay_statement': lambda: [Delay(2, show())], 'wait': lambda: [wait('n', 7), show()],
         'event': lambda: [event_control('n'), show()],
         'twice': lambda: [Delay(1), show(), Delay(1), show()]}


def activations():
    """Each scope with each wait, for an application that asks from the inside
    and from another thread, that hears of everything from the start on, or
    that begins to hear in the middle of the run."""
    for wait_name, make in WAITS.items():
        for index, (name, _, _) in enumerate(scopes(make, wait_name != 'now')):
            for way, other in (('asked', lambda: Block(Delay(1), show(), Delay(4), put('n', 7))),
                               ('started', lambda: Block(Delay(5), put('n', 7))),
                               ('later', lambda: Block(Delay(1), hear_all(), Delay(4),
                                                       put('n', 7)))):
                if way == 'later' and wait_name == 'now':
                    continue
                _, items, body = list(scopes(make, wait_name != 'now'))[index]
                yield (f'{name}_{wait_name}_{way}',
                       *design('started' if way == 'started' else '', *items,
                               Process('initial', body), Process('initial', other())))
    # From a callback on a value, in the statement that gives it.
    make = lambda: [show(), watch(), put('n', 'n + 2'), Delay(1), put('n', 'n + 3')]
    now = lambda: [show(), watch(), put('n', 'n + 2')]
    for inner, waits in ((make, True), (now, False)):
        for index, (name, _, _) in enumerate(scopes(inner, waits)):
            _, items, body = list(scopes(inner, waits))[index]
            if not name.endswith('one_statement'):
                yield (f'{name}_changed{"" if waits else "_now"}',
                       *design('', *items, Process('initial', body)))
    # The first request is before there is a design.
    for wait_name in ('now', 'delay'):
        for index, (name, _, _) in enumerate(scopes(WAITS[wait_name], wait_name != 'now')):
            _, items, body = list(scopes(WAITS[wait_name], wait_name != 'now'))[index]
            yield (f'{name}_{wait_name}_loaded',
                   *design('loaded', *items, Process('initial', body)))


def endings():
    """How scopes end before their last statement, or with others in them."""
    then = lambda: put('n', 'n + 1')
    v = (('a', 3),)
    two = (('b', 'a + 1'),)

    def loop(word):
        return [], Block(Loop('for', 'i', 3, Block(Block(
            show(), If('i == 1', Block(put('a', 'a + i'), jump(word), vars=(('c', 'i'),))),
            Delay(1), vars=v), name='named')), show())

    def task(word, wait, *after):
        called = Routine('task automatic', 't', ['a'], two, Block(Loop('for', 'i', 3, Block(
            Delay(wait), If('i == 1', jump(word)), show()))), show())
        return [called], Block(Call('TaskCall', called, 1), show(), *after)

    def function():
        called = Routine('function automatic int', 'f', ['a'], two, Block(
            If('a > 1', Block(jump('return', 'a + b'), vars=(('c', 7),))), name='named'),
            put('f', 'a'), show())
        return [called], Block(Taking('n', Call('FuncCall', called, 1)),
                               Taking('n', Call('FuncCall', called, 2)), show())

    def itself(*around):
        return [], Block(Block(*around, Block(show(), disable('outer'), vars=v), show(),
                               name='outer', vars=(('a', 1),)), show())

    def called(kind):
        # The block that calls the task ends in the task.
        low = Routine('task automatic', 'low', ['a'], [], Block(
            Delay(1), show(), disable('outer'), vars=(('b', 2),)), show())
        return [low], Block(Block(Call('TaskCall', low, 5), show(), name='outer', vars=v), show())

    def other(inner, *items, name='outer', vars=v):
        return [*items], Block(Fork('join', Block(Block(*inner, show(), name=name, vars=vars),
                                                  show()),
                                    Block(Delay(2), disable(name), show(), Delay(1))), show())

    def with_children(join):
        return other([Fork(join, Block(Delay(5), show(), vars=(('c', 5),)),
                           Block(Fork('join', Delay(6), Block(Delay(7), vars=(('d', 6),))))),
                      Delay(9)])

    def waits_in_task():
        low = Routine('task automatic', 'low', ['a'], two, Block(Delay(9), name='held'))
        return other([Call('TaskCall', low, 5)], low)

    def of_a_task(count):
        low = Routine('task automatic', 'low', ['a'], two, Block(Delay(9), name='held'), show())
        return [low], Block(Fork('join', *[Block(Call('TaskCall', low, k), show())
                                           for k in range(count)],
                                 Block(Delay(2), disable('low'), show())), show())

    def forks(join, *before):
        return [], Block(Block(Fork(join, Block(Delay(1), show()), Block(
            Delay(4), show(), vars=(('b', 1),)), Block(Fork('join_none', Delay(8)), Delay(9))),
            *before, disable('fork'), show(), vars=v), show())
    yield 'break', *loop('break')
    yield 'continue', *loop('continue')
    yield 'return', *task('return', 1)
    yield 'break_in_task', *task('break', 1)
    yield 'return_of_function', *function()
    yield 'disable_itself', *itself()
    yield 'disable_itself_after_wait', *itself(Delay(1))
    yield 'disable_caller', *called('outer')
    yield 'disable_other', *other([Delay(9)])
    yield 'disable_other_in_block', *other([Block(Delay(9), vars=two)])
    yield 'disable_other_in_loop', *other([Loop('for', 'i', 9, Delay(1))])
    yield 'disable_other_without_variables', *other([Delay(9)], vars=())
    for join in ('join', 'join_any', 'join_none'):
        yield 'disable_other_with_children_' + join, *with_children(join)
    yield 'disable_other_in_task', *waits_in_task()
    yield 'disable_task', *of_a_task(1)
    yield 'disable_tasks', *of_a_task(2)
    yield 'disable_fork_after_join_any', *forks('join_any')
    yield 'disable_fork_after_join_none', *forks('join_none', Delay(2))
    yield 'disable_fork_at_once', *forks('join_none')


def ended():
    """The scopes that end so, asked and heard of. The later way begins to hear
    at a time of its own, in another thread."""
    for index, (name, _, _) in enumerate(endings()):
        for way in ('asked', 'started', 'later'):
            _, items, body = list(endings())[index]
            others = [Process('initial', Block(Delay(1), hear_all()))] if way == 'later' else []
            yield (f'{name}_{way}', *design('started' if way == 'started' else '', *items,
                                            Process('initial', body), *others))


def containers():
    """The kinds of procedures, and what can hold them."""
    for way in ('', 'started'):
        name = way or 'asked'
        held = Routine('task automatic', 't', ['a'], [], Delay(1), show())
        yield 'package_' + name, *design(way, 'import p::*;', Process('initial', Block(
            Call('TaskCall', held, 4, through='p::'), Call('TaskCall', held, 5))),
            before=['package p;', held, 'endpackage'])
    yield 'procedures', """`timescale 1ns/1ns
module top;
parameter string WAY = "started";
int n, c, d, f;
always @(n)
begin
#1;
c = c + 1;
end
always_comb
f = n + 1;
always_ff @(posedge n[0])
d <= d + 2;
always
begin
#4;
n = n + 1;
end
initial
begin
#5;
$show;
#4;
$finish(0);
end
final
begin
automatic int z = 3;
$show;
end
endmodule
""", """@0 start T1 from EventControl:5
@0 start T2 from Assignment:11
@0 start T3 from EventControl:12
@0 start T4 from Begin:15
@0 start T5 from Begin:20
@0 begin F1 of T3 from Module {}
@0 begin F2 of T1 from Module {}
@0 begin F3 of T4 from Module {}
@0 begin F4 of T5 from Module {}
@0 begin F5 of T2 from Module {}
@4 enter T4 from Begin:15
@4 enter T3 from EventControl:12
@4 enter T1 from EventControl:5
@4 enter T2 from Assignment:11
@5 enter T5 from Begin:20
@5
 T1 of none from EventControl:5 F2 from Module at DelayControl:7 {}
 T2 of none from Assignment:11 F5 from Module at nothing {}
 T3 of none from EventControl:12 F1 from Module at EventControl:12 {}
 T4 of none from Begin:15 F3 from Module at DelayControl:16 {}
 T5* of none from Begin:20 F4 from Module at SysTaskCall:22 {}
@5 enter T1 from EventControl:5
@8 enter T4 from Begin:15
@8 enter T2 from Assignment:11
@8 enter T1 from EventControl:5
@9 enter T5 from Begin:20
@9 start T6 from Begin:27
@9 begin F6 of T6 from Module {}
@9 begin F7 of T6 from Begin:27 {z=3}
@9
 T1 of none from EventControl:5 F2 from Module at DelayControl:7 {}
 T2 of none from Assignment:11 F5 from Module at nothing {}
 T3 of none from EventControl:12 F1 from Module at EventControl:12 {}
 T4 of none from Begin:15 F3 from Module at DelayControl:16 {}
 T5 of none from Begin:20 F4 from Module at DelayControl:23 {}
 T6* of none from Begin:27 F6 from Module at Begin:27 {} F7 from Begin:27 at SysTaskCall:29 {z=3}
@9 end F7 of T6 from Begin:27 {z=3}
@9 end F6 of T6 from Module {}
@9 end T6 from Begin:27""".split('\n')
    # A procedure is in an instance or in a generate scope.
    yield 'instances', """`timescale 1ns/1ns
interface joint;
task automatic t(input int a);
#1;
$show;
endtask
initial
#2 $show;
endinterface
module child;
parameter P = 0;
for (genvar g = 0; g < 1; g++)
begin : gen
initial
begin
#(3 + P);
$show;
end
end
endmodule
module top;
parameter string WAY = "";
joint i();
child #(1) c1();
child #(5) c2();
initial
i.t(5);
endmodule
""", """@1
 T1 of none from DelayControl:8 F1 from Interface:23 at DelayControl:8 {}
 T2 of none from Begin:15 F2 from GenScope:13 at DelayControl:16 {}
 T3 of none from Begin:15 F3 from GenScope:13 at DelayControl:16 {}
 T4* of none from TaskCall:27 F4 from Module at TaskCall:27 {} F5 from TaskCall:27 at SysTaskCall:5 {a=5}
@2
 T1* of none from DelayControl:8 F1 from Interface:23 at SysTaskCall:8 {}
 T2 of none from Begin:15 F2 from GenScope:13 at DelayControl:16 {}
 T3 of none from Begin:15 F3 from GenScope:13 at DelayControl:16 {}
@4
 T2* of none from Begin:15 F2 from GenScope:13 at SysTaskCall:17 {}
 T3 of none from Begin:15 F3 from GenScope:13 at DelayControl:16 {}
@8
 T3* of none from Begin:15 F3 from GenScope:13 at SysTaskCall:17 {}""".split('\n')


def lives():
    """What an application hears of one thread and one frame, what its handles
    are after their end, and callbacks that are removed."""
    waits = {'now': lambda: [hear_own(), show()],
             'delay': lambda: [hear_own(), Delay(2), show()],
             'twice': lambda: [hear_own(), Delay(1), Delay(1), show()]}
    for wait_name, make in waits.items():
        for index, (name, _, _) in enumerate(scopes(make, wait_name != 'now')):
            if name.endswith('one_statement'):
                continue
            for way in ('', 'started'):
                _, items, body = list(scopes(make, wait_name != 'now'))[index]
                yield (f'own_{name}_{wait_name}{way and "_" + way}',
                       *design(way, *items, Process('initial', body)))

    def left(*names):
        def run(r, t):
            r.lines.append(' '.join([f'@{r.time}', *names]))
        return task('$left', run)
    whole = ('frame', 'thread', 'variable', 'bit', 'iterator')
    keep = lambda: task('$keep')
    inner = lambda: [keep(), left(*whole), Delay(1), left(*whole)]
    v = (('a', 3),)
    t = Routine('task automatic', 't', ['a'], [], *inner())
    f = Routine('function automatic void', 'f', ['a'], [], keep(), left(*whole))
    low = Routine('task automatic', 'low', [], [], left(*whole), Delay(1), left(*whole))
    for name, items, body in (
            ('block', [], Block(*inner(), vars=v)),
            ('block_left_by_break', [], Loop('repeat', '', 1, Block(*inner(), jump('break'),
                                                                    vars=v))),
            ('task', [t], Call('TaskCall', t, 5)),
            ('function', [f], Call('FuncCall', f, 5)),
            ('block_that_calls', [low], Block(keep(), Call('TaskCall', low), left(*whole),
                                              vars=v)),
            ('block_that_is_disabled', [], Fork('join_any', Block(*inner(), Delay(9), name='held',
                                                                  vars=v),
                                                Block(Delay(3), disable('held'))))):
        thread = () if name.endswith('disabled') else ('thread',)
        yield 'kept_' + name, *design('', *items, Process('initial', Block(
            body, left(*thread), Delay(3), left(*thread))),
            Process('initial', Block(Delay(9), left())))
    # From one time to another, everything is heard of.
    for name, items, body in (
            ('block', [], Block(Block(Delay(3), vars=v), Block(Delay(3), vars=v))),
            ('fork', [], Block(Fork('join', Block(Delay(3), vars=v), Delay(3)), Delay(3)))):
        yield 'removed_' + name, *design('', *items, Process('initial', body), Process(
            'initial', Block(Delay(1), hear_all(), Delay(3), hear_all())))


# Declaration, vpiType, value, and what is put into which part with the value
# that the variable then has.
VARIABLES = (
    ('int a = -3', 'IntVar', '1' * 30 + '01', 'a', '101', '101'.zfill(32)),
    ('logic [7:0] v = 8\'b1x0z0011', 'Reg', '1x0z0011', 'v[1]', '0', '1x0z0001'),
    ('logic [99:0] w = 100\'h1_00000000_0000000f', 'Reg', '1'.zfill(36) + '1111'.zfill(64),
     'w[64]', 'x', '0' * 35 + 'x' + '1111'.zfill(64)),
    ('bit s = 1', 'BitVar', '1', 's', '0', '0'),
    ('logic [3:0] o', 'Reg', 'xxxx', 'o', '1z0x', '1z0x'),
    ('real x = 2.5', 'RealVar', '2.5', 'x', '1.5', '1.5'),
    ('shortreal y = 0.25', 'ShortRealVar', '0.25', 'y', '0.75', '0.75'),
    ('byte c = 8\'h41', 'ByteVar', '01000001', 'c[7]', '1', '11000001'),
    ('shortint si = 5', 'ShortIntVar', '101'.zfill(16), 'si', '11', '11'.zfill(16)),
    ('longint li = 6', 'LongIntVar', '110'.zfill(64), 'li[63]', '1', '1' + '110'.zfill(63)),
    ('integer in = \'x', 'IntegerVar', 'x' * 32, 'in', '0', '0' * 32),
    ('time ti = 5', 'TimeVar', '101'.zfill(64), 'ti', '1', '1'.zfill(64)),
    ('color e = GREEN', 'EnumVar', '101'.zfill(32), 'e', '0', '0' * 32),
    ('pair st = 8\'hc3', 'StructVar', '11000011', 'st.l', '1x11', '11001x11'),
    ('logic [1:0][3:0] pa = 8\'h5a', 'Reg', '01011010', 'pa[1][0]', '0', '01001010'),
    ('int u[3] = \'{1, 2, 3}', 'RegArray', ('1', '10', '11'), 'u[1]', '111', ('1', '111', '11')),
    ('bit [3:0] u2[1:0][2] = \'{\'{1, 2}, \'{3, 4}}', 'RegArray',
     ('0001', '0010', '0011', '0100'), None, None, None),
    ('real ur[2] = \'{0.5, 1.5}', 'RegArray', ('0.5', '1.5'), 'ur[0]', '9', ('9', '1.5')),
    ('string text = "text"', 'StringVar', 'text', None, None, None),
    ('event ev = heard', 'NamedEvent', 'none', None, None, None))
PARTS = (('v[3]', 'RegBit', 1, '0'), ('w[64]', 'RegBit', 1, '1'), ('st.h', 'Reg', 4, '1100'),
         ('st.h[1]', 'RegBit', 1, '0'), ('pa[1]', 'Reg', 4, '0101'),
         ('u[2]', 'IntVar', 32, '11'.zfill(32)), ('u2[1]', 'RegArray', 2, '[2] 0001 0010'),
         ('dyn[1]', 'IntVar', 32, '1000'.zfill(32)), ('dyn[2]', None, 0, ''),
         ('q[0]', 'Reg', 4, '1x01'), ('q[0][2]', 'RegBit', 1, 'x'))


def variables():
    """Every kind of variable in every kind of scope: what it is, its value, its
    parts, and a value from the application, which the design reads."""
    def shown(kind, value):
        if kind != 'RegArray':
            return value
        return ' '.join([f'[{len(value)}]', *(
            x if '.' in x or len(x) == 4 or x == '9' else x.zfill(32) for x in value)])
    names = [declared.split(' = ')[0].split()[-1].split('[')[0] for declared, *_ in VARIABLES]
    types = ['typedef enum {RED, GREEN = 5} color;',
             'typedef struct packed {logic [3:0] h; logic [3:0] l;} pair;', 'event heard;']
    more = ['int dyn[] = \'{7, 8}', 'logic [3:0] q[$] = \'{4\'b1x01}']
    tail = ['dyn RegArray [2]', 'q RegArray [1]']
    first = [f'{name} {kind} {shown(kind, value)}'
             for name, (_, kind, value, *_) in zip(names, VARIABLES)] + tail
    then = [f'{name} {kind} {shown(kind, value if path is None else after)}'
            for name, (_, kind, value, path, _, after) in zip(names, VARIABLES)] + tail
    parts = [f'{path} {kind} size={size}' + (f' {value}' if value else '') if kind
             else f'{path} absent' for path, kind, size, value in PARTS]
    uses = ['$vars;', *(f'$one("{path}");' for path, *_ in PARTS),
            *(f'$put("{path}", "{given}");' for _, _, _, path, given, _ in VARIABLES if path),
            '$vars;', '$display("%b %b %g %g %p %0d", v, w[64], x, y, u, c);']
    said = ['1x0z0001 x 1.5 0.75 \'{1, 7, 3} -63']
    declared = [d for d, *_ in VARIABLES] + more
    local = [d + ';' for d in declared]
    automatic = ['automatic ' + d for d in local]
    heads = {
        'block': ([], ['begin', *automatic, *uses, 'end']),
        'named_block': ([], ['begin : named', *automatic, *uses, 'end']),
        'fork': ([], ['fork', 'begin', *automatic, *uses, 'end', 'join']),
        'after_wait': ([], ['begin', *automatic, '#1;', *uses, 'end']),
        'task': (['task automatic t();', *local, *uses, 'endtask'], ['t();']),
        'function': (['function automatic void t();', *local, *uses, 'endfunction'], ['t();']),
        'method': (['class C;', 'task t();', *local, *uses, 'endtask', 'endclass', 'C c = new;'],
                   ['c.t();'])}
    for name, (items, body) in heads.items():
        text = '\n'.join(['module top;', 'parameter string WAY = "";', *types, *items, 'initial',
                          'begin', *body, 'end', 'endmodule', ''])
        yield 'variables_' + name, text, first + parts + then + said


def resumed():
    """A statement goes on after others in it have executed, and calls a
    function then: the frame that called stands in that statement."""
    for form in ('while', 'do', 'for'):
        for inside in ('one_statement', 'block', 'variables', 'wait'):
            for way in ('', 'started', 'later'):
                look = Routine('function automatic int', 'look', ['a'], [], show(),
                               put('look', 'a'))
                more = Routine('function automatic int', 'more', ['a'], [], show(),
                               put('more', 'a + 1'))
                variable = 'i' if form == 'for' else 'n'
                up = [] if form == 'for' else [put('n', 'n + 1')]
                body = {'one_statement': lambda: (up or [show()])[0],
                        'block': lambda: Block(*up, show()),
                        'variables': lambda: Block(*up, show(), vars=(('b', 5),)),
                        'wait': lambda: Block(*up, Delay(2), show())}[inside]()
                around = (Call('FuncCall', look, 0), Call('FuncCall', more, 'i'))
                tree = Block(While(form, Call('FuncCall', look, variable), body,
                                   *(around if form == 'for' else ())), show())
                others = [Process('initial', Block(Delay(1), hear_all()))] if way == 'later' else []
                yield (f'resumed_{form}_{inside}_{way or "asked"}',
                       *design('started' if way == 'started' else '', look, more,
                               Process('initial', tree), *others))


def arguments():
    """The arguments of a routine in each direction, of which a reference is to
    a variable of a module, of a frame, or to an element of a dynamic array."""
    body = ['$vars;', '$put("a", "1");', '$put("o", "1x0z");', '$put("b", "11");',
            '$put("r", "100");', '$vars;']
    word = lambda value: format(value % 2 ** 32, '032b')
    for routine, head in (('task', 'task automatic'), ('function', 'function automatic void')):
        for name, given, value in (('module', 'n', 6), ('frame', 'm', 7), ('element', 'k[1]', 9)):
            text = '\n'.join([
                'module top;', 'parameter string WAY = "";', 'int n = 6;',
                'int k[3] = \'{8, 9, 10};', f'{head} t(input int a, output logic [3:0] o, '
                'inout byte b, ref int r, const ref int q);', *body, f'end{routine}',
                'initial', 'begin', 'automatic int m = 7;',
                'automatic byte c = 5;', 'automatic logic [3:0] d;',
                f't(-2, d, c, {given}, {given});',
                f'$display("%b %0d %0d", d, c, {given});', 'end', 'endmodule', ''])
            yield f'arguments_{routine}_{name}', text, [
                f'a IntVar {word(-2)}', 'o Reg xxxx', 'b ByteVar 00000101',
                f'r IntVar {word(value)}', f'q IntVar {word(value)}',
                f'a IntVar {word(1)}', 'o Reg 1x0z', 'b ByteVar 00000011',
                f'r IntVar {word(4)}', f'q IntVar {word(4)}', '1x0z 3 4']


def declarations():
    """What a scope declares, in itself and not in a frame of it: static and
    automatic variables, with those that a routine has by its head (37.12)."""
    kinds = (('int {}', 'a', 'IntVar'), ('string {}', 's', 'StringVar'),
             ('int {}[2]', 'z', 'RegArray'), ('logic [3:0] {}', 'v', 'Reg'),
             ('event {}', 'e', 'NamedEvent'), ('event {}[2]', 'g', 'NamedEventArray'))
    for form in ('automatic', 'static', 'both'):
        lines, said = [], []
        for word in ('automatic', 'static'):
            if form in (word, 'both'):
                lines += [f'{word} {text.format(name + word[0])};' for text, name, _ in kinds]
                said += [f'{name}{word[0]} {kind} {word}' for _, name, kind in kinds]
        named = [*lines, '$declared("top.named");']
        heads = {
            'named_block': ([], ['begin : named', *named, 'end'], []),
            'fork': ([], ['fork : named', *named, 'join'], []),
            'block': ([], ['begin', *lines, '$declared("here");', 'end'], []),
            'for': ([], ['for (int i = 0; i < 1; i++)', '$declared("here");'], None)}
        for word in ('automatic', 'static'):
            for head, extra in ((f'task {word} t(input int i);', []),
                                (f'function {word} void t(input int i);', []),
                                (f'function {word} int t(input int i);', [f't IntVar {word}'])):
                name = f'{word}_{head.split()[0]}' + ('_result' if extra else '')
                ends = f'end{head.split()[0]}'
                call = ['void\'(t(1));' if extra else 't(1);']
                heads[name] = ([head, *lines, '$declared("top.t");', ends], call,
                               [f'i IntVar {word}', *extra])
                heads['block_in_' + name] = (
                    [head, 'begin : named', *lines, '$declared("top.t.named");', 'end', ends],
                    call, [])
        # A routine without a call has no storage (VPI_SPEC.md, "Scopes of
        # statements").
        heads['uncalled'] = (['task automatic t(input int i);', *lines, 'endtask'],
                             ['$declared("top.t");'], None)
        for name, (items, body, more) in heads.items():
            if more is None and form != 'automatic':
                continue
            text = '\n'.join(['module top;', 'parameter string WAY = "";', *items, 'initial',
                              'begin', *body, 'end', 'endmodule', ''])
            yield (f'declared_{name}_{form}', text,
                   ['i IntVar automatic'] if name == 'for' else
                   ['aa IntVar automatic', 'va Reg automatic'] if name == 'uncalled' else
                   sorted(said + more))


def refused():
    """What is not allowed, and what a declaration has without a frame."""
    yield 'refused', """module top;
parameter string WAY = "";
int n;
initial
begin
automatic int a = 1;
$refuse;
#2 $display("%0d", a);
end
endmodule
""", ['12 refused', '1']


def cases():
    for make in (activations, ended, containers, lives, resumed, variables, arguments,
                 declarations, refused):
        yield from make()
