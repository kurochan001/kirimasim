/*
:name: checker_free_sets
:description: the assume sets of nested checkers: which assumptions are in them
:tags: proc
:type: simulation
:lrm: 1800-2023 17.7.2 17.3
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @checker_free_sets.expected
*/
// The outer checker assigns r, so r is not active. Its set holds `outer_q` and,
// as it reads q through an argument, `inner_x` of the checker inside.
// `outer_const` reads a const cast of the procedure, and `inner_y` only r and n:
// their clocks do not give q new values. The set of the inner checker holds both
// of its assumptions, also at the clocks at which q stays.
checker inner(event cx, event cy, bit [31:0] x, bit [31:0] y, output bit [31:0] m0, bit [31:0] n0);
  rand bit [31:0] m, n;
  inner_x: assume property (@cx m[0] == x[0]);
  inner_y: assume property (@cy n[0] == y[0]);
  assign m0 = m;
  assign n0 = n;
endchecker
checker outer(event cq, event cc, event cx, event cy, event cr, bit [31:0] b,
              output bit [31:0] q0, bit [31:0] r0, bit [31:0] m0, bit [31:0] n0);
  rand bit [31:0] q, r;
  inner i(cx, cy, q, r, m0, n0);
  always_ff @cr r <= r + 1;
  outer_q: assume property (@cq q[1]);
  outer_const: assume property (@cc q[31:0] >= b);
  assign q0 = q;
  assign r0 = r;
endchecker
module top;
  bit cq, cc, cx, cy, cr;
  bit [31:0] q, r, m, n;
  always @(posedge cq or posedge cc)
    outer o(posedge cq, posedge cc, posedge cx, posedge cy, posedge cr, const'(32'(cq)), q, r, m, n);
  task automatic pulse(string name, ref bit clk);
    automatic bit [3:0] moved;
    automatic bit [31:0] q0 = q, r0 = r, m0 = m, n0 = n;
    repeat (4) begin
      #5 clk = 1;
      #5 clk = 0;
      moved |= {q != q0, r != r0, m != m0, n != n0};
    end
    $display("%s: q %0d r %0d m %0d n %0d", name, moved[3], moved[2], moved[1], moved[0]);
  endtask
  initial begin
    #1;
    pulse("cq", cq);
    pulse("cc", cc);
    pulse("cx", cx);
    pulse("cy", cy);
    pulse("cr", cr);
    $finish;
  end
endmodule
