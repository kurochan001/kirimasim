#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Run the matrix of tools/gen_coverage_cross_forms.py (19.6) on both tiers,
from source and from saved SIR, and compare the cross counts of the coverage
file and the instance queries of each cell with its model; then run each
cell that hits an illegal cross bin alone and check the error and the counts
before it."""

import argparse
import importlib.util
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location("cross_forms",
                                              ROOT / "tools/gen_coverage_cross_forms.py")
gen = importlib.util.module_from_spec(spec)
spec.loader.exec_module(gen)


def run(exe, work, *args, code=0):
    result = subprocess.run([exe, *args], cwd=work, capture_output=True, text=True, timeout=900)
    assert code is None or result.returncode == code, (args, result.returncode,
                                                       result.stderr[-4000:])
    return result


def counts(path):
    """The hits of each cell's cross, in bin order."""
    doc = json.loads(path.read_text())
    names = {tuple(i["id"]): i["type"].split(".")[-1].removeprefix("cg_") for i in doc["instances"]}
    out = {name: [] for name in names.values()}
    for row in doc["points"]:
        if row["kind"] == "cross-bin":
            out[names[tuple(row["instance"])]].append(row["hits"])
    return out


def queries(stdout):
    out = {}
    for line in stdout.splitlines():
        m = re.fullmatch(r"Q (\S+) (\d+) (\d+)", line.strip())
        if m:
            out[m.group(1)] = (int(m.group(2)), int(m.group(3)))
    return out


def check(exe, work):
    cells = gen.cells()
    expected = {c.name: gen.expected(c) for c in cells}
    text, _ = gen.design(cells)
    source = work / "cross.sv"
    source.write_text(text)
    saved = work / "cross.sir"
    saved.write_text(run(exe, work, "--dump-sir=1", source.name).stdout)
    for label, args in [("vm", ["--tier=vm", source.name]),
                        ("native", ["--tier=native", source.name]),
                        ("saved_vm", ["--tier=vm", "--load-sir=" + saved.name]),
                        ("saved_native", ["--tier=native", "--load-sir=" + saved.name])]:
        result = run(exe, work, f"--coverage={label}.json", *args)
        got = counts(work / f"{label}.json")
        wrong = [(name, got[name], e["hits"]) for name, e in expected.items()
                 if got[name] != e["hits"]]
        assert not wrong, (label, len(wrong), wrong[:4])
        asked = queries(result.stdout)
        wrong = [(name, asked.get(name), (e["covered"], e["total"]))
                 for name, e in expected.items()
                 if asked.get(name) != (e["covered"], e["total"])]
        assert not wrong, (label, "queries", len(wrong), wrong[:6])
    # Merging adds cross rows as it adds the others (ASSERTION_COVERAGE_SPEC,
    # "Merging functional coverage").
    tool = [sys.executable, str(ROOT / "tools/merge_coverage.py")]
    subprocess.run([*tool, "-o", "merged.json", "vm.json", "native.json"], cwd=work, check=True)
    merged = counts(work / "merged.json")
    for name, e in expected.items():
        assert merged[name] == [2 * h for h in e["hits"]], name
    for cell in gen.error_cells():
        e = gen.expected(cell)
        assert e["error"] == cell.error_at, (cell.name, e["error"])
        text, where = gen.design([cell], report=False)
        source = work / f"{cell.name}.sv"
        source.write_text(text)
        for tier in ("vm", "native"):
            result = run(exe, work, f"--tier={tier}", f"--coverage={cell.name}.json", source.name,
                         code=2)
            errors = [line for line in result.stderr.splitlines() if ": error:" in line]
            assert len(errors) == 1 and "illegal coverage bin 'e' matched" in errors[0] and \
                where.get(int(errors[0].split(":")[1])) == cell.name, (cell.name, tier, errors)
            got = counts(work / f"{cell.name}.json")[cell.name]
            assert got == e["hits"], (cell.name, tier, got, e["hits"])


