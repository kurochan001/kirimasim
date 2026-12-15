#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Clocking block matrix (P5.4 slice 2; IEEE 1800-2023 14.3, 14.4, 14.13, 14.16).

Inputs: skew (#1step, #0, #2, #3, #6, #12) x the region that changes the
clock (Active, NBA, Reactive) x container (module, interface, program).

Outputs: what the drives are (one drive just after the block's event,
between events, or in the time step of an event, each with ##0, ##1 and
##2; two drives that mature together; drives of two parts; drives of
different cycle counts from different events that mature together; a drive
of a bit at a position known at run time; indexed part-selects; members of
a packed structure; an x position, a position past the clockvar and a part
that starts below it) x target (variable, net, part of a variable) x output
skew (#0, #2, and #0.4ns, which rounds to no ticks) x the region that changes
the clock x container. Cycle counts held in variables of four kinds run in
each container, and an inout is read and driven in each container. Merged
drives also watch for a glitch, and a net shows z before its first
update.

The expected output of every design comes from the model below, written
from the rules of SCHEDULER_SPEC "Approved clocking blocks (2026-12-05)":
a drive coincident with its block's event (the event has occurred in the
current time step) matures at event k + n, any other at event k + max(n, 1),
with k the events so far; it updates its target in the Re-NBA region of
that event's time step plus the output skew, and the drives due in one
region merge in the order they executed. Inputs sample as 14.13 says. No
other simulator's output is used.

Cycle delays (P5.4 slice 3; 14.11, 14.12): ##0, ##1 and ##2 of the
default clocking, executed just after the block's event, between events or
in the time step of an event, x the region that changes the clock x
container x where the statement is (an initial procedure, a task it calls,
a fork branch); counts held in variables of four kinds. Synchronous events
(14.15, 9.4.2): @(cb.d) and @(posedge cb.d) follow the sampled value, also
through a virtual interface. Clocking blocks through a virtual interface
(25.9, 14.3): where the handle lives (module variable, class property,
argument) x access (event control, read, drive, drive with ##1, drive of a
bit) x modport (none, one that names the block) x instances (one, the
second of two, and the handle changed while the access is pending), which
uses the block of the instance the handle holds when the statement
executes (SCHEDULER_SPEC, "Approved clocking blocks (2026-12-05)").

The clock rises at 5, 15, 25, ... ns; the run ends at 60 ns.
"""
import argparse
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / 'tests/suite/cb'
PREFIX = 'cbm_'
EDGES = [5 + 10 * k for k in range(6)]
CLOCKS = ('active', 'nba', 'reactive')
CONTAINERS = ('module', 'interface', 'program')
# Changes of the input source: (time, region, value); 'A' is Active and
# 'N' NBA, both before Observed in their time step.
SOURCE = [(0, 'A', 1), (3, 'A', 2), (5, 'N', 3), (9, 'A', 4), (15, 'N', 5), (23, 'A', 6),
          (28, 'N', 7)]
SOURCE_CODE = 's = 1; #3 s = 2; #2 s <= 3; #4 s = 4; #6 s <= 5; #8 s = 6; #5 s <= 7;'
INPUT_SKEWS = {'1step': None, '0': 0, '2': 2, '3': 3, '6': 6, '12': 12}
OUTPUT_SKEWS = {'0': ('#0', 0), '2': ('#2', 2), '0p4': ('#0.4ns', 0)}
TARGETS = {'var': ('v', 8), 'net': ('w', 8), 'part': ('v[5:2]', 4)}
# The kinds of variable that hold a cycle count: two-state and four-state,
# signed and unsigned.
COUNT_TYPES = {'int': 'int', 'integer': 'integer', 'logic': 'logic [3:0]',
               'byte': 'byte unsigned'}


def clock_code(region):
    if region == 'active':
        return '  initial forever #5 clk = ~clk;\n', ''
    if region == 'nba':
        return '  initial forever #5 clk <= ~clk;\n', ''
    return '  clockgen cg();\n', 'program clockgen;\n  initial forever #5 top.clk = ~top.clk;\nendprogram\n'


def sample(skew, edge, initial=0):
    """The value of an input of `skew` ticks (None: #1step) at the event
    at `edge` (14.13), with `initial` its value after static
    initialization."""
    def at_end(t):  # the value at the end of time step t
        value = initial
        for when, _, v in SOURCE:
            if when <= t:
                value = v
        return value
    if skew is None:
        return at_end(edge - 1) if edge > 0 else 0
    if skew == 0:
        value = 0
        for when, region, v in SOURCE:
            if when < edge or (when == edge and region in 'AN'):
                value = v
        return value
    return at_end(edge - skew) if edge >= skew else initial


def input_design(skew, clock, container):
    name = f'{PREFIX}in_{skew}_{clock}_{container}'
    gen, program = clock_code(clock)
    written = '' if INPUT_SKEWS[skew] is None else f'#{INPUT_SKEWS[skew]} '
    block = f'''  clocking cb @(posedge clk);
    input {written}d = SRC;
  endclocking
'''
    reader = ('repeat (4) begin @(cb); $display("%0t d=%0d", $time, cb.d); end')
    top_extra, outer = '', ''
    if container == 'module':
        top_extra = block.replace('SRC', 's') + f'  initial {reader}\n'
    elif container == 'interface':
        outer = ('interface ifc(input logic clk, input logic [7:0] s);\n' +
                 block.replace('SRC', 's') + f'  initial {reader}\nendinterface\n')
        top_extra = '  ifc i(clk, s);\n'
    else:
        outer = ('program prg(input logic clk);\n' + block.replace('SRC', 'top.s') +
                 f'  initial begin\n    {reader}\n    #100;\n  end\nendprogram\n')
        top_extra = '  prg p(clk);\n'
    text = f'''{program}{outer}module top;
  logic clk = 0;
  logic [7:0] s = 0;
{gen}{top_extra}  initial begin
    {SOURCE_CODE}
  end
  initial #60 $finish;
endmodule
'''
    # An input port of an interface is a variable that only its port
    # connection writes, at time 0: it is x after static initialization.
    initial = 'x' if container == 'interface' else 0
    lines = [f'{e} d={sample(INPUT_SKEWS[skew], e, initial)}' for e in EDGES[:4]]
    return name, 'An input samples its signal at its skew (14.13)', '14.3 14.13', text, lines


def drives(scenario, n, width, low, coincident_step):
    """The statements of one scenario and its drives, in the order they
    execute: (time, coincident, cycles, value, position, width). The
    clockvar has the range of its signal, from index `low` up."""
    v1, v2 = (0xa1, 0x5c) if width == 8 else (0x9, 0x6)
    lit = lambda v, w=width: f"{w}'h{v:x}"
    if scenario == 'after':
        return f'@(cb); cb.o <= ##{n} {lit(v1)};', [(5, True, n, v1, 0, width)]
    if scenario == 'between':
        return f'@(cb); #3 cb.o <= ##{n} {lit(v1)};', [(8, False, n, v1, 0, width)]
    if scenario == 'step':
        return (f'@(cb); #10 cb.o <= ##{n} {lit(v1)};',
                [(15, coincident_step, n, v1, 0, width)])
    if scenario == 'merge':
        return (f'@(cb); cb.o <= ##1 {lit(v1)}; cb.o <= ##1 {lit(v2)};',
                [(5, True, 1, v1, 0, width), (5, True, 1, v2, 0, width)])
    if scenario == 'parts':
        h = width // 2
        return (f"@(cb); cb.o[{low + h - 1}:{low}] <= ##1 {h}'h1; "
                f"cb.o[{low + width - 1}:{low + h}] <= ##1 {h}'h2;",
                [(5, True, 1, 1, 0, h), (5, True, 1, 2, h, h)])
    if scenario == 'order':
        return (f'@(cb); cb.o <= ##2 {lit(v1)}; @(cb); cb.o <= ##1 {lit(v2)};',
                [(5, True, 2, v1, 0, width), (15, True, 1, v2, 0, width)])
    if scenario == 'index':
        return "@(cb); cb.o[i] <= ##1 1'b1;", [(5, True, 1, 1, 2, 1)]
    if scenario == 'window':
        # i is low + 2: bits 3:2 of the clockvar, then bits 2:1.
        return ("@(cb); cb.o[i +: 2] <= ##1 2'h3; cb.o[i -: 2] <= ##1 2'h1;",
                [(5, True, 1, 3, 2, 2), (5, True, 1, 1, 1, 2)])
    if scenario == 'outside':
        # An x index and an index past the clockvar write nothing; a part
        # that starts below it writes only its bits inside (11.5.1).
        return ("@(cb); cb.o[i -: 3] <= ##1 3'h7; cb.o[ix] <= ##1 1'b0; cb.o[j] <= ##1 1'b1;",
                [(5, True, 1, 3, 0, 2)])
    if scenario.startswith('count_'):
        # A count held in a variable of each kind: checked when it runs.
        return f'@(cb); cb.o <= ##(n) {lit(v1)};', [(5, True, n, v1, 0, width)]
    if scenario == 'member':
        # Without a cycle delay: the pinned slang rejects one after a member
        # select of a clockvar, which A.6.11 and A.8.4 allow (not reported
        # upstream yet).
        return ("@(cb); cb.o.lo <= 4'h5; cb.o.hi[1] <= 1'b1;",
                [(5, True, 0, 5, 0, 4), (5, True, 0, 1, 5, 1)])
    raise ValueError(scenario)


def output_lines(target, skew, plan):
    """The lines the monitor prints: the target's variable or net after
    each update that changes it."""
    _, width = TARGETS[target]
    updates = {}
    for order, (time, coincident, n, value, position, bits) in enumerate(plan):
        k = sum(1 for e in EDGES if e < time or (e == time and coincident))
        matures = k + n if coincident else k + max(n, 1)
        due = EDGES[matures - 1] + skew
        updates.setdefault(due, []).append((order, value, position, bits))
    current = None if target == 'net' else 0  # None: all z
    lines = ['1 w=zz'] if target == 'net' else []
    for due in sorted(updates):
        o = 0 if current is None else (current >> 2) & 0xf if target == 'part' else current
        for _, value, position, bits in sorted(updates[due]):
            mask = ((1 << bits) - 1) << position
            o = (o & ~mask) | ((value << position) & mask)
        new = (current & ~0x3c) | (o << 2) if target == 'part' else o
        if new != current and due < 60:
            lines.append(f"{due} {'w' if target == 'net' else 'v'}={new:02x}")
        current = new
    return lines


def output_design(scenario, n, target, skew, clock, container):
    suffix = '' if n is None else str(n)
    name = f'{PREFIX}out_{scenario}{suffix}_{target}_{skew}_{clock}_{container}'
    signal, width = TARGETS[target]
    written, ticks = OUTPUT_SKEWS[skew]
    gen, program = clock_code(clock)
    # A drive in the time step of an event runs before the event in the
    # Active region (a module or interface), and after it in the Reactive
    # region (a program).
    coincident_step = container == 'program'
    statements, plan = drives(scenario, n, width, 2 if target == 'part' else 0, coincident_step)
    low = 2 if target == 'part' else 0
    index = f'  int i = {low + 2};\n' if scenario in ('index', 'window') else ''
    if scenario.startswith('count_'):
        index = f'  {COUNT_TYPES[scenario[6:]]} n = {n};\n'
    if scenario == 'outside':
        index = f"  logic [3:0] ix = 'x;\n  int i = {low + 1}, j = {low + 9};\n"
    # A net is all z until its first update (14.16).
    monitor = ('  initial begin\n    #1 $display("%0t w=%h", $time, w);\n'
               '    forever @(w) $display("%0t w=%h", $time, w);\n  end\n'
               if target == 'net' else '  always @(v) $display("%0t v=%h", $time, v);\n')
    if scenario == 'merge' and target != 'net':
        # Merged drives change the target once: the first value, whose
        # bit 0 is 1, never shows (14.16.2).
        monitor += f'  always @(posedge v[{low}]) $display("%0t glitch", $time);\n'
    storage = '  logic [7:0] v = 0;\n  wire [7:0] w;\n'
    if scenario == 'member':
        storage = ('  typedef struct packed { logic [3:0] hi; logic [3:0] lo; } s_t;\n'
                   '  s_t v = 0;\n  wire [7:0] w;\n')
    block = f'''  clocking cb @(posedge clk);
    output {written} o = {{}};
  endclocking
'''
    outer, top_extra = '', ''
    if container == 'module':
        top_extra = (storage + index + block.format(signal) +
                     f'  initial begin\n    {statements}\n  end\n' + monitor)
    elif container == 'interface':
        outer = ('interface ifc(input logic clk);\n' + storage + index + block.format(signal) +
                 f'  initial begin\n    {statements}\n  end\n' + monitor + 'endinterface\n')
        top_extra = '  ifc i(clk);\n'
    else:
        outer = ('program prg(input logic clk);\n' + index + block.format('top.' + signal) +
                 f'  initial begin\n    {statements}\n    #100;\n  end\nendprogram\n')
        top_extra = storage + monitor + '  prg p(clk);\n'
    text = f'''{program}{outer}module top;
  logic clk = 0;
{gen}{top_extra}  initial #60 $finish;
endmodule
'''
    return (name, 'A synchronous drive updates its output when it matures (14.16)',
            '14.3 14.16 14.16.2', text, output_lines(target, ticks, plan))


def inout_design(container):
    name = f'{PREFIX}inout_{container}'
    show = '$display("%0t io=%h", $time, cb.io);'
    statements = f'@(cb); {show} cb.io <= 8\'h33; {show} @(cb); {show}'
    block = '  clocking cb @(posedge clk);\n    inout io = {};\n  endclocking\n'
    storage = '  logic [7:0] v = 0;\n'
    monitor = '  always @(v) $display("%0t v=%h", $time, v);\n'
    outer, top_extra = '', ''
    if container == 'module':
        top_extra = (storage + block.format('v') + f'  initial begin\n    {statements}\n  end\n' +
                     monitor)
    elif container == 'interface':
        outer = ('interface ifc(input logic clk);\n' + storage + block.format('v') +
                 f'  initial begin\n    {statements}\n  end\n' + monitor + 'endinterface\n')
        top_extra = '  ifc i(clk);\n'
    else:
        outer = ('program prg(input logic clk);\n' + block.format('top.v') +
                 f'  initial begin\n    {statements}\n    #100;\n  end\nendprogram\n')
        top_extra = storage + monitor + '  prg p(clk);\n'
    text = f'''{outer}module top;
  logic clk = 0;
  initial forever #5 clk = ~clk;
{top_extra}  initial #60 $finish;
endmodule
'''
    # A drive does not change the sampled value (14.3, 14.16.1).
    lines = ['5 io=00', '5 io=00', '5 v=33', '15 io=33']
    return name, 'An inout reads its sample, and a drive does not change it (14.3)', \
        '14.3 14.16.1', text, lines


def resumes(t0, coincident, n):
    """When ##n executed at t0 goes on: at once for ##0 after the event of
    t0's time step, else at the n-th later event, the event of t0's time
    step counting when it has not occurred yet (14.11)."""
    k = sum(1 for e in EDGES if e < t0 or (e == t0 and coincident))
    return t0 if n == 0 and coincident else EDGES[k + max(n, 1) - 1]


def in_container(container, declarations, statements):
    """The top-level text and the instance line of a container that runs
    `statements` in an initial procedure."""
    if container == 'module':
        return '', declarations + f'  initial begin\n    {statements}\n  end\n'
    if container == 'interface':
        return ('interface ifc(input logic clk);\n' + declarations +
                f'  initial begin\n    {statements}\n  end\nendinterface\n', '  ifc i(clk);\n')
    return ('program prg(input logic clk);\n' + declarations +
            f'  initial begin\n    {statements}\n    #100;\n  end\nendprogram\n',
            '  prg p(clk);\n')


def cycle_design(when, n, clock, container, place):
    name = f'{PREFIX}cyc_{when}{n}_{place}_{clock}_{container}'
    gen, program = clock_code(clock)
    pre = {'after': '', 'between': '#3 ', 'step': '#10 '}[when]
    t0 = {'after': 5, 'between': 8, 'step': 15}[when]
    # In the time step of an event, a module or interface runs before the
    # event, and a program after it, as for drives.
    coincident = {'after': True, 'between': False, 'step': container == 'program'}[when]
    show = '$display("%0t", $time);'
    delay = {'initial': f'##{n};', 'task': 'cycles();', 'fork': f'fork ##{n}; join'}[place]
    task = f'  task cycles(); ##{n}; endtask\n' if place == 'task' else ''
    statements = f'@(cb); {pre}{delay} {show} ##1; {show}'
    block = '  default clocking cb @(posedge clk);\n  endclocking\n'
    outer, top_extra = in_container(container, block + task, statements)
    text = (f'{program}{outer}module top;\n  logic clk = 0;\n{gen}{top_extra}'
            '  initial #60 $finish;\nendmodule\n')
    first = resumes(t0, coincident, n)
    second = resumes(first, True, 1)
    return (name, 'A cycle delay waits for events of the default clocking (14.11)',
            '14.11 14.12', text, [str(first), str(second)])


def cycle_count_design(kind, n, container):
    name = f'{PREFIX}cyc_count_{kind}{n}_{container}'
    show = '$display("%0t", $time);'
    statements = f'@(cb); #3 ##(n); {show} ##(n); {show}'
    declarations = ('  default clocking cb @(posedge clk);\n  endclocking\n' +
                    f'  {COUNT_TYPES[kind]} n = {n};\n')
    outer, top_extra = in_container(container, declarations, statements)
    text = (f'{outer}module top;\n  logic clk = 0;\n  initial forever #5 clk = ~clk;\n'
            f'{top_extra}  initial #60 $finish;\nendmodule\n')
    first = resumes(8, False, n)
    second = resumes(first, True, n)
    return (name, 'The count of a cycle delay is evaluated when it executes (14.11)',
            '14.11', text, [str(first), str(second)])


def sync_event_design(skew, edge, container):
    """@(cb.d) or @(posedge cb.d) after the first event: the sampled value
    changes at events only (14.13, 14.15)."""
    name = f'{PREFIX}sync_{edge}_{skew}_{container}'
    written = '' if INPUT_SKEWS[skew] is None else f'#{INPUT_SKEWS[skew]} '
    qualifier = 'posedge ' if edge == 'posedge' else ''
    if container == 'handle':
        watcher = (f'v = i; @(v.cb); forever @({qualifier}v.cb.d) '
                   '$display("%0t d=%0d", $time, v.cb.d);')
    else:
        watcher = f'@(cb); forever @({qualifier}cb.d) $display("%0t d=%0d", $time, cb.d);'
    block = '  clocking cb @(posedge clk);\n' + f'    input {written}d = SRC;\n' + \
        '  endclocking\n'
    outer, top_extra = '', ''
    if container == 'module':
        top_extra = block.replace('SRC', 's') + f'  initial begin\n    {watcher}\n  end\n'
    elif container in ('interface', 'handle'):
        outer = 'interface ifc(input logic clk, input logic [7:0] s);\n' + \
            block.replace('SRC', 's')
        if container == 'interface':
            outer += f'  initial begin\n    {watcher}\n  end\n'
        outer += 'endinterface\n'
        top_extra = '  ifc i(clk, s);\n'
        if container == 'handle':
            top_extra += f'  virtual ifc v;\n  initial begin\n    {watcher}\n  end\n'
    else:
        outer = ('program prg(input logic clk);\n' + block.replace('SRC', 'top.s') +
                 f'  initial begin\n    {watcher}\n  end\nendprogram\n')
        top_extra = '  prg p(clk);\n'
    text = (f'{outer}module top;\n  logic clk = 0;\n  logic [7:0] s = 0;\n'
            f'  initial forever #5 clk = ~clk;\n{top_extra}  initial begin\n'
            f'    {SOURCE_CODE}\n  end\n  initial #60 $finish;\nendmodule\n')
    initial = 'x' if container in ('interface', 'handle') else 0
    samples = [sample(INPUT_SKEWS[skew], e, initial) for e in EDGES]
    lines = []
    for before, now, e in zip(samples, samples[1:], EDGES[1:]):
        if edge == 'any' and now != before:
            lines.append(f'{e} d={now}')
        if edge == 'posedge' and before & 1 == 0 and now & 1 == 1:
            lines.append(f'{e} d={now}')
    return (name, 'An event control on a clockvar follows its sampled value (14.15)',
            '14.13 14.15 9.4.2', text, lines)


# Two instances of the interface: a's clock rises at 5, 15, 25, ...; b's at
# 3, 9, 15, 21, ... Each samples its own q (14.13, #1step): a's q is 11
# until 7 and 12 after; b's is 22 until 4 and 23 after.
HANDLE_EDGES = {'a': [5 + 10 * k for k in range(6)], 'b': [3 + 6 * k for k in range(10)]}
HANDLE_Q = {'a': [(0, 0x11), (7, 0x12)], 'b': [(0, 0x22), (4, 0x23)]}
HANDLE_INTERFACE = '''interface ifc(input logic clk, input logic [7:0] q);
  logic [7:0] o = 0;
  clocking cb @(posedge clk);
    input q;
    output o;
  endclocking
  modport tb(clocking cb);
  always @(o) $display("%0t %m o=%h", $time, o);
endinterface
'''
HANDLE_TOP = '''module top;
  logic ca = 0, cb = 0;
  logic [7:0] qa = 8'h11, qb = 8'h22;
  initial forever #5 ca = ~ca;
  initial begin #3 cb = 1; forever #3 cb = ~cb; end
  initial begin #4 qb = 8'h23; #3 qa = 8'h12; end
  ifc a(ca, qa);
  ifc b(cb, qb);
'''


def handle_q(instance, edge):
    value = 0
    for when, v in HANDLE_Q[instance]:
        if when < edge:
            value = v
    return value


def handle_design(place, access, modport, instances):
    name = f'{PREFIX}vif_{access}_{place}_{modport}_{instances}'
    # The instance the handle holds when the access starts; 'switch'
    # changes the handle to b while the access is pending.
    inst = 'b' if instances == 'two' else 'a'
    vtype = 'virtual ifc.tb' if modport == 'tb' else 'virtual ifc'
    h = 'x' if place == 'argument' else 'v'
    show_q = f'$display("%0t q=%h", $time, {h}.cb.q);'
    body = {
        'event': f'@({h}.cb); $display("%0t", $time); @({h}.cb); $display("%0t", $time);',
        'read': f'@({h}.cb); {show_q} @({h}.cb); {show_q}',
        'drive': f"@({h}.cb); {h}.cb.o <= 8'h5a;",
        'drive_cycle': f"@({h}.cb); {h}.cb.o <= ##1 8'h5a;",
        'drive_bit': f"@({h}.cb); {h}.cb.o[1] <= 1'b1;",
    }[access]
    if place == 'module':
        runner = f'  {vtype} v;\n  initial begin\n    v = {inst};\n    {body}\n  end\n'
    elif place == 'class':
        runner = (f'  class C;\n    {vtype} v;\n    task run();\n      {body}\n    endtask\n'
                  f'  endclass\n  C c = new;\n  initial begin\n    c.v = {inst};\n'
                  '    c.run();\n  end\n')
    else:
        runner = (f'  task automatic run({vtype} x);\n    {body}\n  endtask\n'
                  f'  {vtype} v;\n  initial begin\n    v = {inst};\n    run(v);\n  end\n')
    switch = ''
    if instances == 'switch':
        # While the event control or the drive is pending, the handle moves
        # to b; the pending access keeps a's block, and a later one uses b's.
        holder = 'c.v' if place == 'class' else 'v'
        switch = f'  initial #{1 if access == "event" else 6} {holder} = b;\n'
    text = HANDLE_INTERFACE + HANDLE_TOP + runner + switch + '  initial #60 $finish;\nendmodule\n'
    edges = HANDLE_EDGES[inst]
    if access == 'event':
        lines = [str(edges[0]), str(edges[1])]
        if instances == 'switch' and place != 'argument':
            # The second event control starts after the handle moved: it
            # waits for b's next event. An argument is a copy of the handle.
            lines[1] = str(next(e for e in HANDLE_EDGES['b'] if e > edges[0]))
    elif access == 'read':
        lines = [f'{e} q={handle_q(inst, e):02x}' for e in edges[:2]]
    else:
        # The drive runs just after the first event and goes to the block
        # of the instance held then; ##1 matures at the next event (14.16).
        due = edges[1] if access == 'drive_cycle' else edges[0]
        value = 0x02 if access == 'drive_bit' else 0x5a
        lines = [f'{due} top.{inst} o={value:02x}']
    return (name, 'A clocking block through a virtual interface is the one of the instance '
            'the handle holds (25.9)', '25.9 14.3 14.16', text, lines)


def cells():
    for skew in INPUT_SKEWS:
        for clock in CLOCKS:
            for container in CONTAINERS:
                yield input_design(skew, clock, container)
    for target in TARGETS:
        for skew in ('0', '2'):
            for container in CONTAINERS:
                # Where the region of the clock matters: all three.
                for scenario in ('after', 'step'):
                    for clock in CLOCKS:
                        # The drive and the clock in one region would race.
                        if scenario == 'step' and (
                                (container != 'program' and clock == 'active') or
                                (container == 'program' and clock == 'reactive')):
                            continue
                        for n in (0, 1, 2):
                            yield output_design(scenario, n, target, skew, clock, container)
                for n in (0, 1, 2):
                    yield output_design('between', n, target, skew, 'active', container)
                for scenario in ('merge', 'parts', 'order', 'index', 'window', 'member',
                                 'outside'):
                    # A drive of some bits of a net leaves the others z,
                    # which the model does not print.
                    if scenario in ('index', 'window', 'member', 'outside') and target == 'net':
                        continue
                    if scenario == 'member' and target != 'var':
                        continue
                    yield output_design(scenario, None, target, skew, 'active', container)
        for scenario in ('after', 'between'):
            for n in (0, 1):
                yield output_design(scenario, n, target, '0p4', 'active', 'module')
    for kind in COUNT_TYPES:
        for n in (0, 2):
            for container in CONTAINERS:
                yield output_design('count_' + kind, n, 'var', '0', 'active', container)
    for container in CONTAINERS:
        yield inout_design(container)
    for container in CONTAINERS:
        for place in ('initial', 'task', 'fork'):
            for n in (0, 1, 2):
                for when in ('after', 'step'):
                    for clock in CLOCKS:
                        # The statement and the clock in one region would race.
                        if when == 'step' and (
                                (container != 'program' and clock == 'active') or
                                (container == 'program' and clock == 'reactive')):
                            continue
                        yield cycle_design(when, n, clock, container, place)
                yield cycle_design('between', n, 'active', container, place)
    for kind in COUNT_TYPES:
        for n in (0, 2):
            for container in CONTAINERS:
                yield cycle_count_design(kind, n, container)
    for skew in ('1step', '0'):
        for edge in ('any', 'posedge'):
            for container in CONTAINERS + ('handle',):
                yield sync_event_design(skew, edge, container)
    for place in ('module', 'class', 'argument'):
        for access in ('event', 'read', 'drive', 'drive_cycle', 'drive_bit'):
            for modport in ('none', 'tb'):
                for instances in ('one', 'two', 'switch'):
                    if instances == 'switch' and access not in ('event', 'drive_cycle'):
                        continue
                    yield handle_design(place, access, modport, instances)


def source(name, description, lrm, text):
    return f'''/*
:name: {name}
:description: {description}
:tags: clocking
:type: simulation
:lrm: 1800-2023 {lrm}
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_clocking_matrix.py@1
:top_module: top
:expected_stdout: @{name}.expected
:timeout: 15
*/
// Generated by tools/gen_clocking_matrix.py; edit the generator.
`timescale 1ns/1ns
{text}'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    failed = False
    count = 0
    wanted = set()
    for name, description, lrm, text, lines in cells():
        count += 1
        for path, content in ((OUT / f'{name}.sv', source(name, description, lrm, text)),
                              (OUT / f'{name}.expected', '\n'.join(lines) + '\n')):
            wanted.add(path.name)
            if args.check:
                if not path.exists() or path.read_text() != content:
                    print(f'out of date: {path.relative_to(ROOT)}')
                    failed = True
            else:
                path.write_text(content)
    for stale in sorted(OUT.glob(PREFIX + '*')):
        if stale.name not in wanted:
            print(f'not generated: {stale.relative_to(ROOT)}')
            failed = True
    print(f'clocking matrix: {count} designs')
    return int(failed)


if __name__ == '__main__':
    raise SystemExit(main())
