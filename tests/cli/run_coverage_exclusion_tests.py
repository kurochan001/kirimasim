#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Verify exclusion, precedence, atomic sampling and empty catalog entries (19.5, 19.11)."""

import argparse
import itertools
import json
from pathlib import Path
import subprocess
import sys
import tempfile


def fixture(width, clocked, merged=False):
    prefix = "0" * (width - 3)
    bins = [{2, 3}, {4, 7}, {3, 7}, {2, 3, 4, 7}]
    # The wildcard exclusion below removes 2 and 6 as well; 6 is also illegal.
    bins = [values - {2, 6} for values in bins]
    auto = [{2}, {5}]
    all_bins = [bins, auto, [], [], [(x, y) for x in bins for y in auto], []]
    counts = [[0] * len(item) for item in all_bins]
    trace = []
    expected = []
    sample = "clk=1; clk=0;" if clocked else "g.sample();"
    for i, raw in enumerate((0, 1, 2, 3, 4, 5, 6, 7, "x", 3, 7, 4, 3, 5)):
        enabled = i != 6
        gate = i != 1 and raw != 5
        value = raw if isinstance(raw, int) else None
        small = (i * 3 + 2) % 8
        trace.append(f"g.{'start' if enabled else 'stop'}(); allow={int(gate)}; "
                     f"datum={width}'b{'x' * width if value is None else format(value, f'0{width}b')}; "
                     f"lane_value={small}; {sample}")
        if enabled:
            matched = [j for j, members in enumerate(bins) if gate and value in members]
            lanes = [j for j, members in enumerate(auto) if small in members]
            for j in matched:
                counts[0][j] += 1
                for k in lanes:
                    counts[4][j * len(auto) + k] += 1
            for k in lanes:
                counts[1][k] += 1
        trace.append('r=g.band.get_inst_coverage(c,t); $display("point %0d/%0d",c,t);')
        expected.append(f"point {sum(n >= 1 for n in counts[0])}/{len(bins)}")
    ending = ['r=g.empty_pt.get_inst_coverage(c,t); $display("empty %0d/%0d %.0f",c,t,r);',
              'r=g.zero_pt.get_inst_coverage(c,t); $display("zero %0d/%0d %.0f",c,t,r);',
              'r=g.empty_cross.get_inst_coverage(c,t); $display("cross %0d/%0d %.0f",c,t,r);']
    expected += ["empty 0/0 0", "zero 0/0 100", "cross 0/0 0"]
    sample_decl = "@(posedge clk)" if clocked else ""
    type_opts = "type_option.merge_instances=1; option.get_inst_coverage=1;" if merged else ""
    source = f"""module top;
 logic [{width-1}:0] datum; logic [2:0] lane_value; bit clk,allow;
 covergroup measured {sample_decl};
   option.per_instance=1; {type_opts}
   band: coverpoint datum iff(allow) {{
     bins part[3]={{[0:7]}};
     ignore_bins masked={{0,1,5}};
     wildcard bins same={{{width}'b{prefix}?11}};
     wildcard ignore_bins more={{{width}'b{prefix}?10}};
     illegal_bins forbidden={{1,6}};
     wildcard illegal_bins another={{{width}'b{prefix}?01}};
     wildcard bins broad={{{width}'b{prefix}???}};
   }}
   lane: coverpoint lane_value {{ option.auto_bin_max=4; ignore_bins except={{0,1,3,4,6,7}}; }}
   empty_pt: coverpoint lane_value {{ bins some[]={{[0:2]}}; ignore_bins all_values={{[0:7]}}; }}
   zero_pt: coverpoint lane_value {{ option.weight=0; ignore_bins all_values={{[0:7]}}; }}
   pairs: cross band, lane;
   empty_cross: cross empty_pt, lane;
 endgroup
 measured g;
 initial begin
   int c,t,poison; real r; g=new;
   {chr(10).join(trace)}
   {chr(10).join(ending)}
   if ($value$plusargs("poison=%d",poison)) begin
     allow=1; datum=poison; lane_value=2; {sample}
     $display("after illegal");
   end
 end
endmodule
"""
    return source, "\n".join(expected) + "\n", counts


