/*
:name: sva_queue_assertion_control
:description: an instance queued before $assertoff still starts, none is queued while the assertion is off, and $assertkill drops what is queued and what runs
:tags: proc assert
:type: simulation
:lrm: 1800-2023 20.11 16.14.6
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @sva_queue_assertion_control.expected
*/
module top;
  bit clk, x, hit;
  int t;
  default clocking @(posedge clk); endclocking
  always @(hit)
    p1: assert property (1 ##1 x) else $display("%0d fail", t);
  initial begin
    #5 hit = 1;
    #1 $assertoff;
    #1 hit = 0;
    #5 t = 1; clk = 1;
    #5 clk = 0;
    #5 t = 2; clk = 1;
    #5 clk = 0; $asserton;
    #5 hit = 1;
    #5 t = 3; clk = 1;
    #5 clk = 0; hit = 0;
    #1 $assertkill;
    #1 $asserton;
    #5 t = 4; clk = 1;
    #5 clk = 0;
    #5 t = 5; clk = 1;
    #5 clk = 0; hit = 1;
    #5 t = 6; clk = 1;
    #5 clk = 0;
    #5 t = 7; clk = 1;
  end
endmodule
