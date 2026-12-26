#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Level functions of static islands (4.4.2, 4.6, 4.7, 9.2.2.2, 10.3.2).

The matrix crosses the destination of a member, its body, its place beside
a member of the same level outside the functions, and the reader of its
result. The bodies read and write array elements, parts at a run-time index
and values above 64 bits, call functions, loop, and form feedback loops. A
second matrix has wide values and arrays as destinations. Every design runs without islands, on the VM, natively and with --tier-check, in
both state modes. CODEGEN_SPEC "Level functions in a static island" gives the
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

from run_vpi_tests import build_plugin

# T is the destination, S its source of the same width, and in the input.
BODIES = {
    "one": "T = S + in[0];",
    "if": "if (in[0]) T = S; else T = ~S;",
    "case": "case (in[1:0]) 2'd0: T = S; 2'd1: T = ~S; default: T = S ^ {in[2], in[3]}; endcase",
}
NETS = {
    "one": "S + in[0]",
    "if": "in[0] ? S : ~S",
    "case": "in[1:0] == 0 ? S : in[1:0] == 1 ? ~S : S ^ {in[2], in[3]}",
}
DESTINATIONS = ("variable", "variable-part", "net", "net-part")
# Bodies of whole variables. M is an array and W a wide variable of the member,
# and `wide` changes with every input.
SHAPES = {
    "element": "M = '{S, ~S, 4'd3, in}; M[in[1:0]] = S + 1; T = M[in[3:2]] ^ M[1];",
    "run-time part": "T = S; T[in[1:0]] = in[3]; T[in[2:1] +: 2] = S[1:0];",
    "wide": "W = wide ^ {17{8'h5a}}; W[in +: 3] = in[2:0]; T = W[67:64] ^ W[S[1:0] +: 4];",
    "call": "T = f(S) ^ in[0];",
    "branching call": "T = g(S, in[1:0]);",
}
# Two members that read each other. The first loop settles in the second
# round, the second holds a value, and the members of the last read what they
# write themselves.
LOOPS = {
    "crossed loop": ("always_comb o = (in & 4'd3) | (p & 4'd12);",
                     "always_comb p = (in & 4'd12) | (o & 4'd3);"),
    "holding loop": ("always_comb if (in[0]) o = in; else o = p;",
                     "always_comb if (in[0]) p = in & 4'd13; else p = o & 4'd13;"),
    "loop of parts": ("always_comb begin o = in; o[3:2] = p[1:0]; end",
                      "always_comb begin p = ~in; p[2:1] = o[1:0]; p[3] = p[2]; end"),
    "loop with own outputs": ("always @* o = (in & 4'd6) | (o & p & 4'd1);",
                              "always @* p = in | (p & o & 4'd8);"),
}
# Two members whose own bodies loop, with a counter that nothing else uses.
COUNTED = {
    "counted loop": ("integer io; always @* begin o = 0; for (io = 0; io < 4; io = io + 1) o[io] = in[3 - io]; end",
                     "integer ip; always @* begin p = in; for (ip = 1; ip < 4; ip = ip + 1)"
                     " if (in[ip]) p = p + ip; else p[ip - 1] = ~in[ip]; end"),
}
# What the bodies of a cell need beside them.
OUTER = {
    "wide": "  initial forever @(in) wide = {wide[131:0], in};\n",
    "call": """  function automatic logic [3:0] f(input logic [3:0] v);
    return v[0] ? ~v : v + 4'd3;
  endfunction
  function automatic logic [3:0] g(input logic [3:0] v, input logic [1:0] n);
    case (n) 2'd0: return v; 2'd1: return ~v; default: return v + n; endcase
  endfunction
""",
}
# Destinations of several words: the declaration, the target and the source of
# each member, and what the readers use: all of it, a value to wait for, four
# bits that can cross from one word to the next, and one bit.
WHOLE = (("o", "{34{in}}"), ("p", "{34{in}}"))
PARTS = (("o[69:0]", "{35{in[3:2]}}"), ("o[135:70]", "{33{in[1:0]}}"))
ELEMENTS = (("{o[0], o[1], o[2]}", "{3{in}}"), ("{p[0], p[1], p[2]}", "{3{in}}"))
WIDE_VIEW = ("o", "o", "o[66:63]", "o[64]")
ARRAY_VIEW = ("{o[0], o[1], o[2]}", "o[1]", "o[2]", "o[1][0]")
WIDE = {
    "wide": ("logic [135:0] o, p;", WHOLE, WIDE_VIEW),
    "wide-two-state": ("bit [135:0] o, p;", WHOLE, WIDE_VIEW),
    "wide-part": ("logic [135:0] o;", PARTS, WIDE_VIEW),
    "wide-net": ("wire [135:0] o, p;", WHOLE, WIDE_VIEW),
    "wide-net-part": ("wire [135:0] o;", PARTS, WIDE_VIEW),
    "array": ("logic [3:0] o [3], p [3];", ELEMENTS, ARRAY_VIEW),
    "array-part": ("logic [3:0] o [3];", (("{o[0], o[1]}", "{2{in}}"), ("o[2]", "in")), ARRAY_VIEW),
    "array-net": ("wire [3:0] o [3], p [3];", ELEMENTS, ARRAY_VIEW),
    "wide-element": ("logic [69:0] o [2], p [2];",
                     (("{o[0], o[1]}", "{35{in}}"), ("{p[0], p[1]}", "{35{in}}")),
                     ("{o[0], o[1]}", "o[1]", "o[1][66:63]", "o[1][64]")),
}
# Whole members for them. Those of a loop read each other.
WIDE_SHAPES = {
    "run-time wide part": ("wide", "always_comb begin o = {34{in}}; o[in * 8 +: 5] = ~in; o[130 + in] = in[0]; end",
                           "always_comb begin p = 0; p[in + 60 -: 4] = in; p[in + 64] = in[1]; end"),
    "run-time element": ("array", "always_comb begin {o[0], o[1], o[2]} = {3{in}}; o[in[1:0]] = ~in; end",
                         "always_comb begin {p[0], p[1], p[2]} = 0; p[in[2:1]][in[1:0]] = in[0]; end"),
    "loop over elements": ("array", "integer io; always @* for (io = 0; io < 3; io = io + 1) o[io] = in + io;",
                           "integer ip; always @* for (ip = 0; ip < 3; ip = ip + 1) p[2 - ip] = in ^ ip;"),
    "wide loop": ("wide", "always_comb o = {34{in & 4'd3}} | (p & {34{4'd12}});",
                  "always_comb p = {34{in & 4'd12}} | (o & {34{4'd3}});"),
    "holding wide loop": ("wide", "always_comb if (in[0]) o = {34{in}}; else o = {p[3:0], p[135:4]};",
                          "always_comb if (in[0]) p = {34{in & 4'd13}}; else p = o & {34{4'd13}};"),
    "wide loop of parts": ("wide", "always_comb begin o[59:0] = {15{in}}; o[70:60] = p[20:10]; o[135:71] = {17{in}}; end",
                           "always_comb begin p = ~{34{in}}; p[130:120] = o[70:60]; p[8:5] = p[127:124]; end"),
    "loop of elements": ("array", "always_comb begin o[1] = (in & 4'd3) | (p[1] & 4'd12); o[0] = o[1]; o[2] = p[2]; end",
                         "always_comb begin p[1] = (in & 4'd12) | (o[1] & 4'd3); p[2] = ~p[1]; p[0] = o[0]; end"),
}
PLACES = {"before": "OLH", "between": "LOH", "after": "LHO"}
# Members that no function holds: one with an entry of its own, one in the VM.
OUTSIDE = ("always_comb x = big[in] ^ big[in[3:2]];",
           "always_comb begin x = in; while (x[3] === 1'b0 && x != 0) x = x << 1; end")
