#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Process sensitivity, bit ranges, time-zero and NBA ordering (4.6, 9.2.2, 10.4.2)."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
import os
import re
from pathlib import Path
import subprocess
import sys
import tempfile


def run(exe, cwd, *args, code=0):
    result = subprocess.run([exe, *args], cwd=cwd, capture_output=True, text=True, timeout=30)
    if result.returncode != code:
        raise AssertionError((args, result.returncode, result.stdout, result.stderr))
    return result


def matrix(exe, work):
    source = work / "model.sv"
    report = work / "islands"
    for container in ("module", "generate", "interface"):
        for kind in ("assign", "always_comb", "always_latch", "always_ff", "plain_ff"):
            clocked = kind in ("always_ff", "plain_ff")
            keyword = {"always_ff": "always_ff @(posedge clk)",
                       "plain_ff": "always @(posedge clk)",
                       "always_latch": "always_latch if (clk)"}.get(kind, kind)
            assign = "<=" if clocked else "="
            body = f"{keyword} q {assign} a;\n{keyword} z {assign} " + ("a" if clocked else "q") + ";"
            declared = "wire" if kind == "assign" else "logic"
            signals = f"logic clk, a; {declared} q, z;"
            if container == "interface":
                wrapper = f"interface bus; {signals} {body} endinterface\nmodule top; bus b();"
                prefix = "b."
            else:
                if container == "generate":
                    body = "if (1) begin : g\n" + body + "\nend"
                wrapper = f"module top; {signals} {body}"
                prefix = ""
            source.write_text(wrapper + f"""
initial begin
  {prefix}clk=0; {prefix}a=0; #1;
  {prefix}clk=1; #1; $display("first %b %b", {prefix}q,{prefix}z);
  {prefix}clk=0; {prefix}a=1; #1; {prefix}clk=1;
  #1; $display("second %b %b", {prefix}q,{prefix}z);
end
endmodule
""")
            off = run(exe, work, "--disable-pass=islands", source)
            on = run(exe, work, "--enable-pass=islands", f"--report-islands={report}", source)
            assert off.stdout == on.stdout == "first 0 0\nsecond 1 1\n", (container, kind, on.stdout)
            first = report.read_bytes()
            saved = run(exe, work, "--dump-sir=1", source)
            (work / "model.sir").write_text(saved.stdout)
            run(exe, work, "--load-sir=model.sir", f"--report-islands={report}", "--dump-sir")
            assert report.read_bytes() == first, (container, kind)
            assert b"members 2\n" in first, (container, kind, first)


def boundaries(exe, work):
    # The middle waiter stays outside the ff island because it prints its sampled input.
    # It must still issue its NBA between the other two, on every re-arm.
    source = work / "order.sv"
    report = work / "order.report"
    source.write_text("""
module top;
bit clk; int q;
always @(posedge clk) q <= 1;
always @(posedge clk) begin $display("sample %0d", q); q <= 2; end
always @(posedge clk) q <= 3;
initial begin repeat(4) #1 clk=~clk; #1; $display("end %0d",q); end
endmodule
""")
    for flag in ("--enable-pass=islands", "--disable-pass=islands"):
        got = run(exe, work, flag, f"--report-islands={report}", source)
        assert got.stdout == "sample 0\nsample 3\nend 3\n", got.stdout

    source.write_text("""
module top;
wire [2:0] v;
assign v[0] = v[1];
assign v[1] = v[0];
assign v[2] = v[1];
initial #1 $display("%b", v);
endmodule
""")
    run(exe, work, f"--report-islands={report}", "--dump-sir", source)
    data = report.read_text()
    assert "reason scc 0\n" in data and "members 3\n" in data, data
    rows = [line for line in data.splitlines() if " internal-predecessors=" in line]
    assert len(rows) == 2, data
    first, second = (row.split() for row in rows)
    assert first[1] == "0" and second[1] == "1", data
    assert first[-2] == second[-2] and first[-2].startswith("scc="), data
    assert first[-1] == "internal-predecessors=1" and second[-1] == "internal-predecessors=0", data


def approximate_state(exe, work):
    source = work / "two.sv"
    source.write_text("""module top;
  logic [3:0] a, q, left, divided;
  logic [139:0] wide, copied;
  logic [4:0] index;
  logic [7:0] mem[2];
  int edges=0;
  wire undriven;
  always @(posedge a[0]) edges++;
  always_comb begin
    q=a+4'b01xz;
    divided=a/4'd0;
    left=wide[index +: 4];
  end
  always_comb copied=wide;
  function automatic logic [3:0] read_local();
    logic [3:0] tmp; return tmp;
  endfunction
  initial begin
    #1; $display("initial %b %b %b %b %b",a,undriven,mem[0],read_local(),1'bx);
    a=4'bx1z0; wide={35{4'b1xz1}}; index=0; #1;
    $display("arith %b %b %b %b %b",a,q,divided,left,copied[69:64]);
    a[0]=1'bx; a[0]=1; #1; a[0]=1'bz; #1;
    $display("edges %0d oob %b",edges,mem[5]);
    force a=4'b1xxz; #1; $display("force %b",a); release a;
  end
endmodule
""")
    expected = {
        4: ["initial xxxx z xxxxxxxx xxxx x", "arith x1z0 xxxx xxxx 1xz1 z11xz1",
            "edges 1 oob xxxxxxxx", "force 1xxz"],
        2: ["initial 0000 0 00000000 0000 0", "arith 0100 1000 0000 1001 011001",
            "edges 1 oob 00000000", "force 1000"],
    }
    saved = work / "two.sir"
    saved.write_text(run(exe, work, "--dump-sir=1",source).stdout)
    for state, lines in expected.items():
        for tier in ("--tier=vm", "--tier=native", "--tier-check"):
            result = run(exe, work, tier, f"--state={state}",f"--cache-dir={work / 'cache'}",
                         f"--load-sir={saved}")
            assert result.stdout.splitlines() == lines, result
    run(exe, work, "--state=3",source,code=2)


def ordinary_native(exe, work):
    source = work / "ordinary-cli.sv"
    source.write_text("""module top;
  logic [3:0] data, first, second;
  always @* first = (data ^ 4'hf);
  always @* second <= first + 1'b1;
  // What a force may write keeps its writer outside islands.
  initial if (0) begin force first = 0; force second = 0; end
  initial begin
    #1; $display("%h %h",first,second);
    data=3; #1; $display("%h %h",first,second);
    data='z; #1; $display("%h %h",first,second);
  end
endmodule
""")
    for state in (2, 4):
        cache = work / f"ordinary-cache-{state}"
        flags = (f"--state={state}", f"--cache-dir={cache}")
        reference = run(exe, work, "--tier=vm", *flags, "--stats=json", source)
        expected, counts = reference.stdout.rstrip().rsplit("\n", 1)
        counts = json.loads(counts)
        modes = ((), ("--tier-check",)) if state == 2 else (("--tier-check",), ())
        cached = {}
        for checked in (*modes, *reversed(modes)):
            got = run(exe, work, "--tier=native", *checked, *flags, "--stats=json", source)
            output, stats = got.stdout.rstrip().rsplit("\n", 1)
            stats = json.loads(stats)
            assert output == expected
            if checked:
                assert stats == counts
            else:
                assert stats.pop("vm.instrs") < counts["vm.instrs"]
                assert stats == {key: n for key, n in counts.items() if key != "vm.instrs"}
            modules = {p: p.stat().st_mtime_ns for p in cache.glob("native-v1/*/model.cpp")}
            if checked in cached:
                assert modules == {p: stamp for p, stamp in cached.values()}
                continue
            new = modules.keys() - {p for p, stamp in cached.values()}
            assert len(new) == 1, new
            path, = new
            text = path.read_text()
            # The two always @* bodies and the initial's lone #1 entry.
            assert text.count("{{KIRIMA_MODEL_PROCESS,") == 3
            assert ("const int receipt=" in text) == bool(checked)
            cached[checked] = (path, modules[path])
        assert len(modules) == 2, modules


def variable_site_checks(exe, work):
    source = work / "site-check.sv"
    source.write_text("""module top;
  logic [63:0] input_word, q;
  logic tick;
  int changes;
  always @* begin
    q = input_word;
    q[7:4] = tick ? input_word[7:4] : 4'bxzzx;
    q[7:4] = input_word[7:4];
  end
  always @(posedge q[6] iff !tick) changes++;
  initial begin
    tick=0; input_word='z; #1; tick=1; #1;
    input_word=64'hff00ff00ff00ffff; #1; tick=0; #1;
    force q=0; input_word='1; #1; release q; #1;
    $display("%h %0d",q,changes);
  end
endmodule
""")
    # Force targets are held at setup. Exercise the same program without a
    # pre-marked slot to prove that the checker executes direct equality.
    for held in (True, False):
        if not held:
            source.write_text(source.read_text().replace("force q=0;", "")
                              .replace("release q;", ""))
        for state in (2, 4):
            base = [f"--state={state}", "--stats=json", source]
            reference = run(exe, work, "--tier=vm", *base)
            for mode in ("--tier-check", "--tier=native"):
                got = run(exe, work, mode, f"--cache-dir={work}/site-cache", *base)
                output, counts = got.stdout.rstrip().rsplit("\n", 1)
                expected, vm_counts = reference.stdout.rstrip().rsplit("\n", 1)
                stats, vm_stats = json.loads(counts), json.loads(vm_counts)
                if mode == "--tier=native":
                    stats.pop("vm.instrs")
                    vm_stats.pop("vm.instrs")
                assert output == expected and stats == vm_stats
    # The two writes of q[7:4] keep distinct binding indices but should
    # share a single equality test specialization within each model.
    shared = False
    for model in (work / "site-cache").rglob("model.cpp"):
        sites = {}
        for shape, index in re.findall(r"equal_site<([0-9,]+)>\(binding,(\d+),v\)", model.read_text()):
            sites.setdefault(shape, set()).add(index)
        if any(len(indices) > 1 for indices in sites.values()):
            shared = True
    assert shared, "no shared equality check across distinct variable sites"
    heap = Path(__file__).resolve().parents[1] / "context/designs/variable_site_heap.sv"
    expected = run(exe, work, "--tier=vm", "--state=2", "--stats=json", heap)
    checked = run(exe, work, "--tier-check", "--state=2", "--stats=json",
                  f"--cache-dir={work}/site-cache", heap)
    assert checked.stdout == expected.stdout
    assert checked.stdout.splitlines()[0] == "final 64 64"

    # Make only bypass accounting wrong. Attempt order, RHS and observable
    # values still match, so only an actual site-mode shadow can reject this.
    for name, before, after, code in (
        ("missing-site-charge", "++*binding->logical_slot_writes;", "(void)binding;", 3),
        ("old-descriptor", "sizeof(kirima_site_module_v1),KIRIMA_ABI_MAJOR",
         "sizeof(kirima_module_table),KIRIMA_ABI_MAJOR", 0),
        ("new-fusion-prefix", "},{},{}},{KIRIMA_SERVICE_VARIABLE_SITE",
         "},{KIRIMA_SERVICE_FUSION,2},{}},{KIRIMA_SERVICE_VARIABLE_SITE", 0),
        ("other-site-version", "KIRIMA_SERVICE_VARIABLE_SITE,KIRIMA_VARIABLE_SITE_VERSION",
         "KIRIMA_SERVICE_VARIABLE_SITE,2", 0),
        ("wrong-site-count", "sizeof(sites)/sizeof(*sites),sites,site_entries",
         "0,sites,site_entries", 2),
    ):
        compiler = work / name
        compiler.write_text(f"#!{sys.executable}\n" + f"""
from pathlib import Path
import os, sys
for arg in sys.argv[1:]:
    if arg.endswith("model.cpp"):
        path = Path(arg)
        text = path.read_text()
        assert text.count({before!r}) == 1
        path.write_text(text.replace({before!r}, {after!r}))
os.execvp("c++", ["c++", *sys.argv[1:]])
""")
        compiler.chmod(0o700)
        got = run(exe, work, "--tier-check", "--state=2", f"--cxx={compiler}",
                  f"--cache-dir={work}/site-cache", "--stats=json", source, code=code)
        if code == 3:
            assert "generated member did not return" in got.stderr
        elif code == 2:
            assert "invalid native variable site table" in got.stderr
        else:
            expected = run(exe, work, "--tier=vm", "--state=2", "--stats=json", source)
            assert got.stdout == expected.stdout



def native_cache(exe, work):
    source = work / "native.sv"
    source.write_text("""module top;
  logic a, q;
  always_comb q = ~a;
  initial begin a=0; #1; $display("%b",q); a='x; #1; $display("%b",q); end
endmodule
""")
    cache = work / "cache with spaces"
    args = ["--tier=native","--tier-check",f"--cache-dir={cache}",source]
    with ThreadPoolExecutor(3) as workers:
        results = list(workers.map(lambda _: run(exe, work, *args), range(3)))
    assert all(r.stdout == "1\nx\n" for r in results)
    modules = {p:p.stat().st_mtime_ns for p in cache.glob("native-v1/*/model.so")}
    assert modules
    run(exe, work, *args)
    assert modules == {p:p.stat().st_mtime_ns for p in cache.glob("native-v1/*/model.so")}
    missing = f"--cxx={work / 'missing compiler'}"
    assert run(exe, work, "--tier=auto",missing,source).stdout == results[0].stdout
    run(exe, work, "--tier=native",missing,source,code=2)
    compiler = work / "broken compiler"
    compiler.write_text('#!/bin/sh\nif [ "$1" = --version ]; then echo test; exit 0; fi\nexit 7\n')
    compiler.chmod(0o700)
    run(exe, work, "--tier=auto",f"--cxx={compiler}",f"--cache-dir={cache}",source,code=2)
    assert set(cache.glob("native-v1/*/model.so")) == set(modules)
    assert not list(cache.glob("native-v1/.build-*"))
    run(exe, work, "--tier=invalid",source,code=2)

    # On macOS a GCC-built module can register cleanup on the simulation
    # thread. Exercise both a freshly built module and a cache hit.
    if sys.platform == "darwin":
        gcc = next((cxx for directory in os.get_exec_path()
                    for cxx in Path(directory).glob("g++-[0-9]*")
                    if re.fullmatch(r"g\+\+-\d+", cxx.name) and os.access(cxx, os.X_OK)), None)
        if gcc:
            for _ in range(2):
                assert run(exe, work, *args, f"--cxx={gcc}").stdout == results[0].stdout


