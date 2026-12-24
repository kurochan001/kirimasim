#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Generate the operator matrix of concurrent assertions (IEEE 1800-2023 16.9,
16.12 and 16.14; P5.4, docs/notes/p5-sva-proposal.md).

Each cell is one operator applied to one operand shape, under one directive,
on one trace of clock events, with or without `disable iff`. The expected
pass, fail and match lines and the expected counters come from
tools/sva_oracle.py, a reference evaluator written from Annex F
independently of the simulator's engine. The cells go to tests/suite/proc
(the action lines) and tests/cli/sva_operator_counts.json (the counters,
checked by tests/cli/run_sva_operator_counts.py on both tiers).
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
COUNTS = ROOT / "tests/cli/sva_operator_counts.json"
PREFIX = "sva_operator_"
SIGNALS = ["a", "b", "c", "d"]  # predicates 0 to 3; r is the disable condition
TICKS = 32

# Sequence operand shapes over two signals x and y: (SystemVerilog, program).
SEQ = {
    "bool": ("{x}", "(b {X})"),
    "fixed": ("{x} ##1 {y}", "(delay 1 1 (b {X}) (b {Y}))"),
    "range": ("{x} ##[1:2] {y}", "(delay 1 2 (b {X}) (b {Y}))"),
    "empty": ("{x}[*0:1] ##1 {y}", "(delay 1 1 (rep 0 1 (b {X})) (b {Y}))"),
    # Admits an empty match as well (16.12.7).
    "maybe": ("{x}[*0:1]", "(rep 0 1 (b {X}))"),
}
# Property operand shapes; {S} is the strength the directive gives a sequence
# (16.12.2).
PROP = {
    "seq": ("{x} ##1 {y}", "({S} (delay 1 1 (b {X}) (b {Y})))"),
    "imp": ("{x} |-> {y}", "(ovl (b {X}) ({S} (b {Y})))"),
    "nimp": ("{x} |=> ##[0:1] {y}", "(novl (b {X}) ({S} (delay 1 1 (rep 0 1 true) (b {Y}))))"),
    # Fails vacuously when x is false and y false at the next event, while an
    # instance started where x is true has begun nonvacuously (16.14.8).
    "vneg": ("not (({x} |-> ({y} ##1 {x})) and nexttime ({y} |-> {x}))",
             "(not (pand (ovl (b {X}) ({S} (delay 1 1 (b {Y}) (b {X}))))"
             " (next 1 (ovl (b {Y}) ({S} (b {X}))))))"),
    # Holds vacuously at the event where a later instance, begun at the next
    # event, holds nonvacuously: x x y then x x !x with !y first (16.14.8).
    "late": ("(({x} ##1 {x} ##1 {x}) or ({y} ##1 {y})) |-> {y}",
             "(ovl (or (delay 1 1 (delay 1 1 (b {X}) (b {X})) (b {X})) (delay 1 1 (b {Y}) (b {Y})))"
             " ({S} (b {Y})))"),
}