READERS = ("none", "inside", "outside", "clocked", "feedback", "late-event", "monitor", "waveform")
CELLS = [*itertools.product(DESTINATIONS, BODIES, PLACES),
         *itertools.product(("variable",), [*SHAPES, *LOOPS, *COUNTED], PLACES)]
WIDE_CELLS = [*itertools.product(WIDE, BODIES, PLACES),
              *((shape[0], body, place) for body, shape in WIDE_SHAPES.items() for place in PLACES)]
STEPS = ["4'd1", "4'd3", "4'bx01z", "4'd3", "4'd0", "4'd0", "4'd7", "4'bzzzz", "4'd9", "4'd1"]

VPI = r'''#include <string.h>
#include "vpi_user.h"

static PLI_INT32 changed(p_cb_data data) {
    vpi_printf("vpi y %s\n", data->value->value.str);
    return 0;
}

static PLI_INT32 start(p_cb_data data) {
    static s_vpi_time when = {vpiSuppressTime, 0, 0, 0};
    static s_vpi_value format = {vpiBinStrVal, {0}};
    s_cb_data cb;
    (void)data;
    memset(&cb, 0, sizeof cb);
    cb.reason = cbValueChange;
    cb.cb_rtn = changed;
    cb.obj = vpi_handle_by_name("top.y", 0);
    cb.time = &when;
    cb.value = &format;
    vpi_register_cb(&cb);
    return 0;
}

static void load(void) {
    s_cb_data cb;
    memset(&cb, 0, sizeof cb);
    cb.reason = cbStartOfSimulation;
    cb.cb_rtn = start;
    vpi_register_cb(&cb);
}

void (*vlog_startup_routines[])(void) = {load, 0};
'''


