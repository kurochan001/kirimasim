#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Clocked members of level functions (4.4.2.4, 4.6, 4.7, 9.2.2.4, 9.4.2, 10.4.2).

The matrix crosses what makes the clock of a group of registers with what
their nonblocking assignments write, and with what else reads the registers or
waits for the clock. Every design runs without islands, on the VM, natively
and with --tier-check, in both state modes, with the same output, waveform and
logical counters. CODEGEN_SPEC "Clocked members of a level function" gives the
rules, and RUNTIME_ABI service 24 the tables."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import itertools
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile

from run_level_functions_tests import fused, run, tiers

# What the registers of a cell wait for, and what makes it from the input ck.
CLOCKS = {
    "direct": ("posedge ck", ""),
    "falling": ("negedge ck", ""),
    "both edges": ("edge ck", ""),
    "gated": ("posedge g", "wire g = ck & ~in[3];"),
    "inverted": ("negedge g", "logic g; always_comb g = ~ck;"),
    "part": ("posedge v[2]", "wire [3:0] v = {in[0], ck, in[1:0]};"),
    "divided": ("posedge half", "logic half = 0; always_ff @(posedge ck) half <= ~half;"),
    "reset": ("posedge ck or negedge rst", ""),
    "two clocks": ("posedge ck, posedge g", "wire g = ~ck & in[0];"),
}
# The assignments of register K. S is a wire that changes with K and in.
TARGETS = {
    "variable": "qK <= S;",
    "two-state": "iK <= iK + S; qK <= iK[3:0];",
    "parts of one": "all[4 * K % 16 +: 4] <= S;",
    "branches": "if (in[1]) qK <= S; else if (in[2]) qK[2:1] <= in[1:0]; else qK <= qK + 1;",
    "case": "case (in[1:0]) 2'd0: qK <= S; 2'd1: qK <= ~S; default: qK[3] <= S[0]; endcase",
    "repeated": "qK <= S; qK[1:0] <= in[3:2]; qK[in[1:0]] <= 1'b1;",
    "one target": "all[15:4] <= {S, S, in}; all[in] <= S[1];",
    "element": "m[K] <= S; qK <= m[(K + 1) % 4];",
    "run-time element": "m[in[1:0] + K] <= S; qK <= m[in[1:0]];",
    "run-time part": "all[in + K] <= S[0]; all[in + 3 * K -: 3] <= S[2:0];",
    "wide": "if (in[0]) wK <= wK ^ 130'h2_0000_0001_8000_0000_0000_0001; qK <= wK[66:63] ^ S;",
    "wide part": "wK[in * 8 + K] <= S[0]; wK[in + 60 +: 5] <= {1'b1, S}; qK <= wK[in + 61 +: 4];",
}
READERS = ("none", "outside", "clock", "late-clock", "late-monitor", "force", "second-clock", "waveform")
CELLS = [*itertools.product(CLOCKS, TARGETS)]
# The cells of a matrix are in this many designs: GCC takes 1.7 GB for the C++
# of one with all of them, more than tools/mutants.py lets a test have.
PARTS = 3
STEPS = ["4'd1", "4'd3", "4'bx01z", "4'd6", "4'd0", "4'd12", "4'd7", "4'bzzzz", "4'd9", "4'd2"]
# A clock that also goes through X and Z, whose edges are those of 9.4.2.
LEVELS = [("1'b1", "1'b0"), ("1'bx", "1'b1"), ("1'b0", "1'b1"), ("1'bz", "1'b0")]
COUNT = 5


