/*
:name: expect_assertion_control
:description: $assertoff and $assertkill do not reach an expect, and $assertfailoff stops its default error
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.17 20.11
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @expect_assertion_control.expected
*/
module top;
  bit clk;
  int t;
  always #5 clk = !clk;
  always @(posedge clk) t++;
  initial begin
    $assertoff;
    fork #12 $assertkill; join_none
    expect (@(posedge clk) 1 ##2 1) $display("%0d pass", t);
    $assertfailoff;
    expect (@(posedge clk) 0);
    $display("%0d next", t);
    $assertcontrol(7, 16);
    expect (@(posedge clk) 1) $display("%0d pass", t);
    $display("%0d next", t);
    $finish;
  end
endmodule
