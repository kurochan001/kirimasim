/*
:name: sequence_event_clock_of_context
:description: a sequence that writes no clock, or $inferred_clock, takes the clock of the assertion whose action reads it, of the procedure, or the default clocking
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.13.6 16.14.6 16.14.7
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @sequence_event_clock_of_context.expected
*/
module top;
  bit [2:0] clk;
  bit a, b;
  int t;
  default clocking @(posedge clk[0]); endclocking
  sequence bare; a ##1 b; endsequence
  sequence given(event ck = $inferred_clock); @(ck) a ##1 b; endsequence
  assert property (@(posedge clk[1]) 1) begin
    if (bare.triggered) $display("%0d action bare", t);
    if (given.triggered) $display("%0d action given", t);
  end
  initial forever @(bare) $display("%0d default bare", t);
  initial forever @(given) $display("%0d default given", t);
  initial forever @(given(posedge clk[2])) $display("%0d argument", t);
  initial begin
    for (int k = 0; k < 9; k++) begin
      #5 t = k; a = k < 3; b = k >= 3;
      #1 clk[k % 3] = 1;
      #1 clk[k % 3] = 0;
    end
  end
endmodule
