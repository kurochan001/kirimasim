#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Generate the matrix of the functions of the next global tick (IEEE
1800-2023 16.9.4; P16 M5, docs/notes/p16-m5-several-clocks-proposal.md) in
tests/suite/proc/.

  tools/gen_sva_future_matrix.py           # writes the files
  tools/gen_sva_future_matrix.py --check   # exit 1 if a file differs

Each cell is one property that reads $future_gclk, $rising_gclk,
$falling_gclk, $steady_gclk or $changing_gclk. The trace is a list of time
steps, at each of which the global clock g and the clocks c and d of the
property may tick. How c is related to g is one more axis:

  global  the clock of the property is $global_clock
  subset  c ticks with some of the ticks of g, after it
  late    each ticks on its own, and in a common time step c ticks after g,
          by a nonblocking assignment
  early   the same with g after c

What the property gives comes from tools/sva_oracle.py. This script computes
the functions from the trace, as columns that the oracle reads: the next
global tick is the first one in a later time step. The action of an attempt
runs at the global tick after the tick that decides it, so a line has the
number of that time step. After the last global tick nothing is decided: the
attempts that begin there are pending. The counters of the cells go to
tests/cli/sva_future_counts.json.
"""
import argparse
import json
import random
import sys
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import gen_sva_multiclock_matrix as clocks  # noqa: E402
import sva_oracle  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "tests/suite/proc"
COUNTS = ROOT / "tests/cli/sva_future_counts.json"
PREFIX = "sva_future_"
VERSION = 1
STEPS = 56
RELATIONS = ("global", "subset", "late", "early")
CLOCK = {"global": "@$global_clock"}


class Run:
    """A trace: the clocks that tick at each time step (0 is c and 1 is d),
    the global ticks, the sampled b, a and v, and the disable condition."""

    def __init__(self, name, relation, disable):
        rng = random.Random(zlib.crc32(name.encode()))
        self.relation = relation
        self.ticks, self.globals, self.data = [], [], []
        for _ in range(STEPS):
            tick = rng.random() < (0.75 if relation in ("global", "subset") else 0.5)
            own = {"global": tick, "subset": tick and rng.random() < 0.7}.get(
                relation, rng.random() < 0.6)
            self.globals.append(tick)
            self.ticks.append(({0} if own else set()) | ({1} if rng.random() < 0.5 else set()))
            digits = "".join(rng.choice("0011xz" if rng.random() < 0.5 else "01") for _ in "avv")
            self.data.append((rng.random() < 0.7, digits[0], digits[1:]))
        # Two ticks of c at the end wait for a global tick that never comes.
        self.end = max(t for t in range(STEPS - 3) if self.globals[t])
        if relation == "global":
            self.end = max(t for t in range(STEPS) if self.globals[t])
        else:
            for t in range(self.end + 1, STEPS):
                self.globals[t] = False
                self.ticks[t].discard(0)
                if relation != "subset" and t > STEPS - 3:
                    self.ticks[t].add(0)
        self.disable = [False] * STEPS
        if disable:
            for t in rng.sample(range(4, self.end), 7):
                self.disable[t] = True

    def next(self, t):
        return next(u for u in range(t + 1, STEPS) if self.globals[u])

    def column(self, function):
        """A predicate of the values at a tick of c, at the next global one and
        at the tick of c before it, or before all of them the initial ones."""
        out, before = [], (False, "x", "xx")
        for t in range(self.end):
            out.append(function(self.data[t], self.data[self.next(t)], before))
            if 0 in self.ticks[t]:
                before = self.data[t]
        return out

    def cut(self):
        """The part that the last global tick decides, for the oracle."""
        class Part:
            ticks, disable = self.ticks[:self.end], self.disable[:self.end]
            rows = [[row[0], row[1] == "1"] for row in self.data[:self.end]]
            numbers = [0] * self.end
        return Part


def binary(op, left, right):
    return "x" if left in "xz" or right in "xz" else str(int(op(int(left), int(right))))


def turns(bit, value):
    """From anything but `value` to it."""
    return lambda now, then, _: now[bit][-1] != value and then[bit][-1] == value


# Each: name, SystemVerilog, and its value from (b, a, v) now, at the next
# global tick and at the tick of the property before. Only 1 is true of a
# 4-state value.
FUNCTIONS = [
    ("future", "$future_gclk(a)", lambda now, then, _: then[1] == "1"),
    ("future_not", "!$future_gclk(a)", lambda now, then, _: then[1] == "0"),
    ("future_vector", "$future_gclk(v) === 2'b01", lambda now, then, _: then[2] == "01"),
    ("future_select", "$future_gclk(v[1]) == v[0]",
     lambda now, then, _: binary(lambda x, y: x == y, then[2][0], now[2][1]) == "1"),
    ("future_expression", "$future_gclk(a ^ b)",
     lambda now, then, _: binary(lambda x, y: x != y, then[1], str(int(then[0]))) == "1"),
    ("future_now", "$future_gclk(a) && !$sampled(a)",
     lambda now, then, _: then[1] == "1" and now[1] == "0"),
    ("rising", "$rising_gclk(a)", turns(1, "1")),
    ("rising_vector", "$rising_gclk(v)", turns(2, "1")),
    ("falling", "$falling_gclk(a)", turns(1, "0")),
    ("falling_vector", "$falling_gclk(v)", turns(2, "0")),
    ("steady", "$steady_gclk(a)", lambda now, then, _: now[1] == then[1]),
    ("steady_vector", "$steady_gclk(v)", lambda now, then, _: now[2] == then[2]),
    ("changing", "$changing_gclk(a)", lambda now, then, _: now[1] != then[1]),
    ("changing_vector", "$changing_gclk({a, v})", lambda now, then, _: now[1:] != then[1:]),
    ("two", "$future_gclk(a) !== a || $steady_gclk(v)",
     lambda now, then, _: now[1] != then[1] or now[2] == then[2]),
    # Those of 16.9.3 count on the clock of the property.
    ("past", "$past(a) === $future_gclk(a)", lambda now, then, before: before[1] == then[1]),
    ("rose", "$rose(b) || $falling_gclk(b)",
     lambda now, then, before: now[0] and not before[0] or now[0] and not then[0]),
]

B, A, F, G = "(b 0)", "(b 1)", "(b 2)", "(b 3)"
CHANGING, FUTURE = "$changing_gclk(v)", "$future_gclk(b)"

# Each: name, SystemVerilog after the clock, with F and G for $changing_gclk(v)
# and $future_gclk(b), its declarations and its program.
CONTEXTS = [
    ("antecedent", "F |-> a", [], f"(ovl {F} (weak {A}))"),
    ("antecedent_next", "b ##1 F |=> a", [], f"(novl (delay 1 1 {B} {F}) (weak {A}))"),
    ("consequent_next", "b |=> F", [], f"(novl {B} (weak {F}))"),
    ("both", "F |=> G ##1 F", [], f"(novl {F} (weak (delay 1 1 {G} {F})))"),
    ("range", "b ##[1:2] F", [], f"(weak (delay 1 2 {B} {F}))"),
    ("repeat", "F[*1:2] ##1 a", [], f"(weak (delay 1 1 (rep 1 2 {F}) {A}))"),
    ("goto", "b |=> F[->1] ##1 b", [], f"(novl {B} (weak (delay 1 1 (goto 1 1 2) {B})))"),
    ("nonconsecutive", "b |=> F[=1] ##1 b", [], f"(novl {B} (weak (delay 1 1 (ncons 1 1 2) {B})))"),
    ("throughout", "b |-> F throughout (b ##[1:2] b)", [],
     f"(ovl {B} (weak (thru 2 (delay 1 2 {B} {B}))))"),
    ("intersect", "(F ##1 b) intersect (b ##1 G)", [],
     f"(weak (isect (delay 1 1 {F} {B}) (delay 1 1 {B} {G})))"),
    ("first_match", "first_match(b ##[1:2] F) |=> a", [],
     f"(novl (first (delay 1 2 {B} {F})) (weak {A}))"),
    ("strong", "strong(b ##1 F)", [], f"(strong (delay 1 1 {B} {F}))"),
    ("not", "not (b ##1 F)", [], f"(not (weak (delay 1 1 {B} {F})))"),
    ("and", "(b ##1 F) and (a |-> G)", [],
     f"(pand (weak (delay 1 1 {B} {F})) (ovl {A} (weak {G})))"),
    ("or", "(b |=> F) or (a |-> G)", [], f"(por (novl {B} (weak {F})) (ovl {A} (weak {G})))"),
    ("if", "if (F) b else a", [], f"(ifelse 2 (weak {B}) (weak {A}))"),
    ("nexttime", "nexttime F", [], f"(next 1 (weak {F}))"),
    ("s_always", "s_always [0:1] (F || G)", [], f"(salways 0 1 (weak (b 4)))"),
    ("until", "b s_until F", [], f"(suntil (weak {B}) (weak {F}))"),
    ("eventually", "s_eventually F", [], f"(sevent 0 $ (weak {F}))"),
    ("abort", "sync_accept_on (F) (b |=> a)", [], f"(accept 2 (novl {B} (weak {A})))"),
    ("reject", "sync_reject_on (F) (b |=> b)", [], f"(reject 2 (novl {B} (weak {B})))"),
    ("named", "p(b, v)", ["property p(x, y); x |=> $changing_gclk(y); endproperty"],
     f"(novl {B} (weak {F}))"),
    ("sequence", "s |=> a", ["sequence s; F ##1 b; endsequence"],
     f"(novl (delay 1 1 {F} {B}) (weak {A}))"),
]


def written(text):
    return text.replace("F", CHANGING).replace("G", FUTURE)


def design(name, about, checks, run):
    rows = []
    for t, (b, a, v) in enumerate(run.data):
        bits = [run.disable[t], run.globals[t], 0 in run.ticks[t], 1 in run.ticks[t], b]
        rows.append("8'b" + "".join("1" if bit else "0" for bit in bits) + a + v)
    lines = [", ".join(rows[i:i + 7]) for i in range(0, len(rows), 7)]
    ticks = {"late": "g = trace[i][6]; c <= trace[i][5];",
             "early": "c = trace[i][5]; g <= trace[i][6];"}.get(
                 run.relation, "g = trace[i][6]; c = trace[i][5];")
    return "\n".join([
        "/*", f":name: {name}", f":description: {about}, against the Annex F oracle",
        ":tags: proc assert", ":type: simulation", ":lrm: 1800-2023 14.14 16.9.4 F.5",
        ":oracle: spec", ":spec_check: ai", ":fourstate: yes", ":nondeterministic: no",
        f":generator: gen_sva_future_matrix.py@{VERSION}", ":top_module: top",
        f":expected_stdout: @{name}.expected", "*/",
        "module top;", "  bit g, c, d, b, r;", "  logic a;", "  logic [1:0] v;", "  int t;",
        "  global clocking @(posedge g); endclocking",
        *("  " + line for line in checks),
        "  initial begin",
        f"    automatic logic [7:0] trace [{len(rows)}] = '{{",
        *("      " + line + "," for line in lines[:-1]), "      " + lines[-1] + "};",
        "    {b, a, v} = trace[0][3:0];",
        "    foreach (trace[i]) begin",
        "      #5 t = i; r = trace[i][7];",
        "      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];",
        f"      {ticks} #0 d = trace[i][4];",
        "      #5 {g, c, d} = 0;", "    end", "  end", "endmodule"]) + "\n"


def results_of(program, run, columns, local):
    """The oracle's results for the attempts that begin at a tick of c."""
    part = run.cut()
    if local is None:
        return clocks.evaluate(program, part, 0, [lambda _, c=c: run.column(c) for c in columns])
    # Predicate 5 reads the local variable, which item 0 sets to v.
    rows = [row + [False] * 4 for row in part.rows]
    text, made = sva_oracle.rewrite_clocks(program, len(rows[0]))
    trace = sva_oracle.clocked_trace(rows, part.ticks, made)
    predicates = {
        k: lambda t, L, det, want=kind == "on":
            0 in run.ticks[t] and local(L[0], run.data[run.next(t)]) == want
        for k, (kind, _, *which) in enumerate(made, len(rows[0])) if which == [5]}
    results = sva_oracle.evaluate(text, trace, part.disable, predicates=predicates,
                                  items={0: lambda t, L, det: {0: run.data[t][2]}}, assigns={0: 0})
    return text, trace, [r for r in results if r["outcome"] != "calls" and 0 in run.ticks[r["start"]]]


