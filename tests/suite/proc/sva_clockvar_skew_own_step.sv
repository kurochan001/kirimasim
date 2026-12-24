/*
:name: sva_clockvar_skew_own_step
:description: an input with its own #1step in a block whose default skew is another one is legal in a property
:tags: proc assert
:type: simulation
:lrm: 1800-2023 14.4 16.5.1 16.18
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @sva_clockvar_skew_own_step.expected
*/
module top;
  bit clk, a, b;
  int t;
  clocking cb @(posedge clk);
    default input #2;
    input #1step a;
    input b;
  endclocking
  assert property (@(cb) cb.a) $display("%0d pass", t); else $display("%0d fail", t);
  initial begin
    #5 a = 1;
    // One time unit before the clock: #1step sees it and #2 does not.
    #1 t = 1; clk = 1;
    #1 clk = 0; a = 0;
    #5 t = 2; clk = 1; a = 1;
    #1 $finish;
  end
endmodule
