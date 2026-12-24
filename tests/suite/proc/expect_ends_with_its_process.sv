/*
:name: expect_ends_with_its_process
:description: a process that is disabled while it waits in an expect ends the attempt, and the next expect begins anew
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.17 9.6.2
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @expect_ends_with_its_process.expected
*/
module top;
  bit clk, a, b;
  int t;
  sequence s; a ##1 1 ##1 (1, $display("%0d item", t)) ##1 b; endsequence
  initial begin
    begin : first
      fork
        #24 disable first;
      join_none
      expect (@(posedge clk) s) $display("%0d first pass", t); else $display("%0d first fail", t);
    end
    $display("%0d disabled", t);
    expect (@(posedge clk) s) $display("%0d second pass", t); else $display("%0d second fail", t);
    $display("%0d next", t);
  end
  initial begin
    for (int k = 1; k < 9; k++) begin
      #5 t = k; a = 1; b = k == 6;
      #5 clk = 1;
      #2 clk = 0;
    end
  end
endmodule