def cell(n, clock, target):
    event, source = CLOCKS[clock]
    lines = []
    for k in range(COUNT):
        lines.append(f"  wire [3:0] s{k} = in ^ all[{2 * k} +: 4] ^ q{(k + 1) % COUNT};")
        body = re.sub(r"\bS\b", f"s{k}", TARGETS[target])
        body = re.sub(r"(?<=[qiw])K\b|\bK\b", str(k), body)
        if clock == "reset":
            body = f"if (!rst) q{k} <= 4'd{k}; else begin {body} end"
        lines.append(f"  always @({event}) begin {body} end")
        if k == 1:  # One that no function holds waits between the others.
            lines.append(f"  always @({event}) begin x = in; while (x[3] === 1'b0 && x != 0) x = x << 1;"
                         " y <= x ^ q0; end")
    declared = "; ".join(f"logic [3:0] q{k} = {k}; int i{k} = {k}; logic [129:0] w{k} = {k * 77}"
                         for k in range(COUNT))
    return f"""module cell{n}(input logic ck, rst, input logic [3:0] in, output logic [3:0] out);
  // {clock}, {target}
  {declared};
  logic [15:0] all = 0;
  logic [3:0] x, y = 0, m [8], sum;
  {source}
  initial foreach (m[i]) m[i] = i;
{chr(10).join(lines)}
  always_comb sum = {" + ".join(f"q{k}" for k in range(COUNT))} + all[7:4] + all[11:8];
  assign out = sum ^ y ^ all[3:0] ^ all[15:12] ^ m[2] ^ m[6] ^ w0[68:65] ^ w4[4:1] ^ i1[3:0];
endmodule"""


def design(reader, cells):
    text = [cell(n, *cells[n]) for n in range(len(cells))]
    text.append("module top;\n  logic rst = 1;")
    text += [f"  logic [3:0] in{n} = 0, r{n}; logic ck{n} = 0; cell{n} c{n}(.ck(ck{n}), .rst, .in(in{n}), .out(r{n}));"
             for n in range(len(cells))]
    shape = " ".join(["%h"] * len(cells))
    values = ", ".join(f"r{n}" for n in range(len(cells)))
    for n, (clock, _) in enumerate(cells):
        event = CLOCKS[clock][0].split()[1].rstrip(",").split("[")[0]
        show = f"$time, c{n}.q0, c{n}.q3, c{n}.all, c{n}.sum, r{n}"
        if reader == "outside":
            text.append(f'  always @(c{n}.q0 or c{n}.all or c{n}.w1 or c{n}.m[2]) $display('
                        f'"q {n} %0t %b %b %b %b %b %h %b", {show}, c{n}.w1, c{n}.m[2]);')
        elif reader == "clock":
            text.append(f'  always @(c{n}.{event}) $display("ck {n} %0t %b %b %b %b %b", {show});')
        elif reader == "late-clock":
            # The reset has the other observer where there is one, and the
            # clock keeps its functions.
            late = "negedge rst" if clock == "reset" else f"posedge c{n}.{event}"
            text.append(f'  initial begin #{700 + n}; forever @({late})'                        f' $display("ck {n} %0t %b %b %b %b %b", {show}); end')
        elif reader == "force":
            text.append(f"  initial begin #{800 + n} force c{n}.q1 = 4'd5; force c{n}.all = 16'h5a93;"
                        f" #{len(cells) * 9 + 30} release c{n}.q1; release c{n}.all; end")
        elif reader == "second-clock":
            # Registers of another clock, which rises in the same time slot.
            text += [f"  logic [3:0] s{n}_{k}; always_ff @(posedge ck{(n + 1) % len(cells)})"
                     f" s{n}_{k} <= c{n}.q{k} + r{n};" for k in range(4)]
    if reader == "late-monitor":
        text.append(f'  initial #900 $monitor("monitor %0t {shape}", $time, {values.replace("r", "c").replace(",", ".q2,")}.q2);')
    elif reader == "waveform":
        text.append('  initial begin $dumpfile("wave.vcd"); $dumpvars(0, top); end')
    seen = "" if reader != "second-clock" else (
        f' $display("settled {shape}", ' +
        ", ".join(" ^ ".join(f"s{n}_{k}" for k in range(4)) for n in range(len(cells))) + ");")
    show = f'$display("settled %0t {shape}", $time, {values});{seen}'
    text.append(f"  initial begin\n    #1 {show}")
    each = range(len(cells))
    # First each group of registers has its edges alone, then all together.
    for delay in ("#1 ", ""):
        for i, value in enumerate(STEPS):
            up, down = LEVELS[i % len(LEVELS)] if i > 3 else LEVELS[0]
            text.append("    " + "".join(f"in{n} = {value}; {delay}" for n in each) + "#1;")
            if i in (2, 6):
                text.append(f"    rst = {"1'b0" if i == 2 else "1'bx"}; #1 {show} rst = 1; #1;")
            text.append("    " + "".join(f"ck{n} = {up}; {delay}" for n in each) + f"#1 {show}")
            text.append("    " + "".join(f"ck{n} = {down}; {delay}" for n in each) + f"#1 {show}")
    text.append("    $finish;\n  end\nendmodule")
    return "\n".join(text) + "\n"