def run(exe, root, *args):
    return subprocess.run([exe, "--cache-dir=cache", *map(str, args)], cwd=root,
                          capture_output=True, text=True, timeout=75)


def check(exe, root, width, clocked, merged):
    source, expected, bins = fixture(width, clocked, merged)
    (root / "sample.sv").write_text(source)
    dump = run(exe, root, "--dump-sir=1", "sample.sv")
    assert dump.returncode == 0, dump.stderr
    (root / "saved.sir").write_text(dump.stdout)
    saved = "--load-sir=saved.sir"
    roundtrip = run(exe, root, "--dump-sir=1", saved)
    assert roundtrip.returncode == 0 and roundtrip.stdout == dump.stdout
    for tier, design, poison in itertools.product(("vm", "native"), ("sample.sv", saved), (0, 1, 5, 6)):
        args = [f"+poison={poison}"] if poison else []
        r = run(exe, root, "--tier=" + tier, "--coverage=out.json", design, *args)
        assert (r.returncode, r.stdout) == ((2 if poison else 0), expected), (width, clocked, r.stdout, r.stderr)
        if poison:
            name = "another" if poison == 5 else "forbidden"
            assert f"illegal coverage bin '{name}' matched" in r.stderr, r.stderr
        report = json.loads((root / "out.json").read_text())
        assert [item["point"] for item in report["unmeasured"]] == [2, 3, 5]
        assert all(item["reason"] == "no-bins" and item["bins"] == 0 for item in report["unmeasured"])
        for i, hits in enumerate(bins):
            assert [row["hits"] for row in report["points"] if row["point"] == i] == hits
        if poison == 0:
            (root / "clean.json").write_text(json.dumps(report))
        else:
            assert report == json.loads((root / "clean.json").read_text()), (width, poison)
    return bins


def signed_fixture(width, clocked):
    sample = "clk=1; clk=0;" if clocked else "g.sample();"
    edge = "@(posedge clk)" if clocked else ""
    lo, hi = -(1 << (width - 1)), (1 << (width - 1)) - 1
    values = [lo, -6, -4, -3, -2, -1, 0, 1, 2, 3, 5, hi]
    removed = {-3, -2, 0, 1}
    # The first bin crosses zero, the second covers the full signed domain.
    hits = [0, 0]
    commands, trace = [], []
    for value in values:
        commands += [f"datum={width}'sh{value % (1 << width):x}; {sample}",
                     'r=g.pt.get_inst_coverage(c,t); $display("%0d/%0d",c,t);']
        if value not in removed:
            hits[0] += -4 <= value <= 3
            hits[1] += 1
        trace.append(f"{sum(n != 0 for n in hits)}/2")
    program = f"""module top;
 logic signed [{width - 1}:0] datum; bit clk;
 covergroup measure {edge};
   pt: coverpoint datum {{
     bins middle={{[-4:3]}}; bins full_range={{[{width}'sh{(1 << (width-1)):x}:{width}'sh{hi:x}]}};
     ignore_bins left={{[-3:-2]}}; ignore_bins right={{[0:1]}};
   }}
 endgroup
 measure g;
 initial begin int c,t; real r; g=new; {chr(10).join(commands)} end
endmodule
"""
    return program, "\n".join(trace) + "\n", hits


