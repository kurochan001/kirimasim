# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Violations of unique, unique0 and priority found by generated code
(IEEE 1800-2023 12.4.2 and 12.5.3; SCHEDULER_SPEC 15.3).

The group `matrix` crosses the statement, the place that holds it and the
container of that place. The group `random` makes networks of such processes
with registers and feedback loops. Every design runs on the VM, natively, with
--tier-check and without islands, in both state modes; the violations, their
times and their order must be those of the VM. A stimulus changes its inputs
more than once in a time slot, before and after the Observed region, so that
some violations are discarded and others are reported twice. The group
`fork` puts the statements into processes that a fork starts, of which several
can live at once and which can end before their reports are given. The group
`ordinary` holds how each kind of body runs."""

import argparse
import itertools
import json
import random
import re
import subprocess
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

# The ways to run a design. Without islands, a value that changes and changes
# back runs its readers again, which report again (UNSPECIFIED_BEHAVIOR A8).
WAYS = {"islands": ("--tier=vm",), "native": ("--tier=native",), "check": ("--tier-check",),
        "alone": ("--tier=native", "--disable-pass=islands")}


def run(exe, cwd, *args):
    result = subprocess.run([exe, *args], cwd=cwd, capture_output=True, text=True, timeout=300)
    if result.returncode:
        raise AssertionError((str(cwd), args, result.returncode, result.stdout[-1500:], result.stderr[-3000:]))
    reports = [line for line in result.stderr.splitlines() if ": info: " not in line]
    return result.stdout.splitlines(), reports


def tiers(exe, work, source, state, glitches=False):
    """Runs one design in every way; returns its reports and the tier report."""
    plain = first = run(exe, work, source, "--tier=vm", "--disable-pass=islands", f"--state={state}")
    report = work / f"tier-{state}.jsonl"
    for name, options in WAYS.items():
        extra = (f"--report-tier={report}",) if name == "native" else ()
        other = run(exe, work, source, *options, f"--state={state}", *extra)
        if glitches and name == "islands":
            assert set(other[1]) <= set(plain[1]), (str(work), state)
            first = (plain[0], other[1])
        elif name == "alone":
            first = plain
        for kind, a, b in zip(("output", "reports"), first, other):
            if a != b:
                at = next((i for i, pair in enumerate(zip(a, b)) if pair[0] != pair[1]), min(len(a), len(b)))
                raise AssertionError((str(work), name, state, kind, at, a[at:at + 3], b[at:at + 3]))
    return plain[1], [json.loads(line) for line in report.read_text().splitlines()]


def form(row):
    """How the body of a row of the tier report ran."""
    return row["rejection"] or ("level" if row["fused_evals"] else "alone" if row["native_calls"] else
                                "VM" if row["vm_entries"] else "none")


# Statements over a and b (4 bits); {t} is the target and {n} the operator.
STATEMENTS = {
    "unique case": "unique case (a) b: {t} {n} 1; 4'd3: {t} {n} b; 4'd5, 4'd9: {t} {n} ~b; endcase",
    "unique0 case": "unique0 case (a) b: {t} {n} 1; 4'd3: {t} {n} b; 4'd5, 4'd9: {t} {n} ~b; endcase",
    "priority case": "priority case (a) b: {t} {n} 1; 4'd3: {t} {n} b; 4'd5, 4'd9: {t} {n} ~b; endcase",
    "unique casez": "unique casez (a) 4'b1???: {t} {n} 1; 4'b?1??: {t} {n} b; 4'b??1?: {t} {n} ~b; endcase",
    "unique casex": "unique casex (a) 4'b1xx0: {t} {n} 1; 4'bx1x0: {t} {n} b; {{3'bx01, b[0]}}: {t} {n} ~b; endcase",
    "unique inside": "unique case (a) inside [4'd2:4'd6]: {t} {n} 1; b, 4'd9: {t} {n} b; 4'b11??: {t} {n} 5; endcase",
    "one-hot": "unique case (1'b1) a[0]: {t} {n} 1; a[1]: {t} {n} b; b[2]: {t} {n} ~b; endcase",
    "default": "unique case (a) b: {t} {n} 1; 4'd3: {t} {n} b; default: {t} {n} 7; endcase",
    "unique if": "unique if (a[0]) {t} {n} 1; else if (b[1]) {t} {n} b; else if (a == b) {t} {n} ~b;",
    "unique0 if": "unique0 if (a[0]) {t} {n} 1; else if (b[1]) {t} {n} b; else if (a == b) {t} {n} ~b;",
    "priority if": "priority if (a[0]) {t} {n} 1; else if (b[1]) {t} {n} b; else if (a == b) {t} {n} ~b;",
    "two": "unique if (a[0]) {t} {n} 1; else if (b[1]) {t} {n} b; priority case (b) a: {t} {n} 2; 4'd6: {t} {n} 3; endcase",
    "nested": "unique case (a[1:0]) 2'd0: {t} {n} 0; 2'd1: unique if (b[0]) {t} {n} 1; else if (b[1]) {t} {n} 2;"
              " b[1:0]: {t} {n} 3; endcase",
}
PLACES = {
    # name: the text around the statement, and its assignment operator
    "always_comb": ("always_comb begin o = 0; {s} end", "="),
    "always_latch": ("always_latch begin {s} end", "="),
    "always @*": ("always @* begin o = 0; {s} end", "="),
    "always @(a, b)": ("always @(a, b) begin o = 0; {s} end", "="),
    "always_ff": ("always_ff @(posedge ck) begin {s} end", "<="),
    "reset": ("always_ff @(posedge ck, negedge b[3]) if (!b[3]) o <= 0; else begin {s} end", "<="),
    "always @(posedge)": ("always @(posedge ck) begin {s} end", "<="),
    "blocking": ("always @(posedge ck) begin {s} end", "="),
    "branch": ("always_comb begin o = 0; if (a[2] ^ b[2]) begin : inner {s} end end", "="),
    "loop": ("always_comb begin o = 0; for (int i = 0; i < 3; i++) begin {s} o = o ^ 4'(i); end end", "="),
    "function": ("function automatic logic [3:0] f(logic [3:0] a, b); f = 0; {s} endfunction\n  assign o = f(a, b);", "="),
    "task": ("task automatic f(input logic [3:0] a, b); {s} endtask\n  always_comb begin o = 0; f(a, b); end", "="),
}
CONTAINERS = {
    "module": "module m{n}(input logic ck, input logic [3:0] a, b, output logic [3:0] o);\n  {body}\nendmodule\n",
    "generate": "module m{n}(input logic ck, input logic [3:0] a, b, output logic [3:0] o);\n"
                "  if (1) begin : g\n  {body}\n  end\nendmodule\n",
    "interface": "interface i{n}(input logic ck, input logic [3:0] a, b);\n  logic [3:0] o;\n  {body}\nendinterface\n"
                 "module m{n}(input logic ck, input logic [3:0] a, b, output logic [3:0] o);\n"
                 "  i{n} it(ck, a, b);\n  assign o = it.o;\nendmodule\n",
}

STIMULUS = """
  // Settled values, values that change again in the active region, and values
  // that change after the Observed region.
  initial begin
    for (int i = 0; i < 44; i++) begin
      #1 {a, b} = 8'(i * 77 + i / 5);
      if (i % 3 == 1) begin #0 a = 4'(i); #0 b = 4'd2 << (i % 3); end
      if (i % 11 == 7) a[i % 4] = 1'bx;
      if (i % 11 == 9) b[i % 4] = 1'bz;
      #1 ck = 1;
      if (i % 4 == 2) a = 4'd3;
      #1 ck = 0;
      -> late;
      #1 show(i);
    end
  end
