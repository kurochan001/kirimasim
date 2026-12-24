#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The matrix of the callbacks and controls of assertions (VPI_SPEC.md,
"Callbacks and controls of assertions"; IEEE 1800-2023 clause 39): form of the
property x kind of assertion, control x way of asking for it x lock, and the
places of assertions.

The expected output is computed here: each form is a small automaton written
from the standard, whose attempts this file steps over the same stimulus.
tests/probes/vpi/assertion_callbacks.c prints what an application is told."""

PASS, VACUOUS, FAIL = 'pass', 'vacuous', 'fail'
# What an attempt keeps from the time it began (20.11).
ACTIONS = {'PassOn': ({PASS, VACUOUS}, set()), 'PassOff': (set(), {PASS, VACUOUS}),
           'FailOn': ({FAIL}, set()), 'FailOff': (set(), {FAIL}),
           'NonvacuousOn': ({PASS}, set()), 'VacuousOff': (set(), {VACUOUS})}


def tests(name, good, bad):
    """A state that reads one signal."""
    return lambda v: ([(name, v[name])], good if v[name] else bad)


def implies(v):
    if not v['a']:
        return [('a', 0)], VACUOUS
    return [('a', 1), ('b', v['b'])], PASS if v['b'] else FAIL


# form: its source and its states. A state gives the expressions that the
# attempt reads, whether each let it go on, and the next state.
FORMS = {
    'now': ('a', {'o': tests('a', PASS, FAIL)}),
    'delay': ('a ##1 b', {'o': tests('a', 1, FAIL), 1: tests('b', PASS, FAIL)}),
    'later': ('a ##2 b', {'o': tests('a', 1, FAIL), 1: lambda v: ([], 2),
                          2: tests('b', PASS, FAIL)}),
    'range': ('a ##[1:2] b', {'o': tests('a', 1, FAIL), 1: tests('b', PASS, 2),
                              2: tests('b', PASS, FAIL),
                              # In `cover sequence`, after its first match.
                              3: tests('b', PASS, FAIL)}),
    'times': ('a[*2] ##1 b', {'o': tests('a', 1, FAIL), 1: tests('a', 2, FAIL),
                              2: tests('b', PASS, FAIL)}),
    'overlapped': ('a |-> b', {'o': implies}),
    'next': ('a |=> b', {'o': tests('a', 1, VACUOUS), 1: tests('b', PASS, FAIL)}),
    'choice': ('if (a) b else ##1 b', {'o': lambda v: implies(v) if v['a'] else ([('a', 0)], 1),
                                       1: tests('b', PASS, FAIL)}),
    'negated': ('not (a ##1 b)', {'o': tests('a', 1, PASS), 1: tests('b', FAIL, PASS)}),
}
SEQUENCES = ('now', 'delay', 'later', 'range', 'times')
# The values of a and b at each clock event, at 5, 15, 25 ...
A = '1101100111010'
B = '0110101101001'


def values(tick):
    return {'a': int(A[tick]), 'b': int(B[tick])}


class Assertion:
    """One assertion, and what an application that watches it is told."""

    def __init__(self, name, form, kind='assert', watched=True, actions=False, instance=False):
        self.name, self.states, self.kind = name, FORMS[form][1], kind
        self.source = FORMS[form][0]
        self.watched, self.actions, self.instance = watched, actions, instance
        self.numbers = {}
        self.initial()
        self.locked = self.ended = self.unheard = False
        self.lines = []

    def initial(self):
        self.live, self.on, self.stepped = [], True, set()
        self.acts = {PASS, VACUOUS, FAIL}

    def state(self, state):
        if state == 'o':
            return 'o'
        if state in (PASS, VACUOUS):
            return 'x'
        return f's{self.numbers.setdefault(state, len(self.numbers) + 1)}'

    def tell(self, time, reason, start=None, more=''):
        of = '' if start is None else f' of {start}'
        if self.watched and not self.ended and not (self.unheard and reason.startswith('Step')):
            self.lines.append(f'@{time} {self.name} {reason}{of}{more}')
        if self.instance and reason in ('Start', 'Success', 'Failure'):
            self.lines.append(f'@{time} ={self.name} {reason}{of}{more}')

    def clock(self, time, tick, disabled=False):
        if self.on and not self.ended:
            self.tell(time, 'Start', time)
            self.live.append([time, 'o', set(self.acts), False])
        if disabled:
            self.disable(time)
        for attempt in list(self.live):
            self.step(time, attempt, values(tick))

    def disable(self, time):
        for attempt in self.live:
            self.tell(time, 'DisabledEvaluation', attempt[0])
        self.live = []

    def step(self, time, attempt, v):
        start, state, acts, matched = attempt
        reads, following = self.states[state](v)
        # In `cover sequence` each match counts, and the attempt goes on.
        after = following
        if self.kind == 'cover sequence' and following == PASS and self.name == 'range' and state == 1:
            after = 3
        good = [name for name, held in reads if held]
        bad = [name for name, held in reads if not held]
        failed = following == FAIL and not matched
        by = bad[-1:] or good[-1:]
        if start in self.stepped:
            shown = [name for name in good if name not in by] + by if failed else good
            arrow = f'{self.state(state)}->{"" if failed else self.state(following)}'
            if following == FAIL and not failed:
                arrow = f'{self.state(state)}->{self.state(state)}'
            self.tell(time, 'StepFailure' if failed else 'StepSuccess', start,
                      f' [{", ".join(shown)}] {arrow}')
        if following in (PASS, VACUOUS) or failed:
            self.tell(time, {PASS: 'Success', VACUOUS: 'VacuousSuccess', FAIL: 'Failure'}[following],
                      start, f' by {by[0]}' if failed else '')
            if self.actions and following in acts and not (failed and self.kind == 'cover'):
                self.lines.append(f'@{time} {self.name} runs {"fail" if failed else "pass"}')
        attempt[1], attempt[3] = after, matched or following == PASS
        if after in (PASS, VACUOUS, FAIL):
            self.live.remove(attempt)

    def control(self, time, what, named):
        """A control of $assertcontrol or of vpi_control."""
        if self.ended or (self.locked and what not in ('Unlock', 'End')):
            return
        if what in ('Lock', 'Unlock'):
            self.locked = what == 'Lock'
        elif what in ('On', 'Off'):
            self.on = what == 'On'
        elif what in ('Kill', 'Reset', 'End'):
            if what == 'Kill':
                for attempt in self.live:
                    self.tell(time, 'Kill')
            acts, stepped = self.acts, self.stepped
            self.initial()
            if what == 'Kill':
                self.on, self.acts, self.stepped = False, acts, stepped
        else:
            on, off = ACTIONS[what]
            self.acts = (self.acts | on) - off
        if named:
            for reason in REASONS[what]:
                self.tell(time, reason)
        if what == 'End':
            self.ended = True

    def kill(self, time, start):
        for attempt in [x for x in self.live if x[0] == start and not self.locked]:
            self.tell(time, 'Kill')
            self.live.remove(attempt)


# control: its number in $assertcontrol, the reasons it gives an assertion that
# is named, its operation on one assertion, and its name for all of them.
CONTROLS = {'Lock': (1, 'Lock', 'Lock'), 'Unlock': (2, 'Unlock', 'Unlock'),
            'On': (3, 'Enable', 'On'), 'Off': (4, 'Disable', 'Off'),
            'Kill': (5, None, 'Kill'),
            'PassOn': (6, 'EnablePassAction', 'EnablePassAction'),
            'PassOff': (7, 'DisablePassAction', 'DisablePassAction'),
            'FailOn': (8, 'EnableFailAction', 'EnableFailAction'),
            'FailOff': (9, 'DisableFailAction', 'DisableFailAction'),
            'NonvacuousOn': (10, 'EnableNonvacuousAction', 'EnableNonvacuousAction'),
            'VacuousOff': (11, 'DisableVacuousAction', 'DisableVacuousAction'),
            'Reset': (None, 'Reset', 'Reset'), 'End': (None, None, 'End')}
REASONS = {name: [row[1]] if row[1] else [] for name, row in CONTROLS.items()}
REASONS['Kill'] = ['Reset', 'Disable']  # Table 20-8


def place(line):
    """The time of a line, and the assertion or the system that it is about."""
    time, _, rest = line.partition(' ')
    return (int(time[1:]), rest.split(' ')[0]) if time[1:].isdigit() else (-1, '')


def arrange(lines):
    """What is told of one assertion keeps its order. Within one time the
    order of the assertions themselves is free."""
    return sorted(lines, key=place)


def ordered(lines):
    """Within one time an attempt begins before any goes on, and the actions
    run after the callbacks."""
    def key(line):
        what = (line.split(' ') + ['', ''])[2]
        return (*place(line), 0 if what == 'Start' else 1 if what.startswith('Step') else
                3 if what == 'runs' else 2)
    return sorted(lines, key=key)


STIMULUS = ''.join(f'if (tick == {i}) begin a = {A[i]}; b = {B[i]}; end\n' for i in range(len(A)))
CLOCK = f"""int tick;
always #5 clk = ~clk;
always @(negedge clk) begin tick++; {STIMULUS.replace(chr(10), ' ')} end
initial begin a = {A[0]}; b = {B[0]}; end"""
END = 10 * len(A) + 1


def design(setup, body, calls, before='', finish=END):
    """`calls` are statements with their times."""
    lines = [before, 'module top;', 'bit clk, a, b;', CLOCK, setup, body, 'initial begin']
    now = 0
    for time, text in sorted(calls, key=lambda x: x[0]):
        lines.append((f'#{time - now} ' if time != now else '') + text)
        now = time
    lines += [f'#{finish - now} $finish(0);', 'end', 'endmodule', '']
    return '\n'.join(x for x in lines if x)


def told(assertions, controls=(), finish=END):
    """Steps the assertions over the clock events and the controls."""
    moments = [(5 + 10 * i, 'clock', i) for i in range((finish - 1) // 10)]
    moments += [(time, 'control', act) for time, act in controls]
    for time, what, act in sorted(moments, key=lambda x: (x[0], x[1])):
        if what == 'control':
            act(time)
            continue
        for x in assertions:
            x.clock(time, act)
    return [line for x in assertions for line in x.lines]


def statement(x, clock='@(posedge clk) '):
    actions = ';' if x.kind.startswith('cover') else ' else;'
    if x.actions:
        actions = f' $display("@%0d {x.name} runs pass", $time);'
        if not x.kind.startswith('cover'):
            actions = actions[:-1] + f'; else $display("@%0d {x.name} runs fail", $time);'
    word = x.kind if ' ' in x.kind else x.kind + ' property'
    return f'{x.name.split(".")[-1]}: {word} ({clock}{x.source})' + actions


def forms():
    """Every form of a property in every kind of assertion, with the steps of
    every second attempt."""
    for kind in ('assert', 'assume', 'cover', 'cover sequence'):
        names = SEQUENCES if kind == 'cover sequence' else FORMS
        xs = [Assertion(name, name, kind, actions=kind != 'cover sequence') for name in names]
        for x in xs:
            x.stepped = set(range(5, END, 20))
        calls = [(0, f'$watch({", ".join(chr(34) + "top." + x.name + chr(34) for x in xs)});')]
        calls += [(0, f'$control("EnableStep", "top.{x.name}", {time});')
                  for x in xs for time in sorted(x.stepped)]
        yield (f'forms_of_{kind.replace(" ", "_")}',
               design('', '\n'.join(statement(x) for x in xs), calls), told(xs))


def instances():
    """A named property or sequence as the whole property of an assertion, whose
    instance has callbacks of its own (39.4.2)."""
    xs = [Assertion(name, name, instance=True) for name in FORMS]
    declared = []
    for x in xs:
        word = 'sequence' if x.name in SEQUENCES else 'property'
        declared.append(f'{word} named_{x.name}(p, q); {x.source.replace("a", "p").replace("b", "q")}; '
                        f'end{word}')
        x.source = f'named_{x.name}(a, b)'
    calls = [(0, f'$watch("top.{x.name}", "=top.{x.name}");') for x in xs]
    yield ('forms_of_instances',
           design('\n'.join(declared), '\n'.join(statement(x) for x in xs), calls), told(xs))


def ways():
    """Each control in each way of asking for it, for two instances of a module
    of which one is named, unlocked and locked."""
    for control, (number, one, every) in CONTROLS.items():
        for way in ('one', 'system', 'scope', 'task', 'task_list'):
            if way == 'one' and one is None or way.startswith('task') and number is None:
                continue
            for lock in (False, True):
                if lock and control in ('Lock', 'Unlock'):
                    continue
                xs = [Assertion(f'{u}.{name}', name, actions=True)
                      for u in ('u1', 'u2') for name in ('delay', 'next')]
                system = []

                def ask(what, xs=xs, way=way, system=system):
                    def act(time):
                        over = all(x.ended for x in xs)
                        named = way in ('one', 'task_list')
                        reached = [x for x in xs if way in ('system', 'task') or
                                   (x is xs[0] if way == 'one' else x.name.startswith('u1'))]
                        for x in reached:
                            x.control(time, what, named)
                            # 39.5.1: that of the system, locked or not.
                            x.unheard |= what == 'Reset' and not named
                        # The end of a scope is not that of the system.
                        if not over and not named and not (what == 'End' and way == 'scope'):
                            system.append(f'@{time} system {CONTROLS[what][2]}')
                    return act

                def text(what, way=way):
                    number, one, every = CONTROLS[what]
                    if way == 'one':
                        return f'$control("{one}", "top.u1.delay");'
                    if way in ('system', 'scope'):
                        return f'$control("Sys{every}", "{"top.u1" if way == "scope" else ""}");'
                    listed = ', 0, top.u1' if way == 'task_list' else ''
                    return f'$assertcontrol({number}, 15, 7{listed});'

                steps = [(28, control), (58, {'Off': 'On', 'Kill': 'On', 'PassOff': 'PassOn',
                                              'FailOff': 'FailOn', 'VacuousOff': 'NonvacuousOn',
                                              'Lock': 'Unlock'}.get(control, control))]
                if lock:
                    steps = [(18, 'Lock'), *steps, (68, 'Unlock'), (78, control)]
                if control == 'Reset':  # It turns the actions on again.
                    steps.append((22, 'PassOff'))
                if control == 'End':  # Nothing has an effect after it.
                    steps.append((88, 'Reset'))
                calls = [(0, '$watch(' + ', '.join(f'"top.{x.name}"' for x in xs) + ');')]
                calls += [(time, text(what)) for time, what in steps]
                asked = [(time, ask(what)) for time, what in steps]
                if control == 'Reset':
                    calls.append((92, '$control("EnableStep", "top.u1.delay", 95);'))
                    asked.append((92, lambda time, x=xs[0]: x.stepped.add(95)))
                expected = told(xs, asked) + system
                body = ''.join(f'module held(input clk, a, b);\n'
                               + '\n'.join(statement(x) for x in xs[:2]) + '\nendmodule\n')
                body = body.replace('u1.', '%m.').replace('"@%0d %m.', '"@%0d %s')
                for x in xs[:2]:
                    short = x.name.split('.')[-1]
                    body = body.replace(f'%s{short} runs pass", $time', f'%s.{short} runs pass", $time, who')
                    body = body.replace(f'%s{short} runs fail", $time', f'%s.{short} runs fail", $time, who')
                body = body.replace('module held(', 'module held #(string who = "")(')
                name = '_'.join([control.lower(), 'by', way] + ['locked'] * lock)
                yield (name, design('held #("u1") u1(clk, a, b); held #("u2") u2(clk, a, b);', '',
                                    calls, before=body), expected)


def attempts():
    """The controls of one attempt, by the time it began (39.5.2)."""
    x = Assertion('range', 'range', actions=True)
    acts = [(3, 'EnableStep', 5), (3, 'EnableStep', 15), (12, 'DisableStep', 15),
            (12, 'EnableStep', 35), (38, 'Kill', 35), (38, 'Kill', 25), (42, 'EnableStep', 65),
            (42, 'EnableStep', 85), (68, 'Reset', None), (72, 'EnableStep', 85),
            (82, 'Lock', None), (88, 'Kill', 85), (98, 'Unlock', None), (118, 'Kill', 115)]

    def act(what, start):
        def run(time):
            if what == 'EnableStep':
                x.stepped.add(start)
            elif what == 'DisableStep':
                x.stepped.discard(start)
            elif what == 'Kill':
                x.kill(time, start)
            else:
                x.control(time, what, True)
        return run
    calls = [(0, '$watch("top.range");')]
    calls += [(time, f'$control("{what}", "top.range"{"" if start is None else f", {start}"});')
              for time, what, start in acts]
    yield ('controls_of_attempts', design('', statement(x), calls),
           told([x], [(time, act(what, start)) for time, what, start in acts]))


def disabled():
    """A disable condition, which is not sampled, and the default one."""
    for where, setup, clock in (('written', '', '@(posedge clk) disable iff (r) '),
                                ('default', 'default disable iff r;', '@(posedge clk) ')):
        x = Assertion('range', 'range')
        high = [(38, 1), (48, 0), (72, 1), (98, 0)]

        def step(level, x=x):
            def run(time):
                x.held = level
                if level:
                    x.disable(time)
            return run
        x.held = 0
        clocked = x.clock
        x.clock = lambda time, tick, x=x, clocked=clocked: clocked(time, tick, x.held)
        calls = [(0, '$watch("top.range");')] + [(time, f'r = {level};') for time, level in high]
        yield (f'disabled_by_{where}', design(f'bit r; {setup}', statement(x, clock), calls),
               told([x], [(time, step(level)) for time, level in high]))


def immediate():
    """An immediate assertion that runs at each clock event: each kind and each
    directive, with the controls and the queue of the deferred ones."""
    for timing in ('', '#0 ', 'final '):
        for kind in ('assert', 'assume', 'cover'):
            word = kind + ' ' + timing
            lines, on = [], True
            for tick, time in enumerate(range(5, END - 5, 10)):
                if time == 45:  # Disabled at 42, enabled at 52.
                    continue
                # A second evaluation at 25, 65 and 85 comes after it was reset,
                # killed or flushed, which a deferred result does not live through.
                a = int(A[tick])
                result = 'Success' if a else 'Failure'
                more = '' if a else ' by a'
                lines.append(f'@{time} now Start of {time}')
                lost = timing and time in (25, 65, 85)
                if not lost:
                    lines.append(f'@{time} now {result} of {time}{more}')
                if time == 25:
                    lines.append('@25 now Reset')
                if time == 65 and timing:
                    lines.append('@65 now Kill')
            lines += ['@42 now Disable', '@52 now Enable']
            body = f"""always @(posedge clk) begin : body