def run(exe, cwd, *args, code=0):
    result = subprocess.run([exe, *args], cwd=cwd, capture_output=True, text=True, timeout=600)
    if result.returncode != code:
        raise AssertionError((args, result.returncode, result.stdout[-2000:], result.stderr[-2000:]))
    return result


def members(destination, body):
    """The two members of the level that go into a function."""
    if body in LOOPS or body in COUNTED:
        return {**LOOPS, **COUNTED}[body]
    if body in WIDE_SHAPES:
        return WIDE_SHAPES[body][1:]
    if body in SHAPES:
        names = [{"T": o, "S": "in", "M": f"m{o}", "W": f"w{o}"} for o in "op"]
        return ["always_comb begin " + re.sub(r"\b[TSMW]\b", lambda m: name[m[0]], SHAPES[body]) + " end"
                for name in names]
    whole = not destination.endswith("part")
    halves = (("o", "in"), ("p", "in")) if whole else (("o[1:0]", "in[3:2]"), ("o[3:2]", "in[1:0]"))
    if destination in WIDE:
        halves = WIDE[destination][1]
    text = []
    for target, source in halves:
        if "net" in destination:
            line = f"assign {target} = {NETS[body].replace('S', source)};"
        else:
            line = ("always_comb begin " +
                    re.sub(r"\b[TS]\b", lambda m: target if m[0] == "T" else source, BODIES[body]) + " end")
        # A sum above 64 bits has no generated code.
        text.append(line.replace("} + in", "} ^ in") if destination in WIDE else line)
    return text


def views(destination):
    """What the readers use of a destination, and the same bits of the other."""
    seen = WIDE[destination][2] if destination in WIDE else ("o", "o", "o", "o[0]")
    return seen, "4'd0" if destination.endswith("part") else seen[2].replace("o", "p")


def design(reader, cells):
    text = []
    for n, (destination, body, place) in enumerate(cells):
        low, high = members(destination, body)
        lines = {"L": low, "H": high, "O": OUTSIDE[n % 2]}
        kind = "wire" if destination.startswith("net") else "logic"
        declared = WIDE[destination][0] if destination in WIDE else f"{kind} [3:0] o, p;"
        (_, _, first, _), second = views(destination)
        text.append(f"""module cell{n}(input logic [3:0] in, back, output logic [3:0] out);
  // {destination}, {body}, {place}
  {declared}
  logic [3:0] x, big [5000], mid, mo [4], mp [4];
  logic [135:0] wo, wp, wide = 0;
  initial foreach (big[i]) big[i] = i * 7;
{OUTER.get(body.split()[-1], "")}  {chr(10).join('  ' + lines[letter] for letter in PLACES[place]).strip()}
  always_comb mid = ({first} ^ {second}) + back;
  assign out = mid ^ x;
endmodule""")
    text.append("module top;")
    for n in range(len(cells)):
        text.append(f"  logic [3:0] in{n}, r{n}, back{n} = 0; cell{n} c{n}(.in(in{n}), .back(back{n}), .out(r{n}));")
    values = ", ".join(f"r{n}" for n in range(len(cells)))
    shape = " ".join(["%b"] * len(cells))
    extra = ""
    shown = []
    for n, (destination, _, _) in enumerate(cells):
        everything, waited, part, bit = (re.sub(r"\bo\b", f"c{n}.o", view) for view in views(destination)[0])
        shown.append(everything)
        # Each prints what the island has done when the process runs.
        event = f'$display("event {n} %0t %b %b %b %b", $time, {everything}, c{n}.x, c{n}.mid, r{n});'
        if reader == "inside":
            text.append(f"  logic [3:0] seen{n}; always_comb seen{n} = {part} ^ 4'd6;")
        elif reader == "outside":
            text += [f"  always @({waited}) {event}", f"  always @(r{n}) {event}"]
        elif reader == "clocked":
            text.append(f"  logic [3:0] seen{n} = 0; always_ff @(posedge {bit}) seen{n} <= seen{n} + in{n};")
        elif reader == "feedback":
            text.append(f"  always @({waited}) begin {event} back{n} = {part} >> 2; end")
        elif reader == "late-event":
            text.append(f"  initial begin #5; forever @({waited}) {event} end")
    if reader in ("inside", "clocked"):
        extra = f' $display("settled seen {shape}", {", ".join(f"seen{n}" for n in range(len(cells)))});'
    elif reader == "monitor":
        text.append(f'  initial #3 $monitor("monitor %0t {shape}", $time, {", ".join(shown)});')
    elif reader == "waveform":
        text.append('  initial begin $dumpfile("wave.vcd"); $dumpvars(0, top); end')
    show = f'$display("settled %0t {shape}", $time, {values});' + extra
    text.append(f"  initial begin\n    #1 {show}")
    # First each island wakes alone, then all of them in one time step.
    for delay in ("#1 ", ""):
        for value in STEPS:
            text.append("    " + "".join(f"in{n} = {value}; {delay}" for n in range(len(cells))) + f"#1 {show}")
    text.append("    $finish;\n  end\nendmodule")
    return "\n".join(text) + "\n"


