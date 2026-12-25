#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Coverage through VPI (IEEE 1800-2023 40.5; VPI_SPEC.md, "Coverage").

The random designs are those of run_coverage_control_tests.py, whose model
follows every statement, bit, state and assertion. Here the driver also asks
an application for them: for the numbers of instances, signals, bits, arrays
and assertions, for every statement of an instance or of a task, and for the
state machines; and the application controls, saves and merges coverage as the
functions do. Fixed designs hold every kind of statement, whose numbers must
be sums of the rows in the coverage file, every form of a state machine, and
the requests that are refused."""

import argparse
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import random
import sys
import tempfile

import run_coverage_control_tests as functions
from run_vpi_tests import ROOT, build_plugin

TYPES = list(functions.TYPES)  # In the order of 40.3.1 and of 40.5.1.
CONTROLS = ('START', 'STOP', 'RESET', 'CHECK', 'MERGE', 'SAVE')
WAY = [('wait', 'EventControl', [('case', 'Case', [
    (f'if{k}', 'If', [(f'to{k}', 'Assignment', [])]) for k in range(3)])])]
TASKS = [[('', 'Begin', [('add', 'Assignment', []), ('cover', 'ImmediateCover', [('', 'cover')])])],
         [('', 'Begin', [('set1', 'Assignment', []), ('now', 'ImmediateAssert', [('', 'now')])])],
         [('', 'Begin', [('set2', 'Assignment', []), ('later', 'ImmediateAssert', [('', 'later')])])]]


class Instance(functions.Instance):
    """An instance, any of whose assertions can be stopped alone."""

    def __init__(self, *args):
        self.stopped = set()
        super().__init__(*args)

    def tell(self, assertion, arm):
        if assertion not in self.stopped:
            super().tell(assertion, arm)


functions.Instance = Instance


class Model(functions.Model):
    def control(self, action, name, extent, scope):
        chosen = self.chosen(scope, extent)
        result = super().control(action, name, extent, scope)
        if chosen and name == 'ASSERTION' and action in ('START', 'STOP'):
            for instance in chosen:
                instance.on[name] = True
                instance.stopped = set(instance.result) if action == 'STOP' else set()
        return result

    def steer(self, action, name, target):
        """What vpi_control gives: an error of the function is one with a 0."""
        path, _, last = target.rpartition('.')
        if action == 'SAVE':
            result = self.save(name, target)
        elif action == 'MERGE':
            result = self.merge(name, target)
        elif last not in ('p', 'q'):
            result = self.control(action, name, 'MODULE', f'"{target}"')
        elif name != 'ASSERTION':
            result = -1
        else:
            instance = self.instances[path]
            if action != 'CHECK':
                self.sample()
            if action == 'START':
                instance.stopped.discard(last)
            elif action == 'STOP':
                instance.stopped.add(last)
            elif action == 'RESET':
                instance.result[last] = dict.fromkeys(functions.ARMS, 0)
            measured = self.measured(instance, 'ASSERTION')
            result = int(measured or action in ('STOP', 'RESET'))
        self.out.append('error 0' if result == -1 else str(result))

    def numbers_of(self, instance, name, counts):
        """The maximum, how many are covered, and the sum of the counts."""
        if counts and not self.measured(instance, name):
            return f'{len(counts)} - -'
        return f'{len(counts)} {sum(n != 0 for n in counts)} {sum(counts)}'

    def assertion(self, instance, which):
        arms = instance.result[which]
        if not self.measured(instance, 'ASSERTION'):
            return '1' + ' -' * 8
        # A cover that does not match has not failed.
        good = arms['success'] and (which == 'cover' or not arms['failure'])
        order = ('attempt', 'success', 'vacuous', 'failure', 'disabled', 'killed')
        return ' '.join(['1', str(int(good)), str(arms['success'])] + [str(arms[a]) for a in order])

    def bits(self, instance, name, one=None):
        width = len(instance.values[name])
        rows = [instance.bits[name, b] for b in range(width) if one is None or b == one]
        return self.numbers_of(instance, 'TOGGLE',
                               [max(rise, fall, 1) if len(seen) == 2 else 0
                                for rise, fall, seen in rows])

    def tree(self, instance, nodes, above, made):
        for node in nodes:
            here = len(made)
            made.append('')
            if len(node) == 2:  # The action of an assertion that has none.
                made[here] = f'{here} {above} NullStmt {instance.lines[node[1]]} 0 0 0'
                continue
            row, kind, inside = node
            self.tree(instance, inside, here, made)
            if kind.startswith('Immediate'):
                numbers = self.assertion(instance, row)
            else:
                numbers = self.numbers_of(instance, 'STATEMENT', self.executed(instance, node))
            made[here] = f'{here} {above} {kind} {instance.lines.get(row, 0)} {numbers}'

    def executed(self, instance, node):
        counts = [instance.line[node[0]]] if node[0] else []
        for inner in node[2] if len(node) == 3 else ():
            counts += self.executed(instance, inner)
        return counts

    def do(self, k, step):
        kind, *args = step
        if kind not in ('look', 'statements', 'machines', 'steer'):
            super().do(k, step)
            return
        self.instances['drive'].hit(f'step{k}')
        if kind == 'steer':
            self.steer(*args)
            return
        self.sample()
        if kind == 'look':
            path, what = args
            instance = self.instances[path]
            if what is None:
                text = ' '.join(str(instance.covered(name) if self.measured(instance, name) else 0)
                                for name in TYPES)
            elif what in functions.ASSERTIONS:
                text = self.assertion(instance, what)
            elif what == 'memory':
                text = '2 - -'
            else:
                name, _, bit = what.partition('[')
                text = self.bits(instance, name, int(bit[:-1]) if bit else None)
            self.out.append('see ' + text)
        elif kind == 'statements':
            path, task = args
            instance = self.instances[path]
            made = []
            if task is not None:
                self.tree(instance, TASKS[task], -1, made)
            else:
                for roots in ([WAY] if 'wait' in instance.lines else []) + TASKS:
                    self.tree(instance, roots, -1, made)
            self.out += made + [f'{len(made)} statements']
        else:
            path, = args
            instance = self.instances[path]
            if instance.fsm:
                counts = [instance.fsm[f'state@{n}'] for n in range(3)]
                line = (f'state {path}.state Fsm line {instance.lines["state"]} in {path} '
                        + self.numbers_of(instance, 'FSM_STATE', counts)
                        + f' = state EnumVar 2 {instance.values["state"]}')
                for value, n in zip(functions.STATES, counts):
                    line += f' | FsmHandle {value} ' + self.numbers_of(instance, 'FSM_STATE', [n])
                self.out.append(line)
            self.out.append(f'{int(bool(instance.fsm))} machines')


def written(step):
    kind, *args = step
    if kind == 'look':
        return f'$see("{args[0]}{"." + args[1] if args[1] else ""}");'
    if kind == 'statements':
        return f'$statements("{args[0]}{"" if args[1] is None else f".run{args[1]}"}");'
    if kind == 'machines':
        return f'$machines("{args[0]}");'
    if kind == 'steer':
        return f'$steer({CONTROLS.index(args[0])}, {TYPES.index(args[1])}, "{args[2]}");'
    return functions.written(step)


def script(rng, length):
    """The steps of a driver of the functions, with requests of VPI among them.
    Most of them are about a few instances, so that there is much to see."""
    design = functions.Design([])
    paths = [p for p, i in design.instances.items() if i.definition != 'drive']
    movable = [p for p in paths if design.instances[p].definition != 'prog']
    busy = rng.sample(movable, rng.randrange(1, 4))
    moved = {p: rng.choice(busy) if rng.random() < 0.9 else p for p in movable}
    steps = []
    for step in functions.script(rng, length):
        if step[0] in ('set', 'run', 'kill', 'on'):
            step = (step[0], moved[step[1]], *step[2:])
        # What a rising clock starts runs only after the driver waits.
        if steps and steps[-1][2:] != ('clk', '1') and rng.random() < 0.45:
            path, what = rng.choice(busy if rng.random() < 0.8 else paths), rng.random()
            if what < 0.5:
                odd = design.instances[path].definition == 'odd'
                name = rng.choice(list(functions.SIGNALS))
                bit = rng.randrange(len(functions.SIGNALS[name]))
                steps.append(('look', path, rng.choice(
                    [None, name, 'p', 'q', 'memory' if odd else 'sig']
                    + ([f'{name}[{bit}]'] if len(functions.SIGNALS[name]) > 1 else []))))
            elif what < 0.7:
                steps.append(('statements', path, rng.choice((None, 0, 1, 2))))
            elif what < 0.8:
                steps.append(('machines', path))
            else:
                action = rng.choice(CONTROLS)
                target = (rng.choice(('one', 'two', 'none')) if action in ('MERGE', 'SAVE') else
                          rng.choice((path, path, path + '.p', path + '.q')))
                steps.append(('steer', action, rng.choice(TYPES), target))
        steps.append(step)
    # At the end every object of these instances.
    every = [(kind, path) for path in busy for kind in ('machines', 'instance', 'process')]
    for kind, path in every:
        steps[-1:-1] = {'machines': [('machines', path)], 'process': [('statements', path, None)],
                        'instance': [('look', path, what) for what in
                                     [None, 'p', 'q', *functions.SIGNALS, 'sig[0]', 'count[1]']]}[kind]
    return steps


def options_of(rng):
    kinds = list(functions.KINDS) if rng.random() < 0.6 else rng.sample(functions.KINDS,
                                                                        rng.randrange(0, 6))
    selected, options = ['top', 'drive'], []
    if kinds:
        options.append('--code-coverage=' + ','.join(kinds))
        if rng.random() < 0.3:
            selected = rng.sample(['top.w', 'top.a', 'top.b[0]', 'top.face', 'top.g[1].u', 'drive'],
                                  rng.randrange(1, 4))
            options += ['--coverage-scope=' + s for s in selected]
    return kinds, selected, options


def random_design(args, seed, work):
    rng = random.Random(seed)
    steps = script(rng, 30 + seed % 50)
    design = functions.Design([written(s) for s in steps])
    kinds, selected, options = options_of(rng)
    tier = '--tier=' + ('native' if seed % 8 == 0 else 'vm')
    vpi = '--vpi=' + str(args.plugin)
    tops = ['--top=top', '--top=drive']  # Nothing instantiates `never`.
    (work / 'design.sv').write_text('\n'.join(design.text) + '\n')
    model = Model(design, kinds, selected)
    model.begin()
    model.end_step()
    design.instances['drive'].hit('step0')
    for k, step in enumerate(steps):
        if k:
            model.do(k, step)
    if rng.random() < 0.2:
        dump = functions.run(args, work, '--dump-sir=1', vpi, *tops, *options, 'design.sv').stdout
        (work / 'design.sir').write_text(dump)
        out = functions.run(args, work, vpi, tier, *options, '--load-sir=design.sir').stdout
    else:
        out = functions.run(args, work, vpi, tier, *tops, *options, 'design.sv').stdout
    out = out.splitlines()
    for n, (want, have) in enumerate(zip(model.out, out)):
        if want != have:
            return [f'line {n + 1}: {have}\n  instead of {want}']
    return [] if len(out) == len(model.out) else [f'{len(out)} lines instead of {len(model.out)}']


# Every kind of statement, one on a line. Those of a randcase and of a
# randsequence have no handles (SILENT below).
KINDS = """interface bus;
  int n = 0;
  initial
    n = 1;
  function void set();
    n = 2;
  endfunction
