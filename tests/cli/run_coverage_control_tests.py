#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""The coverage functions of IEEE 1800-2023 40.3 (ASSERTION_COVERAGE_SPEC,
"Assertion points" and "The coverage functions") against a model.

Each design is a tree of instances of one body: modules, an interface, a
program, a nested module, instances in arrays and generate blocks. A second
top module drives them at random: it runs their tasks, moves their state
machines, ticks the clocks of their assertions, and between these it stops,
starts, resets, saves and merges coverage of a random type in a random scope.
The model follows every statement, bit, state and assertion. It gives the
result of every call, and at the end the count of every row in the file of
--coverage."""

import argparse
from concurrent.futures import ThreadPoolExecutor
import copy
import json
from pathlib import Path
import random
import subprocess
import sys
import tempfile

TYPES = {'ASSERTION': 'assertion', 'FSM_STATE': 'fsm', 'STATEMENT': 'line', 'TOGGLE': 'toggle'}
KINDS = ('line', 'branch', 'toggle', 'expression', 'fsm', 'assertion')
ARMS = ('attempt', 'success', 'vacuous', 'failure', 'disabled', 'killed')
# The signals of the body: their width and their first value, the left bit first.
SIGNALS = {'sig': 'xx', 'go': '0', 'ok': '0', 'off': '0', 'clk': '0', 'count': '0000', 'state': '00'}
STATES = ('00', '01', '10')


def body(clocked):
    """The lines of one definition: (what it is in the model, text)."""
    lines = [('sig', 'logic [1:0] sig;'), ('go', 'bit go = 0;'), ('ok', 'bit ok = 0;'),
             ('off', 'bit off = 0;'), ('clk', 'bit clk = 0;'), ('count', 'bit [3:0] count = 0;'),
             ('state', 'enum logic [1:0] {A, B, C} state = A;')]
    if clocked:
        lines += [('wait', 'always @(posedge clk)'), ('case', '  case (state)'),
                  ('if0', '    A: if (go)'), ('to0', '      state <= B;'),
                  ('if1', '    B: if (go)'), ('to1', '      state <= C;'),
                  ('if2', '    C: if (go)'), ('to2', '      state <= A;'), ('', '  endcase')]
    lines += [('', 'task run0();'), ('add', '  count = count + 1;'), ('cover', '  cover (go);'),
              ('', 'endtask'),
              ('', 'task run1();'), ('set1', "  sig = 2'b01;"), ('now', '  assert (ok) else;'),
              ('', 'endtask'),
              ('', 'task run2();'), ('set2', "  sig = 2'b1x;"), ('later', '  assert #0 (ok) else;'),
              ('', 'endtask'),
              ('p', 'p: assert property (@(posedge clk) disable iff (off) go |-> ok)'),
              ('', '  else'), ('fail', '    count = count + 2;'),
              ('q', 'q: assert property (@(posedge clk) go |=> ok) else;')]
    return lines


STATEMENTS = ('wait', 'case', 'if0', 'to0', 'if1', 'to1', 'if2', 'to2', 'add', 'cover', 'set1',
              'now', 'set2', 'later', 'fail')
ASSERTIONS = ('cover', 'now', 'later', 'p', 'q')
# The definitions: the keyword, whether it has the always procedure, and what it
# holds. An array has its elements in the order of the hierarchy.
DEFINITIONS = {
    'unit': ('module', True, []),
    'odd': ('module', True, []),
    'bus': ('interface', True, []),
    'prog': ('program', False, []),
    'inner': ('module', True, []),
    'wrap': ('module', True, [('inner', 'i'), ('unit', 'x'), ('unit', 'y')]),
    'top': ('module', True, [('odd', 'a'), ('unit', 'b[1:0]'), ('wrap', 'w'), ('bus', 'face'),
                             ('prog', 'pro'), ('unit', 'g[0].u'), ('unit', 'g[1].u')]),
    'never': ('module', True, []),
}


class Instance:
    def __init__(self, path, definition, lines):
        self.path, self.definition, self.lines = path, definition, lines
        self.values = dict(SIGNALS) if definition != 'drive' else {}
        self.last = {}
        self.partial = set()
        self.live = False  # An attempt of q waits for the next tick.
        self.pending = []  # Results of the deferred assertion.
        self.on = dict.fromkeys(TYPES, True)
        self.clear(TYPES)

    def clear(self, types):
        clocked = 'wait' in self.lines
        for name in types:
            if name == 'STATEMENT':
                self.line = {r: 0 for r in self.lines if r in STATEMENTS or r.startswith('step')}
            elif name == 'TOGGLE':
                self.bits = {(s, b): [0, 0, set()] for s in self.values
                             for b in range(len(self.values[s]))}
            elif name == 'FSM_STATE':
                arcs = ('arc@0-1', 'arc@1-2', 'arc@2-0', 'arc@other')
                self.fsm = dict.fromkeys(('state@0', 'state@1', 'state@2', 'state@other',
                                          'state@unknown') + arcs, 0) if clocked else {}
            else:
                self.result = {a: dict.fromkeys(ARMS, 0) for a in self.lines if a in ASSERTIONS}

    def hit(self, row):
        if self.on['STATEMENT']:
            self.line[row] += 1

    def tell(self, assertion, arm):
        if self.on['ASSERTION']:
            self.result[assertion][arm] += 1

    def sample(self):
        for name, value in self.values.items():
            before = self.last.get(name)
            for bit, new in enumerate(reversed(value)):
                if not self.on['TOGGLE']:
                    break
                row = self.bits[name, bit]
                if new != 'x':
                    row[2].add(new)
                    if before and before[-1 - bit] not in ('x', new):
                        row[new == '0'] += 1
        now, before = self.values.get('state'), self.last.get('state')
        if self.fsm and now != before and self.on['FSM_STATE']:
            self.fsm[f'state@{int(now, 2)}'] += 1
            if before:
                self.fsm[f'arc@{int(before, 2)}-{int(now, 2)}'] += 1
        self.last = dict(self.values)

    def tick(self, sampled):
        """What a rising clock does; `sampled` holds the values before its time step."""
        v = self.values
        at = STATES.index(v['state'])
        for row in ('case', f'if{at}'):
            self.hit(row)
        if v['go'] == '1':
            self.hit(f'to{at}')
            v['state'] = STATES[(at + 1) % 3]
        self.hit('wait')
        go, ok = sampled['go'] == '1', sampled['ok'] == '1'
        self.tell('p', 'attempt')
        if v['off'] == '1':
            self.tell('p', 'disabled')
        else:
            self.tell('p', 'success' if go and ok else 'failure' if go else 'vacuous')
            if go and not ok:
                self.hit('fail')
                self.add(2)
        if self.live:
            self.tell('q', 'success' if ok else 'failure')
        self.tell('q', 'attempt')
        if not go:
            self.tell('q', 'vacuous')
        self.live = go

    def add(self, n):
        self.values['count'] = f"{(int(self.values['count'], 2) + n) % 16:04b}"

    def items(self, name):
        return {'STATEMENT': self.line, 'TOGGLE': self.bits, 'ASSERTION': self.result,
                'FSM_STATE': [s for s in self.fsm if s in ('state@0', 'state@1', 'state@2')]}[name]

    def covered(self, name):
        if name == 'STATEMENT':
            return sum(n != 0 for n in self.line.values())
        if name == 'TOGGLE':
            return sum(len(row[2]) == 2 for row in self.bits.values())
        if name == 'FSM_STATE':
            return sum(self.fsm[s] != 0 for s in self.items(name))
        return sum(row['success'] != 0 for row in self.result.values())


def snapshot(instance, name):
    return copy.deepcopy({'STATEMENT': instance.line, 'TOGGLE': instance.bits,
                          'FSM_STATE': instance.fsm, 'ASSERTION': instance.result}[name])


def add(instance, name, saved):
    if name in ('STATEMENT', 'FSM_STATE'):
        rows = instance.line if name == 'STATEMENT' else instance.fsm
        for row in rows:
            rows[row] += saved[row]
    elif name == 'TOGGLE':
        for row, (rise, fall, seen) in saved.items():
            mine = instance.bits[row]
            mine[0] += rise
            mine[1] += fall
            mine[2] |= seen
    else:
        for row, arms in saved.items():
            for arm, n in arms.items():
                instance.result[row][arm] += n


class Design:
    """The source, and what each line of it is in which instance."""

    def __init__(self, steps):
        self.text, self.lines, self.instances = [], {}, {}
        for name in ('unit', 'odd', 'bus', 'prog', 'never', 'wrap', 'top'):
            self.define(name, '')
        self.text += ['package pack;', '  function int twice(int n); return 2 * n; endfunction',
                      'endpackage', 'module drive;', '  initial begin']
        rows = {}
        for k, step in enumerate(steps):
            self.text.append('    ' + step)
            rows[f'step{k}'] = len(self.text)
        self.lines['drive'] = rows
        self.text += ['  end', 'endmodule']
        self.place('top', 'top')
        self.instances['drive'] = Instance('drive', 'drive', rows)

    def define(self, name, indent):
        keyword, clocked, holds = DEFINITIONS[name]
        self.text.append(f'{indent}{keyword} {name};')
        rows = self.lines[name] = {}
        if name == 'wrap':
            self.define('inner', '  ')
        for row, text in body(clocked):
            self.text.append(f'{indent}  {text}')
            if row:
                rows[row] = len(self.text)
        if name == 'odd':
            self.text.append(f'{indent}  logic memory[2];')
        for held, instance in holds:
            if instance == 'g[0].u':
                self.text.append('  for (genvar k = 0; k < 2; ++k) begin : g')
                self.text.append('    unit u();')
                self.text.append('  end')
            elif not instance.startswith('g['):
                self.text.append(f'{indent}  {held} {instance}();')
        self.text.append(f'{indent}end{keyword}')

    def place(self, path, definition):
        made = self.instances[path] = Instance(path, definition, self.lines[definition])
        if definition == 'odd':
            made.partial.add('TOGGLE')
        for held, name in DEFINITIONS[definition][2]:
            for one in ([f'{name[:-5]}[{k}]' for k in (1, 0)] if name.endswith('[1:0]') else [name]):
                self.place(f'{path}.{one}', held)


# What the scope argument can be: the text, and the instances it names by
# themselves; None is an error. slang takes no name of an interface instance here.
def scopes(design):
    known = {}
    for path, instance in design.instances.items():
        known[f'"{path}"'] = [path]
        if instance.definition not in ('bus', 'prog'):
            known[path] = [path]
        name = 'wrap.inner' if instance.definition == 'inner' else instance.definition
        known.setdefault(f'"{name}"', [])
        if path not in known[f'"{name}"']:
            known[f'"{name}"'].append(path)
    known.update({'"never"': [], '"pack"': [], '"inner"': None, '"top.none"': None, '""': None,
                  '$root': []})
    return known


class Model:
    def __init__(self, design, kinds, selected):
        self.instances = design.instances
        self.kinds, self.selected, self.scopes = kinds, selected, scopes(design)
        self.files, self.out = {}, []

    def chosen(self, scope, extent):
        """The instances of table 40-2, or None for an error."""
        named = self.scopes[scope]
        if named is None or extent not in ('MODULE', 'HIER'):
            return None
        if scope == '$root' and extent == 'HIER':
            return list(self.instances.values())
        return [i for path, i in self.instances.items()
                if path in named or (extent == 'HIER' and
                                     any(path.startswith(n + '.') for n in named))]

    def measured(self, instance, name):
        return TYPES[name] in self.kinds and any(
            instance.path == s or instance.path.startswith(s + '.') for s in self.selected)

    def available(self, chosen, name):
        have = [i for i in chosen if self.measured(i, name) and i.items(name)]
        if not have:
            return 0
        missing = [i for i in chosen if not self.measured(i, name) or name in i.partial]
        return 2 if missing else 1

    def control(self, action, name, extent, scope):
        chosen = self.chosen(scope, extent)
        if chosen is None or name not in TYPES or action not in ('START', 'STOP', 'RESET', 'CHECK'):
            return -1
        if action != 'CHECK':
            self.sample()
        for instance in chosen:
            if action in ('START', 'STOP'):
                instance.on[name] = action == 'START'
            elif action == 'RESET':
                instance.clear([name])
        return self.available(chosen, name) if action in ('START', 'CHECK') else 1

    def numbers(self, name, extent, scope):
        chosen = self.chosen(scope, extent)
        if chosen is None or name not in TYPES:
            return -1, -1
        self.sample()
        have = [i for i in chosen if self.measured(i, name)]
        return sum(len(i.items(name)) for i in have), sum(i.covered(name) for i in have)

    def save(self, name, file):
        if name not in TYPES or not file:
            return -1
        if not self.available(self.instances.values(), name):
            return 0
        self.sample()
        self.files.setdefault(file, {})[name] = {path: snapshot(i, name)
                                                 for path, i in self.instances.items()}
        return 1

    def merge(self, name, file):
        if name not in TYPES or file not in self.files:
            return -1
        if name not in self.files[file]:
            return 0
        self.sample()
        for path, saved in self.files[file][name].items():
            add(self.instances[path], name, saved)
        return 1

    def sample(self):
        for instance in self.instances.values():
            instance.sample()

    def begin(self):
        """Time 0: every procedure starts. The driver waits first."""
        for instance in self.instances.values():
            if 'wait' in instance.lines:
                instance.hit('wait')

    def end_step(self):
        for instance in self.instances.values():
            for ok in instance.pending:
                instance.tell('later', 'success' if ok else 'failure')
            instance.pending = []
        self.sample()
        self.before = {p: dict(i.values) for p, i in self.instances.items()}

    def do(self, k, step):
        """One statement of the driver: its count, then what it does."""
        self.instances['drive'].hit(f'step{k}')
        kind, *args = step
        if kind == 'wait':
            self.end_step()
        elif kind == 'set':
            path, name, value = args
            instance = self.instances[path]
            instance.values[name] = value
            if name == 'clk' and value == '1':
                # The procedures and assertions run before the time step ends.
                instance.tick(self.before[path])
        elif kind == 'run':
            instance, which = self.instances[args[0]], args[1]
            ok, go = instance.values['ok'] == '1', instance.values['go'] == '1'
            if which == 0:
                instance.hit('add')
                instance.add(1)
                instance.hit('cover')
                instance.tell('cover', 'attempt')
                instance.tell('cover', 'success' if go else 'failure')
            elif which == 1:
                instance.hit('set1')
                instance.values['sig'] = '01'
                instance.hit('now')
                instance.tell('now', 'attempt')
                instance.tell('now', 'success' if ok else 'failure')
            else:
                instance.hit('set2')
                instance.values['sig'] = '1x'
                instance.hit('later')
                instance.tell('later', 'attempt')
                instance.pending.append(ok)
        elif kind == 'kill':
            instance = self.instances[args[0]]
            if instance.live:
                instance.tell('q', 'killed')
            instance.live = False
        elif kind == 'control':
            self.out.append(str(self.control(*args)))
        elif kind == 'get':
            self.out.append('%d %d' % self.numbers(*args))
        elif kind == 'save':
            self.out.append(str(self.save(*args)))
        elif kind == 'merge':
            self.out.append(str(self.merge(*args)))


def written(step):
    """The text of a step of the driver."""
    kind, *args = step
    if kind == 'wait':
        return '#1;'
    if kind == 'set':
        return f"{args[0]}.{args[1]} = {args[2]};"
    if kind == 'run':
        return f'{args[0]}.run{args[1]}();'
    if kind == 'kill':
        return f'$assertkill(0, {args[0]}.q);'
    if kind == 'on':
        return f'$asserton(0, {args[0]}.q);'
    if kind == 'finish':
        return '$finish;'
    macro = [a if a.lstrip('-').isdigit() else f'`SV_COV_{a}' for a in args[:-1]]
    if kind == 'control':
        return f'$display("%0d", $coverage_control({", ".join(macro + args[-1:])}));'
    if kind == 'get':
        call = ', '.join(macro + args[-1:])
        return f'$display("%0d %0d", $coverage_get_max({call}), $coverage_get({call}));'
    return f'$display("%0d", $coverage_{kind}({macro[0]}, "{args[-1]}"));'


def script(rng, length):
    """The steps of a random driver."""
    design = Design([])
    movable = [p for p, i in design.instances.items() if i.definition not in ('prog', 'drive')]
    known = scopes(design)
    errors = [s for s, named in known.items() if named is None]
    good = [s for s in known if known[s] is not None]
    steps = [('wait',)]

    def scope():
        return rng.choice(errors) if rng.random() < 0.04 else rng.choice(good)

    def kind():
        return rng.choice(('19', '24', '-1')) if rng.random() < 0.02 else rng.choice(list(TYPES))

    def extent():
        return rng.choice(('0', '12')) if rng.random() < 0.02 else rng.choice(('MODULE', 'HIER'))
    while len(steps) < length:
        path, what = rng.choice(movable), rng.random()
        if what < 0.25:
            for name in ('go', 'ok', 'off'):
                if rng.random() < 0.5:
                    steps.append(('set', path, name, str(int(rng.random() < 0.6))))
            steps += [('wait',), ('set', path, 'clk', '1'), ('wait',), ('set', path, 'clk', '0'),
                      ('wait',)]
        elif what < 0.45:
            steps.append(('run', path, rng.randrange(3)))
        elif what < 0.5:
            # The driver waits first, so that no step of a clock is in the queue.
            steps += [('wait',), ('kill', path), ('on', path)]
        elif what < 0.55:
            steps.append(('wait',))
        elif what < 0.72:
            action = '4' if rng.random() < 0.02 else rng.choice(('START', 'STOP', 'RESET', 'CHECK'))
            steps.append(('control', action, kind(), extent(), scope()))
        elif what < 0.76:
            steps.append(('save', kind(), rng.choice(('one', 'two'))))
        elif what < 0.8:
            steps.append(('merge', kind(), rng.choice(('one', 'two', 'none'))))
        else:
            steps.append(('get', kind(), extent(), scope()))
    return (steps + [('wait',)] + [('get', name, 'HIER', '$root') for name in TYPES]
            + [('finish',)])


def rows(instances, model):
    """The rows that the file of --coverage has: (kind, instance, line, arm) -> count."""
    expected = {}
    for path, i in instances.items():
        if model.measured(i, 'STATEMENT'):
            expected.update({('line', path, i.lines[r], ''): n for r, n in i.line.items()})
        if model.measured(i, 'TOGGLE'):
            for (name, bit), row in i.bits.items():
                for arm, n in (('rise', row[0]), ('fall', row[1])):
                    expected['toggle', path, i.lines[name], f'{arm}@{bit}'] = n
        if model.measured(i, 'FSM_STATE'):
            expected.update({('fsm', path, i.lines['state'], arm): n for arm, n in i.fsm.items()})
        if model.measured(i, 'ASSERTION'):
            expected.update({('assertion', path, i.lines[a], arm): n
                             for a, arms in i.result.items() for arm, n in arms.items()})
    return expected


def differences(want, have, what):
    return [f'{what} {key}: {have.get(key)} instead of {want.get(key)}'
            for key in sorted(set(want) | set(have), key=str) if want.get(key) != have.get(key)][:6]


def run(args, work, *options, status=0):
    result = subprocess.run([args.kirimasim, *options], cwd=work, capture_output=True, text=True,
                            timeout=120)
    if result.returncode != status:
        raise AssertionError(f'{" ".join(options)}: exit code {result.returncode}\n'
                             + result.stderr[:1500])
    return result


def random_design(args, seed, work):
    rng = random.Random(seed)
    steps = script(rng, 40 + seed % 60)
    design = Design([written(s) for s in steps])
    kinds = list(KINDS) if rng.random() < 0.6 else rng.sample(KINDS, rng.randrange(0, 6))
    selected = ['top', 'drive']
    options = []
    if kinds:
        options.append('--code-coverage=' + ','.join(kinds))
        if rng.random() < 0.3:
            selected = rng.sample(['top.w', 'top.a', 'top.b[0]', 'top.face', 'top.g[1].u', 'drive'],
                                  rng.randrange(1, 4))
            options += ['--coverage-scope=' + s for s in selected]
    file = bool(kinds) and rng.random() < 0.7
    if file:
        options.append('--coverage=cov.json')
    options.append('--tier=' + ('native' if seed % 8 == 0 else 'vm'))
    tops = ['--top=top', '--top=drive']  # Nothing instantiates `never`.
    (work / 'design.sv').write_text('\n'.join(design.text) + '\n')
    model = Model(design, kinds, selected)
    model.begin()
    model.end_step()  # The driver waits at time 0; its own count comes with its step.
    design.instances['drive'].hit('step0')
    for k, step in enumerate(steps):
        if k:
            model.do(k, step)
    if rng.random() < 0.2 and kinds:
        dump = run(args, work, '--dump-sir=1', *tops, *[o for o in options if o.startswith('--code') or
                                                 '-scope' in o], 'design.sv').stdout
        (work / 'design.sir').write_text(dump)
        out = run(args, work, *options, '--load-sir=design.sir').stdout.splitlines()
    else:
        out = run(args, work, *options, *tops, 'design.sv').stdout.splitlines()
    failures = []
    asked = [s for s in steps if s[0] in ('control', 'get', 'save', 'merge')]
    if len(out) != len(model.out):
        failures.append(f'{len(out)} lines instead of {len(model.out)}')
    for step, want, have in zip(asked, model.out, out):
        if want != have:
            failures.append(f'{written(step)}: {have} instead of {want}')
    if file:
        code = json.loads((work / 'cov.json').read_text())['code']
        have = {(p['kind'], p['instance'], p['source'][1], p['arm']): p['count']
                for p in code['points'] if p['kind'] not in ('branch', 'expression')}
        failures += differences(rows(design.instances, model), have, 'row')
        assert code['definitions'] == ('code-5' if 'assertion' in kinds else 'code-4' if 'fsm' in
                                       kinds else code['definitions'])
    return failures[:8]


# Every form of assertion: its line, and the counts of its six rows.
FORMS = """module forms;
  bit clk = 0, a = 1, b = 0;
  int n = 0;
  sequence two; a ##1 a; endsequence
  assert property (@(posedge clk) a ##1 a);
  assume property (@(posedge clk) b |-> a);
  cover property (@(posedge clk) a ##1 a);
  cover sequence (@(posedge clk) a ##[1:2] a);
  restrict property (@(posedge clk) a);
  assert property (@(posedge clk) disable iff (b) a);
  always @(posedge clk) begin
    if (n < 2) assert property (a);
    n <= n + 1;
  end
  function void look();
    for (int i = 0; i < 3; ++i) begin assert (i != 1) else; end
    assert final (b) else;
    assume (a) else;
    cover (b);
    cover #0 (a);
    unique case (1'b1) a: ; default: ; endcase
  endfunction
  initial begin
    expect (@(posedge clk) a) else;
    look();
    expect (@(posedge clk) !a) else;
  end
  initial begin
    repeat (3) begin #5 clk = 1; #5 clk = 0; end
    $assertkill(0, forms);
    #5 clk = 1;
    $finish;
  end
endmodule
"""
FORM_COUNTS = {  # attempt, success, vacuous, failure, disabled, killed
    5: (3, 2, 0, 0, 0, 1), 6: (3, 0, 3, 0, 0, 0), 7: (3, 2, 0, 0, 0, 1), 8: (3, 3, 0, 0, 0, 2),
    10: (3, 3, 0, 0, 0, 0), 12: (2, 2, 0, 0, 0, 0), 16: (3, 2, 0, 1, 0, 0),
    17: (1, 0, 0, 1, 0, 0), 18: (1, 1, 0, 0, 0, 0), 19: (1, 0, 0, 1, 0, 0),
    20: (1, 1, 0, 0, 0, 0), 24: (1, 1, 0, 0, 0, 0), 26: (1, 0, 0, 1, 0, 0)}
DATA = """package pack; int level = 1; endpackage
module data;
  bit [2:0] v = {VALUE};
  string where = "data", file = "saved";
  function automatic int get(int kind); return $coverage_get(kind, `SV_COV_HIER, where); endfunction
  initial begin
    // A package belongs to no instance, so the design below $root is whole.
    $display("check %0d", $coverage_control(`SV_COV_CHECK, `SV_COV_TOGGLE, `SV_COV_HIER, $root));
    if ($test$plusargs("merge"))
      $display("merge %0d", $coverage_merge(`SV_COV_TOGGLE, file));
    $display("covered %0d", get(`SV_COV_TOGGLE));
    #1 v = 3'b001;
    $coverage_control(`SV_COV_STOP, `SV_COV_TOGGLE, `SV_COV_MODULE, data);
    if (!$test$plusargs("merge"))
      $display("save %0d %0d", $coverage_save(`SV_COV_TOGGLE, file),
               $coverage_save(`SV_COV_ASSERTION, file));
    $display("covered %0d of %0d", get(`SV_COV_TOGGLE), $coverage_get_max(`SV_COV_TOGGLE, `SV_COV_MODULE, data));
  end
endmodule
"""


def forms(args, work):
    (work / 'forms.sv').write_text(FORMS)
    failures = []
    for tier in ('--tier=vm', '--tier=native', '--tier-check'):
        run(args, work, tier, '--code-coverage=assertion', '--coverage=forms.json', 'forms.sv')
        have = {}
        for p in json.loads((work / 'forms.json').read_text())['code']['points']:
            have.setdefault(p['source'][1], []).append((p['arm'], p['count']))
        want = {line: list(zip(ARMS, counts)) for line, counts in FORM_COUNTS.items()}
        failures += differences(want, have, tier + ' line')
    # Without a function in the design, counts that go nowhere are an error.
    run(args, work, '--code-coverage=assertion', 'forms.sv', status=2)
    return failures


def data(args, work):
    """What one run saves another one merges, when the design is the same."""
    (work / 'data.sv').write_text(DATA.replace('{VALUE}', '0'))
    (work / 'other.sv').write_text(DATA.replace('{VALUE}', '1').replace('bit [2:0]', 'bit [3:0]'))
    failures = []
    for source, plus, want in (
            ('data.sv', [], ['check 1', 'covered 0', 'save 1 0', 'covered 1 of 3']),
            ('data.sv', ['+merge'], ['check 1', 'merge 1', 'covered 1', 'covered 1 of 3']),
            ('other.sv', ['+merge'], ['check 1', 'merge -1', 'covered 0', 'covered 0 of 4'])):
        out = run(args, work, '--code-coverage=toggle', source, *plus).stdout.splitlines()
        if out != want:
            failures.append(f'{source} {plus}: {out} instead of {want}')
    out = run(args, work, 'data.sv', '+merge').stdout.splitlines()
    if out != ['check 0', 'merge -1', 'covered 0', 'covered 0 of 0']:
        failures.append(f'without coverage: {out}')
    if sorted(f.name for f in work.glob('saved*')) != ['saved.kirimacov']:
        failures.append('a save leaves another file')
    return failures


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--kirimasim', required=True, type=lambda p: str(Path(p).resolve()))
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
    with ThreadPoolExecutor(args.jobs) as pool:
        results = list(pool.map(one, range(args.first, args.first + args.seeds)))
    for failure in (f for result in results for f in result):
        print(failure, file=sys.stderr)
    good = sum(not r for r in results)
    for fixed in (forms, data):
        with tempfile.TemporaryDirectory() as folder:
            failures = fixed(args, Path(folder))
            for failure in failures:
                print(f'{fixed.__name__}: {failure}', file=sys.stderr)
            good -= bool(failures)
    print(f'coverage functions: {good}/{len(results)} designs')
    return good != len(results)


if __name__ == '__main__':
    sys.exit(main())
