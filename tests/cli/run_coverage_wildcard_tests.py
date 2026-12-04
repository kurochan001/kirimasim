#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Check wildcard value bins against their binary sets (1800-2023 19.5.4)."""

import argparse
import itertools
import json
from pathlib import Path
import subprocess
import tempfile


def expansions(pattern):
    choices = [("0", "1") if c in "xz?" else (c,) for c in pattern]
    return [int("".join(bits), 2) for bits in itertools.product(*choices)]


def fixture(width, clocked=False, two_state=False):
    prefix = "1" + "0" * (width - 4)
    first, second = prefix + "1?z", prefix + "?01"
    a, b = expansions(first), expansions(second)
    distinct = list(dict.fromkeys(a + b))
    values = a + b
    half = len(values) // 2
    bins = [set(values), set(b), *({n} for n in distinct), set(values[:half]), set(values[half:])]
    counts = [0] * (len(bins) + 1)
    lanes = [0, 0]
    pairs = [0] * (2 * len(counts))
    sample = "clk=1; clk=0;" if clocked else "g.sample();"
    stimulus = [format(x, f"0{width}b") for x in a + b + [a[0], a[0], 0]]
    stimulus += [first.replace("?", "x").replace("z", "0"), first.replace("?", "0"),
                 "x" + first[1:].replace("?", "0").replace("z", "0"),
                 "z" * width, "0" * width]
    trace = []
    expected = []
    for i, bits in enumerate(stimulus):
        active, gate, lane = i != 4, i != 3, i % 2
        trace.append(f"g.{'start' if active else 'stop'}(); gate={int(gate)}; lane={lane}; "
                     f"datum={width}'b{bits}; {sample}")
        observed = bits.replace("x", "0").replace("z", "0") if two_state else bits
        if active:
            lanes[lane] += 1
        if active and gate and set(observed) <= {"0", "1"}:
            value = int(observed, 2)
            for ordinal, hit in enumerate([value in members for members in bins] + [True]):
                if hit:
                    counts[ordinal] += 1
                    pairs[ordinal * 2 + lane] += 1
        trace.append('r=g.band.get_inst_coverage(n,total); $display("%0d/%0d",n,total);')
        expected.append(f"{sum(n >= 2 for n in counts)}/{len(counts)}")
    source = f"""module top;
  {'bit' if two_state else 'logic'} [{width-1}:0] datum;
  bit clk, lane, gate;
  covergroup measured {'@(posedge clk)' if clocked else ''};
    option.per_instance=1;
    band: coverpoint datum iff(gate) {{
      option.at_least=2;
      wildcard bins union_bin = {{{width}'b{first},{width}'b{second}}};
      wildcard bins overlap = {{{width}'b{second}}};
      wildcard bins opened[] = {{{width}'b{first},{width}'b{second}}};
      wildcard bins fixed_bins[2] = {{{width}'b{first},{width}'b{second}}};
      wildcard bins universe = {{'x}};
    }}
    side: coverpoint lane {{ bins zero={{0}}; bins one={{1}}; }}
    both: cross band, side;
  endgroup
  measured g;
  initial begin
    int n,total; real r; g=new;
    {chr(10).join(trace)}
  end
endmodule
"""
    return source, "\n".join(expected) + "\n", counts + lanes + pairs


def checked(exe, root, *args):
    proc = subprocess.run([exe, "--cache-dir=cache", *map(str, args)], cwd=root,
                          capture_output=True, text=True, timeout=60)
    assert proc.returncode == 0, (args, proc.stdout, proc.stderr)
    return proc.stdout


def check(exe, root, width, clocked, two_state):
    source, expected, hits = fixture(width, clocked, two_state)
    sv = root / "sample.sv"
    sv.write_text(source)
    sir = root / "sample.sir"
    dump = checked(exe, root, "--dump-sir=1", sv.name)
    sir.write_text(dump)
    saved = "--load-sir=" + sir.name
    assert checked(exe, root, "--dump-sir=1", saved) == dump
    for tier, design in itertools.product(("vm", "native"), (sv.name, saved)):
        output = checked(exe, root, "--tier=" + tier, "--coverage=counts.json", design)
        assert output == expected, (width, clocked, two_state, tier, output, expected)
        rows = json.loads((root / "counts.json").read_text())["points"]
        observed = [r["hits"] for r in sorted(rows, key=lambda row: (row["point"], row["bin"]))]
        assert observed == hits, (width, clocked, two_state, observed, hits)


def check_casts(exe, root):
    cases = [
        ("logic signed [3:0]", "2'sb?1", 4, {1, 15}, False),
        ("bit [4:0]", "3'sb?11", 5, {3}, True),
        ("logic [2:0]", "5'bx01?1", 3, {5, 7}, True),
        ("logic signed [3:0]", "4'b111?", 4, {14, 15}, False),
        ("logic [2:0]", "5'b1?111", 3, set(), True),
    ]
    for decl, pattern, width, accepted, warning in cases:
        source = root / "casts.sv"
        source.write_text(f"""module top;
  {decl} datum;
  covergroup group_t;
    band: coverpoint datum {{ wildcard bins pattern={{{pattern}}}; bins ordinary={{0}}; }}
  endgroup
  group_t g;
  initial begin
    int hits,total; real score;
    for (int k=0;k<{1 << width};++k) begin
      g=new; datum=k; g.sample(); score=g.band.get_inst_coverage(hits,total);
      $display("%0d/%0d",hits,total);
    end
  end
endmodule
""")
        out = subprocess.run([exe, "--dump-sir=1", source.name], cwd=root, text=True,
                             capture_output=True, timeout=60)
        assert out.returncode == 0, out.stderr
        assert ("wildcard bin values outside the coverpoint type" in out.stderr) == warning
        (root / "casts.sir").write_text(out.stdout)
        total = 1 + bool(accepted)
        expected = "".join(f"{int(k == 0) + int(k in accepted)}/{total}\n"
                           for k in range(1 << width))
        for tier, design in itertools.product(("vm", "native"), (source.name, "--load-sir=casts.sir")):
            assert checked(exe, root, "--tier=" + tier, design) == expected, (decl, pattern, tier)


def check_invalid_watch(exe, root):
    source = root / "watch.sv"
    source.write_text(fixture(4, clocked=True)[0])
    dump = checked(exe, root, "--dump-sir=1", source.name)
    token = 'text{text="wildcard";},'
    start = dump.index(token)
    end = dump.index("}", start + len(token)) + 1
    for operand in ('text{text="bad";}', 'slot{id=0;edge=Any;firstElem=0;numElems=0;lsb=0;width=0;}'):
        path = root / "invalid.sir"
        path.write_text(dump[:start] + token + operand + dump[end:])
        result = subprocess.run([exe, "--load-sir=" + path.name], cwd=root, text=True,
                                capture_output=True, timeout=60)
        assert result.returncode and "clocked wildcard bin requires" in result.stderr, result.stderr


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kirimasim", required=True, type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        for width in (4, 33, 64, 129):
            for clocked in ([False, True] if width <= 64 else [False]):
                for two_state in (False, True):
                    check(args.kirimasim.resolve(), Path(tmp), width, clocked, two_state)

        check_casts(args.kirimasim.resolve(), Path(tmp))
        check_invalid_watch(args.kirimasim.resolve(), Path(tmp))