def preserve(exe, work):
    source = work / "ports.sv"
    source.write_text("""module dut(input wire d, output wire q);
  wire inner; assign inner=d; assign q=inner;
endmodule
module top(input wire x, output wire y);
  logic hidden; dut u(x,y);
endmodule
""")
    def marked(*args):
        dump = run(exe, work, *args, "--dump-sir").stdout
        return {line.split('"')[1] for line in dump.splitlines()
                if line.startswith("slot ") and "observable" in line}

    assert marked(source, "--preserve=none") == set()
    assert marked(source, "--preserve=ports") == {"top.x", "top.y"}
    assert marked(source, "--preserve=all") == {"top.x", "top.y", "top.hidden", "top.u.inner"}
    saved = work / "ports.sir"
    saved.write_text(run(exe, work, source, "--preserve=ports", "--dump-sir=1").stdout)
    assert marked(f"--load-sir={saved}", "--public=top.hidden") == {"top.x","top.y","top.hidden"}
    run(exe, work, "--preserve=bad", source, code=2)


def race_replays(exe, work):
    racing = work / "racing.sv"
    racing.write_text("""module top;
  bit q;
  initial
    #1 q = 1;
  initial #1 q = 0;
  initial #2 $display("q=%b", q);
endmodule
""")
    options = ["--race-check=7", "--race-seed=4", "--public=top.q"]
    got = run(exe, work, *options, racing)
    assert got.stdout == run(exe, work, racing).stdout
    assert "time=1 ticks" in got.stderr and "top.initial0" in got.stderr and "top.initial1" in got.stderr
    assert "racing.sv:4:" in got.stderr and "racing.sv:5:" in got.stderr, got.stderr
    assert run(exe, work, *options, racing).stderr == got.stderr
    clean = work / "clean.sv"
    clean.write_text("""module top;
  integer fd, ch;
  logic [7:0] ram[0:0];
  initial begin
    ch=$fgetc(32'h80000000);
    fd=$fopen("append.txt","a"); $fwrite(fd,"%c",ch); $fclose(fd);
    ram[0]=8'hac; $writememh("saved.hex",ram);
    ram[0]=0; $readmemh("saved.hex",ram);
    $display("seen %c %h",ch,ram[0]);
  end
endmodule
""")
    (work / "append.txt").write_text("base")
    replay = subprocess.run([exe, *options, clean], cwd=work, input="Q", text=True,
                            capture_output=True, timeout=30)
    assert replay.returncode == 0 and replay.stdout == "seen Q ac\n", replay
    assert "no difference in 7 race replay(s)" in replay.stderr
    assert (work / "append.txt").read_text() == "baseQ"
    seek = work / "seek.sv"
    seek.write_text("""module top;
  integer pos, status, ch;
  initial begin
    pos=$ftell(32'h80000000); ch=$fgetc(32'h80000000);
    status=$fseek(32'h80000000,0,0);
    $display("%0d %c %0d %c",pos,ch,status,$fgetc(32'h80000000));
  end
endmodule
""")
    inp = work / "input.bin"
    inp.write_bytes(b"abc")
    with inp.open("rb") as stream:
        stream.seek(1)
        redirect = subprocess.run([exe, *options, seek], cwd=work, stdin=stream,
                                  text=True, capture_output=True, timeout=30)
    assert redirect.stdout == "1 b 0 a\n" and "no difference in 7" in redirect.stderr, redirect
    pipe = subprocess.run([exe, *options, seek], cwd=work, input="ab",
                          text=True, capture_output=True, timeout=30)
    assert pipe.stdout == "-1 a -1 b\n" and "no difference in 7" in pipe.stderr, pipe
    for flag in ("--race-check=0","--race-seed=-1","--public="):
        run(exe, work, flag, racing, code=2)


def comparison_masks(exe, work):
    # :issue: 225
    # 12.5.1, 11.4.6 and 11.4.13. A constant used both as a mask and as
    # data must retain its wildcards only in the comparison operand.
    source = work / "masks.sv"
    saved = work / "masks.sir"
    report = work / "masks.jsonl"
    widths = (4, 64, 65, 129)
    modules = []
    for width in widths:
        z = f"{width}'b1" + "?" * (width - 2) + "0"
        x = z.replace("?", "x")
        modules.append(f"""module m{width};
  logic [{width - 1}:0] a, stored;
  wire eq = a ==? {z};
  wire ne = a !=? {x};
  wire member = a inside {{{z}}};
  task show;
    bit mz, mx;
    casez (a) {z}: mz=1; default: mz=0; endcase
    casex (a) {x}: mx=1; default: mx=0; endcase
    $display("%0d %b %b%b%b%b%b %b%b", {width},a[0],mz,mx,eq,ne,member,stored[1],a ==? stored);
  endtask
  initial begin
    stored={z}; a='1; a[0]=0; #1; show;
    a[0]=1; #1; show;
  end
endmodule
""")
    source.write_text("".join(modules))
    saved.write_text(run(exe, work, "--dump-sir=1", source).stdout)
    for state in (2, 4):
        # The high bit matches and the low bit selects the hit or miss.
        # stored is ordinary data. In 2-state mode its '?' bits read as 0.
        hit, miss = ("00", "00") if state == 2 else ("z1", "z0")
        expected = sorted(line for width in widths for line in
                          (f"{width} 0 11101 {hit}", f"{width} 1 00010 {miss}"))
        for design in (source, f"--load-sir={saved}"):
            for tier in ("--tier=vm", "--tier=native", "--tier-check"):
                got = run(exe, work, f"--state={state}", tier, f"--cache-dir={work}/cache",
                          f"--report-tier={report}", design)
                assert sorted(got.stdout.splitlines()) == expected, (state, tier, design, got.stdout)
                if tier == "--tier=native":
                    rows = [json.loads(line) for line in report.read_text().splitlines()]
                    # The three continuous assignments per width must exercise generated code.
                    generated = [r for r in rows if r["island"] is not None and r["native_calls"]]
                    assert len(generated) == 3 * len(widths), rows


def sought_constants(exe, work):
    # :issue: 351
    # 11.4.5, 11.4.6, 11.4.13, 12.5 and 20.9 (SIR_SPEC.md 5.2). The x and z of
    # a constant that a comparison looks for stay in two-state mode, so both
    # modes give the same result for a known value: here one that differs
    # from the constant only where that has x or z.
    source = work / "sought.sv"
    saved = work / "sought.sir"
    report = work / "sought.jsonl"
    widths = (4, 64, 65, 129)
    modules = []
    for width in widths:
        inner = width - 2
        spellings = (f"{width}'b1{'x' * inner}0", "P", f"{{1'b1, {inner}'b{'x' * inner}, 1'b0}}",
                     f"{{1'b1, {{{inner}{{1'bz}}}}, 1'b0}}")
        forms = [("v === {}", 0), ("v !== {}", 1), ("{} === v", 0), ("{} !== v", 1),
                 ("v ==? {}", 1), ("v !=? {}", 0), ("v inside {{{}}}", 1)]
        compared = [(form.format(k), bit) for form, bit in forms for k in spellings]
        counted = [("$isunknown(v)", 0), ("$countbits(v, 'x) != 0", 0), ("$countbits(v, 'x, 'z) != 0", 0),
                   ("$countbits(v, {1'b0, 1'bz}) != 0", 0), ("$countbits(v, P[1]) != 0", 0),
                   (f"$countbits(v, 1'b0) == {width - 1}", 1)]
        cases = "".join(f"    {word} ({subject}) {item}: r[{i}] = 1; default: r[{i}] = 0; endcase\n"
                        for i, (word, subject, item) in enumerate(
                            [("case", "v", k) for k in spellings] + [("case", k, "v") for k in spellings]
                            + [("casez", "v", spellings[3])] + [("casex", "v", k) for k in spellings]))
        n, m = len(compared), len(counted)
        first = ", ".join(e for e, _ in compared)
        second = ", ".join(e for e, _ in counted)
        modules.append(f"""module m{width};
  localparam logic [{width - 1}:0] P = {spellings[0]};
  typedef struct {{logic [{width - 1}:0] a; logic b;}} pair;
  logic [{width - 1}:0] v = {width}'b1{'0' * (width - 1)}, stored = P;
  pair p;
  logic clk = 0, bad = 0;
  wire [{n - 1}:0] w1 = {{{first}}};
  wire [{m - 1}:0] w2 = {{{second}}};
  logic [{n - 1}:0] c1; logic [{m - 1}:0] c2;
  always_comb begin c1 = {{{first}}}; c2 = {{{second}}}; end
  class reader;
    logic [{width - 1}:0] v;
    function logic [{n + m - 1}:0] get(); return {{{first}, {second}}}; endfunction
  endclass
  function automatic logic [12:0] items(logic [{width - 1}:0] v);
    logic [12:0] r;
{cases}    return r;
  endfunction
  assert property (@(posedge clk) !$isunknown(v) && v !== P && v !== {spellings[3]}) else bad = 1;
  initial begin
    static reader o = new;
    #1 clk = 1; #1 o.v = v; p = '{{v, 1'b0}};
    $display("{width} %b %b", w1, w2);
    $display("{width} %b %b", c1, c2);
    $display("{width} %b", o.get());
    $display("{width} %b %b", items(v), bad);
    $display("{width} %b %b", p === pair'{{P, 1'b0}}, p === pair'{{{spellings[2]}, 1'b0}});
    $display("{width} data %b %b", v === stored, v === {{v[{width - 1}], {inner}'b{'x' * inner}, 1'b0}});
  end
endmodule
""")
    source.write_text("".join(modules))
    saved.write_text(run(exe, work, "--dump-sir=1", source).stdout)
    one = "".join(str(bit) for _, bit in compared)
    two = "".join(str(bit) for _, bit in counted)
    for state in (2, 4):
        # A variable, and an operand that is not wholly constant, are data.
        data = "1 1" if state == 2 else "0 0"
        expected = sorted(f"{width} {text}" for width in widths for text in
                          (f"{one} {two}", f"{one} {two}", one + two, "1111100000000 0", "0 0",
                           f"data {data}"))
        for design in (source, f"--load-sir={saved}"):
            for tier in ("--tier=vm", "--tier=native", "--tier-check"):
                got = run(exe, work, f"--state={state}", tier, f"--cache-dir={work}/cache",
                          f"--report-tier={report}", design)
                assert sorted(got.stdout.splitlines()) == expected, (state, tier, design, got.stdout)
                if tier == "--tier=native":
                    rows = [json.loads(line) for line in report.read_text().splitlines()]
                    assert sum(1 for r in rows if r["island"] is not None and r["native_calls"]) >= len(widths), rows


