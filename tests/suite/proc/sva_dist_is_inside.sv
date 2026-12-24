/*
:name: sva_dist_is_inside
:description: dist in an assert or a cover is inside without the weights, also for a weight of 0
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.14.2 11.4.13
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:top_module: top
:expected_stdout: @sva_dist_is_inside.expected
*/
module top;
  bit clk;
  logic [3:0] v;
  int t;
  assert property (@(posedge clk) v dist {4'd1 := 0, [4'd4:4'd6] :/ 3, 4'd9})
    $display("%0d dist", t);
  assert property (@(posedge clk) v inside {4'd1, [4'd4:4'd6], 4'd9})
    $display("%0d inside", t);
  assert property (@(posedge clk) not v dist {[4'd0:4'd3] := 1}) $display("%0d not", t);
  cover property (@(posedge clk) v dist {4'd7 := 2, 4'd8 := 1} ##1 v dist {4'd9 := 5})
    $display("%0d cover", t);
  initial begin
    static logic [3:0] seen [] = '{1, 2, 4, 5, 6, 7, 9, 8, 9, 4'b01x0, 3};
    $assertfailoff;
    foreach (seen[i]) begin
      #5 v = seen[i];
      #5 t = i; clk = 1;
      #5 clk = 0;
    end
  end
endmodule
