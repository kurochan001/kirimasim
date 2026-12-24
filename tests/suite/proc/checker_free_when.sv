/*
:name: checker_free_when
:description: when the free variables of a checker change: at the clock events of its assume set, or in any time step without one
:tags: proc
:type: simulation
:lrm: 1800-2023 17.7.2
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @checker_free_when.expected
*/
// Watched in every time step for 200 steps. `slow` is the clock of the only
// assumption of `clocked` and `other` clocks an assertion, which is not in the
// assume set. A const variable, and one that a statement assigns, are not drawn
// again. The variable of `implicit` may change in every step.
package log;
  int changes[string];
  int wrong;
  function automatic void change(string name, bit allowed);
    changes[name]++;
    if (!allowed) wrong++;
  endfunction
endpackage
checker clocked(event slow, event other, output bit [31:0] a, bit [31:0] free, bit [31:0] fixed,
                bit [31:0] set);
  rand bit [31:0] read, unread;
  rand const bit [31:0] same;
  rand bit [31:0] assigned;
  assume property (@slow read[0]);
  assert property (@other unread == unread);
  always_ff @other assigned <= assigned + 1;
  assign a = read;
  assign free = unread;
  assign fixed = same;
  assign set = assigned;
endchecker
checker implicit(output bit [31:0] a);
  rand bit [31:0] v;
  assign a = v;
endchecker
module top;
  bit slow, other;
  bit [31:0] a, free, fixed, set, any;
  bit [31:0] a0, free0, fixed0, set0, any0;
  clocked c(posedge slow, posedge other, a, free, fixed, set);
  implicit i(any);
  initial begin
    #1;
    a0 = a; free0 = free; fixed0 = fixed; set0 = set; any0 = any;
    if (free0 != 0 && fixed0 != 0 && set0 != 0) $display("initial values are drawn");
    for (int step = 1; step <= 200; step++) begin
      automatic bit rises = step % 10 == 0;
      slow = rises;
      other = step % 4 == 0;
      #1;
      if (rises && !a[0]) $display("an assumption does not hold");
      if (a != a0) log::change("read", rises);
      if (free != free0) log::change("unread", rises);
      if (fixed != fixed0) log::change("const", 0);
      if (set != set0) log::change("assigned", step % 4 == 0 && set == set0 + 1);
      if (any != any0) log::change("implicit", 1);
      a0 = a; free0 = free; fixed0 = fixed; set0 = set; any0 = any;
    end
    $display("read %0d, unread %0d, const %0d, assigned %0d, implicit %0d, wrong %0d",
             log::changes["read"], log::changes["unread"], log::changes.exists("const"),
             log::changes["assigned"], log::changes["implicit"], log::wrong);
    $finish;
  end
endmodule
