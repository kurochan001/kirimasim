#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The PLA modeling tasks: $async$and$array and its like (IEEE 1800-2023 20.16).

Each design drives the input terms and changes the personality at random, and
a model written here from the clause and SYSTEM_TASKS.md 18 gives the output
terms. The axes: the sixteen tasks, the width of the input terms, how the
three arguments are written, the place of the call and the values, with and
without x and z.
"""
import argparse
import random
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

LOGICS = ('and', 'or', 'nand', 'nor')
FORMATS = ('array', 'plane')


def term(logic, form, word, inputs):
    """One output term from the characters of a word and of the inputs."""
    taken = []
    for personality, value in zip(word, inputs):
        value = value if value in '01' else 'x'
        opposite = {'0': '1', '1': '0', 'x': 'x'}[value]
        neutral = '1' if logic in ('and', 'nand') else '0'
        if form == 'plane':
            taken += {'0': [opposite], '1': [value], 'x': ['x'], 'z': []}[personality]
        elif personality == '1':
            taken.append(value)
        elif personality != '0' and value != neutral:
            taken.append('x')
    if logic in ('and', 'nand'):
        out = '0' if '0' in taken else 'x' if 'x' in taken else '1'
    else:
        out = '1' if '1' in taken else 'x' if 'x' in taken else '0'
    return {'0': '1', '1': '0', 'x': 'x'}[out] if logic.startswith('n') else out


# How the input terms are written: the declarations, the expression, and the
# statement that gives them a value.
INPUTS = {
    'vector': ('logic [1:{n}] in;', 'in', 'in = {v};'),
    'net': ('logic [1:{n}] drv; wire [1:{n}] in; assign in = drv;', 'in', 'drv = {v};'),
    'terms': ('logic [1:{n}] drv; wire [1:{n}] w; assign w = drv; logic last;',
              '{{w[1:{n} - 1], last}}', 'begin drv = {v}; last = drv[{n}]; end'),
    'member': ('struct {{ int k; logic [1:{n}] in; }} s;', 's.in', 's.in = {v};'),
}
# How the output terms are written, and what shows them.
OUTPUTS = {
    'vector': ('logic [1:{m}] {o};', '{o}', '{o}'),
    'concatenation': ('logic {o}_1; logic [2:{m}] {o}_2;', '{{{o}_1, {o}_2}}', '{{{o}_1, {o}_2}}'),
    'array': ('logic [1:{m}] {o}[2];', '{o}[1]', '{o}[1]'),
}
PLACES = ('initial', 'task', 'class', 'instance', 'twice')


def design(seed, width, words, inputs, outputs, place, unknown):
    draw = random.Random(seed)
    declare, expression, put = INPUTS[inputs]
    declare_out, target, shown = OUTPUTS[outputs]
    tasks = [(kind, logic, form) for kind in ('async', 'sync') for logic in LOGICS
             for form in FORMATS]
    text = [f'  logic [1:{width}] mem[1:{words}], plane[0:{words - 1}];',
            '  ' + declare.format(n=width)]
    calls = {'async': [], 'sync': []}
    shows = []
    for kind, logic, form in tasks:
        name = f'o_{kind}_{logic}_{form}'
        text.append('  ' + declare_out.format(m=words, o=name))
        calls[kind].append(f'${kind}${logic}${form}({"mem" if form == "array" else "plane"}, '
                           f'{expression.format(n=width)}, {target.format(o=name)});')
        shows.append(shown.format(o=name))
    values = '01xz' if unknown else '01'

    def pick(count, chars):
        return ''.join(draw.choice(chars) for _ in range(count))

    memory = {'array': ['x' * width] * words, 'plane': ['x' * width] * words}
    state = {'in': 'x' * width}
    result = {}

    def evaluate(kind):
        for logic in LOGICS:
            for form in FORMATS:
                result[kind, logic, form] = ''.join(term(logic, form, word, state['in'])
                                                    for word in memory[form])

    lines, steps = [], []

    def show():
        steps.append('$display("' + ' '.join(['%b'] * len(shows)) + '", ' + ', '.join(shows) + ');')
        lines.append(' '.join(result[t] for t in tasks))

    def change():
        pickable = draw.random()
        if pickable < 0.6:
            state['in'] = pick(width, values if draw.random() < 0.5 else '01')
            steps.append(put.format(n=width, v=f"{width}'b{state['in']}"))
        else:
            form = draw.choice(FORMATS)
            at = draw.randrange(words)
            word = pick(width, values if form == 'array' else '01z' if not unknown else '01zzx')
            memory[form] = memory[form][:at] + [word] + memory[form][at + 1:]
            name = f'mem[{at + 1}]' if form == 'array' else f'plane[{at}]'
            steps.append(f"{name} = {width}'b{word};")

    # Half of the personality is there before the first call.
    for _ in range(words * 3):
        change()
    steps.append('#1 all_async(); all_sync();')
    evaluate('async')
    evaluate('sync')
    show()
    for _ in range(14):
        for _ in range(draw.randint(1, 3)):
            change()
        steps.append('#1;')
        evaluate('async')
        if draw.random() < 0.4:
            steps.append('all_sync();')
            evaluate('sync')
        if place == 'twice' and draw.random() < 0.3:
            steps.append('all_async();')
        show()
    word = 'task automatic' if place == 'task' else 'task'
    for kind, rows in calls.items():
        text.append(f'  {word} all_{kind}();\n    ' + '\n    '.join(rows) + '\n  endtask')
    if place == 'class':
        text.append('  class c; task run(); all_async(); endtask endclass')
        steps = [s.replace('all_async();', 'begin c o; o = new; o.run(); end') for s in steps]
    body = '\n    '.join(steps)
    if place == 'instance':
        # Two instances of the module, one of which never calls the tasks.
        text += [f'  parameter bit RUN = 1;\n  initial if (RUN) begin\n    {body}\n  end']
        source = ('module pla;\n' + '\n'.join(text) +
                  '\nendmodule\nmodule top;\n  pla #(.RUN(0)) idle(); pla used();\nendmodule\n')
    else:
        source = 'module top;\n' + '\n'.join(text) + f'\n  initial begin\n    {body}\n  end\nendmodule\n'
    return source, lines


FIXED = {
    # The output follows in the time slot of the change, not at the call of
    # another statement, and a synchronous array holds its value.
    'timing': ('''
module top;
  logic [0:1] p[0:1] = '{2'b10, 2'b11};
  logic [0:1] in = 2'b10; logic a, b, c, d; string log = "";
  always @(a, b) if ($time > 0) log = {log, $sformatf(" %0d:%b%b", $time, a, b)};
  initial begin
    {a, b} = 2'b01;
    #1 in = 2'b11;
    #1 in = 2'b10;
    if ({a, b} !== 2'b01) $display("before the call: %b", {a, b});
    $async$and$array(p, in, {a, b});
    $sync$and$array(p, in, {c, d});
    if ({a, b, c, d} !== 4'b1010) $display("at the call: %b", {a, b, c, d});
    #5 in = 2'b11;
    #5 p[0] = 2'b00;
    #5 in = 2'b01;
    #1 $display("%s, %b%b", log, c, d);
  end
endmodule
''', [' 2:10 7:11 17:10, 10']),
    # The worst case of an input term (20.16.4) hides behind a term that decides.
    'worst_case': ('''
module top;
  logic [1:2] p[1:3] = '{2'bx1, 2'b1x, 2'bxz};
  logic [1:2] in; logic [1:3] a, o;
  initial for (int i = 0; i < 4; i++) begin
    in = i;
    $sync$and$plane(p, in, a); $sync$or$plane(p, in, o);
    $display("%b %b %b", in, a, o);
  end
endmodule
''', ['00 00x xxx', '01 x0x 1xx', '10 0xx x1x', '11 xxx 11x']),
}
# What 20.16.3 does not allow, and what is not there yet.
REPORTED = {
    'depth': ('logic [1:3] m[1:2]; logic [1:3] i; logic [1:3] o; initial $sync$and$array(m, i, o);',
              'has 2 words of 3 bits for 3 input and 3 output terms'),
    'width': ('logic [1:2] m[1:2]; logic [1:3] i; logic [1:2] o; initial $sync$and$array(m, i, o);',
              'has 2 words of 2 bits for 3 input and 2 output terms'),
    'order': ('logic [1:2] m[2:1]; logic [1:2] i; logic [1:2] o; initial $sync$and$array(m, i, o);',
              'must be declared with ascending ranges'),
    'automatic': ('logic [1:2] m[1:2]; logic [1:2] o; '
                  'task automatic t(input logic [1:2] i); $async$and$array(m, i, o); endtask '
                  'initial t(1);', 'of an automatic variable'),
    'dynamic': ('logic [1:2] m[]; logic [1:2] i; logic [1:2] o; initial $sync$and$array(m, i, o);',
                'in this kind of array'),
}


def run(program, path, tier):
    done = subprocess.run([program, f'--tier={tier}', str(path)], capture_output=True, text=True,
                          timeout=300, check=False)
    return done.returncode, done.stdout, done.stderr


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--kirimasim', required=True)
    parser.add_argument('--jobs', type=int, default=4)
    args = parser.parse_args()
    designs = {f'fixed-{name}': row for name, row in FIXED.items()}
    shapes = [(1, 2), (3, 2), (7, 5), (64, 2), (65, 3), (130, 2)]
    for i, (width, words) in enumerate(shapes):
        for j, inputs in enumerate(INPUTS):
            if inputs == 'terms' and width == 1:
                continue
            for k, place in enumerate(PLACES):
                if (i + j + k) % 2 and width > 7:
                    continue
                outputs = list(OUTPUTS)[(i + j + k) % len(OUTPUTS)]
                name = f'{width}x{words}-{inputs}-{outputs}-{place}'
                designs[name] = design(name, width, words, inputs, outputs, place, (j + k) % 2)
    failures = 0
    with tempfile.TemporaryDirectory() as scratch, ThreadPoolExecutor(args.jobs) as pool:
        waiting = []
        for name, (text, expected) in designs.items():
            path = Path(scratch) / f'{name}.sv'
            path.write_text(text)
            for tier in ('vm', 'native') if name.startswith(('fixed', '7x5')) else ('vm',):
                waiting.append((name, tier, expected, pool.submit(run, args.kirimasim, path, tier)))
        for name, tier, expected, job in waiting:
            code, out, error = job.result()
            got = out.split('\n')[:-1]
            if code != 0 or got != expected:
                failures += 1
                at = next((i for i, pair in enumerate(zip(got, expected)) if pair[0] != pair[1]),
                          min(len(got), len(expected)))
                print(f'{name} {tier}: exit {code}, line {at + 1}: {got[at:at + 1]} for '
                      f'{expected[at:at + 1]}\n{error[:300]}')
        for name, (body, message) in REPORTED.items():
            path = Path(scratch) / f'reported-{name}.sv'
            path.write_text(f'module top; {body} endmodule\n')
            code, out, error = run(args.kirimasim, path, 'vm')
            if code != 2 or out or message not in error:
                failures += 1
                print(f'reported-{name}: exit {code}, {error[:300]}')
    print(f'{len(designs)} designs and {len(REPORTED)} reports, {failures} failures')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
