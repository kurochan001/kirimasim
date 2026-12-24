/*
:name: sva_clockvar_skew_delay_rejected
:description: a property reads a clocking block input sampled some time before the event
:tags: proc assert
:type: elaboration
:lrm: 1800-2023 14.4 16.5.1 16.18
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:should_fail_because: the input is sampled two time units before the event
:expected_error: 20:32: error: cannot use the sampled value of clocking block input 'a' because it is not sampled with #1step skew
*/
module top;
  bit clk, a;
  clocking cb @(posedge clk);
    input #2 a;
  endclocking
  assert property (@(cb) 1 |=> cb.a);
endmodule
