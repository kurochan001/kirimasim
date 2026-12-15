#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Matches of a sequence counted with multiplicity (IEEE 1800-2023 16.9.5,
16.9.7, 16.9.8 and 16.14.3; UNSPECIFIED_BEHAVIOR L18; #190).

The pass statement of `cover sequence` runs once for each match of each
attempt, and two matches that end on the same tick are two: the pairs of
operand matches of `and` and `intersect`, the matches of both operands of
`or`, every earliest match of `first_match`, and the ways a concatenation or
a repetition joins its operands. Each cell is one sequence form x one way
of writing the cover: in the module, through a named sequence, through a
named sequence with a local variable (so that the matches carry contexts),
and in an interface instance. All run on one trace of ten clock events. The
expected times come from sva_oracle.match_counts, which counts the matches
on the trace by recursion over the operators, written apart from the
engine; no other simulator's output is used. Each form has an attempt with
more than one match at one tick, checked here.
"""
import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import sva_oracle  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / 'tests/suite/proc'
PREFIX = 'sequence_match_multiplicity_'
# a, b, c at the clock events 0 to 9 (at times 5, 15, ..., 95).
TRACE = ['100', '110', '111', '011', '111', '110', '011', '111', '001', '000']
# name: (SystemVerilog, oracle program over predicates a=0, b=1, c=2).
FORMS = {
    'issue_and': ('(a ##[1:2] b) and (a ##2 c)',
                  '(and (delay 1 2 (b 0) (b 1)) (delay 2 2 (b 0) (b 2)))'),
    'issue_or': ('(a ##[1:2] b) or (a ##2 c)',
                 '(or (delay 1 2 (b 0) (b 1)) (delay 2 2 (b 0) (b 2)))'),
    'issue_first_match': ('first_match((a ##2 b) or (a ##2 c))',
                          '(first (or (delay 2 2 (b 0) (b 1)) (delay 2 2 (b 0) (b 2))))'),
    'or_same': ('(a ##1 b) or (a ##1 b)', '(or (delay 1 1 (b 0) (b 1)) (delay 1 1 (b 0) (b 1)))'),
    'delay_chain': ('a ##[1:2] b ##[1:2] c', '(delay 1 2 (delay 1 2 (b 0) (b 1)) (b 2))'),
    'repetition_split': ('a[*1:2] ##1 b[*1:2]', '(delay 1 1 (rep 1 2 (b 0)) (rep 1 2 (b 1)))'),
    'repetition_of_range': ('(b ##[0:1] c)[*2]', '(rep 2 2 (delay 0 1 (b 1) (b 2)))'),
    'fusion': ('(a ##[0:1] b) ##0 (b ##[0:1] c)',
               '(delay 0 0 (delay 0 1 (b 0) (b 1)) (delay 0 1 (b 1) (b 2)))'),
    'intersect': ('(a[*1:2] ##1 b[*1:2]) intersect (1[*3])',
                  '(isect (delay 1 1 (rep 1 2 (b 0)) (rep 1 2 (b 1))) (rep 3 3 true))'),
    'within': ('b within (a ##[1:3] c)', '(within (b 1) (delay 1 3 (b 0) (b 2)))'),
    'throughout': ('b throughout ((b ##[1:2] c) or (b ##2 c))',
                   '(thru 1 (or (delay 1 2 (b 1) (b 2)) (delay 2 2 (b 1) (b 2))))'),
    'first_match_or': ('first_match((a ##[1:2] b) or (a ##1 b[*1:2]))',
                       '(first (or (delay 1 2 (b 0) (b 1)) (delay 1 1 (b 0) (rep 1 2 (b 1)))))'),
    # An empty match of the right operand ends with the left one (16.9.2.1).
    'empty_tail': ('((a ##1 b) or (a ##[1:2] b)) ##1 c[*0:1]',
                   '(delay 1 1 (or (delay 1 1 (b 0) (b 1)) (delay 1 2 (b 0) (b 1)))'
                   ' (rep 0 1 (b 2)))'),
    'and_same_end': ('(a ##1 b[*1:2]) and (a ##[1:2] b)',
                     '(and (delay 1 1 (b 0) (rep 1 2 (b 1))) (delay 1 2 (b 0) (b 1)))'),
}
WAYS = ('module', 'named', 'local', 'interface')


def trace_rows():
    return [[c == '1' for c in row] for row in TRACE]


def expected_times(program):
    counts = sva_oracle.match_counts(program, trace_rows())
    times = sorted(5 + 10 * end for (_, end), n in counts.items() for _ in range(n))
    return times, max(counts.values(), default=0)


def design(form, way):
    sv = FORMS[form][0]
    rows = ', '.join(f"3'b{row}" for row in TRACE)
    stimulus = f'''  initial begin
    automatic bit [2:0] trace [{len(TRACE)}] = '{{{rows}}};
    foreach (trace[i]) begin
      {{a, b, c}} = trace[i];
      #10;
    end
  end
'''
    if way == 'interface':
        return f'''interface probe(input bit clk, input logic a, b, c);
  int got[$];
  cover sequence (@(posedge clk) {sv}) got.push_back($time);
endinterface

module top;
  bit clk;
  logic a = 0, b = 0, c = 0;
  always #5 clk = ~clk;
  probe p(clk, a, b, c);
{stimulus}  initial begin
    #{10 * len(TRACE) + 1} $display("got %p", p.got);
    $finish;
  end
endmodule
'''
    if way == 'module':
        decl, target = '', sv
    elif way == 'named':
        decl, target = f'  sequence s;\n    {sv};\n  endsequence\n', 's'
    else:
        decl = (f"  sequence s;\n    int v;\n    (1'b1, v = 7) ##0 ({sv});\n"
                '  endsequence\n')
        target = 's'
    return f'''module top;
  bit clk;
  logic a = 0, b = 0, c = 0;
  int got[$];
  always #5 clk = ~clk;
{decl}  cover sequence (@(posedge clk) {target}) got.push_back($time);
{stimulus}  initial begin
    #{10 * len(TRACE) + 1} $display("got %p", got);
    $finish;
  end
endmodule
'''


def cells():
    for form, (_, program) in FORMS.items():
        times, most = expected_times(program)
        assert most > 1, f'{form} has no tick with more than one match'
        line = 'got \'{' + ', '.join(map(str, times)) + '}\n'
        for way in WAYS:
            yield f'{PREFIX}{form}_{way}', design(form, way), line


def source(name, text):
    return f'''/*
:name: {name}
:description: cover sequence runs its pass statement once for each match, also for matches that end on one tick
:tags: assertion sequence cover
:type: simulation
:lrm: 1800-2023 16.9.5 16.9.7 16.9.8 16.14.3
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:issue: 190
:generator: gen_sequence_match_multiplicity_matrix.py@1
:top_module: top
:expected_stdout: @{name}.expected
:timeout: 15
*/
// Generated by tools/gen_sequence_match_multiplicity_matrix.py; edit the generator.
`timescale 1ns/1ns
{text}'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    failed = False
    count = 0
    wanted = set()
    for name, text, line in cells():
        count += 1
        for path, content in ((OUT / f'{name}.sv', source(name, text)),
                              (OUT / f'{name}.expected', line)):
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
    print(f'sequence match multiplicity: {count} designs')
    return int(failed)


if __name__ == '__main__':
    raise SystemExit(main())
