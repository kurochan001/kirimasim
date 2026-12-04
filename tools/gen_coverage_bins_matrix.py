#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Generate boundary and cardinality tests for functional coverage bins (19.5.3, 19.7)."""
import argparse
from pathlib import Path

OUT = Path(__file__).resolve().parents[1] / "tests/suite/proc"
PREFIX = "coverage_auto_"


def integral(width, signed, group_limit, point_limit, clocked=False):
    limit = point_limit or group_limit or 64
    domain = 1 << width
    count = min(limit, domain)
    low = -(domain // 2) if signed else 0
    block = domain // count
    intervals = [(low + i * block, low + (i + 1) * block - 1) for i in range(count)]
    intervals[-1] = (intervals[-1][0], low + domain - 1)
    selected = sorted({0, count // 2, count - 1})
    # Both endpoints and both sides of an internal boundary are sampled.
    stimulus = [v for i in selected for v in intervals[i]]
    stimulus += ['x', 'z', intervals[0][0], intervals[-1][1]]
    hits = [0] * count
    trace, expected = [], []
    for value in stimulus:
        if isinstance(value, int):
            literal = f"{width}'h{value % domain:x}"
            hits[next(i for i, (a, b) in enumerate(intervals) if a <= value <= b)] += 1
        else:
            literal = "'" + value
        sample = 'clk = 1; clk = 0;' if clocked else 'g.sample();'
        trace.extend([f'datum = {literal}; {sample}',
                      'r = g.band.get_inst_coverage(n, total); $display("%0d/%0d", n, total);'])
        expected.append(f'{sum(n >= 2 for n in hits)}/{count}')
    group = f'    option.auto_bin_max = {group_limit};\n' if group_limit else ''
    point = f' option.auto_bin_max = {point_limit};' if point_limit else ''
    code = (f"module top;\n  logic {'signed ' if signed else ''}[{width - 1}:0] datum;\n"
            "  bit clk;\n" + "  covergroup measured" + (" @(posedge clk)" if clocked else "") + ";\n"
            "    option.per_instance = 1;\n" + group +
            f"    band: coverpoint datum {{ option.at_least = 2;{point} }}\n"
            "  endgroup\n  measured g;\n  initial begin\n    int n, total; real r;\n    g = new;\n"
            + ''.join('    ' + s + '\n' for s in trace) + "  end\nendmodule\n")
    return code, expected


def enumeration(clocked):
    trigger = " @(negedge clk)" if clocked else ""
    sample = 'clk = 1; clk = 0;' if clocked else 'g.sample();'
    steps = [('orange', '0', '1/3 1/2 1/6'), ('teal', '1', '2/3 2/2 2/6'),
             ("paint'(8)", '0', '2/3 2/2 2/6'), ("paint'(4'bx010)", '1', '2/3 2/2 2/6'),
             ('violet', '0', '3/3 2/2 3/6'), ('teal', '0', '3/3 2/2 4/6')]
    code = f"""module top;
  typedef enum logic signed [3:0] {{orange=5, teal=-2, violet=2}} paint;
  paint color;
  bit clk, lane;
  covergroup measured{trigger};
    option.per_instance = 1;
    colors: coverpoint color {{ option.auto_bin_max = 1; }}
    lanes: coverpoint lane;
    both: cross colors, lanes;
  endgroup
  measured g;
  initial begin
    int a,b,c,d,e,f; real r;
    g = new;
"""
    for value, lane, _ in steps:
        code += (f'    color = {value}; lane = {lane}; {sample}\n'
                 '    r = g.colors.get_inst_coverage(a,b); r = g.lanes.get_inst_coverage(c,d);\n'
                 '    r = g.both.get_inst_coverage(e,f); $display("%0d/%0d %0d/%0d %0d/%0d",a,b,c,d,e,f);\n')
    return code + "  end\nendmodule\n", [row[2] for row in steps]


def files():
    result = {}
    cases = [
        ("one_bit", 1, False, None, None), ("default_three", 3, False, None, None),
        ("default_eight", 8, False, None, None), ("odd_unsigned", 3, False, 3, None),
        ("odd_signed", 3, True, 3, None), ("point_override", 5, False, 7, 5),
        ("single_signed", 7, True, 1, None), ("wide_limit", 4, False, 65537, None),
        ("word_boundary", 64, False, 3, None), ("wide_signed", 65, True, 5, None),
        ("wide_unsigned", 129, False, None, 7),
    ]
    for name, width, signed, group, point in cases:
        for clocked in ([False, True] if width <= 64 else [False]):
            result[name + ('_clock' if clocked else '_explicit')] = integral(width, signed, group, point, clocked)
    for clocked in (False, True):
        result['enum_cross_' + ('clock' if clocked else 'explicit')] = enumeration(clocked)
    out = {}
    for case, (source, trace) in result.items():
        name = PREFIX + case
        header = ['/*', f':name: {name}', f':description: Automatic coverage bin boundaries for {case}',
                  ':tags: proc coverage', ':type: simulation', ':lrm: 1800-2023 19.5.3 19.7',
                  ':oracle: spec', ':spec_check: ai', ':fourstate: yes', ':nondeterministic: no',
                  ':generator: gen_coverage_bins_matrix.py@1', ':top_module: top',
                  f':expected_stdout: @{name}.expected', '*/']
        out[name + '.sv'] = '\n'.join(header) + '\n' + source
        out[name + '.expected'] = '\n'.join(trace) + '\n'
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', action='store_true')
    check = parser.parse_args().check
    generated = files()
    stale = {p.name for p in OUT.glob(PREFIX + '*')} - generated.keys()
    for name, contents in generated.items():
        path = OUT / name
        if not path.exists() or path.read_text() != contents:
            if check:
                stale.add(name)
            else:
                path.write_text(contents)
    for name in sorted(stale):
        if check:
            print('out of date:', name)
        else:
            (OUT / name).unlink()
    return int(check and bool(stale))


if __name__ == '__main__':
    raise SystemExit(main())
