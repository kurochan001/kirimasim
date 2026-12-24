/*
:name: sva_queue_inferred_clock_with_reset
:description: the clock of a procedural assertion is the event that no other statement reads, with its iff
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.14.6
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @sva_queue_inferred_clock_with_reset.expected
*/
module top;
  bit clock, reset = 1, d1, q;
  int cnt, t;
  always_ff @(posedge clock iff reset == 0 or posedge reset) begin
    cnt <= reset ? 0 : cnt + 1;
    q <= d1;
    r2_p: assert property (q != d1) $display("%0d pass", t); else $display("%0d fail", t);
  end
  initial begin
    for (int k = 1; k < 8; k++) begin
      #5 t = k; d1 = k[1];
      if (k == 3) reset = 0;
      if (k == 6) reset = 1;
      #5 clock = 1;
      #5 clock = 0;
    end
    $display("%0d", cnt);
  end
endmodule
