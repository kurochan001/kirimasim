/*
:name: checker_static_concurrent_arguments_inferred
:description: concurrent of a checker whose arguments are given: inferred
:tags: proc
:type: simulation
:lrm: 1800-2023 17.2, 17.3, 17.4
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_checker_matrix.py@1
:top_module: top
:expected_stdout: @checker_static_concurrent_arguments_inferred.expected
*/
checker watch(bit [1:0] a, bit [1:0] b, event clk = $inferred_clock, bit off = $inferred_disable, output bit [1:0] seen);
  check: assert property (@clk (a & 1) |=> (b & 1)) $display("%0d pass", $time);
    else $display("%0d fail", $time);
endchecker
module top;
  bit clk, rst = 1;
  bit [1:0] a, b, seen;
  default clocking @(posedge clk); endclocking
  default disable iff (1'b0);
  watch w(.a, .b, .seen);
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