# Sequence operators: name, SystemVerilog, program, operand shapes. A and B
# are sequence operands; x and y are plain signals.
SEQ_OPS = [
    ("fuse", "({A}) ##0 ({B})", "(delay 0 0 {A} {B})", ["bool", "fixed", "empty"]),
    ("delay2", "({A}) ##2 ({B})", "(delay 2 2 {A} {B})", ["bool", "range"]),
    ("delay_range", "({A}) ##[0:2] ({B})", "(delay 0 2 {A} {B})", ["bool", "fixed", "empty"]),
    ("delay_open", "({A}) ##[1:$] ({B})", "(delay 1 $ {A} {B})", ["bool", "fixed"]),
    # A leading delay is 1[*m:n] ##1 R (F.3.4.2.2).
    ("leading", "##[1:2] ({A})", "(delay 1 1 (rep 1 2 true) {A})", ["bool", "range"]),
    ("leading_zero", "##[0:1] ({A})", "(delay 1 1 (rep 0 1 true) {A})", ["bool", "empty"]),
    ("rep2", "({A})[*2]", "(rep 2 2 {A})", ["bool", "fixed", "empty"]),
    ("rep_range", "({A})[*1:3]", "(rep 1 3 {A})", ["bool", "range"]),
    ("rep_plus", "({A})[+] ##1 {y}", "(delay 1 1 (rep 1 $ {A}) (b {Y}))", ["bool", "fixed"]),
    ("rep_star", "{x}[*] ##1 {y}", "(delay 1 1 (rep 0 $ (b {X})) (b {Y}))", ["bool"]),
    ("goto", "{x}[->1:2] ##1 {y}", "(delay 1 1 (goto 1 2 {X}) (b {Y}))", ["bool"]),
    ("goto_exact", "{x}[->2]", "(goto 2 2 {X})", ["bool"]),
    ("ncons", "{x}[=2] ##1 {y}", "(delay 1 1 (ncons 2 2 {X}) (b {Y}))", ["bool"]),
    ("and", "({A}) and ({B})", "(and {A} {B})", ["bool", "fixed", "range", "empty"]),
    ("or", "({A}) or ({B})", "(or {A} {B})", ["bool", "fixed", "range", "empty"]),
    ("intersect", "({A}) intersect ({B})", "(isect {A} {B})", ["fixed", "range", "empty"]),
    ("within", "({A}) within ({B} ##1 {z} ##1 {z})",
     "(within {A} (delay 1 1 (delay 1 1 {B} (b {Z})) (b {Z})))", ["bool", "fixed"]),
    ("throughout", "{z} throughout ({B})", "(thru {Z} {B})", ["fixed", "range"]),
    ("first_match", "first_match({A})", "(first {A})", ["range", "empty"]),
]

# Property operators: P and Q are property operands, A a sequence operand.
PROP_OPS = [
    ("strong", "strong({A})", "(strong {A})", ["fixed", "range"]),
    ("weak", "weak({A})", "(weak {A})", ["fixed", "range"]),
    ("not", "not ({P})", "(not {P})", ["seq", "imp", "nimp"]),
    ("and", "({P}) and ({Q})", "(pand {P} {Q})", ["imp", "nimp"]),
    ("or", "({P}) or ({Q})", "(por {P} {Q})", ["imp", "nimp"]),
    ("implies", "({P}) implies ({Q})", "(implies {P} {Q})", ["seq", "imp", "nimp"]),
    ("iff", "({P}) iff ({Q})", "(iff {P} {Q})", ["seq", "imp"]),
    ("overlap", "({A}) |-> ({Q})", "(ovl {A} {Q})",
     ["bool:seq", "fixed:seq", "range:seq", "range:imp", "bool:nimp", "maybe:seq"]),
    ("nonoverlap", "({A}) |=> ({Q})", "(novl {A} {Q})",
     ["bool:seq", "fixed:imp", "empty:seq", "maybe:seq"]),
    ("followed", "({A}) #-# ({Q})", "(fol {A} {Q})", ["bool:seq", "fixed:imp", "range:seq"]),
    ("nonoverlap_followed", "({A}) #=# ({Q})", "(nfol {A} {Q})",
     ["bool:seq", "fixed:seq", "empty:imp"]),
    ("if", "if ({z}) ({P})", "(if {Z} {P})", ["seq", "imp"]),
    ("if_else", "if ({z}) ({P}) else ({Q})", "(ifelse {Z} {P} {Q})", ["seq", "imp", "nimp"]),
    ("nexttime", "nexttime ({P})", "(next 1 {P})", ["seq", "imp"]),
    ("s_nexttime", "s_nexttime [2] ({P})", "(snext 2 {P})", ["seq", "imp"]),
    ("always", "always ({P})", "(always 0 $ {P})", ["seq", "imp", "nimp"]),
    ("always_range", "always [1:3] ({P})", "(always 1 3 {P})", ["seq", "imp", "nimp"]),
    ("s_always", "s_always [0:2] ({P})", "(salways 0 2 {P})", ["seq", "imp"]),
    ("eventually", "eventually [0:2] ({P})", "(event 0 2 {P})", ["seq", "imp", "nimp", "late"]),
    ("s_eventually", "s_eventually ({P})", "(sevent 0 $ {P})", ["seq", "imp", "late"]),
    ("s_eventually_range", "s_eventually [1:$] ({P})", "(sevent 1 $ {P})", ["seq", "imp"]),
    ("until", "({P}) until ({Q})", "(until {P} {Q})", ["seq", "imp", "nimp"]),
    ("s_until", "({P}) s_until ({Q})", "(suntil {P} {Q})", ["seq", "imp"]),
    ("until_with", "({P}) until_with ({Q})", "(untilw {P} {Q})", ["seq", "imp", "nimp"]),
    ("s_until_with", "({P}) s_until_with ({Q})", "(suntilw {P} {Q})", ["seq", "imp"]),
    ("accept_on", "sync_accept_on ({z}) ({P})", "(accept {Z} {P})", ["seq", "imp", "nimp"]),
    ("reject_on", "sync_reject_on ({z}) ({P})", "(reject {Z} {P})", ["seq", "imp", "nimp"]),
]

