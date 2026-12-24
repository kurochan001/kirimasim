/*
:name: sva_next_tick_places
:description: functions of the next global tick in a procedure, a checker, a generate loop and an instance with a global clocking of its own
:tags: proc assert
:type: simulation
:lrm: 1800-2023 14.14 16.9.4 16.14.6 17.3
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @sva_next_tick_places.expected
*/
checker stays(logic s, string name);
  check: assert property (@$global_clock $rising_gclk(s) |=> $steady_gclk(s))
    else $display("%0d %s", top.t, name);
endchecker

module leaf(input bit g, c, b);
  // The nearest global clocking up the hierarchy is this one (14.14).
  global clocking @(posedge c); endclocking
  own: cover property (@(posedge g) $future_gclk(b)) $display("%0d own", top.t);
  stays within_leaf(b, "leaf");
endmodule

module top;
  bit g, c, b;
  bit [1:0] m [2];
  int t;
  global clocking @(posedge g); endclocking
  stays within_top(b, "top");
  leaf u(.g, .c, .b);
  for (genvar i = 0; i < 2; i++) begin : loop
    moved: cover property (@(posedge c) $changing_gclk(m[i][i]))
      $display("%0d moved %0d", t, i);
  end
  // The instance keeps k from where it is reached, and reads b at the global
  // tick after the clock event at which it matures.
  always @(posedge c) begin
    automatic int k = t;
    if (m[0][1])
      late: assert property (!$future_gclk(b)) else $display("%0d late %0d", t, k);
  end
  task step(bit all, bit own, bit value, bit [1:0] first, second);
    b = value; m = '{first, second}; t++;
    #5 g = all; c = own;
    #5 g = 0; c = 0;
  endtask
  initial begin
    step(1, 0, 0, 0, 0);
    step(0, 1, 1, 0, 2);
    step(1, 0, 1, 0, 0);
    step(1, 1, 0, 0, 0);
    step(0, 1, 1, 0, 0);
    step(1, 0, 0, 1, 0);
    step(0, 1, 0, 2, 0);
    step(1, 0, 1, 0, 0);
    step(1, 0, 1, 0, 0);
    step(1, 1, 1, 0, 0);
  end
endmodule
