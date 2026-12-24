/*
:name: checker_free_element_local_module
:description: a free variable of the kind element with an assumption of the shape local; the checker is in a module
:tags: proc
:type: simulation
:lrm: 1800-2023 17.7.2
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_checker_free_matrix.py@1
:top_module: top
:expected_stdout: @checker_free_element_local_module.expected
*/
package log;
  int passes;
  bit [3:0] values;
  function automatic void pass(); passes++; endfunction
  function automatic void fail(); $display("%0t fails", $time); endfunction
  function automatic void seen(bit [1:0] r); values[r] = 1; endfunction
endpackage
checker watch(bit clk, bit [1:0] a, bit rst);
  rand bit [3:0] v[2];
  always_ff @(posedge clk) v[0] <= v[0] + 1;
  property differs;
    bit [1:0] l;
    @(posedge clk) (1, l = a) |=> v[1][1:0] != l;
  endproperty
  assume property (differs) log::pass(); else log::fail();
  cover property (@(posedge clk) 1) log::seen(v[1][1:0]);
endchecker
module top;
  bit clk, rst = 1;
  bit [1:0] a, b;
  watch w(clk, a, rst);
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
    #1 $display("%0d successes, %s", log::passes,
                $countones(log::values) > 1 ? "more than one value" : "one value");
    $finish;
  end
endmodule