# Sampled-value functions in a property, on its clock (16.9.3): the oracle
# reads each one as a column of its value at every clock event, with the
# declared value 0 before the first event. Predicates 4 and 5 are the columns.
def _past(col, n):
    return lambda ticks: [t >= n and ticks[t - n][col] for t in range(len(ticks))]


def _edge(col, rise):
    return lambda ticks: [ticks[t][col] == rise and (t > 0 and ticks[t - 1][col]) != rise
                          for t in range(len(ticks))]


def _same(col, same):
    return lambda ticks: [(ticks[t][col] == (t > 0 and ticks[t - 1][col])) == same
                          for t in range(len(ticks))]


def _compare(left, col, equal):
    return lambda ticks: [(v == ticks[t][col]) == equal for t, v in enumerate(left(ticks))]


SAMPLED = [
    ("past2", "{x} |-> $past({y}, 2)", "(ovl (b 0) (weak (b 4)))", [_past(1, 2)]),
    ("past_expr", "$sampled({z}) |=> $past({x} || {y}, 3)", "(novl (b 2) (weak (b 4)))",
     [lambda ticks: [a or b for a, b in zip(_past(0, 3)(ticks), _past(1, 3)(ticks))]]),
    ("rose_fell", "$rose({x}) ##1 $fell({y})", "(weak (delay 1 1 (b 4) (b 5)))",
     [_edge(0, True), _edge(1, False)]),
    ("stable_changed", "$stable({z}) |-> ##[0:1] $changed({w})",
     "(ovl (b 4) (weak (delay 1 1 (rep 0 1 true) (b 5))))", [_same(2, True), _same(3, False)]),
    ("past_compare", "$past({x}) == {y} |=> $past({z}, 1) != {w}", "(novl (b 4) (weak (b 5)))",
     [_compare(_past(0, 1), 1, True), _compare(_past(2, 1), 3, False)]),
]


def _equal(*pairs):
    return lambda ticks: [any(t[x] == t[y] for x, y in pairs) for t in ticks]


# The first item equal to the expression gives the property, also where a later
# one is equal too (16.12.16). Predicates 4 and 5 are the comparisons.
CASES = [
    ("first", "case ({z}) {x}: {y} ##1 {w}; {y}: {x} ##1 {x}; default: {w}; endcase",
     "(ifelse 4 (weak (delay 1 1 (b 1) (b 3))) (ifelse 5 (weak (delay 1 1 (b 0) (b 0)))"
     " (weak (b 3))))", [_equal((2, 0)), _equal((2, 1))]),
    ("list", "case ({z}) {x}, {y}: {x} |=> {w}; {w}: {y}; endcase",
     "(ifelse 4 (novl (b 0) (weak (b 3))) (if 5 (weak (b 1))))",
     [_equal((2, 0), (2, 1)), _equal((2, 3))]),
    ("default_first", "case ({z}) default: {w}; {x}: {y} |=> {x}; {y}: {x} ##1 {w}; endcase",
     "(ifelse 4 (novl (b 1) (weak (b 0))) (ifelse 5 (weak (delay 1 1 (b 0) (b 3)))"
     " (weak (b 3))))", [_equal((2, 0)), _equal((2, 1))]),
]


