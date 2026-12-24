#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Generate the matrix of asynchronous aborts, accept_on and reject_on (IEEE
1800-2023 16.12.14; P16 M6, docs/notes/p16-m6-aborts-recursion-proposal.md) in
tests/suite/proc/.

  tools/gen_sva_abort_matrix.py           # writes the files
  tools/gen_sva_abort_matrix.py --check   # exit 1 if a file differs

Each cell is one property on the clocks c and d. The trace is a list of time
steps. Only every second one may have ticks, and the data change in all of
them by nonblocking assignments, so that a condition can hold between two
ticks, at a tick, or in a single time step.

What the property gives comes from tools/sva_oracle.py: the program without
clocks (F.5.1) evaluated at every time step, with the condition of an
asynchronous abort read at each of them. An attempt begins at each tick of c.
The counters of the cells go to tests/cli/sva_abort_counts.json.
"""
import argparse
import json
import random
import sys
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import sva_oracle  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "tests/suite/proc"
CLI = ROOT / "tests/cli"
PREFIX = "sva_abort_"
VERSION = 1
STEPS = 72
DATA = ["a", "b", "x", "y"]  # predicates 0 to 3; 4 is a || b
OWN = 5  # the first predicate of a cell's own columns

A, B, X, Y, AB = "(b 0)", "(b 1)", "(b 2)", "(b 3)", "(b 4)"


class Run:
    """A trace: the clocks that tick at each time step, the sampled data, a
    number and whether the attempts are disabled."""

    def __init__(self, name, disable=False):
        rng = random.Random(zlib.crc32(name.encode()))
        self.ticks, self.rows, self.numbers = [], [], []
        held = [False, False]
        for t in range(STEPS):
            now = set()
            if t % 2 == 0:
                now = {k for k, often in ((0, 0.7), (1, 0.5)) if rng.random() < often}
            self.ticks.append(now)
            held = [rng.random() < (0.45 if on else 0.14) for on in held]
            a, b = (rng.random() < 0.65 for _ in range(2))
            self.rows.append([a, b, *held, a or b])
            self.numbers.append(rng.randrange(4))
        self.disable = [False] * STEPS
        if disable:
            for t in rng.sample(range(4, STEPS - 2), 5):
                self.disable[t] = True

    def before(self, clock, t):
        """The last tick of a clock before a time step."""
        return next((s for s in range(t - 1, -1, -1) if clock in self.ticks[s]), None)


def past(col, clock):
    def column(run):
        ticks = (run.before(clock, t) for t in range(STEPS))
        return [t is not None and run.rows[t][col] for t in ticks]
    return column


def rose(col, clock):
    return lambda run: [run.rows[t][col] and not old
                        for t, old in enumerate(past(col, clock)(run))]


# Each form: name, SystemVerilog, the program, and its own columns. ABORT, @c
# and @d are written in full below, and so is OTHER, the abort of the other
# kind. A sequence as a property is weak in an assertion (16.12.2).
FORMS = [
    ("sequence", "@c ABORT (x) (a ##1 b[*2])", f"(ABORT 2 (weak (delay 1 1 {A} (rep 2 2 {B}))))"),
    ("overlap", "@c a |-> ABORT (x) (b ##1 a)", f"(ovl {A} (ABORT 2 (weak (delay 1 1 {B} {A}))))"),
    # The operand begins at the next time step (F.5.1).
    ("nonoverlap", "@c a |=> ABORT (x) b", f"(novl {A} (ABORT 2 (weak {B})))"),
    ("nonoverlap_longer", "@c a ##1 b |=> ABORT (x) (b[*1:2] ##1 a)",
     f"(novl (delay 1 1 {A} {B}) (ABORT 2 (weak (delay 1 1 (rep 1 2 {B}) {A}))))"),
    ("followed", "@c a #-# ABORT (x) (b ##1 a)", f"(fol {A} (ABORT 2 (weak (delay 1 1 {B} {A}))))"),
    ("nonoverlap_followed", "@c a #=# ABORT (x) (b ##1 a)",
     f"(nfol {A} (ABORT 2 (weak (delay 1 1 {B} {A}))))"),
    ("around_implication", "@c ABORT (x) (a |=> b ##1 a)",
     f"(ABORT 2 (novl {A} (weak (delay 1 1 {B} {A}))))"),
    ("not", "@c not (ABORT (x) (a ##1 b))", f"(not (ABORT 2 (weak (delay 1 1 {A} {B}))))"),
    ("and", "@c a |=> (ABORT (x) (b ##1 a)) and (b ##2 b)",
     f"(novl {A} (pand (ABORT 2 (weak (delay 1 1 {B} {A}))) (weak (delay 2 2 {B} {B}))))"),
    ("or", "@c a |=> (ABORT (x) (b ##1 a)) or (b ##2 b)",
     f"(novl {A} (por (ABORT 2 (weak (delay 1 1 {B} {A}))) (weak (delay 2 2 {B} {B}))))"),
    ("implies", "@c (ABORT (x) (a ##1 b)) implies (b ##2 a)",
     f"(implies (ABORT 2 (weak (delay 1 1 {A} {B}))) (weak (delay 2 2 {B} {A})))"),
    ("iff", "@c (ABORT (x) (a ##1 b)) iff (b ##2 a)",
     f"(iff (ABORT 2 (weak (delay 1 1 {A} {B}))) (weak (delay 2 2 {B} {A})))"),
    ("if_else", "@c if (a) ABORT (x) (b ##1 a) else (b ##1 b)",
     f"(ifelse 0 (ABORT 2 (weak (delay 1 1 {B} {A}))) (weak (delay 1 1 {B} {B})))"),
    ("nexttime", "@c nexttime [2] (ABORT (x) b)", f"(next 2 (ABORT 2 (weak {B})))"),
    # These begin at the next tick, and their operand not before (F.5.1).
    ("later_nexttime", "@c a |=> nexttime [0] (ABORT (x) b)",
     f"(novl {A} (next 0 (ABORT 2 (weak {B}))))"),
    ("later_always", "@c a |=> always (ABORT (x) (a || b))",
     f"(novl {A} (always 0 $ (ABORT 2 (weak {AB}))))"),
    ("later_until", "@c a |=> (ABORT (x) (a || b)) until (ABORT (y) (a ##1 b))",
     f"(novl {A} (until (ABORT 2 (weak {AB})) (ABORT 3 (weak (delay 1 1 {A} {B})))))"),
    ("around_nexttime", "@c ABORT (x) nexttime [2] b", f"(ABORT 2 (next 2 (weak {B})))"),
    ("around_always", "@c ABORT (x) always (a || b)", f"(ABORT 2 (always 0 $ (weak {AB})))"),
    ("always", "@c always (a |=> ABORT (x) (a || b))",
     f"(always 0 $ (novl {A} (ABORT 2 (weak {AB}))))"),
    ("around_eventually", "@c ABORT (x) s_eventually (a && b && y)",
     "(ABORT 2 (sevent 0 $ (weak (b 5))))"),
    ("until", "@c (a || b) until (ABORT (x) (a ##1 b))",
     f"(until (weak {AB}) (ABORT 2 (weak (delay 1 1 {A} {B}))))"),
    ("around_until", "@c ABORT (x) ((a || b) until (a && b && y))",
     f"(ABORT 2 (until (weak {AB}) (weak (b 5))))"),
    # The outermost abort whose condition holds in a time step decides.
    ("nested", "@c ABORT (x) OTHER (y) (a ##1 b ##1 a)",
     f"(ABORT 2 (OTHER 3 (weak (delay 1 1 (delay 1 1 {A} {B}) {A}))))"),
    ("nested_same_condition", "@c ABORT (x) OTHER (x) (a ##1 b ##1 a)",
     f"(ABORT 2 (OTHER 2 (weak (delay 1 1 (delay 1 1 {A} {B}) {A}))))"),
    ("nested_later", "@c ABORT (x) (a |=> OTHER (y) (b ##1 a))",
     f"(ABORT 2 (novl {A} (OTHER 3 (weak (delay 1 1 {B} {A})))))"),
    ("around_sync", "@c ABORT (x) sync_OTHER (y) (a ##1 b ##1 a)",
     f"(ABORT 2 (sOTHER 3 (weak (delay 1 1 (delay 1 1 {A} {B}) {A}))))"),
    ("in_sync", "@c sync_OTHER (y) ABORT (x) (a ##1 b ##1 a)",
     f"(sOTHER 3 (ABORT 2 (weak (delay 1 1 (delay 1 1 {A} {B}) {A}))))"),
    # On two clocks (16.13).
    ("clock_inside", "@c a |=> ABORT (x) @d b ##1 a",
     f"(novl {A} (ABORT 2 (clk 1 (weak (delay 1 1 {B} {A})))))"),
    ("clock_outside", "@c a |=> @d ABORT (x) (b ##1 @c a)",
     f"(novl {A} (clk 1 (ABORT 2 (weak (delay 1 1 {B} (clk 0 {A}))))))"),
    ("clock_antecedent", "@c a ##1 @d b |=> ABORT (x) @c b",
     f"(novl (delay 1 1 {A} (clk 1 {B})) (clk 1 (ABORT 2 (clk 0 (weak {B})))))"),
    ("clocks_around", "@c ABORT (x) ((a |=> @d b) and (b |=> a))",
     f"(ABORT 2 (pand (novl {A} (clk 1 (weak {B}))) (novl {B} (weak {A}))))"),
    # Sequence methods (16.13.5, 16.13.6): 6 and 7 are the columns METHODS.
    ("triggered", "@c a |=> ABORT (x) (s.triggered ##1 b)",
     f"(novl {A} (ABORT 2 (weak (delay 1 1 (b 6) {B}))))"),
    ("matched", "@c a |=> ABORT (x) (m.matched ##1 b)",
     f"(novl {A} (ABORT 2 (weak (delay 1 1 (b 7) {B}))))"),
]
SEQUENCES = ["sequence s; @c a ##1 b; endsequence", "sequence m; @d a ##1 b; endsequence"]


def end_points(run, clock):
    """The time steps in which a ##1 b on a clock has a match."""
    text, made = sva_oracle.rewrite_clocks(f"(clk {clock} (delay 1 1 {A} {B}))", OWN)
    ends = {r["tick"] for r in sva_oracle.evaluate(
        text, sva_oracle.clocked_trace(run.rows, run.ticks, made))}
    return [t in ends for t in range(STEPS)]