endinterface
package pack;
  function int twice(int v);
    return 2 * v;
  endfunction
endpackage
class packet;
  int size;
  function void grow();
    size = size + 1;
    if (size > 1)
      size = 0;
  endfunction
endclass
module kinds;
  import pack::*;
  int a = 0, b = 0, list[3], odd;
  logic [3:0] forced = 0;
  wire logic net;
  event e, f;
  typedef union tagged { void None; int Some; } maybe;
  maybe m = tagged Some 3;
  packet p = new;
  bus u();
  process job;
  task walk();
    foreach (list[i])
      list[i] = i;
    while (a < 3)
      a++;
    do
      a--;
    while (a > 0);
    repeat (2)
      a += 2;
    forever begin
      a -= 1;
      if (a == 2)
        continue;
      if (a < 2)
        break;
    end
    return;
  endtask
  function automatic int choose(int v);
    unique case (v)
      0:
        return 1;
      1: begin
        begin : inner
          int w;
          w = v + 1;
          return w;
        end
      end
      default:
        ;
    endcase
    case (m) matches
      tagged Some .n:
        return n;
      tagged None:
        return 0;
    endcase
    return 9;
  endfunction
  function void silent();
    randcase
      1:
        b = 1;
    endcase
    randsequence (main)
      main : { b = 2;
             };
    endsequence
  endfunction
  if (1) begin : g
    initial begin : named
      wait (a != 0);
      disable kinds.later;
    end
  end
  initial begin : later
    begin : deep
      b = 76;
    end
    #50;
    b = 77;
  end
  initial begin
    walk();
    void'(choose(1));
    b = choose(0) + choose(5);
    void'($random);
    silent();
    p.grow();
    u.set();
    fork
      #1
        ->e;
      @e
        a = 9;
      ->> #1 f;
      @(f)
        ;
    join
    fork
      begin
        #3;
        b = 4;
      end
    join_none
    wait fork;
    fork
      #30
        b = 5;
    join_any
    disable fork;
    fork
      begin
        #1;
        ->e;
        #1;
        ->f;
      end
    join_none
    wait_order (e, f)
      b = 6;
    else
      b = 7;
    assign forced = 3;
    deassign forced;
    force net = 1;
    release net;
    a = #1 b;
    a <= #1 b;
    for (int i = 0, j = 0; i < 2; i++, j += 2)
      if (j > 0)
        b = j;
      else
        for (a = 0; a < 2; a = a + 1)
          b = a;
    assert (a == 2)
      b = 8;
    else
      b = 9;
    assume #0 (b == 8);
    cover (a == 3)
      b = 10;
    if (m matches tagged Some .n &&& n == 3)
      b = 11;
    expect (@(e) 1)
      b = 12;
  end
  always @(a)
    b = b + 0;
  always_comb
    if (a[0])
      odd = 1;
    else
      odd = 0;
  final
    b = 99;
  held: assert property (@(e) a > 0)
    b = 13;
  else
    b = 14;
  initial begin
    #40
      ->e;
    #1
      $statements("kinds");
    $statements("kinds.u");
    $statements("pack");
    $statements("kinds.p.grow");
    $display("%0d", $coverage_get_max(`SV_COV_STATEMENT, `SV_COV_MODULE, kinds));
    $finish;
  end
