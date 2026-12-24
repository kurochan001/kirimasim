/*
:name: checker_clock_of_procedure
:description: the clock that an assertion takes from an always_ff of a checker, or from its default clocking
:tags: proc
:type: simulation
:lrm: 1800-2023 16.14.6 17.5
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @checker_clock_of_procedure.expected
*/
// fast rises at 5, 15, ..., 55 and slow at 10, 30 and 50. The one event of the
// control clocks `one`. `two` has two events that the body does not name, so it
// has the default clocking: the instances queued at 5 and 10 begin at 10, those
// of 15, 25 and 30 at 30. The body of the third procedure reads flag, so the
// other event clocks `three`: those queued at 12 and at 15 begin at 15.
checker watch(bit slow, bit flag, event e1, event e2);
  default clocking @(posedge slow); endclocking
  bit never;
  always_ff @(e1) one: assert property (never) else $display("%0t one", $time);
  always_ff @(e2) two: assert property (never) else $display("%0t two", $time);
  always_ff @(e1 or flag)
    if (flag) three: assert property (never) else $display("%0t three", $time);
endchecker
module top;
  bit slow, fast, flag;
  watch w(slow, flag, posedge fast, posedge fast or posedge slow);
  always #10 slow = !slow;
  always #5 fast = !fast;
  initial begin
    #12 flag = 1;
    #20 $finish;
  end
endmodule
