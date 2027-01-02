#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Marks of level functions for what other work writes, or finds waiting
(4.4.2, 4.6, 4.7, 9.2.2.2, 10.4.2). The matrix crosses who writes a signal
that an island of a dozen members reads with the kind of the signal, with who
reads it, and with what looks at the results. The random designs hold islands
of several sizes, clocks, loops, and processes that print or write among them.
Every design runs without islands, on the VM, natively and with --tier-check,
in both state modes, with the same output and logical counters. CODEGEN_SPEC
"Level functions in a static island" gives the rules."""
import argparse
import itertools
import random
import re
import subprocess
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from run_level_functions_tests import run, tiers

# The signal, and the place of the four bits that the readers use.
SIGNALS = {
    "scalar": ("logic [7:0] s;", "s", 8, "s[5:2]"),
    "two-state": ("bit [7:0] s;", "s", 8, "s[5:2]"),
    "wide": ("logic [135:0] s;", "s", 136, "s[66:63]"),
    "array": ("logic [7:0] s [3];", "s[1]", 8, "s[1][5:2]"),
    "one-element array": ("logic [7:0] s [1];", "s[0]", 8, "s[0][5:2]"),
    "wide array": ("logic [69:0] s [2];", "s[1]", 70, "s[1][66:63]"),
}
# What writes it. V and U are the two values of a step, and D its delay. `go`
# also wakes a process that waits before the island, so that it is queued
# before, between or after the island's work.
WRITERS = {
    "process": "#D s = V;",
    "process twice": "#D s = V; s = U;",
    "around another island": "#D s = V; other = other + 1; s = U;",
    "around another process": "#D s = V; go = ~go; s = U;",
    "after a process": "#D go = ~go; s = V;",
    "assignment": "#D s <= V; go <= ~go; s <= #0 U;",
    "member": "#D in = V;",
    "member behind a process": "#D go = ~go; in = V;",
    "member before a process": "#D in = V; go = ~go;",
}
# How the members of the first level read it.
SHAPES = ("plain", "loop", "mixed")
LOOKS = ("nothing", "event", "late-event")
STEPS = ["4'd1", "4'd3", "4'bx01z", "4'd3", "4'd0", "4'd0", "4'd7", "4'bzzzz", "4'd9", "4'd1"]


def cell(n, writer, signal, shape, look):
    declared, target, width, read = SIGNALS[signal]
    text = [f"module cell{n};", f"  // {writer}, {signal}, {shape}",
            f"  {declared} logic [{width - 1}:0] in = 0; logic go = 0; logic [3:0] other = 0;",
            "  wire [3:0] a [8], b [4]; logic [3:0] c, d, e, l = 0, m = 0, elsewhere;"]
    # A process that waits before the members, and then writes for them.
    text.append(f'  always @(go) $display("go {n} %0t %b %b %b", $time, a[0], c, d);')
    members = [f"  assign a[{i}] = {read} ^ {i};" for i in range(8)]
    if shape == "loop":
        members[2:4] = [f"  always_comb l = ({read} & 4'd3) | (m & 4'd12);",
                        f"  always_comb m = ({read} & 4'd12) | (l & 4'd3);"]
    elif shape == "mixed":
        # The VM runs this one, between the members of the function.
        members[3] = (f"  always_comb begin e = {read}; while (e[3] === 1'b0 && e != 0) e = e << 1; end")
    text += members
    text += [f"  assign b[{i}] = a[{2 * i}] + a[{2 * i + 1}] + l;" for i in range(4)]
    text += ["  always_comb c = b[0] ^ b[1] ^ m;", "  always_comb d = b[2] ^ b[3] ^ c;",
             "  always_comb elsewhere = ~other;"]
    if writer.startswith("member"):
        # Not a level function's store: a loop of unknown length stays in the VM.
        # The others wake with it, so that the batch takes the functions.
        text.append(f"  logic [3:0] k; always_comb begin k = in[3:0]; "
                    f"while (k[3] === 1'b0 && k != 0) k = k << 1; {target} = in; end")
        text += ["  wire [3:0] near [4];", *(f"  assign near[{i}] = in[3:0] + {i};" for i in range(4))]
    wait = f'$display("event {n} %0t %b %b %b %b", $time, {read}, a[5], c, d);'
    if look == "event":
        text += [f"  always @(a[1]) {wait}", f"  always @(d) {wait}"]
    elif look == "late-event":
        text.append(f"  initial begin #45; forever @(a[1]) {wait} end")
    text.append("  initial begin")
    start = n * 100 + 1
    for i, (value, after) in enumerate(zip(STEPS, STEPS[3:] + STEPS[:3])):
        line = WRITERS[writer]
        for name, new in (("D", str(start if i == 0 else 4)), ("V", f"{{{(width + 3) // 4}{{{value}}}}}"),
                          ("U", f"{{{(width + 3) // 4}{{{after}}}}}"), ):
            line = line.replace(name, new)
        text.append("    " + line.replace(" s ", f" {target} ") +
                    f' #1 $display("settled {n} %b %b %b %b", a[7], b[3], c, d);')
    text += ["  end", "endmodule"]
    return "\n".join(text)


def judge(exe, work, state, *flags):
    """The settled values without islands, and the tiers against each other."""
    flat = run(exe, work, f"--state={state}", "--disable-pass=islands", *flags, "model.sv").stdout
    output, rows = tiers(exe, work, "model.sv", state, *flags)
    settled = [[line for line in lines if line.startswith("settled")]
               for lines in (flat.splitlines(), output)]
    assert settled[0] == settled[1] and settled[0], (work, state, settled)
    return rows


def fewest_rounds(exe, work, state):
    """The least limit with which every loop settles. The last two rounds that
    it allows take the ordinary path, in the middle of a batch."""
    for limit in range(3, 8):
        flag = f"--max-scc-iter={limit}"
        if not subprocess.run([exe, f"--state={state}", "--tier=vm", flag, "model.sv"], cwd=work,
                              capture_output=True, timeout=600).returncode:
            return flag
    raise AssertionError((work, state))


# Width and element count determine which waits need marks (RUNTIME_ABI,
# "Level functions of a static island"). Include both sides of each limit.
ARRAYS = (
    ("logic [7:0]", "[1]", "[0]"),
    ("logic [7:0]", "[0:0]", "[0]"),
    ("logic [7:0]", "[3:3]", "[3]"),
    ("logic [7:0]", "[1][1]", "[0][0]"),
    ("bit [7:0]", "[1]", "[0]"),
    ("logic", "[1]", "[0]"),
    ("logic [63:0]", "[1]", "[0]"),
    ("struct packed {logic [3:0] hi, lo;}", "[1]", "[0]"),
    ("logic [64:0]", "[1]", "[0]"),
    ("logic [7:0]", "[2]", "[1]"),
    ("logic [7:0]", "[1][3]", "[0][2]"),
)


def split_marks(exe, root):
    """Each bit store needs only its own and its nibble's change test."""
    for state in (2, 4):
        work = root / f"split-{state}"
        work.mkdir()
        source = work / "split.sv"
        source.write_text("""module top;
  logic [63:0] a = 0, bus;
  wire [63:0] x, y;
  for (genvar i = 0; i < 64; i++) begin
    always_comb bus[i] = a[i];
    assign x[i] = bus[i];
    assign y[i] = ^bus[i / 4 * 4 +: 4];
  end
  initial begin
    for (int j = 0; j < 64; j++) begin
      #1 a[j] = 1;
      #1 $display("%h %h", x, y);
    end
    $finish;
  end
endmodule
""")
        lines, rows = tiers(exe, work, source, state)
        assert lines == [f"{(1 << n) - 1:016x} {((15 << ((n - 1) // 4 * 4)) if n % 2 else 0):016x}"
                         for n in range(1, 65)], lines
        assert any(row["fused_evals"] for row in rows.values()), rows
        # A correct run can still emit all 80 tests at each of 64 stores.
        # Check the masks in the level functions as well as the results.
        pairs = set()
        for model in (work / "cache").rglob("model.cpp"):
            for line in model.read_text().splitlines():
                if "if (changed) {" in line:
                    masks = re.findall(r"changed&(\d+)ULL", line)
                    assert len(masks) == 2, (state, masks)
                    pairs.add(tuple(sorted(map(int, masks))))
        assert pairs == {(1 << i, 15 << (i // 4 * 4)) for i in range(64)}, (state, pairs)


def array_marks(exe, root):
    """Each set of readers should run together, including behind an input port."""
    work = root / "arrays"
    work.mkdir()
    modules, instances = [], []
    for i, (kind, dims, index) in enumerate(ARRAYS):
        modules.append(f"""module bank{i}(input logic [7:0] value);
  {kind} s {dims};
  always_comb s{index} = value;
  wire [7:0] y [8];
  for (genvar k = 0; k < 8; k++) assign y[k] = 8'(s{index}) + 8'(k);
  final $display("settled {i} %h %h", y[0], y[7]);
endmodule""")
        instances.append(f"  bank{i} b{i}(value);")
    modules.append("""module reader #(parameter int N = 2)(input logic [7:0] s [N-1:0]);
  wire [7:0] y [8];
  for (genvar k = 0; k < 8; k++) assign y[k] = s[0] + 8'(k);
  final $display("settled port %h %h", y[0], y[7]);
endmodule""")
    modules += ["module top;", "  logic [7:0] value = 0, bus [0:0];", *instances,
                "  always_comb bus[0] = value;", "  reader #(.N(1)) port_read(bus);",
                "  initial begin repeat (16) #1 value += 1; #1 $finish; end", "endmodule", ""]
    (work / "model.sv").write_text("\n".join(modules))
    for state in (2, 4):
        rows = judge(exe, work, state)
        for name in [*(f"b{i}" for i in range(len(ARRAYS))), "port_read"]:
            assert any(row["fused_evals"] for path, row in rows.items()
                       if path.startswith(f"top.{name}.")), (state, name)


def matrix(exe, root, look):
    cells = [*itertools.product(WRITERS, SIGNALS, SHAPES)]
    for n in range(3):
        part = cells[len(cells) * n // 3:len(cells) * (n + 1) // 3]
        work = root / f"{look}-{n}"
        work.mkdir()
        names = [f"cell{i}" for i in range(len(part))]
        text = [cell(i, *one, look) for i, one in enumerate(part)]
        text += ["module top;", *(f"  {name} {name}_i();" for name in names),
                 f"  initial #{len(part) * 100 + 100} $finish;", "endmodule", ""]
        (work / "model.sv").write_text("\n".join(text))
        for state in (2, 4):
            rows = judge(exe, work, state)
            for i, one in enumerate(part):
                own = [row for name, row in rows.items()
                       if name.startswith(f"top.cell{i}_i.") and row["island"] is not None]
                fused = sum(row["fused_evals"] > 0 for row in own)
                assert fused >= 12, (state, one, look, own)
    return len(cells)


# How often each kind of member comes. The second set has many loops and members on the VM.
KINDS = ("elements", "assign", "branch", "for", "loop", "vm")
WEIGHTS = ((8, 37, 35, 8, 6, 6), (2, 30, 15, 3, 25, 25))


def design(seed, name, weights=WEIGHTS[0]):
    """A module with random islands and processes, which prints every signal at its end."""
    r = random.Random(seed)
    declared, body, widths = [], [], {}
    inputs = []
    for i in range(r.randrange(2, 6)):
        inputs.append(f"in{i}")
        widths[f"in{i}"] = (r.choice((1, 4, 8, 32, 70)), 0)
        declared.append(f"logic [{widths[f'in{i}'][0] - 1}:0] in{i} = 0;")
    clocks = [f"ck{i}" for i in range(r.randrange(0, 3))]
    declared += [f"logic {clock} = 0;" for clock in clocks]
    pool = list(inputs)

    def part(signal, width):
        whole, elements = widths[signal]
        if elements:
            signal += f"[{r.choice(('0', '1', '2', chr(50) + chr(39) + '(' + r.choice(inputs) + ')'))}]"
        if whole > width and r.random() < 0.6:
            return f"{signal}[{r.randrange(0, whole - width + 1)} +: {width}]"
        return f"{width}'({signal})"

    def expression(width, depth, names):
        kind = r.random()
        if depth == 0 or kind < 0.35:
            return part(r.choice(names[-14:] if r.random() < 0.7 else names), width)
        first = expression(width, depth - 1, names)
        if kind < 0.75:
            return f"({first} {r.choice('^+&|-')} {expression(width, depth - 1, names)})"
        if kind < 0.85:
            return f"(~{first})"
        return f"({expression(1, depth - 1, names)} ? {first} : {expression(width, depth - 1, names)})"

    registers = []
    for clock in clocks:
        for i in range(r.choice((1, 2, 3, 5, 9, 20))):
            signal, width = f"{clock}_q{i}", r.choice((1, 8, 32, 70))
            widths[signal] = (width, 0)
            declared.append(f"logic [{width - 1}:0] {signal} = 0;")
            registers.append((clock, signal, width))
            pool.append(signal)
    number = 0
    for _ in range(r.randrange(1, 5)):
        # The members of an island mostly read each other.
        own = [r.choice(pool) for _ in range(2)]
        for _ in range(r.choice((3, 9, 14, 14, 40))):
            number += 1
            signal, width = f"v{number}", r.choice((1, 4, 8, 8, 32, 64, 70))
            form = r.choices(KINDS, weights)[0]
            names = own + inputs[:1] if r.random() < 0.85 else pool
            if form == "elements":
                widths[signal] = (width, 3)
                declared.append(f"logic [{width - 1}:0] {signal} [3];")
                body.append(f"always_comb begin {signal}[0] = {expression(width, 1, names)}; "
                            f"{signal}[1] = {expression(width, 1, names)}; {signal}[2] = ~{signal}[0]; end")
            elif form == "assign":
                widths[signal] = (width, 0)
                declared.append(f"wire [{width - 1}:0] {signal};")
                body.append(f"assign {signal} = {expression(width, 2, names)};")
            elif form == "branch":
                widths[signal] = (width, 0)
                declared.append(f"logic [{width - 1}:0] {signal};")
                body.append(f"always_comb if ({expression(1, 1, names)}) {signal} = "
                            f"{expression(width, 2, names)}; else {signal} = {expression(width, 1, names)};")
            else:
                widths[signal] = (8, 0)
                declared.append(f"logic [7:0] {signal};")
                value = expression(8, 1, names)
                if form == "for":
                    declared.append(f"integer j{number};")
                    body.append(f"always @* begin {signal} = 0; for (j{number} = 0; j{number} < 8; "
                                f"j{number} = j{number} + 1) {signal}[j{number}] = {signal}[(j{number} + 7) % 8]"
                                f" ^ (8'(j{number}) == {value}); end")
                elif form == "loop":
                    # A feedback loop of two members.
                    other = f"l{number}"
                    widths[other] = (8, 0)
                    declared.append(f"logic [7:0] {other};")
                    body += [f"always_comb {signal} = ({value} & 8'h33) | ({other} & 8'hcc);",
                             f"always_comb {other} = ({expression(8, 1, names)} & 8'hcc) | ({signal} & 8'h33);"]
                    own.append(other)
                else:
                    # The VM runs it.
                    body.append(f"always_comb begin {signal} = {value}; while ({signal}[7] === 1'b0 && "
                                f"{signal} != 0) {signal} = {signal} << 1; end")
            own.append(signal)
        pool += own[2:]
    for clock, signal, width in registers:
        edge = r.choice(("posedge", "posedge", "posedge", "negedge"))
        body.append(f"always_ff @({edge} {clock}) {signal} <= {expression(width, 2, pool)};"
                    if r.random() < 0.8 else
                    f"always @({edge} {clock}) if ({expression(1, 1, pool)}) {signal} <= {expression(width, 1, pool)};")
    seen = [signal for signal, (_, elements) in widths.items() if not elements]
    for i in range(r.choice((0, 1, 2, 4, 8))):
        waited, shown, kind = r.choice(seen + clocks), r.choice(seen), r.random()
        head = f'$display("{name} {i} %0t %h %h", $time, {waited}, {shown});'
        if kind < 0.5:
            body.append(f"always @({waited}) {head}")
        elif kind < 0.8:
            body.append(f"initial begin #{r.randrange(1, 4)}; forever @({waited}) begin {head} "
                        f"{r.choice(inputs)} += 1; if ($time > 60) wait (0); #1; end end")
        else:
            body.append(f"always @({waited}) begin #0 {head} end")
    steps = []
    for _ in range(r.randrange(6, 16)):
        line = "#1"
        for _ in range(r.randrange(1, 4)):
            if clocks and r.random() < 0.6:
                clock = r.choice(clocks)
                line += f" {clock} = ~{clock};"
            else:
                signal = r.choice(inputs)
                width = widths[signal][0]
                bits = "".join(r.choice("0101010101xz") for _ in range(width))
                line += f" {signal} {r.choice(('=', '=', '<='))} {width}'b{bits};"
        steps.append(line)
    # A race may make the values differ without islands (4.8), so only the
    # tiers are compared, but for the line that says that the run went on.
    show = " ".join(f'$display("{name} {signal} %h", {signal});' for signal in seen)
    body.append("initial begin " + "\n    ".join(steps) + f"\n    #90 {show} $display(\"settled {name}\"); end")
    r.shuffle(body)
    return "\n  ".join([f"module {name};", *declared, *body]) + "\nendmodule\n"


# Designs in which a batch goes back to the ordinary path while a member is
# awake that the batch has marked for the next one too. Few seeds have one.
LEAVES_AWAKE = {1: 94, 3: 122}


def designs(exe, root, group, count=4, modules=6):
    fused = 0
    for n in range(count):
        work = root / f"random-{group}-{n}"
        work.mkdir()
        first = (group * count + n) * modules
        if n == count - 1 and group in LEAVES_AWAKE:
            first = LEAVES_AWAKE[group] * modules
        text = [design(first + i, f"m{i}", WEIGHTS[group % 2]) for i in range(modules)]
        text += ["module top;", *(f"  m{i} i{i}();" for i in range(modules)), "  initial #200 $finish;", "endmodule", ""]
        (work / "model.sv").write_text("\n".join(text))
        for state in (2, 4):
            limit = fewest_rounds(exe, work, state) if group % 2 else "--max-scc-iter=200"
            rows = judge(exe, work, state, limit)
            fused += sum(row["fused_evals"] for row in rows.values())
    assert fused > 2000 * count, fused
    return count * modules


def main():
    groups = [*LOOKS, *(f"random-{i}" for i in range(4))]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kirimasim", required=True)
    parser.add_argument("--group", choices=groups)
    args = parser.parse_args()
    exe = str(Path(args.kirimasim).resolve())

    def one(group):
        with tempfile.TemporaryDirectory() as directory:
            if group == "nothing":
                array_marks(exe, Path(directory))
                split_marks(exe, Path(directory))
            if group in LOOKS:
                return f"{group}: {matrix(exe, Path(directory), group)} cells"
            return f"{group}: {designs(exe, Path(directory), int(group.rsplit('-', 1)[1]))} modules"

    with ThreadPoolExecutor(2) as pool:
        for line in pool.map(one, [args.group] if args.group else groups):
            print(line)


if __name__ == "__main__":
    main()