def operand(table, shape, x, y, strength):
    sv, prog = table[shape]
    fields = {"x": SIGNALS[x], "y": SIGNALS[y], "X": x, "Y": y, "S": strength}
    return sv.format(**fields), prog.format(**fields)


def cell(op_sv, op_prog, shape, strength):
    """Fill an operator template with operands of one shape on a, b and c, d.
    A shape "s:p" gives the sequence operands shape s and the property
    operands shape p; a plain shape is a sequence shape where the operator
    takes sequences and a property shape where it takes properties."""
    seq_shape, _, prop_shape = shape.partition(":")
    if not prop_shape:
        prop_shape = seq_shape
    sv_parts, prog_parts = {}, {}
    if "{A}" in op_sv or "{B}" in op_sv:
        for key, (x, y) in (("A", (0, 1)), ("B", (2, 3))):
            sv_parts[key], prog_parts[key] = operand(SEQ, seq_shape, x, y, strength)
    if "{P}" in op_sv or "{Q}" in op_sv:
        for key, (x, y) in (("P", (0, 1)), ("Q", (2, 3))):
            sv_parts[key], prog_parts[key] = operand(PROP, prop_shape, x, y, strength)
    fields = {"x": "a", "y": "b", "X": 0, "Y": 1, "z": "c", "Z": 2}
    return op_sv.format(**sv_parts, **fields), op_prog.format(**prog_parts, **fields)


def trace_of(name, guarded):
    rng = random.Random(zlib.crc32(name.encode()))
    ticks = [[rng.random() < 0.55 for _ in SIGNALS] for _ in range(TICKS)]
    if "_late_" in name:
        # The events that the late shape is about, on a and b, at the start.
        for t, (x, y) in enumerate([(1, 0), (1, 1), (0, 1)]):
            ticks[t][0], ticks[t][1] = bool(x), bool(y)
    disable = [False] * TICKS
    if guarded:
        for t in rng.sample(range(4, TICKS - 2), 3):
            disable[t] = True
    return ticks, disable


def design(name, directive, sv, ticks, disable, guarded):
    guard = f" disable iff ({guarded})" if guarded else ""
    spec = f"@(posedge clk){guard} {sv}"
    if directive == "cover sequence":
        line = f'  cover sequence ({spec}) $display("%0d match", t);'
    elif directive == "cover property":
        line = f'  cover property ({spec}) $display("%0d pass", t);'
    else:
        line = (f'  assert property ({spec}) $display("%0d pass", t);\n'
                '    else $display("%0d fail", t);')
    rows = ", ".join("5'b" + "".join("1" if v else "0" for v in tick) + ("1" if r else "0")
                     for tick, r in zip(ticks, disable))
    header = ["/*", f":name: {name}",
              f":description: {directive} of one operator on one operand shape against the "
              "Annex F oracle", ":tags: proc assert", ":type: simulation",
              ":lrm: 1800-2023 16.9 16.12 16.14 F.5", ":oracle: spec", ":spec_check: ai",
              ":fourstate: no", ":nondeterministic: no",
              ":generator: gen_sva_operator_matrix.py@2", ":top_module: top",
              f":expected_stdout: @{name}.expected", "*/"]
    body = ["module top;", "  bit clk, a, b, c, d, r;", "  int t;", line, "  initial begin",
            f"    automatic bit [4:0] trace [{len(ticks)}] = '{{{rows}}};",
            "    foreach (trace[i]) begin", "      {a, b, c, d, r} = trace[i];",
            "      #5 clk = 1; t = i;", "      #5 clk = 0;", "    end", "  end", "endmodule"]
    return "\n".join(header + body) + "\n"


