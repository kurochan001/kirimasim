#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The comments of IEEE 1800-2023 40.4 that describe state machines.

Random modules have a state register that is a variable, a part of one or a
concatenation, with its states in parameters and its next state in the same
declaration, in another one or nowhere. The rows and the counts of
--code-coverage=fsm must be those of a model that knows only what the comments
say. Fixed modules look at comments that say too little or something wrong.
"""

import argparse
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import random
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
from gen_fsm_coverage_matrix import counts

CYCLES = 24


def run(args, work, *more, status=0):
    p = subprocess.run([args.kirimasim, *more], cwd=work, capture_output=True, text=True, timeout=90)
    if p.returncode != status:
        raise AssertionError(f'{more}: exit {p.returncode}: {p.stderr[-900:]}')
    return p


def comment(rng, text):
    """The words of a pragma with other spaces, in either kind of comment."""
    words = text.split()
    if rng.random() < 0.3:
        return '//' + ' ' * rng.randrange(3) + ' '.join(words) + '\n'
    space = rng.choice([' ', '  ', '\n    ', '\t'])
    return '/*' + space * rng.randrange(2) + space.join(words) + space * rng.randrange(2) + '*/'


class Module:
    """One module with one machine, and what its rows must be."""

    def __init__(self, rng, name):
        self.rng, self.name = rng, name
        self.kind = rng.choice(['single'] * 3 + ['part', 'concat'])
        self.width = rng.randint(2, 4)
        self.four = rng.random() < 0.7
        self.type = 'logic' if self.four else 'bit'
        self.enum = rng.choice(['codes', 'e1', r'\odd-name '])
        count = rng.randint(1, min(5, (1 << self.width) - 1))
        self.states = {f'S{i}': v for i, v in enumerate(rng.sample(range(1 << self.width), count))}
        self.next = rng.choice(['same', 'apart', 'none']) if self.kind == 'single' else 'none'
        # The machine: what each state goes to, and the others.
        names = list(self.states)
        self.cases = {n: rng.choice(names) for n in names if rng.random() < 0.8}
        self.default = rng.choice(names)
        # A constant that is no state: written for one state, or an item.
        spare = sorted(set(range(1 << self.width)) - set(self.states.values()))
        self.far = rng.choice(spare)
        self.far_from = rng.choice([None, *names])
        self.far_to = rng.choice([None, *names])
        # A jam gives any value, so that values outside the states and
        # transitions outside the arcs are seen.
        self.jams = [rng.randrange(1 << self.width) if rng.random() < 0.4 else None
                     for _ in range(CYCLES)]

    def parameters(self, rng):
        """Declarations of the states, with values that are none of them."""
        rows = [(n, str(v)) for n, v in self.states.items()]
        value = rng.choice(list(self.states.values()))
        rows.append(('TWICE', str(value)))
        if rng.random() < 0.5:
            rows.append(('WIDE', str((1 << self.width) + rng.randrange(1 << self.width))))
        if (1 << self.width) - 1 in self.states.values():
            rows.append(('NEGATIVE', '-1'))
        rng.shuffle(rows)
        cut = rng.randint(1, len(rows))
        out = []
        for part in (rows[:cut], rows[cut:]):
            if part:
                sized = rng.choice(['', 'int', '[7:0]', 'logic [7:0]'])
                if any(n == 'NEGATIVE' for n, _ in part):
                    sized = 'int'
                pairs = ', '.join(f'{n} = {v}' for n, v in part)
                out.append(f'  {rng.choice(["parameter", "localparam"])} {sized} '
                           f'{comment(rng, "tool enum " + self.enum)} {pairs};')
        out.append(f'  parameter {comment(rng, "tool enum another")} FAR = {self.far};')
        return out

    def text(self):
        rng = self.rng
        w, top = self.width, self.width - 1
        lines = [f'module {self.name}(input bit clk, input bit jam, input bit [{top}:0] value);']
        lines += self.parameters(rng)
        # The signals of another enumeration, with writes of these states.
        lines += [f'  logic [{top}:0] {comment(rng, "tool enum another")} p0, p1;',
                  f'  always @(posedge clk) begin p0 <= p1; p1 <= {rng.choice(list(self.states))}; end']
        if self.kind == 'single':
            named = self.next != 'none' or rng.random() < 0.5
            pragma = 'tool state_vector q'
            if not named or rng.random() < 0.5:
                pragma += ' enum ' + self.enum
            enum = comment(rng, 'tool enum ' + self.enum) if named else ''
            pragma = comment(rng, pragma)
            both = ', n' if self.next == 'same' else ''
            lines.append(f'  {self.type} [{top}:0] {enum} q{both};')
            self.place = (lines[-1], lines[-1].rindex(' q') + 1)
            if self.next == 'apart':
                lines.append(f'  {self.type} [{top}:0] {comment(rng, "tool enum " + self.enum)} n;')
            state = 'q'
        elif self.kind == 'part':
            low = rng.randrange(4)
            size = low + w + rng.randrange(3)
            down = rng.random() < 0.6
            base = rng.randrange(3)
            left, right = (size - 1 + base, base) if down else (base, size - 1 + base)
            at = (lambda bit: right + bit) if down else (lambda bit: right - bit)
            state = f'r[{at(low + w - 1)}:{at(low)}]'
            lines.append(f'  {self.type} [{left}:{right}] r;')
            words = state.replace('[', ' [ ').replace(':', ' : ').replace(']', ' ]')
            pragma = comment(rng, f'tool state_vector {words} the_part enum {self.enum}')
        else:
            cut = rng.randint(1, w - 1)
            lines += [f'  {self.type} [{cut - 1}:0] high;', f'  {self.type} [{w - cut - 1}:0] low;']
            state = '{high, low}'
            pragma = comment(rng, f'tool state_vector {{ high , low }} both enum {self.enum}')
        # A machine that kirimasim finds itself where no pragma stands.
        lines += ['  typedef enum bit {OFF, ON} other_t;', '  other_t other = OFF;',
                  '  always @(posedge clk) case (other) OFF: other <= ON; ON: other <= OFF; endcase']
        to = 'n' if self.next != 'none' else state
        how = '=' if self.next != 'none' else '<='
        body = [f'      {n}: {to} {how} {"FAR" if n == self.far_from else t};'
                for n, t in self.cases.items()]
        if self.far_to:
            body.insert(rng.randint(0, len(body)), f'      FAR: {to} {how} {self.far_to};')
        body.append(f'      default: {to} {how} {self.default};')
        if self.next == 'none':
            lines += ['  always @(posedge clk)', f'    if (jam) {state} <= value;',
                      f'    else case ({state})', *body, '    endcase']
        else:
            lines += ['  always_comb begin', '    n = q;', '    case (q)', *body, '    endcase',
                      '  end', '  always @(posedge clk) if (jam) q <= value; else q <= n;']
        lines.insert(rng.randint(1, len(lines)), '  ' + pragma)
        if self.kind != 'single':
            self.place = (pragma, 0)
        return '\n'.join(lines) + '\nendmodule\n'

    def rows(self):
        """The arms in order with their counts."""
        w = self.width
        states = sorted(set(self.states.values()))
        arcs = set()
        if self.kind == 'single':
            for name, target in self.cases.items():
                if name != self.far_from:
                    arcs.add((self.states[name], self.states[target]))
            others = set(states) - {self.states[n] for n in self.cases}
            arcs |= {(v, self.states[self.default]) for v in others}
        arcs = sorted((a, b) for a, b in arcs if a != b)
        value = None if self.four else 0
        bits = lambda v: 'x' * w if v is None else format(v, f'0{w}b')
        samples = [bits(value)]
        by_value = {v: n for n, v in self.states.items()}
        for jam in self.jams:
            if jam is not None:
                value = jam
            else:
                name = by_value.get(value)
                if value == self.far and self.far_to:
                    value = self.states[self.far_to]
                elif name in self.cases and name == self.far_from:
                    value = self.far
                else:
                    value = self.states[self.cases.get(name, self.default)]
            samples.append(bits(value))
        want = counts([bits(v) for v in states], [(bits(a), bits(b)) for a, b in arcs], samples)
        names = [f'state@{v}' for v in states]
        names += ['state@other'] * (len(states) < 1 << w) + ['state@unknown'] * self.four
        names += [f'arc@{a}-{b}' for a, b in arcs] + ['arc@other']
        return [(n, want[n]) for n in names]


def random_design(args, seed, work):
    rng = random.Random(seed)
    modules = [Module(rng, f'machine{i}') for i in range(rng.randint(1, 3))]
    text = [m.text() for m in modules]
    text.append('module top;\n  bit clk;')
    for i, m in enumerate(modules):
        text.append(f'  bit jam{i}; bit [{m.width - 1}:0] value{i};\n'
                    f'  {m.name} u{i}(clk, jam{i}, value{i});')
    text.append('  initial begin')
    for cycle in range(CYCLES):
        for i, m in enumerate(modules):
            jam = m.jams[cycle]
            text.append(f'    jam{i} = {int(jam is not None)}; value{i} = {jam or 0};')
        text.append('    #1 clk = 1; #1 clk = 0;')
    text.append('  end\nendmodule\n')
    text = '\n'.join(text)
    (work / 'design.sv').write_text(text)
    failures = []
    tiers = ['--tier=vm', '--tier=native'] if seed % 8 == 0 else ['--tier=vm']
    for tier in tiers:
        p = run(args, work, tier, '--code-coverage=fsm', '--coverage=out.json', '--top=top',
                'design.sv')
        if 'pragma' in p.stderr:
            failures.append('a warning about a good comment: ' + p.stderr[:300])
        points = json.loads((work / 'out.json').read_text())['code']['points']
        for i, m in enumerate(modules):
            have = [(r['arm'], r['count']) for r in points if r['instance'] == f'top.u{i}']
            if have != m.rows():
                failures.append(f'{tier} u{i} ({m.kind}, next {m.next}): {have}\n'
                                f'  instead of {m.rows()}')
            declaration, offset = m.place
            at = text.index(declaration, text.index(f'module {m.name}(')) + offset
            place = [0, text.count('\n', 0, at) + 1, at - text.rfind('\n', 0, at)]
            if any(r['source'] != place for r in points if r['instance'] == f'top.u{i}'):
                failures.append(f'{tier} u{i} ({m.kind}): the rows are not at {place}')
    return failures


STATES = '  parameter /* tool enum e */ A = 0, B = 2;\n'
WALK = '  initial begin #1 q = 2; #1 q = 0; #1 q = 1; end\n'
VISITS = [('state@0', 1), ('state@2', 1), ('state@other', 1), ('state@unknown', 1),
          ('arc@0-2', 0), ('arc@2-0', 1), ('arc@other', 0)]
FOUND = [('state@0', 1), ('state@1', 1), ('arc@0-1', 1), ('arc@1-0', 0), ('arc@other', 0)]
OWN = '''  typedef enum bit {OFF, ON} own_t; own_t own; bit clk; initial #4 clk = 1;
  always @(posedge clk) if (own == OFF) own <= ON; else own <= OFF;
'''
# What stands in the module, the rows, and a part of each warning in order.
FIXED = {
    'a declared name': (STATES + '  logic [1:0] /* tool enum e */ q; /* tool state_vector q */\n'
                        + WALK, VISITS, []),
    'an escaped register': (STATES + '  logic [1:0] \\st+ate ; // tool state_vector \\st+ate enum e\n'
                            + WALK.replace('q', '\\st+ate '), VISITS, []),
    'the first of two names': (STATES + '  logic [1:0] q; /* tool state_vector q enum e */\n'
                               '  /* tool state_vector q enum another */\n' + WALK, VISITS, []),
    'a type of its own': (STATES + '  typedef logic [1:0] two_t; two_t q;\n'
                          '  // tool state_vector q enum e\n' + WALK, VISITS, []),
    'other tools and words': (STATES + OWN + '  // synopsys state_vector own\n'
                              '  // tools state_vector own enum e\n  // tool state_vectors own\n'
                              '  // the tool state_vector own enum e\n', FOUND, []),
    'a comment in a block': (STATES + '  logic [1:0] q;\n  initial begin : walk\n'
                             '    // tool state_vector q enum e\n    #1 q = 2; #1 q = 0; #1 q = 1;\n'
                             '  end\n', VISITS, []),
    'a comment at the end': (STATES + '  logic [1:0] q;\n' + WALK
                             + '  // tool state_vector q enum e\n', VISITS, []),
    'a comment before a directive': (STATES + '  // tool state_vector q enum e\n`ifdef NEVER\n'
                                     '  // tool state_vector no enum e\n`endif\n  logic [1:0] q;\n'
                                     + WALK, VISITS, []),
    'the states of another module': ('  logic [1:0] q; // tool state_vector q enum far\n' + WALK,
                                     ['no-state'], []),
    'a nested module': (OWN + '  module inner; logic [1:0] q; // tool state_vector q enum e\n'
                        + STATES + WALK + '  endmodule\n  inner i();\n', FOUND + VISITS, []),
    'no name': (STATES + '  logic [1:0] q; // tool state_vector q\n' + WALK, ['no-state'],
                ['has no enumeration name']),
    'no variable': (STATES + '  logic [1:0] q; // tool state_vector p enum e\n' + WALK, [],
                    ["names no variable 'p'"]),
    'a net': (STATES + '  wire [1:0] q = 0; // tool state_vector q enum e\n', [],
              ["names no variable 'q'"]),
    'a driven variable': (STATES + '  logic [1:0] q, r; assign q = r; // tool state_vector q enum e\n',
                          [('state@0', 0), ('state@2', 0), ('state@other', 0), ('state@unknown', 1),
                           ('arc@other', 0)], []),
    'an array': (STATES + '  logic [1:0] q [2]; // tool state_vector q enum e\n', ['array'], []),
    'bits that are not there': (STATES + '  logic [3:0] q; // tool state_vector q[4:3] p enum e\n'
                                + WALK, [], ["selects bits that 'q' does not have"]),
    'bits the other way': (STATES + '  logic [3:0] q; // tool state_vector q[1:2] p enum e\n'
                           + WALK, [], ["selects bits that 'q' does not have"]),
    'elements of a packed array': (STATES + '  logic [2:0][1:0] q;\n'
                                   '  // tool state_vector q[1:1] p enum e\n'
                                   '  initial begin #1 q[1] = 2; #1 q[1] = 0; #1 q[1] = 1; end\n',
                                   [r for r in VISITS if r[0] not in ('arc@0-2', 'arc@2-0')][:-1]
                                   + [('arc@other', 1)], []),
    'wrong forms': (STATES + OWN + ''.join(
        f'  // tool state_vector {t}\n' for t in (
            '', 'own enum', 'own own', 'own[0:0]', 'own[0:0] p', 'own[0] p enum e', '{own} enum e',
            '{own', '{own,} p enum e', '3 enum e', 'own enum e more')),
        FOUND, ['is no state_vector pragma'] * 11),
}


def fixed_design(args, name, work):
    text, want, warnings = FIXED[name]
    (work / 'design.sv').write_text(
        'module far; parameter /* tool enum far */ A = 0; endmodule\n'
        f'module top;\n{text}endmodule\n')
    p = run(args, work, '--code-coverage=fsm', '--coverage=out.json', '--top=top', 'design.sv')
    code = json.loads((work / 'out.json').read_text())['code']
    points = code['points']
    have = [(r['arm'], r['count']) for r in points] + [r['reason'] for r in code['unmeasured']]
    failures = [] if have == want else [f'{have}\n  instead of {want}']
    told = [line for line in p.stderr.splitlines() if 'pragma' in line and 'warning' in line]
    if len(told) != len(warnings) or any(w not in t for w, t in zip(warnings, told)):
        failures.append(f'warnings {told}\n  instead of {warnings}')
    return failures


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--kirimasim', required=True, type=lambda p: str(Path(p).resolve()))
    parser.add_argument('--seeds', type=int, default=64)
    parser.add_argument('--first', type=int, default=0)
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--keep', type=Path, help='where to leave the designs that fail')
    args = parser.parse_args()
    cases = [(f'seed {seed}', random_design, seed)
             for seed in range(args.first, args.first + args.seeds)]
    cases += [(name, fixed_design, name) for name in FIXED]

    def one(case):
        label, function, value = case
        with tempfile.TemporaryDirectory() as folder:
            work = Path(folder)
            try:
                failures = function(args, value, work)
            except AssertionError as error:
                failures = [str(error)]
            if failures and args.keep:
                args.keep.mkdir(parents=True, exist_ok=True)
                (args.keep / f'{label.replace(" ", "_")}.sv').write_text(
                    (work / 'design.sv').read_text())
            return [f'{label}: {f}' for f in failures]
    with ThreadPoolExecutor(args.jobs) as pool:
        results = list(pool.map(one, cases))
    for failure in (f for result in results for f in result):
        print(failure, file=sys.stderr)
    good = sum(not r for r in results)
    print(f'state machine pragmas: {good}/{len(results)} designs')
    return good != len(results)


if __name__ == '__main__':
    sys.exit(main())