def matched(run):
    """`m.matched` at the ticks of c: a match at or after the last one."""
    ends = end_points(run, 1)
    return [0 in now and any(ends[run.before(0, t) or 0:t]) for t, now in enumerate(run.ticks)]


METHODS = [lambda run: end_points(run, 0), matched]
ALL = [lambda run: [r[0] and r[1] and r[3] for r in run.rows], *METHODS]

# The condition: any expression over sampled values, and the functions that
# name their clock, which look back from the time step (16.9.3).
CONDITIONS = [
    ("expression", "x && !y", lambda run: [r[2] and not r[3] for r in run.rows]),
    ("number", "n == 2", lambda run: [n == 2 for n in run.numbers]),
    ("sampled", "$sampled(x)", lambda run: [r[2] for r in run.rows]),
    ("past", "$past(x, 1, , @(posedge c)) && y",
     lambda run: [old and r[3] for old, r in zip(past(2, 0)(run), run.rows)]),
    ("rose", "$rose(x, @(posedge d))", rose(2, 1)),
]


def written(text, abort):
    other = {"accept_on": "reject_on", "reject_on": "accept_on"}[abort]
    for name, full in (("ABORT", abort), ("OTHER", other), ("@c ", "@(posedge c) "),
                       ("@d ", "@(posedge d) ")):
        text = text.replace(name, full)
    return text


