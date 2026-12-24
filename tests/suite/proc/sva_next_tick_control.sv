/*
:name: sva_next_tick_control
:description: assertion control between the last tick of an attempt and the global tick that it waits for
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.9.4 20.11
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @sva_next_tick_control.expected
*/
module top;
  bit g, c, a, b;
  int t;
  global clocking @(posedge g); endclocking
  ctl: assert property (@(posedge c) a |=> $future_gclk(b)) $display("%0d pass", t);
    else $display("%0d fail", t);
  task step(bit all, bit own, bit first, bit second);
    a = first; b = second; t++;
    #5 g = all; c = own;
    #5 g = 0; c = 0;
  endtask
  initial begin
    step(0, 1, 1, 0);
    step(1, 0, 0, 0);
    step(0, 1, 1, 1);  // the last tick of the attempt of step 1
    $assertkill(0, top.ctl);
    step(0, 0, 0, 0);
    step(1, 0, 0, 1);  // 5: it passes; the attempt of step 3 was killed
    $asserton(0, top.ctl);
    step(0, 0, 0, 0);
    step(0, 1, 1, 0);
    $assertoff(0, top.ctl);
    step(0, 0, 0, 0);
    step(1, 1, 1, 1);  // the last tick of the attempt of step 7, for the next global one
    step(0, 1, 1, 1);
    step(1, 0, 0, 0);  // 11: it fails; none began at steps 9 and 10
    $asserton(0, top.ctl);
    step(0, 1, 0, 1);
    step(1, 0, 0, 0);  // 13: a vacuous success
    step(0, 1, 1, 0);  // no global tick decides this one
  end
endmodule