def expectations(program, ticks, disable, directive):
    results = sva_oracle.evaluate(program, ticks, disable)
    if directive == "cover sequence":
        # Each match with its multiplicity (16.14.3; UNSPECIFIED_BEHAVIOR L18).
        many = sva_oracle.match_counts(program, ticks)
        lines = [(r["tick"], r["start"], "match") for r in results if r["outcome"] == "match"
                 for _ in range(many[(r["start"], r["tick"])])]
        counts = {"attempts": len(ticks), "successes": len(lines)}
    else:
        lines = [(r["tick"], r["start"], "pass" if r["outcome"] in ("pass", "vacuous") else "fail")
                 for r in results if r["outcome"] in ("pass", "vacuous", "fail")]
        if directive == "cover property":
            lines = [line for line in lines if line[2] == "pass"]
        counts = {"attempts": len(ticks),
                  "successes": sum(r["outcome"] == "pass" for r in results),
                  "vacuous": sum(r["outcome"] == "vacuous" for r in results),
                  "failures": sum(r["outcome"] == "fail" for r in results),
                  "disabled": sum(r["outcome"] == "disabled" for r in results),
                  "pending": sum(r["outcome"] == "pending" for r in results)}
    lines.sort()
    return "".join(f"{tick} {word}\n" for tick, _, word in lines), counts


def cells():
    for op, sv, prog, shapes in SEQ_OPS:
        for shape in shapes:
            for directive in ("assert property", "cover sequence"):
                strength = "strong" if directive.startswith("cover") else "weak"
                text, program = cell(sv, prog, shape, strength)
                if directive == "assert property":
                    program = f"(weak {program})"
                tag = "cover" if directive == "cover sequence" else "assert"
                yield f"seq_{op}_{shape}_{tag}", directive, text, program, []
    for op, sv, prog, shapes in PROP_OPS:
        for shape in shapes:
            for directive in ("assert property", "cover property"):
                if directive == "cover property" and op not in ("strong", "overlap", "s_eventually",
                                                                "always_range", "until"):
                    continue
                strength = "strong" if directive.startswith("cover") else "weak"
                text, program = cell(sv, prog, shape, strength)
                tag = "cover" if directive == "cover property" else "assert"
                yield f"prop_{op}_{shape.replace(':', '_')}_{tag}", directive, text, program, []
    # The vacuity of a failure shows through not (16.14.8, F.5.3.3): each
    # property operator over operands that can fail vacuously after a later
    # instance has begun nonvacuously.
    for op, sv, prog, _ in PROP_OPS:
        if "{P}" in sv and "{A}" not in sv:
            text, program = cell(sv, prog, "vneg", "weak")
            yield f"prop_not_{op}_vneg_assert", "assert property", f"not ({text})", \
                f"(not {program})", []
    for kind, forms in (("sampled", SAMPLED), ("case", CASES)):
        for name, sv, program, columns in forms:
            text = sv.format(x="a", y="b", z="c", w="d")
            yield f"{kind}_{name}_assert", "assert property", text, program, columns


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    files = {}
    counts = {}
    for base, directive, text, program, columns in cells():
        # A disable condition read through $sampled changes at the clock
        # without a write, so attempts open then are disabled at the clock
        # (16.12.13); the property operators take that form too.
        forms = [("", ""), ("_disable", "r")]
        if base.startswith("prop_") and directive == "assert property":
            forms.append(("_disable_sampled", "$sampled(r)"))
        for suffix, guarded in forms:
            name = PREFIX + base + suffix
            ticks, disable = trace_of(name, guarded)
            values = [column(ticks) for column in columns]
            seen = [tick + [v[t] for v in values] for t, tick in enumerate(ticks)]
            expected, count = expectations(program, seen, disable, directive)
            files[name + ".sv"] = design(name, directive, text, ticks, disable, guarded)
            files[name + ".expected"] = expected
            counts[name] = {"program": program, **count}
    stale = {f.name for f in OUT.glob(PREFIX + "*")} - files.keys()
    for name, text in files.items():
        path = OUT / name
        if not path.exists() or path.read_text() != text:
            if args.check:
                stale.add(name)
            else:
                path.write_text(text)
    counts_text = json.dumps(counts, indent=1, sort_keys=True) + "\n"
    if not COUNTS.exists() or COUNTS.read_text() != counts_text:
        if args.check:
            stale.add(COUNTS.name)
        else:
            COUNTS.write_text(counts_text)
    for name in sorted(stale):
        if args.check:
            print("out of date:", name)
        elif (OUT / name).exists():
            (OUT / name).unlink()
    return int(args.check and bool(stale))


if __name__ == "__main__":
    raise SystemExit(main())
