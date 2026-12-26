#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the tests of clocks on nets with strengths (IEEE 1800-2023 9.4.2,
16.14, 19.3, 28.8).

  tools/gen_strength_clock_matrix.py           # writes the files
  tools/gen_strength_clock_matrix.py --check   # exit 1 if a file differs

A clocking event can name any net, also one that keeps the strengths of its
drivers. The axes: what makes the net keep them (a file each, with a plain net
as the reference), the edge, and what waits for it. Every statement records the
times at which it acts, so the expected lines are the same for all nets; they
are computed below. The clock changes every 5 ns, and rises first. What an
event does at time 0, where the net goes from x to 0, is left out.
"""

import argparse
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / 'tests/suite/nets'
END = 42
RISES, FALLS = list(range(5, END, 10)), list(range(10, END, 10))
EDGES = {'posedge': RISES, 'negedge': FALLS, 'edge': sorted(RISES + FALLS),
         'change': sorted(RISES + FALLS)}

# The net: declarations of the module, and the names of the clock and the data.
NETS = {
    'plain': ('wire w = c, n = d;', 'w', 'n'),
    'tran': ('wire w, n, w0 = c, n0 = d;\n  tran (w0, w), (n0, n);', 'w', 'n'),
    'rtran': ('wire w, n, w0 = c, n0 = d;\n  rtran (w0, w), (n0, n);', 'w', 'n'),
    'tranif1': ('wire w, n, w0 = c, n0 = d;\n  tranif1 (w0, w, 1\'b1), (n0, n, 1\'b1);', 'w', 'n'),
    'nmos': ("wire w, n;\n  nmos (w, c, 1'b1), (n, d, 1'b1);", 'w', 'n'),
    'trireg': ("trireg w, n;\n  nmos (w, c, 1'b1), (n, d, 1'b1);", 'w', 'n'),
    'weak': ('wire (weak1, weak0) w = c, n = d;\n  initial #END $display("%v %v", w, n);', 'w', 'n'),
    'port_bit': ('wire [1:0] v;\n  drive low(v[0], c), high(v[1], d);', 'v[0]', 'v[1]'),
    'vector': ('wire [1:0] v, v0 = {d, c};\n  tran t[1:0](v0, v);', 'v[0]', 'v[1]'),
    'below': ('joined j(c, d);', 'j.w', 'j.n'),
    'interface': ('bus b();\n  drive low(b.v[0], c), high(b.v[1], d);', 'b.v[0]', 'b.v[1]'),
}
DRIVE = 'module drive(inout wire o, input i);\n  assign o = i;\nendmodule\n'
HEADS = {
    'port_bit': DRIVE,
    'below': 'module joined(input c, d);\n  wire w, n, w0 = c, n0 = d;\n  tran (w0, w), (n0, n);\nendmodule\n',
    'interface': 'interface bus;\n  wire [1:0] v;\nendinterface\n' + DRIVE,
}

# What waits for the event {e} on the data {n}. {at} records the time for this use.
USES = {
    'always': 'always @({e}) {at}',
    'assert': 'assert property (@({e}) 1) {at}',
    'assert_label': '{id}: assert property (@({e}) 0) else {at}',
    'assume': 'assume property (@({e}) 1) {at}',
    'cover_property': 'cover property (@({e}) 1) {at}',
    'cover_sequence': 'cover sequence (@({e}) 1) {at}',
    'delayed': 'cover property (@({e}) now > 1 ##1 {n}) {at}',
    'condition': 'assert property (@({e} iff {n}) 1) {at}',
    'clocking': 'clocking {id} @({e}); endclocking\n  assert property (@({id}) 1) {at}',
    'sequence_event': 'sequence {id}; @({e}) {n}; endsequence\n  always @({id}) {at}',
    'procedural': 'always @({e}) assert property (@({e}) 1) {at}',
    'expect': 'initial forever expect (@({e}) 1) {at}',
    'checker': 'watch {id}({n}, {e}, "{id}");',
}


def lines(first):
    out = []
    for edge, times in EDGES.items():
        for use in USES:
            seen = times[1:] if use == 'delayed' else times
            out.append(f'{edge}_{use}' + ''.join(f' {t}' for t in seen))
        rise = 100 if edge != 'negedge' else 0
        fall = 100 if edge != 'posedge' else 0
        # The value one tick back at END, and two: sampled before the tick.
        out.append(f'{edge}_cover rise {rise} fall {fall}, past {times[-1] - 1} {times[-2] - 1}')
    return ([first] if first else []) + out


def design(kind):
    net, w, n = NETS[kind]
    items, names, covers = [], [], []
    for edge in EDGES:
        e = w if edge == 'change' else f'{edge} {w}'
        for use, text in USES.items():
            name = f'{edge}_{use}'
            names.append(f'"{name}"')
            items.append('  ' + text.format(e=e, n=n, id=name, at=f'note("{name}");'))
        points = ''.join(f"    {name}: coverpoint int'($time) {{ bins at[] = {{{str(times)[1:-1]}}}; }}\n"
                         for name, times in (('rise', RISES), ('fall', FALLS)))
        items.append(f'  covergroup {edge}_times @({e});\n{points}  endgroup\n'
                     f'  {edge}_times {edge}_cover = new;')
        covers.append(
            f'    $display("{edge}_cover rise %0.0f fall %0.0f, past %0d %0d", '
            f'{edge}_cover.rise.get_inst_coverage(),\n             '
            f'{edge}_cover.fall.get_inst_coverage(), $past(now, 1, 1, @({e})), $past(now, 2, 1, @({e})));')
    return net.replace('END', str(END)), items, names, covers


def files():
    for kind in NETS:
        net, items, names, covers = design(kind)
        test = f'strength_clock_{kind}'
        shown = []
        for edge in EDGES:
            shown.append(f'    foreach (uses[i]) if (starts(uses[i], "{edge}_"))\n'
                         '      $display("%s%s", uses[i], seen[uses[i]]);')
        body = '\n'.join(f'{a}\n{b}' for a, b in zip(shown, covers))
        text = f'''/*
:name: {test}
:description: Assertions, sequences and covergroups clocked by a net with strengths
:tags: nets strength assert covergroup
:type: simulation
:lrm: 1800-2023 9.4.2 16.14 19.3 28.8
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:issue: 409
:generator: gen_strength_clock_matrix.py@1
:top_module: top
:expected_stdout: @{test}.expected
*/
// Generated by tools/gen_strength_clock_matrix.py; edit the generator.
`timescale 1ns/1ns
package log;
  string seen[string];
  function automatic void note(string name);
    if ($time > 0) seen[name] = {{seen.exists(name) ? seen[name] : "", $sformatf(" %0d", $time)}};
  endfunction
  function automatic bit starts(string text, string part);
    return text.len() >= part.len() && text.substr(0, part.len() - 1) == part;
  endfunction
endpackage
import log::*;
checker watch(logic data, event tick, string name);
  assert property (@tick 1) note(name);
endchecker
{HEADS.get(kind, '')}module top;
  logic c = 0, d = 1;
  int now = 0;
  string uses[] = '{{{", ".join(names)}}};
  {net}
  always #5 c = ~c;
  // One less than the time at every tick of the clock, before its Active region.
  always #1 now = int'($time);
{chr(10).join(items)}
  initial #{END} begin
{body}
    $finish(0);
  end
endmodule
'''
        first = 'We0 We1' if kind == 'weak' else ''
        yield test + '.sv', text
        yield test + '.expected', '\n'.join(lines(first)) + '\n'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    made = dict(files())
    wrong = [n for n, text in made.items()
             if not (OUT / n).exists() or (OUT / n).read_text() != text]
    if args.check:
        for name in wrong:
            print(f'out of date: tests/suite/nets/{name}')
        return 1 if wrong else 0
    for name in wrong:
        (OUT / name).write_text(made[name])
    print(f'strength clock matrix: {len(made) // 2} tests')
    return 0


if __name__ == '__main__':
    sys.exit(main())