def tiers(exe, work, source, state, *flags, reference=()):
    """The output of the VM, native and checked runs, which must agree with
    their counters, and the rows of the native tier report by name."""
    seen = {}
    for mode, tier in (("vm", "--tier=vm"), ("native", "--tier=native"), ("check", "--tier-check")):
        for wave in work.glob("*.vcd"):
            wave.rename(work / f"last-{wave.name}.txt")
        got = run(exe, work, f"--state={state}", tier, *flags, "--stats=json", "--cache-dir=cache",
                  f"--report-tier={mode}.jsonl", source)
        output, counts = got.stdout.rstrip("\n").rsplit("\n", 1)
        counts = json.loads(counts)
        # Which path a batch took is no logical count.
        counts["island.evals"] = counts.pop("island.evals4", 0) + counts.pop("island.evals2", 0)
        if mode == "native":
            counts.pop("vm.instrs")
            seen["vm"][1].pop("vm.instrs")
        elif mode == "check":
            counts.pop("vm.instrs")
        waves = [re.sub(r"\$date.*?\$end", "", w.read_text(), flags=re.S) for w in work.glob("*.vcd")]
        seen[mode] = [output, counts, waves]
    assert seen["vm"] == seen["native"], (source, state, difference(seen["vm"], seen["native"]))
    assert seen["vm"] == seen["check"], (source, state, difference(seen["vm"], seen["check"]))
    rows = [json.loads(line) for line in (work / "native.jsonl").read_text().splitlines()]
    return seen["vm"][0].splitlines(), {row["name"]: row for row in rows}


def difference(a, b):
    lines = zip(a[0].splitlines(), b[0].splitlines())
    first = next(((x, y) for x, y in lines if x != y), None)
    counts = {k: (v, b[1].get(k)) for k, v in a[1].items() if b[1].get(k) != v}
    return first, counts, a[2] == b[2]


def matrix(exe, root, reader, cells=CELLS):
    def one(state):
        work = root / f"{reader}-{state}"
        work.mkdir()
        (work / "model.sv").write_text(design(reader, cells))
        flat = run(exe, work, f"--state={state}", "--disable-pass=islands", "model.sv").stdout.splitlines()
        output, rows = tiers(exe, work, "model.sv", state)
        # The order inside one time step may differ from a run without
        # islands (4.7). The settled values may not.
        settled = [[line for line in lines if line.startswith("settled")] for lines in (flat, output)]
        assert settled[0] == settled[1] and len(settled[0]) > 2 * len(STEPS), (reader, state, settled)
        assert reader not in ("outside", "feedback", "late-event") or any("event" in l for l in output)
        for n, (destination, body, place) in enumerate(cells):
            own = [row for name, row in rows.items()
                   if name.startswith(f"top.c{n}.") and "$port" not in name and row["island"] is not None]
            fused = [row["fused_evals"] > 0 for row in own]
            position = PLACES[place].index("O")
            expected = [i != position for i in range(3)] + [True, True]
            # The report lists the processes in their order in the module.
            assert fused == expected, (reader, state, cells[n], own)
        return len(cells)
    with ThreadPoolExecutor(2) as pool:
        return sum(pool.map(one, (2, 4)))


def fused(rows):
    return {name for name, row in rows.items() if row["fused_evals"]}


def order(exe, work):
    """The Active region keeps the order of the VM (4.7 leaves it open, and
    the tiers agree in full): a process that waited before the island runs
    before it, one woken by a member runs after the island, and members that
    a queued process has overtaken keep their place."""
    source = work / "order.sv"
    source.write_text("""module top;
  logic [3:0] a = 0, b, c, d, e, late;
  logic go = 0;
  // Waits before every member, reads what they write, and wakes one again.
  always @(a) begin $display("first %b %b %b %b", a, b, c, d); late = a; end
  assign b = a + 1;
  always_comb c = b ^ late;
  always @(b) $display("on b %b %b %b %b", a, b, c, d);
  always_comb if (c[0]) d = ~c; else d = c;
  assign e = d ^ b;
  // These wake with d, so that several members are ready at once.
  for (genvar i = 0; i < 3; i++) begin : more
    logic [3:0] g;
    always_comb g = c + i;
    always @(g) $display("on g%0d %b %b", i, d, g);
  end
  always @(c or d) $display("on c or d %b %b %b", b, c, d);
  always @(e) begin $display("on e %b", e); if (go) begin go = 0; a = a + 5; end end
  initial begin
    #1 a = 3; b_event;
    #1 a = 4; go = 1;
    #1 a = 9;
    #1 a <= 2; a <= 7;
    #1 $display("end %b %b %b %b %b", a, b, c, d, e); $finish;
  end
  task b_event; #0 $display("inactive %b %b", c, d); endtask
endmodule
""")
    for state in (2, 4):
        output, rows = tiers(exe, work, source.name, state)
        assert len(output) > 15 and output[-1].startswith("end"), output
        assert fused(rows) >= {"top.assign0", "top.always_comb0", "top.always_comb1", "top.assign1"}, rows
        assert all(rows[name]["native_calls"] <= 2 for name in ("top.always_comb1", "top.assign1")), rows
    # Without the crowd, only d and e are ready while a process waits: too few
    # for the functions, which changes nothing else.
    few, count = re.subn(r"  // These wake with d.*?\n  end\n", "", source.read_text(), flags=re.S)
    assert count == 1
    (work / "few.sv").write_text(few)
    for state in (2, 4):
        _, rows = tiers(exe, work, "few.sv", state)
        assert fused(rows) >= {"top.assign0", "top.always_comb0"}, rows
        assert all(rows[name]["native_calls"] >= 4 for name in ("top.always_comb1", "top.assign1")), rows