def cell(form, about, text, declared, program, functions, relations, *, second=None, local=None,
         directive="assert property", disable=False, exact=True):
    out, counts = {}, {}
    for relation in relations:
        name = PREFIX + form + "_" + relation
        run = Run(name, relation, disable)
        ran, trace, results = results_of(program, run, functions, local)
        begun = [t for t in range(STEPS) if 0 in run.ticks[t]]
        waiting = sum(t >= run.end for t in begun)
        if directive == "cover sequence":
            many = sva_oracle.match_counts(ran, trace)
            lines = [(r["tick"], r["start"], "match") for r in results
                     for _ in range(many[(r["start"], r["tick"])])]
            count = {"attempts": len(begun), "successes": len(lines)}
        else:
            lines = [(r["tick"], r["start"], "fail" if r["outcome"] == "fail" else "pass")
                     for r in results if r["outcome"] in ("pass", "vacuous", "fail")]
            if directive == "cover property":
                lines = [line for line in lines if line[2] == "pass"]
            count = {"attempts": len(begun)} | {
                key: sum(r["outcome"] == word for r in results)
                for key, word in (("successes", "pass"), ("vacuous", "vacuous"),
                                  ("failures", "fail"), ("disabled", "disabled"),
                                  ("pending", "pending"))}
            count["pending"] += waiting
        clock = CLOCK.get(relation, "@(posedge c)")
        property_text = " ".join(filter(None, [
            clock, "disable iff (r)" if disable else "", written(text)]))
        checks = [written(line) if "$" not in line else line for line in declared]
        word = "match" if directive == "cover sequence" else "pass"
        checks.append(f'{directive} ({property_text}) $display("%0d {word}", t);')
        if directive in ("assert property", "assume property"):
            checks.append('  else $display("%0d fail", t);')
        out[name + ".sv"] = design(name, about, checks, run)
        # The action runs at the global tick after the deciding one.
        out[name + ".expected"] = "".join(
            f"{run.next(t)} {word}\n" for t, _, word in sorted(lines))
        if exact:
            counts[name] = {"program": program, **count}
    return out, counts


