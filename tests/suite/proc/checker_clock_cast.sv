/*
:name: checker_clock_cast
:description: the edges of a clock whose actual is cast to the type of the formal
:tags: proc
:type: simulation
:lrm: 1800-2023 6.11.2 9.4.2 17.3
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @checker_clock_cast.expected
*/
// `two` has two states, so x and z are 0 for it: no edge from 0 to x or z, and a
// negedge from 1 to x. The cast of a two-state clock to logic keeps its edges.
checker watch(bit two, logic four);
  always_ff @(posedge two) $display("%0t posedge two", $time);
  always_ff @(negedge two) $display("%0t negedge two", $time);
  always_ff @(posedge four) $display("%0t posedge four", $time);
  check: assert property (@(negedge four) 1) $display("%0t property", $time);
endchecker
module top;
  logic x4 = 0;
  bit x2;
  watch a(x4, x2);
  initial begin
    #1 x4 = 1'bx;
    #1 x4 = 1;
    #1 x4 = 1'bx;
    #1 x4 = 0;
    #1 x4 = 1'bz;
    #1 x4 = 1;
    #1 x4 = 0;
    #1 x2 = 1;
    #1 x2 = 0;
    #1 $finish;
  end
endmodule
