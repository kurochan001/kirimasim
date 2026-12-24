/*
:name: sva_accept_on_places
:description: asynchronous aborts in a procedure, an expect, a checker and a generate loop, and conditions that are unknown, or true only inside a time step
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.5.1 16.12.14 16.14.6 16.17 17.3
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:top_module: top
:expected_stdout: @sva_accept_on_places.expected
*/
checker quits(event clk, logic start, logic quit, string name);
  check: assert property (@clk start |=> reject_on (quit) 1'b1[*3])
    $display("%0d %s holds", top.t, name); else $display("%0d %s rejected", top.t, name);
endchecker

module top;
  bit clk, go, stop, pulse, zero;
  logic unknown = 1'bx;
  bit [1:0] each;
  int t;
  // The ticks are at 4, 8, 12 and so on.
  always #1 begin
    t++;
    clk = t % 4 == 0;
  end
  quits checked(posedge clk, $rose(go, @(posedge clk)), stop, "checker");
  // An instance keeps k from where it is reached; the abort needs no tick.
  always @(posedge clk) begin
    automatic int k = t;
    if (go)
      late: assert property (accept_on (stop) ##3 k == 0)
        $display("%0d accepted %0d", t, k); else $display("%0d late %0d", t, k);
  end
  for (genvar i = 0; i < 2; i++) begin : loop
    each_bit: cover property (@(posedge clk) $rose(go) #=# accept_on (each[i]) strong(##9 zero))
      $display("%0d loop %0d", t, i);
  end
  // Neither is a condition that holds in the sample of a time step.
  never: assert property (@(posedge clk) $rose(go) |-> reject_on (unknown || pulse) ##2 1)
    else $display("%0d never", t);
  initial begin
    wait (t == 3) go = 1;
    expect (@(posedge clk) reject_on (stop) ##3 1) $display("%0d expected", t);
    else $display("%0d expect rejected", t);
    $display("%0d goes on", t);
    expect (@(posedge clk) accept_on (stop) ##3 zero) $display("%0d expect accepted", t);
    $display("%0d at the end", t);
  end
  initial begin
    wait (t == 6) pulse = 1;
    #0 pulse = 0;
    each = 2'b10;
    wait (t == 9) stop = 1;
    each = 2'b01;
    wait (t == 10) stop = 0;
    go = 0;
    wait (t == 21) stop = 1;
    wait (t == 30) $finish(0);
  end
endmodule
