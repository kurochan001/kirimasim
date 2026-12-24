/*
:name: checker_free_search
:description: how values are found - every value of a few bits is tried, sets that share an assumption are solved together, and an assumption that is off restricts nothing
:tags: proc
:type: simulation
:lrm: 1800-2023 17.7.2 20.11
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @checker_free_search.expected
*/
// `single` has one solution among 4096. `pair` of the inner checker reads the
// variables of both: they can only move together, which they do at most clocks.
// `held` keeps v at 3 until the assertion control turns it off.
checker one(event clk, bit [11:0] want, output bit [11:0] now);
  rand bit [4:0] low;
  rand bit [6:0] high;
  single: assume property (@clk {high, low} == want);
  assign now = {high, low};
endchecker
checker inner(event clk, bit [3:0] q, output bit [3:0] now);
  rand bit [3:0] m;
  pair: assume property (@clk m == q);
  assign now = m;
endchecker
checker outer(event clk, output bit [3:0] q0, bit [3:0] m0);
  rand bit [3:0] q;
  inner i(clk, q, m0);
  assign q0 = q;
endchecker
checker controlled(event clk, output bit [7:0] now);
  rand bit [7:0] v;
  held: assume property (@clk v == 3);
  assign now = v;
endchecker
module top;
  bit clk;
  bit [11:0] want = 12'ha53, found;
  bit [3:0] q, m, q0;
  bit [7:0] v;
  int missed, apart, moved, other;
  one o(posedge clk, want, found);
  outer p(posedge clk, q, m);
  controlled c(posedge clk, v);
  task automatic run(bit on);
    missed = 0; apart = 0; moved = 0; other = 0;
    repeat (30) begin
      q0 = q;
      #5 clk = 1;
      #5 clk = 0;
      missed += found != want;
      apart += q != m;
      moved += q != q0;
      other += v != 3;
      want = want * 5 + 7;
    end
    if (on) $display("missed %0d, apart %0d, moved %0d", missed, apart, moved > 10);
    $display("other %0d", other > 0);
  endtask
  initial begin
    #1 run(1);
    $assertoff;
    run(0);
    $finish;
  end
endmodule
