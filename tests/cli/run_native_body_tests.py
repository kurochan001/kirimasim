# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Generated bodies with locals, counted loops and values above 64 bits.

The group `loops` crosses the counter of a loop, its bound, its direction, its
place and its body. The group `wide` makes random statements over wide values:
selects, concatenations, conversions, conditional operators, arithmetic,
shifts, run-time elements and parts. The group `operations` crosses the
operators with widths around those of the words, both signednesses and values
at the ends of the range, with and without X and Z. The group `match` compares narrow and wide values with the items of
case, casez, casex and case-inside statements, whose bits of X and Z come from
literals and from signals. The group `parts` writes parts of locals at known
and run-time places, in and out of range. Every design runs on the VM, natively, with --tier-check and
without level functions, in both state modes, with X and Z among its inputs.
The group `ordinary` holds the bodies that stay in the VM. CODEGEN_SPEC
"Locals, counted loops and wide values" gives the rules."""

import argparse
import itertools
import json
import random
import re
import subprocess
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path


def run(exe, cwd, *args):
    result = subprocess.run([exe, *args], cwd=cwd, capture_output=True, text=True, timeout=300)
    if result.returncode:
        raise AssertionError((args, result.returncode, result.stdout[-1500:], result.stderr[-3000:]))
    return result.stdout


def tiers(exe, work, source, state):
    """Runs one design in every way and returns its output and tier report."""
    plain = run(exe, work, source, "--tier=vm", "--disable-pass=islands", f"--state={state}")
    report = work / f"tier-{state}.jsonl"
    native = run(exe, work, source, "--tier=native", f"--state={state}", f"--report-tier={report}")
    for name, other in (("native", native),
                        ("alone", run(exe, work, source, "--tier=native", "--disable-pass=islands", f"--state={state}")),
                        ("check", run(exe, work, source, "--tier-check", f"--state={state}"))):
        if other != plain:
            lines = [(a, b) for a, b in zip(plain.split("\n"), other.split("\n")) if a != b]
            raise AssertionError((str(work), name, state, lines[:3], len(plain), len(other)))
    return plain, [json.loads(line) for line in report.read_text().splitlines()]


COUNTERS = {"int": "int", "unsigned": "int unsigned", "byte": "byte", "four": "logic [5:0]", "integer": "integer"}
BOUNDS = {"literal": "6", "parameter": "N", "member": "C.rows", "power": "2**L", "expression": "N * 2 - 6",
          "part": "C.wide[70:65]", "sized": "6'd6", "signed": "6'sd6"}
STEPS = {"up": "for ({t} i = 0; i < {b}; i++)", "through": "for ({t} i = 1; i <= {b}; i++)",
         "two": "for ({t} i = 0; i < {b}; i += 2)", "down": "for ({t} i = {b} - 1; i > 0; i--)",
         "differ": "for ({t} i = 0; i != {b}; i++)"}
BODIES = {
    "elements": "{a}o[i] {n} in[i] ^ {w}'(i);",
    "nested": "for (int j = 0; j < 3; j++) {a}o[(i + j) % 8][j] {n} in[j][i % {w}];",
    "local": "begin automatic logic [{m}:0] v = in[i % 8]; if (v[0]) v = ~v; {a}o[i] {n} v ^ 1; end",
    "break": "begin if (in[i % 8][1:0] == 2'b11) break; {a}o[i] {n} ~in[i % 8]; end",
    "continue": "begin if (in[i % 8][1:0] == 2'b01) continue; {a}o[i] {n} in[i % 8] ^ 3; end",
    "found": "if (!hit && in[i % 8][0]) begin hit = 1'b1; {a}o[0] {n} {w}'(i); end",
}
PLACES = {"always_comb": ("always_comb begin {d} {b} end", "="),
          "always_ff": ("always_ff @(posedge ck) begin {d} {b} end", "<="),
          "always @*": ("always @* begin : own {d} {b} end", "=")}


def loop_design(cells, width):
    """One module for each cell; all of them read the same inputs."""
    text = [f"""package p;
  typedef struct packed {{ int unsigned rows; logic [99:0] wide; logic [3:0] tail; }} config_t;
