/*
:name: sva_queue_scanned_clock
:description: an assertion with a clock of its own starts at the next event of that clock, once for each instance
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.14.6
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @sva_queue_scanned_clock.expected
*/
module top;
  bit mclk, scanclk, ok;
  int t;
  always @(posedge mclk)
    r1_p2: assert property (@(posedge scanclk) ok) $display("%0d pass", t); else $display("%0d fail", t);
  initial begin
    #5 t = 1; scanclk = 1;
    repeat (2) begin #5 mclk = 1; #5 mclk = 0; end
    scanclk = 0; ok = 1;
    #5 t = 2; scanclk = 1;
    #5 scanclk = 0;
    #5 t = 3; scanclk = 1;
  end
endmodule