def sizes(exe, work):
    """More than one function in a level, and more than one island."""
    count = 150
    text = ["module chain(input logic [7:0] in, output logic [7:0] out);"]
    text += [f"  logic [7:0] p{i}, q{i};" for i in range(count)]
    text += [f"  always_comb p{i} = in + 8'd{i};\n"
             f"  always_comb q{i} = p{i} ^ p{(i * 7 + 1) % count};" for i in range(count)]
    text += [f"  assign out = {' ^ '.join(f'q{i}' for i in range(count))} ^ in;", "endmodule",
             "module top;\n  logic [7:0] a, b, x, y;", "  chain m(a, x);\n  chain n(b, y);",
             "  always @(x) $display(\"x %b %b\", x, y);",
             "  initial begin a = 0; b = 0;",
             "    for (int i = 0; i < 20; i++) begin #1 a = a + 8'd37; if (i[0]) b = a ^ b; end",
             "    #1 $display(\"%b %b\", x, y); $finish; end\nendmodule"]
    source = work / "sizes.sv"
    source.write_text("\n".join(text) + "\n")
    for state in (2, 4):
        output, rows = tiers(exe, work, source.name, state)
        # x at time 0 shows only with four states.
        assert len(output) == 21 + (state == 4), output
        assert len({n for n in fused(rows) if "always_comb" in n}) == 4 * count
        assert len({rows[n]["island"] for n in fused(rows)}) == 2