endpackage
module top;
  logic ck = 0;
  logic [{width - 1}:0] in [8];
  initial begin
    for (int i = 0; i < 8; i++) in[i] = '0;
"""]
    values = random.Random(width)
    for step in range(14):
        k = values.randrange(8)
        digits = "".join(values.choice("0101xz" if step > 6 else "01") for _ in range(width))
        text.append(f"    #1 in[{k}] = {width}'b{digits}; #1 ck = 1; #1 ck = 0; show();\n")
    text.append("  end\n  function automatic void show();\n")
    for n in range(len(cells)):
        text.append(f"    for (int i = 0; i < 8; i++) $write(\"%h \", u{n}.o[i]); $display(\"{n}\");\n")
    text.append("  endfunction\n")
    for n in range(len(cells)):
        text.append(f"  m{n} u{n}(ck, in);\n")
    text.append("endmodule\n")
    for n, (counter, bound, step, body, place) in enumerate(cells):
        frame, assign = PLACES[place]
        own = "automatic logic hit = 1'b0;" if body == "found" else ""
        if place != "always_ff":
            own += " for (int k = 0; k < 8; k++) o[k] = '0;"
        loop = STEPS[step].format(t=COUNTERS[counter], b=BOUNDS[bound]) + " " + BODIES[body].format(
            a="", n=assign, w=width, m=width - 1)
        # The declaration of a local comes before the first statement.
        text.append(f"""module m{n} import p::*; #(parameter int N = 6, L = 3, parameter config_t C = '{{6, 100'd6 << 65, 4'd1}})
  (input logic ck, input logic [{width - 1}:0] in [8]);
  logic [{width - 1}:0] o [8];
  {frame.format(d=own, b=loop)}
