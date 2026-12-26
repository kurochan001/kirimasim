#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The matrix of assertions of VPI (VPI_SPEC.md, "Assertions"): what a
sequence, a property, a let or an assertion is made of x where it is written.

A sequence or a property is a tree. Its source and what an application must
find in its objects come from the same tree (IEEE 1800-2023 37.49 to 37.57,
37.73). tests/probes/vpi/assertions.c asks for them."""


class Node:
    """The source of a part of an assertion, and what the application prints."""

    def __init__(self, source, shown=None):
        self.source, self.shown = source, source if shown is None else shown


def node(x):
    return x if isinstance(x, Node) else Node(str(x))


def op(name, source, *operands, strong=False):
    """`source` has a {} for each operand that is a tree of its own."""
    operands = [node(x) for x in operands]
    trees = [x.source for x in operands][:source.count('{}')]
    return Node(f'({source.format(*trees)})',
                f'{name}({", ".join(x.shown for x in operands)}){"!" if strong else ""}')


def use(name, *arguments):
    arguments = [node(x) for x in arguments]
    return Node(f'{name}({", ".join(x.source for x in arguments)})',
                f'{name}({", ".join(x.shown for x in arguments)})')


def spec(expression, clock=None, disable=None):
    e = node(expression)
    return Node(''.join([f'@({clock}) ' if clock else '',
                         f'disable iff ({disable}) ' if disable else '', e.source]),
                f'spec[@({clock or "none"}){" disable " + disable if disable else ""} {e.shown}]')


SEQUENCES = {
    'delay': op('CycleDelay', '{} ##1 {}', 'a', 'b', 1),
    'zero': op('CycleDelay', '{} ##0 {}', 'a', 'b', 0),
    'constant': op('CycleDelay', '{} ##N {}', 'a', 'b', 'N'),
    'expression': op('CycleDelay', '{} ##(N + 1) {}', 'a', 'b', 'N + 1'),
    'range': op('CycleDelay', '{} ##[1:N] {}', 'a', 'b', 1, 'N'),
    'open': op('CycleDelay', '{} ##[2:$] {}', 'a', 'b', 2, '$'),
    'star': op('CycleDelay', '{} ##[*] {}', 'a', 'b', 0, '$'),
    'plus': op('CycleDelay', '{} ##[+] {}', 'a', 'b', 1, '$'),
    'chain': Node('a ##1 b ##2 c', 'CycleDelay(CycleDelay(a, b, 1), c, 2)'),
    'first': op('UnaryCycleDelay', '##2 {}', 'a', 2),
    'first_range': Node('##[1:3] a ##1 b', 'CycleDelay(UnaryCycleDelay(a, 1, 3), b, 1)'),
    'times': op('ConsecutiveRepeat', '{}[*N]', 'a', 'N'),
    'times_range': op('ConsecutiveRepeat', '{}[*1:3]', 'a', 1, 3),
    'times_open': op('ConsecutiveRepeat', '{}[*1:$]', 'a', 1, '$'),
    'times_star': op('ConsecutiveRepeat', '{}[*]', 'a', 0, '$'),
    'times_plus': op('ConsecutiveRepeat', '{}[+]', 'a', 1, '$'),
    'times_whole': op('ConsecutiveRepeat', '{}[*2]', op('CycleDelay', '{} ##1 {}', 'a', 'b', 1), 2),
    'goto': op('GotoRepeat', '{}[->2]', 'a', 2),
    'goto_range': op('GotoRepeat', '{}[->1:N]', 'a', 1, 'N'),
    'some': op('Repeat', '{}[=2]', 'a', 2),
    'some_range': op('Repeat', '{}[=1:$]', 'a', 1, '$'),
    'both': op('CompAnd', '{} and {}', 'a', op('CycleDelay', '{} ##1 {}', 'b', 'c', 1)),
    'either': op('CompOr', '{} or {}', op('CycleDelay', '{} ##1 {}', 'b', 'c', 1), 'a'),
    'meet': op('Intersect', '{} intersect {}', op('UnaryCycleDelay', '##1 {}', 'a', 1),
               op('UnaryCycleDelay', '##1 {}', 'b', 1)),
    'throughout': op('Throughout', '{} throughout {}', 'a',
                     op('CycleDelay', '{} ##1 {}', 'b', 'c', 1)),
    'within': op('Within', '{} within {}', 'a', op('CycleDelay', '{} ##2 {}', 'b', 'c', 2)),
    'match': op('FirstMatch', 'first_match({})', op('CycleDelay', '{} ##[1:2] {}', 'a', 'b', 1, 2)),
    'use': use('s_plain'),
    'use_part': op('CycleDelay', '{} ##1 {}', use('s_plain'), use('s_given', 'c', 2), 1),
    'boolean': Node('(a && !b)', 'a && !b'),
}
PROPERTIES = {
    'not': op('Not', 'not {}', 'a'),
    'both': op('CompAnd', '{} and {}', op('Not', 'not {}', 'a'), 'b'),
    'either': op('CompOr', '{} or {}', 'a', op('Not', 'not {}', 'b')),
    'same_step': op('OverlapImply', '{} |-> {}', op('CycleDelay', '{} ##1 {}', 'a', 'b', 1), 'c'),
    'next_step': op('NonOverlapImply', '{} |=> {}', 'a', op('Not', 'not {}', 'b')),
    'follow_same': op('OverlapFollowedBy', '{} #-# {}', 'a', 'b'),
    'follow_next': op('NonOverlapFollowedBy', '{} #=# {}', 'a', 'b'),
    'if': op('If', 'if ({}) {}', 'a', 'b'),
    'if_else': op('IfElse', 'if ({}) {} else {}', 'a', 'b', op('Not', 'not {}', 'c')),
    'case': Node('(case (n) 1, 2: a; 3: not b; default: c; endcase)',
                 'case[n; 1, 2: a; 3: Not(b); : c]'),
    'nexttime': op('Nexttime', 'nexttime {}', 'a'),
    'nexttime_count': op('Nexttime', 'nexttime [N] {}', 'a', 'N'),
    's_nexttime': op('Nexttime', 's_nexttime {}', 'a', strong=True),
    's_nexttime_count': op('Nexttime', 's_nexttime [2] {}', 'a', 2, strong=True),
    'always': op('Always', 'always {}', 'a'),
    'always_range': op('Always', 'always [1:$] {}', 'a', 1, '$'),
    's_always': op('Always', 's_always [1:N] {}', 'a', 1, 'N', strong=True),
    'eventually': op('Eventually', 'eventually [1:2] {}', 'a', 1, 2),
    's_eventually': op('Eventually', 's_eventually {}', 'a', strong=True),
    's_eventually_range': op('Eventually', 's_eventually [1:$] {}', 'a', 1, '$', strong=True),
    'until': op('Until', '{} until {}', 'a', 'b'),
    's_until': op('Until', '{} s_until {}', 'a', 'b', strong=True),
    'until_with': op('UntilWith', '{} until_with {}', 'a', 'b'),
    's_until_with': op('UntilWith', '{} s_until_with {}', 'a', 'b', strong=True),
    'implies': op('Implies', '{} implies {}', 'a', 'b'),
    'iff': op('Iff', '{} iff {}', 'a', 'b'),
    'accept': op('AcceptOn', 'accept_on ({}) {}', 'c', 'a'),
    'reject': op('RejectOn', 'reject_on ({}) {}', 'c', op('Not', 'not {}', 'a')),
    'sync_accept': op('SyncAcceptOn', 'sync_accept_on ({}) {}', 'c', 'a'),
    'sync_reject': op('SyncRejectOn', 'sync_reject_on ({}) {}', 'c', 'a'),
    'strong': Node('strong(a ##1 b)', 'CycleDelay(a, b, 1)!'),
    'weak': Node('weak(a ##1 b)', 'CycleDelay(a, b, 1)'),
    'strong_name': Node('strong(a)', 'a!'),
    'strong_use': Node('strong(s_plain)', 's_plain()!'),
    'use': op('Not', 'not {}', use('p_plain')),
    'use_given': op('OverlapImply', '{} |-> {}', 'a', use('p_given', 'b', 3)),
    'sequence': op('CycleDelay', '{} ##1 {}', 'a', 'b', 1),
}
SETUP = ['logic clk, other, a, b, c, off;', 'int n;', 'localparam int N = 3;',
         'function automatic void note(); endfunction']
SHARED = [('SequenceDecl s_plain()', 'CycleDelay(a, b, 1)',
           'sequence s_plain; a ##1 b; endsequence'),
          ('SequenceDecl s_given(x; k; )', 'CycleDelay(:x, b, :k)',
           'sequence s_given(x, k); x ##k b; endsequence'),
          ('PropertyDecl p_plain()', spec('a', 'posedge clk').shown,
           'property p_plain; @(posedge clk) a; endproperty'),
          ('PropertyDecl p_given(x; k; )', spec(Node('', 'CycleDelay(:x, b, :k)')).shown,
           'property p_given(x, k); x ##k b; endproperty')]


class Content:
    """What a scope declares and asserts, in the order of the source."""

    def __init__(self):
        self.source, self.declared, self.asserted = [], {}, []
        self.concurrent, self.within, self.setup = 0, '', list(SETUP)
        self.package = True  # A package has no assertions, only declarations.
        self.tasks = []
        for name, shown, source in SHARED:
            self.declare(source, name, shown)

    def declare(self, source, name, shown):
        self.source.append(source)
        self.declared.setdefault(name.split()[0], []).append(f' vpi{name} = {shown}')

    def check(self, kind, name, source, shown, actions=';', then='none', other='none', uses=()):
        """An assertion, and the sequences and properties that it uses."""
        text = (f'{name}: ' if name else '') + source + actions
        if actions == ';' and kind != 'Restrict':
            then = 'vpiNullStmt'
        self.source.append(text)
        self.asserted.append((text, f' vpi{kind} {name or "NULL"} in ', self.within,
                              f' then {then} else {other} {shown}', uses))
        self.concurrent += 'Immediate' not in kind and not self.within
        self.package = False

    def begin(self, head, name):
        self.source.append(f'{head} begin : {name}')
        self.within = '.' + name

    def end(self):
        self.source.append('end')
        self.within = ''


def sequences():
    c = Content()
    for name, tree in SEQUENCES.items():
        c.declare(f'sequence q_{name}; {tree.source}; endsequence', f'SequenceDecl q_{name}()',
                  tree.shown)
    return c


def properties():
    c = Content()
    for name, tree in PROPERTIES.items():
        c.declare(f'property q_{name}; {tree.source}; endproperty', f'PropertyDecl q_{name}()',
                  spec(tree).shown)
    return c


def asserted_sequences():
    c = Content()
    for name, tree in SEQUENCES.items():
        uses = [f' use {x.shown}' for x in ([use('s_plain')] if name.startswith('use') else []) +
                ([use('s_given', 'c', 2)] if name == 'use_part' else [])]
        if name == 'times_star':
            continue  # 16.12.22: it matches nothing at all.
        c.check('Assert', 'q_' + name, f'assert property (@(posedge clk) {tree.source})',
                f'@(posedge clk) {spec(tree, "posedge clk").shown}', uses=uses)
    return c


def asserted_properties():
    c = Content()
    for name, tree in PROPERTIES.items():
        uses = {'strong_use': ['s_plain()!'], 'use': ['p_plain()'], 'use_given': ['p_given(b, 3)']}
        c.check('Assume', 'q_' + name, f'assume property (@(posedge clk) {tree.source})',
                f'@(posedge clk) {spec(tree, "posedge clk").shown}',
                uses=[f' use {x}' for x in uses.get(name, [])])
    return c


def formals():
    c = Content()
    c.declare('sequence f(a_, logic b_, int c_ = 4, untyped d_ = $, event e_ = posedge clk,\n'
              'sequence f_ = s_plain); @(e_) a_ ##1 (b_ && c_ > 0) ##[1:d_] f_; endsequence',
              'SequenceDecl f(a_; vpiLogicTypespec b_; vpiIntTypespec c_ = 4; d_ = $; '
              'vpiEventTypespec e_ = posedge clk; vpiSequenceTypespec f_ = s_plain(); )',
              'multiclock[@(:e_) CycleDelay(CycleDelay(:a_, b_ && c_ > 0, 1), :f_, 1, :d_)]')
    c.declare('sequence l(logic x, local inout int y, local output int z); int t = 1, u;\n'
              '(x, t = y, z = t) ##1 (b, u = t, y = u, note()); endsequence',
              'SequenceDecl l(vpiLogicTypespec x; inout vpiIntTypespec y; output vpiIntTypespec z; ) '
              'vpiIntVar t vpiIntVar u',
              'CycleDelay(:x{t = :y; :z = t}, b{u = t; :y = u; note()}, 1)')
    c.declare('sequence w_name; int t; (a, t = n) ##1 (b, t = t + 1); endsequence',
              'SequenceDecl w_name() vpiIntVar t',
              'CycleDelay(a{t = n}, b{t = t + 1}, 1)')
    c.declare('sequence w; int t; ((a ##1 b), t = n) ##1 first_match(c ##[1:2] a, t = t + 1);\n'
              'endsequence', 'SequenceDecl w() vpiIntVar t',
              'CycleDelay(CycleDelay(a, b, 1){t = n}, '
              'FirstMatch(CycleDelay(c, a, 1, 2){t = t + 1}), 1)')
    c.declare('property g(logic x, property p = not a); int t;\n'
              'disable iff (off) (x, t = n) |-> p; endproperty',
              'PropertyDecl g(vpiLogicTypespec x; vpiPropertyTypespec p = Not(a); ) vpiIntVar t',
              'spec[@(none) disable off OverlapImply(:x{t = n}, :p)]')
    return c


def clocks():
    c = Content()
    c.declare('sequence s_two; @(posedge clk) a ##1 b ##1 @(negedge other) c; endsequence',
              'SequenceDecl s_two()',
              'multiclock[@(posedge clk) CycleDelay(a, b, 1); @(negedge other) c]')
    c.declare('sequence s_back; @(posedge clk) a ##1 (@(negedge other) b) ##1 c ##2 a; '
              'endsequence', 'SequenceDecl s_back()',
              'multiclock[@(posedge clk) a; @(negedge other) b; '
              '@(posedge clk) CycleDelay(c, a, 2)]')
    c.declare('sequence s_one; @(posedge clk) a ##1 b; endsequence', 'SequenceDecl s_one()',
              'multiclock[@(posedge clk) CycleDelay(a, b, 1)]')
    c.declare('property p_two; @(posedge clk) a |=> @(posedge other) b; endproperty',
              'PropertyDecl p_two()',
              'spec[@(posedge clk) NonOverlapImply(a, clocked[@(posedge other) b])]')
    c.declare('property p_off; @(posedge clk iff c) disable iff (off || c) a; endproperty',
              'PropertyDecl p_off()', 'spec[@(posedge clk iff c) disable off || c a]')
    c.check('Assert', 'c_two', 'assert property (@(posedge clk) a ##1 @(posedge other) b)',
            '@(posedge clk) spec[@(posedge clk) multiclock[@(posedge clk) a; @(posedge other) b]]')
    c.check('Assert', 'c_edge', 'assert property (@(clk or posedge other) a)',
            '@(clk or posedge other) spec[@(clk or posedge other) a]')
    c.check('Assert', 'c_used', 'assert property (s_one)',
            '@(posedge clk) spec[@(none) s_one()]', uses=[' use s_one()'])
    c.check('Assert', 'c_off', 'assert property (p_off)',
            '@(posedge clk iff c) p_off() disable off || c',
            uses=[' use p_off() disable off || c'])
    return c


def lets():
    c = Content()
    c.declare('let both(x, y = b) = x && y;', 'LetDecl both(x; y = b; )', 'x && y')
    c.declare('let typed(logic [1:0] x) = x == 2;', 'LetDecl typed(vpiLogicTypespec x; )', 'x == 2')
    c.declare('let plain = a || c;', 'LetDecl plain()', 'a || c')
    c.declare('sequence q; both(a) ##1 plain; endsequence', 'SequenceDecl q()',
              'CycleDelay(both(a, b), plain(), 1)')
    c.check('Assert', 'l_used', 'assert property (@(posedge clk) both(a, c) |-> plain)',
            '@(posedge clk) spec[@(posedge clk) OverlapImply(both(a, c), plain())]')
    return c


ACTIONS = {'none': (';', 'none', 'none'), 'pass': (' n = 1;', 'vpiAssignment', 'none'),
           'fail': (' else n = 2;', 'none', 'vpiAssignment'),
           'both': (' n = 1; else begin n = 2; end', 'vpiAssignment', 'vpiBegin')}


def statements():
    """Each statement x how it says its clock x its actions (37.50)."""
    c = Content()
    shapes = {'own': ('@(negedge clk) disable iff (off) a |=> b', '@(negedge clk) spec[@(negedge '
                      'clk) disable off NonOverlapImply(a, b)]', ()),
              'use': ('p_plain', '@(posedge clk) p_plain()', (' use p_plain()',)),
              'part': ('@(posedge clk) not p_plain', '@(posedge clk) spec[@(posedge clk) '
                       'Not(p_plain())]', (' use p_plain()',))}
    for word in ('assert', 'assume', 'cover', 'restrict'):
        for shape, (source, shown, uses) in shapes.items():
            for action, (text, then, other) in ACTIONS.items():
                if word == 'restrict' and action != 'none' or word == 'cover' and other != 'none':
                    continue
                c.check(word.capitalize(), f'{word}_{shape}_{action}',
                        f'{word} property ({source})', shown, text, then, other, uses)
    c.check('Cover', 'cover_sequence', 'cover sequence (@(posedge clk) a ##1 b)',
            '@(posedge clk) sequence spec[@(posedge clk) CycleDelay(a, b, 1)]')
    c.check('Assert', '', 'assert property (@(posedge clk) a ##3 b)',
            '@(posedge clk) spec[@(posedge clk) CycleDelay(a, b, 3)]')
    return c


def inferred():
    """An assertion without a clock of its own has that of its process."""
    c = Content()
    c.begin('always @(posedge clk)', 'p')
    c.check('Assert', 'i_plain', 'assert property (a |-> b)',
            '@(posedge clk) inferred spec[@(none) OverlapImply(a, b)]')
    c.check('Cover', 'i_given', 'cover property (p_given(a, 1))',
            '@(posedge clk) inferred p_given(a, 1)', uses=[' use p_given(a, 1)'])
    c.check('Assert', 'i_own', 'assert property (@(negedge other) a)',
            '@(negedge other) spec[@(negedge other) a]')
    c.end()
    return c


def usual():
    """Default clocking and default disable iff (14.12, 16.15)."""
    c = Content()
    c.setup += ['default clocking cb @(posedge clk); endclocking', 'default disable iff (off);']
    c.check('Assert', 'd_plain', 'assert property (a |-> b)',
            '@(posedge clk) inferred of cb spec[@(none) OverlapImply(a, b)]')
    c.check('Assert', 'd_own', 'assert property (@(negedge other) a)',
            '@(negedge other) spec[@(negedge other) a]')
    c.check('Assert', 'd_block', 'assert property (@(cb) b)', '@(cb) of cb spec[@(cb) b]')
    return c


def immediate():
    c = Content()
    c.begin('always_comb', 'p')
    for word in ('assert', 'assume', 'cover'):
        for form, deferred, final in (('', 0, 0), (' #0', 1, 0), (' final', 1, 1)):
            for action, (text, then, other) in ACTIONS.items():
                if word == 'cover' and other != 'none':
                    continue
                if form:  # 16.4: one call of a subroutine, and no block.
                    text = text.replace('begin n = 2; end', 'note();').replace(
                        'n = 1;', 'note();').replace('n = 2;', 'note();')
                    then, other = (x if x == 'none' else 'vpiFuncCall' for x in (then, other))
                c.check('Immediate' + word.capitalize(), f'{word}{form.replace(" #", "_").replace(" ", "_")}_{action}',
                        f'{word}{form} (a || 1)', f'deferred {deferred} final {final} a || 1',
                        text, then, other)
    c.end()
    return c


def expects():
    """The expect statement (16.17, 37.73), which is no assertion object."""
    c = Content()
    for action, (text, then, other) in ACTIONS.items():
        if action == 'none':
            then = 'vpiNullStmt'
        c.source.append(f'task x_{action}; expect (@(posedge clk) a ##1 b){text} endtask')
        c.tasks.append((f'x_{action}', f' vpiExpectStmt then {then} else {other} '
                        'spec[@(posedge clk) CycleDelay(a, b, 1)]'))
    return c


CONTENTS = [sequences, properties, asserted_sequences, asserted_properties, formals, clocks, lets,
            statements, inferred, usual, immediate, expects]
# where: the text before and after, the name of the scope.
PLACES = {'module': ('', '', 'top'),
          'interface': ('interface held;', 'endinterface', 'top.u'),
          # Its initial procedures end before the calls below, and with the last of
          # them the simulation (24.3).
          'program': ('program held;', 'initial #3;\nendprogram', 'top.u'),
          'package': ('package pack;', 'endpackage', 'pack::'),
          'unit': ('', '', '$unit::'),
          'generate': ('if (1) begin : g', 'end', 'top.g')}


def position(design, text):
    assert design.count(text) == 1, text
    start = design.index(text)
    ends = []
    for at in (start, start + len(text) - 1):
        ends.append(f'{design.count(chr(10), 0, at) + 1}:{at - design.rfind(chr(10), 0, at)}')
    return '-'.join(ends)


def cases():
    # A control task that names the assertions before the design comes to them
    # changes nothing about them (20.11).
    ways = [(make, place, False) for make in CONTENTS for place in PLACES]
    ways += [(make, place, True) for make in (asserted_properties, immediate)
             for place in ('module', 'interface', 'generate')]
    for make, place, named in ways:
        head, tail, path = PLACES[place]
        c = make()
        if place in ('package', 'unit') and not c.package or place == 'program' and any(
                line.startswith('always') for line in c.source):
            continue
        body = '\n'.join([head, *c.setup, *c.source, tail])
        wide = place in ('interface', 'program', 'package', 'unit')
        labels = [f'{path}{within}.{before.split()[1]}' for _, before, within, _, _ in c.asserted
                  if named and before.split()[1] != 'NULL']
        design = '\n'.join(([body] if wide else []) + ['module top;'] +
                           ([f'initial $assertkill(0, {", ".join(labels)});'] if named else []) +
                           (['held u();'] if place in ('interface', 'program') else []) +
                           (['import pack::*;'] if place == 'package' else []) +
                           ([] if wide else [body]) +
                           ['initial #1 $assertions(' +
                            ', '.join(f'"{path}{"" if path[-1] == ":" else "."}{name}"'
                                      if name else f'"{path}"'
                                      for name, _ in [('', ''), *c.tasks]) +
                            (', "top");' if wide else ');'),
                            'initial #2 $total;', 'endmodule', ''])
        lines = [path]
        for kind in ('SequenceDecl', 'PropertyDecl', 'LetDecl'):
            lines += c.declared.get(kind, [])
        total = 0
        for text, before, within, after, uses in c.asserted:
            lines += [f'{before}{path}{within} at {position(design, text)}{after}', *uses]
            total += 1 + len(uses)
        lines.append(f' concurrent {c.concurrent}')
        for name, shown in c.tasks:
            lines += [f'{path}{"" if path[-1] == ":" else "."}{name}', shown, ' concurrent 0']
        if wide:  # 39.3.1: not what an instance in it has.
            lines += ['top', ' concurrent 0']
        yield (f'{make.__name__}{"_named" if named else ""}_in_{place}', design,
               [*lines, f'total {total}'])
