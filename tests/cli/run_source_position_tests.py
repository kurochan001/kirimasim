#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Runs the matrix of source positions in macro expansions and included
text that tools/gen_source_position_matrix.py generates (its docstring
gives the rule and the axes).

For each design, from a copy in a temporary directory:
- the saved SIR (--dump-sir=1, with code coverage) has a source table
  that names each file of the design that holds lowered text once, and
  no other; every position in it with a line has a column, and every
  position on a line that invokes a macro has the invocation's column;
- the run on the VM writes a coverage file whose rows of every kind lie
  in the table, are at the expected file, line and column, and on a
  line that invokes a macro have the invocation's column; the failure
  message of each immediate assertion names the expected file and line,
  each run-time warning the expected file, line and column; $display
  prints its text once;
- the run on tier 2 writes the same coverage file and prints the same.
"""

import argparse
from collections import Counter
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
DATA = HERE / "source_position"
CODE = "--code-coverage=line,branch"
LOC = re.compile(r"loc\{file=(\d+);line=(\d+);column=(\d+);\}")
ASSERTION = re.compile(r"^(\S+):(\d+): error: Assertion failed ")


def run(exe, work, *args):
    proc = subprocess.run([exe, *args], cwd=work, capture_output=True, text=True, timeout=120)
    return proc


def messages(stderr):
    return [line for line in stderr.splitlines() if not line.startswith("kirimasim: info:")]


def check_design(exe, work, design, warning):
    failures = []
    name = design["design"]

    def fail(what):
        what = f"{design['container']}: {what}"
        if what not in failures:
            failures.append(what)

    # Lines that invoke a macro: every position on them is the invocation's.
    expanded = {}
    anchors = {}
    for line in design["lines"]:
        key = (line["file"], line["line"])
        anchors[key] = {row["column"] for row in line["rows"]}
        if line["expanded"]:
            expanded[key] = line["rows"][0]["column"]

    saved = run(exe, work, "--dump-sir=1", CODE, name)
    if saved.returncode != 0:
        fail(f"--dump-sir=1 exit code {saved.returncode}: {saved.stderr[-2000:]}")
        return failures
    table = re.search(r"sources=\[([^\]]*)\]", saved.stdout)
    sources = json.loads("[" + table.group(1) + "]") if table else None
    if sources is None:
        fail("the saved SIR has no source table")
        return failures
    if len(set(sources)) != len(sources) or set(sources) != set(design["files"]):
        fail(f"source table {sources}, expected each of {sorted(design['files'])} once")
    for file, line, column in (map(int, m) for m in LOC.findall(saved.stdout)):
        if file >= len(sources):
            fail(f"SIR position {file}:{line}:{column} is outside the table")
        elif line and not column:
            fail(f"SIR position {sources[file]}:{line} has no column")
        elif (sources[file], line) in expanded and column != expanded[sources[file], line]:
            fail(f"SIR position {sources[file]}:{line}:{column}, expected column "
                 f"{expanded[sources[file], line]} of the invocation")

    proc = run(exe, work, "--tier=vm", "--coverage=vm.json", CODE, name)
    if proc.returncode != 0:
        fail(f"exit code {proc.returncode}: {proc.stderr[-2000:]}")
        return failures
    doc = json.loads((work / "vm.json").read_text(encoding="utf-8"))
    rows = {"points": doc["points"] + doc["unmeasured"], "directives": doc["directives"],
            "code": doc["code"]["points"] + doc["code"]["unmeasured"]}
    placed = {}  # (kind of row, key) -> the set of positions
    code = {}  # (file, line) -> Counter of (kind, arm, column)
    for kind, group in rows.items():
        for row in group:
            file, line, column = row["source"]
            if file >= len(sources):
                fail(f"{kind} row {row} is outside the table")
                continue
            at = (sources[file], line)
            if at in anchors and column not in anchors[at]:
                fail(f"{kind} row at {at[0]}:{line}:{column}, expected a column in "
                     f"{sorted(anchors[at])}: {row}")
            if kind == "points":
                placed.setdefault(("point", row["label"]), set()).add((*at, column))
            elif kind == "directives":
                placed.setdefault(("directive", row["name"].rsplit(".", 1)[-1]), set()).add(
                    (*at, column))
            else:
                code.setdefault(at, Counter())[row["kind"], row["arm"], column] += 1

    lines = messages(proc.stderr)
    assertions = Counter()
    warnings = Counter()
    for line in lines:
        m = ASSERTION.match(line)
        if m:
            assertions[m.group(1), int(m.group(2))] += 1
        elif line.endswith(": warning: " + warning):
            file, line_, column = line[:-len(": warning: " + warning)].rsplit(":", 2)
            warnings[file, int(line_), int(column)] += 1
    want_assertions, want_warnings, want_stdout = Counter(), Counter(), Counter()
    for line in design["lines"]:
        case = f"{line['construct']} {line['placement']} at {line['file']}:{line['line']}"
        at = (line["file"], line["line"])
        want_code = Counter()
        for row in line["rows"]:
            what, key, column = row["what"], row["key"], row["column"]
            if what in ("point", "directive"):
                got = placed.get((what, key))
                if got != {(*at, column)}:
                    fail(f"{case}: {what} {key} at {sorted(got or [])}, expected "
                         f"{at[0]}:{at[1]}:{column}")
            elif what in ("line", "branch"):
                want_code[what, key, column] += 1
            elif what == "assertion":
                want_assertions[at] += 1
            elif what == "warning":
                want_warnings[(*at, column)] += 1
            elif what == "stdout":
                want_stdout[key] += 1
        missing = want_code - code.get(at, Counter())
        if missing:
            fail(f"{case}: code rows {sorted(missing)} missing; found "
                 f"{sorted(code.get(at, Counter()))}")
    if assertions != want_assertions:
        fail(f"assertion messages {sorted(assertions.items())}, expected "
             f"{sorted(want_assertions.items())}")
    if warnings != want_warnings:
        fail(f"warnings {sorted(warnings.items())}, expected {sorted(want_warnings.items())}")
    printed = Counter(line for line in proc.stdout.splitlines() if line.startswith("ctl_"))
    if printed != want_stdout:
        fail(f"standard output {sorted(printed.items())}, expected {sorted(want_stdout.items())}")

    native = run(exe, work, "--tier=native", "--cache-dir=cache", "--coverage=native.json", CODE,
                 name)
    if native.returncode != 0:
        fail(f"tier 2: exit code {native.returncode}: {native.stderr[-2000:]}")
    elif ((work / "native.json").read_bytes() != (work / "vm.json").read_bytes()
          or native.stdout != proc.stdout or messages(native.stderr) != lines):
        fail("tier 2 differs from the VM in its coverage file, standard output or messages")
    return failures


def check_byte_columns(exe, work):
    """SIR_SPEC 1, CLI 2.8 and coverage/1 use one-based source bytes (#279)."""
    for prefix, column in [("/*a*/ ", 7), ("/*あ*/ ", 9), ("/*😀*/ ", 10),
                           ("/*あ😀*/ ", 13), ("\t/*あ😀*/ ", 14)]:
        source = f"""module top;
  bit clk;
  covergroup cg with function sample(bit v);
{prefix}point: coverpoint v;
  endgroup
  cg samples = new;
{prefix}cover property (@(posedge clk) 1);
  initial begin
    samples.sample(1);
{prefix}$error("position");
    #1 clk = 1;
    #1 $finish;
  end
endmodule
"""
        (work / "pos.sv").write_text(source, encoding="utf-8")
        (work / "bad.sv").write_text("module bad;\n  initial begin\n" + prefix +
                                     "@@@;\n  end\nendmodule\n", encoding="utf-8")
        bad = run(exe, work, "--result=bad.json", "bad.sv")
        assert bad.returncode == 2, bad.stderr
        error = json.loads((work / "bad.json").read_text())["first_error"]
        assert (error["file"], error["line"], error["column"]) == ("bad.sv", 3, column), error
        saved = run(exe, work, "--dump-sir=1", CODE, "pos.sv")
        assert saved.returncode == 0, saved.stderr
        (work / "pos.sir").write_text(saved.stdout, encoding="utf-8")
        for design in ("pos.sv", "--load-sir=pos.sir"):
            result = run(exe, work, CODE, "--result=run.json", "--coverage=cov.json", design)
            assert result.returncode == 0, result.stderr
            error = json.loads((work / "run.json").read_text())["first_error"]
            assert (error["file"], error["line"], error["column"]) == ("pos.sv", 10, column), error
            cov = json.loads((work / "cov.json").read_text())
            assert [r["source"] for r in cov["points"]] == [[0, 4, column]] * 2, cov
            assert [r["source"] for r in cov["directives"]] == [[0, 7, column]], cov
            assert [0, 10, column] in [r["source"] for r in cov["code"]["points"]], cov

    # A runtime position may lack a column. Code points require complete
    # positions, so exercise the line-only case without instrumentation.
    saved = run(exe, work, "--dump-sir=1", "pos.sv")
    assert saved.returncode == 0, saved.stderr
    line_only = saved.stdout.replace("line=10;column=14;", "line=10;column=0;")
    assert line_only != saved.stdout
    (work / "line.sir").write_text(line_only, encoding="utf-8")
    result = run(exe, work, "--result=line.json", "--load-sir=line.sir")
    assert result.returncode == 0, result.stderr
    error = json.loads((work / "line.json").read_text())["first_error"]
    assert error["file"] == "pos.sv" and error["line"] == 10 and "column" not in error, error


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--kirimasim", type=Path, required=True)
    exe = parser.parse_args().kirimasim.resolve()
    expected = json.loads((DATA / "expected.json").read_text(encoding="utf-8"))
    failures = []
    cases = 0
    with tempfile.TemporaryDirectory() as directory:
        work = Path(directory)
        check_byte_columns(exe, work)
        for path in DATA.iterdir():
            if path.suffix in (".sv", ".svh"):
                shutil.copy(path, work / path.name)
        for design in expected["designs"]:
            cases += len(design["lines"])
            failures += check_design(exe, work, design, expected["warning"])
    for failure in failures:
        print("FAIL: " + failure, file=sys.stderr)
    print(f"source positions: {cases} placements of {len(expected['designs'])} designs, "
          f"{len(failures)} failures")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
