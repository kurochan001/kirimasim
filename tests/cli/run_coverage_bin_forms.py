#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Run the matrix of tools/gen_coverage_bin_forms.py (P5.5 slice 1) on both
tiers, from source and from saved SIR, and compare the counts of the coverage
file, get_inst_coverage and the errors of illegal bins with its model of
clause 19 (ASSERTION_COVERAGE_SPEC, "Bin forms of P5.5")."""

import argparse
import importlib.util
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location("bin_forms", ROOT / "tools/gen_coverage_bin_forms.py")
forms = importlib.util.module_from_spec(spec)
spec.loader.exec_module(forms)


def run(exe, work, *args, code=0):
    result = subprocess.run([exe, *args], cwd=work, capture_output=True, text=True, timeout=900)
    assert code is None or result.returncode == code, (args, result.returncode, result.stdout[-2000:],
                                       result.stderr[-4000:])
    return result


def counts(path):
    doc = json.loads(path.read_text())
    names = {tuple(i["id"]): i["type"].split(".")[-1].removeprefix("cg_") for i in doc["instances"]}
    out = {name: {"hits": [], "defaults": []} for name in names.values()}
    for row in doc["points"]:
        cell = out[names[tuple(row["instance"])]]
        cell["defaults" if row["kind"] == "coverpoint-default-bin" else "hits"].append(row["hits"])
    return out


def check(exe, work):
    cells = forms.cells() + forms.cells(wide=True)
    expected = forms.expectations(cells)
    for name, e in expected.items():
        assert e["error"] is None, (name, e["error"])
    source = work / "bin_forms.sv"
    source.write_text(forms.design(cells))
    saved = work / "bin_forms.sir"
    saved.write_text(run(exe, work, "--dump-sir=1", source.name).stdout)
    lines = [expected[c.name]["line"] for c in cells]
    for label, args in [("vm", ["--tier=vm", source.name]),
                        ("native", ["--tier=native", source.name]),
                        ("saved vm", ["--tier=vm", "--load-sir=" + saved.name]),
                        ("saved native", ["--tier=native", "--load-sir=" + saved.name])]:
        result = run(exe, work, f"--coverage={label.replace(' ', '_')}.json", *args)
        assert result.stdout.splitlines() == lines, (label, [
            (a, b) for a, b in zip(result.stdout.splitlines(), lines) if a != b][:10])
        got = counts(work / f"{label.replace(' ', '_')}.json")
        wrong = [(name, got[name], {k: e[k] for k in ("hits", "defaults")})
                 for name, e in expected.items()
                 if got[name] != {k: e[k] for k in ("hits", "defaults")}]
        assert not wrong, (label, len(wrong), wrong[:6])

    # Bins that read arguments of the covergroup or constants of an object are
    # those that the same constant values make, names and all (19.3, 19.5).
    def rows(path):
        doc = json.loads(path.read_text())
        names = {tuple(i["id"]): re.split("[.:]", i["type"])[-1] for i in doc["instances"]}
        out = {(names[tuple(i["id"])], "instance"): i["percentage"] for i in doc["instances"]}
        for row in doc["points"]:
            kept = {k: v for k, v in row.items() if k not in ("instance", "source")}
            out.setdefault(names[tuple(row["instance"])], []).append(kept)
        return out

    narrow = forms.cells()
    constant_rows = rows(work / "vm.json")
    wanted = {k: v for k, v in constant_rows.items()
              if (k if isinstance(k, str) else k[0]) in {f"cg_{c.name}" for c in narrow}}
    for passed in ("argument", "object"):
        source = work / f"{passed}.sv"
        source.write_text(forms.design(narrow, passed))
        saved = work / f"{passed}.sir"
        saved.write_text(run(exe, work, "--dump-sir=1", source.name).stdout)
        for args in (["--tier=vm", source.name], ["--tier=native", source.name],
                     ["--tier=vm", "--load-sir=" + saved.name]):
            result = run(exe, work, f"--coverage={passed}.json", *args)
            assert result.stdout.splitlines() == [expected[c.name]["line"] for c in narrow], args
            assert "warning" not in result.stderr, result.stderr[:2000]
            got = rows(work / f"{passed}.json")
            wrong = [(k, got.get(k), v) for k, v in wanted.items() if got.get(k) != v]
            assert got.keys() == wanted.keys() and not wrong, (args, len(wrong), wrong[:2])
        for cell in forms.error_cells():
            source = work / f"{passed}_{cell.name}.sv"
            source.write_text(forms.design([cell], passed))
            result = run(exe, work, source.name, code=2)
            assert "illegal coverage bin 'bad' matched" in result.stderr, (cell.name, result.stderr)

    # Merging adds default rows as it adds the other rows, and keeps them
    # out of the percentages (ASSERTION_COVERAGE_SPEC, "Functional file layout").
    tool = [sys.executable, str(ROOT / "tools/merge_coverage.py")]
    subprocess.run([*tool, "-o", "merged.json", "vm.json", "native.json"], cwd=work, check=True)
    merged = counts(work / "merged.json")
    for name, e in expected.items():
        assert merged[name] == {k: [2 * h for h in e[k]] for k in ("hits", "defaults")}, name
    single = json.loads((work / "vm.json").read_text())
    both = json.loads((work / "merged.json").read_text())
    assert [i["percentage"] for i in both["instances"]] == [i["percentage"] for i in single["instances"]]
    broken = dict(single)
    row = next(r for r in single["points"] if r["kind"] == "coverpoint-default-bin")
    broken["points"] = [r for r in single["points"] if r is not row]
    (work / "broken.json").write_text(json.dumps(broken))
    result = subprocess.run([*tool, "-o", "bad.json", "vm.json", "broken.json"], cwd=work,
                            capture_output=True, text=True)
    assert result.returncode, result.stdout

    # Stopping the coverpoint ends its transitions as stopping the group does.
    stops = forms.point_stop_cells()
    expected = forms.expectations(stops)
    source = work / "point_stop.sv"
    source.write_text(forms.design(stops))
    for tier in ("--tier=vm", "--tier=native"):
        result = run(exe, work, tier, "--coverage=point_stop.json", source.name)
        assert result.stdout.splitlines() == [expected[c.name]["line"] for c in stops], result.stdout
        got = counts(work / "point_stop.json")
        for c in stops:
            assert got[c.name] == {k: expected[c.name][k] for k in ("hits", "defaults")}, (tier, c.name)

    for cell in forms.error_cells() + forms.error_cells(wide=True):
        e = forms.expectations([cell])[cell.name]
        assert e["error"] == "bad", (cell.name, e)
        source = work / f"{cell.name}.sv"
        source.write_text(forms.design([cell]))
        for tier in ("--tier=vm", "--tier=native"):
            result = run(exe, work, tier, source.name, code=2)
            assert "illegal coverage bin 'bad' matched" in result.stderr, (cell.name, result.stderr)


# Forms with a positioned diagnostic: (point declaration, bins, message).
# The marker /*@*/ stands just before the column of the diagnostic.
UNBOUNDED = ("error: transitions with nonconsecutive or goto repetition have unbounded length "
             "and cannot be used ")
DIAGNOSTICS = [
    # slang reports these five itself (slang ee345d42), at the repetition and
    # at the transition, before kirimasim's own checks (19.5.2).
    ("bit [3:0] x", "bins t[] = (1 => 2/*@*/[->1]);", UNBOUNDED + "with multiple bins ('[]')"),
    ("bit [3:0] x", "ignore_bins t = (1 => 2/*@*/[=2]);", UNBOUNDED + "in ignore_bins"),
    ("bit [3:0] x", "illegal_bins t = (1 => 2/*@*/[->2]);", UNBOUNDED + "in illegal_bins"),
    ("bit [3:0] x", "bins t = /*@*/(1);",
     "error: transitions of length zero are not allowed in transition bins"),
    ("bit [3:0] x", "bins t = /*@*/(1[*1]), (2 => 3);",
     "error: transitions of length zero are not allowed in transition bins"),
    ("bit [3:0] x", "bins t = (1 => 2[*/*@*/3:1]);",
     "error: unsupported: a transition repetition of 0, reversed or above 65536"),
    ("bit [3:0] x", "bins t = (1[*/*@*/0] => 2);",
     "error: unsupported: a transition repetition of 0, reversed or above 65536"),
    ("bit [3:0] x", "bins t = (1 => 2[->/*@*/70000]);",
     "error: unsupported: a transition repetition of 0, reversed or above 65536"),
    ("bit [3:0] x", "bins /*@*/a[0] = {1};", "error: unsupported: zero-sized coverage bin array"),
    ("bit [3:0] x", "bins a = {1}; bins /*@*/d[0] = default;",
     "error: unsupported: zero-sized coverage bin array"),
    ("bit [3:0] x", "ignore_bins i = {1} iff (/*@*/en);",
     "error: unsupported: an ignore bin with iff"),
    ("int x", "bins w[] = cp with (/*@*/item > 3);",
     "error: unsupported: a with clause over more than 65536 values"),
    ("logic [64:0] x", "bins a = {1}; bins /*@*/d[] = default;",
     "error: unsupported: large coverage bin array"),
    ("logic [64:0] x", "bins a = (1 => 2); bins /*@*/t = (65'bx => 1);",
     "error: unsupported: a transition over x or z bits of a coverpoint wider than 64 bits"),
    ("logic [64:0] x", "bins /*@*/t[] = ([0:64] => 1);",
     "error: unsupported: more than 64 sets of values in the transition and default bins of a "
     "coverpoint wider than 64 bits"),
]

# The same, in a covergroup that a class embeds, where a bin may read a
# constant of the class, and call a method that reads only such constants
# (19.5, 8.19); kirimasim does not evaluate such a constant yet.
CLASS_DIAGNOSTICS = [
    ("bit [3:0] x", "bins s = /*@*/arr;",
     "error: unsupported: nonconstant or nonintegral coverage bin set"),
    ("bit [3:0] x", "bins w[] = {[0:3]} with (/*@*/f(item));",
     "error: unsupported: a with clause that is not a constant function of item"),
]


def check_diagnostics(exe, work):
    module = ("module top; @DECL@; bit en;\n"
              "  covergroup cg; cp: coverpoint x { ", " } endgroup cg c = new;\nendmodule\n")
    embedded = ("module top; class box; @DECL@; const int arr[2] = '{1, 2}; "
                "function int f(int a); return arr[0] + a; endfunction\n"
                "  covergroup cg; cp: coverpoint x { ",
                " } endgroup function new(); cg = new; endfunction endclass box b = new;\n"
                "endmodule\n")
    for (head, tail), cases in ((module, DIAGNOSTICS), (embedded, CLASS_DIAGNOSTICS)):
        for decl, body, message in cases:
            prefix = head.replace("@DECL@", decl)
            line = prefix.splitlines()[-1] + body
            column = line.index("/*@*/") + 1
            source = work / "diagnostic.sv"
            source.write_text(prefix + body.replace("/*@*/", "") + tail)
            result = run(exe, work, source.name, code=2)
            lines = [s for s in result.stderr.splitlines() if ": error: " in s]
            assert lines == [f"diagnostic.sv:2:{column}: {message}" +
                             (" (not implemented yet)" if "unsupported" in message else "")], \
                (body, lines)


SAVED = """module top; bit [3:0] x; bit en, clk;
  covergroup cg; coverpoint x { bins a = {1}; bins t = (1 => 2[*2:3]) iff (en); bins r = (3[*2]);
    ignore_bins it = (3 => 4); bins d = default; } endgroup
  covergroup ck @(posedge clk); coverpoint x { bins a = {1} iff (en); bins t = (1 => 2) iff (en); } endgroup
  cg c = new; ck k = new;
  initial begin x = 1; en = 1; c.sample(); clk = 1; end