"""
AFTER = """
program after(input event late, output logic [3:0] b);
  initial forever begin @late; b = b + 4'd3; end
endprogram
"""


def matrix_design(cells):
    text = ["module top;\n  logic ck = 0;\n  logic [3:0] a = 0, b = 0;\n  event late;\n",
            f"  logic [3:0] o [{len(cells)}];\n"]
    text += [f"  m{n} u{n}(ck, a, b, o[{n}]);\n" for n in range(len(cells))]
    text += ["  after late_writer();\n",
             "  function automatic void show(int i);\n    $write(\"%0d\", i);\n",
             f"    for (int k = 0; k < {len(cells)}; k++) $write(\" %h\", o[k]);\n    $display();\n  endfunction\n",
             STIMULUS, "endmodule\n",
             "program after;\n  initial repeat (44) begin @top.late; if (top.a[1]) top.b = top.b + 4'd3; end\nendprogram\n"]
    for n, (statement, place, container) in enumerate(cells):
        frame, assign = PLACES[place]
        target = "f" if place == "function" else "o"
        body = frame.format(s=STATEMENTS[statement].format(t=target, n=assign))
        text.append(CONTAINERS[container].replace("{n}", str(n)).replace("{body}", body))
    return "".join(text)


def matrix(exe, work):
    cells = list(itertools.product(STATEMENTS, PLACES, CONTAINERS))
    random.Random(3).shuffle(cells)
    groups = [cells[i:i + 39] for i in range(0, len(cells), 39)]
    ran = {}

    def one(n):
        place = work / f"matrix-{n}"
        place.mkdir(parents=True)
        (place / "model.sv").write_text(matrix_design(groups[n]))
        found = 0
        for state in (4, 2):
            reports, rows = tiers(exe, place, "model.sv", state)
            found += len(reports)
            silent = set()
            for k, cell in enumerate(groups[n]):
                if not any(f"[top.u{k}." in line or f"[top.u{k} " in line for line in reports):
                    silent.add(cell[0])
            # Only a default and unique0 can hold in every sample.
            assert silent <= {"default", "unique0 case", "unique0 if"}, (silent, state, str(place))
            for row in rows:
                if match := re.match(r"top\.u(\d+)\.(g\.|it\.)?(always|assign)", row["name"]):
                    cell = groups[n][int(match[1])]
                    # The task writes a signal, and an interface needs an assignment of its own.
                    if cell[1] == "task" or (match[3] == "assign" and (cell[1] != "function" or
                                                                       (cell[2] == "interface" and not match[2]))):
                        continue
                    ran.setdefault((cell[0], cell[1], form(row)), cell[2])
        return found
    with ThreadPoolExecutor(3) as pool:
        found = sum(pool.map(one, range(len(groups))))
    kept = sorted((k[2], k[0], k[1]) for k in ran if k[2] not in ("level", "alone"))
    print(kept)
    assert not any(place == "function" for _, _, place in kept), kept
    assert any(k[1] == "function" for k in ran)
    print(f"matrix: {len(cells)} cells, {found} reports")


FORKS = {
    # name: declarations and processes; {s} is the statement and {j} the join
    "statement": "always @(posedge ck) fork {s} #1; {j}",
    "block": "always @(posedge ck) fork begin {s} #2; end begin #1; {s} end {j}",
    "after waits": "always @(posedge ck) fork begin #1; {s} end begin @(a); {s} end {j}",
    "nested": "always @(posedge ck) fork begin fork begin #1; {s} end {s} {j} end {j}",
    "loop": "initial forever begin @(posedge ck); for (int i = 0; i < 3; i++) fork automatic int k = i;"
            " begin #(k); {s} o = o ^ 4'(k); end {j} end",
    "function": "function automatic logic [3:0] f(logic [3:0] a, b); f = 0; {f} endfunction\n"
                "  always @(posedge ck) fork begin o = f(a, b); #1 o = f(b, a); end o = f(~a, b); {j}",
    "task": "task automatic t(); #1; {s} endtask\n  always @(posedge ck) fork t(); begin #2 t(); end {j}",
    "static task": "task t(); fork {s} begin #1; {s} end {j} endtask\n  always @(posedge ck) t();",
    "own variables": "always @(posedge ck) fork begin automatic logic [3:0] a = m.a ^ 4'd1, o; {s} #1; {s} m.o = o; end {j}",
    # The children that ended keep their reports until the Observed region.
    "disabled": "always @(posedge ck) begin fork begin {s} #3; {s} end {s} {j} #0 disable fork; end",
    "block disabled": "always @(posedge ck) begin : outer fork begin {s} #1; {s} end {j} end\n"
                      "  always @(negedge ck) disable outer;",
}


def forks(exe, work):
    cells = list(itertools.product(STATEMENTS, FORKS, ("join", "join_any", "join_none")))
    random.Random(5).shuffle(cells)
    groups = [cells[i:i + 39] for i in range(0, len(cells), 39)]

    def one(n):
        place = work / f"fork-{n}"
        place.mkdir(parents=True)
        text = ["module top;\n  logic ck = 0;\n  logic [3:0] a = 0, b = 0;\n  event late;\n",
                f"  logic [3:0] o [{len(groups[n])}];\n"]
        text += [f"  m{k} u{k}(ck, a, b, o[{k}]);\n" for k in range(len(groups[n]))]
        text += ["  function automatic void show(int i);\n    $write(\"%0d\", i);\n",
                 f"    for (int k = 0; k < {len(groups[n])}; k++) $write(\" %h\", o[k]);\n    $display();\n  endfunction\n",
                 STIMULUS, "  initial #400 $finish;\nendmodule\n"]
        for k, (statement, shape, join) in enumerate(groups[n]):
            body = FORKS[shape].replace("{s}", STATEMENTS[statement].format(t="o", n="="))
            body = body.replace("{f}", STATEMENTS[statement].format(t="f", n="=")).replace("{j}", join)
            body = body.replace("m.a", f"m{k}.a").replace("m.o", f"m{k}.o")
            text.append(f"module m{k}(input logic ck, input logic [3:0] a, b, output logic [3:0] o);\n  {body}\nendmodule\n")
        (place / "model.sv").write_text("".join(text))
        found, native = 0, 0
        for state in (4, 2):
            reports, rows = tiers(exe, place, "model.sv", state)
            found += len(reports)
            silent = {cell for k, cell in enumerate(groups[n])
                      if not any(re.search(rf"\[top\.u{k}[. ]", line) for line in reports)}
            assert {cell[0] for cell in silent} <= {"default", "unique0 case", "unique0 if"}, (silent, state, str(place))
            native += sum(bool(row["native_calls"]) and "fork" in row["name"] for row in rows)
        return found, native
    with ThreadPoolExecutor(3) as pool:
        found, native = map(sum, zip(*pool.map(one, range(len(groups)))))
    assert native > 100, native
    print(f"fork: {len(cells)} cells, {found} reports, {native} forked bodies in C++")


def network(seed):
    """Random processes that read each other, with registers and loops."""
    r = random.Random(seed)
    count = r.randrange(6, 22)
    names = ["a", "b"]
    lines = ["module top;", "  logic ck = 0, started = 0;", "  logic [3:0] a = 0, b = 0;", "  event late;",
             "  initial #1 started = 1;"]
    forms = [s for s in STATEMENTS]
    kinds = [r.choice(("comb", "comb", "comb", "ff", "ff", "star", "assign", "loop", "call", "calls")) for _ in range(count)]
    for n, kind in enumerate(kinds):
        # A continuous assignment is the only writer of its variable.
        lines.append(f"  logic [3:0] s{n}{' = 0' if kind not in ('assign', 'loop') and r.random() < 0.5 else ''};")
    for n, kind in enumerate(kinds):
        if kind == "ff":
            sources = [f"s{i}" for i in range(count)] + ["a", "b"]
        else:
            sources = names[-6:] + ["a"]
        x, y = r.choice(sources), r.choice(sources)
        if x == y:
            y = f"4'(~{x})"
        statement = STATEMENTS[r.choice(forms)]
        text = statement.format(t=f"s{n}", n="<=" if kind == "ff" else "=")
        text = re.sub(r"(?<!')\b([ab])\b", lambda m: "xx" if m[1] == "a" else "yy", text)
        own = f"wire [3:0] xx = {x}, yy = {y};"
        # A part-select needs a name, which the block declares.
        if kind == "ff":
            body = f"always_ff @(posedge ck) begin {text} end"
        elif kind == "star":
            # Reads a signal that changes once, as it may or may not run at
            # time 0, by the values that its inputs pass through.
            body = f"always @* begin s{n} = started ? {y} : 4'd0; {text} end"
        elif kind == "assign":
            body = f"assign s{n} = {x} ^ {y};"
        elif kind in ("call", "calls"):
            text = text.replace(f"s{n}", "f")
            body = (f"function automatic logic [3:0] f(logic [3:0] xx, yy); f = yy; {text} endfunction\n"
                    f"    function automatic logic [3:0] g(logic [3:0] v); g = 0; for (int i = 0; i < 2; i++) g ^= f(v + 4'(i), ~v); endfunction\n"
                    f"    always_comb s{n} = {'f(xx, yy)' if kind == 'call' else 'f(g(xx), g(~xx))'};")
        elif kind == "loop":
            # Bits of two variables that depend on each other and settle.
            text = text.replace(f"s{n}", "lo")
            own += " logic [3:0] lo, hi;"
            body = (f"always_comb begin lo = {{hi[1:0], xx[1:0]}}; if (yy[0]) begin {text} end lo[1:0] = xx[1:0]; end\n"
                    f"    always_comb begin hi = lo; unique case (lo[1:0]) 2'd0, 2'd2: hi[3] = yy[0]; yy[1:0]: hi[3] = 1; endcase end\n"
                    f"    assign s{n} = hi;")
        else:
            body = f"always_comb begin s{n} = {y}; {text} end"
        lines.append(f"  if (1) begin : p{n}\n    {own}\n    {body}\n  end")
        names.append(f"s{n}")
    shown = ", ".join(f"s{n}" for n in range(count))
    lines += ["  after late_writer();",
              f"  function automatic void show(int i); $display(\"%0d{' %h' * count}\", i, {shown}); endfunction",
              STIMULUS, "endmodule",
              "program after;", "  initial repeat (44) begin @top.late; if (top.a[1]) top.b = top.b + 4'd3; end", "endprogram", ""]
    return "\n".join(lines)


def networks(exe, work, seeds):
    def one(seed):
        place = work / f"network-{seed}"
        place.mkdir()
        (place / "model.sv").write_text(network(seed))
        return sum(len(tiers(exe, place, "model.sv", state, True)[0]) for state in (4, 2))
    with ThreadPoolExecutor(3) as pool:
        found = list(pool.map(one, seeds))
    print(f"random: {len(found)} designs, {sum(found)} reports")


KINDS = {
    # name: declarations and processes, the process, how it runs
    "combinational": ("always_comb unique case (a) 1: o = 1; 2: o = 2; endcase", "level"),
    "clocked": ("always_ff @(posedge ck) unique case (a) 1: o <= 1; 2: o <= 2; endcase", "level"),
    "feedback": ("logic [1:0] p, q;\n  always_comb begin p[0] = a[0]; p[1] = q[0]; unique if (a[1]) o = 1; else if (p[1]) o = 2; end\n"
                 "  if (1) begin : other always_comb begin q[0] = p[0]; q[1] = p[1]; end end", "alone"),
    "function": ("function automatic logic [3:0] f(logic [3:0] v); unique case (v) 1: f = 1; 2: f = 2; endcase endfunction\n"
                 "  always_comb o = f(a);", "level"),
    "nested function": ("function automatic logic [3:0] f(logic [3:0] v); unique case (v) 1: f = 1; 2: f = 2; endcase endfunction\n"
                        "  function automatic logic [3:0] g(logic [3:0] v); return f(v) ^ f(~v); endfunction\n"
                        "  always_ff @(posedge ck) o <= g(a);", "level"),
    "function in feedback": ("function automatic logic [3:0] f(logic [3:0] v); f = 0; unique if (v[0]) f = 1; else if (v[1]) f = 2; endfunction\n"
                             "  logic [1:0] p, q;\n  always_comb begin p[0] = a[0]; p[1] = q[0]; o = f({2'b0, p}); end\n"
                             "  if (1) begin : other always_comb begin q[0] = p[0]; q[1] = p[1]; end end", "alone"),
    "deferred assertion": ("always_comb begin o = a; assert #0 (a != 3); end", "VM"),
    "wait before": ("always begin @(posedge ck); unique case (a) 1: o = 1; 2: o = 2; endcase end", "alone"),
    "wait after": ("always begin unique case (a) 1: o = 1; 2: o = 2; endcase @(posedge ck); end", "alone"),
    "waits": ("initial forever begin @(a); #1; unique if (a[0]) o = 1; else if (a[1]) o = 2; end", "alone"),
    "casez": ("always_comb unique casez (a) 4'b1???: o = 1; 4'b??1?: o = 2; endcase", "level"),
    "casex": ("always_comb casex (a) 4'b1xz0: o = 1; b: o = 2; default: o = 3; endcase", "level"),
    "wide casez": ("logic [99:0] w; assign w = {25{a}};\n  always_comb unique casez (w) {4'b1???, 96'bz}: o = 1; {4'b??1?, 96'bz}: o = 2; endcase", "level"),
    "string beside it": ("string s;\n  always_comb begin unique case (a) 1: o = 1; 2: o = 2; endcase s = \"x\"; end", "VM"),
}


def ordinary(exe, work):
    """What decides how a body with such a statement runs."""
    wrong = []

    def one(item):
        n, (name, (text, expected)) = item
        place = work / f"kind-{n}"
        place.mkdir()
        (place / "model.sv").write_text(f"""module top;
  logic ck = 0;
  logic [3:0] a = 0, b = 0, c = 0, d = 0, e = 0, o;
  always_ff @(posedge ck) b <= a;
  always_ff @(posedge ck) c <= b;
  always_ff @(posedge ck) d <= c;
  always_ff @(posedge ck) e <= d;
  // Enough other members for the functions of both kinds.
  logic [3:0] r [5];
  for (genvar i = 0; i < 5; i++) always_comb r[i] = ~a + 4'(i);
  if (1) begin : own
  {text}
  end
  initial for (int i = 0; i < 9; i++) begin
    #1 a = 4'(i); #1 ck = 1; #1 ck = 0; $display("%h %h %h %h", a, o, e, r[4]);
  end
