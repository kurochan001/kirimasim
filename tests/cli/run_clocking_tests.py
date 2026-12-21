#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Check sampled values across an NBA update and diagnostics for unsupported clocking forms."""
import argparse
from pathlib import Path
import re
import subprocess
import tempfile


def check_sampled_source(binary, source):
    # SIR_SPEC 7 and 1800-2023 14.13: the clockvar keeps the #1step sample,
    # including X/Z, when a process awakened by the same edge writes q by NBA.
    for signal, samples in (("q", "01xz"), ("d", "1xz0")):
        source.write_text(f"""module top;
  logic clk = 0, q = 0, d = 1;
  clocking cb @(posedge clk);
    input #1step sampled = {signal};
  endclocking
  always @(posedge clk) q <= d;
  initial begin
    #1 clk = 1;
    #1 clk = 0; d = 1'bx;
    #1 clk = 1;
    #1 clk = 0; d = 1'bz;
    #1 clk = 1;
    #1 clk = 0; d = 1'b0;
    #1 clk = 1;
  end
  initial repeat (4) begin
    @(cb); $display("sample=%b q=%b", cb.sampled, q);
  end
endmodule
""", encoding="utf-8")
        result = subprocess.run([binary, str(source)], text=True, capture_output=True, timeout=30)
        assert result.returncode == 0, (signal, result.stderr)
        expected = [f"sample={before} q={after}" for before, after in zip(samples, "1xz0")]
        assert result.stdout.splitlines() == expected, (signal, result.stdout, result.stderr)


BAD_COUNTS = ("integer n;", "integer n = -3;", "int n = -1;", "logic [3:0] n = 4'b1z00;",
              "logic signed [3:0] n = 4'sb1111;")


def check_bad_counts(binary, source):
    # UNSPECIFIED_BEHAVIOR B7: a ## count with x or z bits, or below zero,
    # ends the run with a positioned design run-time error, whatever kind of
    # variable holds it.
    for declaration in BAD_COUNTS:
        source.write_text(f"""module top;
bit clk; int d; {declaration}
initial forever #5 clk = ~clk;
clocking cb @(posedge clk);
output o = d;
endclocking
initial begin @(cb); cb.o <= ##(n) 1; #30 $finish; end
endmodule
""", encoding="utf-8")
        result = subprocess.run([binary, str(source)], text=True, capture_output=True, timeout=30)
        assert result.returncode == 2, (declaration, result.stderr)
        assert re.search(r"clocking\.sv:7: error: cycle count of a synchronous drive has x or z "
                         r"bits or is below zero", result.stderr), (declaration, result.stderr)
        # The same rule for ##n as a statement (14.11; P5.4 slice 3), also in
        # a task: nothing after it runs.
        for statement in ("##(n);", "wait_cycles();"):
            source.write_text(f"""module top;
bit clk; {declaration}
initial forever #5 clk = ~clk;
default clocking cb @(posedge clk);
endclocking
task wait_cycles(); ##(n); endtask
initial begin @(cb); {statement} $display("after"); #30 $finish; end
endmodule
""", encoding="utf-8")
            result = subprocess.run([binary, str(source)], text=True, capture_output=True,
                                    timeout=30)
            assert result.returncode == 2, (declaration, statement, result.stderr)
            line = 6 if statement == "wait_cycles();" else 7
            assert re.search(rf"clocking\.sv:{line}: error: count of a cycle delay has x or z "
                             r"bits or is below zero", result.stderr), (declaration, result.stderr)
            assert "after" not in result.stdout, (declaration, statement, result.stdout)


def check_handle_forms(binary, source):
    # Through a virtual interface, the event of a clocking block is waited
    # for alone, without iff or other events (SCHEDULER_SPEC, "Approved
    # clocking blocks (2026-12-05)": other forms stay outside P5). An edge
    # is illegal, and slang reports it.
    for control in ("@(v.cb or clk)", "@(v.cb iff clk)"):
        source.write_text(f"""interface ifc(input bit clk);
logic [7:0] o;
clocking cb @(posedge clk); output o; endclocking
endinterface
module top;
bit clk; ifc i(clk); virtual ifc v;
initial begin v = i; {control}; end
endmodule
""", encoding="utf-8")
        result = subprocess.run([binary, str(source)], text=True, capture_output=True, timeout=30)
        assert result.returncode == 2, (control, result.stderr)
        assert re.search(r"clocking\.sv:7:\d+: error: unsupported: this event control on a "
                         r"clocking block through a virtual interface", result.stderr), \
            (control, result.stderr)
        assert not result.stdout, (control, result.stdout)