endmodule
""")
    return "".join(text)


def loops(exe, work, part=None):
    cells = [c for c in itertools.product(COUNTERS, BOUNDS, STEPS, BODIES, PLACES)
             # A round past the array or a counter that wraps is not the point here.
             if not (c[1] == "power" and c[2] == "through") and not (c[2] == "two" and c[1] == "signed")]
    # Every pair of two dimensions, from a fixed order.
    order = random.Random(7)
    order.shuffle(cells)
    seen, chosen = set(), []
    for cell in cells:
        pairs = {(i, j, cell[i], cell[j]) for i in range(5) for j in range(i)}
        if not pairs <= seen:
            seen |= pairs
            chosen.append(cell)
    groups = [chosen[i:i + 12] for i in range(0, len(chosen), 12)]

    def one(job):
        n, width = job
        place = work / f"loops-{n}-{width}"
        place.mkdir()
        (place / "model.sv").write_text(loop_design(groups[n], width))
        for state in (4, 2):
            _, rows = tiers(exe, place, "model.sv", state)
            for row in rows:
                if match := re.match(r"top\.u(\d+)\.always", row["name"]):
                    cell = groups[n][int(match[1])]
                    # A local above 64 bits keeps its body in the VM.
                    reason = "process-frame" if cell[3] == "local" and width > 64 else None
                    assert row["rejection"] == reason, (cell, width, state, row["rejection"], str(place))
        return len(groups[n])
    with ThreadPoolExecutor(3) as pool:
        cases = sum(pool.map(one, itertools.product(range(len(groups)), (4, 100))))
    print(f"loops: {cases} cells")


class Random:
    """Random statements of one module over wide and narrow signals."""

    def __init__(self, seed):
        self.r = random.Random(seed)
        self.widths = [self.r.choice((1, 5, 32, 63, 64, 65, 100, 127, 128, 129, 200)) for _ in range(5)]
        self.kinds = [self.r.choice(("logic", "logic", "bit")) for _ in range(5)]
        self.signs = [self.r.choice(("", "", " signed")) for _ in range(5)]

    def bits(self, width, known=False):
        digits = "01" if known or self.r.random() < 0.6 else "01xz"
        return f"{width}'b" + "".join(self.r.choice(digits) for _ in range(width))

    def index(self):
        return self.r.choice(("n", "n", "n[4:0]", "k", str(self.r.randrange(70)), "m", "-1", "n + 60"))

    def leaf(self, width):
        """An operand of exactly this width."""
        i = self.r.randrange(5)
        own = self.widths[i]
        kind = self.r.random()
        if kind < 0.2:
            return self.bits(width)
        if kind < 0.3 and width <= 200:
            return f"P[{(low := self.r.randrange(301 - width)) + width - 1}:{low}]"
        if own == width:
            return self.r.choice((f"s{i}", f"s{i}", f"a{i}[{self.r.choice(('n', 'k', '1', 'n[1:0]'))}]"))
        if own > width:
            if self.r.random() < 0.5:
                return f"s{i}[{self.index()} +: {width}]"
            return f"s{i}[{(low := self.r.randrange(own - width + 1)) + width - 1}:{low}]"
        return f"{width}'(s{i})"

    def value(self, width, depth=2):
        kind = self.r.random()
        if depth == 0 or kind < 0.2:
            return self.leaf(width)
        if kind < 0.45 and width > 1:
            parts, left = [], width
            while left:
                n = left if len(parts) > 3 else self.r.randrange(1, left + 1)
                parts.append(self.value(n, depth - 1))
                left -= n
            return "{" + ", ".join(parts) + "}"
        if kind < 0.52:
            n = self.r.choice([d for d in range(1, width + 1) if width % d == 0])
            return f"{{{width // n}{{{self.value(n, depth - 1)}}}}}"
        if kind < 0.7:
            return f"({self.leaf(1)} ? {self.value(width, depth - 1)} : {self.value(width, depth - 1)})"
        if kind < 0.8:
            return f"({self.value(width, depth - 1)} {self.r.choice('&|^+-*&|^+-*&|^+-*/%')} {self.value(width, depth - 1)})"
        if kind < 0.85:
            if self.r.random() < 0.3:
                return f"({self.leaf(width)} {self.r.choice(('<<', '>>', '>>>'))} {self.leaf(self.r.choice((1, 6, 8)))})"
            return f"{self.r.choice('~~-')}{self.leaf(width)}"
        if width == 1 and kind < 0.95:
            n = self.r.choice((8, 64, 65, 128, 140))
            if kind < 0.86:
                return f"{self.r.choice(('$onehot', '$onehot0', '$isunknown'))}({self.value(n, depth - 1)})"
            if kind < 0.88:
                return f"({self.r.choice(('&', '|', '^', '~&', '~|', '~^', '!'))}{self.leaf(n)})"
            if kind < 0.91:
                return f"({self.value(n, depth - 1)} {self.r.choice(('<', '<=', '>', '>=', '&&', '||'))} {self.value(n, depth - 1)})"
            return f"({self.value(n, depth - 1)} {self.r.choice(('==', '!=', '===', '!==', '==?', '!=?'))} {self.value(n, depth - 1)})"
        if kind > 0.98:
            n = self.r.choice((8, 64, 65, 140))
            which = self.r.choice(("'1", "'x", "'z, 1'b0", "'x, 'z", self.leaf(1)))
            return f"{width}'($countbits({self.value(n, depth - 1)}, {which}))"
        n = self.r.randrange(1, width + 1) if self.r.random() < 0.7 else self.r.randrange(width, width + 130)
        return f"{width}'({self.r.choice(('$signed', '$unsigned'))}({self.value(n, depth - 1)}))"

    def statement(self, target, assign):
        """A write to the output `target`, or to a part or an element of it."""
        width = self.widths[target]
        kind = self.r.random()
        if kind < 0.45:
            return f"o{target} {assign} {self.value(width)};"
        if kind < 0.65:
            n = self.r.randrange(1, width + 1)
            return f"o{target}[{self.index()} +: {n}] {assign} {self.value(n)};"
        if kind < 0.8:
            return f"e{target}[{self.r.choice(('n', 'k', '2', 'n[1:0]'))}] {assign} {self.value(width)};"
        if kind < 0.9:
            n = self.r.randrange(1, width + 1)
            return f"e{target}[{self.r.choice(('n', 'k', '1'))}][{self.index()} +: {n}] {assign} {self.value(n)};"
        return (f"if ({self.leaf(1)}) o{target} {assign} {self.value(width)}; "
                f"else o{target} {assign} {self.value(width, 1)};")

    def design(self):
        lines = ["module top;", "  logic ck = 0;", "  logic [6:0] n = 0;", "  int k = 0;", "  logic signed [7:0] m = 0;",
                 f"  localparam logic [300:0] P = {self.bits(301)};"]
        show = []
        for i in range(5):
            t = f"{self.kinds[i]}{self.signs[i]} [{self.widths[i] - 1}:0]"
            lines += [f"  {t} s{i} = 0, o{i}, a{i} [4], e{i} [4];"]
            show += [f"o{i}", *(f"e{i}[{j}]" for j in range(4))]
        for i in range(5):
            seq = self.r.random() < 0.4
            body = " ".join(self.statement(i, "<=" if seq else "=") for _ in range(self.r.randrange(1, 4)))
            if seq:
                lines.append(f"  always_ff @(posedge ck) begin {body} end")
            else:
                lines.append(f"  always_comb begin o{i} = '0; for (int q = 0; q < 4; q++) e{i}[q] = '0; {body} end")
        lines.append("  initial begin")
        lines += [f"    for (int q = 0; q < 4; q++) a{i}[q] = '0;" for i in range(5)]
        for step in range(16):
            i = self.r.randrange(5)
            lines.append("    #1 " + self.r.choice((
                f"s{i} = {self.bits(self.widths[i])};", f"a{i}[{self.r.randrange(4)}] = {self.bits(self.widths[i])};",
                f"n = {self.r.choice((self.r.randrange(128), self.r.randrange(4)))};", f"k = {self.r.randrange(-3, 130)};",
                f"m = {self.r.randrange(-9, 100)};", "n = 7'b0x1;" if step > 8 else "n = 2;")))
            lines.append("    #1 ck = 1; #1 ck = 0;")
            lines.append("    $display(\"" + " ".join(["%h"] * len(show)) + "\", " + ", ".join(show) + ");")
        return "\n".join([*lines, "  end", "endmodule", ""])


def wide(exe, work, seeds):
    def one(seed):
        place = work / f"wide-{seed}"
        place.mkdir()
        (place / "model.sv").write_text(Random(seed).design())
        done = kept = 0
        for state in (4, 2):
            _, rows = tiers(exe, place, "model.sv", state)
            for row in rows:
                if "always" in row["name"]:
                    done += row["generation"] == "available"
                    kept += row["generation"] != "available"
                    assert row["generation"] == "available", (seed, state, row["name"], row["rejection"])
        return done, kept
    with ThreadPoolExecutor(3) as pool:
        results = list(pool.map(one, seeds))
    print(f"wide: {len(results)} designs, {sum(d for d, _ in results)} bodies generated")


def match_design(seed):
    """One process for each statement; the items are near the subject's value."""
    r = random.Random(seed)
    lines = ["module top;", "  logic ck = 0;"]
    drive, show = [], []
    for n in range(12):
        width = r.choice((1, 4, 7, 32, 63, 64, 65, 100, 128, 129))
        kind = r.choice(("casez", "casez", "casex", "casex", "case"))
        base = [r.choice("01") for _ in range(width)]

        def near(marks, few=2):
            """The base value with a few digits replaced."""
            digits = base[:]
            for _ in range(r.randrange(few + 1)):
                digits[r.randrange(width)] = r.choice("01")
            for _ in range(r.randrange(width + 1) if marks else 0):
                digits[r.randrange(width)] = r.choice(marks)
            return f"{width}'b" + "".join(digits)
        inside = kind == "case" and r.random() < 0.7
        items = []
        for k in range(r.randrange(2, 5)):
            item = f"i{n}" if r.random() < 0.3 else near({"casez": "z?", "casex": "xz?", "case": "xz?" if inside else ""}[kind])
            items.append(f"{item}: o{n} {'<=' if n % 3 == 0 else '='} {k + 1};")
        own = r.choice(("", "", "unique0 ", "priority "))
        text = f"{own}{kind} (s{n}){' inside' if inside else ''} {' '.join(items)} default: o{n} {'<=' if n % 3 == 0 else '='} 7; endcase"
        t = r.choice(("logic", "logic", "bit"))
        lines.append(f"  {t} [{width - 1}:0] s{n} = 0, i{n} = 0;\n  logic [2:0] o{n};")
        lines.append(f"  always_ff @(posedge ck) {text}" if n % 3 == 0 else f"  always_comb {text}")
        drive += [f"s{n} = {near(r.choice(('', 'x', 'z', 'xz')), 1)};" for _ in range(6)]
        drive += [f"i{n} = {near(r.choice(('', 'x', 'z', 'xz')), 1)};" for _ in range(3)]
        show.append(f"o{n}")
    r.shuffle(drive)
    lines.append("  initial begin")
    for i in range(0, len(drive), 5):
        lines.append(f"    #1 {' '.join(drive[i:i + 5])}\n    #1 ck = 1; #1 ck = 0; $display(\"{'%h ' * len(show)}\", {', '.join(show)});")
    return "\n".join([*lines, "  end", "endmodule", ""])


