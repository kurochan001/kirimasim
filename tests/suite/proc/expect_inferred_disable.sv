/*
:name: expect_inferred_disable
:description: $inferred_disable gives an expect the condition of default disable iff, which does not reach it otherwise
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.14.7 16.15 16.17
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @expect_inferred_disable.expected
*/
module top;
  bit clk, r;
  int t;
  default disable iff (r);
  property next(rst = $inferred_disable);
    @(posedge clk) disable iff (rst) 1 ##2 1;
  endproperty
  initial begin
    expect (next) $display("%0d pass", t); else $display("%0d fail", t);
    $display("%0d next", t);
    expect (next(0)) $display("%0d pass", t); else $display("%0d fail", t);
    $display("%0d next", t);
  end
  initial
    for (int k = 0; k < 8; k++) begin
      #5 t = k; r = k == 1 || k == 3;
      #5 clk = 1;
      #2 clk = 0;
    end
endmodule
