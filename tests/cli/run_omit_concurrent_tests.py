#!/usr/bin/env python3
# Copyright (c) 2027 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Compile-time omission, site counts, saved SIR and native clocks (CLI.md 2.2)."""

import argparse
from collections import Counter
import json
from pathlib import Path
import subprocess
import tempfile


OMIT = "--no-concurrent-assertions"
COUNT = "assertion.concurrent_omitted"

SITES = """\
module unit(input logic clk);
  a: assert property (@(posedge clk) 1) $display("pass");
  b: assume property (@(posedge clk) 1) $display("assume");
  c: cover property (@(posedge clk) 1) $display("cover");
  d: cover sequence (@(posedge clk) 1) $display("seq");
  initial begin
    p: assert property (@(posedge clk) 1) $display("procedural");
    assert (1) $display("immediate");
    assert final (1) $display("deferred");
    expect (@(posedge clk) 1) $display("expect %0t", $time);
  end
endmodule
module top;
  logic clk = 0;
  unit u[1:0](clk);
  initial begin #3 clk = 1; #3 $finish; end
endmodule
"""

CLOCK = """\
module stage(input logic clk, input logic [7:0] x);
  logic [7:0] mem = 0;
  always_ff @(posedge clk) mem <= x;
  assert property (@(posedge clk) 1 |=> mem == $past(x));
endmodule
module top;
  logic clk = 0;
  logic [7:0] x = 0;
  for (genvar k = 0; k < 8; ++k) begin : stages
    stage s(clk, x + 8'(k));
  end
  initial begin
    repeat (80) begin #1 clk = !clk; if (clk) x <= x + 8'd1; end
    $display("%0d", stages[1].s.mem);
    $finish;
  end
endmodule
"""


def check(binary, work):
    def run(*args, status=0):
        result = subprocess.run([binary, *args], cwd=work, text=True, capture_output=True,
                                timeout=90)
        assert result.returncode == status, (args, result)
        return result

    def simulate(*args, omitted=None):
        result = run("--stats=json", *args)
        *output, last = result.stdout.splitlines()
        stats = json.loads(last)
        assert stats.get(COUNT) == omitted, (args, stats)
        notes = [s for s in result.stderr.splitlines() if "concurrent assertion sites" in s]
        if omitted is None:
            assert not notes, notes
        else:
            assert len(notes) == 1 and f"omitted {omitted} " in notes[0], result.stderr
        return Counter(output), stats.get("assertion.attempts", 0)

    (work / "sites.sv").write_text(SITES)
    keep = ["immediate", "deferred", "expect 3"]
    checks = ["pass", "assume", "cover", "seq", "procedural"]
    for skip in (False, True):
        options = [OMIT] if skip else []
        count = 10 if skip else None
        expected = (Counter((keep if skip else keep + checks) * 2), 2 if skip else 12)
        saved = run("--dump-sir=1", "--code-coverage=assertion", *options, "sites.sv")
        assert saved.stdout.count('kind="assertion"') == (36 if skip else 96)
        assert ("omittedConcurrentAssertions=10" in saved.stdout) == skip
        (work / "site.sir").write_text(saved.stdout)
        for tier in ("--tier=vm", "--tier=native", "--tier-check"):
            assert simulate(tier, *options, "sites.sv", omitted=count) == expected
            assert simulate(tier, "--load-sir=site.sir", "--code-coverage=assertion",
                            "--coverage=site.json",
                            omitted=count) == expected

    for args in (("parse", OMIT, "sites.sv"), (OMIT, "--load-sir=site.sir"),
                 ("lib-create", "--out-dir=out", OMIT, "sites.sv"),
                 ("inspect", OMIT, "sites.sv")):
        assert OMIT in run(*args, status=2).stderr
    (work / "immediate.sv").write_text(
        'module top; initial assert (0) else $display("kept"); endmodule\n')
    assert simulate(OMIT, "immediate.sv", omitted=0) == (Counter(["kept"]), 0)
    # An omitted target must neither become a dangling site nor turn
    # an explicit list into a request to disable every assertion.
    (work / "control.sv").write_text("""module top;
  bit clk;
  removed: assert property (@(posedge clk) 1);
  initial begin
    $assertoff(0, removed);
    first: assert (1) $display("first");
    $assertoff(0, removed, second);
    second: assert (1) $display("second");
    third: assert (1) $display("third");
  end
endmodule
""")
    assert simulate(OMIT, "control.sv", omitted=1) == (Counter(["first", "third"]), 0)
    (work / "bad.sv").write_text("module top; assert property (@(posedge missing) 1); endmodule\n")
    assert "missing" in run(OMIT, "bad.sv", status=2).stderr

    (work / "clock.sv").write_text(CLOCK)
    for state in ("--state=2", "--state=4"):
        for skip in (False, True):
            options = [OMIT] if skip else []
            out, attempts = simulate("--tier=native", state, "--report-tier=tier.jsonl",
                                     *options, "clock.sv", omitted=8 if skip else None)
            assert out == Counter(["40"]) and attempts == (0 if skip else 320), (out, attempts)
            rows = (work / "tier.jsonl").read_text().splitlines()
            assert any(json.loads(row)["fused_evals"] for row in rows) == skip, rows


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kirimasim", type=Path, required=True)
    with tempfile.TemporaryDirectory() as directory:
        check(parser.parse_args().kirimasim.resolve(), Path(directory))
