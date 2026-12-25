#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Gates, strengths and delays on elements of arrays of nets, and on members of
structure nets (IEEE 1800-2023 28.4, 28.6, 28.10, 28.11, 28.12, 6.6.1 to 6.6.5,
6.7.1, 28.16; SIR_SPEC.md 3.5).

Each element, or member, is a net of its own. So a design gives every one of
them the drivers of a single net beside it, made from a fixed seed, and
compares the two in value and strength (`%v`), or in
value alone, after every change of the inputs. What single nets do is tested against the
reference implementation elsewhere.

axes: kind of net x kinds of driver x strengths x delays of the drivers and of
the nets x shape of the array, or a structure x way that the drivers name the element"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import random
import subprocess
import sys
import tempfile
from pathlib import Path

KINDS = ('wire', 'tri', 'wand', 'triand', 'wor', 'trior', 'tri0', 'tri1', 'trireg (small)',
         'trireg')
ONES = ('supply1', 'strong1', 'pull1', 'weak1', 'highz1')
ZEROS = ('supply0', 'strong0', 'pull0', 'weak0', 'highz0')
SHAPES = ('[3]', '[2:0]', '[1:2][2]', '[-1:1]', 'net_t', 'net_t [2]')
MEMBERS = ('.a', '.b[1]', '.b[0]', '.s.c')   # Of net_t.


def indices(shape):
    """The indices of the elements, from the left bound."""
    names = ['']
    dimensions = shape.removeprefix('net_t').strip()
    for part in dimensions[1:-1].split('][') if dimensions else []:
        if ':' in part:
            left, right = (int(n) for n in part.split(':'))
        else:
            left, right = 0, int(part) - 1
        step = 1 if left <= right else -1
        names = [n + f'[{k}]' for n in names for k in range(left, right + step, step)]
    if shape.startswith('net_t'):
        names = [n + member for n in names for member in MEMBERS]
    return names


def driver(rng, target, name, late):
    """One driver of a net, as a declaration, and its inputs."""
    # Drivers do not meet through a port on a net with a delay yet.
    form = rng.choice(['bufif1', 'bufif0', 'notif1', 'notif0', 'bufif1', 'notif0', 'assign', 'and',
                       'nor', 'buf', 'pull', 'nmos', 'nmos' if late else 'child'])
    one, zero = rng.choice(ONES), rng.choice(ZEROS)
    if one == 'highz1' and zero == 'highz0':
        zero = 'strong0'
    strength = f'({one}, {zero})' if rng.random() < 0.7 else ''
    a, b = rng.randrange(6), rng.randrange(6)
    delay = rng.choice(['', '', f'#{rng.randrange(1, 4)}', '#(1, 2)', '#(2, 1, 3)'])
    if form == 'assign':
        return f'assign {strength} {delay} {target} = i[{a}] ^ i[{b}];'
    if form in ('and', 'nor'):
        delay = delay if delay.count(',') < 2 else '#2'
        return f'{form} {strength} {delay} {name}({target}, i[{a}], i[{b}]);'
    if form == 'buf':
        delay = delay if delay.count(',') < 2 else '#2'
        return f'buf {strength} {delay} {name}({target}, i[{a}]);'
    if form == 'pull':
        level = rng.choice(['up', 'down'])
        chosen = rng.choice(ONES[:4] if level == 'up' else ZEROS[:4])
        return f'pull{level} ({chosen}) {name}({target});'
    if form == 'nmos':
        return f'nmos {delay} {name}({target}, i[{a}], i[{b}]);'
    if form == 'child':
        return f'leaf {name}({target}, i[{a}], i[{b}]);'
    return f'{form} {strength} {delay} {name}({target}, i[{a}], i[{b}]);'


