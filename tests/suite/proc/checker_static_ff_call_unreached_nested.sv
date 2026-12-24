/*
:name: checker_static_ff_call_unreached_nested
:description: ff call of a checker whose instance in a procedure is not reached
:tags: proc
:type: simulation
:lrm: 1800-2023 17.5, 17.8
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_checker_matrix.py@1
:top_module: top
:expected_stdout: @checker_static_ff_call_unreached_nested.expected
*/
checker watch(bit [1:0] a, bit [1:0] b, event clk, bit rst, output bit [1:0] seen);
  function automatic bit [1:0] flip(bit [1:0] v);
    return ~v;
  endfunction
  function automatic bit [1:0] sum(bit [1:0] x, bit [1:0] y);
    return x + y;
  endfunction
  always_ff @clk $display("%0d %0d %0d", $time, flip(a), sum(a, b));
endchecker
checker outer(bit [1:0] a, bit [1:0] b, event clk, bit rst, output bit [1:0] seen);
  watch w(a, b, clk, rst, seen);
endchecker
module top;
  bit clk, rst = 1;
  bit [1:0] a, b, seen;
  bit never;
  always_comb if (never) outer o(a, b, posedge clk, rst, seen);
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
