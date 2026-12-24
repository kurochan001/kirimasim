/*
:name: sva_queue_late_instance_alone
:description: an instance that matures after the clock event of its time step starts there, and the attempts already running do not step again
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.14.6 16.14.6.3
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @sva_queue_late_instance_alone.expected
*/
module top;
  bit clk, a = 1, b = 1, go;
  int t;
  default clocking @(posedge clk); endclocking
  always @(posedge clk)
    p1: assert property (a ##1 a ##1 a) $display("%0d p1 pass", t); else $display("%0d p1 fail", t);
  always @(go)
    p2: assert property (a ##1 b) $display("%0d p2 pass", t); else $display("%0d p2 fail", t);
  // The action of this assertion runs after the Observed region.
  assert property (@(posedge clk) t != 2) else go = 1;
  initial begin
    for (int k = 1; k < 6; k++) begin
      #5 t = k;
      if (k == 4) b = 0;
      #5 clk = 1;
      #5 clk = 0;
    end
  end
endmodule
