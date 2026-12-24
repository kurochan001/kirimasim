/*
:name: sva_clockvar_skew_zero_rejected
:description: a property reads a clocking block input sampled with #0
:tags: proc assert
:type: elaboration
:lrm: 1800-2023 14.4 16.5.1 16.18
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:should_fail_because: the input is sampled in Observed and not with #1step
:expected_error: 20:26: error: cannot use the sampled value of clocking block input 'a' because it is not sampled with #1step skew
*/
module top;
  bit clk, a;
  clocking cb @(posedge clk);
    input #0 a;
  endclocking
  assert property (@(cb) cb.a);
endmodule