def ordinary(exe, work):
    """Members and runs that keep the ordinary path."""
    base = """module top;
  logic [3:0] a, y, z, last, y1;
  logic clk = 0;
{0}
  always_comb z = a + 1;
  assign last = y ^ z;
  always_ff @(posedge clk) y1 <= y;
  initial begin
    #1 $display("%b %b", y, last);
    a = 1; clk = 1; #2 $display("%b %b", y, last);
    a = 6; clk = 0; #2 $display("%b %b", y, last);
    a = 6; clk = 1; #2 $display("%b %b %b", y, last, y1);
    a = 9; #2 $display("%b %b", y, last);
    $finish;
  end
endmodule
"""
    held = "  always_comb y = ~a;\n  initial begin #4 {0} y = 3; #2 {1} y; end"
    # The name of the first member and whether the others may run together.
    cases = (
        ("neighbour", "  always_comb y = ~a;", (), {"always_comb0", "always_comb1", "assign0"}),
        ("loop", "  always_comb begin y = a; while (y[3] === 0 && y != 0) y = y << 1; end", (),
         {"always_comb1", "assign0"}),
        ("counted loop", "  integer i;\n  always @* begin y = a; for (i = 0; i < 200; i = i + 1) y = y ^ i[3:0]; end", (),
         {"always0", "always_comb0", "assign0"}),
        # One call would run more than 65,536 steps without an interrupt.
        ("long loop", "  integer i;\n  always @* begin y = a; for (i = 0; i < 250; i = i + 1) begin\n" +
         "    y = (y ^ i[3:0]) + a;\n" * 80 + "  end end", (),
         {"always_comb0", "assign0"}),
        ("large body", "  always_comb begin y = a;\n" +
         "".join(f"    y = (y ^ 4'd{i % 16}) + a;\n" for i in range(400)) + "  end", (),
         {"always_comb0", "always_comb1", "assign0"}),
        ("huge body", "  always_comb begin y = a;\n" +
         "".join(f"    y = (y ^ 4'd{i % 16}) + a;\n" for i in range(4000)) + "  end", (),
         {"always_comb1", "assign0"}),
        ("element", "  logic [3:0] m [4];\n  always_comb begin m = '{a, 1, 2, 3}; m[a[1:0]] = a; y = m[0]; end",
         (), {"always_comb0", "always_comb1", "assign0"}),
        ("large array", "  logic [3:0] m [5000];\n  initial m[1] = 7;\n  always_comb y = m[a];",
         (), {"always_comb1", "assign0"}),
        ("wide concatenation", "  logic [64:0] w;\n  always_comb begin w = {5{a, 9'd3}}; y = w[63:60]; end", (),
         {"always_comb0", "always_comb1", "assign0"}),
        ("wide", "  logic [64:0] w, v = 65'h1_2345_6789_abcd_ef01;\n"
         "  always_comb begin w = v; w[a +: 3] = a[2:0]; y = w[a[1:0] +: 4]; end", (),
         {"always_comb0", "always_comb1", "assign0"}),
        ("call", "  function automatic [3:0] f(input [3:0] v); f = v; f[0] = ~v[0]; endfunction\n"
         "  always_comb y = f(a);", (), None),
        ("loop of members", "  logic [3:0] p, q;\n  assign p = a ^ (q & 4'd0);\n  assign q = ~p;\n"
         "  always_comb y = q;", (), {"assign0", "assign1", "always_comb0", "always_comb1", "assign2"}),
        # A continuous assignment has no time at which it does not wait.
        ("assignment to its input", "  wire [3:0] p;\n  assign p = {p[2:0], a[0]} & 4'd7;\n  always_comb y = p;",
         (), {"always_comb0", "always_comb1", "assign1"}),
        ("few rounds", "  logic [3:0] p, q;\n  always_comb p = a ^ (q & 4'd0);\n  always_comb q = ~p;\n"
         "  assign y = q;", ("--max-scc-iter=2",), {"always_comb2"}),
        # The resolution of the two drivers runs outside every island.
        # Each driver is an island of its own, and they wake one after the other.
        ("two drivers", "  wire [3:0] w;\n  logic [3:0] a0, a1;\n  always @(z) begin #0 a0 = a; #1 a1 = a; end\n"
         "  assign w = a0;\n  assign w = a1;\n  always_comb y = ~w;", (),
         {"assign0", "assign1", "always_comb0", "always_comb1", "assign2"}),
        ("force", held.format("force", "release"), (), None),
        ("glitches", "  always_comb y = ~a;\n  initial begin $dumpfile(\"g.vcd\"); $dumpvars; end",
         ("--wave-glitches",), set()),
        ("wall time", "  always_comb y = ~a;", ("--max-wall-time=100",), set()),
        ("threads", "  always_comb y = ~a;", ("--sim-threads=2",), set()),
        ("coverage", "  always_comb y = ~a;", ("--coverage=c.json", "--code-coverage=line"), set()),
        ("bounds", "  always_comb y = ~a;", ("--bounds-check=warn",), set()),
        ("clocking", "  always_comb y = ~a;\n  clocking cb @(posedge clk); input y; endclocking\n"
         "  always @(cb) $display(\"cb %b\", cb.y);", (), set()),
        ("property", "  always_comb y = ~a;\n  p: assert property (@(posedge clk) y == ~a)"
         " $display(\"pass %b\", y); else $display(\"fail\");", (), None),
        ("late property input", "  always_comb y = ~a;\n  always @(posedge clk) #1 @(z) $display(\"z %b\", z);",
         (), {"always_comb0", "always_comb1", "assign0"}),
    )
    def one(case):
        name, text, flags, expected = case
        place = work / name.replace(" ", "-")
        place.mkdir()
        (place / "model.sv").write_text(base.format(text))
        for state in (2, 4):
            _, rows = tiers(exe, place, "model.sv", state, *flags)
            found = {n.removeprefix("top.") for n in fused(rows)}
            assert expected is None or found == expected, (name, state, found, expected)
    with ThreadPoolExecutor(3) as pool:
        list(pool.map(one, cases))
    # A loaded design can have two processes that store in one net: the last
    # value stays, as for a variable.
    (work / "writers.sv").write_text("""module top;
  logic [3:0] a = 0, y;
  wire [3:0] w, v;
  assign w = a;
  assign v = a + 1;
  always_comb y = ~w ^ v;
  initial begin #1 a = 1; #1 a = 2; #1 $display("%b %b %b", w, v, y); end
endmodule
""")
    sir = run(exe, work, "--dump-sir=1", "writers.sv").stdout
    v = re.search(r'path="top.v";slot=(\d+);', sir)[1]
    w = re.search(r'path="top.w";slot=(\d+);', sir)[1]
    first = sir.index('process{name="top.assign1"')
    last = sir.index("process{", first + 1)
    second, count = re.subn(rf"(slot=|slot{{id=){v};", rf"\g<1>{w};", sir[first:last])
    assert count == 3, sir[first:last]
    for name, text in (("one", sir), ("two", sir[:first] + second + sir[last:])):
        (work / f"{name}.sir").write_text(text)
        _, rows = tiers(exe, work, f"--load-sir={name}.sir", 4)
        assert {n.removeprefix("top.") for n in fused(rows)} == {"assign0", "assign1", "always_comb0"}, (name, rows)
    # An application may look at any object, and put a value on it.
    (work / "vpi.c").write_text(VPI)
    build_plugin("cc", work / "vpi.c", work / "level.vpi")
    (work / "vpi.sv").write_text(base.format("  always_comb y = ~a;"))
    output, rows = tiers(exe, work, "vpi.sv", 4, "--vpi=./level.vpi")
    assert not fused(rows) and sum(line.startswith("vpi y") for line in output) == 3, (output, rows)


