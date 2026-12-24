/*
:name: checker_free_constants
:description: what is not in an assume set - an assumption with an automatic variable or a const cast; the initial value of a variable without a set
:tags: proc
:type: simulation
:lrm: 1800-2023 17.7 17.7.2
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @checker_free_constants.expected
*/
// Each checker has an assumption on `on`, and one on `out` that is in no assume
// set, so that its clock gives v no new value. An assumption outside the set is
// checked, and those here always hold.
checker with_automatic(event on, event off, bit [31:0] b, output bit [31:0] now);
  rand bit [31:0] v;
  assume property (@on v[0]);
  assume property (@off v >= b);
  assign now = v;
endchecker
checker with_cast(event on, event off, bit [31:0] b, output bit [31:0] now);
  rand bit [31:0] v;
  assume property (@on v[0]);
  assume property (@off v >= const'(b));
  assign now = v;
endchecker
checker initialized(output bit [31:0] now);
  rand bit [31:0] v = 32'd1234;
  assign now = v;
endchecker
module top;
  bit on, off;
  bit [31:0] a, c, i, zero;
  always @(posedge on or posedge off) begin
    automatic bit [31:0] none = 0;
    with_automatic x(posedge on, posedge off, none, a);
  end
  with_cast y(posedge on, posedge off, zero, c);
  initialized z(i);
  task automatic pulse(string name, ref bit clk);
    automatic bit [1:0] moved;
    automatic bit [31:0] a0 = a, c0 = c;
    repeat (4) begin
      #5 clk = 1;
      #5 clk = 0;
      moved |= {a != a0, c != c0};
    end
    $display("%s: automatic %0d cast %0d", name, moved[1], moved[0]);
  endtask
  initial begin
    $strobe("initial value %0d", i);
    #1;
    pulse("on", on);
    pulse("off", off);
    if (i != 1234) $display("drawn later");
    $finish;
  end
endmodule