def check_weight_queries(exe, root, tool):
    for group_weight, item_weight, type_weight in ((0, 0, 0), (2, 0, 0), (0, 3, 2)):
        program = f"""module top;
 bit [1:0] datum;
 covergroup measure;
   option.weight={group_weight}; option.per_instance=1;
   type_option.merge_instances=1; option.get_inst_coverage=1;
   pt: coverpoint datum {{ bins values[]={{0,1}}; option.weight={item_weight}; type_option.weight={type_weight}; }}
   empty_pt: coverpoint datum {{ bins values[]={{0,1}}; ignore_bins excluded={{[0:3]}}; option.weight=7; type_option.weight=0; }}
 endgroup
 measure a,b;
 initial begin int c,t; real r; a=new; b=new; datum=0; a.sample(); datum=1; b.sample();
   r=a.get_inst_coverage(c,t); $display("a %0d/%0d %.0f",c,t,r);
   r=measure::get_coverage(c,t); $display("merged %0d/%0d %.0f",c,t,r);
   r=a.pt.get_inst_coverage(c,t); $display("pt %0d/%0d %.0f",c,t,r);
   r=measure::pt::get_coverage(c,t); $display("type_pt %0d/%0d %.0f",c,t,r);
   r=measure::empty_pt::get_coverage(c,t); $display("empty %0d/%0d %.0f",c,t,r);
 end
endmodule
"""
        score = 50 if item_weight else (0 if group_weight else 100)
        expected = [f"a {'1/2' if item_weight else '0/0'} {score}",
                    "merged 2/2 100" if type_weight else "merged 0/0 0",
                    "pt 1/2 50", "type_pt 2/2 100", "empty 0/0 100"]
        (root / "weights.sv").write_text(program)
        dump = run(exe, root, "--dump-sir=1", "weights.sv")
        assert dump.returncode == 0, dump.stderr
        (root / "weights.sir").write_text(dump.stdout)
        for tier, form in itertools.product(("vm", "native"), ("weights.sv", "--load-sir=weights.sir")):
            result = run(exe, root, "--tier=" + tier, "--coverage=weights.json", form)
            assert result.returncode == 0 and result.stdout.splitlines() == expected, (result.stdout, result.stderr, expected)
            instances = json.loads((root / "weights.json").read_text())["instances"]
            assert len(instances) == 2 and all(i["percentage"] == score for i in instances)
            assert all((i.get("weight") == 0) if group_weight == 0 else ("weight" not in i) for i in instances)
        subprocess.run([sys.executable, tool, "-o", "weights-merged.json", "weights.json", "weights.json"], cwd=root, check=True)
        merged = json.loads((root / "weights-merged.json").read_text())
        assert merged["instances"] == instances and len(merged["unmeasured"]) == 2


def reject_bad_catalogs(root, tool, original):
    from copy import deepcopy
    target = root / "merged.json"
    saved = target.read_bytes()
    for fault in ("duplicate", "missing", "nonzero", "location", "other-instance",
                  "conflict", "reason", "group-weight", "conflicting-weight"):
        doc = deepcopy(original)
        row = doc["unmeasured"][0]
        if fault == "duplicate":
            doc["unmeasured"].append(row)
        elif fault == "missing":
            doc["unmeasured"].pop(0)
        elif fault == "nonzero":
            row["bins"] = 1
        elif fault == "location":
            row["source"][1] += 1
        elif fault == "other-instance":
            row["instance"][-1] += 1
        elif fault == "conflict":
            row["point"] = doc["points"][0]["point"]
        elif fault == "reason":
            row["reason"] = "unknown"
        else:
            doc["instances"][0]["weight"] = 1 if fault == "group-weight" else 0
        (root / "bad.json").write_text(json.dumps(doc))
        result = subprocess.run([sys.executable, tool, "-o", target, "clean.json", "bad.json"],
                                cwd=root, capture_output=True, text=True)
        assert result.returncode == 2 and target.read_bytes() == saved, (fault, result.stderr)