def tables(exe, work):
    """RUNTIME_ABI, service 24: an old, short or unknown table keeps the
    ordinary entries, and so does an island whose table disagrees with the
    registered waits. --tier-check reports a disagreement, a wrong mark, a
    wrong value and a wrong order of stores."""
    source = work / "table.sv"
    source.write_text("""module top;
  logic [3:0] a, b, c, d, e;
  always_comb begin b = a + 1; c = ~a; c[1:0] = b[3:2]; end
  always_comb d = b ^ 4'd9;
  assign e = d ^ {c[1:0], 2'b01};
  initial begin
    for (int i = 0; i < 9; i++) begin #1 a = 4'(i * 5); end
    #1 $display("%b %b %b %b", b, c, d, e); $finish;
  end
endmodule
""")
    size = "sizeof(kirima_level_module_v3),KIRIMA_ABI_MAJOR"
    service = "{KIRIMA_SERVICE_LEVEL,KIRIMA_LEVEL_VERSION}"
    row = r"\{(\d+)ULL,(\d+)ULL,(\d+)\},"
    cases = (  # Name, pattern, replacement, whether functions run, message of the check.
        ("same", re.escape(size), size, True, None),
        ("old", re.escape(size), size.replace("level_module_v3", "clock_module_v2"), False, None),
        ("short", re.escape(size), size.replace("),", ")-1,"), False, None),
        ("version", re.escape(service), "{KIRIMA_SERVICE_LEVEL,1}", False, None),
        ("no functions", r"sizeof\(level_functions\)/sizeof\(\*level_functions\)", "0", False, None),
        ("mark bits", "level_marks\\[\\]=\\{\n" + row, r"level_marks[]={\n{1ULL,\2ULL,\3},", False, "disagree"),
        ("mark member", "level_marks\\[\\]=\\{\n" + row, r"level_marks[]={\n{\1ULL,0ULL,\3},", False, "disagree"),
        ("mark function", "level_marks\\[\\]=\\{\n" + row, r"level_marks[]={\n{\1ULL,\2ULL,99},", False, "disagree"),
        ("level", r"level_functions\[\]=\{\n\{0,0,", "level_functions[]={\\n{0,7,", False, "disagree"),
        ("island", r"level_functions\[\]=\{\n\{0,", "level_functions[]={\\n{9,", False, "disagree"),
        ("store mark", r"if \(changed\) \{if \(changed&", "if (changed) {if (0&changed&", None, "slot="),
        ("store value", r"words\[0\] = \(words\[0\] & ~bits\) \| x;", "words[0] = (words[0] & ~bits) | (x ^ bits);",
         None, "slot="),
        ("kernel value", r"value\[\] = \{x >> lsb,", "value[] = {(x >> lsb) ^ 1,", None, "slot="),
        ("unchanged count", r"if \(!differ\) \{\s*\+\+b\.writes;", "if (!differ) {", None, "slot="),
        ("changed count", r"\+\+b\.changes;", "", None, "slot="),
        ("completed", r"  return members;", "  return 0;", None, "slot="),
    )
    reference = run(exe, work, "--tier=vm", source.name).stdout

    def one(case):
        name, pattern, text, runs, message = case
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
        text, count = re.subn({pattern!r}, {text!r}, text, count=1)
        assert count == 1
        path.write_text(text)