def matrix(exe, root, reader):
    def one(state, part):
        cells = CELLS[part::PARTS]
        work = root / f"{reader}-{state}-{part}"
        work.mkdir()
        (work / "model.sv").write_text(design(reader, cells))
        flat = run(exe, work, f"--state={state}", "--disable-pass=islands", "model.sv").stdout.splitlines()
        output, rows = tiers(exe, work, "model.sv", state)
        settled = [[line for line in lines if line.startswith("settled")] for lines in (flat, output)]
        assert len(settled[0]) > 4 * len(STEPS), (reader, state, settled)
        # Which of two processes that assign one target comes last is open
        # (4.7), and a run without islands may order them in another way.
        for n, (_, target) in enumerate(cells):
            if target in ("one target", "run-time element", "run-time part"):
                continue
            columns = [[line.split()[-len(cells) + n] for line in lines] for lines in settled]
            assert columns[0] == columns[1], (reader, state, cells[n], columns)
        for n in range(len(cells)):
            ran = {name.rsplit(".", 1)[1] for name in fused(rows) if name.startswith(f"top.c{n}.always")}
            own = [row["name"].rsplit(".", 1)[1] for name, row in rows.items()
                   if name.startswith(f"top.c{n}.always")]
            # The report lists the processes in their order in the module.
            registers = [name for name in own if name.startswith("always") and "_" not in name]
            expected = {name for i, name in enumerate(registers) if i != 2}
            # A design with force does not run the functions.
            if reader == "force":
                expected = set()
            assert ran.intersection(registers) == expected, (reader, state, cells[n], own, ran)
        return len(cells)
    with ThreadPoolExecutor(2) as pool:
        return sum(pool.map(one, *zip(*itertools.product((2, 4), range(PARTS)))))


