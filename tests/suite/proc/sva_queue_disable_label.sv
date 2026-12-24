/*
:name: sva_queue_disable_label
:description: disable of a procedural assertion drops its pending instances and no other
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.14.6.4
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @sva_queue_disable_label.expected
*/
module top;
  bit clk, bad, ok, x;
  int t;
  default clocking @(posedge clk); endclocking
  always @(bad or ok) begin : b1
    a0: assert property (x) else $display("%0d a0", t);
    a1: assert property (!bad) else $display("%0d a1", t);
    if (ok) disable a1;
  end
  initial begin
    #5 bad = 1;
    #5 t = 1; clk = 1;
    #5 clk = 0;
    #5 ok = 1;
    #5 t = 2; clk = 1;
    #5 clk = 0;
    #5 ok = 0;
    #5 t = 3; clk = 1;
  end
endmodule