def match(exe, work, seeds):
    def one(seed):
        place = work / f"match-{seed}"
        place.mkdir()
        (place / "model.sv").write_text(match_design(seed))
        values = set()
        for state in (4, 2):
            output, rows = tiers(exe, place, "model.sv", state)
            values |= set(output.split())
            for row in rows:
                if "always" in row["name"]:
                    assert row["generation"] == "available", (seed, state, row["name"], row["rejection"])
        return values
    with ThreadPoolExecutor(3) as pool:
        values = set().union(*pool.map(one, seeds))
    assert {"1", "2", "3", "4", "7"} <= values, values
    print(f"match: {len(seeds)} designs")


def parts_design(seed):
    """Processes whose locals are written in parts, at known and run-time places."""
    r = random.Random(seed)
    lines = ["module top;", "  logic ck = 0;", "  logic [63:0] s = 0;", "  logic [6:0] n = 0;", "  logic signed [4:0] m = 0;"]
    show = []
    for p in range(8):
        clocked = p % 3 == 0
        sizes = [r.choice((2, 5, 8, 31, 32, 33, 64)) for _ in range(3)]
        text = [f"automatic {r.choice(('logic', 'logic', 'bit'))}{r.choice(('', ' signed'))} [{w - 1}:0] l{i}"
                f"{r.choice((f' = {w}&(s)', '', chr(32) + '= ' + chr(39) + '0'))};".replace("&", "'") for i, w in enumerate(sizes)]
        text += ["automatic struct packed { logic [6:0] a; logic [2:0][4:0] b; bit [9:0] c; } r = '0;",
                 "automatic logic [3:0][7:0] q = s[31:0];"]

        def index(inner=False):
            return r.choice(("n", "n[2:0]", "n[4:0]", "m", "i", "n[3:0] - 2", *(() if inner else ("2", "-1"))))

        def write():
            i = r.randrange(3)
            k = r.randrange(1, sizes[i] + 1)
            low = r.randrange(sizes[i] - k + 1)
            return r.choice((
                f"l{i}[{index()}] = s[{r.randrange(64)}];", f"l{i}[{index()} +: {k}] = s[n[5:0] +: {k}];",
                f"l{i}[{index()} -: {k}] = {k}'(s >> {low});", f"l{i}[{low + k - 1}:{low}] = l{(i + 1) % 3};",
                f"l{i} = l{(i + 1) % 3} ^ {sizes[i]}'(n);", f"q[{index()}] = l{i};", f"q[{r.randrange(4)}][{index(True)}] = s[3];",
                f"r.b[{index(True)}] = l{i};", f"r.a[{index(True)} +: 3] = s[9:7];", f"r.c[{index(True)}] = s[1];", f"r.b[1][{index(True)}] = m[0];"))
        # The last body is long enough to be generated in several functions.
        body = " ".join(write() for _ in range(80 if p == 7 else r.randrange(2, 5)))
        body += f" for (int i = 0; i < {r.randrange(2, 9)}; i++) begin {write()} if (s[i]) {write()} end"
        body = " ".join(text) + " " + body
        # The index i belongs to the loop; outside it a signal takes its place.
        head, loop = body.split(" for (int i", 1)
        head = re.sub(r"\bi\b", "n", head)
        t = "<=" if clocked else "="
        out = f"o{p} {t} {{l0, l1, l2, r, q}};"
        width = sum(sizes) + 32 + 32
        lines.append(f"  logic [{width - 1}:0] o{p};")
        lines.append(f"  {'always_ff @(posedge ck)' if clocked else 'always_comb'} begin {head} for (int i{loop} {out} end")
        show.append(f"o{p}")
    lines.append("  initial begin")
    for step in range(14):
        digits = "".join(r.choice("0101xz" if step % 4 == 3 else "01") for _ in range(64))
        lines.append(f"    #1 s = 64'b{digits}; n = {r.choice((r.randrange(128), r.randrange(8)))}; m = {r.randrange(-16, 16)};"
                     f"{' n[1] = 1' + chr(39) + 'bx;' if step % 5 == 4 else ''}")
        lines.append(f"    #1 ck = 1; #1 ck = 0; $display(\"{'%h ' * len(show)}\", {', '.join(show)});")
    return "\n".join([*lines, "  end", "endmodule", ""])