def order(exe, work):
    """The order in which registers run is that of their waits, and the order
    of their assignments decides the last value of a shared target."""
    source = work / "order.sv"
    source.write_text("""module top;
  logic ck = 0, rst = 1, en = 1;
  logic [7:0] in = 0, last = 0, a [6], b [6], c [4];
  // The gate waits for ck, too, and is in the island of the registers behind it.
  wire gated = ck & en;
  // Some registers also wait for the reset. After it they wait behind the
  // others, so that the next edge runs them later.
  for (genvar i = 0; i < 6; i++) begin : g
    if (i % 2) begin
      always @(posedge ck or negedge rst) if (!rst) a[i] <= 8'(i); else a[i] <= a[(i + 1) % 6] + in;
    end else begin
      always @(posedge ck) a[i] <= a[(i + 5) % 6] ^ in;
    end
    always @(posedge ck or negedge rst) if (in[i]) last <= 8'(i);
    always @(posedge gated) b[i] <= a[i] + last;
  end
  // A register makes the clock of others in the same time slot.
  logic [1:0] count = 0;
  always_ff @(posedge ck) count <= count + 1;
  for (genvar i = 0; i < 4; i++) begin : r
    always @(posedge count[0]) c[i] <= b[i] ^ last ^ c[(i + 1) % 4];
    initial c[i] = 8'(i * 3);
  end
  initial begin
    foreach (a[i]) begin a[i] = 8'(i * 17); b[i] = 0; end
    for (int i = 1; i < 40; i++) begin
      #1 in = 8'(i * 73); en = i % 3 != 0;
      if (i % 7 == 0) rst = 0;
      #1 ck = 1;
      if (i % 5 == 0) begin #0 ck = 0; #0 ck = 1; end
      if (i % 11 == 0) begin ck = 0; ck = 1; end
      #1 $display("%0d %h %h %h %h %h %h %h", i, last, a[0], a[1], a[5], b[2], c[0], c[3]);
      if (i % 7 == 1) rst = 1;
      ck = 0;
    end
    $finish;
  end
endmodule
""")
    for state in (2, 4):
        output, rows = tiers(exe, work, source.name, state)
        assert len(output) == 39, output
        ran = {name for name in fused(rows) if re.search(r"\.[gr]\S*\.always\d+$", name)}
        # Three registers in each round of g, and one in each of r.
        assert len(ran) == 3 * 6 + 4, sorted(ran)
    # An assignment that waits for an event keeps its place in the order of
    # issue (10.4.2), between those of the registers around it.
    (work / "captured.sv").write_text("""module top;
  logic ck = 0, ck2 = 0;
  logic [7:0] in = 0, last = 0, other = 0, a [12];
  event later;
  for (genvar i = 0; i < 12; i++) begin : g
    initial a[i] = 0;
    if (i < 6) begin
      always @(posedge ck) begin a[i] <= in + 8'(i); if (in[i % 4]) last <= 8'(i); if (in[i % 3]) other <= 8'(i); end
    end else begin
      always @(posedge ck2) begin a[i] <= in + 8'(i); if (in[i % 4]) last <= 8'(i); if (in[i % 5]) other <= 8'(i); end
    end
  end
  initial begin
    for (int i = 0; i < 20; i++) begin
      #1 in = 8'(i); if (i[0]) last <= @(later) 8'd100 + in;
      ck = 1;
      #0 other <= @(later) 8'd200 + in; if (i[1]) last <= @(later) 8'd150 + in;
      ck2 = 1;
      #0 if (i % 4 != 2) -> later;
      #1 $display("%0d %0d %0d %0d %0d", i, last, other, a[5], a[7]); ck = 0; ck2 = 0;
      -> later;
    end
    $finish;
  end
endmodule
""")
    for state in (2, 4):
        output, rows = tiers(exe, work, "captured.sv", state)
        assert len(output) == 20, output
        # No function runs while such an assignment waits, as before ck2.
        assert len([n for n in fused(rows) if n.startswith("top.g")]) == 6, sorted(fused(rows))


def limits(exe, work):
    """--max-slot-events counts each assignment, also inside one call, and the
    run ends at the same event, with the same values in the waveform."""
    (work / "limit.sv").write_text("""module top;
  logic ck = 0;
  logic [3:0] q [8], sum;
  for (genvar i = 0; i < 8; i++) begin : g
    initial q[i] = 4'(i);
    always @(posedge ck) q[i] <= q[(i + 1) % 8] + 1;
  end
  always_comb sum = q[0] + q[1] + q[2] + q[3] + q[4] + q[5] + q[6] + q[7];
  initial begin
    $dumpfile("wave.vcd"); $dumpvars(0, top);
    repeat (3) begin #1 ck = 1; #1 ck = 0; end
    $display("end %h", sum);
  end
endmodule
""")
    (work / "never.sv").write_text("""module top;
  logic ck = 0;
  logic [3:0] q [5];
  for (genvar i = 0; i < 5; i++) begin : g
    initial q[i] = 0;
    always @(posedge ck) q[i] <= q[i] + 1;
  end
  wire again = q[0][0];
  always @(again) begin #0 ck = 0; ck = 1; end
  initial begin #1 $display("start"); ck = 1; #1 $display("never"); end
endmodule
""")
    ended = set()
    for source, most in itertools.chain((("limit.sv", n) for n in range(1, 60, 3)),
                                        (("never.sv", n) for n in (30, 31, 32, 33, 34, 35, 1000))):
        seen = []
        for tier in ("--tier=vm", "--tier=native", "--tier-check"):
            wave = work / "wave.vcd"
            wave.unlink(missing_ok=True)
            got = subprocess.run([exe, "--state=2", tier, f"--max-slot-events={most}", "--cache-dir=cache", source],
                                 cwd=work, capture_output=True, text=True, timeout=600)
            text = re.sub(r"\$date.*?\$end", "", wave.read_text(), flags=re.S) if wave.exists() else ""
            seen.append((got.returncode, got.stdout, got.stderr.partition("\n")[2], text))
        assert seen[0] == seen[1] == seen[2], (source, most, seen)
        ended.add((source, seen[0][0]))
    assert ended == {("limit.sv", 0), ("limit.sv", 5), ("never.sv", 5)}, ended