endmodule
"""


def kinds(args, work):
    """What a handle gives is the sum of the rows of its statements in the
    coverage file; every such row has one handle, and so the functions count
    as many statements."""
    (work / 'kinds.sv').write_text(KINDS)
    lines = KINDS.splitlines()
    first = lines.index('  function void silent();') + 1
    silent = range(first + 1, first + 10)
    late = [n for n, text in enumerate(lines, 1) if text == '    b = 99;' or
            n > lines.index('      $statements("kinds");') + 1]
    failures = []
    for tier in ('--tier=vm', '--tier=native', '--tier-check'):
        out = functions.run(args, work, '--vpi=' + str(args.plugin), tier, '--coverage=kinds.json',
                            '--code-coverage=line,assertion', 'kinds.sv').stdout.splitlines()
        counts, results = {}, {}
        for p in json.loads((work / 'kinds.json').read_text())['code']['points']:
            key = p['instance'] or 'none', p['source'][1]
            if p['kind'] == 'line':
                assert key not in counts, f'two statements in line {key}'
                # What follows the request has not run yet.
                counts[key] = 0 if p['source'][1] in late else p['count']
            else:
                results.setdefault(key, []).append(p['count'])
        blocks = []
        for line in out:
            blocks = blocks or [[]]
            if line.endswith(' statements'):
                blocks.append([])
            elif blocks:
                blocks[-1].append(line.split())
        *trees, rest = blocks
        seen = set()
        for path, rows in zip(('kinds', 'kinds.u', 'pack', 'none'), trees):
            own = {}
            for row in rows:
                number, above, kind, line = int(row[0]), int(row[1]), row[2], int(row[3])
                own[number] = above, kind, line, row[4:]
            inside = {n: [] for n in own}
            for n, (above, kind, line, _) in own.items():
                if kind in ('Begin', 'NamedBegin', 'Fork', 'NamedFork', 'NullStmt'):
                    continue
                if (path, line) in seen:
                    failures.append(f'{tier}: two handles for line {line} of {path}')
                seen.add((path, line))
                while n != -1:
                    inside[n].append(line)
                    n = own[n][0]
            for n, (above, kind, line, have) in own.items():
                each = [counts.get((path, i), '-') for i in inside[n]]
                if path in ('pack', 'none'):
                    each = ['-'] * len(each)
                if kind.startswith('Immediate') or kind in ('Assert', 'Cover'):
                    six = results[path, line]
                    good = int(six[1] != 0 and (six[3] == 0 or kind == 'ImmediateCover'))
                    want = [1, good, six[1], *six]
                elif '-' in each:
                    want = [len(each), '-', '-']
                else:
                    want = [len(each), sum(c != 0 for c in each), sum(each)]
                if [str(w) for w in want] != have:
                    failures.append(f'{tier}: {kind} in line {line}: {have} instead of {want}')
        missing = {(path, line) for path, line in counts
                   if path != 'none' and (path, line) not in seen}
        # The action of an assertion of the module is no part of a process.
        held = [n for n, text in enumerate(lines, 1) if text.strip() in ('b = 13;', 'b = 14;')]
        wanted = {('kinds', n) for n in held} | {('kinds', n) for n in silent
                                                 if ('kinds', n) in counts}
        if missing != wanted:
            failures.append(f'{tier}: without a handle {sorted(missing ^ wanted)}')
        total = sum(path == 'kinds' for path, _ in counts)
        if rest != [[str(total)]]:
            failures.append(f'{tier}: {rest} statements instead of {total}')
    return failures


# The forms of a state machine: its declarations, how it moves, and what an
# application sees: the name, the expression with its type, width and value,
# and each state with how often it was reached.
MACHINES = [
    ('enum', 'enum logic [1:0] {A, B, C} s = A;',
     'always @(posedge clk) case (s) A: s <= B; B: s <= C; default: s <= A; endcase',
     ['s = s EnumVar 2 10', '00 1', '01 1', '10 1']),
    ('case items', 'logic [2:0] s = 1;',
     'always @(posedge clk) case (s) 1: s <= 2; 2: s <= 4; 4: s <= 1; endcase',
     ['s = s Reg 3 100', '001 1', '010 1', '100 1']),
    ('register of a pragma', """/* tool state_vector s enum e */
  logic [3:0] s = 1; parameter [3:0] /* tool enum e */ X = 1, Y = 3, Z = 9;""",
     'always @(posedge clk) s <= s + 1;', ['s = s Reg 4 0011', '0001 1', '0011 1', '1001 0']),
    ('part of a register', """/* tool state_vector s[4:3] part enum e */
  logic [5:0] s = 6'b001000; parameter [1:0] /* tool enum e */ X = 1, Y = 2;""",
     'always @(posedge clk) s <= s + 8;', ['part = s[4:3] PartSelect 2 11', '01 1', '10 1']),
    ('ascending part', """/* tool state_vector s[1:2] part enum e */
  logic [0:3] s = 4'b0010; parameter [1:0] /* tool enum e */ X = 1, Y = 2;""",
     'always @(posedge clk) s <= s + 2;', ['part = s[1:2] PartSelect 2 11', '01 1', '10 1']),
    ('one bit', """/* tool state_vector s[2:2] flag enum e */
  logic [3:0] s = 0; parameter /* tool enum e */ N = 1'b0, O = 1'b1;""",
     'always @(posedge clk) s <= s + 4;', ['flag = s[2:2] PartSelect 1 0', '0 2', '1 1']),
    ('elements', """/* tool state_vector s[1:0] low enum e */
  logic [2:0][1:0] s = 1; parameter [3:0] /* tool enum e */ X = 1, Y = 3;""",
     'always @(posedge clk) s <= s + 1;', ['low = s[1:0] PartSelect 4 0011', '0001 1', '0011 1']),
    ('several registers', """/* tool state_vector {a, b, c} joined enum e */
  logic [1:0] a = 0; bit b = 1; int c = 0;
  parameter [34:0] /* tool enum e */ X = 35'h100000000, Y = 35'h300000001;""",
     'always @(posedge clk) begin a <= a + 1; c <= 1; end',
     ['joined = {a, b, c} Operation 35 10100000000000000000000000000000001',
      '00100000000000000000000000000000000 1', '01100000000000000000000000000000001 1']),
    # What --code-coverage=fsm cannot measure is no machine.
    ('computed values', 'enum logic [1:0] {A, B, C} s = A;',
     'always @(posedge clk) if (s == A) s <= B; else s <= s.next();', None),
    ('elements of an array', 'enum logic {A, B} s[2] = \'{A, B};',
     'always @(posedge clk) if (s[0] == A) s[0] <= B; else s[0] <= A;', None),
    ('no states', '/* tool state_vector s enum e */ logic [1:0] s = 1;',
     'always @(posedge clk) s <= s + 1;', None),
]
MACHINE = """module top;
  bit clk = 0;
  {declared}
  {moves}
  initial begin
    repeat (2) begin #1 clk = 1; #1 clk = 0; end
    #1 $machines("top");
    $finish;
  end
endmodule
"""
REFUSED = """module top;
  bit a = 1;
  real r = 0;
  string s = "text";
  bit list[4];
  bit queue[$] = {1, 0};
  parameter P = 3;
  struct {bit x; int y;} pair;
  p: assert property (@(posedge a) 1);
  initial begin : here
    automatic bit [2:0] frame = 1;
    automatic real wave = 1;
    $wrong("top", "top.p", "top.a");
    $see("top.r"); $see("top.s"); $see("top.list"); $see("top.list[1]"); $see("top.queue");
    $see("top.P"); $see("top.pair"); $see("top.pair.y"); $see("top.here.frame"); $see("top.here.wave");
    $see("top.here");
    #1 $finish;
  end
endmodule
"""


