/*
:name: expect_disabled_attempt
:description: an attempt that disable iff ends lets the process go on without an action; before the first clock event the condition has no attempt to end
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.12 16.17
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @expect_disabled_attempt.expected
*/
module top;
  bit clk, r;
  int t;
  default disable iff (1);
  initial begin
    expect (@(posedge clk) disable iff (r) 1 ##3 1) $display("%0d pass", t);
      else $display("%0d fail", t);
    $display("%0d next", t);
    expect (@(posedge clk) disable iff (r) 1 ##1 1) $display("%0d pass", t);
      else $display("%0d fail", t);
    $display("%0d next", t);
    expect (@(posedge clk) 1 ##1 1) $display("%0d pass", t);
      else $display("%0d fail", t);
  end
  initial begin
    #2 r = 1;
    #2 r = 0;
    for (int k = 1; k < 8; k++) begin
      #5 t = k;
      if (k == 3) begin r = 1; #1 r = 0; end
      #5 clk = 1;
      #2 clk = 0;
    end
  end
endmodule