def ordinary(exe, work):
    """Registers that keep the ordinary path."""
    base = """module top;
  logic ck = 0;
  logic [3:0] in = 1, sum;
{0}
  always_comb sum = in + 1;
  initial begin
    for (int i = 0; i < 12; i++) begin #2 in = in * 3 + 1; ck = ~ck; end
    #2 $display("%h %h", in, sum); $finish;
  end
  always @(sum) #1 $display("%0t %h", $time, sum);
endmodule
"""
    def registers(count, body, more=""):
        return more + "".join(f"\n  logic [3:0] q{k} = {k};\n  always @(posedge ck) {body.replace('K', str(k))}"
                              f"\n  always @(q{k}) $display(\"q{k} %h\", q{k});" for k in range(count))
    cases = (  # Name, text, options, how many registers run in functions.
        ("four", registers(4, "qK <= qK + in;"), (), 4),
        ("three", registers(3, "qK <= qK + in;"), (), 0),
        ("delay", registers(5, "qK <= #1 qK + in;"), (), 0),
        ("event", registers(5, "qK <= @(negedge ck) qK + in;"), (), 0),
        ("blocking", registers(5, "qK = qK + in;"), (), 0),
        ("mixed", registers(5, "begin t = in; qK <= t; end", "  logic [3:0] t;"), (), 0),
        ("task", registers(5, "begin qK <= qK + in; if (in == 0) $display(\"zero\"); end"), (), 0),
        ("guard", registers(5, "qK <= qK + in;").replace("posedge ck", "posedge ck iff in[0]"), (), 0),
        ("one guard", registers(5, "qK <= qK + in;")
         + "\n  logic [3:0] g = 0;\n  always @(posedge ck iff in[0]) g <= g + 1;\n  always @(g) $display(\"g %h\", g);",
         (), 0),
        # Readers of the clock in two islands, and one outside every island:
        # the registers run in functions on both sides of the other wait.
        ("clock gate", registers(5, "qK <= qK + in;",
                                 "  wire gate = ck & in[0];\n  logic [3:0] g = 0;\n"
                                 "  always @(posedge gate) g <= g + 1;\n  always @(g) $display(\"g %h\", g);"), (), 5),
        ("test bench", registers(5, "qK <= qK + in;", "  initial repeat (4) @(posedge ck) $display(\"tb %h\", in);"),
         (), 5),
        ("other bits", registers(5, "qK <= qK + in;", "  wire [4:0] v = {5{ck}};")
         .replace("posedge ck", "posedge v[0]").replace("v[0]", "v[1]", 1), (), 0),
        ("wide clock", registers(5, "qK <= qK + in;", "  wire [129:0] v = {in, ck, 125'd0};")
         .replace("posedge ck", "posedge v[125]"), (), 0),
        ("glitches", registers(5, "qK <= qK + in;", "  initial begin $dumpfile(\"g.vcd\"); $dumpvars; end"),
         ("--wave-glitches",), 0),
        ("wall time", registers(5, "qK <= qK + in;"), ("--max-wall-time=100",), 0),
    )

    def one(case):
        name, text, flags, expected = case
        place = work / name.replace(" ", "-")
        place.mkdir()
        (place / "model.sv").write_text(base.replace("{0}", text))
        for state in (2, 4):
            output, rows = tiers(exe, place, "model.sv", state, *flags)
            ran = {row for row in fused(rows) if re.fullmatch(r"top\.always\d+", row)}
            assert len(ran) == expected and len(output) > 8, (name, state, ran, output)
    with ThreadPoolExecutor(3) as pool:
        list(pool.map(one, cases))