def machines(args, work):
    failures = []
    for name, declared, moves, wanted in MACHINES:
        text = MACHINE.replace('{declared}', declared).replace('{moves}', moves)
        (work / 'machine.sv').write_text(text)
        for option in ([], ['--code-coverage=fsm']):
            out = functions.run(args, work, '--vpi=' + str(args.plugin), *option,
                                'machine.sv').stdout.splitlines()
            if wanted is None:
                if out != ['0 machines']:
                    failures.append(f'{name} {option}: {out}')
                continue
            head, *states = wanted
            numbers = [int(s.split()[1]) for s in states]

            def three(counts):
                if not option:
                    return f'{len(counts)} - -'
                return f'{len(counts)} {sum(n != 0 for n in counts)} {sum(counts)}'
            title, _, expression = head.partition(' = ')
            source = next(n for n, line in enumerate(text.splitlines(), 1)
                          if 'state_vector' in line or ' s = ' in line)
            line = f'{title} top.{title} Fsm line {source} in top {three(numbers)} = {expression}'
            for state, n in zip(states, numbers):
                line += f' | FsmHandle {state.split()[0]} {three([n])}'
            # A register that a pragma names as it is has its own place.
            place = next((n for n, x in enumerate(text.splitlines(), 1) if ' s = ' in x), None)
            if name == 'register of a pragma':
                line = line.replace(f'line {source}', f'line {place}')
            if out != [line, '1 machines']:
                failures.append(f'{name} {option}: {out}\n  instead of {line}')
    return failures


