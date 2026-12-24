/*
:name: sva_queue_delay_matures
:description: an instance queued before a delay always matures; one queued after it is dropped when the procedure resumes in that time step
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.14.6.2
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @sva_queue_delay_matures.expected
*/
module top;
  bit clk;
  logic a = 0, b = 0;
  int t;
  default clocking @(posedge clk); endclocking
  always @(a or b) begin : b1
    a2: assert property (a == b) else $display("%0d a2", t);
    #1;
    a3: assert property (a == b) else $display("%0d a3", t);
  end
  initial begin
    #10 a = 1;
    #5 t = 1; clk = 1;
    #5 clk = 0;
    #5 a = 0;
    #1 #0 b = 1;
    #5 t = 2; clk = 1;
  end
endmodule