def tables(exe, work):
    """RUNTIME_ABI, service 24: --tier-check finds an assignment of a clocked
    function that is missing, added, or has another place or value, and a
    table that takes a clocked member for another kind."""
    source = work / "table.sv"
    source.write_text("""module top;
  logic ck = 0;
  logic [3:0] in = 1, q [2], a = 0, b = 0, c = 0;
  logic [99:0] w = 5;
  always @(posedge ck) begin a <= in; a[1] <= b[0]; end
  always @(posedge ck) b <= a + 1;
  always @(posedge ck) w <= w ^ 100'h8_0000_0000_0000_0001;
  always @(posedge ck) begin q[in[0]] <= b; c <= w[70:67]; end
  initial begin
    q[0] = 0; q[1] = 0;
    for (int i = 0; i < 9; i++) begin #1 in = 4'(i * 5); ck = ~ck; end
    #1 $display("%b %b %b %b %b %h", a, b, c, q[0], q[1], w); $finish;
  end
endmodule
""")
    store = r"b\.nbas\[b\.nba_count\+\+\] = \{v\.a, v\.b, slot, elem, lsb, width\};"
    text = "b.nbas[b.nba_count++] = {v.a, v.b, slot, elem, lsb, width};"
    cases = (  # Name, pattern, replacement, message of the check.
        ("same", store, text, None),
        ("value", store, text.replace("v.a", "v.a ^ 1"), "slot="),
        ("place", store, text.replace("lsb,", "lsb ^ 1,"), "slot="),
        ("element", store, text.replace("elem", "elem ^ 1"), "slot="),
        ("missing", store, "if (width != 1) " + text, "slot="),
        ("twice", store, text + " " + text, "slot="),
        ("wide value", r"b\.words\[b\.word_count\+\+\] = value\[i\];", "b.words[b.word_count++] = value[i] ^ 8;", "slot="),
        ("kind", r"(level_functions\[\]=\{\n\{\d+,\d+,\d+,)1,", r"\g<1>0,", "disagree"),
    )
    reference = run(exe, work, "--tier=vm", source.name).stdout

    def one(case):
        name, pattern, replacement, message = case
        place = work / f"table-{name.replace(' ', '-')}"
        place.mkdir()
        compiler = place / "cxx"
        compiler.write_text(f"#!{sys.executable}\n" + f"""
from pathlib import Path
import os, re, sys
for arg in sys.argv[1:]:
    if arg.endswith("model.cpp"):
        path = Path(arg)
        text = path.read_text()
        if "kirima_level_module_v3 extension" not in text:
            continue  # The module for known inputs has no level functions.
        text, count = re.subn({pattern!r}, {replacement!r}, text, count=1)
        assert count == 1
        path.write_text(text)
os.execvp("c++", ["c++", *sys.argv[1:]])
""")
        compiler.chmod(0o700)
        got = run(exe, place, "--tier-check", f"--cxx={compiler}", "--cache-dir=cache", work / source.name,
                  code=3 if message else 0)
        assert message in got.stderr if message else got.stdout == reference, (name, got.stderr)
    with ThreadPoolExecutor(3) as pool:
        list(pool.map(one, cases))


GROUPS = {"order": order, "limits": limits, "ordinary": ordinary, "tables": tables}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kirimasim", type=Path, required=True)
    parser.add_argument("--group", choices=(*READERS, *GROUPS))
    args = parser.parse_args()
    exe = args.kirimasim.resolve()
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp).resolve()
        for reader in READERS:
            if args.group in (None, reader):
                print(f"{reader}: {matrix(exe, work, reader)} cells")
        for name, check in GROUPS.items():
            if args.group in (None, name):
                check(exe, work)


if __name__ == "__main__":
    main()