def program_of(text, abort):
    word = {"accept_on": "accept", "reject_on": "reject"}
    other = word["reject_on" if abort == "accept_on" else "accept_on"]
    return (text.replace("sOTHER", other).replace("OTHER", "a" + other)
            .replace("ABORT", "a" + word[abort]))


def evaluate(program, run, columns=(), items=None, over=None):
    """The oracle's results for the attempts, which begin at the ticks of c.
    `items` are, by item, the local variables it writes and the function that
    gives their values, and `over` the predicates that read them, by number."""
    rows = [list(row) for row in run.rows]
    for column in columns:
        for row, value in zip(rows, column(run)):
            row.append(value)
    over = over or {}
    width = max([len(rows[0]) - 1, *over]) + 1
    for row in rows:
        row += [False] * (width - len(row))
    text, made = sva_oracle.rewrite_clocks(program, width)
    trace = sva_oracle.clocked_trace(rows, run.ticks, made)
    more = {}
    if items is not None:
        predicates = {}
        for k, (kind, clock, *which) in enumerate(made, width):
            if which and which[0] in over:
                predicates[k] = (lambda t, L, det, c=clock, f=over[which[0]], want=kind == "on":
                                 c in run.ticks[t] and bool(f(run, t, L)) == want)
        more = {"predicates": predicates,
                "items": {k: lambda t, L, det, f=f, to=to: dict(zip(to, f(run, t, L)))
                          for k, (to, f) in items.items()},
                "assigns": {k: to for k, (to, f) in items.items()}}
    results = sva_oracle.evaluate(text, trace, run.disable, **more)
    return [r for r in results if r["outcome"] != "calls" and 0 in run.ticks[r["start"]]]