def check_nonblocking_index(binary, source):
    # 14.15: the sampled value is live, but the selected index is
    # determined at registration. Bit 1 falls before the original bit 0.
    for select in ("cb.bus[index]", "cb.bus[index +: 1]", "cb.bus[index -: 1]", "cb.bus[0]"):
        source.write_text(f"""module top;
bit clk; logic [1:0] bus = 3; int index; bit q;
clocking cb @(posedge clk); input #1step bus; endclocking
initial begin
  #1 clk = 1;
  #1 clk = 0;
  q <= @(negedge {select}) 1'b1;
  index = 1; bus = 1;
  #1 clk = 1;
  #1 $display("%b", q); clk = 0; bus = 0;
  #1 clk = 1;
  #1 $display("%b", q);
end
endmodule
""", encoding="utf-8")
        result = subprocess.run([binary, str(source)], text=True, capture_output=True, timeout=30)
        assert result.returncode == 0, (select, result.stderr)
        assert result.stdout.splitlines() == ["0", "1"], (select, result.stdout)


def check_input_sources(binary, source):
    # 14.5 and 14.13. Keep the selector, sum and noncontiguous
    # concatenation. All three use the values before the edge.
    source.write_text("""module top;
  bit clk;
  int d=9, index=1;
  logic [3:0] data=4'b0011;
  clocking cb @(posedge clk);
    input selected = data[index];
    input sum = d + 1;
    input parts = {data[1],data[3]};
  endclocking
  initial begin
    #1 d=-1; index=3; data=4'b1000; clk=1;
    #1 clk=0;
    #1 d=31; index=2; data=4'b0000; clk=1;
    #1 clk=0;
    #1 clk=1;
  end
  always @(cb) $display("%b %0d %b", cb.selected, cb.sum, cb.parts);
endmodule
""", encoding="utf-8")
    result = subprocess.run([binary, str(source)], text=True, capture_output=True, timeout=30)
    assert result.returncode == 0, result.stderr
    assert result.stdout.splitlines() == ["1 10 10", "1 0 01", "0 32 00"], result.stdout


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--kirimasim", required=True, type=Path)
    args = parser.parse_args()
    cases = [
        ("input r;", "nonintegral clocking input"),
        # Edge skews are separate from delays in ticks (14.3).
        ("input posedge d;", "edge clocking skew"),
        ("default output negedge; output d;", "edge clocking skew"),
        ("output selected = {data[1],data[3]};", "noncontiguous clocking source"),
        ("output r;", "nonintegral clocking output"),
    ]
    with tempfile.TemporaryDirectory(prefix="kirimasim-clocking-") as directory:
        source = Path(directory) / "clocking.sv"
        binary = str(args.kirimasim.resolve())
        check_sampled_source(binary, source)
        check_bad_counts(binary, source)
        check_handle_forms(binary, source)
        check_nonblocking_index(binary, source)
        check_input_sources(binary, source)
        # One step is the global precision (3.14.3, 14.4).
        source.write_text("""module top;
  timeunit 1ns; timeprecision 1ps;
  bit clk; int d;
  clocking cb @(posedge clk);
    output #1step d;
  endclocking
  initial begin
    cb.d <= 7;
    #1 clk = 1;
    #1ps $display("%0d", d);
    #1ps $display("%0d", d);
  end
endmodule
""", encoding="utf-8")
        result = subprocess.run([binary, str(source)], text=True, capture_output=True, timeout=30)
        assert result.returncode == 0, result.stderr
        assert result.stdout.splitlines() == ["0", "7"], result.stdout
        for body, diagnostic in cases:
            source.write_text("module top;\nbit clk; int d, index; logic [7:0] data; real r;\n"
                              "clocking cb @(posedge clk);\n" + body +
                              "\nendclocking\nendmodule\n", encoding="utf-8")
            result = subprocess.run([binary, str(source)],
                                    text=True, capture_output=True, timeout=30)
            assert result.returncode == 2, (body, result.stderr)
            pattern = r"clocking\.sv:4:\d+: error: unsupported: " + re.escape(diagnostic)
            assert re.search(pattern, result.stderr), (body, result.stderr)
            assert not result.stdout, (body, result.stdout)
    print(f"2 clocking sample sources, {3 * len(BAD_COUNTS)} bad cycle counts, 2 forms "
          f"through a handle, 4 nonblocking event controls and {len(cases)} clocking "
          "diagnostics passed")


if __name__ == "__main__":
    main()
