/*
:name: global_clocking_nearest_instance
:description: the global clock is the one declared nearest above the reference, also from a property of a package
:tags: proc assert
:type: simulation
:lrm: 1800-2023 14.14
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @global_clocking_nearest_instance.expected
*/
package checks;
  property seen(v); @($global_clock) v; endproperty
endpackage

module leaf(input bit v);
  always @($global_clock) $display("%0t %m", $time);
  assert property (checks::seen(v)) $display("%0t %m pass", $time); else $display("%0t %m fail", $time);
endmodule

module own(input bit c, v);
  global clocking near @(negedge c); endclocking
  leaf l(v);
endmodule

module none(input bit v);
  if (1) begin : g
    leaf l(v);
  end
endmodule

module top;
  bit c1, c2, v;
  global clocking @(posedge c1); endclocking
  own a(c2, v);
  none b(v);
  initial begin
    #5 c1 = 1;
    #5 c2 = 1;
    #5 v = 1; c2 = 0;
    #5 c1 = 0;
    #5 c1 = 1; v = 0;
    #5 c2 = 1;
    #5 c2 = 0;
  end
endmodule