# A net has one value under several names, and each name counts for itself.
SIGNALS = """module sub(input wire [1:0] p);
endmodule
module top;
  logic [2:0] v = 3'b010;
  wire [1:0] n = v[1:0];
  sub u(n);
  sub u2(n);
  p: assert property (@(posedge v[2]) 1);
  initial begin
    #1 v = 3'b1x0;
    #1 v = 3'b001;
    #1 v = 3'b100;
    #1 $see("top.v"); $see("top.v[2]"); $see("top.v[1]"); $see("top.v[0]");
    $see("top.n"); $see("top.u.p"); $see("top.u.p[1]");
    $steer(2, 3, "top.u");
    $see("top.n"); $see("top.u.p"); $see("top.u2.p");
    $steer(2, 3, "top");
    #1 v = 3'b000;
    #1 v = 3'b100;
    #1 v = 3'b000;
    #1 $see("top.v"); $see("top.v[2]");
    v = 3'b001;
    $steer(1, 0, "top.p");
    v = 3'b000;
    $see("top.v[0]");
    $finish;
  end
endmodule
"""
SIGNALS_OUTPUT = [
    # Two rises and one fall, 1 to x to 0 without either, and one of each.
    'see 3 3 4', 'see 1 1 2', 'see 1 1 1', 'see 1 1 1', 'see 2 2 2', 'see 2 2 2', 'see 1 1 1',
    '1', 'see 2 2 2', 'see 2 0 0', 'see 2 2 2', '1',
    'see 3 1 2', 'see 1 1 2',  # Two falls and one rise.
    '1', 'see 1 1 1']  # The control has read the value that lasted no time.