# Forms with a positioned diagnostic: (cross body, message). The marker
# /*@*/ stands just before the column of the diagnostic.
DIAGNOSTICS = [
    ("bins s = xy with (cx > cy) matches /*@*/0;",
     "error: a matches count must be a positive integer or $ (19.6.1.2)"),
    ("bins s = xy with (cx > cy) matches /*@*/-2;",
     "error: a matches count must be a positive integer or $ (19.6.1.2)"),
    # slang reports it itself (slang ee345d42).
    ("bins s = binsof(/*@*/cz);",
     "error: binsof target coverpoint 'cz' is not one of the items of the enclosing cross"),
    ("ignore_bins s = binsof(cx) iff (/*@*/en);", "error: unsupported: an ignore bin with iff"),
    ("bins s = binsof(cx) intersect {/*@*/[5 +/- 1]};",
     "error: unsupported: coverage tolerance range"),
]
# The same, in a covergroup that a class embeds, where a bin may read a
# constant of the class (19.5, 8.19); kirimasim does not evaluate such a
# constant yet.
CLASS_DIAGNOSTICS = [
    ("bins s = xy with (/*@*/cx > q.size());",
     "error: unsupported: a with clause that is not a constant function of the cross items"),
    ("bins s = /*@*/CrossQueueType'(q);",
     "error: unsupported: a cross bin set expression that is not constant"),
]


def check_diagnostics(exe, work):
    points = ("  covergroup cg; cx: coverpoint x; cy: coverpoint y; cz: coverpoint en;\n"
              "  xy: cross cx, cy { ")
    module = ("module top; bit [3:0] x, y; bit en; int q[$]; int w0, w1, w2, w3;\n" + points,
              " } endgroup cg c = new;\nendmodule\n")
    embedded = ("module top; class box; bit [3:0] x, y; bit en; const int q[$] = '{1};\n" + points,
                " } endgroup function new(); cg = new; endfunction endclass box b = new;\n"
                "endmodule\n")
    for (prefix, tail), cases in ((module, DIAGNOSTICS), (embedded, CLASS_DIAGNOSTICS)):
        for body, message in cases:
            line = prefix.splitlines()[-1] + body
            column = line.index("/*@*/") + 1
            source = work / "diagnostic.sv"
            source.write_text(prefix + body.replace("/*@*/", "") + tail)
            result = run(exe, work, source.name, code=2)
            lines = [s for s in result.stderr.splitlines() if ": error: " in s]
            assert lines == [f"diagnostic.sv:3:{column}: {message}" +
                             (" (not implemented yet)" if "unsupported" in message else "")], \
                (body, lines)
    # A cross with bins of its own over more than 2^20 tuples: 64^4 automatic bins.
    source = work / "diagnostic.sv"
    source.write_text("module top; int w0, w1, w2, w3;\n  covergroup cg; c0: coverpoint w0; "
                      "c1: coverpoint w1; c2: coverpoint w2; c3: coverpoint w3;\n"
                      "  big: cross c0, c1, c2, c3 { bins b = binsof(c0) intersect {0}; } endgroup "
                      "cg c = new;\nendmodule\n")
    result = run(exe, work, source.name, code=2)
    lines = [s for s in result.stderr.splitlines() if ": error: " in s]
    assert lines == ["diagnostic.sv:3:3: error: unsupported: a cross with bins of its own over more "
                     "than 1048576 bin tuples (not implemented yet)"], lines


SAVED = """module top;
  bit [1:0] a, b, c; bit en;
  covergroup cg;
    pa: coverpoint a; pb: coverpoint b; pc: coverpoint c;
    x: cross pa, pb, pc { bins s = binsof(pa) intersect {1} iff (en);
      ignore_bins i = binsof(pb) intersect {2}; illegal_bins e = binsof(pc) intersect {3} iff (en); }
  endgroup
  cg h = new;
  initial begin a = 1; b = 1; c = 1; en = 1; h.sample(); end
endmodule
"""

# Saved SIR that the verifier rejects: (marker, occurrence, replacements of
# the constant operands after the marker in its instruction, message). The
# box of `s` holds [1:1] x [0:3] x [0:3]: operands 2 to 10.
REJECTED = [
    ("cross bin", 0, {7: 4}, "invalid coverage bins or cross targets"),
    ("cross bin", 0, {3: 2}, "invalid coverage bin group"),
    ("cross bin", 0, {0: 1}, "coverage bin guard indices must be dense"),
    ("cross points", 0, {1: 1}, "invalid coverage bins or cross targets"),
    ("cross points", 0, {0: 2}, "invalid coverage bin group"),
    ("illegal cross", 0, {3: 3, 4: 5}, "invalid coverage bins or cross targets"),
    ("guards", 0, {0: 3}, "invalid coverage cross guards"),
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
            text, identities[index] = constant(text, value, 32)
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


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kirimasim", required=True, type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        check(args.kirimasim.resolve(), Path(directory))
        check_diagnostics(args.kirimasim.resolve(), Path(directory))
        check_saved(args.kirimasim.resolve(), Path(directory))