def design(name, about, clauses, generator, checks, run):
    rows = []
    for now, row, number, off in zip(run.ticks, run.rows, run.numbers, run.disable):
        bits = [off, 0 in now, 1 in now, *row[:4]]
        rows.append("9'b" + "".join("1" if v else "0" for v in bits) + f"{number:02b}")
    lines = [", ".join(rows[i:i + 6]) for i in range(0, len(rows), 6)]
    return "\n".join([
        "/*", f":name: {name}", f":description: {about}, against the Annex F oracle",
        ":tags: proc assert", ":type: simulation", f":lrm: 1800-2023 {clauses}",
        ":oracle: spec", ":spec_check: ai", ":fourstate: no", ":nondeterministic: no",
        f":generator: {generator}", ":top_module: top",
        f":expected_stdout: @{name}.expected", "*/",
        "module top;", "  bit c, d, a, b, x, y, off;", "  bit [1:0] n;", "  int t;",
        *("  " + line for line in checks),
        "  initial begin",
        f"    automatic bit [8:0] trace [{len(rows)}] = '{{",
        *("      " + line + "," for line in lines[:-1]), "      " + lines[-1] + "};",
        "    {a, b, x, y, n} = trace[0][5:0];",
        "    foreach (trace[i]) begin",
        "      #1 t = i; off = trace[i][8];",
        "      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];",
        "      d <= trace[i][6]; c = trace[i][7];", "    end", "  end", "endmodule"]) + "\n"


def cell(name, about, text, declared, program, *, clauses="16.12.14 F.5.1 F.5.3.1",
         generator=None, columns=(), items=None, over=None, directive="assert property",
         disable=False, exact=True):
    """The files of one property, and its counters."""
    run = Run(name, disable)
    results = evaluate(program, run, columns, items, over)
    lines = [(r["tick"], r["start"], "fail" if r["outcome"] == "fail" else "pass")
             for r in results if r["outcome"] in ("pass", "vacuous", "fail")]
    if directive == "cover property":
        lines = [line for line in lines if line[2] == "pass"]
    count = {"attempts": sum(0 in now for now in run.ticks)} | {
        key: sum(r["outcome"] == word for r in results)
        for key, word in (("successes", "pass"), ("vacuous", "vacuous"), ("failures", "fail"),
                          ("disabled", "disabled"), ("pending", "pending"))}
    checks = [*declared, f'{directive} ({text}) $display("%0d pass", t);']
    if directive != "cover property":
        checks.append('  else $display("%0d fail", t);')
    generator = generator or f"gen_sva_abort_matrix.py@{VERSION}"
    out = {name + ".sv": design(name, about, clauses, generator, checks, run),
           name + ".expected": "".join(f"{t} {word}\n" for t, _, word in sorted(lines))}
    return out, {name: {"program": program, **count}} if exact else {}