endmodule
""")
        for state in (4, 2):
            _, rows = tiers(exe, place, "model.sv", state)
            row = next(row for row in rows if re.match(r"top\.own\.(always|initial)", row["name"]))
            if form(row) != expected:
                wrong.append((name, state, form(row)))
    with ThreadPoolExecutor(3) as pool:
        list(pool.map(one, enumerate(KINDS.items())))
    assert not wrong, wrong
    print(f"ordinary: {len(KINDS)} bodies")


# Of the kinds of assertion, 32 is unique, 64 unique0 and 128 priority.
CONTROLS = ("$assertcontrol(4);", "$assertcontrol(5);", "$assertcontrol(4, 32);", "$assertcontrol(5, 32);", "$assertcontrol(4, 128);",
            "$assertcontrol(5, 128);", "$assertcontrol(4, 160, 7, 0, top.g[1]);", "$assertcontrol(5, 255, 7, 0, top.g[2]);",
            "$assertcontrol(4, 64);", "$assertoff;", "$assertkill;", "$assertcontrol(1); $assertcontrol(4);")


def control(exe, work):
    """The assertion-control tasks reach the sites in generated code (20.11)."""
    def one(item):
        n, text = item
        place = work / f"control-{n}"
        place.mkdir()
        (place / "model.sv").write_text(f"""module top;
  logic ck = 0;
  logic [3:0] a = 0;
  logic [3:0] o [8], p [8];
  for (genvar i = 0; i < 8; i++) begin : g
    always_comb unique case (a) 4'(i): o[i] = 1; 1: o[i] = 2; endcase
    always_ff @(posedge ck) priority if (a[0]) p[i] <= 1; else if (a == 4'(i)) p[i] <= 2;
  end
  initial begin
    for (int i = 0; i < 12; i++) begin
      #1 a = 4'(i);
      if (i == 4) begin #0 #0 {text} end
      if (i == 8) $assertcontrol(3);
      #1 ck = 1;
      if (i == 6) begin #0 {text} end
      #1 ck = 0;
    end
  end
endmodule
""")
        return tuple(len(tiers(exe, place, "model.sv", state)[0]) for state in (4, 2))
    with ThreadPoolExecutor(3) as pool:
        counts = list(pool.map(one, enumerate(CONTROLS)))
    assert len(set(counts)) > 6, counts
    print(f"control: {len(CONTROLS)} calls, reports {sorted(set(counts))}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kirimasim", required=True)
    parser.add_argument("--group", required=True, choices=("matrix", "fork", "random", "ordinary", "control"))
    parser.add_argument("--first", type=int, default=0)
    parser.add_argument("--count", type=int, default=16)
    parser.add_argument("--work", type=Path)
    args = parser.parse_args()
    exe = str(Path(args.kirimasim).resolve())
    with tempfile.TemporaryDirectory() as temporary:
        work = (args.work or Path(temporary)).resolve()
        if args.group == "matrix":
            matrix(exe, work)
        elif args.group == "fork":
            forks(exe, work)
        elif args.group == "random":
            networks(exe, work, range(args.first, args.first + args.count))
        elif args.group == "control":
            control(exe, work)
        else:
            ordinary(exe, work)


if __name__ == "__main__":
    main()