def parts(exe, work, seeds):
    def one(seed):
        place = work / f"parts-{seed}"
        place.mkdir()
        (place / "model.sv").write_text(parts_design(seed))
        for state in (4, 2):
            _, rows = tiers(exe, place, "model.sv", state)
            for row in rows:
                if "always" in row["name"]:
                    assert row["generation"] == "available", (seed, state, row["name"], row["rejection"])
    with ThreadPoolExecutor(3) as pool:
        list(pool.map(one, seeds))
    print(f"parts: {len(seeds)} designs")


OPERATORS = {
    # name: the operator over x and y of w bits and the amount n of 8 bits
    **{name: f"x {op} y" for name, op in {
        "add": "+", "subtract": "-", "multiply": "*", "and": "&", "or": "|", "xor": "^", "xnor": "~^", "less": "<", "at most": "<=",
        "more": ">", "at least": ">=", "equal": "==", "differ": "!=", "case equal": "===", "both": "&&", "either": "||"}.items()},
    **{name: f"{op}x" for name, op in {
        "negate": "-", "invert": "~", "all": "&", "not all": "~&", "any": "|", "none": "~|", "parity": "^", "even": "~^", "not": "!"}.items()},
    "left": "x << n", "right": "x >> n", "arithmetic right": "x >>> n", "one and a narrow one": "x && n", "a narrow one or one": "n || x",
    "plus a constant": "x + 3", "less than a constant": "x < 'h1_0000_0000_0000_0000", "order of the left": "y < x", "sum compared": "x + y < x",
    "product shifted": "(x * y) >> 1", "product compared": "x * y == x * 5",
}


