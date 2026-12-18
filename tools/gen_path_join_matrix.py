#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Matrices of module path destinations joined to other nets (P6 M8 step 1).

Approved 2026-12-06: docs/notes/p6-acceptance-proposal.md section 3,
UNSPECIFIED_BEHAVIOR.md O12. A cell's drivers of a path destination are one
driver of the destination's net, delayed by the path as in M1; when that net
is joined to other nets, the network resolves the delayed driver with the
others. The joins are every connection that kirimasim lowers to an edge of a
strength network, and a MOS switch that reads the destination:

- select: the output port connected to a bit-select, which is not collapsed
  (23.3.3.7) and becomes an identity edge;
- part: a two-bit output port connected to a part-select, with one path to
  both bits (`*>`);
- inout: an inout port connected to a bit-select;
- alias: the port's net aliased to another net (10.11);
- tran: a bidirectional switch (28.8);
- rtran: a resistive one, which reduces the strength that crosses it
  (28.14, Table 28-8), so that each side shows its own resolution;
- tranif1: a bidirectional switch whose control turns off for a while near
  the end, so that each side shows its own drivers (28.8);
- mos: an nmos switch that reads the destination (28.7), turned off at the
  same times.

The matrix is join x driver outside, on the far side of the join (none,
pullup, a strong 1) x kind of driver inside the cell (a gate, a three-state
gate) x form of the paths (simple; posedge-sensitive from a, with the
others simple; conditional on a constant input s, with ifnone) x number of
delays x pulse limits (the default 100%, and PATHPULSE$ = (1, 3)). Each
(kind, form, delays, limits) is one design that the runner runs on each
tier. The expected changes come from tools/module_path_reference.py and the
resolution of 28.12 in tools/charge_reference.py, never from simulator
output. The kind of the far net is an axis of its own (FAR_KINDS, #282):
a port joins the destination bit to a bit of every kind of net, which gives
the joined bit its kind (Table 23-1), with no driver outside, a strong 1 or
a weak 0. The order of a net's
changes at time 0 is not set (4.7: a network may pass through x before its
drivers' first values), so the designs show the changes after time 0.
"""

import argparse
import itertools
import json
from pathlib import Path

import charge_reference as charge
import gen_module_path_matrix as paths
import gen_resolution_matrix as resolution
import module_path_reference as reference

KINDS = ('gate', 'bufif1')
JOINS = ('select', 'part', 'inout', 'alias', 'tran', 'rtran', 'tranif1', 'mos')
OUTSIDE = ('none', 'pullup', 'strong1')
# The control of tranif1 and mos turns off between these times, after the
# last change of the sources has been published (the largest delay is 16).
OFF, ON = 340, 350
END = 360
FORMS = {'simple': (1, 3, 12), 'edge': (12,), 'conditional': (3, 12)}
PULSES = {'default': None, 'pathpulse': (1, 3)}
# The other delays of the conditional form's ifnone path from a.
IFNONE = {3: (8, 2, 14), 12: (8, 2, 14, 6, 10, 3, 12, 5, 9, 4, 13, 7)}


OUTSIDE_SIGNAL = {'none': charge.Z, 'pullup': charge.signal('1', s1=5),
                  'strong1': charge.signal('1')}


def combine(published, outside, reduced=None):
    """The net's value: the cell's strong driver beside a pull or a strong 1
    outside (28.12). reduced: 'cell' or 'outside', the one whose strength
    crosses a resistive switch to reach the net (Table 28-8)."""
    cell = charge.signal(published)
    other = OUTSIDE_SIGNAL[outside]
    if reduced == 'cell':
        cell = tuple(charge.carry(True, end) for end in cell)
    elif reduced == 'outside':
        other = tuple(charge.carry(True, end) for end in other)
    return charge.logic(charge.resolve([cell, other]))


def changes_of(lines, now):
    """The changes of a list of (time, value), from the value now at time 0."""
    out = []
    for time, value in lines:
        if value != now:
            out.append((time, value))
            now = value
    return out


def published(kind, form, count, pulse, s):
    """The cell's published value of one destination bit, as (time, value)."""
    _, _, factory, unknown, _ = paths.KINDS[kind]
    changes = paths.BASIC + (paths.UNKNOWN if unknown else [])
    delays = paths.DELAYS[count]
    rows = []
    for source in ('a', 'en', 'b'):
        row = {'source': source, 'edge': 'any', 'delays': reference.table(delays[source])}
        if source == 'a' and form == 'edge':
            row['edge'] = 'posedge'
        if source == 'a' and form == 'conditional' and not s:
            row['delays'] = reference.table(IFNONE[count])
        if pulse is not None:
            row['pulse'] = pulse
        rows.append(row)
    return reference.run({'a': '0', 'en': '1', 'b': '0'}, changes, factory(), rows)


def observed(join, outside, out):
    """The changes seen on the far side of the join and, for a switch, on the
    cell's side: lists of (time, value) from the published changes."""
    switch = join in ('tranif1', 'mos')
    last = out[-1][1] if out else 'x'
    assert all(time < OFF for time, _ in out)
    # Before its first publication the cell's driver is x (contract 2),
    # which a reduced strength may lose against the outside driver.
    if join == 'rtran':
        return (changes_of([(t, combine(v, outside, 'cell')) for t, v in out],
                           combine('x', outside, 'cell')),
                changes_of([(t, combine(v, outside, 'outside')) for t, v in out],
                           combine('x', outside, 'outside')))
    far = [(t, combine(v, outside)) for t, v in out]
    near = None
    if switch:
        far += [(OFF, combine('z', outside)), (ON, combine(last, outside))]
        # The cell's side keeps its own driver; through tranif1 it also sees
        # the outside driver while the switch is on, and mos reads it only.
        if join == 'mos':
            near = [(t, combine(v, 'none')) for t, v in out]
        else:
            near = far[:-2] + [(OFF, combine(last, 'none')), (ON, combine(last, outside))]
    start = combine('x', outside)
    return changes_of(far, start), (changes_of(near, start) if near is not None else None)


def cell(kind, form, count, pulse, join):
    driver = paths.KINDS[kind][0]
    vector = join == 'part'
    if vector:
        # One instance of the gate for each bit (28.3.6).
        driver = driver.replace(' g(', ' g[1:0](')
    direction = 'inout' if join == 'inout' else 'output'
    q = f'{direction} [1:0] q' if vector else f'{direction} q'
    arrow = '*>' if vector else '=>'
    delays = paths.DELAYS[count]
    lines = []
    for source in ('a', 'en', 'b'):
        values = ', '.join(map(str, delays[source]))
        if source == 'a' and form == 'edge':
            lines.append(f'(posedge a {arrow} (q +: a)) = ({values});')
        elif source == 'a' and form == 'conditional':
            lines.append(f'if (s) (a {arrow} q) = ({values});')
            lines.append(f'ifnone (a {arrow} q) = ({", ".join(map(str, IFNONE[count]))});')
        else:
            lines.append(f'({source} {arrow} q) = ({values});')
    if pulse is not None:
        lines.append(f'specparam PATHPULSE$ = ({pulse[0]}, {pulse[1]});')
    body = ''.join(f'    {line}\n' for line in lines)
    return (f'module cell_{join}(input a, en, b, s, {q});\n  {driver}\n'
            f'  specify\n{body}  endspecify\nendmodule')


def instance(join, k, s, outside):
    """The top's text for one instance and the names of the nets it shows:
    the far side, and the cell's side for a switch."""
    pull = {'none': '', 'pullup': 'pullup', 'strong1': 'strong1'}[outside]

    def drive(net):
        if pull == 'pullup':
            return f' pullup p{k}({net});'
        if pull == 'strong1':
            return f" assign (strong0, strong1) {net} = 1'b1;"
        return ''

    ports = f"a, en, b, 1'b{s}"
    if join in ('select', 'inout'):
        net = f'w{k}[1]'
        text = f'  wire [2:0] w{k}; cell_{join} u{k}({ports}, {net});' + drive(net)
        return text, [net], None
    if join == 'part':
        text = f'  wire [3:0] w{k}; cell_{join} u{k}({ports}, w{k}[2:1]);'
        text += drive(f'w{k}[1]') + drive(f'w{k}[2]').replace(f'p{k}(', f'p{k}b(')
        return text, [f'w{k}[1]', f'w{k}[2]'], None
    text = f'  wire q{k}, w{k}; cell_{join} u{k}({ports}, q{k});' + drive(f'w{k}')
    text += {'alias': f' alias w{k} = q{k};', 'tran': f' tran t{k}(q{k}, w{k});',
             'rtran': f' rtran t{k}(q{k}, w{k});', 'tranif1': f' tranif1 t{k}(q{k}, w{k}, c);',
             'mos': f' nmos m{k}(w{k}, q{k}, c);'}[join]
    return text, [f'w{k}'], (f'q{k}' if join in ('rtran', 'tranif1', 'mos') else None)


def design(kind, form, count, pulse_name):
    pulse = PULSES[pulse_name]
    unknown = paths.KINDS[kind][3]
    extra = paths.KINDS[kind][1]
    modules = ['`timescale 1ns/1ns'] + ([extra.rstrip('\n')] if extra else [])
    modules += [cell(kind, form, count, pulse, join) for join in JOINS]
    body = ['module top;', "  reg a = 1'b0, en = 1'b1, b = 1'b0, c = 1'b1;"]
    lines = []
    k = 0
    for s in ((1, 0) if form == 'conditional' else (1,)):
        out = published(kind, form, count, pulse, s)
        for join in JOINS:
            for outside in OUTSIDE:
                name = f'{join}_{outside}_s{s}'
                text, far, near = instance(join, k, s, outside)
                body.append(text)
                far_changes, near_changes = observed(join, outside, out)
                for net in far:
                    tag = f'{name}_{net.replace(f"w{k}", "w")}'
                    body.append(f'  always @({net}) if ($time > 0) '
                                f'$display("{tag} %0t %b", $time, {net});')
                    lines += [f'{tag} {time} {value}' for time, value in far_changes]
                if near is not None:
                    tag = f'{name}_q'
                    body.append(f'  always @({near}) if ($time > 0) '
                                f'$display("{tag} %0t %b", $time, {near});')
                    lines += [f'{tag} {time} {value}' for time, value in near_changes]
                k += 1
    script, now = [], 0
    for time, source, value in paths.BASIC + (paths.UNKNOWN if unknown else []):
        script.append(f"    #{time - now} {source} = 1'b{value};")
        now = time
    script += [f"    #{OFF - now} c = 1'b0;", f"    #{ON - OFF} c = 1'b1;"]
    body += ['  initial begin', *script, f'    #{END - ON} $display("done");', '  end',
             'endmodule']
    lines.append('done')
    return '\n'.join(modules + body) + '\n', lines


FAR_OUTSIDE = {'none': None, 'strong1': ("(strong0, strong1)", '1', 6),
               'weak0': ("(weak0, weak1)", '0', 3)}


def far_value(kind, value, outside):
    """The joined bit: the cell's published value at strong beside the
    driver outside and the kind's own (28.12, 28.15), by the kind's rule."""
    ranges = [charge.signal(value)]
    if FAR_OUTSIDE[outside]:
        _, level, strength = FAR_OUTSIDE[outside]
        ranges.append(charge.signal(level, strength, strength))
    if kind in resolution.OWN:
        ranges.append(resolution.OWN[kind])
    ends = [resolution.combine(kind, points) for points in
            itertools.product(*[range(lo, hi + 1) for lo, hi in ranges])]
    return charge.logic((min(lo for lo, _ in ends), max(hi for _, hi in ends)))


def far_kinds(kind):
    """One kind of driver in the cell, and the far net of every kind."""
    unknown, extra = paths.KINDS[kind][3], paths.KINDS[kind][1]
    joins = ('select', 'inout')
    modules = ['`timescale 1ns/1ns'] + ([extra.rstrip('\n')] if extra else [])
    modules += [cell(kind, 'simple', 3, None, join) for join in joins]
    body = ['module top;', "  reg a = 1'b0, en = 1'b1, b = 1'b0;"]
    lines = []
    out = published(kind, 'simple', 3, None, 1)
    k = 0
    for join in joins:
        for far in (*resolution.KINDS, 'uwire'):
            for outside, driver in FAR_OUTSIDE.items():
                # A uwire takes one driver (6.6.2) and no inout port (23.3.3.6).
                if far == 'uwire' and (driver or join == 'inout'):
                    continue
                body.append(f"  {far} [2:0] w{k}; cell_{join} u{k}(a, en, b, 1'b1, w{k}[1]);")
                if driver:
                    body.append(f"  assign {driver[0]} w{k}[1] = 1'b{driver[1]};")
                changes = changes_of([(t, far_value(far, v, outside)) for t, v in out],
                                     far_value(far, 'x', outside))
                for net, label in ((f'w{k}[1]', 'w'), (f'u{k}.q', 'q')):
                    tag = f'{join}_{far}_{outside}_{label}'
                    body.append(f'  always @({net}) if ($time > 0) '
                                f'$display("{tag} %0t %b", $time, {net});')
                    lines += [f'{tag} {time} {value}' for time, value in changes]
                k += 1
    steps, now = [], 0
    for time, source, value in paths.BASIC + (paths.UNKNOWN if unknown else []):
        steps.append(f"    #{time - now} {source} = 1'b{value};")
        now = time
    body += ['  initial begin', *steps, f'    #{END - now} $display("done");', '  end',
             'endmodule']
    return '\n'.join(modules + body) + '\n', lines + ['done']


def separate():
    """Joins inside the cell, with expectations written from the clauses by
    hand. A switch of the cell joins the destination q to the cell's net w:
    the path delays the cell's drivers of q, and w's own drivers are drivers
    of the network that the path does not delay (O12)."""
    top = ("module top; reg a = 1'b{a}, en = 1'b1, b = 1'b0; wire q;\n"
           '  inner_cell u(a, en, b, q);\n'
           '  always @(q) if ($time > 0) $display("q %0t %b", $time, q);\n'
           '  always @(u.w) if ($time > 0) $display("w %0t %b", $time, u.w);\n')
    # The reject_passive shape of tools/gen_specify_matrix.py: w has no
    # driver and follows the delayed q.
    yield ('inside_tran',
           '`timescale 1ns/1ns\nmodule inner_cell(input a, en, b, output q);\n'
           '  wire w; assign q = a; tran link(q, w);\n'
           '  specify (a => q) = 3; endspecify\nendmodule\n' + top.format(a=0) +
           "  initial begin #10 a = 1'b1; #10 $display(\"done\"); end\nendmodule\n",
           ['q 3 0', 'w 3 0', 'q 13 1', 'w 13 1', 'done'])
    # A weak driver of w: with the three-state gate off (z published at
    # 13), the change of b at 20 reaches q at once; the gate's strong
    # values win when published (28.12).
    yield ('inside_driven',
           '`timescale 1ns/1ns\nmodule inner_cell(input a, en, b, output q);\n'
           '  wire w; bufif1 g(q, a, en); assign (weak0, weak1) w = b; tran link(q, w);\n'
           '  specify (a => q) = 3; (en => q) = 3; (b => q) = 3; endspecify\nendmodule\n' +
           top.format(a=1) +
           "  initial begin #10 en = 1'b0; #10 b = 1'b1; #10 en = 1'b1; #10 b = 1'b0;\n"
           "    #10 a = 1'b0; #10 $display(\"done\"); end\nendmodule\n",
           ['q 3 1', 'w 3 1', 'q 13 0', 'w 13 0', 'q 20 1', 'w 20 1', 'q 53 0', 'w 53 0',
            'done'])


    # A trireg joined to the destination by a tran (28.8, 28.13): when the
    # cell's three-state gate turns off, the published z leaves the
    # trireg's charge, which reaches q at the charge strength. The design
    # samples the strengths after each publication.
    yield ('trireg_far',
           '`timescale 1ns/1ns\nmodule tri_cell(input a, en, output q); bufif1 g(q, a, en);\n'
           '  specify (a => q) = 3; (en => q) = 3; endspecify\nendmodule\n'
           "module top; reg a = 1'b1, en = 1'b1; wire q; trireg w; tri_cell u(a, en, q);\n"
           '  tran t(q, w);\n'
           "  initial begin #10 en = 1'b0; #10 a = 1'b0; #10 en = 1'b1; #10 en = 1'b0; end\n"
           '  initial repeat (4) begin #5 $display("%0t %v %v", $time, q, w); #5; end\n'
           'endmodule\n',
           ['5 St1 St1', '15 Me1 Me1', '25 Me1 Me1', '35 St0 St0'])
    # A destination whose own net has a delay (kept from M1 step 6, O13):
    # the path's publication is one driver of the net, whose delay applies
    # after it; the network joins the side before the delay (O16, M5 step
    # 5), so w sees the path's deadlines and q two ticks later.
    yield ('delayed_net',
           '`timescale 1ns/1ns\nmodule d_cell(input a, output q); assign q = a;\n'
           '  specify (a => q) = 3; endspecify endmodule\n'
           "module top; reg a = 1'b0; wire #2 q; wire w; d_cell u(a, q); tran t(q, w);\n"
           "  initial #10 a = 1'b1;\n"
           '  always @(q) if ($time > 0) $display("q %0t %b", $time, q);\n'
           '  always @(w) if ($time > 0) $display("w %0t %b", $time, w);\nendmodule\n',
           ['w 3 0', 'q 5 0', 'w 13 1', 'q 15 1'])

# Kept from M1 (section 3 of the proposal): a destination's own net is
# wire or tri; the nets joined to it may be of any kind.
KEPT = {kind: 'specify destination other than wire or tri' for kind in ('trireg', 'wand', 'tri1')}


def kept(kind):
    return ('`timescale 1ns/1ns\nmodule k_cell(input a, output q); assign q = a;\n'
            '  specify (a => q) = 3; endspecify endmodule\n'
            f"module top; reg a = 1'b0; {kind} q; wire [1:0] w; k_cell u(a, q);\n"
            '  tran t(q, w[1]);\nendmodule\n')


def cases():
    for name, source, lines in separate():
        yield {'name': 'join_' + name, 'source': source, 'expected_lines': lines}
    for kind, diagnostic in KEPT.items():
        yield {'name': 'join_kept_' + kind, 'source': kept(kind), 'expected_exit': 2,
               'diagnostic': diagnostic}
    for kind in KINDS:
        source, lines = far_kinds(kind)
        yield {'name': 'join_far_kinds_' + kind, 'source': source, 'expected_lines': lines}
    for kind in KINDS:
        for form, counts in FORMS.items():
            for count in counts:
                for pulse in PULSES:
                    source, lines = design(kind, form, count, pulse)
                    yield {'name': f'join_{kind}_{form}_{count}_{pulse}', 'source': source,
                           'expected_lines': lines}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    manifest = list(cases())
    for case in manifest:
        (args.output / (case['name'] + '.sv')).write_text(case['source'])
    (args.output / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    print(f'module-path joins: exported {len(manifest)} cases')


if __name__ == '__main__':
    main()