def wide_indexed_selects(exe, work):
    # 11.5.1. Read the same range from both ends. Check every bit,
    # including words wholly outside the source and a partial last word.
    source = work / "slices.sv"
    saved = work / "slices.sir"
    report = work / "slices.jsonl"
    widths = (65, 127, 128, 129, 271)
    modules = []
    expected = {2: [], 4: []}
    for width in widths:
        size = 8 * width
        data = ("1x001z10110" * (size // 11 + 1))[:size]
        indices = [-width, 1 - width, -65, -1, 0, 1, 63, 64, size - width,
                   size - 1, size, -(2**31), 2**31 - 1, None]
        def select(pos, state):
            bits = "".join(data[size - i - 1] if 0 <= i < size else "x"
                           for i in reversed(range(pos, pos + width)))
            return bits if state == 4 else bits.replace("x", "0").replace("z", "0")

        steps = []
        for step, index in enumerate(indices):
            low = "32'bx" if index is None else f"32'h{index % (2**32):x}"
            high = "32'bz" if index is None else f"32'h{(index + width - 1) % (2**32):x}"
            steps.append(f'    lo={low}; hi={high}; #1; $display("{width} {step} %b %b", up, down);')
            for state in (2, 4):
                if index is None and state == 4:
                    up = down = "x" * width
                elif index is None:
                    up, down = select(0, state), select(1 - width, state)
                else:
                    up = down = select(index, state)
                expected[state].append(f"{width} {step} {up} {down}")
        body = "\n".join(steps)
        modules.append(f"""module slice{width};
  logic [{size - 1}:0] data;
  logic signed [31:0] lo, hi;
  wire [{width - 1}:0] up = data[lo +: {width}];
  wire [{width - 1}:0] down = data[hi -: {width}];
  initial begin
    data={size}'b{data};
{body}
  end
endmodule
""")
    source.write_text("".join(modules))
    saved.write_text(run(exe, work, "--dump-sir=1", source).stdout)
    for state, lines in expected.items():
        mode = f"--state={state}"
        vm = run(exe, work, mode, "--disable-pass=islands", source)
        assert sorted(vm.stdout.splitlines()) == sorted(lines), (mode, vm.stdout)
        for design in (source, f"--load-sir={saved}"):
            for tier, calls in (("--tier=native", "native_calls"), ("--tier-check", "check_native_calls")):
                got = run(exe, work, mode, tier, f"--cache-dir={work}/cache",
                          f"--report-tier={report}", design)
                assert sorted(got.stdout.splitlines()) == sorted(lines), (mode, tier, design, got.stdout)
                rows = [json.loads(line) for line in report.read_text().splitlines()]
                generated = [r for r in rows if r["island"] is not None and r[calls]]
                assert len(generated) == 2 * len(widths), rows

        warned = run(exe, work, mode, "--bounds-check=warn", "--tier=native", source)
        assert sorted(warned.stdout.splitlines()) == sorted(lines)
        assert warned.stderr.count("warning: index or packed selection") == 2 * len(widths)


def packed_logic(exe, work, width=129):
    source = work / "logic.sv"
    report = work / "logic.report"
    source.write_text("""module top;
  localparam W=WIDTH;
  logic [W-1:0] a,b;
  wire [W-1:0] conj=a&b, disj=a|b, xored=a^b, xn=a~^b, inverted=~a;
  wire [W-1:0] constant_xor=a ^ WIDTH'hz;
  wire [5:0] compared={a==b,a!=b,a===b,a!==b,a==?b,a!=?b};
  bit [W-1:0] clean;
  always_comb clean=b;
  task show;
    $display("%b %h %h %h %h %h %h %h",compared,conj,disj,xored,xn,inverted,constant_xor,clean);
  endtask
  initial begin
    a='0; b='0; #1; show;
    a[W-1]=1; b[63:59]=5'bxz10x; #1; show;
    a='z; b='x; #1; show;
    b=a; #1; show;
    a='1; b='1; #1; show;
  end
endmodule
""".replace("WIDTH", str(width)))
    saved = work / "logic.sir"
    saved.write_text(run(exe, work, "--dump-sir=1", source).stdout)
    for state in ("--state=4", "--state=2"):
        baseline = run(exe, work, state, "--disable-pass=islands", source).stdout
        assert len(baseline.splitlines()) == 5
        for design in ([source], [f"--load-sir={saved}"]):
            checked = run(exe, work, state, "--tier=native", "--tier-check", f"--cache-dir={work}/cache",
                          f"--report-islands={report}", *design)
            assert checked.stdout == baseline
            assert "reason codegen-unsupported 0\n" in report.read_text(), report.read_text()


def aligned_clocked_writes(exe, work):
    source = work / "clocked_parts.sv"
    source.write_text("""module top;
  bit clk;
  bit [2:0] parent;
  int lane;
  logic [2:0][31:0] bank='0;
  logic [7:0] data;
  always_ff @(posedge clk) bank[parent][lane*8 +: 8] <= data;
  initial for (int n=0; n<18; n++) begin
    parent=(n/3)%4; lane=n%6-1; data=8'h51+n;
    #1; clk=1; #1; $display("%024h",bank); clk=0;
  end
endmodule
""")
    # Keep the reference in bytes. The DUT uses three packed 32-bit words.
    bank = bytearray(12)
    expected = []
    for n in range(18):
        parent, lane = n // 3 % 4, n % 6 - 1
        if parent < 3 and 0 <= lane < 4:
            bank[4 * parent + lane] = 0x51 + n
        expected.append(bank[::-1].hex())
    for state in (2, 4):
        result = run(exe, work, f"--state={state}", "--tier=native", "--tier-check",
                     "--max-scc-iter=65536", f"--cache-dir={work}/cache", "--stats=json", source)
        lines = result.stdout.splitlines()
        assert lines[:-1] == expected, result.stdout
        stats = json.loads(lines[-1])
        assert stats["island.members"] == 1 and stats[f"island.evals{state}"] == 18, stats


def native_level_udp(exe, work):
    source = work / "levels.sv"
    source.write_text("""primitive levels(y,a,b,c);
  output y; input a,b,c;
  table
    0 0 ? : 0;
    0 1 b : 1;
    1 ? 1 : 1;
    1 1 0 : 0;
    x ? 0 : 1;
    0 x 1 : x;
  endtable
endprimitive
module top;
  logic [2:0] inputs; wire y;
  levels u(y,inputs[0],inputs[1],inputs[2]);
  function automatic logic drive(int k);
    case(k%4) 0:return 0; 1:return 1; 2:return 1'bx; default:return 1'bz; endcase
  endfunction
  initial for(int n=0;n<64;n++) begin
    inputs={drive(n/16),drive(n/4),drive(n)};
    #1; $display("%b",y);
  end
endmodule
""")
    report = work / "levels.report"
    for state in (2, 4):
        expected = []
        for n in range(64):
            digits = "0100" if state == 2 else "01xx"
            a, b, c = (digits[n // scale % 4] for scale in (1, 4, 16))
            if (a == b == "0") or (a == b == "1" and c == "0"):
                y = "0"
            elif ((a == "0" and b == "1" and c != "x") or (a == "1" and c == "1")
                  or (a == "x" and c == "0")):
                y = "1"
            else:
                y = "0" if state == 2 else "x"
            expected.append(y)
        result = run(exe, work, f"--state={state}", "--tier=native", "--tier-check",
                     f"--cache-dir={work}/cache", f"--report-islands={report}", source)
        assert result.stdout.splitlines() == expected, result.stdout
        assert "members 1\n" in report.read_text() and "reason codegen-unsupported 0\n" in report.read_text()


def indexed_native_storage(exe, work):
    source = work / "index.sv"
    report = work / "index.report"
    source.write_text("""module top;
  bit clk; logic signed [4:0] i; int j; logic signed [5:0] pos;
  logic [7:0] mem[-2:1][4:3]; logic [6:0] x; logic [7:0] q; logic [3:0] d;
  always_ff @(posedge clk) begin
    mem[i][j][pos+:4] <= d;
    q <= mem[i][j];
  end
  always_comb begin x=0; x[pos+:4]=d; end
  initial begin
    i=-2; j=4; pos=-1; d=4'bx101; #1;
    repeat (10) begin clk=1; #1; clk=0; #1;
      $display("%0d,%0d,%0d %b %b %b",i,j,pos,q,x,mem[-2][4]);
      i= i==1 ? -2 : i+1; j=j==3?4:3; pos+=1; end
    i='x; pos='x; clk=1; #1; $display("%b %b",q,x);
  end
endmodule
""")
    saved = work / "index.sir"
    saved.write_text(run(exe, work, "--dump-sir=1", source).stdout)
    for state in (4, 2):
        args = (f"--state={state}", "--max-scc-iter=65536")
        reference = run(exe, work, "--disable-pass=islands", *args, source)
        for design in (source, f"--load-sir={saved}"):
            observed = run(exe, work, "--tier=native", "--tier-check",
                           f"--report-islands={report}", f"--cache-dir={work / 'cache'}",
                           *args, design)
            assert observed.stdout == reference.stdout and len(observed.stdout.splitlines()) == 11
            assert "reason codegen-unsupported 0" in report.read_text(), report.read_text()


def blocking_race_lint(exe, work):
    src = work / "clock-race.sv"
    src.write_text("""module top;
  bit clk, other; logic [3:0] data; int q, f, late, other_read, a[2], separate;
  function automatic logic [3:0] sample(); return data; endfunction
  always @(posedge clk) begin data=1; a[0]=2; end
  always @(posedge clk) q<=sample();
  always @(negedge clk) f<=data;
  always @(posedge other) other_read<=data;
  always @(posedge clk) separate<=a[1];
  initial begin #1; @(posedge clk); q=data; #0; late=data; end
  initial begin #2; clk=1; #1; clk=0; end
endmodule
""")
    flag = "-Wkirima-race-blocking"
    def reports(result):
        return [line for line in result.stderr.splitlines() if line.endswith("[" + flag + "]")]
    warning = reports(run(exe, work, flag, src))
    assert len(warning) == 2 and all("top.data" in line and "posedge of top.clk" in line
                                     for line in warning), warning
    assert any("top.initial0" in line for line in warning), warning
    saved = work / "clock-race.sir"
    saved.write_text(run(exe, work, "--dump-sir=1",src).stdout)
    assert reports(run(exe, work, flag, f"--load-sir={saved}")) == warning
    assert len(reports(run(exe, work, "-Werror=kirima-race-blocking",src,code=2))) == 2
    assert not reports(run(exe, work,flag,"-Wno-kirima-race-blocking",src))
    # Every type of data, also those without a width (4.8, #391).
    values = {"real": "r + 1.0", "shortreal": "r + 1.0", "int": "r + 1", "logic [3:0]": "r + 1",
              "string": '{r, "b"}'}
    for kind, value in values.items():
        src.write_text(f"""module top;
  bit clk; {kind} r, q, own;
  always @(posedge clk) r = {value};
  always @(posedge clk) q = r;
  always @(posedge clk) own = {value.replace("r", "own", 1)};
  initial #1 clk = 1;
endmodule
""")
        warning = reports(run(exe, work, flag, src))
        assert len(warning) == 1 and "top.r" in warning[0], (kind, warning)


def mixed_wait_order(exe, work):
    source = work / "mixed-wait.sv"
    source.write_text("""module top;
  bit clk, kick; int q;
  always @(posedge clk or posedge kick) q <= 1;
  always @(posedge clk) q <= 3;
  initial begin
    #4;
    repeat (4) begin @(posedge clk); q <= 2; end
  end
  initial begin
    repeat(8) begin
      #1; clk=1; #1; clk=0; $display("%0d",q);
      kick=1; #0; kick=0;
    end
  end
endmodule
""")
    reference = run(exe, work, "--disable-pass=islands", source).stdout
    assert len(reference.splitlines()) == 8 and len(set(reference.splitlines())) > 1
    for tier in ("--tier=vm", "--tier=native", "--tier-check"):
        observed = run(exe, work, "--enable-pass=islands", tier, f"--cache-dir={work / 'cache'}", source)
        assert observed.stdout == reference, (tier, reference, observed)

def scc_iterations(exe, work):
    source = work / "ring.sv"
    report = work / "ring.report"
    cache = f"--cache-dir={work / 'ring-cache'}"
    source.write_text("""module top;
  bit [31:0] a,b; bit enable; wire [31:0] out = b;
  always_comb a = enable ? (b << 1) | 1 : 0;
  always_comb b = a;
  initial begin #1; enable=1; #1; $display("%h",out);
    enable=0; #1; enable=1; #1; $display("%h",out); end
endmodule
""")
    for tier in ("--tier=vm", "--tier=native", "--tier-check"):
        args = ("--enable-pass=islands", tier, cache, f"--report-islands={report}")
        run(exe, work, *args, "--max-scc-iter=32", source, code=5)
        for limit in (33, 0):
            result = run(exe, work, *args, f"--max-scc-iter={limit}", source)
            assert result.stdout == "ffffffff\nffffffff\n", result
        graph = report.read_text().splitlines()
        members = [line for line in graph if "internal-predecessors=" in line]
        assert len(members) == 2 and all("level=0" in line for line in members), graph
        assert any("level=1 predecessors=" in line for line in graph), graph

    source.write_text("""module top;
  bit a,b;
  always_comb a = ~b;
  always_comb b = a;
endmodule
""")
    for tier in ("--tier=vm", "--tier=native", "--tier-check"):
        result = run(exe, work, "--enable-pass=islands", tier, cache,
                     "--max-scc-iter=4", source, code=5)
        assert "kirima-comb-not-converged" in result.stderr, result
        assert "previous=top.a,top.b last=top.a,top.b" in result.stderr, result
        default_limit = run(exe, work, tier, cache, source, code=5)
        assert "kirima-comb-not-converged" in default_limit.stderr, default_limit
        assert "--max-scc-iter=65536 previous=top.a,top.b last=top.a,top.b" in default_limit.stderr


def scc_transient_changes(exe, work):
    source = work / "transient.sv"
    # Both processes read a value from their peer. The first process uses
    # a default and an override. A second such write can keep both awake.
    for second, limit in (("y = 0; if (x) y = 7;", True),
                          ("if (x) y = 7; else y = 0;", False)):
        source.write_text(f"""module top;
  logic enable, x;
  logic [3:0] y, copy;
  always_comb begin
    x = 0; if (enable) x = 1;
    copy = y;
  end
  always_comb begin {second} end
  initial begin
    enable = 0; #1 enable = 1; #1 $display("%d", copy); $finish;
  end
endmodule
""")
        for tier in ("--tier=vm", "--tier=native", "--tier-check"):
            for state in ("--state=2", "--state=4"):
                result = run(exe, work, tier, state, "--max-scc-iter=8",
                             f"--cache-dir={work / 'ring-cache'}", source, code=5 if limit else 0)
                if limit:
                    assert "kirima-comb-not-converged" in result.stderr, result
                    assert "previous=top.x,top.y last=top.x,top.y" in result.stderr, result
                    assert "if/else assignment" in result.stderr, result
                else:
                    assert result.stdout.strip() == "7", result
                    assert "if/else assignment" not in result.stderr, result


def scc_equal_writes(exe, work):
    source = work / "scc-equal.sv"
    cache = f"--cache-dir={work / 'ring-cache'}"
    # The same two processes oscillate for four rounds. Only an actual change
    # to the side output should put it in the SCC history for that round.
    for store, changed, slots in (("", 0, "top.a,top.b"),
                                  ("side = 0;", 0, "top.a,top.b"),
                                  ("side[2:1] = 0;", 0, "top.a,top.b"),
                                  ("side[2:1] = {2{~b}};", 4, "top.side,top.a,top.b")):
        source.write_text(f"""module top;
  bit a, b; bit [3:0] side;
  always_comb begin {store} a = ~b; end
  always_comb b = a;
endmodule
""")
        for tier in ("--tier=vm", "--tier=native", "--tier-check"):
            result = run(exe, work, "--enable-pass=islands", tier, cache, "--max-scc-iter=4",
                         "--stats=json", source, code=5)
            assert f"previous={slots} last={slots}" in result.stderr, result.stderr
            assert "if/else assignment" not in result.stderr, result.stderr
            stats = json.loads(result.stdout.splitlines()[-1])
            assert stats["island.member_evals"] == 8, stats
            assert stats["slot.writes"] == (12 if store else 8), stats
            assert stats["slot.changes"] == 8 + changed, stats


def state_report(exe, work):
    source = work / "states.sv"
    source.write_text("""module top;
  logic [3:0] data, y; bit clk;
  always_comb y = data + clk;
  initial begin data=1; #1; clk=1; #1; $display("%d",y); end
endmodule
""")
    plain = run(exe, work, "--enable-pass=islands", source)
    got = run(exe, work, "--enable-pass=islands", "--report-state-opt", "--stats=json", source)
    stdout, counts = got.stdout.rstrip().rsplit("\n", 1)
    assert stdout == plain.stdout.rstrip()
    assert "top.clk storage=2 reason=declared-two-state" in got.stderr
    assert "top.data storage=4 reason=declared-four-state" in got.stderr
    pairs = re.findall(r"^state island [0-9]+ two=([0-9]+) four=([0-9]+) fraction=(?:[0-9]+/[0-9]+|n/a)$", got.stderr, re.M)
    stats = json.loads(counts)
    assert pairs and sum(int(a) for a, _ in pairs) == stats["island.evals2"]
    assert sum(int(b) for _, b in pairs) == stats["island.evals4"]


def tier_report(exe, work):
    bench = Path(__file__).resolve().parents[2] / "bench"
    report = work / "tier.jsonl"
    option = f"--report-tier={report}"
    cache = f"--cache-dir={work / 'cache'}"

    def profile(*args):
        plain = run(exe, work, cache, "--stats=json", *args)
        measured = run(exe, work, cache, "--stats=json", option, *args)
        assert measured.stdout == plain.stdout
        stats = json.loads(measured.stdout.splitlines()[-1])
        rows = [json.loads(line) for line in report.read_text().splitlines()]
        assert [r["process_id"] for r in rows] == list(range(stats["sir.processes"]))
        assert sum(r["vm_instructions"] + r["check_vm_instructions"] for r in rows) == stats["vm.instrs"]
        return rows, stats

    comb = bench / "comb_chain.sv"
    # Glitch observation keeps the individual body calls. The fusion test
    # separately accounts for evaluations inlined into the group function.
    observed = ("--wave-glitches", f"--wave={work / 'tier.vcd'}")
    for flags, field in [(("--tier=vm",), "vm_entries"),
                         (("--tier=native",), "native_calls"),
                         (("--tier-check",), "check_native_calls")]:
        rows, stats = profile(*flags, *observed, comb, "+n=7")
        members = [r for r in rows if r["island"] is not None]
        assert len(members) == 8 and all(r[field] == 8 for r in members)
        assert sum(r[field] for r in members) == stats["island.member_evals"]
        for r in members:
            assert not r["blocking_members"] and r["rejection"] is None
            assert r["generation"] == ("not-attempted" if field == "vm_entries" else "available")
            if field == "check_native_calls":
                assert r["check_vm_entries"] == 8 and r["check_vm_instructions"] > 0
                assert r["native_calls"] == r["vm_entries"] == r["vm_instructions"] == 0

    # A runtime-bound loop stays on the VM. Its 16 peers keep their original clock edges.
    source = work / "runtime_bound_shift.sv"
    shift = (bench / "nba_shift.sv").read_text()
    assert "i < 64" in shift
    source.write_text(shift.replace("i < 64", "i < n", 1))
    saved = work / "tier.sir"
    saved.write_text(run(exe, work, "--dump-sir=1", source).stdout)
    args = ("--tier=native", "--state=2", "+n=7")
    rows, stats = profile(*args, source)
    reload_rows, reload_stats = profile(*args, f"--load-sir={saved}")
    assert reload_rows == rows and reload_stats == stats
    members = [r for r in rows if r["island"] is not None]
    rejected, peers = mixed_loop_members(members)
    assert stats["island.evals2"] == 7
    assert rejected["vm_entries"] == 7 and rejected["native_calls"] == 0
    assert all(r["native_calls"] + r["fused_evals"] == 7 and r["vm_entries"] == 0 for r in peers)
    static, = (r for r in rows if r["name"].endswith(".$static"))
    assert static["vm_entries"] == 1 and static["vm_instructions"] > 0

    # SIR format 1 admits byte escapes in process names. The report must
    # remain one parseable JSON line per row, including control bytes.
    escaped = work / "tier-names.sir"
    old_name = rejected["name"]
    new_name = r'quoted\"path\\tab\tnext\n\xe8\xa8\x88\xff'
    renamed = saved.read_text().replace(f'name="{old_name}"', f'name="{new_name}"')
    assert renamed != saved.read_text()
    escaped.write_text(renamed)
    escaped_rows, _ = profile("--tier=vm", "+n=1", f"--load-sir={escaped}")
    assert escaped_rows[rejected["process_id"]]["name"] == 'quoted"path\\tab\tnext\n計ÿ'

    ordinary = work / "tier-ordinary.sv"
    ordinary.write_text("""module top;
  logic a, q;
  always @* q = ~a;
  initial begin a=0; #1; a=1; #1; $display("%b",q); end
endmodule
""")
    rows, _ = profile("--tier=native", ordinary)
    generated, = (r for r in rows if r["name"] == "top.always0" and r["native_calls"])
    assert generated["island"] == 0 and not generated["exclusions"]
    assert generated["generation"] == "available" and generated["vm_entries"] == 0
    rows, _ = profile("--tier=auto", f"--cxx={work/'missing-compiler'}", ordinary)
    fallback = rows[generated["process_id"]]
    assert fallback["generation"] == "compiler-unavailable" and fallback["vm_entries"] > 0
    rows, _ = profile("--disable-pass=islands", "--tier=native", comb, "+n=7")
    assert all(r["generation"] == "not-attempted" and r["native_calls"] == 0 for r in rows)

    # A generated body can be available without ever receiving its edge.
    idle = work / "tier-idle.sv"
    idle.write_text("""module top;
  bit clk, q;
  always_ff @(posedge clk) q <= ~q;
  initial #1 $finish;
endmodule
""")
    idle_rows, _ = profile("--tier=native", idle)
    unused, = (r for r in idle_rows
               if r["name"] == "top.always_ff0" and r["generation"] == "available")
    assert unused["native_calls"] == unused["vm_entries"] == 0

    for flags in [("parse",), ("--dump-sir=1",), ("--dump-sir",), ("--race-check=1",)]:
        assert "single simulation" in run(exe, work, *flags, option, comb, code=2).stderr
    assert "needs a file" in run(exe, work, "--report-tier=", comb, code=2).stderr
    assert "cannot write tier report" in run(exe, work, f"--report-tier={work}", comb, "+n=1", code=2).stderr


def bounded_slot_loops(exe, work):
    # An ordinary @* process exposes every counter write to the kernel. Its
    # four-state counter also controls indexing and a call inside the loop.
    source = work / "slot-loop.sv"
    text = """module top;
  logic [31:0] i;
  logic [3:0] a, q;
  function automatic logic echo(input logic value);
    return value;
  endfunction
  always @* begin
    for (i = 0; i < 4; i = i + 1)
      q[i] = echo(a[i]);
  end
  initial begin
    #1 a = 4'bx1z0;
    #1 $display("%b", q);
    a = 4'b1010;
    #1 $display("%b", q);
  end
endmodule
"""
    source.write_text(text)
    report = work / "slot-loop.jsonl"
    common = (f"--cache-dir={work / 'slot-loop-cache'}", f"--report-tier={report}")
    def execute(source_arg, tier, *extra, code=0):
        p = run(exe, work, *common, *extra, tier, source_arg, code=code)
        row = next(r for line in report.read_text().splitlines()
                   if (r := json.loads(line))["name"] == "top.always0")
        return p.stdout, row

    saved = work / "slot-loop.sir"
    saved.write_text(run(exe, work, "--dump-sir=1", source).stdout)
    for state in (2, 4):
        flags = (f"--state={state}",)
        ref, row = execute(source, "--tier=vm", *flags)
        # --state=2 adds the evaluation at time 0 (SCHEDULER_SPEC 6.1).
        entries = 3 if state == 2 else 2
        assert row["vm_entries"] == entries
        for source_arg, tier, field in ((source, "--tier=native", "native_calls"),
                                        (f"--load-sir={saved}", "--tier-check", "check_native_calls")):
            output, row = execute(source_arg, tier, *flags)
            assert output == ref and row[field] == entries, row

    changes = []
    for tier in ("--tier=vm", "--tier=native"):
        wave = work / f"slot-loop-{tier[7:]}.vcd"
        _, row = execute(source, tier, "--wave-glitches", f"--wave={wave}")
        assert tier == "--tier=vm" or row["native_calls"] == 2
        header, events = wave.read_bytes().split(b"$enddefinitions $end", 1)
        counter = next(v.split()[3] for v in header.splitlines()
                       if v.startswith(b"$var ") and v.split()[4] == b"i")
        assert sum(line.endswith(b" " + counter) for line in events.splitlines()) >= 10
        changes.append(events)
    assert changes[0] == changes[1]

    for test in ("i <= 3", "i[1:0] < 3"):
        source.write_text(text.replace("i < 4", test))
        ref, _ = execute(source, "--tier=vm")
        output, row = execute(source, "--tier-check")
        assert output == ref and row["check_native_calls"] == 2, (test, row)

    # With 32 iterations the callee alone contributes more steps than one
    # extra pass over the loop. Stop one instruction before the VM can finish.
    source.write_text(text.replace("i < 4", "i < 32"))
    _, row = execute(source, "--tier=vm")
    assert row["vm_entries"] == 2 and row["vm_instructions"] % 2 == 0
    steps = row["vm_instructions"] // 2
    low = (f"--max-steps={steps - 1}", "--stats=json")
    ref, ref_row = execute(source, "--tier=vm", *low, code=5)
    output, row = execute(source, "--tier=native", *low, code=5)
    # The initial's lone delay segments may run in generated code, so compare
    # the interpreter count of the limited process, not of the design.
    def logical(stdout):
        *lines, stats = stdout.splitlines()
        return lines, {k: v for k, v in json.loads(stats).items() if k != "vm.instrs"}
    assert logical(output) == logical(ref) and row["rejection"] == "step-budget", row
    assert row["vm_instructions"] == ref_row["vm_instructions"], (row, ref_row)

    unsafe = (
        text.replace("logic [31:0] i;", "logic [31:0] i, limit = 4;").replace("i < 4", "i < limit"),
        text.replace("q[i] = echo(a[i]);", "begin q[i] = echo(a[i]); i[0] = i[0]; end"),
        text.replace("endmodule", "initial #5 i = 4; endmodule"),
        text.replace("endmodule", "initial begin #4; force i = 4; #1; release i; end endmodule"),
    )
    for variant in unsafe:
        source.write_text(variant)
        ref, _ = execute(source, "--tier=vm")
        output, row = execute(source, "--tier=native")
        assert output == ref and row["vm_entries"] and row["native_calls"] == 0, row
    source.write_text(text)
    ref, _ = execute(source, "--tier=vm", "--bounds-check=warn")
    output, row = execute(source, "--tier=native", "--bounds-check=warn")
    assert output == ref and row["vm_entries"] == 2 and row["native_calls"] == 0


def branching_comb_frame_loop(exe, work):
    # A four-state conditional produces joins with incoming values in the
    # loop body. The induction variable itself lives in the process frame.
    source = work / "comb-frame-loop.sv"
    text = """module top;
  logic [7:0] a, q;
  logic reverse;
  always_comb begin
    for (int unsigned i = 0; i < 8; i = i + 1)
      q[i] = reverse ? a[7-i] : a[i];
  end
  initial begin
    #1 a = 8'b10xz1101; reverse = 1;
    #1 $display("%b", q);
    reverse = 0; #1 $display("%b", q);
    reverse = 1'bx; #1 $display("%b", q);
  end
endmodule
"""
    report = work / "comb-frame-loop.jsonl"
    cache = f"--cache-dir={work / 'comb-frame-cache'}"
    def execute(arg, tier, *flags, code=0):
        result = run(exe, work, cache, f"--report-tier={report}", "--stats=json",
                     tier, *flags, arg, code=code)
        output = result.stdout.splitlines()
        row = next(r for line in report.read_text().splitlines()
                   if (r := json.loads(line))["name"] == "top.always_comb0")
        return output[:-1], json.loads(output[-1]), row

    source.write_text(text)
    saved = work / "comb-frame-loop.sir"
    saved.write_text(run(exe, work, "--dump-sir=1", source).stdout)
    for state in (2, 4):
        flags = (f"--state={state}",)
        ref, stats, vm = execute(source, "--tier=vm", *flags)
        assert len(ref) == 3 and vm["vm_entries"] == (3 if state == 2 else 4)
        for arg, tier, field in ((source, "--tier=native", "native_calls"),
                                 (f"--load-sir={saved}", "--tier-check", "check_native_calls")):
            output, got, row = execute(arg, tier, *flags)
            assert output == ref and row[field] == vm["vm_entries"], row
            assert all(got[k] == stats[k] for k in ("slot.writes", "slot.changes", "sim.end_time"))
    ref, stats, ref_row = execute(source, "--tier=vm", "--max-steps=25", code=5)
    result, got, row = execute(source, "--tier=native", "--max-steps=25", code=5)
    # The initial's lone delay segments may run in generated code, so compare
    # the interpreter count of the limited process, not of the design.
    logical = lambda s: {k: v for k, v in s.items() if k != "vm.instrs"}
    assert (result, logical(got)) == (ref, logical(stats)), row
    assert row["rejection"] == "step-budget", row
    assert row["vm_instructions"] == ref_row["vm_instructions"], (row, ref_row)

    # An exit from inside the body and a nested loop keep the number of rounds
    # known. A second write of the counter leaves it open.
    statement = "q[i] = reverse ? a[7-i] : a[i];"
    for body, counted in (("begin if (i == 5) break; " + statement + " end", True),
                          ("begin " + statement + " i = i + 1; end", False),
                          ("for (int unsigned j = 0; j < 2; j++) " + statement, True)):
        source.write_text(text.replace(statement, body))
        ref, stats, ref_row = execute(source, "--tier=vm")
        output, got, row = execute(source, "--tier=native")
        assert output == ref and logical(stats) == logical(got), row
        if counted:
            assert row["native_calls"] == ref_row["vm_entries"] and not row["vm_entries"], row
            continue
        assert row["vm_entries"] and not row["native_calls"], row
        assert row["vm_instructions"] == ref_row["vm_instructions"], (row, ref_row)


def scalar_function_calls(exe, work, checkpoint_host):
    source = work / "functions.sv"
    rtl = """module top;
  bit clk;
  logic [7:0] data;
  logic [1:0] mode;
  logic [3:0] before_call, after_call, comb;
  function automatic logic flag(input logic [1:0] m);
    if (m[1] === 1'bz) return 1'b1;
    return m[0];
  endfunction
  function automatic logic [3:0] choose(input logic [7:0] d, input logic take);
    if (take) return {2{d[1:0]}};
    return d[3:0];
  endfunction
  assign comb = choose(data, flag(mode));
  always_ff @(posedge clk) begin
    before_call <= 4'd3;
    after_call <= choose(data, flag(mode));
  end
  initial begin
    data = 8'b0000_01xz; mode = 2'bz0;
    #1 clk = 1; #1 $display("%b %b", comb, after_call);
    clk = 0; data[7] = 1;
    #1 clk = 1; #1 $display("%b %b", comb, after_call);
    clk = 0; mode = 2'b0x; data = 8'b1111_zx10;
    #1 clk = 1; #1 $display("%b %b", comb, after_call);
  end
endmodule
"""
    source.write_text(rtl)
    report = work / "functions.jsonl"
    cache = f"--cache-dir={work / 'function-cache'}"
    def execute(tier, state=4, *args, code=0):
        result = run(exe, work, cache, f"--state={state}", tier, "--stats=json",
                     f"--report-tier={report}", *args, source, code=code)
        data = result.stdout.splitlines()
        rows = [json.loads(line) for line in report.read_text().splitlines()]
        return data[:-1], json.loads(data[-1]), [row for row in rows if row["island"] is not None]

    for state in (2, 4):
        ref, base, members = execute("--tier=vm", state)
        # The change in data[7] still wakes the continuous assignment.
        assert {r["name"]: r["vm_entries"] for r in members} == {"top.assign0": 4, "top.always_ff0": 3}
        if state == 4:
            assert ref == ["xzxz xzxz", "xzxz xzxz", "zx10 zx10"]
        for tier, field in (("--tier=native", "native_calls"), ("--tier-check", "check_native_calls")):
            got, stats, rows = execute(tier, state)
            assert got == ref and [r[field] for r in rows] == [r["vm_entries"] for r in members]
            for name in ("slot.writes", "slot.changes", "nba.scheduled", "island.member_evals"):
                assert stats[name] == base[name], (name, stats, base)

    # One edge isolates the cost of the calls. Stop before the callee returns
    # to the second NBA and the final process ret.
    single = rtl.replace("  assign comb = choose(data, flag(mode));", "")
    single = single[:single.index("    clk = 0;")] + "  end\nendmodule\n"
    source.write_text(single)
    _, _, members = execute("--tier=vm")
    row, = members
    assert row["vm_entries"] == 1
    low = f"--max-steps={row['vm_instructions'] - 3}"
    ref, base, vm_rows = execute("--tier=vm", 4, low, code=5)
    got, stats, rows = execute("--tier=native", 4, low, code=5)
    # The initial's lone delay segments may run in generated code, so compare
    # the interpreter count of the step-limited member, not of the design.
    logical = lambda s: {k: v for k, v in s.items() if k != "vm.instrs"}
    assert got == ref and logical(stats) == logical(base) and base["nba.scheduled"] == 1
    assert rows[0]["rejection"] == "step-budget"
    assert rows[0]["vm_instructions"] == vm_rows[0]["vm_instructions"]

    # Put the calls inside a split caller. A stopped callee must return
    # through its part before the second NBA can be issued.
    src = work / "split-function.sv"
    src.write_text(single.replace("after_call <= choose(data, flag(mode));",
                                  "after_call <= choose(data, flag(mode))" + " + 4'd1" * 210 + ";"))
    probe_cache = work / "function-checkpoint-cache"
    run(exe, work, "--tier=native", "--state=2", f"--cache-dir={probe_cache}", src)
    model, = probe_cache.glob("native-v1/*/model.so")
    assert "static void part" in model.with_name("model.cpp").read_text()
    run(checkpoint_host, work, model, "function")

    # Inputs copied by value are sufficient for the positive case. A load
    # from enclosing storage or another call needs a different proof.
    for body in ("return mode[0];", "return flag(mode);"):
        source.write_text(rtl.replace("return d[3:0];", body))
        ref, _, _ = execute("--tier=vm")
        got, _, rows = execute("--tier=native")
        assert got == ref and all(r["native_calls"] == 0 for r in rows)


    # A leaf call fits a depth of one. The nested variant still raises the
    # VM's depth diagnostic at the second call.
    ref, base, _ = execute("--tier=vm", 4, "--max-call-depth=1", code=6)
    got, stats, _ = execute("--tier=native", 4, "--max-call-depth=1", code=6)
    assert (got, stats) == (ref, base)
    source.write_text(rtl)
    _, _, rows = execute("--tier=native", 4, "--max-call-depth=1")
    assert all(r["native_calls"] > 0 for r in rows)

    # Preserve the bounds diagnostic raised by a selector inside a callee.
    source.write_text(rtl.replace("return d[3:0];", "return {4{d[d[3:0]]}};")
                      .replace("1111_zx10", "0000_1111"))
    for tier in ("--tier=vm", "--tier=native"):
        result = run(exe, work, cache, tier, "--bounds-check=warn", f"--report-tier={report}", source)
        warnings = [line for line in result.stderr.splitlines() if "warning:" in line]
        assert warnings
        if tier == "--tier=vm":
            reference = result.stdout, warnings
        else:
            assert (result.stdout, warnings) == reference
            # The callee keeps its island caller on the VM; the initial's
            # lone delay segments may still run in generated code.
            rows = [json.loads(line) for line in report.read_text().splitlines()]
            assert all(r["native_calls"] == 0 for r in rows if r["island"] is not None)


def mixed_member_fallback(exe, work):
    # CODEGEN_SPEC P15 M1. A variable trip count prevents generation in
    # both islands. The two feedback members share the combinational
    # island. The clocked processes sample the settled values before NBA.
    src = work / "mixed.sv"
    src.write_text("""module top;
  bit [3:0] stimulus, a;
  bit clk, parity, direct, u, v, q, sampled, previous;
  int n;
  always_comb a = stimulus;
  always_comb begin
    parity = 0;
    for (int i = 0; i < n; i++) parity ^= a[i];
  end
  always_comb direct = parity;
  always_comb u = direct | v;
  always_comb v = u & a[3];
  always_ff @(posedge clk) begin
    if (n == 0) sampled <= 0;
    else sampled <= direct;
  end
  always_ff @(posedge clk) begin
    for (int i = 0; i < n; i++) q <= a[i];
  end
  always_ff @(posedge clk) previous <= q;
  initial begin
    n = 2; stimulus = 2; #1 clk = 1; #1 $display("%b%b%b%b", u, sampled, q, previous);
    clk = 0; n = 3; stimulus = 3; #1 clk = 1; #1 $display("%b%b%b%b", u, sampled, q, previous);
    clk = 0; n = 4; stimulus = 8; #1 clk = 1; #1 $display("%b%b%b%b", u, sampled, q, previous);
    $finish;
  end
endmodule
""")
    kinds = "--code-coverage=line,branch"
    saved = work / "mixed.sir"
    saved.write_text(run(exe, work, "--dump-sir=1", kinds, src).stdout)
    args = (kinds, f"--load-sir={saved}", f"--cache-dir={work / 'cache'}",
            "--coverage=mixed.json", "--wave=mixed.vcd", "--wave-glitches", "--stats=json",
            "--report-islands=mixed.txt", "--report-tier=mixed.jsonl", "--report-fusion=mixed-fusion.json")

    def observe(state, mode, *extra):
        result = run(exe, work, f"--state={state}", mode, *args, *extra)
        *output, stats = result.stdout.splitlines()
        assert output == ["1110", "0001", "1110"], output
        counts = json.loads(stats)
        assert counts["sim.end_reason"] == "finish" and counts["nba.scheduled"] == 15, counts
        del counts["vm.instrs"]
        wave = (work / "mixed.vcd").read_bytes()
        wave, removed = re.subn(rb"\A\$date\r?\n.*?\$end\r?\n", b"", wave, flags=re.S)
        assert removed == 1
        hits = (work / "mixed.json").read_bytes()
        arms = [(p["arm"], p["count"]) for p in json.loads(hits)["code"]["points"]
                if p["kind"] == "branch" and p["source"][1] == 14]
        assert arms == [("true", 0), ("false", 3)], arms
        rows = [json.loads(line) for line in (work / "mixed.jsonl").read_text().splitlines()]
        members = {row["name"]: row for row in rows if row["island"] is not None}
        assert len(members) == 8 and len({r["island"] for r in members.values()}) == 2, members
        return (counts, wave, hits), members

    for state in (2, 4):
        expected, reference = observe(state, "--tier=vm")
        for mode in ("--tier=native", "--tier-check"):
            got, members = observe(state, mode)
            assert expected == got and members.keys() == reference.keys(), (state, mode)
            report = (work / "mixed.txt").read_text().splitlines()
            assert "reason codegen-unsupported 2" in report
            assert not json.loads((work / "mixed-fusion.json").read_text())["regions"]
            rejections = {members[name]["island"]: members[name]
                          for name in ("top.always_comb1", "top.always_ff1")}
            assert len(rejections) == 2
            for name, row in members.items():
                visits = reference[name]["vm_entries"]
                assert visits > 0
                line = report[row["process_id"]]
                cyclic = name in ("top.always_comb3", "top.always_comb4")
                assert (" scc=" in line) == cyclic
                rejected = rejections[row["island"]]
                fallback = row is rejected
                assert ("fallback=codegen-unsupported" in line) == fallback
                assert row["blocking_members"] == ([rejected["process_id"]] if fallback else [])
                assert row["rejection"] == ("process-frame" if row is rejected else None)
                assert row["generation"] == ("rejected" if row is rejected else "available")
                checked = mode == "--tier-check"
                assert row["vm_entries"] == (visits if fallback else 0)
                assert row["native_calls"] == (0 if fallback or checked else visits)
                assert row["check_native_calls"] == row["check_vm_entries"] == (
                    visits if checked and not fallback else 0)

        # With a finite custom budget keep the island on the VM, even
        # when the loop itself was rejected before the cost calculation.
        got, members = observe(state, "--tier=native", "--max-steps=256")
        assert got == expected
        assert all(r["vm_entries"] == reference[name]["vm_entries"] and not r["native_calls"]
                   for name, r in members.items())
        assert "reason codegen-unsupported 8" in (work / "mixed.txt").read_text().splitlines()


def mixed_feedback(exe, work):
    # CODEGEN_SPEC P15 M1. The variable-trip-count body shares a cyclic
    # component with the shifting member. The kernel owns every round.
    source = work / "mixed-feedback.sv"
    source.write_text("""module top;
  bit [7:0] a, b;
  bit enable;
  int n;
  always_comb a = enable ? (b << 1) | 8'd1 : 8'd0;
  always_comb begin
    b = a;
    for (int i = 0; i < n; i++) b[i] = a[i];
  end
  initial begin
    n = 8;
    #1; $display("start %h %h", a, b); enable = 1;
    #1; $display("settled %h %h", a, b); enable = 0;
    #1; $display("reset %h %h", a, b); $finish;
  end
endmodule
""")
    saved = work / "mixed-feedback.sir"
    kinds = "--code-coverage=line,branch"
    saved.write_text(run(exe, work, "--dump-sir=1", kinds, source).stdout)

    def simulate(state, tier, limit):
        args = (limit,) if limit else ()
        for ext in ("vcd", "hits", "txt", "jsonl", "json"):
            (work / f"feedback.{ext}").unlink(missing_ok=True)
        result = run(exe, work, f"--state={state}", tier, kinds, f"--load-sir={saved}",
                     f"--cache-dir={work}/feedback-cache", "--stats=json",
                     "--wave=feedback.vcd", "--wave-glitches", "--coverage=feedback.hits",
                     "--report-islands=feedback.txt", "--report-tier=feedback.jsonl",
                     "--report-fusion=feedback.json", *args, code=5 if limit else 0)
        *lines, stats = result.stdout.splitlines()
        counts = json.loads(stats)
        del counts["vm.instrs"]
        wave, dates = re.subn(rb"\A\$date\r?\n.*?\$end\r?\n", b"",
                              (work / "feedback.vcd").read_bytes(), flags=re.S)
        assert dates == 1
        hits = (work / "feedback.hits").read_bytes()
        assert json.loads(hits)["code"]["points"]
        report = (work / "feedback.txt").read_text().splitlines()
        rows = [json.loads(line) for line in (work / "feedback.jsonl").read_text().splitlines()]
        peers = [r for r in rows if r["island"] is not None]
        assert len(peers) == 2 and peers[0]["island"] == peers[1]["island"]
        components = [re.search(r" scc=(\d+)", report[r["process_id"]]) for r in peers]
        assert all(components) and components[0][1] == components[1][1]
        assert not json.loads((work / "feedback.json").read_bytes())["regions"]
        stops = [line for line in result.stderr.splitlines()
                 if "kirima-comb-not-converged:" in line or " instructions without waiting (" in line]
        assert counts["sim.end_reason"] == ("zero_time_limit" if limit else "finish")
        if limit:
            assert len(stops) == 1 and limit in stops[0], result.stderr
            if limit.startswith("--max-scc-iter"):
                assert "previous=top.a,top.b last=top.a,top.b" in stops[0]
                assert lines == ["start 00 00"]
            else:
                assert peers[1]["name"] in stops[0]
        else:
            assert not stops and lines == ["start 00 00", "settled ff ff", "reset 00 00"]
        return (lines, counts, wave, hits, stops), peers

    for state in (2, 4):
        for limit in ("", "--max-scc-iter=4", "--max-steps=25"):
            expected, reference = simulate(state, "--tier=vm", limit)
            for tier in ("--tier=native", "--tier-check"):
                actual, (generated, rejected) = simulate(state, tier, limit)
                assert actual == expected, (tier, state, limit, actual[:2], expected[:2])
                assert rejected["vm_entries"] == reference[1]["vm_entries"] > 0
                assert rejected["vm_instructions"] == reference[1]["vm_instructions"]
                assert not rejected["native_calls"] and not rejected["check_native_calls"]
                if limit == "--max-steps=25":
                    assert generated["vm_entries"] == reference[0]["vm_entries"]
                    assert not generated["native_calls"] and not generated["check_native_calls"]
                    continue
                assert generated["generation"] == "available" and not generated["blocking_members"]
                assert rejected["generation"] == "rejected"
                assert rejected["blocking_members"] == [rejected["process_id"]]
                visits = reference[0]["vm_entries"]
                assert visits > 1 and generated["vm_entries"] == 0
                checking = tier == "--tier-check"
                assert generated["native_calls"] == (0 if checking else visits)
                assert generated["check_native_calls"] == generated["check_vm_entries"] == (
                    visits if checking else 0)


def mixed_loop_members(rows):
    # CODEGEN_SPEC P15 M1. The one loop in the main process is unsupported.
    members = [r for r in rows if r["island"] is not None]
    assert len(members) == 17 and len({r["island"] for r in members}) == 1, members
    rejected, = (r for r in members if r["generation"] == "rejected")
    assert rejected["name"] == "nba_shift.always_ff0" and rejected["rejection"] == "process-frame"
    assert rejected["blocking_members"] == [rejected["process_id"]]
    peers = [r for r in members if r["generation"] == "available"]
    assert len(peers) == 16 and all(r["rejection"] is None and not r["blocking_members"]
                                    for r in peers), peers
    return rejected, peers


def bounded_frame_loops(exe, work, checkpoint_host):
    original = Path(__file__).resolve().parents[2] / "bench" / "nba_shift.sv"
    cache = f"--cache-dir={work / 'cache'}"
    report = work / "loops.jsonl"

    def profile(source, state, tier, *extra, code=0):
        result = run(exe, work, cache, f"--state={state}", tier, "--stats=json",
                     f"--report-tier={report}", *extra, source, "+n=16", code=code)
        output, stats = result.stdout.splitlines()[:-1], json.loads(result.stdout.splitlines()[-1])
        members = [r for line in report.read_text().splitlines()
                   if (r := json.loads(line))["island"] is not None]
        return output, stats, members

    # Run the exact generated module with a host that requests a stop at
    # every branch of each reset path and inspect the host frame and NBA prefix.
    probe_cache = work / "checkpoint-cache"
    run(exe, work, "--tier=native", "--state=2", f"--cache-dir={probe_cache}", original, "+n=1")
    model, = probe_cache.glob("native-v1/*/model.so")
    run(checkpoint_host, work, model)

    text = original.read_text()
    saved = work / "loops.sir"
    saved.write_text(run(exe, work, "--dump-sir=1", original).stdout)
    for state in (2, 4):
        expected, ref, _ = profile(original, state, "--tier=vm")
        for source, tier, field in ((original, "--tier=native", "native_calls"),
                                    (f"--load-sir={saved}", "--tier-check", "check_native_calls")):
            output, stats, rows = profile(source, state, tier)
            # A flip-flop runs alone or in a function of its level.
            assert len(rows) == 17 and all(r[field] + r["fused_evals"] == 16 for r in rows), rows
            assert (output, stats["sim.end_time"], stats["nba.scheduled"]) == (
                expected, ref["sim.end_time"], 16 * 81)
        variants = (
            ("zero", "i < 64", "i < 0", True),
            ("one", "i < 64", "i < 1", True),
            ("plain-clocked", "  always_ff @(posedge clk) begin\n    if (rst)",
             "  always @(posedge clk) begin\n    if (rst)", True),
            ("inclusive", "i < 64", "i <= 63", True),
            ("inclusive-zero-one", "i < 64", "i <= 0", True),
            ("inclusive-256", "i < 64", "i <= 255", True),
            ("inclusive-4096", "i < 64", "i <= 4095", True),
            ("inclusive-4097", "i < 64", "i <= 4096", False),
            ("inclusive-signed-limit", "int i = 0; i < 64",
             "int i = 2147483646; i <= 2147483646", True),
            ("inclusive-unsigned-limit", "int i = 0; i < 64",
             "int unsigned i = 32'hffff_fffe; i <= 32'hffff_fffe", True),
            ("signed-limit", "int i = 0; i < 64", "int i = 2147483646; i < 2147483647", True),
            ("unknown", "16'hace1", "16'haxz1", True),
            ("dynamic", "i < 64", "i < n", False),
            ("counter-write", "sr[i] <= '0;", "begin sr[i] <= '0; i++; end", False),
            ("step-two", "i++) sr", "i+=2) sr", True),
            ("too-many", "i < 64", "i < 4097", False),
        )
        for name, before, after, eligible in variants:
            source = work / f"loop-{name}.sv"
            source.write_text(text.replace(before, after))
            expected, ref, _ = profile(source, state, "--tier=vm")
            output, stats, rows = profile(source, state, "--tier-check")
            if eligible:
                assert len(rows) == 17 and all(r["check_native_calls"] == 16 for r in rows), (name, rows)
            else:
                rejected, peers = mixed_loop_members(rows)
                assert rejected["vm_entries"] == 16 and rejected["check_native_calls"] == 0
                assert rejected["check_vm_entries"] == rejected["native_calls"] == 0
                assert all(r["check_native_calls"] == r["check_vm_entries"] == 16
                           and r["native_calls"] == r["vm_entries"] == 0 for r in peers), (name, rows)
            assert output == expected and stats["nba.scheduled"] == ref["nba.scheduled"], name
            assert stats["vm.instrs"] == ref["vm.instrs"], name

    # An inclusive limit at the type maximum never terminates. Inspect generation
    # without raising the clock, so even an erroneous acceptance cannot hang.
    for decl, limit in (("int", "2147483647"), ("int unsigned", "32'hffff_ffff")):
        source = work / "wrapping-loop.sv"
        source.write_text(text.replace("int i = 0; i < 64", f"{decl} i = {limit}; i <= {limit}"))
        run(exe, work, "--tier=native", cache, f"--report-tier={report}", source, "+n=0")
        rows = [json.loads(line) for line in report.read_text().splitlines()]
        assert sum(r["generation"] == "rejected" for r in rows) == 1, rows
        rejected, peers = mixed_loop_members(rows)
        assert all(r["native_calls"] == r["vm_entries"] == 0 for r in [rejected, *peers])

    # Preserve the exact partial evaluation when the VM stops mid-loop. Bodies
    # outside the island may run generated code, so vm.instrs is compared per
    # island member; every other counter must equal the VM's.
    _, ref, reference_rows = profile(original, 4, "--tier=vm", "--max-steps=407", code=5)
    _, stats, rows = profile(original, 4, "--tier=native", "--max-steps=407", code=5)
    assert {k: v for k, v in ref.items() if k != "vm.instrs"} == {
        k: v for k, v in stats.items() if k != "vm.instrs"}
    assert [r["vm_instructions"] for r in rows] == [r["vm_instructions"] for r in reference_rows]
    assert any(r["rejection"] == "step-budget" for r in rows)
    blocked = [r for r in rows if r["generation"] == "blocked-by-peer"]
    limited, = (r for r in rows if r["rejection"] == "step-budget")
    assert len(blocked) == 16 and all(r["native_calls"] == 0 for r in rows)
    assert all(r["blocking_members"] == [limited["process_id"]] for r in rows)

    deadline = work / "loop-deadline.sv"
    deadline.write_text(text.replace("endmodule", 'final $display("final-ran");\nendmodule'))
    for tier, field in (("--tier=native", "native_calls"), ("--tier-check", "check_native_calls")):
        result = run(exe, work, tier, cache, "--stats=json", "--max-wall-time=1",
                     f"--report-tier={report}", deadline, "+n=100000000", code=4)
        final, stats = result.stdout.splitlines()
        assert final == "final-ran" and json.loads(stats)["sim.end_reason"] == "wall_time_limit"
        rows = [json.loads(line) for line in report.read_text().splitlines()]
        assert sum(r[field] > 0 for r in rows if r["island"] is not None) == 17


def combinational_group(exe, work):
    # Change a middle input alone, fan out a four-state intermediate, and
    # change bits outside one consumer's sensitivity. The observer variant
    # samples the intermediate at its actual edge.
    source = work / "comb_group.sv"
    fusion = work / "comb_fusion.json"
    tier_report = work / "comb_tier.jsonl"
    mid_observer = 'always @(posedge mid[0]) $display("edge %b", mid);'
    late_observer = 'initial begin #2; @(posedge result[0]); $display("edge %b", result); end'
    for observer in ("", mid_observer, late_observer):
        source.write_text("""
module top;
  logic [3:0] a, mid, lo, side, result;
  logic gate;
  always_comb mid = a ^ 4'b1000;
  always_comb lo = {2'b0,mid[1:0]};
  always_comb side = gate ? mid : 4'bz00x;
  always_comb result = lo ^ side;
  OBSERVER
  initial begin
    a = 4'b0000; gate = 0;
    #1 $display("%b", result); gate = 1;
    #1 $display("%b", result); a = 4'b1011;
    #1 $display("%b", result); a = 4'b0111;
    #1 $display("%b", result); a = 4'bx0z1;
    #1 $display("%b", result); gate = 0;
    #1 $display("%b", result); $finish;
  end
endmodule""".replace("OBSERVER", observer))
        for state in ("--state=2", "--state=4"):
            def simulate(tier):
                output = run(exe, work, state, tier, "--stats=json", f"--cache-dir={work}/cache",
                             f"--report-fusion={fusion}", f"--report-tier={tier_report}",
                             source).stdout.splitlines()
                report = json.loads(fusion.read_text())
                assert report["schema"] == 1
                rows = [json.loads(line) for line in tier_report.read_text().splitlines()]
                return output, report["regions"], rows
            vm, interpreted, _ = simulate("--tier=vm")
            native, fused, rows = simulate("--tier=native")
            checked, compared, _ = simulate("--tier-check")
            assert vm[:-1] == native[:-1] == checked[:-1], (state, observer, vm, native, checked)
            if state == "--state=4":
                assert [x for x in vm[:-1] if not x.startswith("edge")] == [
                    "x00x", "1000", "0000", "1100", "x0x0", "x0xx"], vm
            keys = ("slot.writes", "slot.changes", "wait.subscriptions", "island.member_evals",
                    "sched.events.active", "sim.end_time")
            for key in keys:
                assert len({json.loads(x[-1])[key] for x in (vm, native, checked)}) == 1, key
            assert all(r["fused_calls"] == 0 for r in interpreted)
            if observer == mid_observer:
                assert all(r["fused_calls"] == 0 for r in fused + compared)
            else:
                assert sum(r["fused_calls"] for r in compared) > 0
                region, = fused
                assert region["fused_calls"] > 0 and region["direct_writes"] > 0
                assert region["fused_member_evals"] > region["fused_calls"]
                assert bool(region["observer_fallbacks"]) == (observer == late_observer)
                actual_calls = sum(r["native_calls"] for r in rows if r["island"] is not None)
                assert actual_calls + region["fused_member_evals"] == json.loads(native[-1])[
                    "island.member_evals"]


def clock_domain(exe, work):
    # SCHEDULER_SPEC 3, RUNTIME_ABI service 19 v2. The second flop always
    # sees the old value. The third edge does not dirty the fan-out.
    src = work / "domain.sv"
    saved = work / "domain.sir"
    design = """module top;
  bit clk;
  bit [3:0] d,q,r,y;
  always_ff @(posedge clk) q <= d;
  always_ff @(posedge clk) r <= q;
  always_comb y = q;
  initial begin
    d=3; #1; clk=1; #1; $display("%h %h %h",q,r,y);
    clk=0; d=9; #1; clk=1; #1; $display("%h %h %h",q,r,y);
    clk=0; #1; clk=1; #1; $display("%h %h %h",q,r,y);
    $finish;
  end
endmodule
"""
    cache = f"--cache-dir={work}/domain-cache"

    def simulate(state, tier, *flags, code=0):
        result = run(exe, work, tier, f"--state={state}", f"--load-sir={saved}", cache,
                     "--report-fusion=domain.json", "--report-tier=domain.jsonl",
                     "--stats=json", "--wave=domain.vcd", *flags, code=code)
        *lines, stats = result.stdout.splitlines()
        counts = json.loads(stats)
        for key in ("vm.instrs", "island.evals2", "island.evals4"):
            del counts[key]
        wave, dates = re.subn(rb"\A\$date\r?\n.*?\$end\r?\n", b"",
                              (work / "domain.vcd").read_bytes(), flags=re.S)
        assert dates == 1
        regions = json.loads((work / "domain.json").read_bytes())["regions"]
        rows = [json.loads(line) for line in (work / "domain.jsonl").read_text().splitlines()]
        return (lines, counts, wave), regions, rows

    for repeat in (False, True):
        src.write_text(design.replace("d=3; #1; clk=1;", "d=3; #1; clk=1; #0; clk=0; clk=1;")
                       if repeat else design)
        saved.write_text(run(exe, work, "--dump-sir=1", src).stdout)
        for state in (2, 4):
            for flags in ((), ("--wave-glitches",), ("--max-slot-events=3",)):
                if repeat and flags:
                    continue
                limit = "--max-slot-events=3" in flags
                code = 5 if limit else 0
                expected, empty, _ = simulate(state, "--tier=vm", *flags, code=code)
                assert not empty
                if not limit:
                    assert expected[0] == ["3 0 3", "9 3 9", "9 9 9"], expected[0]
                    assert expected[1]["nba.scheduled"] == (8 if repeat else 6)
                for mode in ("--tier=native", "--tier-check"):
                    actual, (region,), rows = simulate(state, mode, *flags, code=code)
                    assert actual == expected, (mode, state, flags, actual[:2], expected[:2])
                    assert region["edge_slots"] == (1 if limit else 3), region
                    assert region["edge_evals"] == (2 if limit else 10 if repeat else 8), region
                    calls = 0 if flags else 2 if repeat else 3
                    evals = 0 if flags else 5 if repeat else 8
                    assert region["single_entry_slots"] == region["fused_calls"] == calls, region
                    assert region["single_entry_evals"] == region["fused_member_evals"] == evals
                    reasons = region["fallbacks"]
                    assert reasons["observation"] == (3 if "--wave-glitches" in flags else 0)
                    assert reasons["scheduling"] == (1 if limit else 2 if repeat else 0)
                    if mode == "--tier=native":
                        individual = sum(r["native_calls"] for r in rows if r["island"] is not None)
                        assert individual + evals == actual[1]["island.member_evals"]

    # Dependency order is the reverse of declaration order. A 0-to-Z
    # transition changes just the unknown plane in the four-state run.
    src.write_text(design.replace("bit [3:0] d,q,r,y;", "logic [3:0] d,q,r,y,a,b;")
                   .replace("always_comb y = q;",
                            "always_comb y=b; always_comb b=a; always_comb a=q;")
                   .replace("d=3;", "d=0;").replace("d=9;", "d=4'bzzzz;")
                   .replace("%h %h %h", "%b %b %b"))
    saved.write_text(run(exe, work, "--dump-sir=1", src).stdout)
    for state in (2, 4):
        expected, _, _ = simulate(state, "--tier=vm")
        lines = ["0000 xxxx 0000", "zzzz 0000 zzzz", "zzzz zzzz zzzz"]
        assert expected[0] == (lines if state == 4 else ["0000 0000 0000"] * 3)
        for mode in ("--tier=native", "--tier-check"):
            actual, (region,), _ = simulate(state, mode)
            assert actual == expected, (mode, state, actual[:2], expected[:2])
            assert region["single_entry_slots"] == region["edge_slots"] == 3, region
            assert region["single_entry_evals"] == region["edge_evals"] == (12 if state == 4 else 6)

    # Mutate only the optional descriptor or the private evaluator. In
    # particular an interrupted call must not publish a completed prefix.
    src.write_text(design)
    saved.write_text(run(exe, work, "--dump-sir=1", src).stdout)
    expected, _, _ = simulate(2, "--tier=vm")
    start = "sizeof(kirima_clock_module_v2),KIRIMA_ABI_MAJOR"
    put = "b->records[b->count++]=record;"

    def compiler_for(name, before, after):
        compiler = work / ("domain-" + name)
        compiler.write_text(f"#!{sys.executable}\n" + f"""
from pathlib import Path
import os, sys
for arg in sys.argv[1:]:
    if arg.endswith("model.cpp"):
        path = Path(arg)
        text = path.read_text()
        assert text.count({before!r}) == 1
        path.write_text(text.replace({before!r}, {after!r}))
os.execvp("c++", ["c++", *sys.argv[1:]])
""")
        compiler.chmod(0o700)
        return f"--cxx={compiler}"

    for name, before, after, reason, calls in (
        ("old", start, "sizeof(kirima_site_module_v1),KIRIMA_ABI_MAJOR", "unsupported", 0),
        ("short", start, "sizeof(kirima_clock_module_v2)-1,KIRIMA_ABI_MAJOR", "unsupported", 0),
        ("version", "KIRIMA_CLOCK_VERSION},1,clock_domains", "3},1,clock_domains", "unsupported", 0),
        ("order", "clock_rows[]={0,1,", "clock_rows[]={1,0,", "unsupported", 0),
        ("target", "clock_targets[]={2,3,", "clock_targets[]={3,2,", "unsupported", 0),
        ("capacity", "b->count>=b->capacity", "b->count>=1", "capacity", 3),
        ("interrupt", put, put + " b->status=KIRIMA_CLOCK_INTERRUPTED; return false;", "scheduling", 3),
        ("trace", put, "record.a^=1; " + put, "unsupported", 3),
    ):
        compiler_option = compiler_for(name, before, after)
        actual, (region,), _ = simulate(2, "--tier=native", compiler_option)
        assert actual == expected, name
        assert region["fused_calls"] == calls, (name, region)
        assert region["single_entry_slots"] == region["single_entry_evals"] == 0
        assert region["fallbacks"][reason] == 3, (name, region)
        if name == "trace":
            failed = run(exe, work, "--tier-check", "--state=2", f"--load-sir={saved}",
                         cache, compiler_option, code=3)
            assert "clock-domain trace disagrees" in failed.stderr
            assert re.search(r"tier-check island=0 member=0 time=\d+ slot=2 ", failed.stderr)

    # Corrupt only the third record, the fan-out. Report the actual
    # output member and its island, even before any NBA is published.
    late = compiler_for("late-trace", put, "if (record.process==2) record.b^=1; " + put)
    failed = run(exe, work, "--tier-check", "--state=2", f"--load-sir={saved}", cache,
                 late, code=3)
    assert re.search(r"tier-check island=1 member=2 time=\d+ slot=4 clock-domain trace", failed.stderr)


def ordinary_comb_at_chain(exe, work):
    # SIR_SPEC 7.1, CODEGEN_SPEC "Candidates and reasons". @* arms first.
    # --state=2 adds one evaluation at time 0 (SCHEDULER_SPEC 6.1, step 7).
    src = work / "comb-at.sv"
    saved = work / "comb-at.sir"
    kinds = "--code-coverage=line,branch"
    base = """module top;
  logic [3:0] d, a, b, q;
  always @* a = ~d;
  always @* b = a + 1;
  always @* q = b ^ 4'h5;
  initial begin
    #1 $display("start %h %h", d, q);
    d=1; #1 $display("%h %h", d, q);
    d=3; #1 $display("%h %h", d, q);
    d='x; #1 $display("%h %h", d, q);
    $finish;
  end
endmodule
"""
    for case, text in (("chain", base),
                       ("observer", base.replace("  initial begin", '  initial begin @(a); $display("mid %h", a); end\n  initial begin')),
                       ("nonblocking", base.replace("b = a", "b <= a")),
                       ("feedback", base.replace("a = ~d", "a = q").replace("b = a + 1", "b = a").replace("q = b ^ 4'h5", "q = b"))):
        src.write_text(text)
        saved.write_text(run(exe, work, kinds, "--dump-sir=1", src).stdout)
        for state in (2, 4):
            def simulate(tier, *flags):
                result = run(exe, work, f"--state={state}", tier, kinds, f"--load-sir={saved}",
                             "--report-islands=comb-at.txt", "--report-fusion=comb-at.json",
                             "--coverage=comb-at.hits", "--stats=json", *flags,
                             f"--cache-dir={work}/comb-at-cache")
                *output, stats = result.stdout.splitlines()
                report = (work / "comb-at.txt").read_text()
                regions = json.loads((work / "comb-at.json").read_bytes())["regions"]
                return (output, (work / "comb-at.hits").read_bytes()), json.loads(stats), report, regions

            flat, _, _, _ = simulate("--tier=vm", "--disable-pass=islands")
            reference = None
            for mode in ("--tier=vm", "--tier=native", "--tier-check"):
                actual, counts, report, regions = simulate(mode)
                assert actual == flat, (state, case, mode)
                assert "members 3" in report.splitlines(), report
                if case != "chain":
                    assert not regions, regions
                    continue
                assert actual[0] == (["start 0 5", "1 a", "3 8", "0 5"] if state == 2 else
                                     ["start x x", "1 a", "3 8", "x x"])
                logical = [counts[k] for k in ("wait.subscriptions", "island.member_evals",
                                                "slot.writes", "slot.changes", "sched.events.active")]
                if mode == "--tier=vm":
                    assert not regions and counts["island.member_evals"] == (12 if state == 2 else 9)
                    reference = logical
                else:
                    assert logical == reference
                    region, = regions
                    assert region["fused_calls"] == 3 and region["fused_member_evals"] == 9, region



def clocked_port_and_reset(exe, work):
    # A continuous clock driver may wake a set of flip-flops in the
    # current batch. Each flop also has a fixed asynchronous reset.
    src = work / "clock-port.sv"
    src.write_text("""module top;
  bit clk, rst_n, d, a, b;
  wire g = clk;
  always @(posedge g or negedge rst_n) if (!rst_n) a <= 0; else a <= d;
  always @(posedge g or negedge rst_n) if (!rst_n) b <= 0; else b <= a;
  initial begin
    rst_n=1; d=1; #1 clk=1; #1 $display("%b%b",a,b);
    clk=0; d=0; #1 clk=1; #1 $display("%b%b",a,b);
    rst_n=0; #1 $display("%b%b",a,b); $finish;
  end
endmodule
""")
    saved = work / "clock-port.sir"
    saved.write_text(run(exe, work, "--dump-sir=1", src).stdout)
    for state in (2, 4):
        reference = None
        for mode in ("--tier=vm", "--tier=native", "--tier-check"):
            result = run(exe, work, f"--state={state}", mode, f"--load-sir={saved}",
                         "--report-fusion=clock-port.json", "--stats=json",
                         f"--cache-dir={work}/clock-port-cache")
            *lines, stats = result.stdout.splitlines()
            assert lines == ["10", "01", "00"]
            counts = json.loads(stats)
            assert counts["nba.scheduled"] == counts["sched.events.nba"] == 6
            visits = [counts[k] for k in ("wait.subscriptions", "slot.writes", "slot.changes",
                                           "sched.events.active", "island.member_evals")]
            regions = json.loads((work / "clock-port.json").read_bytes())["regions"]
            if mode == "--tier=vm":
                assert not regions
                reference = visits
            else:
                assert visits == reference
                region, = regions
                assert region["nba_runs"] == 3, region



def clocked_nba_runs(exe, work):
    # SCHEDULER_SPEC 4.3, 13 and CODEGEN_SPEC P15 M1. The first two
    # issuers overlap. The other RHSs must sample the pre-NBA values.
    src = work / "clocked.sv"
    saved = work / "clocked.sir"
    kinds = "--code-coverage=line,branch"
    for case in ("plain", "split", "capture"):
        src.write_text("""module top;
  bit clk;
  bit [3:0] d, q, r, s;
  CAPTURE
  always @(posedge clk) begin q <= d; q[1:0] <= 2'b01; end
  SPLIT
  always @(posedge clk) begin q[1:0] <= d[3:2]; r <= q; end
  SPLIT
  always @(posedge clk) s <= r;
  initial begin
    d=8; #1 clk=1; #0 $display("before %h%h%h",q,r,s);
    #1; $display("after %h%h%h",q,r,s); clk=0;
    d=4; #1 clk=1; #0 $display("before %h%h%h",q,r,s);
    #1; $display("after %h%h%h",q,r,s); $finish;
  end
endmodule
""".replace("SPLIT", 'always @(posedge clk) $display("split");' if case == "split" else "")
            .replace("CAPTURE", "bit other, hold; initial hold <= @(posedge other) 1;"
                     if case == "capture" else ""))
        saved.write_text(run(exe, work, kinds, "--dump-sir=1", src).stdout)

        def simulate(state, tier, limit):
            options = ("--max-slot-events=5",) if limit else ()
            result = run(exe, work, f"--state={state}", tier, kinds, f"--load-sir={saved}",
                         "--coverage=clocked.json", "--report-fusion=clocked.fusion",
                         "--wave=clocked.vcd", "--wave-glitches", "--stats=json",
                         f"--cache-dir={work}/clocked-cache", *options, code=5 if limit else 0)
            *lines, stats = result.stdout.splitlines()
            counts = json.loads(stats)
            del counts["vm.instrs"]
            # All clocked values are bits. A generated known-value entry
            # is eligible even in 4-state mode. Check both paths explicitly.
            two = counts.pop("island.evals2")
            four = counts.pop("island.evals4")
            visits = 1 if limit else 6 if case == "split" else 2
            known = state == 2 or tier != "--tier=vm"
            assert (two, four) == ((visits, 0) if known else (0, visits)), (two, four)
            wave, dates = re.subn(rb"\A\$date\r?\n.*?\$end\r?\n", b"",
                                  (work / "clocked.vcd").read_bytes(), flags=re.S)
            assert dates == 1
            groups = json.loads((work / "clocked.fusion").read_bytes())["regions"]
            return (lines, counts, wave, (work / "clocked.json").read_bytes()), groups

        for state in (2, 4):
            for limit in ((False, True) if case == "plain" else (False,)):
                expected, empty = simulate(state, "--tier=vm", limit)
                assert not empty
                lines, counts, _, _ = expected
                if limit:
                    assert counts["sim.end_reason"] == "zero_time_limit"
                    assert counts["nba.scheduled"] == 5 and counts["sched.events.nba"] == 2
                else:
                    assert lines.count("split") == (4 if case == "split" else 0)
                    assert [line for line in lines if line != "split"] == [
                        "before 000", "after a00", "before a00", "after 5a0"]
                    assert counts["sched.events.nba"] == 10
                for tier in ("--tier=native", "--tier-check"):
                    actual, (region,) = simulate(state, tier, limit)
                    assert actual == expected, (state, case, tier, limit)
                    assert region["nba_runs"] == ((1 if limit else 2) if case == "plain" else 0)
                    assert region["fallbacks"]["scheduling"] == (6 if case == "split" else 0)
                    assert region["observer_fallbacks"] == (2 if case == "capture" else 0)



def multiple_fusion_regions(exe, work):
    # CODEGEN_SPEC P15 M1. Global ranks interleave the two chains at
    # each level. Simultaneous triggers must keep separate Active entries.
    src = work / "regions.sv"
    saved = work / "regions.sir"
    kinds = "--code-coverage=line,branch"
    for observed in (False, True):
        src.write_text("""module top;
  bit [7:0] i, a, b, c, j, x, y, z;
  always_comb a = i ^ 8'h5a;
  always_comb x = j ^ 8'h5a;
  always_comb b = a + 1;
  always_comb y = x + 1;
  always_comb c = b ^ 8'h3c;
  always_comb z = y ^ 8'h3c;
  OBSERVER
  initial begin
    #1; i = 1;
    #1; $display("%h %h", c, z); j = 2;
    #1; $display("%h %h", c, z); i = 3; j = 4;
    #1; $display("%h %h", c, z); j = 5; i = 6;
    #1; $display("%h %h", c, z); i = 7;
    #1; $display("%h %h", c, z); $finish;
  end
endmodule
""".replace("OBSERVER", 'initial begin #1; @(a); $display("observed %h", a); end'
            if observed else ""))
        saved.write_text(run(exe, work, kinds, "--dump-sir=1", src).stdout)
        for state in (2, 4):
            def simulate(tier, *extra):
                result = run(exe, work, f"--state={state}", tier, kinds, f"--load-sir={saved}",
                             "--coverage=regions.json", "--report-tier=regions.jsonl",
                             "--report-fusion=regions.fusion", "--stats=json",
                             f"--cache-dir={work}/regions-cache", *extra)
                *lines, stats = result.stdout.splitlines()
                counts = json.loads(stats)
                keys = ("slot.writes", "slot.changes", "wait.subscriptions", "island.member_evals",
                        "sched.events.active", "sim.end_time")
                rows = [json.loads(line) for line in (work / "regions.jsonl").read_text().splitlines()]
                regions = json.loads((work / "regions.fusion").read_text())["regions"]
                return (lines, [counts[k] for k in keys], (work / "regions.json").read_bytes()), rows, regions

            def value(v):
                return ((v ^ 0x5a) + 1) ^ 0x3c

            expected, vm, empty = simulate("--tier=vm")
            assert not empty
            assert [line for line in expected[0] if not line.startswith("observed")] == [
                f"{value(i):02x} {value(j):02x}" for i, j in ((1, 0), (1, 2), (3, 4), (6, 5), (7, 5))]
            assert sum(line.startswith("observed") for line in expected[0]) == int(observed)
            for mode in ("--tier=native", "--tier-check"):
                actual, rows, regions = simulate(mode)
                assert actual == expected, (state, observed, mode)
                assert [r["id"] for r in regions] == ([1] if observed else [0, 1]), regions
                for region in regions:
                    assert region["fused_member_evals"] >= 3 and region["direct_writes"] > 0, region
                    assert region["heap_pushes"] > 0 and region["fallbacks"]["scheduling"] > 0
                for island in (0, 1):
                    members = [r for r in rows if r["island"] == island]
                    reference = sum(r["vm_entries"] for r in vm if r["island"] == island)
                    assert len(members) == 3
                    if mode == "--tier=native":
                        fused = sum(r["fused_member_evals"] for r in regions if r["id"] == island)
                        assert sum(r["native_calls"] for r in members) + fused == reference
                    else:
                        assert sum(r["check_vm_entries"] for r in members) == reference
            guarded, _, absent = simulate("--tier=native", "--wave=regions.vcd", "--wave-glitches")
            assert guarded == expected and not absent



def fusion_check_cache(exe, work):
    # The two modes must each build once and reuse their own binary.
    source = Path(__file__).resolve().parents[2] / "bench/comb_chain.sv"
    cache = work / "fusion-mode-cache"
    args = ("--state=2", f"--cache-dir={cache}", source, "+n=8")
    def modules():
        return {p: p.stat().st_mtime_ns for p in cache.glob("native-v1/*/model.so")}
    run(exe, work, "--tier=native", *args)
    regular = modules()
    run(exe, work, "--tier-check", *args)
    both = modules()
    assert len(regular) == 1 and len(both) == 2 and regular.items() <= both.items()
    for mode in ("--tier-check", "--tier=native"):
        run(exe, work, mode, *args)
        assert modules() == both

    for binary in both:
        source_text = binary.with_name("model.cpp").read_text()
        assert ("batch.trace" in source_text) == (binary not in regular)
        assert ("trace->records" in source_text) == (binary not in regular)

    # Mutate only the generated fusion entry, independently in each cold cache.
    # A corrupt intermediate trace still has a correct final store and checksum.
    for label, before, after, error in (
        ("wrong-store", "words[0] = a;", "words[0] = a ^ 1;", "write or member order mismatch"),
        ("wrong-record", "words[0], Four ? words[1] : 0, a, b",
         "words[0], Four ? words[1] : 0, a ^ 1, b", "write or member order mismatch"),
        ("overflow", "auto& batch = *raw;",
         "auto& batch = *raw; batch.trace->capacity = 1;", "write trace overflow"),
        ("zero-capacity", "auto& batch = *raw;",
         "auto& batch = *raw; batch.trace->capacity = 0;", "write trace overflow"),
    ):
        compiler = work / label
        compiler.write_text(f"#!{sys.executable}\n" + f"""
from pathlib import Path
import os
import sys
for arg in sys.argv[1:]:
    if arg.endswith("model.cpp"):
        path = Path(arg)
        text = path.read_text()
        assert text.count({before!r}) == 1
        path.write_text(text.replace({before!r}, {after!r}))
os.execvp("c++", ["c++", *sys.argv[1:]])
""")
        compiler.chmod(0o700)
        failed = run(exe, work, "--tier-check", f"--cxx={compiler}", *args, code=3)
        assert re.search(r"tier-check island=\d+ member=\d+ time=\d+", failed.stderr)
        assert "fused " + error in failed.stderr, failed.stderr


def fusion_repeated_writes(exe, work):
    source = work / "repeated_writes.sv"
    source.write_text("""
module top;
  logic [3:0] a,b,c;
  always_comb begin b=a; b=~a; b=a; b=a; end
  always_comb c=b;
  initial begin
    a=0; #1 $display("%b",c); a='x; #1 $display("%b",c);
    a='z; #1 $display("%b",c); a=3; #1 $display("%b",c); $finish;
  end
endmodule
""")
    report = work / "trace-repeated.json"
    counters = ("slot.writes", "slot.changes", "wait.subscriptions", "proc.wakeups",
                "island.member_evals", "nba.scheduled", "sched.events.active", "sim.end_time")
    for state in (2, 4):
        results = []
        for tier in ("--tier=vm", "--tier=native", "--tier-check"):
            result = run(exe, work, tier, f"--state={state}", "--stats=json",
                         f"--cache-dir={work}/repeat-cache", f"--report-fusion={report}", source)
            *output, stats = result.stdout.splitlines()
            if state == 4:
                assert output == ["0000", "xxxx", "zzzz", "0011"], output
            values = json.loads(stats)
            results.append((output, [values[k] for k in counters]))
            regions = json.loads(report.read_text())["regions"]
            if tier != "--tier=vm":
                assert sum(r["fused_calls"] for r in regions) > 0
        assert results[0] == results[1] == results[2], results


def counts(exe, work):
    root = Path(__file__).resolve().parents[2]
    for name in ("comb_chain", "nba_shift"):
        got = []
        for flag in ("--disable-pass=islands", "--enable-pass=islands"):
            p = run(exe, work, flag, "--stats=json", root / "bench" / (name + ".sv"), "+n=32")
            line, stats = p.stdout.rstrip().rsplit("\n", 1)
            got.append((line, json.loads(stats)))
        assert got[0][0] == got[1][0], got
        before, after = got[0][1], got[1][1]
        for key in ("proc.wakeups", "sched.events.active"):
            assert after[key] < before[key], (name, key, before, after)
        for key in ("vm.instrs", "slot.changes"):
            assert after[key] <= before[key], (name, key, before, after)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--kirimasim", type=Path, required=True)
    parser.add_argument("--checkpoint-host", type=Path)
    parser.add_argument("--group", choices=("simulation", "native", "cache"))
    args = parser.parse_args()
    exe = args.kirimasim.resolve()
    checkpoint_host = args.checkpoint_host or exe.parents[2] / "tests/cli/kirimasim_native_loop_probe"
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        if args.group in (None, "simulation"):
            matrix(exe, work)
            boundaries(exe, work)
            combinational_group(exe, work)
            counts(exe, work)
            scc_iterations(exe, work)
            scc_transient_changes(exe, work)
            scc_equal_writes(exe, work)
            mixed_wait_order(exe, work)
            blocking_race_lint(exe, work)
            aligned_clocked_writes(exe, work)
            packed_logic(exe, work)
            state_report(exe, work)
            approximate_state(exe, work)
            race_replays(exe, work)
            run(exe, work, "--enable-pass=invalid", code=2)
            run(exe, work, "--report-islands=", code=2)
        if args.group in (None, "native"):
            comparison_masks(exe, work)
            sought_constants(exe, work)
            wide_indexed_selects(exe, work)
            indexed_native_storage(exe, work)
            native_level_udp(exe, work)
            bounded_frame_loops(exe, work, checkpoint_host.resolve())
            scalar_function_calls(exe, work, checkpoint_host.resolve())
            bounded_slot_loops(exe, work)
            branching_comb_frame_loop(exe, work)
            ordinary_native(exe, work)
        if args.group in (None, "cache"):
            clock_domain(exe, work)
            ordinary_comb_at_chain(exe, work)
            clocked_port_and_reset(exe, work)
            clocked_nba_runs(exe, work)
            multiple_fusion_regions(exe, work)
            fusion_check_cache(exe, work)
            fusion_repeated_writes(exe, work)
            tier_report(exe, work)
            mixed_member_fallback(exe, work)
            mixed_feedback(exe, work)
            preserve(exe, work)
            native_cache(exe, work)
            variable_site_checks(exe, work)
        if args.group is None:
            for replay in ("check_p4_waiting_task.py", "check_p4_fork_wait.py", "check_p4_cancel_wait.py",
                           "check_p4_process_wait.py", "check_p4_wait_segments.py",
                           "check_p4_comb_observation.py", "check_p4_nba_issue.py"):
                subprocess.run([sys.executable, Path(__file__).with_name(replay), exe], check=True)


if __name__ == "__main__":
    main()