endmodule
"""

# Saved SIR that the verifier rejects: (marker, occurrence, replacements of
# the constant operands after the marker in its instruction, message).
REJECTED = [
    ("transition bin", 0, {5: 0}, "invalid coverage bin group"),
    ("transition bin", 0, {5: 4}, "invalid coverage bin group"),
    ("transition bin", 0, {4: 3}, "invalid coverage bin group"),
    ("transition bin", 0, {3: 9}, "invalid coverage bin group"),
    ("transition bin", 1, {5: 1, 6: 1}, "invalid coverage bin group"),
    ("ignored transition", 0, {3: 1}, "invalid coverage bin group"),
    ("transition bin", 0, {0: 1}, "coverage bin guard indices must be dense"),
    ("default bin", 0, {2: (5, 8)}, "coverage bounds require known constants of the point type"),
    ("value", 0, {0: 2}, "invalid coverage sample value"),
]


def constant(dump, value, width):
    """Append a U2 constant to the constant table; return the dump and its id."""
    start = dump.index("constants=[") + len("constants=[")
    depth, i = 1, start
    while depth:
        depth += {"[": 1, "]": -1}.get(dump[i], 0)
        i += 1
    count = dump.count("constant{type=", start, i - 1)
    text = (f"constant{{type=type{{kind=U2;width={width};detail=none;object=none;readOnlyRef=false;}};"
            f"aWords=[{value}];bWords=[];bytes=\"\";}}")
    return dump[:i - 1] + ("," if count else "") + text + dump[i - 1:], count


def check_saved(exe, work):
    source = work / "saved.sv"
    source.write_text(SAVED)
    dump = run(exe, work, "--dump-sir=1", source.name).stdout
    (work / "saved.sir").write_text(dump)
    run(exe, work, "--load-sir=saved.sir")
    for marker, occurrence, replacements, message in REJECTED:
        text, identities = dump, {}
        for index, value in replacements.items():
            value, width = value if isinstance(value, tuple) else (value, 32)
            text, identities[index] = constant(text, value, width)
        at = -1
        for _ in range(occurrence + 1):
            at = text.index(f'text{{text="{marker}";}}', at + 1)
        end = text.index("];", at)
        tokens = []
        position = at
        while (position := text.find("const{id=", position + 1, end)) != -1:
            tokens.append((position, text.index("}", position) + 1))
        for index in sorted(replacements, reverse=True):
            a, b = tokens[index]
            text = text[:a] + f"const{{id={identities[index]};}}" + text[b:]
        path = work / "rejected.sir"
        path.write_text(text)
        result = run(exe, work, "--load-sir=" + path.name, code=None)
        assert result.returncode and message in result.stderr, (marker, replacements, result.stderr)
    at = dump.index('text{text="guards";}')
    path = work / "rejected.sir"
    path.write_text(dump[:at] + 'text{text="guardz";}' + dump[at + len('text{text="guards";}'):])
    result = run(exe, work, "--load-sir=" + path.name, code=None)
    assert result.returncode and "clocked coverage needs a binding for each bin guard" in result.stderr, \
        result.stderr


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kirimasim", required=True, type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        check(args.kirimasim.resolve(), Path(directory))
        check_diagnostics(args.kirimasim.resolve(), Path(directory))
        check_saved(args.kirimasim.resolve(), Path(directory))