def operations(exe, work):
    def one(item):
        w, sign = item
        place = work / f"operations-{w}{sign.strip()}"
        place.mkdir()
        lines = ["module top;", f"  logic{sign} [{w - 1}:0] x = 0, y = 0;", "  logic [7:0] n = 0;"]
        for i, text in enumerate(OPERATORS.values()):
            lines.append(f"  logic [{w - 1}:0] o{i}; always_comb o{i} = {text};")
        ends = ["'0", "'1", f"{w}'(1)", f"{{1'b1, {w - 1}'b0}}", f"{{1'b0, {{{w - 1}{{1'b1}}}}}}", f"{w}'(64'hffff_ffff_ffff_ffff)",
                f"{{{w // 5 + 1}{{5'b10110}}}}", f"{{{w // 7 + 1}{{7'b0100111}}}}", f"{w}'(64'h1_0000_0001) << 40"]
        doubt = [f"{{1'bx, {w - 1}'b0}}", f"{{1'bz, {{{w - 1}{{1'b1}}}}}}", f"{w}'(4'b01x1)", f"{{{w}{{1'bx}}}}"]
        lines += ["  initial begin"]
        for i, first in enumerate(ends + doubt):
            for j, second in enumerate(ends + doubt[i % 4:i % 4 + 1]):
                amount = ("0", "1", "63", "64", "65", str(w - 1), str(w), "200", "8'b1x")[(i * 3 + j) % 9]
                lines.append(f"    #1 x = {first}; y = {second}; n = {amount}; #1 show();")
        shown = ", ".join(f"o{i}" for i in range(len(OPERATORS)))
        lines += ["  end", f"  function automatic void show(); $display(\"%0d{' %h' * len(OPERATORS)}\", $time, {shown}); endfunction",
                  "endmodule", ""]
        (place / "model.sv").write_text("\n".join(lines))
        for state in (4, 2):
            _, rows = tiers(exe, place, "model.sv", state)
            for name, row in zip(OPERATORS, (row for row in rows if "always" in row["name"]), strict=True):
                assert row["generation"] == "available", (w, sign, name, row["rejection"])
    sizes = [(w, sign) for w in (33, 64, 65, 96, 127, 128, 129, 200) for sign in ("", " signed")]
    with ThreadPoolExecutor(3) as pool:
        list(pool.map(one, sizes))
    print(f"operations: {len(OPERATORS)} operators, {len(sizes)} types")


