/*
:name: sva_queue_disable_block
:description: disable of the outermost block of a procedure drops its pending instances, but not a matured one
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.14.6.4
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @sva_queue_disable_block.expected
*/
module top;
  bit clk, x, now, later;
  int t;
  default clocking @(posedge clk); endclocking
  always @(now or later) begin : b2
    a2: assert property (x) else $display("%0d fail", t);
  end
  always @(now) #0 disable b2;
  initial begin
    #5 now = 1;
    #5 t = 1; clk = 1;
    #5 clk = 0;
    #5 later = 1;
    #1 disable b2;
    #5 t = 2; clk = 1;
  end
endmodule
