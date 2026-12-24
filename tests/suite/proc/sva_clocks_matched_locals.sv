/*
:name: sva_clocks_matched_locals
:description: the values that flow out of `matched` on another clock - those of every match since the last tick of the clock that reads it
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.10 16.13.5
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @sva_clocks_matched_locals.expected
*/
module top;
  bit c, d, a;
  int n;
  sequence takes(w); @(posedge c) (a, w = n); endsequence
  property seen;
    int v;
    @(posedge d) (takes(v).matched, $display("%0t saw %0d", $time, v)) |-> v > 0;
  endproperty
  check: assert property (seen);
  task tick(bit first, bit second, bit take, int value);
    a = take; n = value;
    #5 c = first; d = second;
    #5 c = 0; d = 0;
  endtask
  initial begin
    tick(1, 0, 1, 1);
    tick(1, 0, 1, 2);
    tick(1, 0, 0, 3);
    tick(1, 0, 1, 2);
    tick(0, 1, 0, 0);          // 45: 1 and 2, each once
    tick(0, 1, 0, 0);          // 55: nothing since 45
    tick(1, 0, 1, 4);
    tick(1, 1, 1, 5);          // 75: 4, as 5 matches at this tick
    tick(1, 0, 1, 6);
    tick(0, 1, 0, 0);          // 95: 5 and 6
  end
endmodule