KEPT = {
    # name: declarations, body, how it runs: a reason of the report, or the
    # form of its evaluation ("level" or "alone").
    "local above 64 bits": ("", "always_comb begin automatic logic [64:0] v = {in, in[0]}; o = v[64:1] ^ 64'(v[0]); end", "process-frame"),
    "local of 64 bits": ("", "always_comb begin automatic logic [63:0] v = ~in; o = {v[0], v[63:1]}; end", "level"),
    "part of a local": ("", "always_comb begin automatic logic [63:0] v = in; v[in[5:0] +: 9] = ~in[8:0]; o = v; end", "level"),
    "long block": ("", "always_comb begin automatic logic [63:0] v = in; "
                   + "v = {v[62:0], ^v[7:0]}; v[in[5:0]] = v[3]; " * 40 + "o = v; end", "level"),
    "long round of a loop": ("", "always_comb begin automatic logic [63:0] v = in; for (int i = 0; i < 9; i++) begin "
                             + "v = {v[62:0], ^v[7:0]}; v[in[5:0] + i] = v[i]; " * 40 + "end o = v; end", "level"),
    "long block that runs alone": ("", "always_comb begin automatic logic [63:0] v = in; for (int i = 0; i < 400; i++) begin "
                                   + "v = {v[62:0], ^v[7:0]}; v[in[5:0] + i] = v[i]; " * 40 + "end o = v; end", "alone"),
    "counter written in part": ("", "always_comb begin o = in; for (int i = 0; i < 9; i++) begin o[i] = ~in[i]; i[0] = 1'b1; end end",
                                "process-frame"),
    "local array": ("", "always_comb begin automatic logic [7:0] v [2] = '{in[7:0], in[15:8]}; o = 64'(v[in[0]]); end", "process-frame"),
    "real local": ("", "always_comb begin automatic real v = in[7:0]; o = 64'(int'(v * 2.0)); end", "process-frame"),
    "bound of a signal": ("", "always_comb begin o = 0; for (int i = 0; i < in[3:0]; i++) o[i] = in[i + 8]; end", "process-frame"),
    "counter stepped twice": ("", "always_comb begin o = 0; for (int i = 0; i < 9; i++) begin o[i] = in[i]; if (in[i]) i++; end end",
                              "process-frame"),
    "4,096 rounds": ("", "always_comb begin o = in; for (int i = 0; i < 4096; i++) o = ~o; end", "level"),
    "4,097 rounds": ("", "always_comb begin o = in; for (int i = 0; i < 4097; i++) o = ~o; end", "process-frame"),
    "too many steps": ("", "always_comb begin o = in; for (int i = 0; i < 100; i++) for (int j = 0; j < 100; j++)"
                       " o = {o[62:0], o[63] ^ in[(i + j) % 64]}; end", "alone"),
    "assignments of 4,096 rounds": ("logic [15:0] m [4096] = '{default: 0};",
                                    "always_ff @(posedge ck) for (int i = 0; i < 4096; i++) m[i] <= in[15:0];\n"
                                    "  assign o = 64'(m[in[11:0]]);", "level"),
    "assignments of two loops": ("logic [15:0] m [4096] = '{default: 0};",
                                 "always_ff @(posedge ck) begin for (int i = 0; i < 4095; i++) m[i] <= in[15:0];"
                                 " m[4095] <= in[15:0]; m[0] <= 1; end\n  assign o = 64'(m[in[11:0]]);", "alone"),
    "part past the end": ("logic [199:0] w = 0;", "always_ff @(posedge ck) w[in[6:0] + 60 +: 137] <= {in[8:0], in, ~in};\n"
                          "  assign o = w[199:136];", "level"),
    "part of a wide constant": ("localparam logic [199:0] W = {3{67'h2b3c4d5e6f7081923}};", "always_comb o = 64'(W[in[6:0] +: 8]);", "level"),
    "wide addition": ("logic [99:0] w;", "always_comb w = {in, in[35:0]} + 100'd3;\n  assign o = w[99:36];", "level"),
    "wide division": ("logic [99:0] w;", "always_comb w = {in, in[35:0]} / 100'd3;\n  assign o = w[99:36];", "level"),
    "wide power": ("logic [99:0] w;", "always_comb w = {in, in[35:0]} ** in[1:0];\n  assign o = w[99:36];", "instruction pow"),
    "narrowed wide value": ("logic [99:0] w; assign w = {in, in[35:0]};", "always_comb o = 64'(8'(w) == in[7:0]);", "level"),
    "wide comparison": ("logic [99:0] w; assign w = {in, in[35:0]};", "always_comb o = 64'(w == {w[49:0], w[99:50]});", "level"),
}


