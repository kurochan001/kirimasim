#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The matrix of the processes that wait and what a mailbox holds
(VPI_SPEC.md, "Waiting processes"; IEEE 1800-2023 37.27, 37.33): the place of
an event x how a process waits for it, the calls of a semaphore and a mailbox
x what lets them go on, what ends a process that waits, and the type of a
message. tests/probes/vpi/class_objects.c prints what an application sees."""

COMMON = '''package pkg;
event e;
semaphore s = new(0);
mailbox #(int) m = new;
endpackage
interface bus;
event e;
semaphore s = new(0);
mailbox #(int) m = new;
endinterface
module top;
bus b0();
class Other;
int id = 3;
endclass
class Base;
event e;
static event shared;
semaphore s = new(0);
mailbox #(int) m = new;
task waits(); @(e); endtask
endclass
class Derived extends Base;
endclass
typedef enum bit [1:0] {IDLE = 1, BUSY} state_t;
typedef struct packed { logic [1:0] a, b; } pair_t;
typedef struct { int n; string s; } record_t;
typedef int list_t[$];
Base o = new;
Derived derived = new;
virtual bus vi = b0;
event e, other, none;
event a[2];
struct { int n; event e; } r;
semaphore s = new(0);
mailbox #(int) m = new;
logic clk = 0;
bit go = 0;
int n;
'''
# The place of an event: its name in the design and for an application.
EVENTS = {
    'module': ('e', 'top.e'), 'package': ('pkg::e', 'pkg::e'), 'interface': ('b0.e', 'top.b0.e'),
    'virtual': ('vi.e', 'top.b0.e'), 'property': ('o.e', 'top.o.e'),
    'inherited': ('derived.e', 'top.derived.e'), 'static': ('Base::shared', 'top.o.shared'),
    'element': ('a[1]', 'top.a[1]'), 'member': ('r.e', 'top.r.e'),
}
# How a process waits, and whether it still does after the event has occurred
# once, and once more with `go`. None: it never waits for the event.
EVENT_WAITS = {
    'control': ('@{};', (False, False)),
    'list': ('@(posedge clk or {});', (False, False)),
    'twice': ('@({} or posedge clk or {});', (False, False)),
    'guard': ('@({} iff go);', (True, False)),
    'triggered': ('wait ({}.triggered);', (False, False)),
    'repeat': ('repeat (2) @({});', (True, False)),
    'assign': ('n = @({}) 1;', (False, False)),
    'repeat_assign': ('n = repeat (2) @({}) 1;', (True, False)),
    'argument': ('waits({});', (False, False)),
    'nonblocking': ('n <= @({}) 1; #9;', None),
    'nonblocking_triggered': ('n <= @({}.triggered) 1; #9;', None),
    'delay': ('#9;', None),
    'other': ('@(other);', None),
}


def design(*lines):
    return '\n'.join([COMMON + 'task automatic waits(event x); @(x); endtask', *lines,
                      'endmodule', ''])


def shown(path, names):
    return f'{path}: ' + (' '.join(names) or 'nobody')


def events():
    for place, (name, path) in EVENTS.items():
        for way, (statement, after) in EVENT_WAITS.items():
            # Such a condition cannot look into an object yet.
            if way == 'nonblocking_triggered' and place in ('virtual', 'property', 'inherited'):
                continue
            wait = statement.replace('{}', name)
            both = ['w1', 'w2']
            asked = [both if after is not None else [],
                     *(both if still else [] for still in after or (False, False))]
            yield (f'event_{place}_{way}',
                   design(f'initial begin : w1 {wait} end',
                          f'initial begin fork begin : w2 {wait} end join_none',
                          f'#1 $waiting("{path}"); -> {name}; #1 $waiting("{path}");',
                          f'go = 1; -> {name}; #1 $waiting("{path}"); $finish(0); end'),
                   [shown(path, names) for names in asked])


def more_events():
    # A process that waits for one of two events, and a method.
    yield ('event_method', design('initial begin : w1 o.waits(); end',
                                  'initial begin #1 $waiting("top.o.e"); -> o.e;',
                                  '#1 $waiting("top.o.e"); end'),
           [shown('top.o.e', ['w1']), shown('top.o.e', [])])
    # An event has the name of another after an assignment (15.5.5.1).
    yield ('event_merged', design('initial begin : w1 #1 @(other); end',
                                  'initial begin other = e; #2 $waiting("top.e");',
                                  '$waiting("top.other"); end'),
           [shown('top.e', ['w1']), shown('top.other', ['w1'])])
    # The assignment waits, not the process that has waited before it.
    yield ('event_nonblocking', design('initial begin : w1 @(e or other); n <= @(e) 1; #9; end',
                                       'initial begin #1 $waiting("top.e"); -> e;',
                                       '#1 $waiting("top.e"); end'),
           [shown('top.e', ['w1']), shown('top.e', [])])
    yield ('event_null', design('initial begin none = null; $waiting("top.none"); end'),
           [shown('top.none', [])])
    # A procedure with a list of triggers waits from the start.
    yield ('event_always', design('always @(e) begin : w1 n++; end',
                                  'initial begin #1 $waiting("top.e"); -> e;',
                                  '#1 $waiting("top.e"); end'),
           [shown('top.e', ['?'])] * 2)
    yield ('event_order', design('initial begin : w1 wait_order(e, other); end',
                                 'initial begin #1 $waiting("top.e"); $waiting("top.other");',
                                 '-> e; #1 $waiting("top.other"); -> other;',
                                 '#1 $waiting("top.other"); end'),
           [shown('top.e', ['w1']), shown('top.other', ['w1']), shown('top.other', ['w1']),
            shown('top.other', [])])


OBJECTS = {'module': ('', 'top.'), 'package': ('pkg::', 'pkg::'), 'interface': ('b0.', 'top.b0.'),
           'virtual': ('vi.', 'top.b0.'), 'property': ('o.', 'top.o.'),
           'inherited': ('derived.', 'top.derived.')}


def semaphores():
    """Keys go to the first that waits (15.3.3)."""
    for place, (name, path) in OBJECTS.items():
        s, p = name + 's', path + 's'
        for keys in ((1, 1), (2, 1), (1, 2)):
            waits, lines, body, free = [('w1', keys[0]), ('w2', keys[1])], [], [], 0
            for given in (None, 1, 1, 2):
                if given:
                    body.append(f'{s}.put({given}); #1')
                    free += given
                    while waits and waits[0][1] <= free:
                        free -= waits.pop(0)[1]
                body.append(f'$waiting("{p}");')
                lines.append(shown(p, [w for w, _ in waits]))
            yield (f'semaphore_{place}_{keys[0]}{keys[1]}',
                   design(f'initial begin : w1 {s}.get({keys[0]}); end',
                          f'initial begin #1 fork begin : w2 {s}.get({keys[1]}); end join_none #1',
                          *body, 'end'), lines)


def mailboxes():
    """Who waits for a message, and who for room."""
    for place, (name, path) in OBJECTS.items():
        m, p = name + 'm', path + 'm'
        for first in ('get', 'peek', 'put'):
            for second in ('get', 'peek', 'put'):
                if (first == 'put') != (second == 'put'):
                    continue
                room = first == 'put'
                call = {'get': 'get(v)', 'peek': 'peek(v)', 'put': 'put({})'}
                both = [('w1', first), ('w2', second)]
                calls = [call[way].replace('{}', str(i + 1)) for i, (_, way) in enumerate(both)]
                held = [7] if room else []
                waits, lines = list(both), []
                body = [f'$waiting("{p}"); $messages("{p}");']

                def settle():
                    for one in list(waits):
                        way = one[1]
                        if way == 'put' and not held:
                            held.append(1 if one[0] == 'w1' else 2)
                        elif way != 'put' and held:
                            if way == 'get':
                                held.pop(0)
                        else:
                            continue
                        waits.remove(one)

                def look():
                    lines.append(shown(p, [w for w, _ in waits]))
                    lines.append(p + (' is empty' if not held else
                                      ' holds' + ''.join(f' IntVar {v}' for v in held)))
                look()
                for step in range(2):
                    if room:
                        body.append(f'{m}.get(x);')
                        held.pop(0)
                    else:
                        body.append(f'{m}.put({step + 5});')
                        held.append(step + 5)
                    settle()
                    body.append(f'#1 $waiting("{p}"); $messages("{p}");')
                    look()
                prepare = f'initial {m} = new(1);' if room else ''
                yield (f'mailbox_{place}_{first}_{second}',
                       design('int x;', prepare,
                              f'initial begin : w1 int v; #1 {m}.{calls[0]}; end',
                              'initial begin', f'{m}.put(7);' if room else '',
                              f'#2 fork begin : w2 int v; {m}.{calls[1]}; end join_none #1',
                              *body, 'end'), lines)


def killed():
    """A process that ends no longer waits (9.6, 9.7), and the next one, which
    can have its place, waits for something else."""
    yield ('killed_again', design('process p;', 'initial begin',
                                  'fork begin : w1 p = process::self(); @(e); end join_none',
                                  '#1 p.kill(); fork begin : w2 @(other); end join_none',
                                  '#1 $waiting("top.e"); $waiting("top.other"); end'),
           [shown('top.e', []), shown('top.other', ['w2'])])
    waits = {'event': ('@(e);', 'top.e'), 'semaphore': ('s.get(1);', 'top.s'),
             'mailbox': ('m.get(n);', 'top.m')}
    ends = {'disable': 'disable w1;', 'kill': 'p.kill();', 'fork': 'disable fork;'}
    for name, (wait, path) in waits.items():
        for way, end in ends.items():
            yield (f'killed_{name}_{way}',
                   design('process p;', 'initial begin',
                          f'fork begin : w1 p = process::self(); {wait} end join_none',
                          f'#1 $waiting("{path}"); {end} #1 $waiting("{path}"); end',
                          f'initial begin : w2 {wait} end'),
                   [shown(path, ['w1', 'w2']), shown(path, ['w2'])])


# The type of a message, two of them, and what the application sees.
MESSAGES = {
    'int': ('int', '4', '-5', 'IntVar 4', 'IntVar -5'),
    'logic': ('logic [7:0]', "8'b10x1", "8'hz", 'Reg 000010x1', 'Reg zzzzzzzz'),
    'wide': ('bit [69:0]', '1', "70'd2", 'BitVar ' + '0' * 69 + '1', 'BitVar ' + '0' * 68 + '10'),
    'byte': ('byte', '-1', '8', 'ByteVar 11111111', 'ByteVar 00001000'),
    'enum': ('state_t', 'IDLE', 'BUSY', 'EnumVar 01', 'EnumVar 10'),
    'struct': ('pair_t', "4'b10x1", "4'b0", 'StructVar 10x1', 'StructVar 0000'),
    # An element of a queue of these has no object.
    'real': ('real', '1.5', '2.25', None, None),
    'string': ('string', '"ab"', '"cd"', None, None),
    'object': ('Other', 'x', 'null', None, None),
    'interface': ('virtual bus', 'b0', 'null', None, None),
    'queue': ('list_t', 'q', "'{}", None, None),
    'record': ('record_t', "'{1, \"a\"}", "'{2, \"b\"}", None, None),
}


def messages():
    for name, (kind, first, second, one, two) in MESSAGES.items():
        body = ['ask; ' + f'v = {first}; box.put(v);', 'ask;', f'v = {second}; box.put(v);', 'ask;',
                'box.get(v);', 'ask;', 'box.get(v);', 'ask;']
        lines = [f'top.box{s}' for s in (' is empty', f' holds {one}', f' holds {one} {two}',
                                         f' holds {two}', ' is empty')]
        if one is None:
            lines = ['top.box refused'] * 5
        yield (f'message_{name}',
               design(f'mailbox #({kind}) box = new;', f'{kind} v;', 'Other x = new;',
                      "list_t q = '{6, 7};", 'task ask; $messages("top.box"); endtask',
                      'initial begin', *body, 'end'), lines)
    yield ('message_two', design('initial begin m.put(4); b0.m.put(4); $messages("top.m");',
                                 '$messages("top.b0.m"); $messages("top.b0.m"); end'),
           [f'top.{m} holds IntVar 4' for m in ('m', 'b0.m', 'b0.m')])
    # A handle stands for a place, and is the same one at each request.
    yield ('message_place', design('initial begin m.put(4); m.put(5); $messages("top.m");',
                                   'm.get(n); $first; m.get(n); $first; m.put(6); $first; end'),
           ['top.m holds IntVar 4 IntVar 5', 'first 5', 'first 0', 'first 6'])
    # Another object is no mailbox and holds none, and nobody waits on it.
    yield ('message_none', design('initial begin $messages("top.o"); $waiting("top.o");',
                                  '$messages("top.s"); end'),
           ['top.o is empty', shown('top.o', []), 'top.s is empty'])


def cases():
    for make in (events, more_events, semaphores, mailboxes, killed, messages):
        yield from make()