def design(kind, seed, steps):
    rng = random.Random(f'{kind}/{seed}')
    shape = rng.choice(SHAPES)
    names = indices(shape)
    # The nets have a delay of their own in half of the designs (28.16).
    late = rng.choice(['#3 ', '#(1, 2) ', '#(2, 1, 4) ', '#(1, 3, 2) ']) if seed % 2 else ''
    if late and 'trireg' in kind:
        late = rng.choice([late, '#(0, 0, 3) ', '#(1, 2, 2) '])  # The third is a decay (28.16.2).
    lines = []
    for k, index in enumerate(names):
        state = rng.getstate()
        for n in range(rng.randrange(1, 5)):
            lines.append(driver(rng, f'array{index}', f'a{k}_{n}', late))
        after = rng.getstate()
        # The same choices for the net that stands alone.
        rng.setstate(state)
        for n in range(rng.randrange(1, 5)):
            lines.append(driver(rng, f'alone{k}', f's{k}_{n}', late))
        assert rng.getstate() == after
    singles = ', '.join(f'alone{k}' for k in range(len(names)))
    # A design that asks for no strength resolves values only (4.9.6).
    def shown(net):
        return f'$sformatf("%b", {net})' if seed % 3 == 2 else f'$sformatf("%b %v", {net}, {net})'
    checks = '\n'.join(
        f'    if ({shown(f"array{index}")} != {shown(f"alone{k}")}) begin errors++; '
        f'$display("%0t {index} %s, alone %s", $time, {shown(f"array{index}")}, '
        f'{shown(f"alone{k}")}); end\n    if (array{index} !== \'z) driven++;'
        for k, index in enumerate(names))
    values = ''.join(rng.choice('01xz01') for _ in range(steps * 6))
    # The checks lie between the times at which a delayed driver can change.
    changes = '\n'.join(f"    i = 6'b{values[6 * k:6 * k + 6]}; #{rng.randrange(6)}.5 check(); #0.5;"
                        for k in range(steps))
    # A gate gives x before its first output when it is the only driver, else
    # nothing (delayed-gate-side-proposal.md, item 3). A gate behind a port is
    # the only driver of the net that the port joins to an element, so the two
    # differ until every delay has passed once.
    if any(line.startswith('leaf') for line in lines):
        changes = '    #4;\n' + changes
    declared = f'net_t {late}array {shape[5:]}' if shape[0] == 'n' else f'{late}array {shape}'
    newline = '\n  '
    return f'''`timescale 1ns/100ps
module leaf(output wire o, input wire d, input wire e);
  bufif1 (pull1, strong0) g(o, d, e);
endmodule
module top;
  typedef struct {{ logic a; logic b [1:0]; struct {{ logic c; }} s; }} net_t;
  {kind} {declared};
  {kind} {late}{singles};
  logic [5:0] i;
  int errors, driven;
  {newline.join(lines)}
  task check();
{checks}
  endtask
  initial begin
{changes}
    $display("%0d differences", errors);
    if (driven == 0) $display("nothing was driven");
  end
endmodule
'''


# A gate that is alone on its element gives x, as on a net of its own, until
# its first output, and one of several gives nothing
# (docs/notes/delayed-gate-side-proposal.md, item 3).
START = '''`timescale 1ns/1ns
module top;
  wire net[3]; wire alone, shared; logic on = 1;
  bufif1 #(4) a(net[0], 1'b1, on), b(net[1], 1'b1, on), c(net[1], 1'b0, on);
  bufif1 #(4) d(alone, 1'b1, on), e(shared, 1'b1, on), f(shared, 1'b0, on);
  initial begin
    #1 $display("FORMAT", SHOWN); #4 $display("FORMAT", SHOWN);
  end
endmodule
'''
NETS = ('net[0]', 'net[1]', 'net[2]', 'alone', 'shared')
STARTS = {'%b': 'x z z x z\n1 x z 1 x\n', '%v': 'StX HiZ HiZ StX HiZ\nSt1 StX HiZ St1 StX\n'}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', required=True)
    parser.add_argument('--seeds', type=int, default=6)
    parser.add_argument('--first', type=int, default=0)
    parser.add_argument('--steps', type=int, default=60)
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--keep', type=Path)
    args = parser.parse_args()
    failures = []

    def start(form):
        path = work / f'start_{form[1]}.sv'
        path.write_text(START.replace('FORMAT', ' '.join([form] * len(NETS)))
                        .replace('SHOWN', ', '.join(NETS)))
        problems = []
        for tier in ('vm', 'native'):
            made = subprocess.run([args.kirimasim, f'--tier={tier}', path.name], cwd=work,
                                  capture_output=True, text=True, timeout=600)
            if made.returncode != 0 or made.stdout != STARTS[form]:
                problems.append(f'{path.name} {tier}: exit {made.returncode}\n{made.stdout[:500]}'
                                f'{made.stderr[:600]}')
        return problems

    def one(task):
        kind, seed = task
        path = work / f'{kind}_{seed}.sv'
        path.write_text(design(kind, seed, args.steps))
        problems = []
        for tier in ('vm', 'native'):
            made = subprocess.run([args.kirimasim, f'--tier={tier}', path.name], cwd=work,
                                  capture_output=True, text=True, timeout=600)
            if made.returncode != 0 or made.stdout != '0 differences\n':
                problems.append(f'{path.name} {tier}: exit {made.returncode}\n{made.stdout[:500]}'
                                f'{made.stderr[:600]}')
        return problems

    with tempfile.TemporaryDirectory() as scratch:
        work = args.keep or Path(scratch)
        work.mkdir(parents=True, exist_ok=True)
        tasks = [(k, s) for s in range(args.first, args.first + args.seeds) for k in KINDS]
        with ThreadPoolExecutor(args.jobs) as pool:
            for problems in [*pool.map(one, tasks), *pool.map(start, STARTS)]:
                failures += problems
    for failure in failures[:12]:
        print(failure)
    print(f'{len(tasks) + len(STARTS)} designs, {len(failures)} failures')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
