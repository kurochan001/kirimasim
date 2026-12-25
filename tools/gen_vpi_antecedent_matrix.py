#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The matrix of cbKirimasimAssertionAntecedent, what kirimasim adds to VPI to
tell when the antecedent of an assertion matched (VPI_SPEC.md, "Callbacks and
controls of assertions"): random sequences as antecedents x the four operators
x a second implication inside, and by hand the kinds of assertion, what ends an
attempt, several clocks, local variables, and the numbers of implications.

The expected output is computed here, from the matches of a sequence as the
standard defines them (IEEE 1800-2023 16.9 and Annex F.5), over the values of
the stimulus. tests/probes/vpi/antecedents.c prints what an application is
told. tests/cli/run_vpi_model_tests.py --matrix antecedent --designs <n>
compares more random designs than the test does."""
import random

EVENTS = 30           # Clock events of a random design, at 5, 15, 25 ...
DESIGNS, PROPERTIES = 12, 40
SIGNALS = 'abcd'
OPEN = '(##[0:$] never)'  # A consequent that has no result: never stays 0.


def time_of(event):
    return 5 + 10 * event


# A sequence is (operator, ...); matches() and lengths() say what each means.

def text(s):
    kind = s[0]
    if kind == 'bool':
        return s[1]
    if kind == 'not':
        return '!' + s[1]
    if kind == 'delay':
        return f'({text(s[1])} ##[{s[3]}:{s[4]}] {text(s[2])})'
    if kind == 'repeat':
        return f'(({text(s[1])})[*{s[2]}:{s[3]}])'
    if kind == 'first_match':
        return f'first_match({text(s[1])})'
    if kind == 'throughout':
        return f'({s[1]} throughout {text(s[2])})'
    return f'({text(s[1])} {kind} {text(s[2])})'


def lengths(s):
    """The lengths of the matches that s admits, whatever the signals are."""
    kind = s[0]
    if kind in ('bool', 'not'):
        return {1}
    if kind == 'repeat':
        found, some = set(), {0}
        for n in range(s[3] + 1):
            found |= some if n >= s[2] else set()
            some = {x + y for x in some for y in lengths(s[1])}
        return found
    if kind == 'first_match':
        return lengths(s[1])
    if kind == 'throughout':
        return lengths(s[2])
    x, y = lengths(s[1]), lengths(s[2])
    if kind == 'delay':
        return {i + j + n - 1 for i in x for j in y for n in range(s[3], s[4] + 1)
                if n > 0 or (i > 0 and j > 0)}
    return {'or': x | y, 'and': {max(i, j) for i in x for j in y}, 'intersect': x & y,
            'within': {j for j in y if any(i <= j for i in x)}}[kind]


def random_sequence(rng, depth):
    """One of which every part admits a match, as the front end asks."""
    while True:
        kind = rng.choice(['bool'] * 3 + (['delay'] * 4 + ['repeat', 'or', 'and', 'intersect',
                                                          'first_match', 'throughout', 'within']
                                          if depth else []))
        if kind == 'bool':
            s = (rng.choice(('bool', 'bool', 'bool', 'not')), rng.choice(SIGNALS))
            if rng.random() < 0.15:
                s = ('bool', "1'b1")
        elif kind == 'delay':
            low = rng.randint(0, 3)
            s = (kind, random_sequence(rng, depth - 1), random_sequence(rng, depth - 1), low,
                 low + rng.choice((0, 0, 1, 2)))
        elif kind == 'repeat':
            low = rng.randint(0, 2)
            s = (kind, random_sequence(rng, depth - 1), low, max(1, low + rng.randint(0, 2)))
        elif kind == 'first_match':
            s = (kind, random_sequence(rng, depth - 1))
        elif kind == 'throughout':
            s = (kind, rng.choice(SIGNALS), random_sequence(rng, depth - 1))
        else:
            s = (kind, random_sequence(rng, depth - 1), random_sequence(rng, depth - 1))
        if lengths(s) - {0}:
            return s


class Run:
    """The matches of sequences over the sampled values of each clock event."""

    def __init__(self, values):
        self.values, self.known = values, {}

    def holds(self, name, event):
        return event < len(self.values) and (name == "1'b1" or bool(self.values[event][name]))

    def matches(self, s, begin):
        """The last events of the matches that begin at `begin`; begin - 1
        stands for the empty match."""
        key = (s, begin)
        if key not in self.known:
            self.known[key] = frozenset(self.find(s, begin))
        return self.known[key]

    def find(self, s, begin):
        kind = s[0]
        if kind in ('bool', 'not'):
            inside = begin < len(self.values)
            return {begin} if inside and self.holds(s[1], begin) == (kind == 'bool') else set()
        if kind == 'delay':
            ends = set()
            for middle in self.matches(s[1], begin):
                for n in range(s[3], s[4] + 1):
                    if n > 0:
                        ends |= self.matches(s[2], middle + n)
                    elif middle >= begin:  # ##0: the two share an event.
                        ends |= {e for e in self.matches(s[2], middle) if e >= middle}
            return ends
        if kind == 'repeat':
            found, some = set(), {begin - 1}
            for n in range(s[3] + 1):
                found |= some if n >= s[2] else set()
                some = {e for middle in some for e in self.matches(s[1], middle + 1)}
            return found
        if kind == 'first_match':
            return set(sorted(self.matches(s[1], begin))[:1])
        if kind == 'throughout':
            return {e for e in self.matches(s[2], begin)
                    if all(self.holds(s[1], i) for i in range(begin, e + 1))}
        x, y = self.matches(s[1], begin), self.matches(s[2], begin)
        if kind == 'or':
            return x | y
        if kind == 'and':
            return {max(i, j) for i in x for j in y}
        if kind == 'intersect':
            return x & y
        return {e for e in y  # within
                if any(i <= e for first in range(begin, e + 2) for i in self.matches(s[1], first))}


def antecedent(event, name, start, number=0):
    return f'@{time_of(event)} {name} Antecedent of {time_of(start)} in {number}'


def design(values, body, watch='$antecedents(0);'):
    """The values change at the falling edges of the clock."""
    names = ', '.join(values[0])
    drive = [f"{{{names}}} = {len(values[0])}'b{''.join(str(int(x)) for x in v.values())};"
             for v in values]
    moves = '\n'.join(f'if (tick == {i}) {move}' for i, move in enumerate(drive) if i)
    return f"""module top;
bit clk, never, {names}; int tick;
always #5 clk = ~clk;
always @(negedge clk) begin tick++;
{moves}
end
{body}
initial begin {drive[0]} {watch} #{10 * len(values)} $finish(0); end
endmodule
"""


def random_design(seed):
    """Consequents that never end keep every attempt open, so that all of the
    matches are told."""
    rng = random.Random(seed)
    values = [{name: rng.random() < 0.6 for name in SIGNALS} for _ in range(EVENTS)]
    run, body, expected = Run(values), [], []
    for i in range(PROPERTIES):
        s = random_sequence(rng, 3)
        inside = random_sequence(rng, 2) if rng.random() < 0.4 else None
        # A followed-by ends with its first success, which one inside can be.
        op = rng.choice(('|->', '|=>') if inside else ('|->', '|=>', '#-#', '#=#'))
        then = rng.choice(('|->', '|=>'))
        rest = OPEN
        if inside:
            rest = f'({text(inside)} {then} {rest})'
        body.append(f'p{i}: assert property (@(posedge clk) {text(s)} {op} {rest}) else;')
        later = op in ('|=>', '#=#')
        for start in range(EVENTS):
            seconds = set()
            for end in run.matches(s, start):
                if start <= end < EVENTS:
                    expected.append(antecedent(end, f'p{i}', start))
                # s |=> p is (s ##1 1) |-> p (F.3.4.3), in which an empty match
                # of s starts p too.
                if inside and end < EVENTS and (end >= start or later):
                    first = end + later
                    seconds |= {e for e in run.matches(inside, first) if first <= e < EVENTS}
            expected += [antecedent(end, f'p{i}', start, 1) for end in seconds]
    return design(values, '\n'.join(body)), expected


A = '1101100111010'
B = '0110101101001'
C = '0011010010110'
BY_HAND = [{'a': a == '1', 'b': b == '1', 'c': c == '1'} for a, b, c in zip(A, B, C)]
PLAIN = ('bool', 'a')
RANGE = ('delay', ('bool', 'a'), ('bool', 'b'), 1, 2)


def results(run, name, s, wait):
    """What is told of `s |-> ##wait c`, whose attempts end; s begins with a."""
    lines, count = [], len(run.values)
    for start in range(count):
        ends = [e for e in run.matches(s, start) if e < count]
        due = [e + wait for e in ends]
        failed = min((d for d in due if d < count and not run.holds('c', d)), default=None)
        # Without a failure the attempt goes on while a match can still come.
        over = start + max(lengths(s)) - 1 if run.holds('a', start) else start
        last = max([over, *due]) if failed is None else failed
        lines += [antecedent(e, name, start) for e in ends if e <= last]
        if last < count:
            result = 'Failure' if failed is not None else 'Success' if ends else 'VacuousSuccess'
            lines.append(f'@{time_of(last)} {name} {result} of {time_of(start)}')
    return lines


def kinds():
    """Each kind of assertion, with the results that follow the matches."""
    run = Run(BY_HAND)
    for kind in ('assert', 'assume', 'cover'):
        names = {'one': (PLAIN, 0), 'later': (PLAIN, 1), 'range': (RANGE, 1)}
        tail = ';' if kind == 'cover' else ' else;'
        body = '\n'.join(f'{name}: {kind} property (@(posedge clk) {text(s)} |-> ##{wait} c){tail}'
                         for name, (s, wait) in names.items())
        yield (f'kind_{kind}', design(BY_HAND, body, '$antecedents(1);'),
               [line for name, (s, wait) in names.items() for line in results(run, name, s, wait)])


def numbers():
    """The implications of a property have numbers in the order in which they
    are written, those of an instance at its place."""
    inner = 'property named(x, y); x |-> y; endproperty\n'
    # The operands of each form that are antecedents, and the condition that
    # the place of each asks for.
    forms = {
        'both': (f'(a |-> {OPEN}) and (b |=> {OPEN})', [('a', None), ('b', None)]),
        'branch': (f'if (c) (a |-> {OPEN}) else (b |-> {OPEN})', [('a', True), ('b', False)]),
        'cases': (f"case (c) 1'b1: a |-> {OPEN}; default: b |-> {OPEN}; endcase",
                  [('a', True), ('b', False)]),
        'nested': (f'(a |-> {OPEN}) and named(b, {OPEN}) and (c #-# {OPEN})',
                     [('a', None), ('b', None), ('c', None)]),
        'negated': (f'not (a |-> {OPEN})', [('a', None)])}
    expected = []
    for name, (_, places) in forms.items():
        for start, v in enumerate(BY_HAND):
            # A failed operand ends the attempt, at the same event.
            expected += [antecedent(start, name, start, i) for i, (signal, when) in
                         enumerate(places) if v[signal] and when in (None, v['c'])]
    body = inner + '\n'.join(f'{name}: assert property (@(posedge clk) {source}) else;'
                             for name, (source, _) in forms.items())
    yield 'numbers', design(BY_HAND, body), expected


def ends():
    """What ends an attempt comes before a match at the same clock event: the
    disable condition, an abort and a kill."""
    live, lines = [], []
    for event, v in enumerate(BY_HAND):
        time = time_of(event)
        if v['c']:  # The condition is not sampled: c rose at the falling edge.
            lines += [f'@{time - 5} off DisabledEvaluation of {time_of(x)}' for x in live]
            lines.append(f'@{time} off DisabledEvaluation of {time}')
            live = []
        elif v['a']:
            live.append(event)
            lines.append(antecedent(event, 'off', event))
        else:
            lines.append(f'@{time} off VacuousSuccess of {time}')
    yield ('ended_by_disable',
           design(BY_HAND, f'off: assert property (@(posedge clk) disable iff (c) a |-> {OPEN}) else;',
                  '$antecedents(1);'), lines)
    for abort in ('sync_accept_on', 'sync_reject_on'):
        live, lines = [], []
        result = 'VacuousSuccess' if 'accept' in abort else 'Failure'
        for event, v in enumerate(BY_HAND):
            live.append(event)
            if v['c']:
                lines += [f'@{time_of(event)} out {result} of {time_of(x)}' for x in live]
                live = []
            elif v['a']:
                lines.append(antecedent(event, 'out', event))
            else:
                live.remove(event)
                lines.append(f'@{time_of(event)} out VacuousSuccess of {time_of(event)}')
        yield (f'ended_by_{abort}',
               design(BY_HAND, f'out: assert property (@(posedge clk) {abort}(c) a |-> {OPEN}) else;',
                      '$antecedents(1);'), lines)
    # Killed at 48, which also turns the assertion off, and on again at 78.
    run, lines = Run(BY_HAND), []
    long = ('delay', ('bool', 'a'), ('bool', 'b'), 1, 5)
    for start in range(len(BY_HAND)):
        if 48 < time_of(start) < 78:
            continue
        lines += [antecedent(e, 'long', start) for e in run.matches(long, start)
                  if e < len(BY_HAND) and not time_of(start) < 48 < time_of(e)]
    yield ('ended_by_kill',
           design(BY_HAND, f'long: assert property (@(posedge clk) {text(long)} |-> {OPEN}) else;\n'
                  'initial begin #48 $assertkill; #30 $asserton; end'), lines)


def clocks():
    """The antecedent ends at the clock event of its own clock, also when the
    consequent waits for another; an attempt with several contexts of local
    variables is told once for each clock event."""
    run, count = Run(BY_HAND), len(BY_HAND)
    body = ['bit other; initial begin #8 other = 1; forever #10 other = ~other; end']
    expected = []
    three = ('repeat', PLAIN, 1, 3)
    body.append(f'two: assert property (@(posedge clk) a[*1:3] |=> @(posedge other) {OPEN}) else;')
    expected += [antecedent(e, 'two', s) for s in range(count) for e in run.matches(three, s)
                 if e < count]
    # b is read at 8, 28, 48 ...: the first of these after a clock event.
    body.append(f'over: assert property (@(posedge clk) a ##1 @(posedge other) b |-> {OPEN}) else;')
    for start in range(count):
        time = next(t for t in range(8, 20 * count, 20) if t > time_of(start))
        value = BY_HAND[time // 10] if time // 10 < count else {'b': False}
        if BY_HAND[start]['a'] and value['b'] and time < 10 * count:
            expected.append(f'@{time} over Antecedent of {time_of(start)} in 0')
    body.append('property kept; int v; (a, v = tick) ##[1:3] (b, v = v + tick) |=> '
                f'v < 0 or {OPEN}; endproperty')
    body.append('vars: assert property (@(posedge clk) kept) else;')
    wide = ('delay', PLAIN, ('bool', 'b'), 1, 3)
    expected += [antecedent(e, 'vars', s) for s in range(count) for e in run.matches(wide, s)
                 if e < count]
    # Two threads with different values reach the end at one event.
    body.append('property twice; int v; ((a, v = 1) or (b, v = 2)) ##1 c |-> '
                f'v < 0 or {OPEN}; endproperty')
    body.append('merged: assert property (@(posedge clk) twice) else;')
    expected += [antecedent(s + 1, 'merged', s) for s in range(count - 1)
                 if (BY_HAND[s]['a'] or BY_HAND[s]['b']) and BY_HAND[s + 1]['c']]
    yield 'clocks_and_locals', design(BY_HAND, '\n'.join(body)), expected


def future():
    """39.4.2.1: with a function of the next tick of the global clock, a match
    is told at that tick, with the time of the event before it."""
    body = ('global clocking @(posedge clk); endclocking\n'
            'next: assert property (@(posedge clk) $future_gclk(a) |-> ' + OPEN + ') else;')
    expected = [f'@{time_of(i)} next Antecedent told {time_of(i + 1)} of {time_of(i)} in 0'
                for i in range(len(BY_HAND) - 1) if BY_HAND[i + 1]['a']]
    yield 'future', design(BY_HAND, body), expected


def registration():
    """A callback that is removed hears nothing more, an assertion without an
    implication has nothing to tell, and an instance refuses the reason."""
    body = (f'some: assert property (@(posedge clk) a |-> {OPEN}) else;\n'
            'none: assert property (@(posedge clk) a ##1 b) else;\n'
            'now: assert property (@(posedge clk) 1);\n'
            'always @(posedge clk) begin : body\nat_once: assert (a) else; end\n'
            'initial #58 $forget;')
    yield ('removed', design(BY_HAND, body),
           [antecedent(i, 'some', i) for i, v in enumerate(BY_HAND) if v['a'] and time_of(i) < 58])
    body = ('property named(x, y); x |-> y; endproperty\n'
            'whole: assert property (@(posedge clk) named(a, 1)) else;')
    yield ('refused', design(BY_HAND, body, '#1 $refuse("top.whole");'),
           ['unsupported reason of an assertion callback'])


def cases():
    for group in (kinds, numbers, ends, clocks, future, registration):
        for name, source, expected in group():
            yield name, source, ordered(expected)
    for seed in range(DESIGNS):
        source, expected = random_design(seed)
        yield f'random_{seed}', source, ordered(expected)


def place(line):
    """The time of a line, its assertion, and whether it says how an attempt
    ended."""
    words = line.split(' ')
    if not words[0][1:].isdigit():
        return (-1, '', False)
    return (int(words[0][1:]), words[1], words[2] != 'Antecedent')


def ordered(lines):
    return sorted(lines, key=lambda x: (place(x), x))


def arrange(lines):
    """The attempts of one clock event have a free order. The matches come
    before the results of the same event."""
    ended, wrong = set(), []
    for line in lines:
        *event, result = place(line)
        if result:
            ended.add(tuple(event))
        elif tuple(event) in ended:
            wrong.append(f'after a result: {line}')
    return ordered(lines) + wrong