def cells():
    # The vacuity of until_with and of a range of ticks is not that of the
    # program they are rewritten to.
    for abort in ("accept_on", "reject_on"):
        def one(form, about, text, program, declared=(), **more):
            return cell(PREFIX + form + "_" + abort.removesuffix("_on"), about,
                        written(text, abort), [written(line, abort) for line in declared],
                        program_of(program, abort), **more)

        forms = {name: (text, program) for name, text, program in FORMS}
        for form, text, program in FORMS:
            declared = [line for line in SEQUENCES if line.split()[1][0] + "." in text]
            yield one(form, "an asynchronous abort in a property", text, program, declared,
                      columns=ALL)
        for form, condition, column in CONDITIONS:
            yield one("condition_" + form, "one form of the condition of an abort",
                      f"@c a |=> ABORT ({condition}) (b ##1 a)",
                      f"(novl {A} (ABORT {OWN} (weak (delay 1 1 {B} {A}))))", columns=[column])
        yield one("named", "an abort of a named property", "@c a |=> p(x, b ##1 a)",
                  forms["nonoverlap"][1].replace(f"(weak {B})", f"(weak (delay 1 1 {B} {A}))"),
                  ["property p(q, s); ABORT (q) s; endproperty"])
        yield one("local", "an abort around a use of a local variable", "p",
                  f"(novl (delay 0 0 {A} (assign 0)) (ABORT 2 (weak (delay 1 1 (b 5) (b 6)))))",
                  ["property p; bit [1:0] v; @c (a, v = n) |=> ABORT (x) (n != v) ##1 (n >= v); "
                   "endproperty"],
                  clauses="16.10 16.12.14 F.5.1",
                  items={0: ((0,), lambda run, t, L: (run.numbers[t],))},
                  over={5: lambda run, t, L: run.numbers[t] != L[0],
                        6: lambda run, t, L: run.numbers[t] >= L[0]})
        for form in ("overlap", "nonoverlap_longer", "around_implication"):
            text, program = forms[form]
            clock, rest = text.split(" ", 1)
            yield one("disable_" + form, "an abort beside a disable condition",
                      f"{clock} disable iff (off) {rest}", program, clauses="16.12 16.12.14 F.5.1",
                      disable=True)
        text, program = forms["nonoverlap_longer"]
        yield one("cover", "an abort in a property that is covered", text,
                  program.replace("(weak", "(strong"), directive="cover property",
                  clauses="16.12.14 16.14.3")
        yield one("assume", "an abort in an assumption", text, program,
                  directive="assume property", clauses="16.12.14 16.14.2")


def main(cells=cells, prefix=PREFIX, counts_file="sva_abort_counts.json", doc=__doc__):
    ap = argparse.ArgumentParser(description=doc.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    files, counts = {}, {}
    for out, count in cells():
        files |= {OUT / name: text for name, text in out.items()}
        counts |= count
    files[CLI / counts_file] = json.dumps(counts, indent=1, sort_keys=True) + "\n"
    stale = set(OUT.glob(prefix + "*")) - files.keys()
    for path, text in files.items():
        if not path.exists() or path.read_text(encoding="utf-8") != text:
            stale.add(path)
            if not args.check:
                path.write_text(text, encoding="utf-8")
    if args.check:
        for path in sorted(stale):
            print(f"out of date; run tools/{Path(sys.argv[0]).name}:", path.name, file=sys.stderr)
        return 1 if stale else 0
    for path in stale - files.keys():
        path.unlink()
    return 0


if __name__ == "__main__":
    sys.exit(main())
