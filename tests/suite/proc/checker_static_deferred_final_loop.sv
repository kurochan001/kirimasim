/*
:name: checker_static_deferred_final_loop
:description: deferred assertions of checkers in an always_comb
:tags: proc
:type: simulation
:lrm: 1800-2023 16.4.1, 16.4.3, 17.3
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_checker_matrix.py@1
:top_module: top
:expected_stdout: @checker_static_deferred_final_loop.expected
*/
checker watch(untyped x, untyped y);
  assert final (x == y)
    $display("%0d equal", $time);
    else $display("%0d different", $time);
endchecker
module top;
  bit clk, rst = 1;
  bit [1:0] a, b, seen;
  always_comb
    for (int i = 0; i < 2; i++)
      watch w(a[i], b[i]);
  initial begin
    #5 a = 3; clk = 1; b <= 2; rst = 0;
    #5 a = 2; clk = 0; b <= 1; rst = 1;
    #5 a = 2; clk = 1; b <= 0; rst = 0;
    #5 a = 1; clk = 0; b <= 3; rst = 0;
    #5 a = 3; clk = 1; b <= 2; rst = 0;
    #5 a = 2; clk = 0; b <= 3; rst = 1;
    #5 a = 0; clk = 1; b <= 1; rst = 0;
    #5 a = 1; clk = 0; b <= 1; rst = 0;
    #5 a = 1; clk = 1; b <= 2; rst = 1;
    #5 a = 0; clk = 0; b <= 2; rst = 1;
    #5 a = 3; clk = 1; b <= 1; rst = 1;
    #5 a = 3; clk = 0; b <= 2; rst = 1;
    #5 a = 2; clk = 1; b <= 0; rst = 0;
    #5 a = 2; clk = 0; b <= 0; rst = 0;
    #5 a = 2; clk = 1; b <= 0; rst = 0;
    #5 a = 1; clk = 0; b <= 0; rst = 1;
    #5 a = 1; clk = 1; b <= 2; rst = 1;
    #5 a = 0; clk = 0; b <= 2; rst = 1;
    #5 a = 1; clk = 1; b <= 2; rst = 1;
    #5 a = 2; clk = 0; b <= 2; rst = 1;
    #5 a = 0; clk = 1; b <= 2; rst = 1;
    #5 a = 0; clk = 0; b <= 2; rst = 1;
    #5 a = 2; clk = 1; b <= 3; rst = 1;
    #5 a = 1; clk = 0; b <= 2; rst = 1;
    #5 a = 3; clk = 1; b <= 0; rst = 1;
    #5 a = 1; clk = 0; b <= 3; rst = 1;
    #5 a = 3; clk = 1; b <= 1; rst = 1;
    #5 a = 2; clk = 0; b <= 1; rst = 1;
    #5 a = 1; clk = 1; b <= 0; rst = 0;
    #5 a = 2; clk = 0; b <= 2; rst = 0;
    #5 a = 0; clk = 1; b <= 1; rst = 0;
    #5 a = 0; clk = 0; b <= 2; rst = 0;
    #5 a = 3; clk = 1; b <= 3; rst = 1;
    #5 a = 0; clk = 0; b <= 1; rst = 1;
    #5 a = 2; clk = 1; b <= 1; rst = 0;
    #5 a = 0; clk = 0; b <= 3; rst = 1;
    #5 a = 3; clk = 1; b <= 1; rst = 1;
    #5 a = 3; clk = 0; b <= 0; rst = 0;
    #5 a = 1; clk = 1; b <= 1; rst = 1;
    #5 a = 1; clk = 0; b <= 2; rst = 1;
    #5 a = 3; clk = 1; b <= 0; rst = 0;
    #5 a = 2; clk = 0; b <= 1; rst = 0;
    #5 a = 1; clk = 1; b <= 2; rst = 1;
    #5 a = 1; clk = 0; b <= 2; rst = 1;
    #5 a = 3; clk = 1; b <= 0; rst = 1;
    #5 a = 0; clk = 0; b <= 1; rst = 0;
    #5 a = 1; clk = 1; b <= 3; rst = 1;
    #5 a = 1; clk = 0; b <= 3; rst = 1;
    #1 $finish;
  end
endmodule
