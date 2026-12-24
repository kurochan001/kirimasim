/*
:name: checker_property_argument
:description: property and sequence arguments, with a clock of their own or that of the assertion
:tags: proc
:type: simulation
:lrm: 1800-2023 16.8 16.12 17.2 17.3
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @checker_property_argument.expected
*/
// At the rising edges at 5, 15, ..., 45, a is 1, 1, 0, 1, 0 and b is 0, 1, 1, 0, 1.
// So the attempts of 5, 15 and 35 match one clock later, and those of 25 and 45
// succeed vacuously at once.
package log;
  string times[4];
  function automatic void note(int which);
    times[which] = {times[which], $sformatf(" %0t", $time)};
  endfunction
endpackage
checker watch(property p, sequence s, sequence plain, event clk);
  whole: assert property (p) log::note(0);
  held: cover property (@clk plain ##0 1) log::note(1);
  ended: cover property (s) log::note(2);
endchecker
module top;
  bit clk;
  bit [4:0] a = 5'b01011, b = 5'b10110;
  property next;
    @(posedge clk) a[0] |=> b[0];
  endproperty
  sequence both;
    @(posedge clk) a[0] ##1 b[0];
  endsequence
  property is(property p);
    p;
  endproperty
  watch direct(next, both, a[0] ##1 b[0], posedge clk);
  through: assert property (is(is(next))) log::note(3);
  initial begin
    repeat (5) begin
      #5 clk = 1;
      #5 clk = 0;
      a = a >> 1;
      b = b >> 1;
    end
    foreach (log::times[i]) $display("%0d:%s", i, log::times[i]);
  end
endmodule