def ordinary(exe, work):
    """What decides whether a body runs in a level function, alone, or on the VM."""
    def one(item):
        n, (name, (declarations, body, expected)) = item
        place = work / f"kept-{n}"
        place.mkdir()
        (place / "model.sv").write_text(f"""module top;
  logic ck = 0;
  logic [63:0] in = 0, o;
  logic [3:0] a = 0, b = 0, c = 0;
  {declarations}
  always_ff @(posedge ck) a <= in[3:0];
  always_ff @(posedge ck) b <= a;
  always_ff @(posedge ck) c <= b;
  // Enough other members for the functions of both kinds.
  logic [3:0] r [5];
  for (genvar i = 0; i < 5; i++) always_comb r[i] = ~in[i +: 4];
  if (1) begin : own
  {body}
  end
  initial begin
    for (int i = 1; i < 9; i++) begin
      #1 in = 64'h9e3779b97f4a7c15 * 64'(i * i);
      if (i > 6) in[i] = 1'bx;
      #1 ck = 1; #1 ck = 0; $display("%h %h %h %h", in, o, c, r[4]);
    end
  end
endmodule
""")
        for state in (4, 2):
            _, rows = tiers(exe, place, "model.sv", state)
            row = next(row for row in rows if row["name"].startswith("top.own.always"))
            form = row["rejection"] or ("level" if row["fused_evals"] else "alone" if row["native_calls"] else "none")
            if form != expected:
                wrong.append((name, state, form))
    wrong = []
    with ThreadPoolExecutor(3) as pool:
        list(pool.map(one, enumerate(KEPT.items())))
    assert not wrong, wrong
    print(f"ordinary: {len(KEPT)} bodies")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--kirimasim", required=True)
    parser.add_argument("--group", choices=("loops", "wide", "operations", "match", "parts", "ordinary"))
    parser.add_argument("--first", type=int, default=0)
    parser.add_argument("--count", type=int, default=12)
    args = parser.parse_args()
    exe = str(Path(args.kirimasim).resolve())
    with tempfile.TemporaryDirectory() as root:
        work = Path(root)
        if args.group in (None, "loops"):
            loops(exe, work)
        if args.group in (None, "wide"):
            wide(exe, work, range(args.first, args.first + args.count))
        if args.group in (None, "operations"):
            operations(exe, work)
        if args.group in (None, "match"):
            match(exe, work, range(args.first, args.first + args.count))
        if args.group in (None, "parts"):
            parts(exe, work, range(args.first, args.first + args.count))
        if args.group in (None, "ordinary"):
            ordinary(exe, work)


if __name__ == "__main__":
    main()
