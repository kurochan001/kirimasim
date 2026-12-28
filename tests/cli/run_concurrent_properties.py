#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Concurrent property attempts, result reporting, and native observation boundaries."""

import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile

PROBE = Path(__file__).resolve().parents[1] / "probes/assertions/property_observer.sv"
COUNTERS = ("attempts", "successes", "vacuous", "failures", "disabled", "pending")


def check(exe, work):
    def run(*args, code=0):
        result = subprocess.run([exe, *args], cwd=work, capture_output=True, text=True, timeout=60)
        assert result.returncode == code, (args, result.returncode, result.stdout, result.stderr)
        return result

    def variants(source, *flags):
        saved = work / (source.stem + ".sir")
        saved.write_text(run("--dump-sir=1", *flags, source).stdout)
        for model in [(*flags, source), ("--load-sir=" + str(saved),)]:
            for tier in ("vm", "native"):
                yield tier, ("--tier=" + tier, "--cache-dir=cache", *model)

    def counts(result, expected, output):
        lines = result.stdout.splitlines()
        assert lines[:-1] == output, lines
        stats = json.loads(lines[-1])
        actual = tuple(stats["assertion." + name] for name in COUNTERS)
        assert actual == expected and actual[0] == sum(actual[1:]), actual

    for macro in ("", "OBSERVE_INTERMEDIATE", "OBSERVE_SAMPLE", "OBSERVE_DISABLE"):
        defines = ["-D" + macro] if macro else []
        for tier, args in variants(PROBE, *defines):
            result = run("--stats=json", "--report-fusion=fusion.json", *args)
            counts(result, (3, 3, 0, 0, 0, 0), ["0", "b", "0", "d", "0", "f", "passes=3"])
            if tier == "native":
                region, = json.loads((work / "fusion.json").read_text())["regions"]
                assert (region["fused_calls"] > 0) == (not macro), (macro, region)
                assert (region["observer_fallbacks"] > 0) == bool(macro), (macro, region)

    edges = work / "edges.sv"
    edges.write_text("""module top;
  logic clk = 0;
  bit req = 1, ack = 1, rst;
  int passed;
  a: assert property (@(posedge clk) disable iff (rst) req |=> ack) passed++;
  initial begin
    #1 clk = 1'bx;
    #1 clk = 1;
    #1 begin rst = 1; rst = 0; end
    #1 req = 0;
    #1 clk = 0;
    #1 clk = 1;
    #1 req = 1;
    #1 clk = 0;
    #1 clk = 1;
    #1 $display("passes=%0d", passed);
  end
endmodule
""")
    for _, args in variants(edges):
        for option, level, code in [(None, "info", 0), ("ignore", "info", 0),
                                    ("warn", "warning", 0), ("fail", "error", 1)]:
            policy = [] if option is None else ["--assert-incomplete=" + option]
            result = run("--result=result.json", "--stats=json", "--fail-on-error",
                         *policy, *args, code=code)
            counts(result, (4, 1, 1, 0, 1, 1), ["passes=2"])
            message = "1 property attempt still pending at end of simulation"
            assert result.stderr.splitlines().count(f"kirimasim: {level}: {message}") == 1
            doc = json.loads((work / "result.json").read_text())
            assert doc["end"]["reason"] == "quiescent" and doc["exit_code"] == code
            assert all(value == 0 for value in doc["reports"].values()), doc
            if code:
                assert doc["first_error"]["kind"] == "runtime"
                assert doc["first_error"]["message"] == message
            else:
                assert "first_error" not in doc

    # Two open consequents when the time limit stops execution. The limit
    # retains its code and diagnostic, including when failure was requested.
    limit = work / "limit.sv"
    limit.write_text("""`timescale 1ns/1ps
module top;
  bit clk, req = 1;
  a: assert property (@(posedge clk) req |=> req);
  c: cover property (@(posedge clk) req |=> req);
  initial begin #1 clk = 1; #5 $finish; end
endmodule
""")
    for _, args in variants(limit):
        for opts, code in [([], 4), (["--max-time-ok"], 1)]:
            result = run("--result=result.json", "--stats=json", "--assert-incomplete=fail",
                         "--max-time=2ns", *opts, *args, code=code)
            counts(result, (2, 0, 0, 0, 0, 2), [])
            assert "kirimasim: error: 2 property attempts still pending" in result.stderr
            doc = json.loads((work / "result.json").read_text())
            assert doc["exit_code"] == code and doc["end"]["reason"] == "time_limit"

    error = work / "error.sv"
    error.write_text("""module top;
  bit clk, ok;
  a: assert property (@(posedge clk) ok);
  initial begin #1 clk = 1; #1 clk = 0; ok = 1; #1 clk = 1; end
endmodule
""")
    for _, args in variants(error):
        for policy, code in [([], 0), (["--fail-on-error"], 1)]:
            result = run("--result=result.json", "--stats=json", "--assert-incomplete=fail",
                         *policy, *args, code=code)
            assert "still pending at end of simulation" not in result.stderr
            counts(result, (2, 1, 0, 1, 0, 0), [])
            doc = json.loads((work / "result.json").read_text())
            assert doc["exit_code"] == code
            assert doc["reports"]["assertion_failures"] == 1 and doc["reports"]["error"] == 1
            assert doc["first_error"]["line"] == 3 and doc["first_error"]["file"] == error.name

    # The assertion control tasks of 20.11 (ASSERTION_COVERAGE_SPEC, "Assertion
    # control"): a fail action turned off runs no default $error, so nothing
    # counts toward the result file or --fail-on-error; a site turned off
    # starts no attempt; turned on again, the next failure counts.
    for call, expected, failures in [("$assertcontrol(9)", (2, 1, 0, 1, 0, 0), 0),
                                     ("$assertoff", (0, 0, 0, 0, 0, 0), 0),
                                     ("$assertoff; #1 $asserton", (2, 1, 0, 1, 0, 0), 1),
                                     ("$assertcontrol(8)", (2, 1, 0, 1, 0, 0), 1),
                                     ("$assertcontrol(9, 15, 2)", (2, 1, 0, 1, 0, 0), 1)]:
        control = work / "control.sv"
        control.write_text(error.read_text().replace(
            "  initial begin #1", "  initial begin " + call + "; end\n  initial begin #1"))
        for _, args in variants(control):
            for policy, code in [([], 0), (["--fail-on-error"], 1 if failures else 0)]:
                result = run("--result=result.json", "--stats=json", *policy, *args, code=code)
                counts(result, expected, [])
                assert ("Assertion failed" in result.stderr) == bool(failures), result.stderr
                doc = json.loads((work / "result.json").read_text())
                assert doc["exit_code"] == code
                assert doc["reports"]["assertion_failures"] == failures
                assert doc["reports"]["error"] == failures

    for invalid in ("", "error", "FAIL"):
        result = run("--assert-incomplete=" + invalid, error, code=2)
        assert "needs ignore, warn or fail" in result.stderr

    # A hand-written format-1 file must obey the same Preponed boundary.
    sir = (work / "error.sir").read_text()
    sample = re.search(r"sampledInput\{[^}]+?source=range\{slot=(\d+);[^}]+\};"
                       r"initial=\d+;current=(\d+);", sir)
    assert sample
    slot = "slot{id=" + sample[2] + ";"
    assert sir.count(slot) == 1
    bad = work / "live-input.sir"
    bad.write_text(sir.replace(slot, "slot{id=" + sample[1] + ";"))
    result = run("--load-sir=" + str(bad), code=2)
    assert "Preponed sampled input" in result.stderr, result.stderr

    bad = work / "unsupported.sv"
    bad.write_text(error.read_text().replace("@(posedge clk) ok", "@(posedge clk) $sformatf(\"%b\", ok) == \"1\""))
    result = run("--dump-sir=1", bad, code=2)
    assert bad.name + ":3:" in result.stderr and "nonintegral sampled operand" in result.stderr, result.stderr

    # The clocks after the first stand at the end of the operands (SIR_SPEC.md
    # 5.12), and `clk` and `detecton` name them.
    clocks = work / "clocks.sv"
    clocks.write_text("""module top;
  bit c, d, e, a, b;
  sequence s; @(posedge d) b; endsequence
  assert property (@(posedge c) a |=> @(posedge d) b ##1 @(posedge e) s.matched)
    $display("%0t", $time);
  initial begin
    a = 1; b = 1;
    #10 c = 1;
    #10 d = 1; a = 0;
    #10 e = 1;
    #10 $finish;
  end
endmodule
""")
    for _, args in variants(clocks):
        assert run(*args).stdout.splitlines()[0] == "30"
    sir = (work / "clocks.sir").read_text()
    pair = r'slot\{[^}]*\},text\{text="posedge";\}'
    tail = re.search(r'(const\{id=\d+;\}),(' + pair + '),(' + pair + r')\]', sir)
    assert tail and "(detecton 2 " in sir and "(clk 1 " in sir, sir
    edits = [("(clk 1 ", "(clk 3 ", "property program clock out of range"),
             ("(detecton 2 ", "(detecton 3 ", "property program clock out of range"),
             (tail[2], tail[2].replace("posedge", "negedge"), "posedge clock or a static event"),
             ("," + tail[3] + "]", "]", "property program clock out of range"),
             ("," + tail[3] + "]", "," + tail[3].split(",text")[0] + "]", "concurrent property"),
             (tail[3] + "]", ",".join([tail[3]] * 63) + "]", "too many clocks")]
    for old, new, diagnostic in edits:
        bad = work / "bad-clock.sir"
        assert old in sir, (old, sir)
        bad.write_text(sir.replace(old, new, 1) if old[0] == "(" else
                       sir.replace(tail[0], tail[0].replace(old, new, 1)))
        result = run("--load-sir=" + str(bad), code=2)
        assert diagnostic in result.stderr, (old, new, result.stderr)

    # The functions of the next global tick (16.9.4): after `future` stand the
    # event of the global clock and the pairs of kept samples.
    future = work / "future.sv"
    future.write_text("""module top;
  bit g, c, a, b;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) a |-> $future_gclk(b)) else $display("%0t", $time);
  initial begin
    a = 1;
    #10 c = 1;
    #10 a = 0;
    #10 g = 1;
    #10 $finish;
  end
endmodule
""")
    for _, args in variants(future):
        assert run(*args).stdout.splitlines()[0] == "30"
    sir = (work / "future.sir").read_text()
    slot = r'slot\{[^}]*\}'
    tail = re.search(r',text\{text="future";\},(' + slot + '),(' + slot + '),(' + slot + r')\]', sir)
    assert tail, sir
    event, sample, kept = tail.groups()
    whole = "a static event and pairs of whole slots"
    edits = [("," + event, "", whole), (event, sample, whole), ("," + kept, "", whole),
             (sample, kept, "keeps an integral sample"),
             (kept, sample, "private storage of the type of the sample"),
             (kept, event, "private storage of the type of the sample")]
    for old, new, diagnostic in edits:
        bad = work / "bad-future.sir"
        bad.write_text(sir.replace(tail[0], tail[0].replace(old, new, 1)))
        result = run("--load-sir=" + str(bad), code=2)
        assert diagnostic in result.stderr, (old, new, result.stderr)
    # Such a step is taken later, when an abort would be too late (16.12.14).
    assert "(ovl (b 0) (weak (b 1)))" in sir, sir
    bad = work / "bad-future.sir"
    bad.write_text(sir.replace("(weak (b 1))", "(aaccept 0 (weak (b 1)))"))
    result = run("--load-sir=" + str(bad), code=2)
    assert "with an asynchronous abort reads no future samples" in result.stderr, result.stderr
    load = re.search(r"instr\{op=load;.*?operands=\[[^]]*\](;loc=loc\{[^}]*\};)\}", sir[sir.index("kind=Guard;"):])
    assert load, sir
    time = ('instr{op=syscall;type=type{kind=U4;width=64;detail=none;object=none;readOnlyRef=false;};'
            'result=none;operands=[text{text="$time";},const{id=0;}]' + load[1] + "}")
    bad.write_text(sir.replace(load[0], time + "," + load[0], 1))
    result = run("--load-sir=" + str(bad), code=2)
    assert "with the time of its step reads no future samples" in result.stderr, result.stderr
    bad.write_text(sir.replace(load[0], time.replace("$time", "$random") + "," + load[0], 1))
    result = run("--load-sir=" + str(bad), code=2)
    assert "guard must be a pure expression" in result.stderr, result.stderr
    clock = "$future_gclk(b)"
    for old, new, diagnostic in [
            ("assert property (@(posedge c) a |-> $future_gclk(b))",
             "initial expect (@(posedge c) a |-> $future_gclk(b))",
             "a function of the next global tick in an expect"),
            ("assert property (@(posedge c) a |-> $future_gclk(b)) else",
             "sequence s; @(posedge c) $future_gclk(b); endsequence\n  always @s",
             "a function of the next global tick in the sequence of an event"),
            (clock, "$future_gclk($past(b))", "sampled operand of this form"),
            (clock, "$future_gclk(b) && $time > 0",
             "$time beside a function of the next global tick"),
            ("assert property (@(posedge c) a ",
             "clocking cb @(posedge c); input a; endclocking\n  assert property (@cb cb.a ",
             "a clocking block input beside a function of the next global tick"),
            ("assert property (@(posedge c) a |-> $future_gclk(b)) else $display(\"%0t\", $time);",
             "k i();\n  checker k; rand bit v; assume property (@(posedge c) v == $future_gclk(b)); "
             "endchecker", "a function of the next global tick in an assumption on free variables")]:
        assert old in future.read_text(), old
        bad = work / "bad-future.sv"
        bad.write_text(future.read_text().replace(old, new))
        result = run("--dump-sir=1", bad, code=2)
        assert diagnostic in result.stderr, (new, result.stderr)

    # The operations that begin attempts from a process (SIR_SPEC.md 5.12).
    starts = work / "starts.sv"
    starts.write_text("""module top;
  bit clk, a;
  always #5 clk = !clk;
  initial begin
    automatic bit [3:0] v = 5;
    expect (@(posedge clk) a ##1 v == 5) $display("pass"); else $display("fail");
    assert property (@(posedge clk) v == 5) $display("queued");
    #20 $finish;
  end
  sequence s; @(posedge clk) a; endsequence
  initial @s a = 0;
  initial a = 1;
endmodule
""")
    for _, args in variants(starts):
        assert run(*args).stdout.splitlines()[:2] == ["pass", "queued"]
    sir = (work / "starts.sir").read_text()
    waits = re.search(r"op=wait\.expect;", sir)
    assert waits and "queued assert" in sir and '"detect"' in sir, sir
    kinds = [('"expect"', '"queued assert"', "the site of a property that such instances start"),
             ('"queued assert"', '"expect"', "the site of a property that such instances start"),
             ('"detect"', '"expect"', "invalid result of a concurrent property"),
             ('"detect"', '"other"', "invalid concurrent property kind")]
    for old, new, diagnostic in kinds:
        bad = work / "bad-start.sir"
        assert old in sir, (old, sir)
        bad.write_text(sir.replace(old, new, 1))
        result = run("--load-sir=" + str(bad), code=2)
        assert diagnostic in result.stderr, (old, new, result.stderr)

    # The free variables of a checker instance (SIR_SPEC.md 5.12).
    free = work / "free.sv"
    free.write_text("""module top;
  bit clk;
  always #5 clk = !clk;
  checker pick(event clk);
    rand bit [3:0] v;
    int fixed = 1;
    set: assume property (@clk v inside {3, 9});
    seen: assert property (@clk v inside {3, 9}) $display("%0d", v inside {3, 9});
  endchecker
  pick p(posedge clk);
  initial #12 $finish;
endmodule
""")
    for _, args in variants(free):
        assert run(*args).stdout.splitlines()[:1] == ["1"]
    sir = (work / "free.sir").read_text()
    row = re.search(r'text="\$checker\.free";\},(slot\{[^}]*\},)(const\{[^}]*\})\]', sir)
    assert row, sir
    edits = [(row[1], row[1].replace("width=0", "width=1"), "whole elements of an integral variable"),
             (row[1], "", "names no free variable"),
             (row[2], row[2] + "," + row[1][:-1], "an assume set is of assumptions"),
             ('"assume"', '"assert"', "an assume set is of assumptions")]
    for old, new, diagnostic in edits:
        bad = work / "bad-free.sir"
        bad.write_text(sir.replace(row[0], row[0].replace(old, new)) if old in row[0]
                       else sir.replace(old, new))
        result = run("--load-sir=" + str(bad), code=2)
        assert diagnostic in result.stderr, (old, new, result.stderr)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as directory:
        check(Path(sys.argv[1]).resolve(), Path(directory))