def cells():
    changing = lambda now, then, _: now[2] != then[2]  # noqa: E731
    future = lambda now, then, _: then[0]  # noqa: E731
    either = lambda now, then, _: changing(now, then, _) or future(now, then, _)  # noqa: E731
    both = [changing, future, either]
    for form, text, value in FUNCTIONS:
        yield cell("fn_" + form, "a function of the next global tick", f"b |-> {text}", [],
                   f"(ovl {B} (weak {F}))", [value], RELATIONS)
    two = ("global", "late")
    for form, text, declared, program in CONTEXTS:
        yield cell(form, "functions of the next global tick in one place of a property", text,
                   declared, program, both, two, exact=form not in ("s_always",))
    # No match item may stand beside these functions, but a declaration may
    # give the variable its value.
    yield cell("local", "a local variable beside a function of the next global tick",
               "l", ["property l; logic [1:0] w = v; b ##1 $future_gclk(v) === w; endproperty"],
               f"(weak (delay 1 1 (delay 0 0 (assign 0) {B}) (b 5)))", [], two,
               local=lambda value, then: then[2] == value)
    for form in ("consequent_next", "range", "until", "repeat"):
        text, program = next((c[1], c[3]) for c in CONTEXTS if c[0] == form)
        yield cell("disable_" + form, "a disable condition between the ticks", text, [], program,
                   both, RELATIONS, disable=True)
    yield cell("cover", "a cover of a function of the next global tick", "b ##1 F", [],
               f"(strong (delay 1 1 {B} {F}))", both, two, directive="cover property")
    yield cell("cover_sequence", "the matches of a sequence with a function of the next global tick",
               "b ##[1:2] F ##[0:1] G", [], f"(delay 0 1 (delay 1 2 {B} {F}) {G})", both, two,
               directive="cover sequence")
    yield cell("assume", "an assumption with a function of the next global tick", "b |=> F", [],
               f"(novl {B} (weak {F}))", both, two, directive="assume property")
    # The part on another clock reads the global tick after its own tick.
    yield cell("clocks", "a function of the next global tick on another clock",
               "b |=> @(posedge d) F", [], f"(novl {B} (clk 1 (weak {F})))", both, ("late", "early"))
    yield cell("clocks_antecedent", "functions of the next global tick on two clocks",
               "F ##1 @(posedge d) b |=> G", [],
               f"(novl (delay 1 1 {F} (clk 1 {B})) (clk 1 (weak {G})))", both, ("late", "early"))


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    files, counts = {}, {}
    for out, count in cells():
        files |= {OUT / name: text for name, text in out.items()}
        counts |= count
    files[COUNTS] = json.dumps(counts, indent=1, sort_keys=True) + "\n"
    stale = set(OUT.glob(PREFIX + "*")) - files.keys()
    for path, text in files.items():
        if not path.exists() or path.read_text(encoding="utf-8") != text:
            stale.add(path)
            if not args.check:
                path.write_text(text, encoding="utf-8")
    if args.check:
        for path in sorted(stale):
            print("out of date; run tools/gen_sva_future_matrix.py:", path.name, file=sys.stderr)
        return 1 if stale else 0
    for path in stale - files.keys():
        path.unlink()
    return 0


if __name__ == "__main__":
    sys.exit(main())
