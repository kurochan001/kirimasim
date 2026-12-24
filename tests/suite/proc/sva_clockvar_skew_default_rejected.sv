/*
:name: sva_clockvar_skew_default_rejected
:description: a property reads a clocking block input that has the default skew of its block
:tags: proc assert
:type: elaboration
:lrm: 1800-2023 14.4 16.5.1 16.18
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:should_fail_because: the default input skew of the block is not #1step
:expected_error: 21:26: error: cannot use the sampled value of clocking block input 'a' because it is not sampled with #1step skew
*/
module top;
  bit clk, a;
  clocking cb @(posedge clk);
    default input #2;
    input a;
  endclocking
  assert property (@(cb) cb.a ##1 1);
endmodule
