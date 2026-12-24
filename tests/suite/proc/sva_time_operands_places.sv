/*
:name: sva_time_operands_places
:description: $time in properties on two clocks, in the conditions of aborts, in expect and in an assumption on a free variable
:issue: 355
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.5.1 16.6 16.12.14 16.13 16.17 17.7 20.3.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @sva_time_operands_places.expected
*/
checker counter(event clk);
  rand bit [3:0] v;
  assume property (@clk v == $time / 10);
  show: cover property (@clk 1) $display("%0d free %0d", $time, $sampled(v));
endchecker

module top;
  bit c, d, b;
  always #5 c = !c;  // rises at 5, 15, 25 and 35
  always #7 d = !d;  // changes at 7, 14, 21, 28 and 35

  // The operand on the right has the time of the tick of d.
  clocks: assert property (@(posedge c) $time == 15 |=> @(posedge d) $time != 21)
    else $display("%0d clocks", $time);
  // Only the change of d makes a time step at 28.
  between: assert property (@(posedge c) accept_on ($time == 28) ##2 b)
    $display("%0d accepted", $time); else $display("%0d failed", $time);
  at_tick: assert property (@(posedge c) sync_reject_on ($time == 25) ##3 b)
    else $display("%0d rejected", $time);
  counter k(posedge c);

  initial begin
    expect (@(posedge c) $time == 15) else $display("%0d expect", $time);
    expect (@(posedge c) disable iff ($time < 20) ##1 $time == 25) $display("%0d not disabled", $time);
    $display("%0d disabled", $time);
    expect (@(posedge c) $time == 25 ##1 $time == 35) $display("%0d expected", $time);
  end
  initial #40 $finish(0);
endmodule
