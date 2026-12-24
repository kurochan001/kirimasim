/*
:name: checker_free_same_step
:description: the procedures and assertions of a checker see the value that the step gave a free variable
:tags: proc
:type: simulation
:lrm: 1800-2023 17.7.2 17.7.3 16.5.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @checker_free_same_step.expected
*/
// v is the number of the clock event, so that the only value that satisfies the
// assumption is known. The sampled value of an active free variable is its
// current one: the assertion, the always_ff and $past read it so.
checker watch(bit clk, bit [7:0] count);
  rand bit [7:0] v;
  bit [7:0] kept;
  assume property (@(posedge clk) v == count + 1);
  same: assert property (@(posedge clk) v == count + 1)
    else $display("%0t v is %0d", $time, v);
  history: cover property (@(posedge clk) ##1 $past(v) == count) $display("%0t past", $time);
  always_ff @(posedge clk) kept <= v;
  always_comb if (kept != 0) $display("%0t kept %0d", $time, kept);
endchecker
module top;
  bit clk;
  bit [7:0] count;
  watch w(clk, count);
  always @(posedge clk) count <= count + 1;
  initial begin
    repeat (4) #5 clk = !clk;
    #5 $finish;
  end
endmodule
