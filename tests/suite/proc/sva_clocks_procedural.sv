/*
:name: sva_clocks_procedural
:description: properties and sequences on two clocks in procedures - a queued assertion, an expect, and the end point of a sequence as an event
:tags: proc assert
:type: simulation
:lrm: 1800-2023 9.4.2.4 16.13.1 16.13.6 16.14.6 16.17
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @sva_clocks_procedural.expected
*/
module top;
  bit c, d, a, b;
  int n;
  sequence m; @(posedge c) a ##1 @(posedge d) b; endsequence

  // The instance starts at the tick of c that the procedure waited for, keeps
  // v, and reads n at the next tick of d.
  always @(posedge c) begin
    automatic int v = n;
    if (a)
      queued: assert property (@(posedge c) 1 |=> @(posedge d) n == v + 1)
        $display("%0t queued pass %0d", $time, v);
      else $display("%0t queued fail %0d", $time, v);
  end
  initial begin
    #1;
    repeat (3) begin
      expect (@(posedge c) a ##1 @(posedge d) b) #1 $display("%0t expect pass", $time);
      else #1 $display("%0t expect fail", $time);
    end
  end
  initial forever @(m) #2 $display("%0t event", $time);
  initial begin
    wait (m.triggered) #3 $display("%0t level", $time);
  end

  initial begin
    #5 a = 1; n = 1;
    #5 c = 1;                  // 10: the first attempts begin
    #5 c = 0; n = 2; b = 1;
    #5 d = 1;                  // 20: b, and n is v + 1
    #5 d = 0; n = 5;
    #5 c = 1;                  // 30: the second ones
    #5 c = 0; n = 7; b = 0;
    #5 c = 1; d = 1;           // 40: both; !b ends those of 30
    #5 c = 0; d = 0; n = 8; b = 1;
    #5 d = 1;                  // 50: those of 40, with v of 40
    #5 d = 0;
  end
endmodule
