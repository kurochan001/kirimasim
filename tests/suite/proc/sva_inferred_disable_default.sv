/*
:name: sva_inferred_disable_default
:description: $inferred_disable is the condition of default disable iff at the assertion, or false
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.14.7 16.15
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @sva_inferred_disable_default.expected
*/
module sub(input bit clk, a);
  property never(rst = $inferred_disable); disable iff (rst) !a; endproperty
  property inferred(ck = $inferred_clock, rst = $inferred_disable);
    @(ck) disable iff (rst) !a;
  endproperty
  default clocking @(posedge clk); endclocking
  if (1) begin : guarded
    default disable iff (top.r);
    p1: assert property (never) else $display("%0d p1", top.t);
    p2: assert property (inferred) else $display("%0d p2", top.t);
    p3: assert property (inferred(negedge clk, 0)) else $display("%0d p3", top.t);
  end
  p4: assert property (inferred) else $display("%0d p4", top.t);
endmodule
module top;
  bit clk, r;
  int t;
  sub s(clk, 1'b1);
  initial begin
    for (int k = 0; k < 3; k++) begin
      #5 t = k; r = k == 1;
      #1 clk = 1;
      #1 clk = 0;
    end
  end
endmodule