# With the coverage of top.u alone, only its name for the net has counts.
ONE_SCOPE = [w if w == '1' or i in (5, 6, 9) else w[:5] + ' - -'
             for i, w in enumerate(SIGNALS_OUTPUT)]


def signals(args, work):
    (work / 'signals.sv').write_text(SIGNALS)
    failures = []
    for option, wanted in (('--tier=vm', SIGNALS_OUTPUT), ('--tier=native', SIGNALS_OUTPUT),
                           ('--tier-check', SIGNALS_OUTPUT),
                           ('--coverage-scope=top.u', ONE_SCOPE)):
        out = functions.run(args, work, '--vpi=' + str(args.plugin), option,
                            '--code-coverage=toggle,assertion', 'signals.sv').stdout.splitlines()
        failures += [f'{option}: {f}' for f in functions.differences(
            dict(enumerate(wanted)), dict(enumerate(out)), 'line')]
    return failures


def refused(args, work):
    (work / 'refused.sv').write_text(REFUSED)
    needs = 'a control of coverage needs an instance or an assertion'
    nothing = 'this object has no statements, bits, states or assertions to cover'
    want = [f'max of an instance: -1 {nothing}',
            'type of an assertion: -1 a coverage type is a property of an instance',
            'type of a variable: -1 a coverage type is a property of an instance',
            'attempts of a variable: -1 this coverage property needs an assertion',
            'stop without a type: 0 a control of coverage needs a coverage type',
            f'stop of a variable: 0 {needs}',
            'statements of an assertion: 0 a control of an assertion is one of assertion coverage',
            'merge of nothing: 0 no coverage of this design was found under this name',
            'save without a name: 0 the coverage was not saved',
            'machines of a variable: 0 unsupported VPI iteration for this parent',
            'see - - -', 'see - - -', 'see 4 - -', 'see 1 - -', 'see - - -', 'see - - -',
            'see - - -', 'see 32 - -', 'see 3 - -', 'see - - -', 'see 14 12 12']
    out = functions.run(args, work, '--vpi=' + str(args.plugin), '--code-coverage=line,toggle',
                        'refused.sv').stdout.splitlines()
    return functions.differences(dict(enumerate(want)), dict(enumerate(out)), 'line')


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--kirimasim', required=True, type=lambda p: str(Path(p).resolve()))
    parser.add_argument('--cc', default='cc')
    parser.add_argument('--seeds', type=int, default=48)
    parser.add_argument('--first', type=int, default=0)
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--keep', type=Path, help='where to leave the designs that fail')
    args = parser.parse_args()

    def one(seed):
        with tempfile.TemporaryDirectory() as folder:
            work = Path(folder)
            try:
                failures = random_design(args, seed, work)
            except AssertionError as error:
                failures = [str(error)]
            if failures and args.keep:
                args.keep.mkdir(parents=True, exist_ok=True)
                (args.keep / f'{seed}.sv').write_text((work / 'design.sv').read_text())
            return [f'seed {seed}: {f}' for f in failures]
    with tempfile.TemporaryDirectory() as built:
        args.plugin = Path(built) / 'coverage.vpi'
        build_plugin(args.cc, ROOT / 'tests/probes/vpi/coverage.c', args.plugin)
        with ThreadPoolExecutor(args.jobs) as pool:
            results = list(pool.map(one, range(args.first, args.first + args.seeds)))
        for failure in (f for result in results for f in result):
            print(failure, file=sys.stderr)
        good = sum(not r for r in results)
        for fixed in (kinds, machines, signals, refused):
            with tempfile.TemporaryDirectory() as folder:
                failures = fixed(args, Path(folder))
                for failure in failures[:12]:
                    print(f'{fixed.__name__}: {failure}', file=sys.stderr)
                good -= bool(failures)
    print(f'coverage through VPI: {good}/{len(results)} designs')
    return good != len(results)


if __name__ == '__main__':
    sys.exit(main())