now: {word}(a){"" if kind == "cover" else " else"};
if ($time == 25) $control("Reset", "top.body.now");
if ($time == 65) $control("Kill", "top.body.now", 65);
if ($time == 85) disable body;
end"""
            calls = [(0, '$watch("top.body.now");'), (42, '$control("Disable", "top.body.now");'),
                     (52, '$control("Enable", "top.body.now");')]
            yield (f'immediate_{(timing.strip(" #") or "simple")}_{kind}',
                   design('', body, calls), [x.replace(' now ', ' body.now ') for x in lines])


def aborts():
    """An abort that happens between the clock events, which is no step, and
    one that is looked for at them."""
    for name in ('accept_on', 'reject_on', 'sync_accept_on', 'sync_reject_on'):
        x = Assertion('range', 'range')
        x.stepped = {5, 45, 85}
        result = ('VacuousSuccess of {}' if 'accept' in name else 'Failure of {} by r')
        held = {'r': 0}
        # High at 52..58, so also at the clock event at 55, and at 88..92, where
        # the next time step is the falling edge at 90. The value is sampled.
        moves = [(52, 1), (58, 0), (88, 1), (92, 0)]

        def abort(time, x=x, result=result):
            for attempt in x.live:
                x.tell(time, result.format(attempt[0]))
            x.live = []

        def change(level, held=held):
            def run(time):
                held['r'] = level
            return run
        clocked = x.clock

        def clock(time, tick, x=x, held=held, clocked=clocked, name=name, abort=abort):
            if not held['r']:
                clocked(time, tick)
                return
            x.tell(time, 'Start', time)
            x.live.append([time, 'o', set(x.acts), False])
            for attempt in x.live:
                if attempt[0] in x.stepped:
                    what = 'StepSuccess' if 'accept' in name else 'StepFailure'
                    x.tell(time, what, attempt[0], f' [r] {x.state(attempt[1])}->' +
                           ('x' if 'accept' in name else ''))
            abort(time)
        x.clock = clock
        calls = [(0, '$watch("top.range");')] + [(time, f'r = {level};') for time, level in moves]
        calls += [(0, f'$control("EnableStep", "top.range", {time});') for time in x.stepped]
        yield (f'aborted_by_{name}',
               design('bit r;', f'range: assert property (@(posedge clk) {name}(r) {x.source}) else;',
                      calls),
               told([x], [(time, change(level)) for time, level in moves] +
                    ([] if name.startswith('sync') else [(90, abort)])))


def two_clocks():
    """An attempt goes on at the events of the clock that it waits for."""
    x = Assertion('both', 'delay')
    x.stepped = {15, 45, 85}
    lines, waiting = x.lines, []
    # The second clock ticks at 8, 28, 48 ...: the first of them after a
    # clock event ends every attempt that waits.
    moments = sorted([(5 + 10 * i, 'first', i) for i in range(len(A))] +
                     [(8 + 20 * i, 'second', i) for i in range(len(A) // 2 + 1)])
    for time, which, i in moments:
        v = values((time + 5) // 10 - 1 if which == 'first' else time // 10)
        if time > END:
            continue
        if which == 'first':
            x.tell(time, 'Start', time)
            if time in x.stepped:
                x.tell(time, 'StepSuccess' if v['a'] else 'StepFailure', time,
                       ' [a] o->' + (x.state(1) if v['a'] else ''))
            if v['a']:
                waiting.append(time)
            else:
                x.tell(time, 'Failure', time, ' by a')
            continue
        for start in waiting:
            if start in x.stepped:
                x.tell(time, 'StepSuccess' if v['b'] else 'StepFailure', start,
                       f' [b] {x.state(1)}->' + ('x' if v['b'] else ''))
            x.tell(time, 'Success' if v['b'] else 'Failure', start, '' if v['b'] else ' by b')
        waiting = []
    calls = [(0, '$watch("top.both");')]
    calls += [(0, f'$control("EnableStep", "top.both", {time});') for time in x.stepped]
    yield ('two_clocks',
           design('bit other; initial begin #8 other = 1; forever #10 other = ~other; end',
                  'both: assert property (@(posedge clk) a ##1 @(posedge other) b) else;', calls),
           lines)


def future():
    """39.4.2.1: with a function of the next tick of the global clock, the
    application is told at that tick what happened before it, and when."""
    def after(time):
        # The global clock ticks at 2, 5, 12, 15, 22 ...
        return time - time % 10 + next(x for x in (2, 5, 12) if x > time % 10)

    # The attempts end between the clock events, with a step that waits for its
    # tick and without one: killed, or by the disable condition.
    for case, kills, high in (('killed_at_once', [88], []), ('killed_later', [93], []),
                              ('disabled', [], [(43, 1), (48, 0), (88, 1), (98, 0)])):
        lines, live, held = [], [], 0

        def say(time, text):
            if after(time) <= END:
                start = text.partition(' of ')
                lines.append(f'@{time} future {start[0]} told {after(time)}'
                             + (f' of {start[2]}' if start[2] else ''))
        moments = [(5 + 10 * tick, 'clock', tick) for tick in range(len(A) - 1)]
        moments += [(time, 'kill', 0) for time in kills] + [(time, 'level', x) for time, x in high]
        for time, what, x in sorted(moments):
            if what == 'kill':
                for start in live:
                    say(time, 'Kill')
                live = []
            elif what == 'level':
                held = x
                for start in live if held else []:
                    say(time, f'DisabledEvaluation of {start}')
                live = [] if held else live
            else:
                say(time, f'Start of {time}')
                if held:
                    say(time, f'DisabledEvaluation of {time}')
                    continue
                for start in live:
                    good = B[x] == '1'
                    say(time, f'{"Success" if good else "Failure"} of {start}'
                              f'{"" if good else " by b"}')
                # It sees the value that begins between the two clock events.
                live = [time] if A[x + 1] == '1' else []
                if not live:
                    say(time, f'VacuousSuccess of {time}')
        calls = [(0, '$watch("top.future");')]
        calls += [(time, f'$control("Kill", "top.future", {time // 10 * 10 - 5});'
                   if time % 10 < 5 else f'$control("Kill", "top.future", {time // 10 * 10 + 5});')
                  for time in kills] + [(time, f'r = {level};') for time, level in high]
        yield (f'future_function_{case}',
               design('bit r, g; initial #2 forever begin g = 1; #1 g = 0; #2 g = 1; #1 g = 0; #6; '
                      'end\nglobal clocking @(posedge g); endclocking',
                      'future: assert property (@(posedge clk) disable iff (r) '
                      '$future_gclk(a) |=> b) else;', calls), lines)


def below():
    """A scope stands for what is in it and in the instances below it (39.5.1)."""
    xs = [Assertion(name, 'next') for name in ('m.next', 'm.i.next', 'i.next')]
    text = statement(Assertion('next', 'next'))
    system = []

    def ask(what):
        def run(time):
            for x in xs[:2]:
                x.control(time, what, False)
            system.append(f'@{time} system {CONTROLS[what][2]}')
        return run
    calls = [(0, '$watch(' + ', '.join(f'"top.{x.name}"' for x in xs) + ');'),
             (28, '$control("SysOff", "top.m");'), (58, '$control("SysOn", "top.m");')]
    yield ('scope_with_instances',
           design('mid m(clk, a, b); inner i(clk, a, b);', '', calls,
                  before=f'module inner(input clk, a, b); {text} endmodule\n'
                         f'module mid(input clk, a, b); inner i(clk, a, b); {text} endmodule'),
           told(xs, [(28, ask('Off')), (58, ask('On'))]) + system)


def one_of_two():
    """Killing an attempt leaves the others."""
    for start in (85, 95):
        x = Assertion('range', 'range')
        yield (f'kill_of_{start}',
               design('', statement(x), [(0, '$watch("top.range");'),
                                         (98, f'$control("Kill", "top.range", {start});')]),
               told([x], [(98, lambda time, x=x, start=start: x.kill(time, start))]))


def relay():
    """A callback that removes itself and places another is not told of the
    event at hand again."""
    yield ('placed_by_a_callback',
           design('', statement(Assertion('now', 'now')), [(0, '$relay("top.now");')]),
           [f'@{5 + 10 * i} relay {i} of {5 + 10 * i}' for i in range(6)])


def refusals():
    """What gives an error and no callback or control."""
    body = '''property p; a ##1 b; endproperty
sequence s; a ##1 b; endsequence
property q; a |-> s; endproperty
whole: assert property (@(posedge clk) p) else;
part: assert property (@(posedge clk) a |-> s) else;
initial begin : waits expect (@(posedge clk) p) else; end'''
    yield 'refusals', design('', body, [(1, '$refuse;')]), [
        'part of a property: a callback on a property or sequence instance that is not the whole '
        'property of an assertion is unsupported',
        'part of a declaration: placed',
        'kill of an instance: unsupported reason of an assertion callback',
        'system reason: unsupported reason of an assertion callback',
        'no reason: unsupported reason of an assertion callback',
        'module: an assertion callback needs an assertion',
        'no routine: invalid VPI callback registration',
        'control of an instance: a control of an assertion needs an assertion statement',
        'control of a module: a control of an assertion needs an assertion statement',
        'other step: the only step control is vpiAssertionClockSteps',
        'system control of an assertion: a control of the assertion system needs a scope or NULL',
        'good: placed',
        'after the end: the assertion system has ended',
        'after the end: the assertion system has ended',
        '@1 system End']


def removed():
    """No callback after its removal, and one placed later knows when the
    attempts of before began."""
    x = Assertion('range', 'range')

    def watch(on):
        def run(time):
            x.watched = on
        return run
    yield ('removed_and_placed_again',
           design('', statement(x), [(0, '$watch("top.range");'), (18, '$unwatch;'),
                                     (38, '$watch("top.range");')]),
           told([x], [(18, watch(False)), (38, watch(True))]))


# Assertions here have no object yet (VPI_SPEC.md, "Assertions").
MISSING = ('checker',)
# place: the text before the module and inside it, around {}.
CONCURRENT = {'module': ('', '{}'), 'generate': ('', 'if (1) begin : g {} end'),
              'loop': ('', 'for (genvar i = 0; i < 1; i++) begin : g {} end'),
              'interface': ('interface held(input clk, a, b); {} endinterface', 'held u(clk, a, b);'),
              'program': ('program held(input clk, a, b); {} endprogram', 'held u(clk, a, b);'),
              'checker': ('checker held(logic clk, a, b); {} endchecker', 'held u(clk, a, b);'),
              'procedure': ('', 'always @(posedge clk) {}')}
IMMEDIATE = {'always': ('', 'always @(posedge clk) begin {} end'),
             'function': ('', 'function automatic void f(); {} endfunction '
                          'always @(posedge clk) f();'),
             'task': ('', 'task automatic t(); {} endtask always @(posedge clk) t();'),
             'static_task': ('', 'task t(); {} endtask always @(posedge clk) t();'),
             'class': ('class C; function void f(); {} endfunction endclass',
                       'C c = new; always @(posedge clk) c.f();'),
             'classes': ('class C #(int W = 1); function void f(); {} endfunction endclass',
                         'C #(2) c = new; C #(3) d = new; '
                         'always @(posedge clk) if (tick % 2) c.f(); else d.f();'),
             'package': ('package p; function automatic void f(bit v); {} endfunction endpackage',
                         'always @(posedge clk) p::f(a);'),
             'fork': ('', 'always @(posedge clk) fork begin {} end join_none'),
             'called_twice': ('', 'function automatic void f(); {} endfunction '
                              'always @(posedge clk) if (tick % 2) f(); else begin f(); end')}


def places():
    """An assertion says the same wherever it is written."""
    for place, (before, around) in CONCURRENT.items():
        x = Assertion('next', 'next')
        text = statement(x, '' if place == 'procedure' else '@(posedge clk) ')
        yield (f'concurrent_in_{place}',
               design('', around.replace('{}', text), [(0, '$watch("*");')],
                      before=before.replace('{}', text)), [] if place in MISSING else told([x]))
    for place, (before, around) in IMMEDIATE.items():
        lines = []
        read = 'v' if place == 'package' else 'a'
        text = f'now: assert ({"v" if place == "package" else "top.a"}) else;'
        for tick, time in enumerate(range(5, END - 5, 10)):
            lines += [f'@{time} now Start of {time}',
                      f'@{time} now ' + (f'Success of {time}' if A[tick] == '1' else
                                         f'Failure of {time} by {read}')]
        lines = [] if place in MISSING else lines
        yield (f'immediate_in_{place}',
               design('', around.replace('{}', text), [(0, '$watch("*");')],
                      before=before.replace('{}', text)), lines)


def cases():
    for make in (forms, instances, ways, below, attempts, one_of_two, disabled, immediate, aborts,
                 two_clocks, future, refusals, removed, relay, places):
        for name, source, expected in make():
            system = ['@0 system Initialized', '@0 system On']
            if not any(line.endswith(' system End') for line in expected):
                system.append(f'@{END} system End')
            yield name, source, ordered(system[:2] + expected + system[2:])
