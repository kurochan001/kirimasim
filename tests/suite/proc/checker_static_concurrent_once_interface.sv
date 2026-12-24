/*
:name: checker_static_concurrent_once_interface
:description: concurrent once of a checker instantiated by: interface
:tags: proc
:type: simulation
:lrm: 1800-2023 17.3, 17.5
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_checker_matrix.py@1
:top_module: top
:expected_stdout: @checker_static_concurrent_once_interface.expected
*/
checker watch(bit [1:0] a, bit [1:0] b, event clk, bit rst, output bit [1:0] seen);
  initial
    check: assert property (@clk 1 ##1 a != $past(a)) $display("%0d pass", $time);
      else $display("%0d fail", $time);
endchecker
interface bus(input bit [1:0] a, b, input bit clk, rst,
              output bit [1:0] seen);
  watch w(a, b, posedge clk, rst, seen);
endinterface
module top;
  bit clk, rst = 1;
  bit [1:0] a, b, seen;
  bus i(.*);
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