os.execvp("c++", ["c++", *sys.argv[1:]])
""")
        compiler.chmod(0o700)
        flags = (f"--cxx={compiler}", "--cache-dir=cache", work / source.name)
        if runs is not None:
            got = run(exe, place, "--tier=native", "--report-tier=tier.jsonl", *flags)
            rows = [json.loads(line) for line in (place / "tier.jsonl").read_text().splitlines()]
            assert got.stdout == reference and any(r["fused_evals"] for r in rows) == runs, (name, rows)
        got = run(exe, place, "--tier-check", *flags, code=3 if message else 0)
        assert message in got.stderr if message else got.stdout == reference, (name, got.stderr)
    with ThreadPoolExecutor(3) as pool:
        list(pool.map(one, cases))


def loops(exe, work):
    """Feedback loops beside other work (4.4.2.2, 4.7): rounds that a queued
    process divides, a loop of more members than one function holds, a member
    outside in the middle of the round, and a loop that does not settle."""
    chain = ["module top;", "  logic [7:0] a = 0, late = 0, big [5000];",
             "  initial foreach (big[i]) big[i] = 8'hff;"]
    size = 90
    chain += [f"  logic [7:0] v{i};" for i in range(size)]
    # One ring that goes through the processes in a mixed order.
    ring = [k * 37 % size for k in range(size)]
    source = {ring[k]: ring[k - 1] for k in range(size)}
    for i in range(size):
        value = f"(v{source[i]} & 8'd{(i * 37 + 11) % 256}) | (a >> {i % 8}) | late"
        chain.append(f"  always_comb v{i} = {f'({value}) & big[a]' if i % 30 == 7 else value};")
    chain += ["  always @(v3) begin $display(\"v3 %0t %b %b %b\", $time, v2, v3, v4); end",
              "  always @(v40 or v41) $display(\"v40 %0t %b %b %b\", $time, v40, v41, v88);",
              "  always @(v60) begin $display(\"v60 %0t %b\", $time, v60); late = v60 >> 3; end",
              "  initial begin",
              "    for (int i = 1; i < 14; i++) begin #1 a = 8'(i * 29); if (i == 7) a = 'x; end",
              "    #1 a <= 1; a <= 2; #1 $display(\"%b %b %b\", v0, v45, v89); $finish; end", "endmodule"]
    (work / "ring.sv").write_text("\n".join(chain) + "\n")
    for state in (2, 4):
        output, rows = tiers(exe, work, "ring.sv", state)
        assert len(output) > 30, output
        ran = {n for n in fused(rows) if n.startswith("top.always_comb")}
        assert len(ran) == size - 3, sorted(ran)
    # The report of a loop that does not settle names what changed last.
    (work / "unsettled.sv").write_text("""module top;
  logic a = 0, p, q, r, s, t;
  always_comb p = ~(q & a);
  always_comb q = p;
  always_comb r = q ^ t;
  always_comb begin s = r; t = s & a; end
  initial begin #1 $display("start"); a = 1; #1 $display("never"); $finish; end
endmodule
""")
    for state in (2, 4):
        for rounds in (1, 2, 3, 4, 5, 20):
            reports = set()
            for tier in ("--tier=vm", "--tier=native", "--tier-check"):
                got = run(exe, work, f"--state={state}", tier, f"--max-scc-iter={rounds}", "--cache-dir=cache",
                          "unsettled.sv", code=5)
                # The first line repeats the options.
                reports.add((got.stdout, got.stderr.partition("\n")[2]))
            assert len(reports) == 1, reports
            text = "".join(reports.pop())
            assert "never" not in text and f"--max-scc-iter={rounds} " in text, text
    # The report names no change of an earlier time, when the loop settled in
    # the last round that the limit allows.
    (work / "late.sv").write_text("""module top;
  logic a = 0, b = 0, zero = 0, p0, p1, p2, q0, q1, q2;
  always_comb p0 = p1 ^ (q0 & zero);
  always_comb p1 = p2;
  always_comb p2 = a ^ (p0 & zero);
  always_comb q0 = q1 ^ (p0 & zero);
  always_comb q1 = q2;
  always_comb q2 = b & ~q0;
  initial begin #1 a = 1; #1 $display("settled %b%b", p0, q0); b = 1; #1 $display("never"); end
endmodule
""")
    for tier in ("--tier=vm", "--tier=native", "--tier-check"):
        got = run(exe, work, "--state=2", tier, "--max-scc-iter=3", "--cache-dir=cache", "late.sv", code=5)
        assert got.stdout == "settled 10\n" and "previous=top.q1 last=top.q0,top.q2\n" in got.stderr, got


GROUPS = {"order": order, "sizes": sizes, "loops": loops, "ordinary": ordinary, "tables": tables}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kirimasim", type=Path, required=True)
    parser.add_argument("--group", choices=(*READERS, *(f"wide-{reader}" for reader in READERS), *GROUPS))
    args = parser.parse_args()
    exe = args.kirimasim.resolve()
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp).resolve()
        for prefix, cells in (("", CELLS), ("wide-", WIDE_CELLS)):
            for reader in READERS:
                if args.group in (None, prefix + reader):
                    place = work / (prefix or "narrow")
                    place.mkdir(exist_ok=True)
                    print(f"{prefix}{reader}: {matrix(exe, place, reader, cells)} cells")
        for name, check in GROUPS.items():
            if args.group in (None, name):
                check(exe, work)


if __name__ == "__main__":
    main()
