/*
:name: sva_queue_flushed_by_reevaluation
:description: an always_comb that runs again in a time step drops the instance of its first run, so a value in transition reports no failure
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.14.6.2 16.14.6.3
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @sva_queue_flushed_by_reevaluation.expected
*/
module top;
  bit clk, a;
  wire not_a = !a;
  int t;
  default clocking @(posedge clk); endclocking
  always_comb begin : b1
    a1: assert property (const'(not_a) != const'(a)) $display("%0d pass", t);
      else $display("%0d fail", t);
  end
  initial begin
    #10 t = 1; clk = 1; a = 1;
    #5 clk = 0;
    #5 t = 2; clk = 1; a <= 0;
    #5 clk = 0;
    #5 t = 3; clk = 1;
  end
endmodule