def check_empty_guarded_bins(binary, root):
    """Bins with an iff that ignored values or transitions leave empty have no
    counter, and the others keep their own conditions (19.5.5, 19.11.1): each
    subset of three bins empty, as value and transition bins, in a covergroup
    with and without arguments, and in a cross of such a point."""
    groups, steps, expected = [], [], []
    for kind, arguments, empty in itertools.product(
            ("value", "transition"), (False, True), range(8)):
        name = f"g{len(groups)}"
        # Bin b takes the value 4 * b + 1, or the transition to it from 0.
        term = (lambda b: f"{{{4 * b + 1}}}") if kind == "value" else (lambda b: f"(0 => {4 * b + 1})")
        bins = [f"bins b{b} = {term(b)} iff (on[{b}]);" for b in range(3)]
        bins += [f"ignore_bins i{b} = {term(b)};" for b in range(3) if empty >> b & 1]
        last = "15" if not arguments else "n"
        groups.append(f"covergroup {name}{' (int n)' if arguments else ''}; p: coverpoint k {{ "
                      f"{' '.join(bins)} bins z = {{{last}}}; }} "
                      f"q: coverpoint k {{ bins all = {{[0:15]}}; }} x: cross p, q "
                      f"{{ bins c = binsof(q) iff (on[0]); }} endgroup "
                      f"{name} o{len(groups)} = new{'(15)' if arguments else ''};")
        steps.append(f"o{len(groups) - 1}.sample();")
        total = 4 - bin(empty).count("1")
        # The conditions of bins 0 and 2 hold.
        covered = [b for b in (0, 2) if not empty >> b & 1]
        expected.append(f"{len(covered)}/{total} {int(0 in covered)}/1")
    queries = [f"void'(o{n}.p.get_inst_coverage(c, t)); void'(o{n}.x.get_inst_coverage(d, u)); "
               '$display("%0d/%0d %0d/%0d", c, t, d, u);' for n in range(len(groups))]
    take = " ".join(steps)
    (root / "guards.sv").write_text(
        "module top;\n logic [3:0] k; bit [2:0] on; int c, t, d, u;\n " + "\n ".join(groups) +
        "\n initial begin\n" + "".join(
            f" k = 0; on = {on}; {take}\n k = {4 * b + 1}; {take}\n"
            for b, on in ((0, 1), (1, 5), (2, 4))) + " " + "\n ".join(queries) + "\n end\nendmodule\n")
    (root / "guards.sir").write_text(run(binary, root, "--dump-sir=1", "guards.sv").stdout)
    for args in (["--tier=vm", "guards.sv"], ["--tier=native", "guards.sv"],
                 ["--tier=vm", "--load-sir=guards.sir"]):
        result = run(binary, root, *args)
        assert result.returncode == 0 and result.stdout.splitlines() == expected, (
            args, result.stdout.splitlines(), expected, result.stderr[-2000:])


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--kirimasim", required=True, type=Path)
    args = ap.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        for width, clocked, merged in ((4, False, False), (5, True, False), (33, True, True),
                                        (64, False, True), (129, False, False)):
            bins = check(args.kirimasim.resolve(), root, width, clocked, merged)
        tool = Path(__file__).resolve().parents[2] / "tools/merge_coverage.py"
        cmd = [sys.executable, str(tool), "-o", "merged.json", "clean.json", "clean.json"]
        subprocess.run(cmd, cwd=root, check=True)
        original = json.loads((root / "clean.json").read_text())
        combined = json.loads((root / "merged.json").read_text())
        assert combined["unmeasured"] == original["unmeasured"]
        assert [p["hits"] for p in combined["points"]] == [2 * p["hits"] for p in original["points"]]
        assert combined["instances"] == original["instances"]
        reject_bad_catalogs(root, tool, original)
        check_weight_queries(args.kirimasim.resolve(), root, tool)
        check_empty_guarded_bins(args.kirimasim.resolve(), root)
        for width, clocked in ((5, False), (33, True), (129, False)):
            program, expected, hits = signed_fixture(width, clocked)
            (root / "signed.sv").write_text(program)
            result = run(args.kirimasim.resolve(), root, "--coverage=signed.json", "signed.sv")
            assert result.returncode == 0 and result.stdout == expected, (result.stdout, result.stderr)
            assert [r["hits"] for r in json.loads((root / "signed.json").read_text())["points"]] == hits
